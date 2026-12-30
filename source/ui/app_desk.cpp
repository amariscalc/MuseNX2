// MuseNX2 — SPDX-License-Identifier: MIT
// The desk of Companion: the day, the timers and alarms, what is to be remembered, and the time of work and rest. All of it
// is of this console (core/agenda.h) and works only while MuseNX2 is open.
#include <algorithm>
#include <cmath>
#include <ctime>

#include "core/log.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr Rect kDesk{760, 24, 496, 672};
std::tm wall(double at) {
    const std::time_t t = std::time_t(at);
    const std::tm* p = std::localtime(&t);
    return p ? *p : std::tm{};
}
std::string lasts(double s) {
    const int n = std::max(0, int(std::ceil(s)));
    char out[24];
    if (n >= 3600) std::snprintf(out, sizeof out, "%d:%02d:%02d", n / 3600, n / 60 % 60, n % 60);
    else std::snprintf(out, sizeof out, "%d:%02d", n / 60, n % 60);
    return out;
}
}  // namespace

void App::openDesk(bool open) {
    if (open && !full_) return;
    desk_ = open;
    if (open) chatOpen_ = false;
}

void App::updateDesk(float dt) {
    deskAt_ += ((desk_ && full_ ? 1.f : 0.f) - deskAt_) * (1 - std::exp(-dt * 9));
    if (desk_ && (!full_ || creating_)) desk_ = false;
    const double clock = double(std::time(nullptr)), passed = deskClock_ > 0 ? std::clamp(now_ - deskClock_, 0., 86400.) : 0;
    if (deskClock_ > 0 && passed < .2) return;
    deskClock_ = now_;
    const std::tm w = wall(clock);
    for (const Agenda::Said& s : agenda_.update(clock, w.tm_year + 1900, w.tm_mon + 1, w.tm_mday, (w.tm_wday + 6) % 7, w.tm_hour, w.tm_min, passed)) {
        using K = Agenda::Said::Kind;
        awakeAt_ = now_;
        if (s.kind == K::Work || s.kind == K::Rest) {
            say(s.kind == K::Rest ? tr("Descansa un poco", "Rest a little") : tr("A concentrarse otra vez", "Back to it"));
            if (config_.sound) output_.ring();
            settleFocus();
            continue;
        }
        const char* what = s.kind == K::Alarm ? tr("Alarma", "Alarm") : s.kind == K::Timer ? tr("Tiempo", "Time is up") : tr("Recuerda", "Remember");
        ringing_ = s.text.empty() ? what : std::string(what) + ": " + s.text;
        if (s.late) ringing_ += tr("  (mientras no estaba abierto)", "  (while it was not open)");
        ringAt_ = now_, ringNext_ = 0;
        logf("desk: %s", s.kind == K::Alarm ? "an alarm" : s.kind == K::Timer ? "a timer" : "a note");  // never what it says
    }
    if (!ringing_.empty()) {
        if (now_ - ringAt_ > 60) say(ringing_), ringing_.clear();
        else if (now_ > ringNext_) {
            ringNext_ = now_ + 2.6;
            if (config_.sound) output_.ring();
            express("wave", 2.2);
        }
    }
    if (agenda_.changed) agenda_.changed = false, agenda_.save(platform::dataPath("agenda.json"));
    // The first time that it is seen in the morning, and at night.
    const int part = w.tm_hour >= 6 && w.tm_hour < 11 ? 1 : w.tm_hour >= 22 || w.tm_hour < 4 ? 2 : 0, today = w.tm_yday * 4 + part;
    if (config_.routines && companion_ && part && routine_ != today && now_ - companionAt_ > 3 && !talking_) {
        routine_ = today, routineAt_ = now_;
        express(part == 1 ? "wave" : "happy", 2.4);
        if (part == 2)
            if (WorldView* v = views_[size_t(fullRoom_)]->world()) v->life().ask("sleep", world::Life::By::Itself, 600);
    }
}

// While its owner works, whoever lives there works too, and rests when it is time to rest.
void App::settleFocus() {
    WorldView* v = !full_ || views_.empty() ? nullptr : views_[size_t(fullRoom_)]->world();
    if (!v) return;
    if (agenda_.focusing() == Agenda::Focus::Work) { if (!v->life().ask("work", world::Life::By::Owner, agenda_.workMinutes * 60)) v->life().ask("sit", world::Life::By::Owner, agenda_.workMinutes * 60); }
    else if (agenda_.focusing() == Agenda::Focus::Rest) v->life().ask("play", world::Life::By::Owner, agenda_.restMinutes * 60);
    else v->life().free();
}

bool App::handleDesk(Button b) {
    if (!ringing_.empty()) return ringing_.clear(), true;
    if (!desk_) return false;
    if (b == Button::B) openDesk(false);
    else if (b == Button::L || b == Button::R) deskTab_ = (deskTab_ + (b == Button::R ? 1 : 3)) % 4, deskRow_ = 0;
    else if (b == Button::Up || b == Button::Down) deskRow_ = std::max(0, deskRow_ + (b == Button::Down ? 1 : -1));
    else if (b == Button::Left || b == Button::Right) {
        if (deskTab_ == 0) deskMonth_ += b == Button::Right ? 1 : -1;
        else actDesk(kDeskRow + deskRow_ * 4 + (b == Button::Right ? 2 : 1));
    } else if (b == Button::A) actDesk(kDeskRow + deskRow_ * 4);
    else if (b == Button::Y) actDesk(deskTab_ == 2 ? kDeskNote : deskTab_ == 1 ? kDeskAlarm : kDeskFocus);
    else if (b == Button::Minus) actDesk(kDeskRow + deskRow_ * 4 + 3);
    else return b != Button::X && b != Button::Plus;
    return true;
}

bool App::actDesk(int id) {
    auto keep = [&] { return agenda_.save(platform::dataPath("agenda.json")), true; };
    if (id >= kDeskTab && id < kDeskTab + 4) return deskTab_ = id - kDeskTab, deskRow_ = 0, true;
    if (id >= kDeskMinutes && id < kDeskMinutes + 121) {
        if (agenda_.timers.size() >= Agenda::kMostTimers) agenda_.timers.erase(agenda_.timers.begin());
        const double s = (id - kDeskMinutes) * 60;
        agenda_.timers.push_back({s, s, true, ""});
        return true;
    }
    if (id >= kDeskRow && id < kDeskRow + 400) {
        const int row = (id - kDeskRow) / 4, what = (id - kDeskRow) % 4;
        deskRow_ = row;
        const int side = what == 1 ? -1 : what == 2 ? 1 : 0;
        if (deskTab_ == 1) {
            const int timers = int(agenda_.timers.size());
            if (row < timers) {
                if (what == 3) agenda_.timers.erase(agenda_.timers.begin() + row);
                else if (side) agenda_.timers[size_t(row)].left = std::max(5., agenda_.timers[size_t(row)].left + 60 * side), agenda_.timers[size_t(row)].whole = std::max(agenda_.timers[size_t(row)].whole, agenda_.timers[size_t(row)].left);
                else if (agenda_.timers[size_t(row)].left > 0) agenda_.timers[size_t(row)].on = !agenda_.timers[size_t(row)].on;
                return true;
            }
            if (size_t(row - timers) >= agenda_.alarms.size()) return true;
            Agenda::Alarm& a = agenda_.alarms[size_t(row - timers)];
            if (what == 3) agenda_.alarms.erase(agenda_.alarms.begin() + (row - timers));
            else if (side) {
                const int t = (a.hour * 60 + a.minute + 5 * side + 1440) % 1440;
                a.hour = t / 60, a.minute = t % 60, a.rang = 0, a.on = true;
            } else a.on = !a.on;
            return keep();
        }
        if (deskTab_ == 2 && size_t(row) < agenda_.notes.size()) {
            Agenda::Note& n = agenda_.notes[size_t(row)];
            if (what == 3) agenda_.notes.erase(agenda_.notes.begin() + row);
            else if (side) {  // when: quarters of an hour from now on
                const double now = double(std::time(nullptr)), q = 900;
                n.at = n.at <= 0 ? (side > 0 ? std::ceil(now / q + .3) * q : 0) : n.at + side * q;
                if (n.at < now) n.at = 0;
                n.told = false;
            } else n.done = !n.done;
            return keep();
        }
        if (deskTab_ == 3) {
            if (row == 0 && !side) return actDesk(kDeskFocus);
            if (row == 1) agenda_.workMinutes = std::clamp(agenda_.workMinutes + 5 * (side ? side : 1), 5, 90);
            if (row == 2) agenda_.restMinutes = std::clamp(agenda_.restMinutes + (side ? side : 1), 1, 30);
            return keep();
        }
        if (deskTab_ == 0) config_.clockFace = (config_.clockFace + (side ? side : 1) + 4) % 4, saveConfig();
        return true;
    }
    switch (id) {
        case kDeskOpen: openDesk(!desk_); return true;
        case kDeskPanel: return true;
        case kDeskBefore: deskMonth_--; return true;
        case kDeskNext: deskMonth_++; return true;
        case kDeskAlarm: {
            if (agenda_.alarms.size() >= Agenda::kMostAlarms) return say(tr("Ya hay doce alarmas", "There are twelve alarms already")), true;
            Agenda::Alarm a;
            const std::tm w = wall(double(std::time(nullptr)) + 3600);
            a.hour = w.tm_hour, a.minute = 0;
            agenda_.alarms.push_back(a), deskRow_ = int(agenda_.timers.size() + agenda_.alarms.size()) - 1;
            return keep();
        }
        case kDeskNote: {
            std::string t;
            if (agenda_.notes.size() >= Agenda::kMostNotes || !platform::askText(tr("¿Qué hay que recordar?", "What is to be remembered?"), 200, t) || t.empty()) return true;
            agenda_.notes.insert(agenda_.notes.begin(), {t, 0, false, false}), deskRow_ = 0;
            return keep();
        }
        case kDeskFocus:
            agenda_.focus(agenda_.focusing() == Agenda::Focus::Off);
            settleFocus();
            say(agenda_.focusing() == Agenda::Focus::Off ? tr("Concentración terminada", "Focus is over") : tr("Concentración: sin avisos del chat", "Focus: no news of the chat"));
            return true;
        case kDeskRing: ringing_.clear(); return true;
        default: return false;
    }
}

// What Muse may do with the desk, through the SDK's commands.
void App::addDeskCommands() {
    commands_.add("desk.timer", "Sets a timer on the console's screen. It works while MuseNX2 is open.", "{\"minutes\":{\"type\":\"number\"}}", [this](const cJSON* p, cJSON* out) {
        const double m = num(p, "minutes");
        if (!(m > 0 && m <= 1440)) return std::string("minutes: from a part of one to 1440");
        if (agenda_.timers.size() >= Agenda::kMostTimers) return std::string("there are four timers already");
        agenda_.timers.push_back({m * 60, m * 60, true, str(p, "text").substr(0, 100)});
        cJSON_AddNumberToObject(out, "minutes", m);
        return std::string();
    }, "{\"text\":{\"type\":\"string\",\"description\":\"What it is for.\"}}");
    commands_.add("desk.note", "Keeps something to be remembered on the console, with a time if there is one.", "{\"text\":{\"type\":\"string\"}}", [this](const cJSON* p, cJSON* out) {
        const std::string t = str(p, "text");
        const double in = num(p, "in_minutes");
        if (t.empty() || t.size() > 400) return std::string("text: up to 400 characters");
        if (agenda_.notes.size() >= Agenda::kMostNotes) return std::string("there is no room for more");
        agenda_.notes.insert(agenda_.notes.begin(), {t, in > 0 ? double(std::time(nullptr)) + in * 60 : 0, false, false});
        agenda_.changed = true;
        cJSON_AddBoolToObject(out, "kept", true);
        return std::string();
    }, "{\"in_minutes\":{\"type\":\"number\",\"description\":\"Minutes from now; none: at no time in particular.\"}}");
}

void App::drawDay(const Rect& r, float a) {
    const double clock = double(std::time(nullptr));
    const std::tm now = wall(clock);
    int month = now.tm_mon + deskMonth_, year = now.tm_year + 1900 + int(std::floor(double(month) / 12));
    month = (month % 12 + 12) % 12;
    static const char* const es[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre", "noviembre", "diciembre"};
    static const char* const en[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    canvas_.text(r.x + 8, r.y + 14, std::string(tr(es[month], en[month])) + " " + std::to_string(year), Font::Bold, 20, kWhite.alpha(a));
    for (const int s : {-1, 1}) {
        const float x = r.x + r.w - (s < 0 ? 66 : 18);
        canvas_.stroke({{x - 3.5f * float(s), r.y + 6}, {x + 3.5f * float(s), r.y + 14}, {x - 3.5f * float(s), r.y + 22}}, 2.8f, kWhite.alpha(a), kWhite.alpha(a));
        taps_.push_back({{x - 24, r.y - 10, 48, 48}, s < 0 ? kDeskBefore : kDeskNext});
    }
    std::tm first{};
    first.tm_year = year - 1900, first.tm_mon = month, first.tm_mday = 1, first.tm_hour = 12, first.tm_isdst = -1;
    std::mktime(&first);
    const int from = (first.tm_wday + 6) % 7, days = month == 1 ? (year % 4 == 0 && (year % 100 || year % 400 == 0) ? 29 : 28) : month == 3 || month == 5 || month == 8 || month == 10 ? 30 : 31;
    const float cell = r.w / 7;
    const char* const names[] = {tr("L", "M"), tr("M", "T"), tr("X", "W"), tr("J", "T"), tr("V", "F"), tr("S", "S"), tr("D", "S")};
    for (int i = 0; i < 7; i++) canvas_.text(r.x + cell * (float(i) + .5f), r.y + 52, names[i], Font::Bold, 13, kMuted.alpha(a), Align::Center);
    for (int d = 1; d <= days; d++) {
        const int k = from + d - 1;
        const float x = r.x + cell * (float(k % 7) + .5f), y = r.y + 82 + float(k / 7) * 36;
        const bool today = !deskMonth_ && d == now.tm_mday;
        if (today) canvas_.ellipse(x, y, 16, 16, mix(accent_, kWhite, .2f).alpha(a), accent_.alpha(a));
        canvas_.text(x, y, std::to_string(d), today ? Font::Bold : Font::Regular, 15.5f, (today ? Color{.03f, .06f, .10f, 1} : k % 7 > 4 ? kMuted : kWhite).alpha(a), Align::Center);
        for (const Agenda::Note& n : agenda_.notes)
            if (const std::tm w = n.at > 0 && !n.done ? wall(n.at) : std::tm{}; n.at > 0 && !n.done && w.tm_mday == d && w.tm_mon == month && w.tm_year + 1900 == year) {
                canvas_.ellipse(x, y + 19, 2.6f, 2.6f, kMint.alpha(a), kMint.alpha(a));
                break;
            }
    }
}

// The clock's four faces: thin figures, hands, small, or none.
void App::drawFace(float x, float y, float size, float a) {
    if (config_.clockFace == 0) return drawClock(x, y, size, a);
    const std::tm w = wall(double(std::time(nullptr)));
    if (config_.clockFace == 1) {
        const float cx = x + size * .62f, cy = y + size * .08f, r = size * .60f;
        canvas_.glass({cx - r, cy - r, 2 * r, 2 * r}, r, a, {.05f, .07f, .11f, .30f});
        for (int i = 0; i < 12; i++) {
            const float t = float(i) * .5235988f, s = std::sin(t), c = -std::cos(t), in = i % 3 ? .88f : .80f;
            canvas_.stroke({{cx + s * r * in, cy + c * r * in}, {cx + s * r * .93f, cy + c * r * .93f}}, i % 3 ? 1.6f : 3, kWhite.alpha(.8f * a), kWhite.alpha(.8f * a));
        }
        auto hand = [&](float turn, float far, float wide, Color k) { canvas_.stroke({{cx - std::sin(turn) * r * .10f, cy + std::cos(turn) * r * .10f}, {cx + std::sin(turn) * r * far, cy - std::cos(turn) * r * far}}, wide, k, k); };
        const float m = float(w.tm_min) + float(w.tm_sec) / 60;
        hand((float(w.tm_hour % 12) + m / 60) * .5235988f, .50f, 5, kWhite.alpha(a)), hand(m * .10471976f, .76f, 3.4f, kWhite.alpha(a)), hand(float(w.tm_sec) * .10471976f, .80f, 1.6f, accent_.alpha(a));
        canvas_.ellipse(cx, cy, 4, 4, accent_.alpha(a), accent_.alpha(a));
    } else if (config_.clockFace == 2) {
        char t[16];
        std::snprintf(t, sizeof t, "%d:%02d", w.tm_hour, w.tm_min);
        canvas_.text(x + 1, y + 1.5f, t, Font::Bold, size * .36f, Color{0, 0, 0, .35f * a}), canvas_.text(x, y, t, Font::Bold, size * .36f, kWhite.alpha(.92f * a));
    }
}

// Whatever rings goes over all, in any screen.
void App::drawRing() {
    if (!ringing_.empty()) {
        const float beat = .5f + .5f * float(std::sin(now_ * 5)), w = std::min(760.f, canvas_.textWidth(ringing_, Font::Bold, 25) + 230);
        const Rect r{640 - w / 2, 84, w, 84};
        canvas_.glow(640, 126, w * .6f, 110, accent_.alpha(.25f + .25f * beat));
        canvas_.glass(r, 42, 1, {.05f, .07f, .11f, .66f}), canvas_.outline(r, 42, 2, accent_.alpha(.6f + .4f * beat));
        canvas_.text(r.x + 36, r.cy(), ringing_, Font::Bold, 25, kWhite, Align::Left, w - 230);
        button({r.x + r.w - 166, r.y + 18, 148, 48}, tr("Vale", "All right"), kDeskRing, true, 1);
    }
}

void App::drawDesk() {
    if (!desk_ && !companion_) return;
    const float hush = 1 - ease(std::max(deskAt_, chatAt_));
    if (companion_ && !config_.immersive && hush > .01f) {  // small, in a corner: the hour, and what is counting
        drawFace(48, now_ - chipAt_ < 3 ? 150 : 96, 84, hush * (1 - .5f * night_));
        float y = now_ - chipAt_ < 3 ? 250 : 196;
        auto counts = [&](const std::string& t, double left, double whole, Color k) {
            const Rect r{48, y, 190, 38};
            canvas_.glass(r, 19, hush, {.05f, .07f, .11f, .40f});
            canvas_.round({r.x + 14, r.y + 28, std::max(4.f, 162 * float(std::clamp(left / std::max(1., whole), 0., 1.))), 3}, 1.5f, k.alpha(hush), k.alpha(hush));
            canvas_.text(r.x + 16, r.y + 16, t, Font::Regular, 13.5f, kWhite.alpha(.85f * hush), Align::Left, 90), canvas_.text(r.x + r.w - 16, r.y + 16, lasts(left), Font::Bold, 15, kWhite.alpha(hush), Align::Right);
            y += 46;
        };
        if (agenda_.focusing() != Agenda::Focus::Off) {
            const bool work = agenda_.focusing() == Agenda::Focus::Work;
            counts(work ? tr("Concentrado", "Focused") : tr("Descanso", "Rest"), agenda_.focusLeft(), (work ? agenda_.workMinutes : agenda_.restMinutes) * 60, work ? accent_ : kMint);
        }
        for (const Agenda::Timer& t : agenda_.timers)
            if (t.on) counts(t.text.empty() ? tr("Temporizador", "Timer") : t.text, t.left, t.whole, kCyan);
        // Good morning, or good night, once a day: the weather if it is known, and what there is for today.
        if (const float in = clamp01(float(now_ - routineAt_) / .6f) * clamp01(float(14 - (now_ - routineAt_)) / .8f) * hush; in > 0 && routineAt_ > 0) {
            const bool morning = hourNow_ < 12 && hourNow_ >= 4;
            const double until = double(std::time(nullptr)) + 86400;
            int due = 0;
            for (const Agenda::Note& n : agenda_.notes) due += !n.done && (n.at <= 0 || n.at < until);
            std::string line = weather_.has() && config_.weather ? format("%.0f °C  ·  ", double(weather_.sky().degrees)) : "";
            line += due ? std::to_string(due) + tr(due == 1 ? " cosa por recordar" : " cosas por recordar", due == 1 ? " thing to remember" : " things to remember") : morning ? tr("Un día despejado de tareas", "Nothing pending today") : tr("Todo hecho por hoy", "All done for today");
            const Rect r{48, y + 6, 330, 84};
            canvas_.glass(r, 26, in, {.05f, .07f, .11f, .46f});
            canvas_.text(r.x + 24, r.y + 30, morning ? tr("Buenos días", "Good morning") : tr("Buenas noches", "Good night"), Font::Bold, 22, kWhite.alpha(in));
            canvas_.text(r.x + 24, r.y + 58, line, Font::Regular, 15, kMuted.alpha(in), Align::Left, 290);
        }
    }
    if (deskAt_ < .01f) return;
    const float a = ease(deskAt_);
    Rect p = kDesk;
    p.x += (1 - a) * 90;
    canvas_.glass(p, 30, a, {.04f, .06f, .10f, .62f});
    taps_.push_back({p, kDeskPanel});
    const char* const tabs[] = {tr("Hoy", "Today"), tr("Tiempo", "Time"), tr("Notas", "Notes"), tr("Foco", "Focus")};
    for (int i = 0; i < 4; i++) {
        const Rect r{p.x + 18 + float(i) * 100, p.y + 20, 94, 40};
        if (i == deskTab_) canvas_.round(r, 20, mix(accent_, kWhite, .2f).alpha(a), accent_.alpha(a));
        else canvas_.round(r, 20, Color{1, 1, 1, .09f * a}, Color{1, 1, 1, .06f * a});
        canvas_.text(r.cx(), r.cy(), tabs[i], Font::Bold, 15.5f, (i == deskTab_ ? Color{.03f, .07f, .12f, 1} : kWhite).alpha(a), Align::Center);
        taps_.push_back({r, kDeskTab + i});
    }
    const Rect shut{p.x + p.w - 58, p.y + 20, 40, 40};
    for (const float s : {-1.f, 1.f}) canvas_.stroke({{shut.cx() - 7, shut.cy() - 7 * s}, {shut.cx() + 7, shut.cy() + 7 * s}}, 2.6f, kWhite.alpha(a), kWhite.alpha(a));
    taps_.push_back({shut, kDeskOpen});
    const Rect in{p.x + 24, p.y + 84, p.w - 48, p.h - 108};
    float y = in.y;
    auto row = [&](int i, const std::string& name, const std::string& value, bool on, bool sides, bool erase) {
        const Rect r{in.x, y, in.w, 56};
        canvas_.round(r, 18, Color{1, 1, 1, .10f * a}, Color{1, 1, 1, .06f * a});
        if (i == deskRow_) focus(r, 18, a);
        canvas_.text(r.x + 20, r.cy(), name, Font::Bold, 17, (on ? kWhite : kMuted).alpha(a), Align::Left, value.empty() ? 330.f : 190.f);
        taps_.push_back({r, kDeskRow + i * 4});
        float x = r.x + r.w - 20;
        if (erase) {
            for (const float s : {-1.f, 1.f}) canvas_.stroke({{x - 6, r.cy() - 6 * s}, {x + 6, r.cy() + 6 * s}}, 2.2f, kMuted.alpha(a), kMuted.alpha(a));
            taps_.push_back({{x - 22, r.y, 44, r.h}, kDeskRow + i * 4 + 3});
            x -= 44;
        }
        if (sides) {
            for (const int s : {1, -1}) {
                const float q = s > 0 ? x : x - 152;
                canvas_.stroke({{q - 3.5f * float(s), r.cy() - 7}, {q + 3.5f * float(s), r.cy()}, {q - 3.5f * float(s), r.cy() + 7}}, 2.6f, accent_.alpha(a), accent_.alpha(a));
                taps_.push_back({{q - 22, r.y, 44, r.h}, kDeskRow + i * 4 + (s > 0 ? 2 : 1)});
            }
            canvas_.text(x - 76, r.cy(), value, Font::Bold, 16.5f, (on ? kWhite : kMuted).alpha(a), Align::Center, 120);
        } else canvas_.text(x, r.cy(), value, Font::Bold, 17, (on ? kWhite : kMuted).alpha(a), Align::Right, 200);
        y += 64;
    };
    if (deskTab_ == 0) {
        drawDay({in.x, in.y + 4, in.w, 300}, a);
        y = in.y + 330;
        const rooms::Sky sky = weather_.sky();
        canvas_.text(in.x + 8, y, config_.weather && weather_.has() ? format("%.0f °C", double(sky.degrees)) + "  ·  Open-Meteo.com" : std::string(tr("El tiempo de tu ciudad se enciende en Ajustes", "Your town's weather is turned on in Settings")), Font::Regular, 15.5f, kMuted.alpha(a), Align::Left, in.w);
        y += 26;
        const char* const faces[] = {tr("Cifras finas", "Thin figures"), tr("Agujas", "Hands"), tr("Pequeño", "Small"), tr("Ninguno", "None")};
        row(0, tr("Reloj", "Clock"), faces[config_.clockFace], true, true, false);
        int shown = 0;
        for (const Agenda::Note& n : agenda_.notes)
            if (!n.done && shown++ < 3) canvas_.ellipse(in.x + 14, y + 8, 4, 4, kMint.alpha(a), kMint.alpha(a)), canvas_.text(in.x + 30, y + 8, n.text, Font::Regular, 16, kWhite.alpha(a), Align::Left, in.w - 40), y += 30;
    } else if (deskTab_ == 1) {
        const int minutes[] = {1, 5, 10, 25, 45};
        canvas_.text(in.x + 8, y + 8, tr("Temporizador nuevo, en minutos", "A new timer, in minutes"), Font::Regular, 15, kMuted.alpha(a));
        for (int i = 0; i < 5; i++) button({in.x + float(i) * 90, y + 26, 84, 46}, std::to_string(minutes[i]), kDeskMinutes + minutes[i], false, a);
        y += 90;
        int i = 0;
        for (const Agenda::Timer& t : agenda_.timers) row(i++, t.text.empty() ? tr("Temporizador", "Timer") : t.text, lasts(t.left), t.on, true, true);
        for (const Agenda::Alarm& k : agenda_.alarms) {
            if (y > p.y + p.h - 130) break;
            char h[12];
            std::snprintf(h, sizeof h, "%d:%02d", k.hour, k.minute);
            row(i++, k.text.empty() ? (k.on ? tr("Alarma", "Alarm") : tr("Alarma, apagada", "Alarm, off")) : k.text, h, k.on, true, true);
        }
        button({in.x, p.y + p.h - 66, in.w, 48}, tr("Y  Alarma nueva", "Y  New alarm"), kDeskAlarm, true, a);
    } else if (deskTab_ == 2) {
        const int top = std::clamp(deskRow_ - 5, 0, std::max(0, int(agenda_.notes.size()) - 7));
        for (int i = top; i < int(agenda_.notes.size()) && y < p.y + p.h - 130; i++) {
            const Agenda::Note& n = agenda_.notes[size_t(i)];
            char at[24] = "—";
            if (n.at > 0) {
                const std::tm w = wall(n.at);
                std::strftime(at, sizeof at, wall(double(std::time(nullptr))).tm_yday == w.tm_yday ? "%H:%M" : "%d/%m %H:%M", &w);
            }
            row(i, (n.done ? "✓  " : "") + n.text, at, !n.done, true, true);
        }
        if (agenda_.notes.empty()) canvas_.text(p.cx(), p.cy(), tr("Nada que recordar", "Nothing to remember"), Font::Regular, 18, kMuted.alpha(a), Align::Center);
        button({in.x, p.y + p.h - 66, in.w, 48}, tr("Y  Nota nueva", "Y  New note"), kDeskNote, true, a);
    } else {
        const bool on = agenda_.focusing() != Agenda::Focus::Off, work = agenda_.focusing() != Agenda::Focus::Rest;
        const double whole = (work ? agenda_.workMinutes : agenda_.restMinutes) * 60, left = on ? agenda_.focusLeft() : whole;
        const float cx = p.cx(), cy = in.y + 150, r = 118, part = float(std::clamp(left / whole, 0., 1.));
        std::vector<SDL_FPoint> all, now;
        for (int i = 0; i <= 72; i++) {
            const float t = float(i) / 72 * 6.2831853f;
            const SDL_FPoint q{cx + std::sin(t) * r, cy - std::cos(t) * r};
            all.push_back(q);
            if (float(i) / 72 <= part) now.push_back(q);
        }
        canvas_.stroke(all, 9, Color{1, 1, 1, .12f * a}, Color{1, 1, 1, .12f * a});
        if (now.size() > 1) canvas_.stroke(now, 9, mix(work ? accent_ : kMint, kWhite, .25f).alpha(a), (work ? accent_ : kMint).alpha(a));
        canvas_.text(cx, cy - 6, lasts(left), Font::Light, 62, kWhite.alpha(a), Align::Center), canvas_.text(cx, cy + 46, !on ? tr("Preparado", "Ready") : work ? tr("Concentración", "Focus") : tr("Descanso", "Rest"), Font::Regular, 16, kMuted.alpha(a), Align::Center);
        y = in.y + 296;
        row(0, on ? tr("Terminar", "End it") : tr("Empezar", "Begin"), on ? std::to_string(agenda_.rounds()) + tr(" hechas", " done") : "", true, false, false);
        row(1, tr("Trabajo", "Work"), std::to_string(agenda_.workMinutes) + " min", true, true, false);
        row(2, tr("Descanso", "Rest"), std::to_string(agenda_.restMinutes) + " min", true, true, false);
        canvas_.text(in.x + 8, y + 14, tr("Quien vive en la sala trabaja y descansa contigo", "Whoever lives in the room works and rests with you"), Font::Regular, 14.5f, kMuted.alpha(a), Align::Left, in.w);
    }
}
}  // namespace mnx::ui
