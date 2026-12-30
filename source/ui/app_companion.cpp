// MuseNX2 — SPDX-License-Identifier: MIT
// Companion: the character fills the screen, near and alive, with nothing over it, and the conversation goes by itself.
// The console stands on the table and one talks to it.
#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr double kNear = 1.6;        // seconds that the camera takes
constexpr double kAgain = 1.2;       // between one conversation and what may open the next
constexpr double kSaid = .28;        // seconds of voice that call, when the voice may call
constexpr double kChip = 3;          // that the way out is seen after a touch
}  // namespace

void App::setCompanion(bool on) {
    if (on == companion_) return;
    if (on && views_.empty()) return;
    companion_ = on;
    companionAt_ = now_;
    chipAt_ = -10;
    saidAt_ = -1;
    calledAt_ = now_;
    logf("companion: %s", on ? "on" : "off");
    if (config_.lastCompanion != on) config_.lastCompanion = on, saveConfig();  // it opens as it was left
    if (!on) desk_ = false;
    if (on) {
        if (!full_) openRoom(selected_);
        hudAt_ = -10;
        talkedBefore_ = talking_;
        // Coming in is asking to talk, if there is somebody to talk to.
        if (!talking_ && vault_.has() && network_.up) toggleTalk();
        else if (!vault_.has() && config_.demo && !demo_) toggleDemo();
        say(vault_.has() || config_.demo ? tr("Habla cuando quieras. B para salir", "Speak whenever you like. B to leave") : tr("Toca al personaje. B para salir", "Touch the character. B to leave"));
    } else {
        if (listening_) microphone_.stop();
        listening_ = false;
        if (talking_ && !talkedBefore_) voice_.hangUp();  // the one that was going on goes on
        hudAt_ = now_;
        if (demo_) toggleDemo();
    }
}

void App::updateCompanion(float dt) {
    const float goal = companion_ && full_ ? 1.f : 0.f;
    near_ += (goal - near_) * (1 - std::exp(-dt * float(3 / kNear)));
    if (std::fabs(near_ - goal) < .001f) near_ = goal;
    if (!companion_) return;
    if (!full_ || editing_) return setCompanion(false);
    AvatarView* v = characterOf(fullRoom_).empty() ? nullptr : castView(characterOf(fullRoom_));

    // It attends: it looks at whoever speaks, and nods when a sentence ends.
    if (talking_ || listening_) {
        if (vad_.voice()) {
            if (heardAt_ < 0) heardAt_ = now_;
            if (v) v->lookAt(0, -.15f, 1.2);
            awakeAt_ = now_;
        } else if (heardAt_ >= 0) {
            if (now_ - heardAt_ > 1.1 && v && !output_.voice().speaking()) v->nod();
            heardAt_ = -1;
        }
    }
    // With nothing to do, it does something of its own now and then.
    if (!talking_ && !demo_ && !asleep_ && v && now_ > mindAt_) {
        const unsigned roll = unsigned(now_ * 977) % 10;
        if (mindAt_ > 0) roll < 6 ? v->nod() : roll < 8 ? v->react("wave", 1.6) : v->react("happy", 1.4);
        mindAt_ = now_ + 14 + double(roll) * 2.3;
    }

    // The voice may call, only if its owner has said so in Settings: the microphone is then open, its sign is always
    // seen, and what it hears is measured here and thrown away until there is a conversation.
    using Mic = audio::Microphone::State;
    const bool may = config_.companionListens && vault_.has() && network_.up && !talking_ && !voice_.active() && !suspended_ && !asleep_ && !checking_ && !safe_ && !muted_ && now_ - calledAt_ > kAgain;
    if (may && !listening_ && !listenFailed_) {
        listening_ = microphone_.start() == Mic::Recording;
        listenFailed_ = !listening_;
        vad_.reset();
        echo_.reset();
        likely_ = 0;
        saidAt_ = -1;
    } else if (!may && listening_) {
        if (!talking_) microphone_.stop();
        listening_ = false;
    }
    if (!listening_) return;
    heard_.resize(microphone_.pcm().available());
    if (!heard_.empty()) {
        heard_.resize(microphone_.pcm().read(heard_.data(), heard_.size()));
        vad_.add(heard_.data(), heard_.size(), audio::Microphone::kRate);
    }
    // Its own room's sound and Muse's last words are not somebody calling.
    // A knock or a fan is loud and is not a voice: what SpeexDSP hears in it says so.
    clean_.clear();
    if (!heard_.empty()) echo_.clean(heard_.data(), heard_.size(), clean_);
    likely_ += (echo_.voiceChance() - likely_) * (1 - std::exp(-dt * 9));
    if (!vad_.voice() || likely_ < .32f || output_.voice().speaking()) saidAt_ = -1;
    else if (saidAt_ < 0) saidAt_ = now_;
    else if (now_ - saidAt_ > kSaid) {
        logf("companion: a voice calls");
        listening_ = false;
        saidAt_ = -1;
        if (v) v->react("wave", 1.2);
        toggleTalk();
    }
}

// The camera: near the character, and never still.
Rect App::cameraRect() const {
    if (near_ <= 0 || views_[size_t(fullRoom_)]->world()) return {0, 0, 1280, 720};  // a room of three dimensions has a camera of its own
    const float n = ease(near_), t = float(std::fmod(now_, 3600.));
    const Place p = placeOf(fullRoom_, {0, 0, 1280, 720});
    // The character takes some two thirds of the height, wherever the room has it.
    const float zoom = 1 + (std::clamp(500 / std::max(60.f, p.height), 1.02f, 1.75f) - 1) * n + .012f * n * std::sin(t * .21f);
    const float cx = 640 - (p.x - 640) * zoom + 7 * std::sin(t * .13f), cy = 400 - (p.y - p.height * .5f - 360) * zoom + 4 * std::sin(t * .17f);
    const float w = 1280 * zoom, h = 720 * zoom, x = 640 + (cx - 640) * n - w / 2, y = 360 + (cy - 360) * n - h / 2;
    return {std::clamp(x, 1280 - w, 0.f), std::clamp(y, 720 - h, 0.f), w, h};  // the room always fills the screen
}

// At night, with nobody moving, the screen goes down by itself; a finger, a button or a voice bring it back.
void App::drawNight(float dt) {
    const bool dark = config_.nightDim && companion_ && (hourNow_ >= 22 || hourNow_ < 7), busy = talking_ || demo_ || touching_ || now_ - awakeAt_ < 25;
    night_ += ((dark ? busy ? .25f : 1.f : 0.f) - night_) * (1 - std::exp(-dt * (busy ? 3.f : .7f)));
    if (night_ > .01f) canvas_.fill({0, 0, 1280, 720}, Color{.05f, .02f, .0f, .58f * night_}, Color{.03f, .01f, .0f, .66f * night_});
}

void App::drawCompanion() {
    drawNight(1.f / 60);
    drawCaption(now_ - chipAt_ < kChip ? 612 : 700);  // over the controls while they are there
    const float in = ease(near_);
    if (microphone_.state() == audio::Microphone::State::Recording) {  // always, whatever else is hidden
        const float beat = .6f + .4f * float(std::sin(now_ * 3));
        canvas_.ellipse(1250, 30, 6, 6, Color{1, .36f, .40f, beat}, Color{1, .36f, .40f, beat});
    }
    if (demo_) {
        const Rect r{1280 - 236, 16, 206, 30};
        canvas_.round(r, 15, Color{1, .78f, .30f, .92f}, Color{1, .68f, .26f, .92f});
        canvas_.text(r.cx(), r.cy(), tr("DEMOSTRACIÓN, no es Muse", "DEMONSTRATION, not Muse"), Font::Bold, 13, Color{.10f, .06f, .02f, 1}, Align::Center);
    }
    drawThread(in);
    const float a = clamp01(float(kChip - (now_ - chipAt_)) / .4f);
    if (a <= 0) return;
    button({30, 26, 128, 46}, tr("B  Salir", "B  Leave"), kCompanionOut, false, a);
    // What is wanted in the middle of a conversation, in one glass: to talk, the microphone, the sound, another room and the settings.
    const bool can = vault_.has() || config_.demo, on = talking_ || demo_;
    const float cell = 62, w = cell * (can ? 8 : 6) + 24, x0 = 640 - w / 2, y = 662;
    canvas_.round({x0, y - 32, w, 64}, 32, Color{.05f, .07f, .12f, .72f * a}, Color{.03f, .05f, .09f, .78f * a});
    canvas_.outline({x0, y - 32, w, 64}, 32, 1.2f, Color{1, 1, 1, .14f * a});
    float x = x0 + 12 + cell / 2;
    const Color ink = kWhite.alpha(a);
    auto spot = [&](int id) {
        const float at = x;
        taps_.push_back({{x - cell / 2, y - 32, cell, 64}, id});
        x += cell;
        return at;
    };
    if (can) {
        const float m = spot(kTalk);
        canvas_.ellipse(m, y, 24, 24, on ? Color{.93f, .27f, .33f, a} : mix(accent_, kWhite, .2f).alpha(a), on ? Color{.93f, .27f, .33f, a} : accent_.alpha(a));
        if (on) canvas_.stroke({{m - 11, y + 4}, {m - 9, y - 2}, {m, y - 5}, {m + 9, y - 2}, {m + 11, y + 4}}, 5.5f, ink, ink);
        else {
            const Color dark{.03f, .07f, .12f, a};
            canvas_.round({m - 4.5f, y - 13, 9, 16}, 4.5f, dark, dark);
            canvas_.stroke({{m - 9, y - 3}, {m - 7, y + 5}, {m, y + 8}, {m + 7, y + 5}, {m + 9, y - 3}}, 2.2f, dark, dark);
        }
        const float q = spot(kQuickMute);
        if (muted_) canvas_.ellipse(q, y, 22, 22, Color{1, .47f, .50f, .9f * a}, Color{1, .47f, .50f, .9f * a});
        canvas_.round({q - 4.5f, y - 13, 9, 16}, 4.5f, ink, ink);
        canvas_.stroke({{q - 9, y - 3}, {q - 7, y + 5}, {q, y + 8}, {q + 7, y + 5}, {q + 9, y - 3}}, 2.2f, ink, ink);
        if (muted_) canvas_.stroke({{q - 13, y - 13}, {q + 13, y + 13}}, 2.6f, ink, ink);
    }
    for (const int side : {-1, 1}) {
        const float v = spot(side < 0 ? kQuickLess : kQuickMore);
        canvas_.stroke({{v - 13, y - 4}, {v - 8, y - 4}, {v - 2, y - 10}, {v - 2, y + 10}, {v - 8, y + 4}, {v - 13, y + 4}, {v - 13, y - 4}}, 2.4f, ink, ink);
        canvas_.stroke({{v + 4, y}, {v + 14, y}}, 2.6f, ink, ink);
        if (side > 0) canvas_.stroke({{v + 9, y - 5}, {v + 9, y + 5}}, 2.6f, ink, ink);
    }
    const float c = spot(kChatOpen);
    canvas_.stroke({{c - 12, y - 10}, {c + 12, y - 10}, {c + 12, y + 5}, {c - 2, y + 5}, {c - 8, y + 11}, {c - 8, y + 5}, {c - 12, y + 5}, {c - 12, y - 10}}, 2.3f, ink, ink);
    const float d = spot(kDeskOpen);
    canvas_.outline({d - 12, y - 10, 24, 22}, 5, 2.3f, ink);
    canvas_.stroke({{d - 11, y - 3}, {d + 11, y - 3}}, 2.3f, ink, ink);
    for (const float q : {-5.f, 5.f}) canvas_.stroke({{d + q, y - 14}, {d + q, y - 9}}, 2.3f, ink, ink);
    const float k = spot(kQuickRoom);
    canvas_.stroke({{k - 12, y + 10}, {k - 12, y - 4}, {k, y - 13}, {k + 12, y - 4}, {k + 12, y + 10}, {k - 12, y + 10}}, 2.4f, ink, ink);
    canvas_.stroke({{k - 3, y - 3}, {k + 3, y + 2}, {k - 3, y + 7}}, 2.4f, ink, ink);
    const float z = spot(kQuickSettings);
    for (int n = -1; n <= 1; n++) {
        const float yy = y + float(n) * 8, dot = z + (n == 0 ? 5 : -5);
        canvas_.stroke({{z - 13, yy}, {z + 13, yy}}, 2.2f, ink, ink), canvas_.ellipse(dot, yy, 3.6f, 3.6f, ink, ink);
    }
}

// What the conversation is doing, in a thread of light at the foot of the screen: it opens with the voice of who speaks,
// a light goes along it while Muse thinks or the call is on its way, and it is not there when nobody talks.
void App::drawThread(float in) {
    const avatar::State s = avatar_.state();
    const bool waits = talking_ && voice_.info().state == muse::VoiceClient::State::Connecting, talks = talking_ || demo_;
    threadAt_ += ((talks || listening_ ? 1.f : 0.f) - threadAt_) * .12f;
    const float a = threadAt_ * in;
    if (a < .02f) return;
    const avatar::Look look = avatar_.look();
    const Color tone{look.r, look.g, look.b, 1};
    const float level = demo_ ? clamp01(output_.voice().level() * 3) : talkLevel(), y = 706;
    threadLevel_ += (level - threadLevel_) * (level > threadLevel_ ? .4f : .12f);
    const float half = talks ? 70 + 190 * threadLevel_ : 26;
    std::vector<SDL_FPoint> left{{640, y}, {640 - half, y}}, right{{640, y}, {640 + half, y}};
    const float w = 3 + 2.5f * threadLevel_, calm = talks ? .85f : .35f;
    canvas_.glow(640, y, half * 1.1f, 16 + 22 * threadLevel_, tone.alpha(.38f * a * calm));
    for (const auto& side : {left, right}) canvas_.stroke(side, w, mix(tone, kWhite, .35f).alpha(a * calm), tone.alpha(0));
    if (waits || s == avatar::State::Thinking) {
        const float go = float(std::fmod(now_ * .55, 2.)), x = 640 + (go < 1 ? ease(go) * 2 - 1 : 1 - ease(go - 1) * 2) * 66;
        canvas_.glow(x, y, 20, 12, tone.alpha(.9f * a));
        canvas_.ellipse(x, y, 4, 4, kWhite.alpha(a), kWhite.alpha(a));
    }
}

// ---- A start that went wrong ---------------------------------------------------------------------------------------

void App::mark(const std::string& what) {
    if (guard_) what.empty() ? guard_->passed() : guard_->step(what);
}

// What the last start says of itself, and what is turned off because of it.
void App::learnFromLastStart() {
    if (!guard_) return report_.set("last_run", diag::Status::Pending, "");
    const std::string& where = guard_->lastStep();
    if (guard_->crashed()) {
        logf("the last time it ended in the middle of: %s", where.c_str());
        report_.set("last_run", diag::Status::Error, "stopped at \"" + where + "\", version " + guard_->lastVersion() + ", " + std::to_string(guard_->badStarts()) + " bad starts in a row; see musenx2.log.previous");
        if (where.rfind("radio: ", 0) == 0 && config_.radio != Config::Radio::Bridge) {
            config_.radio = Config::Radio::Bridge;
            saveConfig();
            say(tr("La radio de la consola se quedó parada: queda apagada", "The console's radio got stuck: it is now off"));
        } else if ((where.rfind("decoder", 0) == 0 || where == "closing: rooms" || where == "closing: characters") && (config_.decoder == DecoderChoice::Hardware || !config_.hardwareProved.empty())) {
            config_.decoder = DecoderChoice::Software;
            config_.hardwareProved.clear();
            saveConfig();
            say(tr("El decodificador de hardware se quedó parado: queda apagado", "The hardware decoder got stuck: it is now off"));
        } else if (!safe_) {
            say(tr("La última vez se cerró de golpe. Mira Diagnóstico", "It closed suddenly the last time. See Diagnostics"));
        }
    } else {
        // Closed from HOME, by turning the console off, or by itself without a word: it is not known which.
        const std::string& was = guard_->lastDoing();
        report_.set("last_run", diag::Status::Available, was.empty() ? "it closed as it should" : "it was closed from outside, in: " + was);
    }
    report_.set("safe_mode", safe_ ? diag::Status::Pending : diag::Status::Available, safe_ ? "on: FFmpeg, one video, no microphone, no files of the user, no radio" : "off");
    if (safe_) say(tr("Modo seguro: solo lo esencial", "Safe mode: only the essential"));
}
}  // namespace mnx::ui
