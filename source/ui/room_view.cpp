// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/room_view.h"

#include "core/zip.h"

#include "ui/figures.h"

#include <algorithm>

namespace mnx::ui {
namespace {
constexpr double kFade = .35;
}

RoomView::RoomView(const rooms::Room& room, const Clock& clock, media::Clip::DecoderFactory hardware)
    : room_(room), clock_(clock), hardware_(std::move(hardware)), live_(room.world.empty() ? LiveScene::make(room.scene) : std::make_unique<WorldView>(room.world, room.path)) {
    if (!room.world.empty()) world_ = static_cast<WorldView*>(live_.get());
    if (const std::string d = room_.path + "/depth.png"; isFile(d)) depth_ = media::PictureLoader::want(d);
    if (live_) live_->setAccent({room_.r, room_.g, room_.b, 1});
    props_.set(room_.props);
    props_.folders({room_.path});
}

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
        if (world_) world_->sleep();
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
    size_t n = world_ ? world_->bytes() : 0;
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
    if (depth_ && depth_->done) {  // from a picture to a net: the nearest of each part, so that an edge goes with what is before
        if (!depth_->pictures.empty()) {
            const media::Picture& p = depth_->pictures[0];
            constexpr int kA = Canvas::Relief::kAcross, kD = Canvas::Relief::kDown;
            for (int y = 0; y <= kD; y++)
                for (int x = 0; x <= kA; x++) {
                    int most = 0;
                    for (int j = -1; j <= 1; j++)
                        for (int i = -1; i <= 1; i++) {
                            const int px = std::clamp(x * (p.width - 1) / kA + i * p.width / kA / 3, 0, p.width - 1), py = std::clamp(y * (p.height - 1) / kD + j * p.height / kD / 3, 0, p.height - 1);
                            most = std::max(most, int(p.rgba[size_t(py * p.width + px) * 4]));
                        }
                    relief_.near.push_back(float(most) / 255);
                }
            // Where the character stands does not move, so that it keeps its feet on the floor.
            const int fx = std::clamp(int(room_.avatarX * kA), 0, kA), fy = std::clamp(int((room_.avatarY + room_.avatarSize / 2) * kD), 0, kD);
            relief_.still = relief_.near[size_t(fy * (kA + 1) + fx)];
        }
        depth_ = nullptr;
    }
    if (playing_) props_.update(clock_.now(), hour_, sky_), air_.update(clock_.now(), hour_, sky_);
    if (live_) return playing_ ? live_->update(clock_.now(), hour_) : void();
    for (auto& [file, t] : tracks_)
        if (t->player->update()) t->texture.upload(renderer, *t->player->current()), t->player->uploaded();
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

Rect RoomView::all(const Rect& r) const {
    const SDL_FPoint a = place(r, 0, 0), b = place(r, 1, 1);
    return {a.x, a.y, b.x - a.x, b.y - a.y};
}

Color RoomView::light() const { return live_ ? mix(kWhite, live_->ambient().tint, .8f) : hour_ >= 19 || hour_ < 7 ? Color{.72f, .76f, .95f, 1} : kWhite; }

namespace {
struct Inside {  // nothing of a room is seen out of its place
    SDL_Renderer* renderer;
    Inside(Canvas& c, const Rect& r) : renderer(c.renderer()) {
        const SDL_Rect clip{int(r.x * c.scale()), int(r.y * c.scale()), int(std::ceil(r.w * c.scale())), int(std::ceil(r.h * c.scale()))};
        SDL_RenderSetClipRect(renderer, &clip);
    }
    ~Inside() { SDL_RenderSetClipRect(renderer, nullptr); }
};
Color dim(Color c, float l) { return {c.r * l, c.g * l, c.b * l, 1}; }
}  // namespace

void RoomView::setSky(const rooms::Sky& sky) {
    using K = rooms::Sky::Kind;
    given_ = sky;
    sky_ = {};
    if (room_.weather == "sky") sky_ = sky;
    else if (room_.weather == "rain" || room_.weather == "snow" || room_.weather == "fog") sky_.kind = room_.weather == "rain" ? K::Rain : room_.weather == "snow" ? K::Snow : K::Fog, sky_.much = .7f;
    if (asked_ >= 0) sky_.kind = K(asked_), sky_.much = asked_ ? .8f : 0;
    // A scene hears of a change, and not of each picture: a finger on its window has the last word.
    if (live_ && (!room_.weather.empty() || asked_ >= 0) && told_ != int(sky_.kind)) told_ = int(sky_.kind), scenic_ = live_->setSky(sky_);
}

void RoomView::preview(const rooms::Room& draft, const rooms::Sky& sky, double hour) {
    using K = rooms::Sky::Kind;
    hour_ = draft.hour(hour);
    sky_ = draft.weather == "sky" ? sky : rooms::Sky();
    if (draft.weather == "rain" || draft.weather == "snow" || draft.weather == "fog") sky_.kind = draft.weather == "rain" ? K::Rain : draft.weather == "snow" ? K::Snow : K::Fog, sky_.much = .7f;
    if (live_) {
        live_->update(clock_.now(), hour_);
        if (told_ != int(sky_.kind)) told_ = int(sky_.kind), scenic_ = live_->setSky(sky_);
    }
    air_.update(clock_.now(), hour_, sky_);
}

void RoomView::nextWeather() {
    using K = rooms::Sky::Kind;
    const K all[] = {K::Clear, K::Rain, K::Storm, K::Snow, K::Fog};
    int at = 0;
    for (int i = 0; i < 5; i++)
        if (sky_.kind == all[i]) at = i;
    asked_ = int(all[(at + 1) % 5]);
    setSky(given_);
}

void RoomView::drawAir(Canvas& canvas, const rooms::Room& room, const Rect& r, float effects, float alpha) {
    if (!Atmosphere::wanted(room) && asked_ < 0) return;
    rooms::Room as = room;
    if (live_ && as.light == "clock") as.light.clear();  // a drawn room has that light already
    if (asked_ >= 0) as.weather = "sky";
    const Rect whole = all(r);
    air_.draw(canvas, as, whole, r, as.light.empty() ? std::vector<Atmosphere::Lamp>() : props_.lamps(whole), !scenic_ && !props_.window(), effects, alpha);
}

void RoomView::drawFront(Canvas& canvas, const Rect& r, float l, float alpha) {
    if (props_.props().empty()) return;
    Inside inside(canvas, r);
    props_.draw(canvas, all(r), true, dim(light(), l), alpha, room_.shadows, live_ ? live_->ambient().side : 0);
}

void RoomView::draw(Canvas& canvas, const Rect& r, float radius, float light, float alpha) {
    struct Behind {  // whatever is drawn below, the things go over it
        RoomView& v;
        Canvas& c;
        const Rect& r;
        float l, a;
        ~Behind() {
            if (v.props_.props().empty() || !v.visible()) return;
            Inside inside(c, r);
            v.props_.draw(c, v.all(r), false, dim(v.light(), l), a, v.room_.shadows, v.live_ ? v.live_->ambient().side : 0);
        }
    } behind{*this, canvas, r, light, alpha};
    if (live_) return live_->draw(canvas, r, radius, light, alpha);
    if (!visible()) return;
    const float v = ease(float((clock_.now() - fadeAt_) / kFade));
    const bool moves = deep() && radius < 1 && (cameraX_ != 0 || cameraY_ != 0);
    auto picture = [&](Track* t, float a) {
        if (moves) canvas.relief(t->texture.get(), r, cover(t->texture, r), relief_, cameraX_, cameraY_, a, light);
        else canvas.image(t->texture.get(), r, radius, cover(t->texture, r), a, light);
    };
    if (before_ && before_->texture.get() && v < 1) picture(before_, alpha);
    picture(shown_, before_ ? alpha * v : alpha);
}

int RoomView::texturesCreated() const {
    int n = 0;
    for (auto& [file, t] : tracks_) n += t->texture.created();
    return n;
}

bool RoomView::failed() const { return !live_ && shown_ && shown_->player->state() == media::Player::State::Failed && !visible(); }
std::string RoomView::error() const { return shown_ ? shown_->player->error() : ""; }
}  // namespace mnx::ui
