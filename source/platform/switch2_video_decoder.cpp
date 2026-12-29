// MuseNX2 — SPDX-License-Identifier: MIT
// H.264 with the console's decoder, over libounce's VideoDecoder (switch2/video/decoder.h). It is experimental: it
// follows libounce's documented interface and is not yet verified on a console, so Clip goes back to FFmpeg at the
// same picture whenever anything here fails.
#ifdef __SWITCH2__
#include <switch.h>
#include <switch2/video/decoder.h>

#include <SDL2/SDL_stdinc.h>
#include <cstring>

#include "core/log.h"
#include "media/video_decoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
}

namespace mnx::media {
namespace {
constexpr u64 kFrameWaitNs = 4'000'000;     // for a picture, before giving more input
constexpr int kMostWaits = 250;             // one second with no progress is a failure

class HardwareDecoder final : public VideoDecoder {
public:
    ~HardwareDecoder() override {
        if (open_) videoDecoderClose(&decoder_);
        av_bsf_free(&annexB_);
        av_packet_free(&packet_);
    }

    const char* name() const override { return "libounce VideoDecoder"; }

    bool open(const AVCodecParameters& par, AVRational timeBase, double fps, std::string& error) override {
        const AVBitStreamFilter* filter = av_bsf_get_by_name("h264_mp4toannexb");
        packet_ = av_packet_alloc();
        if (!filter || !packet_ || av_bsf_alloc(filter, &annexB_) < 0 ||
            avcodec_parameters_copy(annexB_->par_in, &par) < 0) {
            error = "no Annex B filter";
            return false;
        }
        annexB_->time_base_in = timeBase;
        if (av_bsf_init(annexB_) < 0) {
            error = "the H.264 headers cannot be read";
            return false;
        }
        timeBase_ = av_q2d(timeBase);
        VideoDecoderConfig config{};
        config.codec = ViddecCodec_H264;
        config.width = u32(par.width);
        config.height = u32(par.height);
        config.frame_rate = fps > 0 && fps <= VIDEO_DECODER_MAX_FRAME_RATE ? u32(fps + 0.99) : 0;
        config.tiling = ViddecTilingMode_PitchLinear;
        config.codec_config = annexB_->par_out->extradata;
        config.codec_config_size = size_t(annexB_->par_out->extradata_size);
        Result rc = videoDecoderCreate(&decoder_, &config);
        if (R_FAILED(rc)) return fail(error, "videoDecoderCreate", rc);
        open_ = true;
        return true;
    }

    DecodeStatus send(const AVPacket* packet) override {
        if (!packet) {
            draining_ = true;
            return DecodeStatus::Ok;
        }
        // The sample before is given only now: the last one must say that it is the last.
        if (held_) {
            DecodeStatus s = submit(false);
            if (s != DecodeStatus::Ok) return s;
        }
        AVPacket* copy = av_packet_clone(packet);
        if (!copy) return DecodeStatus::Error;
        bool ok = av_bsf_send_packet(annexB_, copy) >= 0 && av_bsf_receive_packet(annexB_, packet_) >= 0;
        av_packet_free(&copy);
        held_ = ok;
        return ok ? DecodeStatus::Ok : DecodeStatus::Error;
    }

    DecodeStatus receive(VideoFrame& out) override {
        if (ended_) return DecodeStatus::End;
        if (draining_ && held_) {
            DecodeStatus s = submit(true);
            if (s == DecodeStatus::Error) return s;
        }
        ::VideoFrame picture;
        Result rc = videoDecoderGetFrame(&decoder_, &picture, draining_ ? kFrameWaitNs : 0);
        if (R_FAILED(rc)) {
            if (rc != KERNELRESULT(TimedOut)) return log("videoDecoderGetFrame", rc);
            if (!draining_) return DecodeStatus::Again;
            if (++waits_ > kMostWaits) return DecodeStatus::Error;
            return DecodeStatus::Again;
        }
        waits_ = 0;
        const bool last = picture.end_of_stream;
        const bool ok = copy(picture, out);
        videoDecoderReleaseFrame(&decoder_, &picture);
        ended_ = last;
        return ok ? DecodeStatus::Ok : last ? DecodeStatus::End : DecodeStatus::Error;
    }

    bool flush() override {
        av_bsf_flush(annexB_);
        av_packet_unref(packet_);
        held_ = draining_ = ended_ = false;
        waits_ = 0;
        Result rc = videoDecoderFlush(&decoder_);
        if (R_FAILED(rc)) log("videoDecoderFlush", rc);
        return R_SUCCEEDED(rc);
    }

private:
    DecodeStatus submit(bool last) {
        s64 ns = packet_->pts == AV_NOPTS_VALUE ? 0 : s64(double(packet_->pts) * timeBase_ * 1e9);
        Result rc = videoDecoderSubmit(&decoder_, packet_->data, size_t(packet_->size), ns, last, 0);
        if (rc == KERNELRESULT(TimedOut)) return ++waits_ > kMostWaits * 8 ? DecodeStatus::Error : DecodeStatus::Again;
        if (R_FAILED(rc)) return log("videoDecoderSubmit", rc);
        av_packet_unref(packet_);
        held_ = false;
        waits_ = 0;
        return DecodeStatus::Ok;
    }

    // The service has few pictures (4), and holding them stops the decoder: the queue keeps copies.
    static bool copy(const ::VideoFrame& in, VideoFrame& out) {
        if (!in.planes[0] || !in.planes[1] || !in.width || !in.height) return false;
        const size_t w = (in.width + 1) & ~1u, h = (in.height + 1) & ~1u;
        std::shared_ptr<u8[]> data(new u8[w * h * 3 / 2]);
        for (size_t y = 0; y < in.height; y++) std::memcpy(&data[y * w], in.planes[0] + y * in.pitches[0], in.width);
        for (size_t y = 0; y < in.height / 2; y++)
            std::memcpy(&data[(h + y) * w], in.planes[1] + y * in.pitches[1], in.width);
        out = {};
        out.width = int(in.width);
        out.height = int(in.height);
        out.format = PixelFormat::Nv12;
        out.plane[0] = data.get();
        out.plane[1] = data.get() + w * h;
        out.stride[0] = out.stride[1] = int(w);
        out.pts = double(in.timestamp_ns) / 1e9;
        out.owner = std::shared_ptr<void>(data, data.get());
        return true;
    }

    static DecodeStatus log(const char* call, Result rc) {
        logf("hardware decoder: %s failed: 0x%08x", call, unsigned(rc));
        return DecodeStatus::Error;
    }
    static bool fail(std::string& error, const char* call, Result rc) {
        char text[96];
        SDL_snprintf(text, sizeof text, "%s: 0x%08x", call, unsigned(rc));
        error = text;
        return false;
    }

    ::VideoDecoder decoder_{};
    AVBSFContext* annexB_ = nullptr;
    AVPacket* packet_ = nullptr;
    double timeBase_ = 0;
    int waits_ = 0;
    bool open_ = false, held_ = false, draining_ = false, ended_ = false;
};
}  // namespace

std::unique_ptr<VideoDecoder> makeHardwareDecoder() { return std::make_unique<HardwareDecoder>(); }
}  // namespace mnx::media
#endif
