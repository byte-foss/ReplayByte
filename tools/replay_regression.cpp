#include "common/ipc/replay_session.h"
#include "mediaengine/mux/replay_buffer.h"
#include "mediaengine/mux/replay_recording.h"
#include "mediaengine/mux/video_validation.h"
#include <cassert>
#ifdef NDEBUG
#error Run the replay regression test with assertions enabled
#endif
#include <cstdio>
// Run in an empty scratch directory with a 16 s, 30 fps H.264/AAC source.mp4 (GOP 60).
// Compile with replay_buffer.cpp and link avformat, avcodec and avutil. Keep assertions enabled.
int main() {
    // Packet clones share one 1 MiB payload, even though the ring accounts for each packet.
    {
        ce::mux::ReplayRingBuffer test;
        AVPacket* packet=av_packet_alloc();
        assert(packet && av_new_packet(packet, 1024*1024)==0);
        packet->stream_index=0;
        packet->flags=AV_PKT_FLAG_KEY;
        for (int cap : {0, 64}) {
            test.Clear();
            test.Configure(10,cap);
            for (int i=0; i<160; ++i) {
                packet->pts=packet->dts=i;
                test.PushPacket(packet, AVRational{1,10},0);
            }
            const auto bytes=test.BufferedBytes();
            if (cap) assert(bytes>0 && bytes<=64ull*1024*1024);
            else assert(bytes>=100ull*1024*1024 && bytes<105ull*1024*1024);
        }
        av_packet_free(&packet);
    }
    const auto name = std::wstring(L"Local\\GF_Replay_Test_") + std::to_wstring(GetCurrentProcessId());
    ce::replay::Channel control(name.c_str()), writer(name.c_str()), runtime(name.c_str());
    assert(control.Open(true));
    control.Reset();
    control.Set(ce::replay::Requested);
    assert(writer.Claim() && runtime.Open());
    assert(!runtime.Claim() && !writer.WantsFile());
    AVFormatContext *in = nullptr;
    assert(avformat_open_input(&in, "source.mp4", nullptr, nullptr) >= 0);
    assert(avformat_find_stream_info(in, nullptr) >= 0);
    ce::mux::ReplayRingBuffer ring;
    ring.Configure(30, 128);
    AVFormatContext *source = nullptr;
    assert(avformat_alloc_output_context2(&source, nullptr, "matroska", nullptr) >= 0);
    for (unsigned i = 0; i < in->nb_streams; i++) {
        auto *dst = avformat_new_stream(source, nullptr);
        assert(dst && avcodec_parameters_copy(dst->codecpar, in->streams[i]->codecpar) >= 0);
        dst->codecpar->codec_tag = 0;
        dst->time_base = in->streams[i]->time_base;
    }
    assert(avio_open_dyn_buf(&source->pb) >= 0);
    assert(avformat_write_header(source, nullptr) >= 0);
    uint8_t *header = nullptr;
    assert(avio_close_dyn_buf(source->pb, &header) >= 0);
    source->pb = nullptr;
    av_free(header);
    ring.CaptureStreams(source, 0);
    ce::mux::ReplayRecording mux;
    auto *pkt = av_packet_alloc();
    int frames = 0, files = 0;
    while (av_read_frame(in, pkt) >= 0) {
        const auto base = source->streams[pkt->stream_index]->time_base;
        av_packet_rescale_ts(pkt, in->streams[pkt->stream_index]->time_base, base);
        if (pkt->stream_index == 0) {
            if (frames == 60 || frames == 150 || frames == 240 || frames == 330)
                InterlockedXor(&runtime->wantFile, 1);
            ++frames;
        }
        ring.PushPacket(pkt, base, 0);
        if (writer.WantsFile() && !mux.Active() && pkt->stream_index == 0 && (pkt->flags & AV_PKT_FLAG_KEY)) {
            assert(mux.Open(source, pkt, ++files == 1 ? "one.mkv" : "two.mkv", false, {}));
        }
        if (!writer.WantsFile() && mux.Active()) {
            assert(mux.Close() && ring.Ready());
            assert(ring.SaveToFile(files == 1 ? "after1.mkv" : "after2.mkv", "mkv"));
        }
        if (frames == 120 && pkt->stream_index == 0) {
            assert(mux.Active());
            assert(ring.SaveToFile("during.mkv", "mkv"));
        }
        if (mux.Active())
            assert(mux.Write(pkt, base));
        else
            av_packet_unref(pkt);
    }
    assert(files == 2 && frames == 480 && !mux.Active());
    assert(ring.SaveToFile("replay.mkv", "mkv"));
    assert(ring.SaveToFile("clip.mp4", "mp4"));
    av_packet_free(&pkt);
    avformat_free_context(source);
    avformat_close_input(&in);
    for (const auto &expected : {std::pair{"one.mkv", 90}, std::pair{"two.mkv", 90}, std::pair{"during.mkv", 120},
                                 std::pair{"after1.mkv", 151}, std::pair{"after2.mkv", 331},
                                 std::pair{"replay.mkv", 480}, std::pair{"clip.mp4", 480}}) {
        assert(ce::mux::HasPlayableVideo(expected.first));
        assert(avformat_open_input(&in, expected.first, nullptr, nullptr) >= 0);
        assert(avformat_find_stream_info(in, nullptr) >= 0);
        const int video = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        const int audio = av_find_best_stream(in, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        assert(video >= 0 && audio >= 0);
        pkt = av_packet_alloc();
        int count = 0, audioCount = 0;
        while (av_read_frame(in, pkt) >= 0) {
            if (pkt->stream_index == video) {
                if (!count)
                    assert(pkt->flags & AV_PKT_FLAG_KEY);
                ++count;
            }
            if (pkt->stream_index == audio)
                ++audioCount;
            av_packet_unref(pkt);
        }
        assert(count == expected.second && audioCount > 0);
        av_packet_free(&pkt);
        avformat_close_input(&in);
    }
    writer.End();
    assert(control.Read()==ce::replay::Ended && !runtime.WantsFile() && !runtime->ready);
    assert(!runtime.Claim());
    control.Reset();
    assert(writer.Read()==ce::replay::Idle);
    puts("PASS two recording cycles, continuous replay and source teardown");
}
