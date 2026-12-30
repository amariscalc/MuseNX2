// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cstddef>

namespace mnx {
// How the pictures go, and at how many pixels the room should be drawn so that they go at the screen's pace. It only
// lowers them when that helps: if the processor is what is late, fewer pixels change nothing and they come back.
class Pace {
public:
    static constexpr double kFrame = 1. / 60;
    static constexpr size_t kKept = 240;
    static constexpr float kScales[] = {1.f, .85f, .72f, .60f};

    // One picture: the time since the one before, and how long the program worked on it, in seconds.
    void frame(double interval, double work) {
        if (interval <= 0 || interval > 1) return;  // a stop is not a slow picture
        last_[at_ % kKept] = {float(interval), float(work)};
        at_++;
        sum_ += interval, work_ += work, late_ += interval > kFrame * 1.25;
        if (++count_ < kWindow) return;
        const double mean = sum_ / count_, worked = work_ / count_, late = double(late_) / count_;
        sum_ = work_ = 0, count_ = late_ = 0;
        time_ += mean * kWindow;
        if (step_ >= 0 && judge_ > 0 && --judge_ == 0 && mean > before_ * .93) {  // it was not a matter of pixels
            level_ = 0;
            uselessUntil_ = time_ + kUseless;
            bad_ = 0;
            return;
        }
        if (late > .20) {
            good_ = 0;
            if (++bad_ < 2 || level_ + 1 >= int(std::size(kScales)) || time_ < uselessUntil_) return;
            if (time_ - raisedAt_ < 8) patience_ = std::min(16, patience_ * 2);  // it had gone up too soon
            bad_ = 0, before_ = mean, judge_ = 2, step_ = 1;
            level_++;
        } else {
            bad_ = 0;
            if (late > .03 || worked > kFrame * .6) return void(good_ = 0);
            good_ += mean * kWindow;
            if (level_ > 0 && good_ > 6 * patience_) level_--, good_ = 0, raisedAt_ = time_, judge_ = 0;
        }
    }
    float scale() const { return kScales[level_]; }
    void reset() { *this = Pace(); }

    struct Figures {
        double fps = 0, low = 0, worst = 0, work = 0;  // low: of the slowest hundredth; worst and work in milliseconds
    };
    Figures figures() const {
        const size_t n = std::min(at_, kKept);
        if (!n) return {};
        float all[kKept];
        double sum = 0, work = 0;
        for (size_t i = 0; i < n; i++) all[i] = last_[i].interval, sum += all[i], work += last_[i].work;
        std::sort(all, all + n, [](float a, float b) { return a > b; });
        const size_t few = std::max<size_t>(1, n / 100);
        double slow = 0;
        for (size_t i = 0; i < few; i++) slow += all[i];
        return {double(n) / sum, double(few) / slow, double(all[0]) * 1000, work / double(n) * 1000};
    }
    // The k-th picture back, in milliseconds: 0 is the last one.
    float back(size_t k) const { return k < std::min(at_, kKept) ? last_[(at_ - 1 - k) % kKept].interval * 1000 : 0; }

private:
    static constexpr int kWindow = 45;
    static constexpr double kUseless = 60;
    struct One {
        float interval = 0, work = 0;
    } last_[kKept];
    size_t at_ = 0;
    double sum_ = 0, work_ = 0, time_ = 0, good_ = 0, before_ = 0, raisedAt_ = -100, uselessUntil_ = -1;
    int count_ = 0, late_ = 0, level_ = 0, bad_ = 0, judge_ = 0, step_ = -1, patience_ = 1;
};
}  // namespace mnx
