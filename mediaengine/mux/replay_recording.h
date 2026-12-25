#pragma once

#include "crash_safe_muxing.h"
#include <string>

namespace ce::mux {
// Used only by the packet writer. Input packets already have the encoder's
// timestamps and codec configuration. Each file gets its own zero point.
class ReplayRecording {
    AVFormatContext* output_ = nullptr;
    int64_t origin_ = 0;
    AVRational originBase_{1, 1};
    bool header_ = false;
    bool failed_ = false;

public:
    ReplayRecording() = default;
    ReplayRecording(const ReplayRecording&) = delete;
    ReplayRecording& operator=(const ReplayRecording&) = delete;
    ~ReplayRecording() { Close(); }
    bool Active() const { return header_; }

    bool Open(const AVFormatContext* source, const AVPacket* key, const std::string& path,
              bool fragmented, AVIOInterruptCB interrupt) {
        if (output_ || !source || !key || !(key->flags & AV_PKT_FLAG_KEY) ||
            key->stream_index < 0 || static_cast<unsigned>(key->stream_index) >= source->nb_streams)
            return false;
        origin_ = key->dts == AV_NOPTS_VALUE ? key->pts : key->dts;
        if (origin_ == AV_NOPTS_VALUE) return false;
        originBase_ = source->streams[key->stream_index]->time_base;
        failed_ = false;
        if (avformat_alloc_output_context2(&output_, source->oformat, nullptr, path.c_str()) < 0 || !output_)
            return false;
        output_->interrupt_callback = interrupt;
        for (unsigned i = 0; i < source->nb_streams; ++i) {
            const auto* src = source->streams[i];
            auto* dst = avformat_new_stream(output_, nullptr);
            if (!dst || avcodec_parameters_copy(dst->codecpar, src->codecpar) < 0 ||
                av_dict_copy(&dst->metadata, src->metadata, 0) < 0)
                return false;
            dst->time_base = src->time_base;
            dst->avg_frame_rate = src->avg_frame_rate;
            dst->disposition = src->disposition;
        }
        if (!ce::media::ApplyCrashSafeMuxing(output_, fragmented) ||
            avio_open2(&output_->pb, path.c_str(), AVIO_FLAG_WRITE, &output_->interrupt_callback, nullptr) < 0 ||
            avformat_write_header(output_, nullptr) < 0)
            return false;
        header_ = true;
        return true;
    }

    // Consumes the packet, just like av_interleaved_write_frame.
    bool Write(AVPacket* pkt, AVRational sourceBase) {
        if (!header_ || pkt->stream_index < 0 || static_cast<unsigned>(pkt->stream_index) >= output_->nb_streams) {
            av_packet_unref(pkt);
            failed_ = true;
            return false;
        }
        const auto offset = av_rescale_q(origin_, originBase_, sourceBase);
        const auto stamp = pkt->dts == AV_NOPTS_VALUE ? pkt->pts : pkt->dts;
        if (stamp != AV_NOPTS_VALUE && stamp < offset) {
            av_packet_unref(pkt);
            return true;
        }
        if (pkt->pts != AV_NOPTS_VALUE) pkt->pts -= offset;
        if (pkt->dts != AV_NOPTS_VALUE) pkt->dts -= offset;
        av_packet_rescale_ts(pkt, sourceBase, output_->streams[pkt->stream_index]->time_base);
        pkt->pos = -1;
        failed_ = av_interleaved_write_frame(output_, pkt) < 0 || output_->pb->error < 0;
        return !failed_;
    }

    bool Close() {
        if (!output_) return false;
        const bool trailer = header_ && av_write_trailer(output_) >= 0;
        const bool closed = output_->pb && avio_closep(&output_->pb) >= 0;
        avformat_free_context(output_);
        output_ = nullptr;
        header_ = false;
        return trailer && closed && !failed_;
    }
};
} // namespace ce::mux
