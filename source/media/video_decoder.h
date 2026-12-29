// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>
#include <string>

#include "media/frame.h"

struct AVCodecParameters;
struct AVPacket;
struct AVRational;

namespace mnx::media {
enum class DecodeStatus { Ok, Again, End, Error };

// Turns H.264 packets into pictures. It draws nothing and knows nothing of time: Clip reads the file, Player keeps
// the clock and the interface draws.
class VideoDecoder {
public:
    virtual ~VideoDecoder() = default;
    virtual const char* name() const = 0;
    // `timeBase` is the one of the packets' timestamps.
    virtual bool open(const AVCodecParameters& codec, AVRational timeBase, double fps, std::string& error) = 0;
    virtual DecodeStatus send(const AVPacket* packet) = 0;     // null: no more packets. Again: receive first
    virtual DecodeStatus receive(VideoFrame& frame) = 0;       // frame.pts is set, timeline is not
    virtual bool flush() = 0;                                  // before a seek, and after End
};

std::unique_ptr<VideoDecoder> makeSoftwareDecoder();
// Null where the platform has none.
std::unique_ptr<VideoDecoder> makeHardwareDecoder();
}  // namespace mnx::media
