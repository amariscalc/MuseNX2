// MuseNX2 — SPDX-License-Identifier: MIT
// The test of the pace: the same rooms, characters and screens for the same seconds, one after another, and what each one
// cost. It is for a console, where nobody can look inside; hardware-test.txt says on which machine it was made.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "core/version.h"
#include "ui/app.h"

namespace mnx::ui {
namespace {
constexpr double kWarm = 2.5, kEach = 7;
struct Trial {
    const char *what, *room, *who;
    bool full, companion;
};
const Trial kTrials[] = {
    {"home, video room, layers", "0-winter-lounge", "candela-plush", false, false}, {"home, video room, 3D", "0-winter-lounge", "candela-3d", false, false},
    {"full screen, video room with depth, 3D", "0a-rainy-attic", "candela-3d", true, false}, {"companion, video room, 3D", "0b-glasshouse", "candela-3d", true, true},
    {"full screen, video room, account's Muse", "0b-glasshouse", "muse", true, false}, {"full screen, drawn room, layers", "9-rain-shelter", "candela", true, false},
    {"full screen, room in 3D, 3D", "0c-aurora-loft-3d", "candela-3d", true, false}, {"companion, room in 3D, 3D", "0d-rainy-studio-3d", "candela-3d", true, true},
};
}  // namespace

void App::startBench() {
    if (talking_ || checking_ || safe_ || views_.empty()) return say(tr("Ahora no se puede", "Not now"));
    bench_ = 0, benchAt_ = -1, benchLines_.clear();
    benchWas_ = {config_.avatar, views_[size_t(selected_)]->room().id};
    benchCompanion_ = config_.companionListens;
    say(tr("Prueba de rendimiento: un minuto sin tocar nada. B la corta", "Test of the pace: a minute with nothing touched. B ends it"));
}

void App::endBench(bool whole) {
    if (bench_ < 0) return;
    bench_ = -1;
    if (companion_) setCompanion(false);
    if (full_) closeRoom();
    config_.avatar = benchWas_.first, config_.companionListens = benchCompanion_;
    if (const int i = catalog_.find(benchWas_.second); i >= 0) choose(i);
    go(Screen::Settings);
    if (!whole) return say(tr("Prueba cortada", "The test was cut"));
    const std::string path = platform::dataPath("hardware-test.txt");
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return say(tr("No se ha podido guardar", "It could not be saved"));
    std::fprintf(f, "%s %s, test of the pace\nmachine: %s, firmware %s, %s\nprofile: %s, scene at %.0f %%, video decoder: %s\n\n", MUSENX2_NAME, MUSENX2_VERSION, platform::name(), platform::firmware().c_str(), platform::docked() ? "docked" : "handheld",
                 profile() == Config::Pace::Quality ? "quality" : profile() == Config::Pace::Saver ? "saver" : "automatic", double(quality()) * 100, views_[size_t(selected_)]->player() ? views_[size_t(selected_)]->player()->info().decoder : "none");
    std::fprintf(f, "%-44s %7s %7s %8s %8s %8s %8s %6s\n", "what", "fps", "1% low", "think ms", "draw ms", "worst ms", "3D ms", "MB");
    for (const std::string& l : benchLines_) std::fprintf(f, "%s\n", l.c_str());
    std::fclose(f);
    say(tr("Hecho: hardware-test.txt", "Done: hardware-test.txt"));
}

void App::updateBench(double passed) {
    if (bench_ < 0) return;
    const int n = int(std::size(kTrials));
    if (benchAt_ < 0) {  // the next one: those whose character is not here are left out
        while (bench_ < n && (catalog_.find(kTrials[bench_].room) < 0 || cast_.find(kTrials[bench_].who) < 0)) bench_++;
        if (bench_ >= n) return endBench(true);
        const Trial& t = kTrials[bench_];
        if (companion_) setCompanion(false);
        if (full_) closeRoom();
        config_.avatar = t.who, config_.companionListens = false;
        go(Screen::Rooms);
        choose(catalog_.find(t.room));
        scroll_ = float(selected_);
        benchAt_ = now_, benchOpen_ = false;
        benchTimes_.clear(), benchThink_ = benchDraw_ = bench3d_ = 0;
        return;
    }
    const Trial& t = kTrials[bench_];
    if (!benchOpen_ && now_ - benchAt_ > .8) {
        benchOpen_ = true;
        if (t.full) openRoom(selected_);
        if (t.companion) companion_ = true, companionAt_ = now_, chipAt_ = -10;  // without a call
    }
    if (now_ - benchAt_ < kWarm) return;
    if (now_ - benchAt_ < kWarm + kEach) {
        benchTimes_.push_back(float(passed * 1000));
        benchThink_ += updateMs_, benchDraw_ += drawMs_;
        if (AvatarView* v = castView(characterOf(selected_)); v && v->model()) bench3d_ += v->model()->ms();
        return;
    }
    if (!benchTimes_.empty()) {
        std::vector<float> s = benchTimes_;
        std::sort(s.begin(), s.end());
        double sum = 0;
        for (float x : s) sum += x;
        const double count = double(s.size()), low = s[size_t(double(s.size() - 1) * .99)];
        uint64_t used = 0, total = 0;
        platform::memory(used, total);
        char line[200];
        std::snprintf(line, sizeof line, "%-44s %7.1f %7.1f %8.2f %8.2f %8.1f %8.2f %6.0f", t.what, 1000 * count / sum, 1000 / std::max(.001, low), benchThink_ / count, benchDraw_ / count, double(s.back()), bench3d_ / count, double(used) / 1048576);
        benchLines_.push_back(line);
        logf("bench: %s", line);
    }
    if (t.companion) companion_ = false;
    bench_++, benchAt_ = -1;
}
}  // namespace mnx::ui
