// MuseNX2 — SPDX-License-Identifier: MIT
// The part of App that has to do with talking to Muse: the microphone, the call, what is seen of it and its controls.
#include <algorithm>
#include <cmath>

#include "avatar/mood.h"
#include "core/log.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
using Client = muse::VoiceClient;
constexpr size_t kMostCaption = 2000;
constexpr size_t kBefore = 24000 * 6 / 10;  // of what the user says, kept in case that they are speaking over Muse
constexpr double kSameTalk = 600;           // a conversation that ended less than this ago goes on
constexpr double kKeyTail = .8;             // the microphone stays a moment after the button, for the last word
}  // namespace

std::string App::talkEnd(Client::End end) const {
    using E = Client::End;
    switch (end) {
        case E::Muse: return tr("Muse ha terminado la conversación", "Muse ended the conversation");
        case E::Idle: return tr("Conversación terminada: no hablaba nadie", "Conversation over: nobody was speaking");
        case E::Limit: return tr("Conversación terminada: demasiado larga", "Conversation over: too long");
        case E::Unpaired: return tr("Primero hay que emparejar, en Muse", "Pair first, in Muse");
        case E::Refused: return tr("Muse no ha aceptado la llamada", "Muse did not take the call");
        case E::Unreachable: return tr("No se llega a Muse", "Muse cannot be reached");
        case E::Asleep: return waker_.view().canWake ? tr("Tu Muse sigue dormido. Prueba en un minuto", "Your Muse is still asleep. Try in a minute") : tr("Tu Muse duerme y no se deja despertar desde aquí: abre la app Muse", "Your Muse is asleep and cannot be woken from here: open the Muse app");
        case E::Lost: return tr("Se ha perdido la conversación", "The conversation was lost");
        default: return "";
    }
}

void App::toggleTalk() {
    if (demo_ || (!talking_ && !vault_.has() && config_.demo && full_)) return toggleDemo();
    if (talking_) {
        voice_.hangUp();
        return;
    }
    if (voice_.active()) return;  // the last one is still saying goodbye
    if (checking_) return say(tr("Espera a que acabe la prueba", "Wait for the test to end"));
    if (safe_) return say(tr("En modo seguro no hay conversación", "There is no conversation in safe mode"));
    if (!vault_.has()) return say(tr("Para hablar con Muse hay que emparejar antes, en Muse", "To talk to Muse, pair first, in Muse"));
    if (!network_.up) return say(tr("No hay red", "There is no network"));
    avatar_.endPreview();
    Client::Options o;
    o.halfDuplex = !config_.talkOver;
    o.outputLatency = output_.latency();
    o.idle = config_.hush, o.longest = config_.longest * 60;
    if (now_ - lastTalkAt_ < kSameTalk) o.thread = lastThread_;
    if (const std::string side = chat_.currentId(); !side.empty()) o.thread = side;  // the one that is being written
    if (!voice_.start(o)) return say(tr("No se ha podido empezar", "It could not start"));
    session_.retryNow();  // whoever wants to talk does not wait for the next try of the link
    talking_ = true;
    if (AvatarView* v = castView(characterOf(selected_)); v && v->speechless() && !v->lips().set() && !mouthSaid_) {
        mouthSaid_ = true;
        say(tr("Para que mueva la boca: Avatars › Tamaño y sitio › Boca", "To make its mouth move: Avatars › Size and place › Mouth"));
    }
    muted_ = micFailed_ = replying_ = holdButton_ = holdTouch_ = false;
    caption_.clear();
    captionAt_ = -10;
    vad_.reset();
    gain_.reset();
    echo_.reset();
    before_.clear();
    moodAt_ = 0;
    output_.setEcho(&echo_);  // it learns the room whatever the settings say: they may change in the middle
    voice_.setSilent(config_.talk == TalkMode::PushToTalk);
    if (!companion_) hudAt_ = now_;
    avatar_.apply(avatar::Trigger::Reset);
    avatar_.apply(avatar::Trigger::ConnectStarted);
}

void App::stopTalking() {
    const Client::Info i = voice_.info();
    keepSaid();
    talking_ = false;
    calledAt_ = now_;
    if (!i.threadId.empty()) lastThread_ = i.threadId, lastTalkAt_ = now_;
    microphone_.stop();
    output_.setEcho(nullptr);
    avatar_.apply(avatar::Trigger::Reset);
    logf("voice: over (%s), calls %d, sent %llu, quiet %llu, dropped %llu, gaps %llu, reply %.0f ms", Client::endName(i.end), i.calls,
         (unsigned long long)i.sent, (unsigned long long)i.quiet, (unsigned long long)i.dropped, (unsigned long long)output_.voice().gaps(), i.replyMs);
    const std::string why = talkEnd(i.end);
    if (!why.empty()) say(why);
    if (i.end == Client::End::Lost || i.end == Client::End::Unreachable || i.end == Client::End::Refused || i.end == Client::End::Asleep) avatar_.apply(avatar::Trigger::Failed);
    else if (!network_.up) avatar_.apply(avatar::Trigger::LinkLost);
    updateReport();
}

void App::updateTalk() {
    if (!talking_) return;
    if (!voice_.active()) return stopTalking();
    const Client::Info i = voice_.info();
    const bool live = i.state == Client::State::Live;
    // The microphone is open only in a call that has been taken, and with it muted the device itself closes.
    using Mic = audio::Microphone::State;
    const bool push = config_.talk == TalkMode::PushToTalk, held = holdButton_ || holdTouch_;
    if (held) heldAt_ = now_;
    const bool wanted = live && !muted_ && !micFailed_ && !suspended_ && (!push || now_ - heldAt_ < kKeyTail);
    if (wanted && microphone_.state() != Mic::Recording) {
        if (microphone_.start() != Mic::Recording) {
            micFailed_ = true;  // Muse can still be heard
            say(microphone_.state() == Mic::NoDevice ? tr("No hay micrófono: solo podrás escuchar", "No microphone: you can only listen")
                                                     : std::string(tr("El micrófono ha fallado: ", "The microphone failed: ")) + microphone_.error());
        }
    } else if (!wanted && microphone_.state() == Mic::Recording) {
        microphone_.stop();
    }
    voice_.setSilent(muted_ || micFailed_ || suspended_ || (push && !held));
    if (microphone_.state() == Mic::Recording) {
        heard_.resize(microphone_.pcm().available());
        if (!heard_.empty()) {
            heard_.resize(microphone_.pcm().read(heard_.data(), heard_.size()));
            vad_.add(heard_.data(), heard_.size(), audio::Microphone::kRate);
            // Automatic: only where there is a noise to take away. Otherwise Muse gets the voice as it is.
            if (vad_.noise() > 260) noisyFor_ = std::min(4., noisyFor_ + double(heard_.size()) / audio::Microphone::kRate);
            else if (vad_.noise() < 160) noisyFor_ = 0;
            echo_.setQuiet(config_.quiet == Config::Quiet::On || (config_.quiet == Config::Quiet::Automatic && (noisyFor_ >= 2 || echo_.quiet())));
            clean_.clear();
            echo_.clean(heard_.data(), heard_.size(), clean_);
            const bool treated = config_.talkOver || echo_.quiet();
            before_.insert(before_.end(), clean_.begin(), clean_.end());
            if (before_.size() > kBefore) before_.erase(before_.begin(), before_.end() - long(kBefore));
            if (echo_.over()) {
                echo_.heardOver();
                if (config_.bargeIn && !push && output_.voice().speaking()) {  // the user speaks over Muse: it lets them
                    logf("voice: the user speaks over Muse");
                    voice_.interrupt(before_.data(), before_.size());
                    bargedAt_ = now_;
                    if (AvatarView* v = castView(characterOf(full_ ? fullRoom_ : selected_))) v->react("surprised", .5);
                }
            }
            std::vector<int16_t>& out = treated ? clean_ : heard_;
            gain_.run(out, vad_.voice(), audio::Microphone::kRate);
            voice_.hear(out.data(), out.size());
        }
    }

    muse::VoiceEvent e;
    while (voice_.next(e)) {
        using K = muse::VoiceEvent::Kind;
        switch (e.kind) {
            case K::Ready:
                if (avatar_.state() == avatar::State::Connecting) avatar_.apply(avatar::Trigger::Connected);
                break;
            case K::Started:
                replying_ = true;
                keepSaid();
                newCaption("");
                break;
            case K::Done: replying_ = false; break;
            case K::Words:
                if (caption_.size() < kMostCaption) caption_ += e.text;
                captionAt_ = now_;
                break;
            case K::AllWords:
                newCaption(e.text.substr(0, kMostCaption));
                captionAt_ = now_;
                break;
            case K::Flush:
            case K::UserSpeaks:
                replying_ = false;
                keepSaid();
                newCaption("");
                break;
            case K::Suppressed: say(tr("Muse no lo ha tomado como dirigido a ella", "Muse did not take that as said to it")); break;
            default: break;
        }
    }
    if (live) {
        // Only what really happens: the sound of Muse in the speaker, its work, and the microphone.
        const bool sounds = output_.voice().speaking();
        if (sounds) captionAt_ = now_;
        avatar_.converse(sounds ? avatar::State::Speaking : i.working || replying_ ? avatar::State::Thinking : avatar::State::Listening);
    } else if (i.state == Client::State::Connecting && avatar_.state() != avatar::State::Connecting && !avatar_.previewing()) {
        avatar_.apply(avatar::Trigger::Reset);  // calling again
        avatar_.apply(avatar::Trigger::ConnectStarted);
    }
}

float App::talkLevel() const {
    if (output_.voice().speaking()) return clamp01(std::sqrt(output_.voice().level()) * 1.5f);
    return microphone_.state() == audio::Microphone::State::Recording ? clamp01(std::sqrt(microphone_.level()) * 1.6f) : 0;
}

void App::handleTalk(Button b) {  // at full screen, during a conversation
    if (b == Button::Minus) {
        muted_ = !muted_;
        say(muted_ ? tr("Micrófono cerrado", "Microphone closed") : tr("Micrófono abierto", "Microphone open"));
    }
    if (b == Button::A) {
        if (config_.talk == TalkMode::PushToTalk && !muted_) holdButton_ = true;
        // Whoever holds the button wants to speak: Muse stops.
        if (output_.voice().speaking()) voice_.interrupt();
    }
}

void App::drawVoiceBars(float x, float y, float w, float h, float a) {
    // The last second and a half of real sound, the newest in the middle.
    if (now_ - barAt_ > 1. / 30) {
        barAt_ = now_;
        for (size_t i = kBars - 1; i > 0; i--) bars_[i] = bars_[i - 1];
        bars_[0] = talkLevel();
    }
    const avatar::Look look = avatar_.look();
    const Color tone{look.r, look.g, look.b, 1};
    const float step = w / float(kBars * 2), thick = step * .55f;
    for (size_t i = 0; i < kBars; i++) {
        const float v = std::max(.06f, bars_[i]) * h / 2, fade = 1 - float(i) / float(kBars);
        const Color c = mix(tone, kWhite, .3f * fade).alpha(a * (.25f + .75f * fade));
        for (float side : {-1.f, 1.f}) {
            if (!i && side > 0) continue;
            canvas_.round({x + side * float(i) * step - thick / 2, y - v, thick, v * 2}, thick / 2, c, c);
        }
    }
}

std::vector<std::string> App::wrap(const std::string& s, Font font, float size, float width) {
    std::vector<std::string> lines;
    std::string line, word;
    auto put = [&] {
        if (word.empty()) return;
        const std::string longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && canvas_.textWidth(longer, font, size) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = longer;
        }
        word.clear();
    };
    for (char c : s) {
        if (c == ' ' || c == '\n' || c == '\t') put();
        else word += c;
    }
    put();
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// The words arrive long before their sound: they come out at the pace of what is left to be heard.
// What Muse has said in the call goes to the chat too.
void App::keepSaid() {
    if (talking_ && !caption_.empty()) chat_.heard(caption_, chat_.currentId());
}

void App::newCaption(const std::string& text) {
    if (text.compare(0, std::min(text.size(), size_t(captionShown_)), caption_, 0, std::min(text.size(), size_t(captionShown_))) != 0 || text.empty()) captionShown_ = 0, moodAt_ = 0;
    caption_ = text;
    captionAt_ = now_;
}

void App::updateCaption(float dt) {
    const double left = double(caption_.size()) - captionShown_, sound = output_.voice().waiting();
    if (left <= 0) return;
    if (output_.voice().speaking()) captionShown_ += std::max(4., std::min(60., left / std::max(.25, sound))) * dt;
    else if (sound < .01 && now_ - captionAt_ > 1.2) captionShown_ = double(caption_.size());  // there was no sound to follow
    captionShown_ = std::min(captionShown_, double(caption_.size()));
    // Each sentence that has been said may have its face.
    for (size_t i = moodAt_; i < std::min(caption_.size(), size_t(captionShown_)); i++)
        if (caption_[i] == '.' || caption_[i] == '!' || caption_[i] == '?' || caption_[i] == '\n') {
            const std::string mood = talking_ ? avatar::moodOf(caption_.substr(moodAt_, i + 1 - moodAt_)) : "";
            moodAt_ = i + 1;
            if (!mood.empty() && now_ - moodShown_ > 3) moodShown_ = now_, express(mood, 1.5);
        }
}

void App::drawCaption(float low) {
    if (!config_.captions || caption_.empty() || captionShown_ < 1) return;
    size_t cut = size_t(captionShown_);
    while (cut < caption_.size() && caption_[cut] != ' ') cut++;  // whole words
    const std::string shown = caption_.substr(0, cut);
    const float show = ease(float((4.5 - (now_ - captionAt_)) / .5));
    if (show <= 0) return;
    // Beside the chat or the desk, in what they leave.
    const float side = ease(std::max(chatAt_, deskAt_)), cx = 640 - 262 * side;
    const std::string key = (side > .5f ? "|" : "") + shown;
    if (key != wrapped_) wrapped_ = key, captionLines_ = wrap(shown, Font::Bold, 23, side > .5f ? 640.f : 860.f);
    const size_t n = std::min<size_t>(captionLines_.size(), 3), from = captionLines_.size() - n;
    float w = 0;
    for (size_t k = 0; k < n; k++) w = std::max(w, canvas_.textWidth(captionLines_[from + k], Font::Bold, 23));
    const float h = float(n) * 32 + 22, y = low - h;
    canvas_.round({cx - w / 2 - 26, y, w + 52, h}, 22, Color{.02f, .04f, .08f, .68f * show}, Color{.02f, .04f, .08f, .68f * show});
    for (size_t k = 0; k < n; k++) canvas_.text(cx, y + 27 + float(k) * 32, captionLines_[from + k], Font::Bold, 23, kWhite.alpha(show), Align::Center, 870);
}

void App::drawTalk(float hud) {
    if (demo_) return drawDemo(hud);
    const Client::Info i = voice_.info();
    const bool live = talking_ && i.state == Client::State::Live, push = config_.talk == TalkMode::PushToTalk;
    // In the immersive mode the controls come when they are called; the words and the open microphone's sign stay.
    const float a = config_.immersive || !talking_ ? hud : 1;
    const float base = 628;
    if (talking_) drawCaption(a > .5f ? base - 58 : 690);
    if (microphone_.state() == audio::Microphone::State::Recording && a < 1) {
        const float beat = .6f + .4f * float(std::sin(now_ * 3));
        canvas_.ellipse(1244, 696, 5, 5, Color{1, .36f, .40f, beat}, Color{1, .36f, .40f, beat});
    }
    if (a <= 0) return;

    const Rect main{640 - 38, base - 38, 76, 76};
    if (!talking_) {
        canvas_.glow(main.cx(), main.cy(), 74, 74, accent_.alpha(.35f * a));
        canvas_.round(main, 38, mix(accent_, kWhite, .28f).alpha(a), accent_.alpha(a));
        const Color ink{.03f, .07f, .12f, a};
        canvas_.round({main.cx() - 7, main.cy() - 20, 14, 25}, 7, ink, ink);
        canvas_.stroke({{main.cx() - 14, main.cy() - 5}, {main.cx() - 10, main.cy() + 8}, {main.cx(), main.cy() + 12}, {main.cx() + 10, main.cy() + 8}, {main.cx() + 14, main.cy() - 5}}, 3, ink, ink);
        canvas_.stroke({{main.cx(), main.cy() + 12}, {main.cx(), main.cy() + 20}}, 3, ink, ink);
        canvas_.text(640, base + 56, !vault_.has() && config_.demo ? tr("X  Demostración", "X  Demonstration") : tr("X  Hablar con Muse", "X  Talk to Muse"), Font::Bold, 16, kWhite.alpha(a), Align::Center);
        taps_.push_back({{640 - 70, base - 50, 140, 125}, kTalk});
        return;
    }
    const Rect panel{640 - 290, base - 46, 580, 92};
    canvas_.round(panel, 46, Color{.04f, .07f, .13f, .84f * a}, Color{.03f, .05f, .10f, .88f * a});
    canvas_.outline(panel, 46, 1.4f, Color{1, 1, 1, .13f * a});
    drawVoiceBars(640, base - 10, 330, 46, live ? a : a * .35f);
    std::string line;
    if (i.state == Client::State::Ending) line = tr("Terminando…", "Ending…");
    else if (i.waking) line = format(tr("Despertando a tu Muse…  %.0f s", "Waking your Muse…  %.0f s"), waker_.view().since);
    else if (!live) line = i.calls || i.again ? tr("Recuperando la conversación…", "Bringing the conversation back…") : tr("Llamando a Muse…", "Calling Muse…");
    else if (output_.voice().speaking()) line = push ? tr("Mantén A para interrumpir y hablar", "Hold A to cut in and speak") : tr("A interrumpe", "A cuts in");
    else if (muted_ || micFailed_) line = tr("Micrófono cerrado", "Microphone closed");
    else if (vad_.clipping()) line = tr("Demasiado cerca: el sonido se satura", "Too close: the sound clips");
    else if (push) line = holdButton_ || holdTouch_ ? tr("Suelta para que responda", "Let go for an answer") : tr("Mantén A para hablar", "Hold A to speak");
    else if (i.working || replying_) line = tr("Muse piensa…", "Muse is thinking…");
    else line = vad_.voice() ? tr("Te escucha", "It hears you") : tr("Habla cuando quieras", "Speak whenever you like");
    canvas_.text(640, base + 29, line, Font::Regular, 16, kMuted.alpha(a), Align::Center, 340);
    if (live) taps_.push_back({{640 - 180, panel.y, 360, panel.h}, kCut});

    auto round = [&](float cx, Color c) { canvas_.ellipse(cx, base, 31, 31, c.alpha(a), c.alpha(a)); };
    const float left = panel.x + 47, right = panel.x + panel.w - 47;
    round(left, muted_ || micFailed_ ? Color{1, .47f, .50f, 1} : Color{1, 1, 1, .15f});
    canvas_.round({left - 5.5f, base - 15, 11, 19}, 5.5f, kWhite.alpha(a), kWhite.alpha(a));
    canvas_.stroke({{left - 11, base - 3}, {left - 8, base + 7}, {left, base + 10}, {left + 8, base + 7}, {left + 11, base - 3}}, 2.4f, kWhite.alpha(a), kWhite.alpha(a));
    if (muted_ || micFailed_) canvas_.stroke({{left - 14, base - 14}, {left + 14, base + 14}}, 3, kWhite.alpha(a), kWhite.alpha(a));
    taps_.push_back({{left - 45, panel.y, 82, panel.h}, kMute});
    round(right, Color{.93f, .27f, .33f, 1});
    canvas_.stroke({{right - 14, base + 5}, {right - 12, base - 3}, {right, base - 7}, {right + 12, base - 3}, {right + 14, base + 5}}, 7, kWhite.alpha(a), kWhite.alpha(a));
    taps_.push_back({{right - 37, panel.y, 82, panel.h}, kTalk});
}
}  // namespace mnx::ui
