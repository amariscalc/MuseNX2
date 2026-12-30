// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "media/frame.h"

namespace mnx::media {
// A picture with its transparency: PNG, JPEG or GIF (each picture of it, with its time).
struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    double seconds = 0;  // of a GIF
};
constexpr int kMostEdge = 2048;
bool readPicture(const uint8_t* data, size_t size, Picture& out, std::string& error);
bool loadPicture(const std::string& path, Picture& out, std::string& error);
bool loadGif(const std::string& path, std::vector<Picture>& out, std::string& error);  // 240 pictures at most

// How a character is taken out of its background. H.264 has no transparency, so its videos carry it in one of these ways.
struct Matte {
    enum class Kind { None, Border, Colour, Beside } kind = Kind::None;
    uint8_t r = 255, g = 255, b = 255;
    static bool parse(const std::string& s, Matte& out);  // "none", "white", "black", "border", "#rrggbb", "beside"
};
// Border: from the edges inwards, whatever has the colour of the edges goes; the same colour inside the character stays.
// Colour: that colour goes everywhere (a green screen). Beside: the right half is the transparency of the left one.
// False when the background is not plain: the picture is left as it was.
// With `before`, a picture of a video: what was the character a moment ago cannot turn into background far from its edge, so
// that nothing opens and closes inside it. It has the background of the last one, and takes that of this one.
struct Ground {
    std::vector<uint8_t> is;  // 1 where there is background
    int width = 0;
};
bool cutOut(const Matte& matte, std::vector<uint8_t>& rgba, int& width, int height, Ground* before = nullptr);
// How much of the character has nearly the colour of its background, 0 to 1: the more, the worse it comes out. 1 when the
// background is not plain.
float alike(const Picture& picture);
// The same for a picture of a video, which comes out as RGBA. For the decoder's thread.
VideoFrame cutOut(const Matte& matte, const VideoFrame& frame, Ground* before = nullptr);
}  // namespace mnx::media
