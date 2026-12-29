// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>

namespace mnx {
enum class Language { Spanish, English };
enum class DecoderChoice { Software, Hardware };

struct Config {
    Language language = Language::Spanish;
    DecoderChoice decoder = DecoderChoice::Software;
    bool intro = true;
    bool movingSky = true;
    bool sound = true;
    bool stats = false;      // the player's figures over the full screen
    bool setupDone = false;  // the first-run assistant
    int volume = 80;  // 0 to 100
    std::string lastRoom;

    // A missing file or a bad value gives the default; it never fails.
    static Config load(const std::string& path);
    bool save(const std::string& path) const;
};
}  // namespace mnx
