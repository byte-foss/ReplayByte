#include "mediaengine/mux/video_validation.h"
#include "video_encoder_internal.h"

#include "common/logging/log_privacy.h"
#include "mediaengine/audio/audio_encoder.h"

#include <io.h>

namespace {
constexpr uint64_t kOutputIoDeadlineMs = 15000;
}

std::string VideoEncoder::OutputTargetForLog() const {
    if (outputReservation) {
        return ce::privacy::CollapsePathForLog(outputReservation.Utf8Path());
    }
    return outputFilename.empty() ? std::string("<unset>") : ce::privacy::CollapsePathForLog(outputFilename);
}

void VideoEncoder::ArmOutputIoDeadline() {
    outputIoDeadlineMs.store(GetTickCount64() + kOutputIoDeadlineMs, std::memory_order_release);
}

void VideoEncoder::ClearOutputIoDeadline() {
    outputIoDeadlineMs.store(0, std::memory_order_release);
}

void VideoEncoder::SetWriterFinalizePhase(uint32_t phase) {
    writerFinalizePhase.store(phase, std::memory_order_release);
    writerProgressCount.fetch_add(1, std::memory_order_release);
}

void VideoEncoder::RegisterOutputIoThread() {
    std::lock_guard<std::mutex> lock(outputIoCancelMutex);
    if (outputIoThread) {
        CloseHandle(outputIoThread);
        outputIoThread = nullptr;
    }
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &outputIoThread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
}

void VideoEncoder::UnregisterOutputIoThread() {
    std::lock_guard<std::mutex> lock(outputIoCancelMutex);
    if (outputIoThread) {
        CloseHandle(outputIoThread);
        outputIoThread = nullptr;
    }
}

bool VideoEncoder::CancelExpiredOutputIo(const char* context) {
    const uint64_t deadline = outputIoDeadlineMs.load(std::memory_order_acquire);
    if (deadline == 0 || GetTickCount64() < deadline) {
        return false;
    }
    outputIoAbort.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(outputIoCancelMutex);
    if (outputIoThread) {
        CancelSynchronousIo(outputIoThread);
    }
    DLL_Log("[VideoEncoder] Output IO deadline expired (%s)", context ? context : "unknown");
    return true;
}

void VideoEncoder::ConfigureLiveMuxTimestampOffset() {
}

int VideoEncoder::InterruptOutputIo(void* opaque) {
    auto* self = static_cast<VideoEncoder*>(opaque);
    if (!self) {
        return 0;
    }
    if (self->outputIoAbort.load(std::memory_order_acquire)) {
        return 1;
    }
    const uint64_t deadline = self->outputIoDeadlineMs.load(std::memory_order_acquire);
    return (deadline != 0 && GetTickCount64() >= deadline) ? 1 : 0;
}

int VideoEncoder::OpenOutputIo(AVDictionary** ) {
    if (!fmtCtx) {
        return AVERROR(EINVAL);
    }
    const std::filesystem::path stagingPath =
        outputReservation ? outputReservation.Path() : std::filesystem::path(outputFilename);
    ce::mux::ResilientOutputSink::Options opts;
    opts.onRefreshDeadline = [this]() {
        ArmOutputIoDeadline();
        writerProgressCount.fetch_add(1, std::memory_order_release);
    };
    opts.isAbortRequested = [this]() { return outputIoAbort.load(std::memory_order_acquire); };
    const int openErr = outputSink.Open(stagingPath, &fmtCtx->pb, std::move(opts));
    if (openErr < 0) {
        DLL_Log("[VideoEncoder] ResilientOutputSink::Open failed (%d); falling back to avio_open", openErr);
        const std::string target = outputReservation ? outputReservation.Utf8Path() : outputFilename;
        return avio_open(&fmtCtx->pb, target.c_str(), AVIO_FLAG_WRITE);
    }
    return 0;
}

void VideoEncoder::FinishReplayRecording() {
    if (!replayRecording.Active()) return;
    replayChannel.Set(ce::replay::Closing);
    ArmOutputIoDeadline();
    const bool closed = replayRecording.Close();
    ClearOutputIoDeadline();
    const auto directory = replayReservation.Path().parent_path();
    const std::wstring ext(savedConfig.container.begin(), savedConfig.container.end());
    if (discardOutputRequested.load()) {
        replayReservation.CleanupOwnedFile();
    } else if (!closed || !ce::mux::HasPlayableVideo(replayReservation.Utf8Path()) ||
               !replayReservation.PublishRecording(directory, savedConfig.activeProfile, ext)) {
        replayReservation.KeepStagingForRecovery();
        InterlockedExchange(&replayChannel->wantFile, 0);
        replayChannel.Set(ce::replay::FileError);
        DLL_Log("[Replay] Recording finalization failed; keeping staging file for recovery");
        return;
    } else {
        InterlockedIncrement(&replayChannel->saved);
    }
    replayChannel.Set(ce::replay::Buffering);
}

void VideoEncoder::RouteReplayPacket(AVPacket* packet) {
    if (!replayChannel.WantsFile()) {
        FinishReplayRecording();
        if (replayChannel.Read() == ce::replay::WaitingForKey)
            replayChannel.Set(ce::replay::Buffering);
        av_packet_unref(packet);
        return;
    }
    if (!replayRecording.Active()) {
        if (replayChannel.Read() != ce::replay::WaitingForKey) {
            replayChannel.Set(ce::replay::WaitingForKey);
            RequestResumeKeyframe();
        }
        if (!stream || packet->stream_index != stream->index || !(packet->flags & AV_PKT_FLAG_KEY)) {
            av_packet_unref(packet);
            return;
        }
        replayReservation = ReserveOutputStagingFile(savedConfig);
        ArmOutputIoDeadline();
        const bool opened = replayReservation && replayReservation.ReleaseToWriter() &&
            replayRecording.Open(fmtCtx, packet, replayReservation.Utf8Path(), savedConfig.fragmentedMp4,
                                 AVIOInterruptCB{InterruptOutputIo, this});
        ClearOutputIoDeadline();
        if (!opened) {
            replayRecording.Close();
            replayReservation.CleanupOwnedFile();
            InterlockedExchange(&replayChannel->wantFile, 0);
            replayChannel.Set(ce::replay::FileError);
            av_packet_unref(packet);
            DLL_Log("[Replay] Cannot open recording; replay continues");
            return;
        }
        InterlockedExchange64(&replayChannel->startedMs, static_cast<LONG64>(GetTickCount64()));
        replayChannel.Set(ce::replay::Writing);
    }
    ArmOutputIoDeadline();
    const bool written = replayRecording.Write(packet, fmtCtx->streams[packet->stream_index]->time_base);
    ClearOutputIoDeadline();
    if (!written) FinishReplayRecording();
}

int VideoEncoder::WriteInterleavedPacket(AVPacket* packet) {
    if (!fmtCtx || !packet) {
        return AVERROR(EINVAL);
    }
    if (replayBufferEnabled && packet->stream_index >= 0 &&
        static_cast<unsigned int>(packet->stream_index) < fmtCtx->nb_streams) {
        replayBuffer.PushPacket(packet, fmtCtx->streams[packet->stream_index]->time_base, stream ? stream->index : 0);
    }
    if (independentReplay) {
        if (packet->stream_index < 0 || static_cast<unsigned>(packet->stream_index) >= fmtCtx->nb_streams)
            return AVERROR(EINVAL);
        InterlockedExchange(&replayChannel->ready, replayBuffer.Ready() ? 1 : 0);
        RouteReplayPacket(packet);
        writerProgressCount.fetch_add(1, std::memory_order_release);
        return 0;
    }
    ArmOutputIoDeadline();
    const int ret = av_interleaved_write_frame(fmtCtx, packet);
    ClearOutputIoDeadline();
    writerProgressCount.fetch_add(1, std::memory_order_release);
    return ret;
}

void VideoEncoder::ConfigureReplayBuffer(bool enabled, int durationSeconds, int maxMemoryMb) {
    replayBufferEnabled = enabled;
    replayBuffer.Configure(durationSeconds, maxMemoryMb);
    if (!enabled) {
        replayBuffer.Clear();
    }
}

bool VideoEncoder::SaveInstantReplay(const std::string& outputPath, std::string* errorOut) const {
    if (!replayBufferEnabled) {
        if (errorOut) {
            *errorOut = "Instant Replay is not enabled";
        }
        return false;
    }
    return replayBuffer.SaveToFile(outputPath, savedConfig.container, errorOut);
}

int VideoEncoder::CloseOutputIo() {
    if (!fmtCtx) {
        return 0;
    }
    if (outputSink.IsOpen()) {
        const int ret = outputSink.Close(&fmtCtx->pb);
        if (outputSink.HasPendingSpool()) {
            outputSpoolDegraded.store(true, std::memory_order_release);
        }
        return ret;
    }
    if (fmtCtx->pb) {
        return avio_closep(&fmtCtx->pb);
    }
    return 0;
}

void VideoEncoder::CheckLocalOutputSpoolHealth() {
    if (outputSink.SpoolExhausted() || outputSink.IsSpooling()) {
        outputSpoolDegraded.store(true, std::memory_order_release);
    }
}

void VideoEncoder::RequestOutputFailure(const char* operation, int errorCode) {
    muxOutputErrorCount.fetch_add(1, std::memory_order_relaxed);
    if (liveOutput) {
        RequestLiveOutputFailure(operation, errorCode);
    } else {
        RequestLocalOutputFailure(operation, errorCode);
    }
}

void VideoEncoder::RequestLiveOutputFailure(const char* operation, int errorCode) {
    liveOutputFailed.store(true, std::memory_order_release);
    RequestLocalOutputFailure(operation, errorCode);
}

void VideoEncoder::RequestLocalOutputFailure(const char* operation, int errorCode) {
    DLL_Log("[VideoEncoder] Output IO error during %s: %d", operation ? operation : "unknown", errorCode);
}

size_t VideoEncoder::ActiveQueueLimitBytes() const {
    return liveOutput ? liveQueueLimitBytes : MAX_QUEUE_BYTES;
}
