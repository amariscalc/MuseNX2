// MuseNX2 — SPDX-License-Identifier: MIT
// H.264 with FFmpeg on the CPU.
#include "media/video_decoder.h"

#include <atomic>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace mnx::media {
namespace {
class SoftwareDecoder final : public VideoDecoder {
public:
    ~SoftwareDecoder() override {
        sws_freeContext(sws_);
        av_frame_free(&frame_);
        avcodec_free_context(&codec_);
    }

    const char* name() const override { return "FFmpeg H.264"; }

    bool open(const AVCodecParameters& par, AVRational timeBase, double, std::string& error) override {
        const AVCodec* codec = avcodec_find_decoder(par.codec_id);
        codec_ = codec ? avcodec_alloc_context3(codec) : nullptr;
        frame_ = av_frame_alloc();
        if (!codec_ || !frame_ || avcodec_parameters_to_context(codec_, &par) < 0) {
            error = "no H.264 decoder";
            return false;
        }
        // One thread for each room: the rooms already share the cores (see platform::enterWorker).
        codec_->thread_count = 1;
        codec_->pkt_timebase = timeBase;
        timeBase_ = av_q2d(timeBase);
        if (avcodec_open2(codec_, codec, nullptr) < 0) {
            error = "the H.264 decoder does not open";
            return false;
        }
        return true;
    }

    DecodeStatus send(const AVPacket* packet) override { return status(avcodec_send_packet(codec_, packet)); }

    DecodeStatus receive(VideoFrame& out) override {
        int e = avcodec_receive_frame(codec_, frame_);
        if (e < 0) return status(e);
        AVFrame* f = av_frame_alloc();
        if (!f) return DecodeStatus::Error;
        std::shared_ptr<void> owner(f, [](void* p) {
            AVFrame* q = static_cast<AVFrame*>(p);
            av_frame_free(&q);
        });
        const int64_t ts = frame_->best_effort_timestamp;
        const auto format = AVPixelFormat(frame_->format);
        if (format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P || format == AV_PIX_FMT_NV12)
            av_frame_move_ref(f, frame_);  // as it is: the GPU converts it
        else if (!convert(f))
            return DecodeStatus::Error;
        out = {};
        out.width = f->width;
        out.height = f->height;
        out.format = format == AV_PIX_FMT_NV12 ? PixelFormat::Nv12 : PixelFormat::Yuv420;
        for (int i = 0; i < 3; i++) {
            out.plane[i] = f->data[i];
            out.stride[i] = f->linesize[i];
        }
        out.pts = ts == AV_NOPTS_VALUE ? -1 : double(ts) * timeBase_;
        out.owner = std::move(owner);
        return DecodeStatus::Ok;
    }

    void setHurry(bool hurry) override { codec_->skip_frame = hurry ? AVDISCARD_NONREF : AVDISCARD_DEFAULT; }

    bool flush() override {
        avcodec_flush_buffers(codec_);
        return true;
    }

private:
    static DecodeStatus status(int e) {
        return e >= 0 ? DecodeStatus::Ok
               : e == AVERROR(EAGAIN) ? DecodeStatus::Again
               : e == AVERROR_EOF     ? DecodeStatus::End
                                      : DecodeStatus::Error;
    }

    // 4:2:2, 4:4:4 and 10-bit pictures become 4:2:0 of 8 bits.
    bool convert(AVFrame* to) {
        to->format = AV_PIX_FMT_YUV420P;
        to->width = frame_->width;
        to->height = frame_->height;
        sws_ = sws_getCachedContext(sws_, frame_->width, frame_->height, AVPixelFormat(frame_->format), to->width,
                                    to->height, AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
        bool ok = sws_ && av_frame_get_buffer(to, 0) >= 0 &&
                  sws_scale(sws_, frame_->data, frame_->linesize, 0, frame_->height, to->data, to->linesize) > 0;
        av_frame_unref(frame_);
        return ok;
    }

    AVCodecContext* codec_ = nullptr;
    AVFrame* frame_ = nullptr;
    SwsContext* sws_ = nullptr;
    double timeBase_ = 0;
};
}  // namespace

std::unique_ptr<VideoDecoder> makeSoftwareDecoder() { return std::make_unique<SoftwareDecoder>(); }

namespace {
std::atomic<int> failures{0};
}
void hardwareFailed() { failures++; }
int hardwareFailures() { return failures; }
std::unique_ptr<VideoDecoder> makeRoomHardwareDecoder() { return failures >= 2 ? nullptr : makeHardwareDecoder(); }

#ifndef __SWITCH2__
std::unique_ptr<VideoDecoder> makeHardwareDecoder() { return nullptr; }
#endif
}  // namespace mnx::media
