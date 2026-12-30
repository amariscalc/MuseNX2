// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <deque>
#include <memory>

namespace mnx::media {
enum class PixelFormat { Yuv420, Nv12, Rgba };

// A decoded picture. The planes belong to `owner`, which gives them back when the last reference goes: nothing is
// copied between the decoder and the texture.
struct VideoFrame {
    int width = 0, height = 0;
    PixelFormat format = PixelFormat::Yuv420;
    const uint8_t* plane[3] = {};
    int stride[3] = {};
    double pts = 0;       // seconds in the clip, from 0
    double timeline = 0;  // seconds since the player started, across loops
    double duration = 0;
    std::shared_ptr<void> owner;
    size_t bytes() const {
        if (format == PixelFormat::Rgba) return size_t(stride[0]) * size_t(height);
        const size_t chroma = size_t(height + 1) / 2;
        return size_t(stride[0]) * size_t(height) + size_t(stride[1]) * chroma + (format == PixelFormat::Nv12 ? 0 : size_t(stride[2]) * chroma);
    }
};

// A bounded queue: its limit is what bounds the memory of a room. It has no lock of its own (Player has one).
class FrameQueue {
public:
    explicit FrameQueue(size_t capacity) : capacity_(capacity) {}
    bool full() const { return frames_.size() >= capacity_; }
    bool empty() const { return frames_.empty(); }
    size_t size() const { return frames_.size(); }
    size_t capacity() const { return capacity_; }
    bool push(VideoFrame frame) {
        if (full()) return false;
        frames_.push_back(std::move(frame));
        return true;
    }
    size_t bytes() const {
        size_t n = 0;
        for (const VideoFrame& f : frames_) n += f.bytes();
        return n;
    }
    const VideoFrame& front() const { return frames_.front(); }
    VideoFrame pop() {
        VideoFrame f = std::move(frames_.front());
        frames_.pop_front();
        return f;
    }
    void clear() { frames_.clear(); }

private:
    size_t capacity_;
    std::deque<VideoFrame> frames_;
};
}  // namespace mnx::media
