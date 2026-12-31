// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/avatar_view.h"

#include <algorithm>
#include <cmath>

#include "audio/shape.h"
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
// The part of a picture that has something, 0 to 1. The whole of it when it is empty or has no edge of its own.
Rect filled(const uint8_t* rgba, int w, int h, int stride) {
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; y += 2)
        for (int x = 0; x < w; x += 2)
            if (rgba[size_t(y) * size_t(stride) + size_t(x) * 4 + 3] > 40) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    if (x1 < x0 || y1 < y0) return {0, 0, 1, 1};
    return {float(x0) / float(w), float(y0) / float(h), float(std::min(w, x1 + 2) - x0) / float(w), float(std::min(h, y1 + 2) - y0) / float(h)};
}
bool whole(const Rect& b) { return b.w > .985f && b.h > .985f; }
void to(float& v, float& speed, float goal, float stiff, float damp, float dt) {
    for (int k = 0, n = std::max(1, int(std::ceil(dt / .004f))); k < n; k++) speed += ((goal - v) * stiff - speed * damp) * dt / float(n), v += speed * dt / float(n);
}
bool has(const std::vector<std::string>& list, const std::string& v) { return std::find(list.begin(), list.end(), v) != list.end(); }
}  // namespace

AvatarView::AvatarView(const avatar::Pack& pack, const Clock& clock, media::Clip::DecoderFactory hardware, const avatar::Dress& dress, const std::vector<std::string>& wear)
    : pack_(pack), clock_(clock), hardware_(std::move(hardware)), rig_(pack_), due_(pack_.emitters.size()), last_(clock.now()), born_(clock.now()) {
    if (!pack_.model.empty()) model_ = std::make_unique<ModelView>(pack_.path + "/" + pack_.model, dress, wear);
}

AvatarView::~AvatarView() {
    for (auto& [name, c] : clips_) freeClip(c);
    for (SDL_Texture* t : layers_)
        if (t) SDL_DestroyTexture(t);
    for (SDL_Texture* t : bitPictures_)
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
    squashSpeed_ += expression == "surprised" ? 2.4f : 1.5f;
    rig_.hit(expression == "sad" ? 40.f : 140.f);
    if (auto i = clips_.find(expression); i != clips_.end()) i->second.began = reactAt_;
}

void AvatarView::setPlaying(bool playing) {
    if (playing == playing_) return;
    playing_ = playing;
    for (auto& [name, c] : clips_)
        if (c.player && (!playing || name == showing_)) playing ? c.player->play() : c.player->pause();
}

SDL_Texture* AvatarView::texture(SDL_Renderer* renderer, const media::Picture& p, int& w, int& h, Rect* box) {
    if (box) *box = filled(p.rgba.data(), p.width, p.height, p.width * 4);
    SDL_Texture* t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.width, p.height);
    if (!t) return nullptr;
    SDL_UpdateTexture(t, nullptr, p.rgba.data(), p.width * 4);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    w = p.width, h = p.height;
    Canvas::count(p.rgba.size());
    bytes_ += p.rgba.size();
    return t;
}

AvatarView::Clip* AvatarView::clip(const std::string& name, SDL_Renderer* renderer) {
    auto a = pack_.animations.find(name);
    if (a == pack_.animations.end()) return nullptr;
    auto [i, fresh] = clips_.try_emplace(name);
    Clip& c = i->second;
    if (!fresh) return ready(name, c, renderer), &c;
    c.began = clock_.now();
    const avatar::Animation& an = a->second;
    std::string error;
    if (an.kind == avatar::Animation::Kind::Video) {
        media::Player::Filter filter;
        if (an.matte.kind != media::Matte::Kind::None) filter = [m = an.matte, ground = std::make_shared<media::Ground>()](const media::VideoFrame& f) { return media::cutOut(m, f, ground.get()); };
        c.player = std::make_unique<media::Player>(pack_.path + "/" + an.files[0], clock_, hardware_, 4, filter);
        return &c;
    }
    const bool gif = an.kind == avatar::Animation::Kind::Gif;
    for (size_t k = 0; k < (gif || an.kind == avatar::Animation::Kind::Sheet ? 1 : an.files.size()); k++) c.coming.push_back(media::PictureLoader::want(pack_.path + "/" + an.files[k], an.matte, gif));
    ready(name, c, renderer);
    return &c;
}

// Makes the textures of a clip once its pictures have come, if there is room for them in this picture of the screen.
void AvatarView::ready(const std::string& name, Clip& c, SDL_Renderer* renderer) {
    if (c.coming.empty()) return;
    const avatar::Animation& an = pack_.animations.at(name);
    size_t bytes = 0;
    for (const auto& job : c.coming) {
        if (!job->done) return;
        for (const media::Picture& p : job->pictures) bytes += p.rgba.size();
    }
    if (!media::PictureLoader::may(bytes)) return;
    std::vector<media::Picture> pictures;
    std::string error;
    for (const auto& job : c.coming) {
        if (job->pictures.empty()) {
            error = job->error;
            break;
        }
        if (!job->plain) error_ = "its background is not plain";
        for (media::Picture& p : job->pictures) {
            if (!job->gif) p.seconds = 1 / an.fps;
            pictures.push_back(std::move(p));
        }
    }
    c.coming.clear();
    c.began = clock_.now();
    double at = 0;
    for (media::Picture& p : pictures) {
        const double seconds = p.seconds;
        Rect box;
        SDL_Texture* t = texture(renderer, p, c.width, c.height, an.kind == avatar::Animation::Kind::Sheet ? nullptr : &box);
        if (!t) break;
        if (an.kind != avatar::Animation::Kind::Sheet) {
            if (c.pictures.empty()) c.box = box;
            c.sharp = !whole(box);
        } else c.sharp = true;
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
}

void AvatarView::nod() {
    squashSpeed_ -= 2.6f;
    rig_.hit(55);
}

void AvatarView::lookAt(float x, float y, double seconds) {
    gazeX_ = std::clamp(x, -1.f, 1.f), gazeY_ = std::clamp(y, -1.f, 1.f);
    gazeUntil_ = clock_.now() + seconds;
}

void AvatarView::update(SDL_Renderer* renderer) {
    renderer_ = renderer;
    const double now = clock_.now();
    const float dt = std::clamp(float(now - last_), 0.f, .1f);
    last_ = now;
    voice_ += (look_.voice - voice_) * (1 - std::exp(-dt * (look_.voice > voice_ ? 38 : 16)));  // it opens sooner than it closes
    const std::string reaction = expression(), wanted = !reaction.empty() ? reaction : asleep_ ? "sleeping" : stateName(state_);
    // With nobody to look at, it looks around: a glance, a while, and back to the front.
    if (now > gazeUntil_ && now - born_ > glanceAt_) {
        seed_ = seed_ * 1103515245u + 12345u;
        const bool away = gazeX_ == 0 && gazeY_ == 0 && !asleep_ && state_ != avatar::State::Listening;
        gazeX_ = away ? float(int(seed_ >> 16) % 200 - 100) / 130 : 0;
        gazeY_ = away ? float(int(seed_ >> 8) % 200 - 100) / 260 : 0;
        glanceAt_ = now - born_ + (away ? .8 + double((seed_ >> 20) % 100) / 80 : 2.5 + double((seed_ >> 20) % 100) / 25);
    }
    avatar::Rig::Now rig;
    rig.expression = wanted;
    rig.state = asleep_ || state_ == avatar::State::Idle ? "" : stateName(state_);
    rig.energy = look_.energy, rig.voice = voice_, rig.low = look_.low, rig.mid = look_.mid, rig.high = look_.high;
    rig.gazeX = asleep_ ? 0 : gazeX_, rig.gazeY = asleep_ ? 0 : gazeY_;
    // A stress of the voice moves the head a little, and now and then the eyes go with it.
    slow_ += (look_.voice - slow_) * (1 - std::exp(-dt * 3));
    if (state_ == avatar::State::Speaking && !asleep_ && look_.voice > slow_ + .26f && now - beatAt_ > .85) {
        beatAt_ = now;
        squashSpeed_ -= 1.2f;
        rig_.hit(22);
        seed_ = seed_ * 1103515245u + 12345u;
        if ((seed_ >> 16) % 3 == 0 && now > gazeUntil_) lookAt(float(int(seed_ >> 8) % 100 - 50) / 160, float(int(seed_ >> 18) % 60 - 40) / 200, .9);
        rig.gazeX = gazeX_, rig.gazeY = gazeY_;
    }
    face(rig.eyes, rig.mouth);
    // A mouth is seen for three pictures at least, or it trembles; closing it does not wait.
    if (rig.mouth != shape_ && (now - shapeAt_ > .05 || rig.mouth == "closed" || now < shapeAt_)) shape_ = rig.mouth, shapeAt_ = now;
    rig.mouth = shape_;
    rig_.update(dt, rig);
    // A character of one piece: its weight goes up and down behind the voice, and it leans to where it looks.
    to(squash_, squashSpeed_, voice_, 260, 17, dt);
    to(lean_, leanSpeed_, rig.gazeX * .035f + .05f * weight("listening") - .03f * weight("sad") + .035f * weight("thinking") * float(std::sin(now * 1.3)), 60, 9, dt);
    // Of one piece and with no mouth: its body says that it is the one who speaks. Slow waves for the sentence, and the
    // bands of the voice for its syllables; attention, when it listens; and something of its own when it thinks.
    if (pack_.presence) {
        const float speaks = weight("speaking"), listens = weight("listening"), thinks = weight("thinking"), t = float(std::fmod(now, 3600.));
        aura_ += (speaks * (.35f + .65f * voice_) + listens * .30f + thinks * (.30f + .15f * std::sin(t * 3)) - aura_) * (1 - std::exp(-dt * 7));
        leanSpeed_ += dt * speaks * (2.6f * std::sin(t * 2.3f) * voice_ + 1.8f * (look_.mid - look_.low) * std::sin(t * 5.1f));
        rise_ += (listens * .012f + speaks * .018f * std::fabs(std::sin(t * 3.4f)) * voice_ - rise_) * (1 - std::exp(-dt * 10));
    }
    wide_ += (std::clamp(1 + .5f * (look_.mid + look_.high * .6f - look_.low), .72f, 1.14f) - wide_) * (1 - std::exp(-dt * 20));
    updateBits(dt);
    if (now - born_ > blinkAt_) {  // now and then, and sometimes twice
        blinks_ = blinks_ * 1103515245u + 12345u + uint32_t(now * 1000);
        blinkAt_ = now - born_ + ((blinks_ >> 16) % 6 == 0 ? .30 : 2.2 + double((blinks_ >> 16) % 300) / 100);
    }
    if (bitPictures_.empty() && !pack_.emitters.empty()) {
        bitPictures_.resize(pack_.emitters.size()), bitSizes_.resize(pack_.emitters.size());
        for (const avatar::Emitter& e : pack_.emitters) bitsComing_.push_back(e.file.empty() ? nullptr : media::PictureLoader::want(pack_.path + "/" + e.file));
    }
    for (size_t i = 0; i < bitsComing_.size(); i++)
        if (auto& job = bitsComing_[i]; job && job->done) {
            if (!job->pictures.empty()) bitPictures_[i] = texture(renderer, job->pictures[0], bitSizes_[i].x, bitSizes_[i].y);
            job = nullptr;
        }
    if (pack_.builtin >= 0) return;
    if (model_) {
        ModelView::Now n;
        n.expression = wanted, n.speaking = state_ == avatar::State::Speaking || voice_ > .08f, n.asleep = asleep_ && reaction.empty();
        n.gazeX = rig.gazeX, n.gazeY = rig.gazeY, n.voice = voice_, n.low = look_.low, n.mid = look_.mid, n.high = look_.high;
        n.energy = energy_, n.at = now - born_, n.blink = blinkAt_ - (now - born_) < .13;
        n.stance = stance_.doing, n.steps = stance_.steps, n.tall = stance_.tall, n.room = room_, n.every = every_;
        model_->setView(stance_.yaw, stance_.pitch);
        const float s = side_ == 0 ? -.45f : side_ * .9f;
        model::Light l;
        l.from = {s, .75f, .9f};
        l.key = {l.key.x * tint_.r, l.key.y * tint_.g, l.key.z * tint_.b}, l.sky = {l.sky.x * tint_.r, l.sky.y * tint_.g, l.sky.z * tint_.b};
        if (state_ != avatar::State::Idle) l.rim = {.4f + .6f * look_.r, .4f + .6f * look_.g, .4f + .6f * look_.b};
        model_->setLight(l), model_->update(dt, n);
        showing_ = model_->playing(), error_ = model_->error();
        return;
    }
    if (!pack_.layers.empty()) {
        if (layers_.empty()) {
            layers_.resize(pack_.layers.size()), sizes_.resize(pack_.layers.size());
            for (const avatar::Layer& l : pack_.layers) layersComing_.push_back(l.file.empty() ? nullptr : media::PictureLoader::want(pack_.path + "/" + l.file));
        }
        if (!loaded_) {  // it comes in when it is whole
            loaded_ = true;
            for (size_t i = 0; i < layersComing_.size(); i++) {
                auto& job = layersComing_[i];
                if (!job) continue;
                if (!job->done || (!job->pictures.empty() && !media::PictureLoader::may(job->pictures[0].rgba.size()))) {
                    loaded_ = false;
                    continue;
                }
                if (!job->pictures.empty()) layers_[i] = texture(renderer, job->pictures[0], sizes_[i].x, sizes_[i].y);
                if (!layers_[i]) error_ = pack_.layers[i].file + ": " + job->error;
                job = nullptr;
            }
        }
        if (pack_.animations.empty()) return;
    }
    // Muse's own clips say more than the seven states: work that goes on, a long wait, and a joy that is a big one.
    if (state_ != avatar::State::Thinking) thinksSince_ = now;
    std::string finer = wanted;
    if (wanted == "thinking" && now - thinksSince_ > 18 && pack_.animations.count("waiting")) finer = "waiting";
    else if (wanted == "thinking" && now - thinksSince_ > 6 && pack_.animations.count("making")) finer = "making";
    else if (wanted == "happy" && pack_.animations.count("milestone")) finer = "milestone";
    const std::string name = pack_.nearest(finer);
    Clip* c = clip(name, renderer);
    if (c && c->player) {
        if (playing_) c->player->play();
        if (c->player->update()) {
            const media::VideoFrame& f = *c->player->current();
            const bool first = !c->video.get();
            if (c->video.upload(renderer, f) && first && f.format == media::PixelFormat::Rgba) c->box = filled(f.plane[0], f.width, f.height, f.stride[0]), c->sharp = !whole(c->box);
            if (lips_.set() || placing_) {
                c->greys.take(f);
                float x = c->mouthX, y = c->mouthY;
                if (!lips_.set() || (x < 0 && c->lost++ % 15)) {  // to look everywhere is not for every picture
                } else if (c->greys.find(lips_, x, y)) {
                    const bool was = c->mouthX >= 0;
                    c->mouthX = was ? c->mouthX + (x - c->mouthX) * .7f : x, c->mouthY = was ? c->mouthY + (y - c->mouthY) * .7f : y, c->lost = 0;
                } else if (c->mouthX >= 0 && ++c->lost > 6) c->mouthX = -1, c->lost = 0;
            }
            c->player->uploaded();
        }
        if (c->player->state() == media::Player::State::Failed && !c->failed) c->failed = true, error_ = name + ": " + c->player->error();
    }
    const bool there = c && !c->failed && c->coming.empty() && (!c->player || c->video.get());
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
    if (model_) return model_->ready();
    if (!pack_.layers.empty()) return loaded_;
    auto i = clips_.find(showing_);
    return i != clips_.end() && !i->second.failed && (i->second.video.get() || !i->second.until.empty());
}

size_t AvatarView::bytes() const {
    size_t n = bytes_ + (model_ ? model_->bytes() : 0);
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
    // Its size is that of what can be seen, and not of the empty space that its files bring. The quiet one gives the
    // measure to the others, so that nobody grows when it raises an arm.
    Rect box{0, 0, 1, 1};
    if (pack_.trim) {
        const auto q = clips_.find(pack_.nearest("idle"));
        const bool same = q != clips_.end() && q->second.sharp && (q->second.player ? q->second.video.width() == from.w && q->second.video.height() == from.h : q->second.width == from.w && q->second.height == from.h);
        box = same ? q->second.box : c.box;
    }
    // A video or a picture has no joints: it breathes, leans, hops and beats with the voice as a whole, from its feet.
    const float tt = float(std::fmod(clock_.now(), 3600.)), s = height / (float(from.h) * box.h);
    const bool still = a.kind == avatar::Animation::Kind::Pictures && c.until.size() == 1;
    const float breath = still ? .012f * std::sin(tt * (asleep_ ? 1.1f : 2.1f)) : 0, much = pack_.bounce;
    const float hop = float(clock_.now() - reactAt_), jump = hop < .45f ? std::sin(hop / .45f * kTurn / 2) * much : 0;
    const float sy = s * (1 + breath + (.045f * squash_ + .05f * jump) * much), sx = s * (1 - breath * .6f - (.028f * squash_ + .03f * jump) * much);
    const float turn = (stance_.doing == "walk" ? .05f * std::sin(stance_.steps / std::max(.05f, stance_.tall * .23f) * kTurn / 2) : 0) + lean_ * much * (still ? 1 : .45f);
    const float cs = std::cos(turn), sn = std::sin(turn), fx = float(from.w) * (box.x + box.w / 2), fy = float(from.h) * (box.y + box.h);
    const float ground = y;
    y -= height * (.05f * jump + rise_ * much);
    if (pack_.presence && aura_ > .01f) {  // the light of its state goes round it, behind
        const Color c{look_.r, look_.g, look_.b, 1};
        canvas.glow(x, y - height * .5f, height * (.62f + .10f * voice_), height * (.62f + .08f * voice_), c.alpha(.34f * aura_ * alpha * light));
    }
    const Canvas::Affine m{cs * sx, sn * sx, -sn * sy, cs * sy, x - cs * sx * fx + sn * sy * fy, y - sn * sx * fx - cs * sy * fy};
    if (pack_.shadow.kind == avatar::Shadow::Kind::Shape && c.sharp && !stance_.inside) {
        // Its own shape, laid on the floor away from the light, and a dark touch under its feet.
        const float flat = .20f, slant = -side_ * .55f, dark = pack_.shadow.alpha * alpha * light;
        const Canvas::Affine shade{m.a, m.b * flat, m.c - m.d * slant, m.d * flat, m.e - (m.f - ground) * slant, ground + (m.f - ground) * flat};
        for (float w : {1.f, 1.03f}) canvas.sprite(t, {shade.a * w, shade.b, shade.c, shade.d, shade.e - (w - 1) * shade.a * fx, shade.f}, from, Color{0, 0, 0, dark * .42f});
        canvas.ellipse(x, ground, height * box.w / box.h * float(from.w) / float(from.h) * .30f, height * .022f, Color{0, 0, 0, dark}, Color{0, 0, 0, 0});
    } else drawShadow(canvas, x, ground, height, alpha * light);
    canvas.sprite(t, m, from, Color{tint_.r * light, tint_.g * light, tint_.b * light, alpha});
    if (name == showing_) drawn_ = m, drawnSize_ = {from.w, from.h};
    drawLips(canvas, c, m, from, alpha, light);
    const float w = float(from.w) * box.w * sx, h = float(from.h) * box.h * sy;
    bounds_ = {x - w / 2, y - h, w, h};
    canvas_ = {height / pack_.height, 0, 0, height / pack_.height, x - pack_.width * height / pack_.height / 2, y - height};
    return true;
}

void AvatarView::drawLips(Canvas& canvas, const Clip& c, const Canvas::Affine& m, const SDL_Rect& from, float alpha, float light) {
    if (!lips_.set() || !speechless()) return;
    const bool video = c.player != nullptr;
    if (video && c.mouthX < 0) return;
    const float t = float(std::fmod(clock_.now(), 3600.));
    const float open = placing_ ? .5f + .5f * std::sin(t * 7) : state_ == avatar::State::Speaking || voice_ > .08f ? clamp01((voice_ - .05f) / .60f) : 0;
    canvas.mouth(m, float(from.w) * (video ? c.mouthX : lips_.x), float(from.h) * (video ? c.mouthY : lips_.y), float(from.w) * lips_.w, open, placing_ ? 1 : wide_, Color{tint_.r * light, tint_.g * light, tint_.b * light, alpha});
}

bool AvatarView::placeLips(float px, float py) {
    const Canvas::Affine& m = drawn_;
    const float det = m.a * m.d - m.b * m.c;
    const auto i = clips_.find(showing_);
    if (!speechless() || i == clips_.end() || !drawnSize_.x || std::fabs(det) < 1e-6f) return false;
    const float dx = px - m.e, dy = py - m.f, x = (m.d * dx - m.c * dy) / det / float(drawnSize_.x), y = (m.a * dy - m.b * dx) / det / float(drawnSize_.y);
    if (!(x > .02f && x < .98f && y > .02f && y < .98f)) return false;
    Clip& c = i->second;
    lips_.x = x, lips_.y = y;
    if (!lips_.set()) lips_.w = .22f * (c.box.w > 0 ? c.box.w : 1);
    if (c.player) {
        if (c.greys.is.empty()) return lips_ = {}, false;
        c.greys.look(lips_);
    }
    for (auto& [name, k] : clips_) k.mouthX = -1, k.lost = 0;
    c.mouthX = x, c.mouthY = y;
    return true;
}

bool AvatarView::moveLips(float x, float y, float wider) {
    const auto i = clips_.find(showing_);
    if (!lips_.set() || i == clips_.end()) return false;
    Clip& c = i->second;
    if (c.player && (c.mouthX < 0 || c.greys.is.empty())) return false;
    lips_.x = std::clamp((c.player ? c.mouthX : lips_.x) + x, .02f, .98f), lips_.y = std::clamp((c.player ? c.mouthY : lips_.y) + y, .02f, .98f), lips_.w = std::clamp(lips_.w + wider, .04f, .7f);
    if (c.player) c.greys.look(lips_), c.mouthX = lips_.x, c.mouthY = lips_.y;
    return true;
}

bool AvatarView::lipsFound() const {
    const auto i = clips_.find(showing_);
    return lips_.set() && i != clips_.end() && (!i->second.player || i->second.mouthX >= 0);
}

void AvatarView::drawShadow(Canvas& canvas, float x, float y, float height, float alpha) {
    if (pack_.shadow.kind == avatar::Shadow::Kind::None || stance_.inside) return;
    // It gets smaller and lighter as the body leaves the floor, and goes to the side that the light leaves.
    const float up = clamp01(squash_ * .15f), w = height * pack_.shadow.wide * (1 - up * .3f), a = pack_.shadow.alpha * alpha * (1 - up * .4f);
    canvas.ellipse(x - side_ * height * .10f, y - height * .008f, w * 1.15f, height * .040f, Color{0, 0, 0, a * .55f}, Color{0, 0, 0, 0});
    canvas.ellipse(x - side_ * height * .03f, y - height * .012f, w * .72f, height * .026f, Color{0, 0, 0, a * .8f}, Color{0, 0, 0, 0});
}

void AvatarView::updateBits(float dt) {
    auto chance = [&] { return float((seed_ = seed_ * 1103515245u + 12345u) >> 16 & 1023) / 1023; };
    for (size_t i = 0; i < pack_.emitters.size(); i++) {
        const avatar::Emitter& e = pack_.emitters[i];
        due_[i] += e.rate * weight(e.with) * dt;
        for (; due_[i] >= 1; due_[i] -= 1) {
            if (bits_.size() >= 96) continue;
            float x = e.x, y = e.y;
            if (e.layer >= 0 && size_t(e.layer) < joints_.size() && canvas_.a > 0) {  // it comes out of a hand, wherever it is
                const Canvas::Affine& j = joints_[size_t(e.layer)];
                x += (j.e - canvas_.e) / canvas_.a, y += (j.f - canvas_.f) / canvas_.d;
            }
            const float k = chance() * 2 - 1;
            bits_.push_back({int(i), x + k * e.spread, y + (chance() - .5f) * e.spread * .5f, e.speedX * (.7f + .6f * chance()) + k * std::fabs(e.speedY) * .25f, e.speedY * (.7f + .6f * chance()), 0, e.life * (.75f + .5f * chance()), chance() * 40 - 20, e.size * (.7f + .6f * chance())});
        }
    }
    for (Bit& b : bits_) {
        const avatar::Emitter& e = pack_.emitters[size_t(b.from)];
        b.age += dt, b.vy += e.gravity * dt, b.x += b.vx * dt, b.y += b.vy * dt, b.turn += e.turn * dt;
    }
    bits_.erase(std::remove_if(bits_.begin(), bits_.end(), [](const Bit& b) { return b.age >= b.life; }), bits_.end());
}

void AvatarView::drawBits(Canvas& canvas, float alpha) {
    for (const Bit& b : bits_) {
        const avatar::Emitter& e = pack_.emitters[size_t(b.from)];
        const float v = b.age / b.life, a = alpha * std::min(1.f, v * 6) * (1 - v * v), s = b.size * canvas_.a * (.6f + .4f * std::min(1.f, v * 5));
        const float x = canvas_.a * (b.x + std::sin(b.age * 3 + b.size) * 4) + canvas_.e, y = canvas_.d * b.y + canvas_.f;
        if (SDL_Texture* t = bitPictures_[size_t(b.from)]) {
            const float k = s / float(std::max(1, bitSizes_[size_t(b.from)].y)), r = b.turn * kTurn / 360, cs = std::cos(r) * k, sn = std::sin(r) * k, w = float(bitSizes_[size_t(b.from)].x), h = float(bitSizes_[size_t(b.from)].y);
            canvas.sprite(t, {cs, sn, -sn, cs, x - (cs * w - sn * h) / 2, y - (sn * w + cs * h) / 2}, {0, 0, int(w), int(h)}, a);
        } else drawBit(canvas, e.shape, x, y, s, b.turn, Color{e.r, e.g, e.b, a});
    }
}

// Which eyes and which mouth.
void AvatarView::face(std::string& eyes, std::string& mouth) const {
    const std::string reaction = expression();
    const float toBlink = float(blinkAt_ - (clock_.now() - born_));
    eyes = asleep_ && reaction.empty() ? "closed" : reaction == "happy" || reaction == "wave" ? "happy" : reaction == "surprised" ? "wide" : reaction == "sad" ? "sad"
         : state_ == avatar::State::Thinking ? "up" : state_ == avatar::State::Error || state_ == avatar::State::Disconnected ? "sad" : "open";
    if (toBlink < .13f && eyes != "happy") eyes = "closed";
    mouth = reaction == "surprised" ? "o" : reaction == "happy" || reaction == "wave" ? "happy" : reaction == "sad" || eyes == "sad" ? "sad" : asleep_ ? "sleep" : "closed";
    auto offered = [&](auto list, const std::string& v) {
        for (const avatar::Layer& l : pack_.layers)
            if (has(l.*list, v)) return true;
        return false;
    };
    if (state_ == avatar::State::Speaking || voice_ > .08f) {
        // The sound's own shape, for the characters that have those mouths; the others open more or less.
        const audio::Mouth m{voice_, look_.low, look_.mid, look_.high};
        const std::string shape = audio::Mouth::name(m.shape());
        mouth = look_.low + look_.mid + look_.high > 0 && offered(&avatar::Layer::mouth, shape) ? shape : voice_ < .10f ? "closed" : voice_ < .32f ? "small" : voice_ < .62f ? "open" : "wide";
    }
    if (!offered(&avatar::Layer::eyes, eyes)) eyes = "open";
    if (mouth == "wide" && !offered(&avatar::Layer::mouth, mouth)) mouth = "open";
    if (!offered(&avatar::Layer::mouth, mouth)) mouth = "closed";
}

void AvatarView::drawLayers(Canvas& canvas, float x, float y, float height, float alpha, float light) {
    const float s = height / pack_.height, t = float(std::fmod(clock_.now() - born_, 3600.));
    const std::vector<avatar::Rig::Pose>& poses = rig_.poses();
    std::vector<float> faded(poses.size());
    joints_.resize(poses.size());
    const Canvas::Affine root = canvas_ = {s, 0, 0, s, x - pack_.width * s / 2, y - pack_.height * s};
    drawShadow(canvas, x, y, height, alpha * light);
    for (size_t i = 0; i < pack_.layers.size(); i++) {
        const avatar::Layer& l = pack_.layers[i];
        const avatar::Rig::Pose& q = poses[i];
        const bool child = l.parent >= 0;
        const Canvas::Affine p = child ? joints_[size_t(l.parent)] : root;
        // The joint's place in its parent: both are given in the canvas, so what is said of one is easy to see in the art.
        const float px = child ? l.x - pack_.layers[size_t(l.parent)].x : l.x, py = child ? l.y - pack_.layers[size_t(l.parent)].y : l.y;
        const float r = q.turn * kTurn / 360, cs = std::cos(r), sn = std::sin(r);
        const Canvas::Affine own{cs * q.sx, sn * q.sx, -sn * q.sy, cs * q.sy, px + q.x, py + q.y};
        joints_[i] = {p.a * own.a + p.c * own.b, p.b * own.a + p.d * own.b, p.a * own.c + p.c * own.d, p.b * own.c + p.d * own.d, p.a * own.e + p.c * own.f + p.e, p.b * own.e + p.d * own.f + p.f};
        faded[i] = (child ? faded[size_t(l.parent)] : 1) * clamp01(q.alpha);
        if (q.shown <= .01f || i >= layers_.size() || !layers_[i]) continue;
        Canvas::Affine d = joints_[i];
        d.e -= d.a * l.pivotX + d.c * l.pivotY;
        d.f -= d.b * l.pivotX + d.d * l.pivotY;
        const float bend = l.bend * weight(l.bendWith) * (l.bendHz > 0 ? std::sin(kTurn * l.bendHz * t + l.x) : 1);
        canvas.sprite(layers_[i], d, {0, 0, sizes_[i].x, sizes_[i].y}, Color{tint_.r * light, tint_.g * light, tint_.b * light, alpha * faded[i] * q.shown}, bend, l.pivotY);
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
        canvas_ = {height / pack_.height, 0, 0, height / pack_.height, x - pack_.width * height / pack_.height / 2, y - height};
        drawBits(canvas, alpha);
        bounds_ = {x - height * .45f, y - height, height * .9f, height};
        return;
    }
    if (model_) {
        if (!stance_.inside) drawShadow(canvas, x, y, height, alpha * light);
        if (!model_->draw(renderer_, canvas, x, y, height, alpha, light, bounds_)) return;
        canvas_ = {height / pack_.height, 0, 0, height / pack_.height, x - pack_.width * height / pack_.height / 2, y - height};
        return drawBits(canvas, alpha);
    }
    if (stance_.doing == "walk") {  // one of pictures has no legs to move: it goes in small hops, from side to side
        const float t = stance_.steps / std::max(.05f, stance_.tall * .23f) * kTurn / 2;
        y -= height * .040f * std::fabs(std::sin(t)), x += height * .012f * std::sin(t);
    } else if (stance_.doing == "sit" || stance_.doing == "lie") y += height * .10f;
    if (!pack_.layers.empty() && (pack_.animations.empty() || pack_.nearest(showing_).empty())) {
        drawLayers(canvas, x, y, height, alpha, light);
        return drawBits(canvas, alpha);
    }
    const float v = before_.empty() ? 1 : ease(float((clock_.now() - changedAt_) / kFade));
    if (v < 1) drawClip(canvas, before_, x, y, height, alpha, light);
    drawClip(canvas, showing_, x, y, height, alpha * v, light);
    drawBits(canvas, alpha);
}

void AvatarView::placed(Canvas& canvas, float x, float y, float height, float alpha) {
    bounds_ = {x - height * .32f, y - height, height * .64f, height};
    canvas_ = {height / pack_.height, 0, 0, height / pack_.height, x - pack_.width * height / pack_.height / 2, y - height};
    drawBits(canvas, alpha);
}

AvatarView::Part AvatarView::hit(float px, float py) const {
    if (!visible() || !bounds_.has(px, py)) return Part::None;
    // A box is more than a character: its corners are air.
    const float u = (px - bounds_.cx()) / (bounds_.w / 2), v = (py - bounds_.cy()) / (bounds_.h / 2);
    if (u * u * .9f + v * v * .8f > 1) return Part::None;
    return py < bounds_.y + bounds_.h * pack_.head ? Part::Head : Part::Body;
}
}  // namespace mnx::ui
