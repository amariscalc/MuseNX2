// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <string>

namespace mnx::ui {
// What can be touched. kPair to kForget are the Muse screen's rows, in order.
enum Id { kTabs = 100, kCards = 200, kStatesId = 300, kRows = 400, kBack = 500, kMic, kChecks, kTestSoft, kTestHard, kSave, kEndPreview, kPair, kToken, kRetry, kForget, kAccept, kReject, kWizard,
          kTalk, kMute, kCut, kAnnounce, kStyleId = 600 };
constexpr double kSlide = .42;  // from one room to the next, at full screen

inline std::string format(const char* f, double a, double b = 0) {
    char text[96];
    std::snprintf(text, sizeof text, f, a, b);
    return text;
}
}  // namespace mnx::ui
