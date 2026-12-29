// MuseNX2 — SPDX-License-Identifier: MIT
#include "audio/resampler.h"

extern "C" {
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}

namespace mnx::audio {
Resampler::~Resampler() { swr_free(&swr_); }

bool Resampler::open(int inRate, int inChannels, int outRate, int outChannels) {
    swr_free(&swr_);
    if (inRate < 4000 || inRate > 192000 || outRate < 4000 || outRate > 192000 || inChannels < 1 || inChannels > 8 ||
        outChannels < 1 || outChannels > 2)
        return false;
    AVChannelLayout in{}, out{};
    av_channel_layout_default(&in, inChannels);
    av_channel_layout_default(&out, outChannels);
    int e = swr_alloc_set_opts2(&swr_, &out, AV_SAMPLE_FMT_S16, outRate, &in, AV_SAMPLE_FMT_S16, inRate, 0, nullptr);
    if (e < 0 || swr_init(swr_) < 0) {
        swr_free(&swr_);
        return false;
    }
    outChannels_ = outChannels;
    return true;
}

bool Resampler::convert(const int16_t* in, int frames, std::vector<int16_t>& out) {
    if (!swr_) return false;
    int most = swr_get_out_samples(swr_, frames);
    if (most < 0) return false;
    size_t old = out.size();
    out.resize(old + size_t(most) * size_t(outChannels_));
    uint8_t* to = reinterpret_cast<uint8_t*>(out.data() + old);
    const uint8_t* from = reinterpret_cast<const uint8_t*>(in);
    int n = most ? swr_convert(swr_, &to, most, in ? &from : nullptr, frames) : 0;
    out.resize(old + size_t(n > 0 ? n : 0) * size_t(outChannels_));
    return n >= 0;
}
}  // namespace mnx::audio
