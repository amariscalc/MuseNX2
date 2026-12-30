// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/config.h"
#include "media/video_decoder.h"

struct AVCodecContext;
struct AVFormatContext;
struct AVIOContext;
struct AVFrame;
struct AVPacket;
struct SwrContext;

namespace mnx::media {
constexpr int kAudioRate = 48000;
constexpr int kAudioChannels = 2;

struct ClipInfo {
    int width = 0, height = 0;
    double fps = 0, duration = 0;
    bool audio = false;
    const char* decoder = "";
};

struct AudioChunk {
    std::vector<int16_t> samples;  // 48 kHz, stereo, interleaved
    double pts = 0;
};

// One MP4 file: reads it and gives its pictures and sound in order, as fast as it is asked. Used by one thread.
class Clip {
public:
    enum class Item { Video, Audio, End, Error };

    Clip();
    ~Clip();
    Clip(const Clip&) = delete;
    Clip& operator=(const Clip&) = delete;

    using DecoderFactory = std::function<std::unique_ptr<VideoDecoder>()>;
    // `hardware` may be empty. When it does not open, or fails later, the software decoder goes on in its place.
    bool open(const std::string& path, const DecoderFactory& hardware, std::string& error);
    Item next(VideoFrame& frame, AudioChunk& audio);
    // Back to the first picture with the same file and decoder open.
    bool rewind();

    const ClipInfo& info() const { return info_; }
    const std::string& error() const { return error_; }
    // Why the hardware decoder was left; empty if it was not.
    const std::string& fallbackReason() const { return fallback_; }
    void setHurry(bool hurry) {
        if (video_) video_->setHurry(hurry);
    }
    void setAudioWanted(bool wanted) { audioWanted_ = wanted; }

private:
    bool openAudio();
    bool decodeAudio(AudioChunk& out);
    bool useSoftware(const std::string& why);
    bool seekStart();
    Item fail(const char* what);

    FILE* file_ = nullptr;
    AVIOContext* io_ = nullptr;
    AVFormatContext* format_ = nullptr;
    AVPacket* packet_ = nullptr;
    AVCodecContext* audio_ = nullptr;
    AVFrame* audioFrame_ = nullptr;
    SwrContext* swr_ = nullptr;
    std::unique_ptr<VideoDecoder> video_;
    ClipInfo info_;
    std::string error_, fallback_;
    int videoStream_ = -1, audioStream_ = -1;
    int badPackets_ = 0;
    double videoStart_ = 0, lastPts_ = -1, skipTo_ = -1;
    bool packetHeld_ = false, fileEnded_ = false, drainSent_ = false, audioWanted_ = false, isHardware_ = false;
};
}  // namespace mnx::media
