// A made-up decoder with the interface that MuseNX2 uses. It gives a grey picture for each sample, and keeps count.
#pragma once
#include <deque>
#include <set>
#include <vector>
#include "switch.h"
enum { ViddecCodec_H264, ViddecTilingMode_PitchLinear, VIDDEC_MAX_IMAGES = 8, VIDEO_DECODER_MAX_FRAME_RATE = 240 };
struct VideoDecoderConfig { u32 codec, width, height, frame_rate, tiling, image_count; const void* codec_config; size_t codec_config_size; };
struct VideoFrame { u32 width, height; const u8* planes[2]; u32 pitches[2]; s64 timestamp_ns; u32 slot; bool end_of_stream; };
struct FakeState { std::deque<std::pair<s64, bool>> in; std::set<u32> held; std::vector<u8> grey; u32 w, h; };
struct VideoDecoder { FakeState* s; };
inline int fakeOpen = 0, fakeHeldAtClose = 0, fakeMostHeld = 0;
inline Result videoDecoderCreate(VideoDecoder* d, const VideoDecoderConfig* c) { d->s = new FakeState; d->s->w = c->width, d->s->h = c->height; d->s->grey.assign(size_t(c->width) * c->height * 2, 128); fakeOpen++; return 0; }
inline Result videoDecoderSubmit(VideoDecoder* d, const void*, size_t, s64 ns, bool last, u64) { if (d->s->in.size() > 5) return FakeTimedOut; d->s->in.push_back({ns, last}); return 0; }
inline Result videoDecoderGetFrame(VideoDecoder* d, VideoFrame* f, u64) {
    FakeState& s = *d->s; if (s.in.empty() || s.held.size() >= VIDDEC_MAX_IMAGES) return FakeTimedOut; u32 k = 0; while (s.held.count(k)) k++; s.held.insert(k); if (int(s.held.size()) > fakeMostHeld) fakeMostHeld = int(s.held.size());
    *f = {s.w, s.h, {s.grey.data(), s.grey.data()}, {s.w, s.w}, s.in.front().first, k, s.in.front().second}; s.in.pop_front(); return 0; }
inline void videoDecoderReleaseFrame(VideoDecoder* d, VideoFrame* f) { d->s->held.erase(f->slot); }
inline Result videoDecoderFlush(VideoDecoder* d) { d->s->in.clear(); return 0; }
inline void videoDecoderClose(VideoDecoder* d) { fakeHeldAtClose += int(d->s->held.size()); fakeOpen--; delete d->s; }
