// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <string>

#include "ui/canvas.h"

namespace mnx::ui {
// What can be touched. kPair to kForget are the Muse screen's rows, in order.
enum Id { kTabs = 100, kCards = 200, kStatesId = 300, kRows = 400, kBack = 500, kMic, kChecks, kTestSoft, kTestHard, kSave, kEndPreview, kPair, kToken, kCode, kRetry, kForget, kAccept, kReject, kWizard,
          kTalk, kMute, kCut, kAnnounce, kScope, kImport, kExport, kRefresh, kTell, kNew, kUndo, kRedo, kEditRoom, kEditThings, kAddThing, kRemoveThing, kCompanionOut, kQuickMute, kQuickLess, kQuickMore, kQuickRoom, kQuickSettings, kDiagPage, kHomeTalk, kHomeBefore, kHomeNext, kHomeHeart, kHomeSound, kWays, kChatOpen, kChatWrite, kChatList, kChatPanel, kChatErase, kGroups = 560, kAreas = 570,
          kPages = 600, kPlace = 620, kShelf = 640, kEdit = 660, kThing = 680, kPersona = 700, kShelfThing = 800, kCast = 1000, kBooks = 2000, kChatTalk = 3000, kChatRetry = 3100, kDeskTab = 3200, kDeskMinutes = 3210, kDeskOpen = 3340, kDeskPanel, kDeskBefore, kDeskNext, kDeskAlarm, kDeskNote, kDeskFocus, kDeskRing, kDeskRow = 4000, kStrip = 4500, kMotionTab = 5000, kMotionRow = 5010, kMotionPlay = 5300, kMotionLine, kMakeThing = 3500, kStyleTab = 3700, kStyleRow = 3710, kMakeRow = 3800, kMakeMode = 3900, kMakeAdd = 3910, kMakeCopy, kMakeErase, kMakeUndo, kMakeRedo, kMakeSave, kMakeOut, kMakePanel, kMakeZip, kHomeChat, kHomeMake };
constexpr Rect kEditStage{44, 142, 784, 441};
constexpr double kSlide = .42;  // from one room to the next, at full screen

inline std::string format(const char* f, double a, double b = 0) {
    char text[96];
    std::snprintf(text, sizeof text, f, a, b);
    return text;
}
}  // namespace mnx::ui
