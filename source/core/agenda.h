// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

namespace mnx {
// The alarms, the timers, what is to be remembered and the time of work and rest. All of it is of this console, and works
// only while MuseNX2 is open: no homebrew can wake a console that sleeps. What fell while it was closed is told when it
// opens, as past. A wall clock moves the alarms, and one that only goes forward the timers.
class Agenda {
public:
    struct Alarm {
        int hour = 8, minute = 0;
        unsigned days = 127;     // Monday is the first bit; 0: once
        bool on = true;
        std::string text;
        long long rang = 0;      // the day that it last rang, as yyyymmdd
    };
    struct Note {
        std::string text;
        double at = 0;           // Unix time; 0: at no time in particular
        bool done = false, told = false;
    };
    struct Timer {
        double left = 0, whole = 0;  // seconds
        bool on = false;
        std::string text;
    };
    enum class Focus { Off, Work, Rest };
    struct Said {
        enum class Kind { Alarm, Note, Timer, Work, Rest } kind;
        std::string text;
        bool late = false;       // it fell while nobody was there
    };
    static constexpr size_t kMostAlarms = 12, kMostNotes = 60, kMostTimers = 4;

    std::vector<Alarm> alarms;
    std::vector<Note> notes;
    std::vector<Timer> timers;
    int workMinutes = 25, restMinutes = 5;

    bool load(const std::string& path);
    bool save(const std::string& path) const;
    // `now`: Unix time, and that same moment on the wall; `passed`: seconds since the last call. What has just happened comes out.
    std::vector<Said> update(double now, int year, int month, int day, int weekday, int hour, int minute, double passed);
    void back() { first_ = true; }  // nobody was here for a while
    void focus(bool on);
    Focus focusing() const { return focus_; }
    double focusLeft() const { return left_; }
    int rounds() const { return rounds_; }
    bool changed = false;        // something is to be kept

private:
    Focus focus_ = Focus::Off;
    double left_ = 0;
    int rounds_ = 0;
    bool first_ = true;
};
}  // namespace mnx
