// MuseNX2 — SPDX-License-Identifier: MIT
#include "core/guard.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

#ifndef __SWITCH__
#include <unistd.h>
#endif

#include "core/zip.h"

namespace mnx {
void Guard::begin(const std::string& folder, const std::string& log, const std::string& version) {
    path_ = folder + "start.txt";
    version_ = version;
    std::vector<uint8_t> raw;
    std::string line[6];
    if (readFile(path_, raw, 2000)) {
        size_t n = 0;
        for (uint8_t c : raw)
            if (c == '\n') { if (++n == 6) break; }
            else if (c >= ' ' && line[n].size() < 200) line[n] += char(c);
    }
    // state, bad starts in a row, step, version, "safe", what was being done
    const std::string& state = line[0];
    bad_ = std::max(0, std::min(99, std::atoi(line[1].c_str())));
    lastVersion_ = line[3];
    asked_ = line[4] == "safe";
    if (state == "starting") bad_++, lastStep_ = line[2].empty() ? "start" : line[2];
    else if (state == "steady" && !line[2].empty()) lastStep_ = line[2];  // with no step, somebody closed it from outside
    if (state != "closed") lastDoing_ = line[5];
    if (lastVersion_ != version && !lastVersion_.empty()) bad_ = 0;        // another program: its own chances
    safe_ = asked_ || bad_ >= kMostBad;
    if (!lastStep_.empty()) copyFile(log, log + ".previous");
    asked_ = false;
    write("starting", "start");
}

// The file is made whole apart and then takes its place: a cut leaves the old one or the new one.
void Guard::write(const std::string& state, const std::string& what) {
    if (path_.empty()) return;
    state_ = state;
    const std::string next = path_ + ".new";
    FILE* f = std::fopen(next.c_str(), "wb");
    if (!f) return;
    const bool ok = std::fprintf(f, "%s\n%d\n%s\n%s\n%s\n%s\n", state.c_str(), bad_, what.c_str(), version_.c_str(), asked_ ? "safe" : "", doing_.c_str()) > 0;
    std::fflush(f);
#ifndef __SWITCH__
    ::fsync(::fileno(f));
#endif
    if (std::fclose(f) != 0 || !ok) return;
#ifdef __SWITCH__
    std::remove(path_.c_str());  // this file system does not replace
#endif
    std::rename(next.c_str(), path_.c_str());
}

void Guard::step(const std::string& what) {
    Lock lock(mutex_);
    write(state_, what);
}
void Guard::passed() {
    Lock lock(mutex_);
    write(state_, "");
}
void Guard::doing(const std::string& what) {
    Lock lock(mutex_);
    if (what == doing_ || state_ != "steady") return;
    doing_ = what;
    write(state_, "");
}
void Guard::steady() {
    Lock lock(mutex_);
    if (state_ == "steady") return;
    bad_ = 0;
    write("steady", "");
}
void Guard::end() {
    Lock lock(mutex_);
    bad_ = 0;
    write("closed", "");
}
void Guard::nextSafe() {
    Lock lock(mutex_);
    asked_ = true;
    write(state_, "");
}
}  // namespace mnx
