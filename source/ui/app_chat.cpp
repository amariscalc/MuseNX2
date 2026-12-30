// MuseNX2 — SPDX-License-Identifier: MIT
// The chat in writing, over the room: the character goes on there, thinks while Muse works and answers with its face.
#include <algorithm>
#include <cmath>
#include <ctime>

#include "avatar/mood.h"
#include "core/log.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr Rect kChatRect{700, 24, 556, 672};
constexpr float kLine = 26, kText = 18;
constexpr char kKept[] = "MNX2CHT1";
constexpr double kSaveEvery = 4;
std::string clockOf(double at) {
    if (at <= 0) return "";
    const std::time_t t = std::time_t(at), now = std::time(nullptr);
    const std::tm a = *std::localtime(&t), b = *std::localtime(&now);
    char s[24];
    std::strftime(s, sizeof s, a.tm_yday == b.tm_yday && a.tm_year == b.tm_year ? "%H:%M" : "%d/%m  %H:%M", &a);
    return s;
}
}  // namespace

void App::loadChat() {
    std::string kept;
    if (config_.keepChat && vault_.has() && muse::Vault::open(platform::dataPath("chat.bin"), kept, kKept, 24u << 20)) chat_.load(kept);
    chatSaved_ = chat_.version();
}

void App::saveChat(bool now) {
    if (chat_.version() == chatSaved_ || (!now && now_ - chatSavedAt_ < kSaveEvery)) return;
    chatSaved_ = chat_.version(), chatSavedAt_ = now_;
    if (config_.keepChat && vault_.has() && !muse::Vault::keep(platform::dataPath("chat.bin"), chat_.save(), kKept)) logf("chat: it could not be kept");
}

void App::dropChat() {
    chat_.clear();
    std::remove(platform::dataPath("chat.bin").c_str());
    std::remove(platform::dataPath("chat.bin.new").c_str());
    chatSaved_ = chat_.version();
}

void App::openChat(bool open) {
    if (open && views_.empty()) return;
    if (open) desk_ = false;
    if (open && !full_) {
        openRoom(selected_);
        if (!full_) wantOpen_ = selected_, wantAt_ = now_;  // its video is still opening
    }
    chatOpen_ = open;
    chatList_ = false;
    chatScroll_ = 0;
    if (!open) hudAt_ = now_;
}

void App::writeChat() {
    if (!vault_.has()) return say(tr("Para escribir a Muse hay que emparejar antes, en Muse", "To write to Muse, pair first, in Muse"));
    std::string text;
    if (!platform::askText(tr("Escribe a Muse", "Write to Muse"), 500, text)) return;
    sendChat(text);
}

void App::sendChat(const std::string& text) {
    if (!chat_.say(text)) return;
    chatScroll_ = 0;
    if (session_.state() != muse::SessionState::Open) {
        say(tr("Saldrá en cuanto Muse conecte", "It goes as soon as Muse connects"));
        session_.retryNow();
    }
    if (AvatarView* v = castView(characterOf(selected_))) v->nod();
}

void App::updateChat(float dt) {
    chatAt_ += ((chatOpen_ && full_ ? 1.f : 0.f) - chatAt_) * (1 - std::exp(-dt * 9));
    if (chatOpen_ && !full_ && wantOpen_ < 0) chatOpen_ = false;
    saveChat(false);
    if (vault_.has() != chatPaired_) {  // the chat goes with the pairing
        if (chatPaired_) dropChat();
        chatPaired_ = vault_.has();
    }
    const uint64_t v = chat_.version();
    if (v == chatSeen_) return;
    chatSeen_ = v;
    const muse::Chat::Talk t = chat_.current();
    // The character is with the chat when nobody is talking to it.
    const bool thinks = chat_.busy() && !talking_ && !demo_ && session_.state() == muse::SessionState::Open;
    if (thinks != chatThinks_ && !talking_ && !demo_) {
        chatThinks_ = thinks;
        if (thinks) avatar_.converse(avatar::State::Thinking);
        else avatar_.apply(avatar::Trigger::Reset);
    }
    if (!t.messages.empty()) {
        const muse::Chat::Message& last = t.messages.back();
        if (!last.mine && last.done && !last.voice && last.key != chatFelt_) {
            if (!chatFelt_.empty() && last.at > 0 && std::time(nullptr) - last.at < 30) {
                const std::string mood = avatar::moodOf(last.text.substr(0, 400));
                express(mood.empty() || mood == "thinking" ? "happy" : mood, 2.2);
                if (!chatOpen_ && agenda_.focusing() != Agenda::Focus::Work) say(std::string("Muse: ") + last.text.substr(0, 70));
                if (config_.sound && !chatOpen_ && agenda_.focusing() != Agenda::Focus::Work) output_.ring();
            }
            chatFelt_ = last.key;
        }
    }
    if (chatFelt_.empty()) chatFelt_ = "-";
    // The lines of each message, once: with the letters that come, only the last one changes.
    std::map<std::string, Bubble> next;
    chatOrder_.clear();
    for (const auto& m : t.messages) {
        if (m.text.empty()) continue;
        Bubble b;
        const auto old = chatLines_.find(m.key);
        if (old != chatLines_.end() && old->second.text == m.text) b = std::move(old->second);
        else {
            b.text = m.text;
            size_t from = 0;
            while (from <= m.text.size()) {
                size_t end = m.text.find('\n', from);
                if (end == std::string::npos) end = m.text.size();
                std::vector<std::string> lines = wrap(m.text.substr(from, end - from), Font::Regular, kText, 400);
                if (lines.empty() && end < m.text.size()) lines.push_back("");
                b.lines.insert(b.lines.end(), lines.begin(), lines.end());
                from = end + 1;
            }
            b.wide = 0;
            for (const std::string& l : b.lines) b.wide = std::max(b.wide, canvas_.textWidth(l, Font::Regular, kText));
        }
        b.mine = m.mine, b.voice = m.voice, b.done = m.done, b.state = int(m.state), b.when = clockOf(m.at);
        chatOrder_.push_back(m.key);
        next[m.key] = std::move(b);
    }
    chatLines_ = std::move(next);
}

bool App::handleChat(Button b) {
    if (!chatOpen_) return false;
    if (chatList_) {
        const auto all = chat_.talks();
        const int n = int(all.size()) + 1;
        if (b == Button::Up || b == Button::Down) chatPick_ = (chatPick_ + (b == Button::Down ? 1 : n - 1)) % n;
        else if (b == Button::A) act(kChatTalk + chatPick_);
        else if (b == Button::Y && chatPick_ > 0 && chatPick_ < n) act(kChatErase);
        else if (b == Button::B || b == Button::L || b == Button::R) chatList_ = false;
        return true;
    }
    switch (b) {
        case Button::Up: chatScroll_ += 160; return true;
        case Button::Down: chatScroll_ = std::max(0.f, chatScroll_ - 160); return true;
        case Button::A:
            if (talking_) return false;
            [[fallthrough]];
        case Button::Y: writeChat(); return true;
        case Button::L:
        case Button::R: chatList_ = true, chatPick_ = 0; return true;
        case Button::B: openChat(false); return true;
        case Button::X: return false;  // to speak, in the same conversation
        case Button::Left:
        case Button::Right: return true;
        default: return false;
    }
}

bool App::actChat(int id) {
    if (id >= kChatRetry && id < kChatRetry + 100) {  // counted from the last one
        if (size_t(id - kChatRetry) < chatOrder_.size()) chat_.retry(chatOrder_[chatOrder_.size() - 1 - size_t(id - kChatRetry)]);
        return true;
    }
    if (id >= kChatTalk && id < kChatTalk + 40) {
        const auto all = chat_.talks();
        const int i = id - kChatTalk;
        if (i == 0) chat_.start();
        else if (i <= int(all.size())) chat_.choose(all[size_t(i - 1)].id);
        chatList_ = false, chatScroll_ = 0;
        return true;
    }
    switch (id) {
        case kChatOpen: openChat(!chatOpen_); return true;
        case kChatWrite: writeChat(); return true;
        case kChatList: chatList_ = !chatList_, chatPick_ = 0; return true;
        case kChatPanel: return true;
        case kChatErase: {
            const auto all = chat_.talks();
            if (chatPick_ > 0 && chatPick_ <= int(all.size())) chat_.forget(all[size_t(chatPick_ - 1)].id), say(tr("Borrada de aquí. Muse conserva la suya", "Deleted from here. Muse keeps its own"));
            chatPick_ = 0;
            return true;
        }
        default: return false;
    }
}

// The bubble that opens it.
void App::drawChatDot(const Rect& r, float a) {
    canvas_.glass(r, r.h / 2, a);
    const float x = r.cx(), y = r.cy();
    const Color ink = kWhite.alpha(a);
    canvas_.stroke({{x - 12, y - 9}, {x + 12, y - 9}, {x + 12, y + 6}, {x - 2, y + 6}, {x - 8, y + 12}, {x - 8, y + 6}, {x - 12, y + 6}, {x - 12, y - 9}}, 2.3f, ink, ink);
    for (int i = -1; i <= 1; i++) canvas_.ellipse(x + float(i) * 6, y - 1.5f, 1.7f, 1.7f, ink, ink);
    taps_.push_back({r, kChatOpen});
}

void App::drawChat() {
    if (chatAt_ < .01f) return;
    const float a = ease(chatAt_);
    Rect p = kChatRect;
    p.x += (1 - a) * 90;
    canvas_.glass(p, 30, a, {.04f, .06f, .10f, .62f});
    taps_.push_back({p, kChatPanel});
    const muse::Chat::Talk t = chat_.current();
    const std::string name = link_ && !link_->info().museName.empty() ? link_->info().museName : "Muse";
    // Whose it is, and how the link is.
    canvas_.text(p.x + 28, p.y + 34, t.id.empty() ? name : t.title.empty() ? tr("Conversación nueva", "New conversation") : t.title, Font::Bold, 22, kWhite.alpha(a), Align::Left, 330);
    const bool open = session_.state() == muse::SessionState::Open;
    const std::string how = !vault_.has() ? tr("Sin emparejar", "Not paired") : !open ? sessionText() : chat_.busy() ? (chat_.doing().empty() ? tr("Pensando…", "Thinking…") : chat_.doing()) :
                            chat_.following() ? tr("Conectado", "Connected") : tr("Abriendo el chat…", "Opening the chat…");
    canvas_.ellipse(p.x + 34, p.y + 61, 4.5f, 4.5f, (open ? kMint : kMuted).alpha(a), (open ? kMint : kMuted).alpha(a));
    canvas_.text(p.x + 46, p.y + 61, how, Font::Regular, 15, kMuted.alpha(a), Align::Left, 330);
    button({p.x + p.w - 176, p.y + 22, 104, 44}, chatList_ ? tr("Volver", "Back") : tr("L  Todas", "L  All"), kChatList, false, a);
    const Rect shut{p.x + p.w - 62, p.y + 22, 44, 44};
    canvas_.round(shut, 22, Color{1, 1, 1, .12f * a}, Color{1, 1, 1, .08f * a});
    for (const float s : {-1.f, 1.f}) canvas_.stroke({{shut.cx() - 7, shut.cy() - 7 * s}, {shut.cx() + 7, shut.cy() + 7 * s}}, 2.6f, kWhite.alpha(a), kWhite.alpha(a));
    taps_.push_back({shut, kChatOpen});

    const Rect in{p.x + 14, p.y + 88, p.w - 28, p.h - 88 - 84};
    const SDL_Rect clip{int(in.x * canvas_.scale()), int(in.y * canvas_.scale()), int(in.w * canvas_.scale()), int(in.h * canvas_.scale())};
    if (chatList_) {
        const auto all = chat_.talks();
        const int seen = int(in.h / 72), top = std::clamp(chatPick_ - seen + 1, 0, std::max(0, int(all.size()) + 1 - seen));
        for (int k = 0; k < seen && top + k <= int(all.size()); k++) {
            const int i = top + k;
            const Rect r{in.x + 6, in.y + float(k) * 72, in.w - 12, 64};
            canvas_.round(r, 20, Color{1, 1, 1, .09f * a}, Color{1, 1, 1, .05f * a});
            if (i == chatPick_) focus(r, 20, a);
            if (!i) canvas_.text(r.x + 22, r.cy(), tr("+   Conversación nueva", "+   New conversation"), Font::Bold, 18, accent_.alpha(a));
            else {
                const auto& one = all[size_t(i - 1)];
                canvas_.text(r.x + 22, r.y + 22, one.id.empty() ? std::string(tr("Chat principal", "Main chat")) : one.title.empty() ? tr("Sin título", "No title") : one.title, Font::Bold, 17, kWhite.alpha(a), Align::Left, 360);
                if (!one.messages.empty()) canvas_.text(r.x + 22, r.y + 45, one.messages.back().text.substr(0, 120), Font::Regular, 14, kMuted.alpha(a), Align::Left, 460);
                canvas_.text(r.x + r.w - 18, r.y + 22, clockOf(one.at), Font::Regular, 13, kMuted.alpha(a), Align::Right);
            }
            taps_.push_back({r, kChatTalk + i});
        }
    } else {
        float total = 0;
        for (const std::string& k : chatOrder_) total += float(chatLines_[k].lines.size()) * kLine + 44;
        chatScroll_ = std::clamp(chatScroll_, 0.f, std::max(0.f, total + 20 - in.h));
        chatShown_ += (chatScroll_ - chatShown_) * .3f;
        SDL_RenderFlush(renderer_);
        SDL_RenderSetClipRect(renderer_, &clip);
        float y = in.y + in.h - 6 + chatShown_;
        if (total < in.h - 60) y = in.y + total + 10;  // few of them: from the top
        const bool dots = chat_.busy() && (t.messages.empty() || t.messages.back().mine || t.messages.back().done);
        if (dots) {
            if (total >= in.h - 60) y -= 46;
            const Rect r{in.x + 6, y + 2, 74, 38};
            canvas_.round(r, 19, Color{1, 1, 1, .12f * a}, Color{1, 1, 1, .08f * a});
            for (int i = 0; i < 3; i++) {
                const float up = std::max(0.f, float(std::sin(now_ * 6 - i * .7))) * 5;
                canvas_.ellipse(r.x + 21 + float(i) * 16, r.cy() - up, 4, 4, kWhite.alpha(.8f * a), kWhite.alpha(.8f * a));
            }
        }
        for (size_t n = chatOrder_.size(); n-- > 0;) {
            const Bubble& b = chatLines_[chatOrder_[n]];
            const float h = float(b.lines.size()) * kLine + 20, w = std::max(54.f, b.wide + 36);
            y -= h + 24;
            if (y > in.y + in.h) continue;
            if (y + h < in.y) break;
            const Rect r{b.mine ? in.x + in.w - w - 6 : in.x + 6, y, w, h};
            const bool bad = b.state == int(muse::Chat::State::Failed), going = b.state == int(muse::Chat::State::Sending);
            if (b.mine) canvas_.round(r, 20, mix(accent_, kWhite, .16f).alpha((going ? .55f : .95f) * a), accent_.alpha((going ? .55f : .95f) * a));
            else canvas_.round(r, 20, Color{1, 1, 1, .17f * a}, Color{1, 1, 1, .11f * a});
            for (size_t l = 0; l < b.lines.size(); l++)
                if (const float ly = y + 23 + float(l) * kLine; ly > in.y - 20 && ly < in.y + in.h + 20)
                    canvas_.text(r.x + 18, ly, b.lines[l], Font::Regular, kText, b.mine ? Color{.03f, .06f, .11f, a} : kWhite.alpha(a));
            std::string foot = bad ? tr("No ha salido. Toca para reintentar", "Not sent. Touch to try again") : going ? tr("Enviando…", "Sending…") : b.when;
            if (b.voice) foot = std::string(tr("por voz", "by voice")) + (foot.empty() ? "" : "  ·  " + foot);
            canvas_.text(b.mine ? r.x + r.w - 6 : r.x + 8, y + h + 11, foot, Font::Regular, 12.5f, (bad ? Color{1, .55f, .55f, 1} : kMuted).alpha(a), b.mine ? Align::Right : Align::Left);
            if (const size_t back = chatOrder_.size() - 1 - n; bad && back < 100 && r.y > in.y - 20) taps_.push_back({r, kChatRetry + int(back)});
        }
        SDL_RenderFlush(renderer_);
        SDL_RenderSetClipRect(renderer_, nullptr);
        if (chatOrder_.empty() && !dots) {
            canvas_.text(p.cx(), in.cy() - 16, vault_.has() ? tr("Escribe la primera línea", "Write the first line") : tr("Empareja con Muse para escribirle", "Pair with Muse to write to it"), Font::Bold, 20, kWhite.alpha(.9f * a), Align::Center, 440);
            canvas_.text(p.cx(), in.cy() + 16, tr("Hablar y escribir son la misma conversación", "Speaking and writing are the same conversation"), Font::Regular, 15, kMuted.alpha(a), Align::Center, 460);
        }
    }
    // Where to write, and to speak.
    const Rect box{p.x + 16, p.y + p.h - 70, p.w - 32 - 66, 52}, mic{p.x + p.w - 72, p.y + p.h - 72, 56, 56};
    canvas_.round(box, 26, Color{1, 1, 1, .13f * a}, Color{1, 1, 1, .09f * a});
    canvas_.text(box.x + 24, box.cy(), tr("Escribe a Muse…", "Write to Muse…"), Font::Regular, 18, kMuted.alpha(a));
    canvas_.text(box.x + box.w - 22, box.cy(), "Y", Font::Bold, 15, kMuted.alpha(a), Align::Right);
    taps_.push_back({box, kChatWrite});
    const Color tone = talking_ ? Color{.93f, .27f, .33f, 1} : accent_, ink = (talking_ ? kWhite : Color{.03f, .07f, .12f, 1}).alpha(a);
    canvas_.ellipse(mic.cx(), mic.cy(), 27, 27, mix(tone, kWhite, .15f).alpha(a), tone.alpha(a));
    if (talking_) canvas_.stroke({{mic.cx() - 12, mic.cy() + 4}, {mic.cx() - 9, mic.cy() - 2}, {mic.cx(), mic.cy() - 5}, {mic.cx() + 9, mic.cy() - 2}, {mic.cx() + 12, mic.cy() + 4}}, 5.5f, ink, ink);
    else {
        canvas_.round({mic.cx() - 4.5f, mic.cy() - 13, 9, 16}, 4.5f, ink, ink);
        canvas_.stroke({{mic.cx() - 9, mic.cy() - 3}, {mic.cx() - 7, mic.cy() + 5}, {mic.cx(), mic.cy() + 8}, {mic.cx() + 7, mic.cy() + 5}, {mic.cx() + 9, mic.cy() - 3}}, 2.2f, ink, ink);
    }
    taps_.push_back({mic, kTalk});
}
}  // namespace mnx::ui
