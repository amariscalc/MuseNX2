// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/room_view.h"

#include <algorithm>

namespace mnx::ui {
namespace {
constexpr double kFade = .35;
}

RoomView::RoomView(const rooms::Room& room, const Clock& clock, media::Clip::DecoderFactory hardware)
    : room_(room), clock_(clock), hardware_(std::move(hardware)), live_(LiveScene::make(room.scene)) {}

RoomView::Track* RoomView::track(const std::string& file) {
    auto& t = tracks_[file];
    if (!t) {
        t = std::make_unique<Track>();
        t->player = std::make_unique<media::Player>(file, clock_, hardware_);
    }
    return t.get();
}

void RoomView::setClip(const std::string& name, bool night) {
    if (live_) return;
    std::string file = room_.clip(name, night);
    if (file.empty()) file = room_.clip("loop", night);
    Track* t = track(file);
    if (t == wanted_) return;
    if (wanted_ && wanted_ != shown_ && wanted_ != before_) wanted_->player->pause();  // it never got to show
    wanted_ = t;
    if (!shown_) shown_ = t;
    if (playing_) t->player->play();
}

void RoomView::preload(const std::string& name, bool night) {
    const std::string file = room_.clip(name, night);
    if (!file.empty()) track(file);
}

void RoomView::release(bool all) {
    if (playing_) return;
    if (all) {
        shown_ = wanted_ = before_ = nullptr;
        tracks_.clear();
        return;
    }
    for (auto i = tracks_.begin(); i != tracks_.end();) {
        Track* t = i->second.get();
        i = t == shown_ || t == wanted_ || t == before_ ? std::next(i) : tracks_.erase(i);
    }
}

void RoomView::restart(const std::string& name, bool night) {
    auto i = tracks_.find(room_.clip(name, night));
    if (i != tracks_.end() && i->second.get() != shown_ && i->second.get() != wanted_ && i->second.get() != before_) tracks_.erase(i);
}

media::Player* RoomView::playerOf(const std::string& name, bool night) const {
    auto i = tracks_.find(room_.clip(name, night));
    return i == tracks_.end() ? nullptr : i->second->player.get();
}

size_t RoomView::bytes() const {
    size_t n = 0;
    for (auto& [file, t] : tracks_) n += t->player->stats().bytes;
    return n;
}

void RoomView::setPlaying(bool playing) {
    if (playing == playing_) return;
    playing_ = playing;
    for (Track* t : {shown_, wanted_, before_}) {
        if (!t) continue;
        if (playing) t->player->play();
        else t->player->pause();
    }
}

void RoomView::update(SDL_Renderer* renderer) {
    if (live_) return playing_ ? live_->update(clock_.now(), hour_) : void();
    for (auto& [file, t] : tracks_)
        if (t->player->update()) t->texture.upload(renderer, *t->player->current());
    // The next video comes in only when its first picture is there. One that fails leaves the room as it was.
    if (wanted_ && wanted_ != shown_ && wanted_->texture.get()) {
        before_ = shown_;
        shown_ = wanted_;
        fadeAt_ = clock_.now();
    }
    if (before_ && clock_.now() - fadeAt_ > kFade) {
        if (before_ != shown_ && before_ != wanted_) before_->player->pause();
        before_ = nullptr;
    }
}

Rect RoomView::cover(const VideoTexture& t, const Rect& r) {
    const float video = float(t.width()) / float(std::max(1, t.height())), place = r.w / std::max(1.f, r.h);
    if (video > place) return {(1 - place / video) / 2, 0, place / video, 1};
    return {0, (1 - video / place) / 2, 1, video / place};
}

SDL_FPoint RoomView::place(const Rect& r, float u, float v) const {
    const float wide = r.w / std::max(1.f, r.h) * 9 / 16;
    const Rect c = live_ ? (wide < 1 ? Rect{(1 - wide) / 2, 0, wide, 1} : Rect{0, (1 - 1 / wide) / 2, 1, 1 / wide}) : visible() ? cover(shown_->texture, r) : Rect{0, 0, 1, 1};
    return {r.x + (u - c.x) / c.w * r.w, r.y + (v - c.y) / c.h * r.h};
}

void RoomView::draw(Canvas& canvas, const Rect& r, float radius, float light, float alpha) {
    if (live_) return live_->draw(canvas, r, radius, light, alpha);
    if (!visible()) return;
    const float v = ease(float((clock_.now() - fadeAt_) / kFade));
    if (before_ && before_->texture.get() && v < 1)
        canvas.image(before_->texture.get(), r, radius, cover(before_->texture, r), alpha, light);
    canvas.image(shown_->texture.get(), r, radius, cover(shown_->texture, r), before_ ? alpha * v : alpha, light);
}

int RoomView::texturesCreated() const {
    int n = 0;
    for (auto& [file, t] : tracks_) n += t->texture.created();
    return n;
}

bool RoomView::failed() const { return !live_ && shown_ && shown_->player->state() == media::Player::State::Failed && !visible(); }
std::string RoomView::error() const { return shown_ ? shown_->player->error() : ""; }
}  // namespace mnx::ui
