// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/avatar_view.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr double kFade = .22;
constexpr float kTurn = 6.2831853f;
const char* stateName(avatar::State s) {
    static const char* const names[] = {"idle", "listening", "thinking", "speaking", "connecting", "sad", "sad"};
    return names[size_t(s)];
}
bool has(const std::vector<std::string>& list, const std::string& v) { return std::find(list.begin(), list.end(), v) != list.end(); }
}  // namespace

AvatarView::AvatarView(const avatar::Pack& pack, const Clock& clock, media::Clip::DecoderFactory hardware)
    : pack_(pack), clock_(clock), hardware_(std::move(hardware)), last_(clock.now()), born_(clock.now()) {}

AvatarView::~AvatarView() {
    for (auto& [name, c] : clips_) freeClip(c);
    for (SDL_Texture* t : layers_)
        if (t) SDL_DestroyTexture(t);
}

void AvatarView::freeClip(Clip& c) {
    c.player.reset();
    if (c.sheet) SDL_DestroyTexture(c.sheet);
    for (SDL_Texture* t : c.pictures) SDL_DestroyTexture(t);
    c.pictures.clear();
    c.sheet = nullptr;
}

void AvatarView::setState(avatar::State state, const avatar::Look& look, bool asleep) {
    state_ = state;
    look_ = look;
    if (asleep_ && !asleep) react("surprised", 1.1);  // it wakes
    asleep_ = asleep;
}

void AvatarView::react(const std::string& expression, double seconds) {
    reaction_ = expression;
    reactAt_ = clock_.now();
    reactEnd_ = reactAt_ + seconds;
    if (auto i = clips_.find(expression); i != clips_.end()) i->second.began = reactAt_;
}

void AvatarView::setPlaying(bool playing) {
    if (playing == playing_) return;
    playing_ = playing;
    for (auto& [name, c] : clips_)
        if (c.player && (!playing || name == showing_)) playing ? c.player->play() : c.player->pause();
}

SDL_Texture* AvatarView::texture(SDL_Renderer* renderer, media::Picture p, const media::Matte& matte, int& w, int& h) {
    if (!media::cutOut(matte, p.rgba, p.width, p.height)) error_ = "its background is not plain";
    SDL_Texture* t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.width, p.height);
    if (!t) return nullptr;
    SDL_UpdateTexture(t, nullptr, p.rgba.data(), p.width * 4);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    w = p.width, h = p.height;
    bytes_ += p.rgba.size();
    return t;
}

AvatarView::Clip* AvatarView::clip(const std::string& name, SDL_Renderer* renderer) {
    auto a = pack_.animations.find(name);
    if (a == pack_.animations.end()) return nullptr;
    auto [i, fresh] = clips_.try_emplace(name);
    Clip& c = i->second;
    if (!fresh) return &c;
    c.began = clock_.now();
    const avatar::Animation& an = a->second;
    std::string error;
    if (an.kind == avatar::Animation::Kind::Video) {
        media::Player::Filter filter;
        if (an.matte.kind != media::Matte::Kind::None) filter = [m = an.matte](const media::VideoFrame& f) { return media::cutOut(m, f); };
        c.player = std::make_unique<media::Player>(pack_.path + "/" + an.files[0], clock_, hardware_, 4, filter);
        return &c;
    }
    std::vector<media::Picture> pictures;
    if (an.kind == avatar::Animation::Kind::Gif) media::loadGif(pack_.path + "/" + an.files[0], pictures, error);
    else
        for (const std::string& f : an.files) {
            media::Picture p;
            p.seconds = 1 / an.fps;
            if (!media::loadPicture(pack_.path + "/" + f, p, error)) break;
            pictures.push_back(std::move(p));
            if (an.kind == avatar::Animation::Kind::Sheet) break;
        }
    double at = 0;
    for (media::Picture& p : pictures) {
        const double seconds = p.seconds;
        SDL_Texture* t = texture(renderer, std::move(p), an.matte, c.width, c.height);
        if (!t) break;
        if (an.kind == avatar::Animation::Kind::Sheet) {
            c.sheet = t;
            c.width /= an.columns, c.height /= an.rows;
            for (int k = 0; k < an.frames; k++) c.until.push_back(at += seconds);
        } else {
            c.pictures.push_back(t);
            c.until.push_back(at += seconds);
        }
    }
    if ((c.failed = c.until.empty())) {
        error_ = name + ": " + error;
        logf("avatar %s: %s", pack_.id.c_str(), error_.c_str());
    }
    return &c;
}

float AvatarView::weight(const std::string& what) const {
    if (what == "always") return 1;
    if (what == "voice") return voice_;
    if (what == "energy") return look_.energy;
    auto i = weights_.find(what);
    return i == weights_.end() ? 0 : i->second;
}

void AvatarView::update(SDL_Renderer* renderer) {
    const double now = clock_.now();
    const float dt = std::clamp(float(now - last_), 0.f, .1f);
    last_ = now;
    voice_ += (look_.voice - voice_) * (1 - std::exp(-dt * (look_.voice > voice_ ? 38 : 16)));  // it opens sooner than it closes
    const std::string reaction = expression(), wanted = !reaction.empty() ? reaction : asleep_ ? "sleeping" : stateName(state_);
    // Every state and expression comes and goes little by little.
    for (const char* name : {"idle", "listening", "thinking", "speaking", "connecting", "sleeping", "happy", "surprised", "sad", "wave"}) {
        float& w = weights_[name];
        const bool on = wanted == name || (name == std::string(stateName(state_)) && !asleep_ && state_ != avatar::State::Idle);
        w += ((on ? 1.f : 0.f) - w) * (1 - std::exp(-dt * 9));
    }
    if (now - born_ > blinkAt_) {  // now and then, and sometimes twice
        blinks_ = blinks_ * 1103515245u + 12345u + uint32_t(now * 1000);
        blinkAt_ = now - born_ + ((blinks_ >> 16) % 6 == 0 ? .30 : 2.2 + double((blinks_ >> 16) % 300) / 100);
    }
    if (pack_.builtin >= 0) return;
    if (!pack_.layers.empty()) {
        if (!loaded_) {
            loaded_ = true;
            for (const avatar::Layer& l : pack_.layers) {
                media::Picture p;
                int w = 0, h = 0;
                std::string error;
                SDL_Texture* t = nullptr;
                if (!l.file.empty() && media::loadPicture(pack_.path + "/" + l.file, p, error)) t = texture(renderer, std::move(p), {}, w, h);
                if (!l.file.empty() && !t) error_ = l.file + ": " + error;
                layers_.push_back(t);
                sizes_.push_back({w, h});
            }
        }
        if (pack_.animations.empty()) return;
    }
    const std::string name = pack_.nearest(wanted);
    Clip* c = clip(name, renderer);
    if (c && c->player) {
        if (playing_) c->player->play();
        if (c->player->update()) c->video.upload(renderer, *c->player->current());
        if (c->player->state() == media::Player::State::Failed && !c->failed) c->failed = true, error_ = name + ": " + c->player->error();
    }
    const bool there = c && !c->failed && (!c->player || c->video.get());
    if (name != showing_ && (there || showing_.empty())) {
        before_ = showing_;
        showing_ = name;
        changedAt_ = now;
    }
    if (!before_.empty() && now - changedAt_ > kFade) {
        if (Clip* old = before_ != showing_ ? &clips_[before_] : nullptr; old && old->player) old->player->pause();
        before_.clear();
    }
    // The others that show a video keep it for the next time; with many, the ones that are not in use close.
    int open = 0;
    for (auto& [n, k] : clips_) open += k.player != nullptr;
    for (auto i = clips_.begin(); open > 5 && i != clips_.end();) {
        if (i->first == showing_ || i->first == before_ || i->first == name || !i->second.player) ++i;
        else freeClip(i->second), i = clips_.erase(i), open--;
    }
}

bool AvatarView::visible() const {
    if (pack_.builtin >= 0) return true;
    if (!pack_.layers.empty()) return loaded_;
    auto i = clips_.find(showing_);
    return i != clips_.end() && !i->second.failed && (i->second.video.get() || !i->second.until.empty());
}

size_t AvatarView::bytes() const {
    size_t n = bytes_;
    for (const auto& [name, c] : clips_)
        if (c.player) n += c.player->stats().bytes;
    return n;
}
int AvatarView::opens() const {
    int n = 0;
    for (const auto& [name, c] : clips_)
        if (c.player) n += c.player->stats().opens;
    return n;
}

bool AvatarView::drawClip(Canvas& canvas, const std::string& name, float x, float y, float height, float alpha, float light) {
    auto i = clips_.find(name);
    if (i == clips_.end() || alpha <= 0) return false;
    const Clip& c = i->second;
    const avatar::Animation& a = pack_.animations.at(name);
    SDL_Texture* t = nullptr;
    SDL_Rect from{0, 0, c.width, c.height};
    if (c.player) {
        t = c.video.get();
        from.w = c.video.width(), from.h = c.video.height();
    } else if (!c.until.empty()) {
        double at = clock_.now() - c.began;
        at = a.loop ? std::fmod(at, c.until.back()) : std::min(at, c.until.back() - 1e-6);
        const size_t k = size_t(std::upper_bound(c.until.begin(), c.until.end(), at) - c.until.begin());
        const int n = int(std::min(k, c.until.size() - 1));
        t = c.sheet ? c.sheet : c.pictures[size_t(n)];
        if (c.sheet) from.x = n % a.columns * c.width, from.y = n / a.columns * c.height;
    }
    if (!t || !from.h) return false;
    // A video or a picture has no joints: it breathes, leans, hops and beats with the voice as a whole, from its feet.
    const float tt = float(std::fmod(clock_.now(), 3600.)), s = height / float(from.h);
    const bool still = a.kind == avatar::Animation::Kind::Pictures && c.until.size() == 1;
    const float breath = still ? .012f * std::sin(tt * (asleep_ ? 1.1f : 2.1f)) : 0;
    const float hop = float(clock_.now() - reactAt_), jump = hop < .45f ? std::sin(hop / .45f * kTurn / 2) : 0;
    const float sy = s * (1 + breath + .035f * voice_ + .05f * jump), sx = s * (1 - breath * .6f - .02f * voice_ - .03f * jump);
    const float turn = .05f * weight("listening") * (still ? 1 : .4f) + .035f * weight("thinking") * std::sin(tt * 1.3f) * (still ? 1 : .3f);
    const float cs = std::cos(turn), sn = std::sin(turn), w = float(from.w), h = float(from.h);
    y -= height * .05f * jump;
    const Canvas::Affine m{cs * sx, sn * sx, -sn * sy, cs * sy, x - cs * sx * w / 2 + sn * sy * h, y - sn * sx * w / 2 - cs * sy * h};
    canvas.sprite(t, m, from, alpha, light);
    bounds_ = {x - w * sx / 2, y - h * sy, w * sx, h * sy};
    return true;
}

void AvatarView::drawLayers(Canvas& canvas, float x, float y, float height, float alpha, float light) {
    const float s = height / pack_.height, t = float(std::fmod(clock_.now() - born_, 3600.));
    const std::string reaction = expression();
    // Which eyes and which mouth.
    const float toBlink = float(blinkAt_ - (clock_.now() - born_));
    std::string eyes = asleep_ && reaction.empty() ? "closed" : reaction == "happy" || reaction == "wave" ? "happy" : reaction == "surprised" ? "wide" : reaction == "sad" ? "sad"
                     : state_ == avatar::State::Thinking ? "up" : state_ == avatar::State::Error || state_ == avatar::State::Disconnected ? "sad" : "open";
    if (toBlink < .13f && eyes != "happy") eyes = "closed";
    std::string mouth = reaction == "surprised" ? "o" : reaction == "happy" || reaction == "wave" ? "happy" : reaction == "sad" || eyes == "sad" ? "sad" : asleep_ ? "sleep" : "closed";
    if (state_ == avatar::State::Speaking || voice_ > .08f) mouth = voice_ < .10f ? "closed" : voice_ < .32f ? "small" : voice_ < .62f ? "open" : "wide";
    auto offered = [&](auto list, const std::string& v) {
        for (const avatar::Layer& l : pack_.layers)
            if (has(l.*list, v)) return true;
        return false;
    };
    if (!offered(&avatar::Layer::eyes, eyes)) eyes = "open";
    if (mouth == "wide" && !offered(&avatar::Layer::mouth, mouth)) mouth = "open";
    if (!offered(&avatar::Layer::mouth, mouth)) mouth = "closed";
    const std::string now = !reaction.empty() ? reaction : asleep_ ? "sleeping" : stateName(state_);

    struct Joint {
        Canvas::Affine m;
        float alpha;
    };
    std::vector<Joint> joints(pack_.layers.size());
    const Canvas::Affine root{s, 0, 0, s, x - pack_.width * s / 2, y - pack_.height * s};
    for (size_t i = 0; i < pack_.layers.size(); i++) {
        const avatar::Layer& l = pack_.layers[i];
        float dx = 0, dy = 0, turn = 0, sx = 1, sy = 1, a = 0;
        bool fades = false;
        for (const avatar::Motion& m : l.motions) {
            const float v = m.amount * weight(m.with) * (m.hz > 0 ? std::sin(kTurn * (m.hz * t + m.phase)) : 1);
            switch (m.what) {
                case avatar::Motion::What::X: dx += v; break;
                case avatar::Motion::What::Y: dy += v; break;
                case avatar::Motion::What::Rotate: turn += v; break;
                case avatar::Motion::What::ScaleX: sx += v; break;
                case avatar::Motion::What::ScaleY: sy += v; break;
                case avatar::Motion::What::Alpha: a += v, fades = true; break;
            }
        }
        const bool child = l.parent >= 0;
        const Canvas::Affine p = child ? joints[size_t(l.parent)].m : root;
        // The joint's place in its parent: both are given in the canvas, so what is said of one is easy to see in the art.
        const float px = child ? l.x - pack_.layers[size_t(l.parent)].x : l.x, py = child ? l.y - pack_.layers[size_t(l.parent)].y : l.y;
        const float r = turn * kTurn / 360, cs = std::cos(r), sn = std::sin(r), jx = px + dx, jy = py + dy;
        const Canvas::Affine own{cs * sx, sn * sx, -sn * sy, cs * sy, jx, jy};
        joints[i].m = {p.a * own.a + p.c * own.b, p.b * own.a + p.d * own.b, p.a * own.c + p.c * own.d, p.b * own.c + p.d * own.d, p.a * own.e + p.c * own.f + p.e, p.b * own.e + p.d * own.f + p.f};
        joints[i].alpha = (child ? joints[size_t(l.parent)].alpha : 1) * clamp01(fades ? l.alpha + a : l.alpha);
        const bool shows = (l.eyes.empty() || has(l.eyes, eyes)) && (l.mouth.empty() || has(l.mouth, mouth)) && (l.only.empty() || has(l.only, now));
        if (!shows || i >= layers_.size() || !layers_[i]) continue;
        Canvas::Affine d = joints[i].m;
        d.e -= d.a * l.pivotX + d.c * l.pivotY;
        d.f -= d.b * l.pivotX + d.d * l.pivotY;
        canvas.sprite(layers_[i], d, {0, 0, sizes_[i].x, sizes_[i].y}, alpha * joints[i].alpha, light);
    }
    bounds_ = {x - pack_.width * s / 2, y - height, pack_.width * s, height};
}

void AvatarView::draw(Canvas& canvas, float x, float y, float height, float alpha, float light) {
    height *= pack_.scale;
    if (pack_.builtin >= 0) {  // Lumi draws from its middle
        avatar::Look look = look_;
        avatar::State s = state_;
        const std::string e = expression();
        const float jump = float(clock_.now() - reactAt_);
        if (!e.empty() && jump < .5f) y -= height * .12f * std::sin(jump / .5f * kTurn / 2);
        if (asleep_ && e.empty()) s = avatar::State::Disconnected, look.openness = 0, look.energy = .05f;
        if (e == "surprised") look.openness = 1.25f, look.voice = std::max(look.voice, .5f);
        if (e == "happy" || e == "wave") look.openness = .1f, look.energy = 1;
        if (e == "sad") s = avatar::State::Error;
        drawLumi(canvas, x, y - height * .5f, height, look, s, clock_.now() - born_, alpha * light, pack_.builtin);
        bounds_ = {x - height * .45f, y - height, height * .9f, height};
        return;
    }
    const float w = height * .36f;
    canvas.ellipse(x, y - height * .012f, w, height * .035f, Color{0, 0, 0, .34f * alpha * light}, Color{0, 0, 0, 0});
    if (!pack_.layers.empty() && (pack_.animations.empty() || pack_.nearest(showing_).empty())) return drawLayers(canvas, x, y, height, alpha, light);
    const float v = before_.empty() ? 1 : ease(float((clock_.now() - changedAt_) / kFade));
    if (v < 1) drawClip(canvas, before_, x, y, height, alpha, light);
    drawClip(canvas, showing_, x, y, height, alpha * v, light);
}

AvatarView::Part AvatarView::hit(float px, float py) const {
    if (!visible() || !bounds_.has(px, py)) return Part::None;
    // A box is more than a character: its corners are air.
    const float u = (px - bounds_.cx()) / (bounds_.w / 2), v = (py - bounds_.cy()) / (bounds_.h / 2);
    if (u * u * .9f + v * v * .8f > 1) return Part::None;
    return py < bounds_.y + bounds_.h * pack_.head ? Part::Head : Part::Body;
}
}  // namespace mnx::ui
