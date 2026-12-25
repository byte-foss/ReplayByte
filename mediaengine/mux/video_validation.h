#pragma once
#include <chrono>
#include <string>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace ce::mux {
// Confirm that the muxer actually committed playable video. A successful
// interleaved write can mean only that FFmpeg accepted a packet into a queue.
class FirstFrameCheck {
    AVCodecContext* decoder_ = nullptr;
    AVFrame* frame_ = nullptr;
public:
    FirstFrameCheck() = default;
    FirstFrameCheck(const FirstFrameCheck&) = delete;
    ~FirstFrameCheck() {
        av_frame_free(&frame_);
        avcodec_free_context(&decoder_);
    }
    bool Open(const AVCodecParameters* params) {
        const auto* codec = avcodec_find_decoder(params->codec_id);
        if (!codec) return false;
        decoder_ = avcodec_alloc_context3(codec);
        frame_ = av_frame_alloc();
        if (!decoder_ || !frame_ || avcodec_parameters_to_context(decoder_, params) < 0) return false;
        decoder_->thread_count = 1;
        decoder_->err_recognition = AV_EF_EXPLODE;
        return avcodec_open2(decoder_, codec, nullptr) >= 0;
    }
    bool Decode(const AVPacket* packet) {
        if (!decoder_ || avcodec_send_packet(decoder_, packet) < 0) return false;
        return avcodec_receive_frame(decoder_, frame_) == 0 && frame_->width > 0 && frame_->height > 0 &&
               !(frame_->flags & AV_FRAME_FLAG_CORRUPT) && !frame_->decode_error_flags;
    }
};

inline bool HasPlayableVideo(const std::string& path) {
    using Clock = std::chrono::steady_clock;
    auto deadline = Clock::now() + std::chrono::seconds(4);
    AVFormatContext* in = avformat_alloc_context();
    if (!in) return false;
    in->interrupt_callback = {[](void* ptr) -> int {
        return Clock::now() > *static_cast<Clock::time_point*>(ptr);
    }, &deadline};
    AVDictionary* options = nullptr;
    av_dict_set(&options, "protocol_whitelist", "file", 0);
    const int opened = avformat_open_input(&in, path.c_str(), nullptr, &options);
    av_dict_free(&options);
    if (opened < 0) return false;
    bool ok = false;
    AVPacket* packet = av_packet_alloc();
    for (unsigned i = 0; packet && i < in->nb_streams; ++i) {
        auto* params = in->streams[i]->codecpar;
        if (params->codec_type != AVMEDIA_TYPE_VIDEO) continue;
        FirstFrameCheck check;
        if (!check.Open(params)) break;
        bool key = false;
        for (int n = 0; n < 512 && Clock::now() < deadline && av_read_frame(in, packet) >= 0; ++n) {
            if (packet->stream_index == static_cast<int>(i) && packet->size > 0) {
                key |= (packet->flags & AV_PKT_FLAG_KEY) != 0;
                if (key) ok = check.Decode(packet);
            }
            av_packet_unref(packet);
            if (ok) break;
        }
        if (!ok && key) ok = check.Decode(nullptr);
        break;
    }
    av_packet_free(&packet);
    avformat_close_input(&in);
    return ok;
}
} // namespace ce::mux
