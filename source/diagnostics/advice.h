// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

#include "diagnostics/report.h"

namespace mnx::diag {
// The report has dozens of lines; this is what they mean for whoever is before the screen: seven areas, how each one is,
// and what to do about it. It only reads the report.
struct Area {
    const char* id;
    std::string titleEs, titleEn;
    Status status = Status::Pending;
    std::string sayEs, sayEn;  // one sentence; the first problem that there is, or that it is well
    std::string first;         // the line of the report where it is told
};
std::vector<Area> areas(const Report& report);
}  // namespace mnx::diag
