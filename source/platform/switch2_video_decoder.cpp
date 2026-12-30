// MuseNX2 — SPDX-License-Identifier: MIT
// H.264 with the console's decoder, over libounce's VideoDecoder (switch2/video/decoder.h). It is experimental: it
// follows libounce's documented interface and is not yet verified on a console, so Clip goes back to FFmpeg at the
// same picture whenever anything here fails.
#ifdef __SWITCH2__
#include <switch.h>
#include <switch2/video/decoder.h>

#include <SDL2/SDL_stdinc.h>
#include <cstring>
#include <vector>

#include "core/log.h"
#include "core/sync.h"
#include "media/video_decoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
}

namespace mnx::media {
namespace {
constexpr u64 kFrameWaitNs = 4'000'000;     // for a picture, before giving more input
constexpr int kMostWaits = 250;             // one second with no progress is a failure
constexpr u32 kImages = VIDDEC_MAX_IMAGES;  // the decoder stops when they are all held
constexpr int kMostLent = int(kImages) - 3;  // how many the queue may keep as they are; the rest are copied

// The decoder and its pictures. A picture that is lent goes to the texture with no copy, and is given back from the
// thread that draws: here it only waits, and the decoder's own thread returns it. The last one that is out closes it all.
struct Core {
    ::VideoDecoder decoder{};
    bool open = false;
    Mutex mutex;
    std::vector<::VideoFrame> back;  // under the mutex, as `lent`
    int lent = 0;
    // Every picture goes back before it closes: libounce asks for it, and the console's video service may wait for the ones
    // that are missing.
    ~Core() {
        if (!open) return;
        reclaim();
        videoDecoderClose(&decoder);
    }
    void reclaim() {  // from the decoder's thread
        std::vector<::VideoFrame> all;
        {
            Lock lock(mutex);
            all.swap(back);
        }
        for (::VideoFrame& f : all) videoDecoderReleaseFrame(&decoder, &f);
    }
    int out() {
        Lock lock(mutex);
        return lent;
    }
};

class HardwareDecoder final : public VideoDecoder {
public:
    ~HardwareDecoder() override {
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
        config.image_count = kImages;
        config.codec_config = annexB_->par_out->extradata;
        config.codec_config_size = size_t(annexB_->par_out->extradata_size);
        Result rc = videoDecoderCreate(&core_->decoder, &config);
        if (R_FAILED(rc)) return fail(error, "videoDecoderCreate", rc);
        core_->open = true;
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
        core_->reclaim();
        ::VideoFrame picture;
        Result rc = videoDecoderGetFrame(&core_->decoder, &picture, draining_ ? kFrameWaitNs : 0);
        if (R_FAILED(rc)) {
            if (rc != KERNELRESULT(TimedOut)) return log("videoDecoderGetFrame", rc);
            if (!draining_) return DecodeStatus::Again;
            if (++waits_ > kMostWaits) return DecodeStatus::Error;
            return DecodeStatus::Again;
        }
        waits_ = 0;
        const bool last = picture.end_of_stream;
        // The last ones of the clip are copied: the decoder is emptied before the next turn, and nothing may be out then.
        const bool lend = !draining_ && core_->out() < kMostLent;
        const bool ok = lend ? hand(picture, out) : copy(picture, out);
        if (!lend || !ok) videoDecoderReleaseFrame(&core_->decoder, &picture);
        ended_ = last;
        return ok ? DecodeStatus::Ok : last ? DecodeStatus::End : DecodeStatus::Error;
    }

    bool flush() override {
        av_bsf_flush(annexB_);
        av_packet_unref(packet_);
        held_ = draining_ = ended_ = false;
        waits_ = 0;
        for (int i = 0; i < 400 && core_->out() > 0; i++) SDL_Delay(5);  // those that are out are on their way to the screen
        core_->reclaim();
        Result rc = videoDecoderFlush(&core_->decoder);
        if (R_FAILED(rc)) log("videoDecoderFlush", rc);
        return R_SUCCEEDED(rc);
    }

private:
    DecodeStatus submit(bool last) {
        core_->reclaim();
        s64 ns = packet_->pts == AV_NOPTS_VALUE ? 0 : s64(double(packet_->pts) * timeBase_ * 1e9);
        Result rc = videoDecoderSubmit(&core_->decoder, packet_->data, size_t(packet_->size), ns, last, 0);
        if (rc == KERNELRESULT(TimedOut)) return ++waits_ > kMostWaits * 8 ? DecodeStatus::Error : DecodeStatus::Again;
        if (R_FAILED(rc)) return log("videoDecoderSubmit", rc);
        av_packet_unref(packet_);
        held_ = false;
        waits_ = 0;
        return DecodeStatus::Ok;
    }

    static bool whole(const ::VideoFrame& in) { return in.planes[0] && in.planes[1] && in.width && in.height; }

    bool hand(const ::VideoFrame& in, VideoFrame& out) {
        if (!whole(in)) return false;
        out = {};
        out.width = int(in.width), out.height = int(in.height);
        out.format = PixelFormat::Nv12;
        out.plane[0] = in.planes[0], out.plane[1] = in.planes[1];
        out.stride[0] = int(in.pitches[0]), out.stride[1] = int(in.pitches[1]);
        out.pts = double(in.timestamp_ns) / 1e9;
        {
            Lock lock(core_->mutex);
            core_->lent++;
        }
        out.owner = std::shared_ptr<void>(static_cast<void*>(core_.get()), [core = core_, in](void*) {
            Lock lock(core->mutex);
            core->lent--;
            core->back.push_back(in);
        });
        return true;
    }

    static bool copy(const ::VideoFrame& in, VideoFrame& out) {
        if (!whole(in)) return false;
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

    std::shared_ptr<Core> core_ = std::make_shared<Core>();
    AVBSFContext* annexB_ = nullptr;
    AVPacket* packet_ = nullptr;
    double timeBase_ = 0;
    int waits_ = 0;
    bool held_ = false, draining_ = false, ended_ = false;
};
}  // namespace

std::unique_ptr<VideoDecoder> makeHardwareDecoder() { return std::make_unique<HardwareDecoder>(); }
}  // namespace mnx::media
#endif
