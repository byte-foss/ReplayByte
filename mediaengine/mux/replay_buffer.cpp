#include "mediaengine/mux/video_validation.h"
#include "replay_buffer.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace ce::mux {
namespace {

int64_t PacketPtsUs(const AVPacket* pkt, AVRational tb) {
    if (!pkt)
        return 0;
    const int64_t ts = (pkt->pts != AV_NOPTS_VALUE) ? pkt->pts : pkt->dts;
    if (ts == AV_NOPTS_VALUE)
        return 0;
    return av_rescale_q(ts, tb, AVRational{1, 1000000});
}

}

ReplayRingBuffer::~ReplayRingBuffer() {
    Clear();
}

void ReplayRingBuffer::Configure(int durationSeconds, int maxMemoryMb) {
    const int clampedDuration = std::clamp(durationSeconds, 10, 300);
    const int clampedMb = std::clamp(maxMemoryMb, 64, 4096);
    std::lock_guard<std::mutex> lock(mutex_);
    durationSeconds_.store(clampedDuration, std::memory_order_relaxed);
    maxMemoryBytes_ = maxMemoryMb == 0 ? SIZE_MAX : static_cast<size_t>(clampedMb) * 1024ull * 1024ull;
}

void ReplayRingBuffer::ClearLocked() {
    for (auto& e : entries_) {
        if (e.pkt)
            av_packet_free(&e.pkt);
    }
    entries_.clear();
    for (auto& [idx, meta] : streams_) {
        if (meta.codecpar)
            avcodec_parameters_free(&meta.codecpar);
    }
    streams_.clear();
    videoStreamIndex_ = -1;
    ready_.store(false, std::memory_order_release);
    currentBytes_.store(0, std::memory_order_relaxed);
}

void ReplayRingBuffer::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    ClearLocked();
}

void ReplayRingBuffer::CaptureStreams(const AVFormatContext* fmtCtx, int primaryVideoStreamIndex) {
    if (!fmtCtx)
        return;
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& [idx, meta] : streams_) {
        if (meta.codecpar)
            avcodec_parameters_free(&meta.codecpar);
    }
    streams_.clear();
    videoStreamIndex_ = primaryVideoStreamIndex;
    for (unsigned int i = 0; i < fmtCtx->nb_streams; ++i) {
        const AVStream* st = fmtCtx->streams[i];
        if (!st || !st->codecpar)
            continue;
        StreamMeta meta;
        meta.codecpar = avcodec_parameters_alloc();
        if (meta.codecpar && avcodec_parameters_copy(meta.codecpar, st->codecpar) >= 0) {
            meta.codecpar->codec_tag = 0;
            meta.timeBase = st->time_base;
            meta.mediaType = st->codecpar->codec_type;
            streams_.emplace(static_cast<int>(i), meta);
        } else if (meta.codecpar) {
            avcodec_parameters_free(&meta.codecpar);
        }
    }
}

void ReplayRingBuffer::TrimLocked(int64_t latestVideoPtsUs) {
    const int64_t windowUs = static_cast<int64_t>(durationSeconds_.load(std::memory_order_relaxed)) * 1000000ll;
    const int64_t minAllowedUs = latestVideoPtsUs - windowUs;

    auto findNextKeyframeAfterFront = [&](size_t startIdx) -> size_t {
        for (size_t i = startIdx; i < entries_.size(); ++i) {
            if (entries_[i].streamIndex == videoStreamIndex_ && (entries_[i].pkt->flags & AV_PKT_FLAG_KEY) != 0) {
                return i;
            }
        }
        return std::string::npos;
    };

    while (entries_.size() > 1) {
        size_t firstKey = findNextKeyframeAfterFront(0);
        if (firstKey == std::string::npos)
            break;
        size_t nextKey = findNextKeyframeAfterFront(firstKey + 1);
        if (nextKey == std::string::npos)
            break;

        const bool overTime = (entries_[nextKey].ptsUs < minAllowedUs);
        const bool overBytes = (currentBytes_.load(std::memory_order_relaxed) > maxMemoryBytes_);
        if (!overTime && !overBytes)
            break;

        const int64_t cutoffPtsUs = entries_[nextKey].ptsUs;
        // Only the prefix can expire. Keep audio already ahead of the next keyframe.
        size_t kept = 0;
        for (size_t i = 0; i < nextKey; ++i) {
            const bool drop = entries_[i].streamIndex == videoStreamIndex_ || entries_[i].ptsUs < cutoffPtsUs;
            if (drop) {
                currentBytes_.fetch_sub(entries_[i].payloadBytes, std::memory_order_relaxed);
                av_packet_free(&entries_[i].pkt);
            } else {
                if (kept != i)
                    entries_[kept] = entries_[i];
                ++kept;
            }
        }
        entries_.erase(entries_.begin() + static_cast<ptrdiff_t>(kept),
                       entries_.begin() + static_cast<ptrdiff_t>(nextKey));
    }
}

void ReplayRingBuffer::PushPacket(const AVPacket* packet, AVRational streamTimeBase, int videoStreamIndex) {
    if (!packet || packet->size <= 0)
        return;

    AVPacket* clone = av_packet_clone(packet);
    if (!clone)
        return;

    const int64_t ptsUs = PacketPtsUs(clone, streamTimeBase);
    const size_t bytes = static_cast<size_t>(clone->size) + sizeof(AVPacket);

    std::lock_guard<std::mutex> lock(mutex_);
    if (videoStreamIndex_ < 0)
        videoStreamIndex_ = videoStreamIndex;
    entries_.push_back(Entry{clone, clone->stream_index, ptsUs, bytes});
    if (clone->stream_index == videoStreamIndex && (clone->flags & AV_PKT_FLAG_KEY))
        ready_.store(true, std::memory_order_release);
    currentBytes_.fetch_add(bytes, std::memory_order_relaxed);
    if (clone->stream_index == videoStreamIndex || BufferedBytes() > maxMemoryBytes_ ||
        (maxMemoryBytes_ == SIZE_MAX && ptsUs - entries_.front().ptsUs > (durationSeconds_.load() + 15LL)*1000000)) {
        TrimLocked(ptsUs);
        // Missing keyframes or audio-only stalls must not bypass the byte limit.
        // Keep stream metadata so the next keyframe can start a new clip.
        const bool stalled = maxMemoryBytes_ == SIZE_MAX && !entries_.empty() &&
            ptsUs - entries_.front().ptsUs > (durationSeconds_.load(std::memory_order_relaxed) + 15LL)*1000000;
        if (BufferedBytes() > maxMemoryBytes_ || stalled) {
            for (auto& e : entries_)
                av_packet_free(&e.pkt);
            entries_.clear();
            ready_.store(false, std::memory_order_release);
            currentBytes_.store(0, std::memory_order_relaxed);
        }
    }
}

bool ReplayRingBuffer::SaveToFile(const std::string& outputPath, const std::string& containerName,
                                  std::string* errorOut) const {
    auto fail = [&](const std::string& msg) {
        if (errorOut)
            *errorOut = msg;
        return false;
    };

    struct ClonedMeta {
        int sourceIndex = -1;
        AVCodecParameters* codecpar = nullptr;
        AVRational timeBase{1, 1000};
    };
    struct ClonedPkt {
        AVPacket* pkt = nullptr;
        int sourceIndex = -1;
        int64_t ptsUs = 0;
    };

    std::vector<ClonedMeta> metas;
    std::vector<ClonedPkt> pkts;
    int primaryVideoIdx = -1;
    int64_t startPtsUs = 0;
    int64_t decodeOriginUs = 0;
    bool snapshotFailed = false;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (entries_.empty() || streams_.empty())
            return fail("Instant Replay buffer is empty");

        primaryVideoIdx = videoStreamIndex_;
        size_t firstKey = std::string::npos;
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (entries_[i].streamIndex == primaryVideoIdx && entries_[i].pkt &&
                (entries_[i].pkt->flags & AV_PKT_FLAG_KEY) != 0) {
                firstKey = i;
                startPtsUs = entries_[i].ptsUs;
                decodeOriginUs = startPtsUs;
                const auto meta = streams_.find(primaryVideoIdx);
                if (meta == streams_.end())
                    return fail("Replay video stream metadata unavailable");
                if (entries_[i].pkt->dts != AV_NOPTS_VALUE)
                    decodeOriginUs = av_rescale_q(entries_[i].pkt->dts, meta->second.timeBase, AVRational{1, 1000000});
                break;
            }
        }
        if (firstKey == std::string::npos)
            return fail("Instant Replay buffer has no keyframe yet");

        metas.reserve(streams_.size());
        for (const auto& [idx, m] : streams_) {
            AVCodecParameters* cp = avcodec_parameters_alloc();
            if (cp && avcodec_parameters_copy(cp, m.codecpar) >= 0) {
                metas.push_back(ClonedMeta{idx, cp, m.timeBase});
            } else {
                avcodec_parameters_free(&cp);
                snapshotFailed = true;
                break;
            }
        }

        pkts.reserve(entries_.size());
        for (size_t i = 0; !snapshotFailed && i < entries_.size(); ++i) {
            const Entry& e = entries_[i];
            if (!e.pkt || e.ptsUs < startPtsUs)
                continue;
            if (e.streamIndex == primaryVideoIdx && i < firstKey)
                continue;
            AVPacket* c = av_packet_clone(e.pkt);
            if (c)
                pkts.push_back(ClonedPkt{c, e.streamIndex, e.ptsUs});
            else
                snapshotFailed = true;
        }
    }

    auto cleanup = [&]() {
        for (auto& m : metas)
            if (m.codecpar)
                avcodec_parameters_free(&m.codecpar);
        for (auto& p : pkts)
            if (p.pkt)
                av_packet_free(&p.pkt);
    };

    if (snapshotFailed) {
        cleanup();
        return fail("Insufficient memory for a complete replay snapshot");
    }
    if (pkts.empty()) {
        cleanup();
        return fail("Instant Replay snapshot had no packets");
    }

    AVFormatContext* outCtx = nullptr;
    const char* fmtName = (containerName == "mp4") ? "mp4" : "matroska";
    if (avformat_alloc_output_context2(&outCtx, nullptr, fmtName, outputPath.c_str()) < 0 || !outCtx) {
        cleanup();
        return fail("Failed to allocate replay muxer context");
    }

    std::unordered_map<int, int> outStreamMap;
    std::unordered_map<int, AVRational> srcTbMap;
    for (const auto& m : metas) {
        AVStream* st = avformat_new_stream(outCtx, nullptr);
        if (!st || avcodec_parameters_copy(st->codecpar, m.codecpar) < 0) {
            avformat_free_context(outCtx);
            cleanup();
            return fail("Failed to create replay stream");
        }
        st->time_base = m.timeBase;
        outStreamMap[m.sourceIndex] = st->index;
        srcTbMap[m.sourceIndex] = m.timeBase;
    }

    if (!(outCtx->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&outCtx->pb, outputPath.c_str(), AVIO_FLAG_WRITE) < 0) {
            avformat_free_context(outCtx);
            cleanup();
            return fail("Failed to open replay file for writing");
        }
    }

    if (avformat_write_header(outCtx, nullptr) < 0) {
        if (!(outCtx->oformat->flags & AVFMT_NOFILE))
            avio_closep(&outCtx->pb);
        avformat_free_context(outCtx);
        cleanup();
        return fail("Failed to write replay header");
    }

    for (auto& cp : pkts) {
        auto it = outStreamMap.find(cp.sourceIndex);
        if (it == outStreamMap.end()) {
            av_packet_free(&cp.pkt);
            continue;
        }
        const int dstIdx = it->second;
        const AVRational srcTb = srcTbMap[cp.sourceIndex];
        const AVRational dstTb = outCtx->streams[dstIdx]->time_base;
        // Keep distinct decode timestamps for B-frames preceding the first PTS.
        const int64_t offsetInSrc = av_rescale_q(decodeOriginUs, AVRational{1, 1000000}, srcTb);

        if (cp.pkt->pts != AV_NOPTS_VALUE)
            cp.pkt->pts = std::max<int64_t>(0, cp.pkt->pts - offsetInSrc);
        if (cp.pkt->dts != AV_NOPTS_VALUE)
            cp.pkt->dts = std::max<int64_t>(0, cp.pkt->dts - offsetInSrc);
        av_packet_rescale_ts(cp.pkt, srcTb, dstTb);
        cp.pkt->stream_index = dstIdx;
        cp.pkt->pos = -1;
        const int writeRet = av_interleaved_write_frame(outCtx, cp.pkt);
        av_packet_free(&cp.pkt);
        if (writeRet < 0) {
            if (!(outCtx->oformat->flags & AVFMT_NOFILE))
                avio_closep(&outCtx->pb);
            avformat_free_context(outCtx);
            cleanup();
            return fail("Failed writing replay packet");
        }
    }

    const int trailerRet = av_write_trailer(outCtx);
    const int closeRet = (outCtx->oformat->flags & AVFMT_NOFILE) ? 0 : avio_closep(&outCtx->pb);
    avformat_free_context(outCtx);
    for (auto& m : metas)
        if (m.codecpar)
            avcodec_parameters_free(&m.codecpar);

    if (trailerRet < 0)
        return fail("Failed to finalize replay container");
    if (closeRet < 0)
        return fail("Failed to flush replay file to storage");
    if (!HasPlayableVideo(outputPath))
        return fail("No decodable video frame in replay file");
    return true;
}

}
