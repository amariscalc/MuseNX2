// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/world_view.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/log.h"
#include "core/zip.h"
#include "media/loader.h"
#include "platform/platform.h"

namespace mnx::ui {
using model::Mat4;
using model::Vec3;
namespace {
constexpr float kPi = 3.14159265f, kRad = kPi / 180;
constexpr int kProbes = 12;
float step(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
Vec3 times(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
Vec3 sample(const media::Picture& p, float u, float v) {  // as the shader reads it, before its scale
    const int x = std::clamp(int(u * float(p.width)), 0, p.width - 1), y = std::clamp(int(v * float(p.height)), 0, p.height - 1);
    const uint8_t* c = &p.rgba[size_t(y * p.width + x) * 4];
    auto one = [](uint8_t k) { return float(k) * float(k) / 65025; };
    return {one(c[0]), one(c[1]), one(c[2])};
}
std::vector<world::Kind>& library_() {
    static std::vector<world::Kind> all;
    return all;
}
}  // namespace

struct WorldView::Loaded {
    std::string folder, base, day, lamps, error;
    model::Model model;
    media::Picture dayMap, lampMap;
    std::atomic<bool> done{false};
    SDL_Thread* thread = nullptr;
    ~Loaded() {
        if (thread) SDL_WaitThread(thread, nullptr);
    }
    void read() {
        if (!model::loadGlb(folder + "/" + base, model, error)) return;
        for (auto& m : model.meshes)
            for (auto& p : m.parts) model::simplify(p, .008f);
        std::string why;
        if (!day.empty() && !media::loadPicture(folder + "/" + day, dayMap, why)) logf("world: %s: %s", day.c_str(), why.c_str());
        if (!lamps.empty() && !media::loadPicture(folder + "/" + lamps, lampMap, why)) logf("world: %s: %s", lamps.c_str(), why.c_str());
    }
};
WorldView::Held::~Held() {
    if (thread) SDL_WaitThread(thread, nullptr);
}

const std::vector<world::Kind>& WorldView::kinds() {
    if (library_().empty()) readKinds();
    return library_();
}
void WorldView::readKinds() { library_() = world::loadLibrary(platform::assetPath("things3d"), platform::dataPath("things3d")); }

std::shared_ptr<WorldView::Held> WorldView::hold(const std::string& kind) {
    static std::map<std::string, std::weak_ptr<Held>> all;
    if (auto h = all[kind].lock()) return h;
    auto h = std::make_shared<Held>();
    all[kind] = h;
    const world::Kind* k = world::find(kinds(), kind);
    if (!k || k->file.empty()) return h->error = k ? "it is not to be seen" : "it is not in the library", h->there = true, h;
    h->file = k->file;
    const bool mine = k->mine;
    auto read = [](Held* q, bool own) {
        if (model::loadGlb(q->file, q->model, q->error)) {
            const Vec3 size = q->model.high - q->model.low;
            const float most = std::max({size.x, size.y, size.z});
            if (own && q->model.vertices > 60000) q->error = "too many vertices for a thing: 60,000 at most";
            else
                for (auto& m : q->model.meshes)
                    for (auto& p : m.parts) model::simplify(p, most / 130);
        }
        if (!q->error.empty()) logf("thing %s: %s", q->file.c_str(), q->error.c_str());
        q->there = true;
    };
    struct Job {
        Held* held;
        bool mine;
        void (*read)(Held*, bool);
    };
    auto* job = new Job{h.get(), mine, read};
    h->thread = SDL_CreateThread([](void* p) {
        const std::unique_ptr<Job> j(static_cast<Job*>(p));
        j->read(j->held, j->mine);
        return 0;
    }, "thing", job);
    if (!h->thread) read(h.get(), mine), delete job;
    return h;
}

WorldView::WorldView(const std::string& folder, const std::string& changes) {
    if (!world::loadWorld(folder, world_, error_)) {
        logf("world %s: %s", folder.c_str(), error_.c_str());
        return;
    }
    if (!changes.empty()) world::loadChanges(changes, world_);
    changed();
    life_.home();
}
WorldView::~WorldView() { sleep(); }

void WorldView::sleep() {
    scene_.reset();
    loaded_.reset();
    settled_ = drawn_ = false;
    for (SDL_Texture*& t : stills_)
        if (t) SDL_DestroyTexture(t), t = nullptr;
}

bool WorldView::ready() {
    if (settled_) return true;
    if (failed()) return false;
    if (!loaded_) {
        loaded_ = std::make_unique<Loaded>();
        loaded_->folder = world_.folder, loaded_->base = world_.base, loaded_->day = world_.day, loaded_->lamps = world_.lamps;
        loaded_->thread = SDL_CreateThread([](void* p) {
            auto* l = static_cast<Loaded*>(p);
            l->read();
            l->done = true;
            return 0;
        }, "world", loaded_.get());
        if (!loaded_->thread) loaded_->read(), loaded_->done = true;
    }
    if (!loaded_->done) return false;
    if (!loaded_->error.empty()) return error_ = loaded_->error, logf("world %s: %s", world_.folder.c_str(), error_.c_str()), false;
    settled_ = true;
    probe(), measure();
    logf("world %s: %d triangles, %d things", world_.folder.c_str(), int(loaded_->model.triangles), int(world_.things.size()));
    return true;
}

size_t WorldView::bytes() const {
    if (!settled_) return 0;
    size_t n = loaded_->model.vertices * (sizeof(model::Vertex) + 9) * 2 + loaded_->dayMap.rgba.size() * 2 + loaded_->lampMap.rgba.size() * 2;
    for (const auto& p : loaded_->model.pictures) n += p.rgba.size() * 2;
    return n;
}

// The light that arrives at the floor, in a net of 12 x 12: what may be moved, and who walks, are lit with it.
void WorldView::probe() {
    const media::Picture* maps[2] = {&loaded_->dayMap, &loaded_->lampMap};
    bool has[kProbes][kProbes] = {};
    const float x0 = world_.floor[0], z0 = world_.floor[1], w = (world_.floor[2] - x0) / kProbes, d = (world_.floor[3] - z0) / kProbes;
    for (const auto& m : loaded_->model.meshes)
        for (const auto& p : m.parts) {
            if (p.light.size() != p.vertices.size() * 2) continue;
            for (size_t i = 0; i + 2 < p.indices.size(); i += 3) {
                const uint32_t ia = p.indices[i], ib = p.indices[i + 1], ic = p.indices[i + 2];
                const Vec3 a = p.vertices[ia].at, b = p.vertices[ib].at, c = p.vertices[ic].at;
                if (std::max({a.y, b.y, c.y}) > .06f || std::min({a.y, b.y, c.y}) < -.02f) continue;
                const float area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
                if (std::fabs(area) < 1e-6f) continue;
                const int i0 = std::clamp(int((std::min({a.x, b.x, c.x}) - x0) / w), 0, kProbes - 1), i1 = std::clamp(int((std::max({a.x, b.x, c.x}) - x0) / w), 0, kProbes - 1), j0 = std::clamp(int((std::min({a.z, b.z, c.z}) - z0) / d), 0, kProbes - 1), j1 = std::clamp(int((std::max({a.z, b.z, c.z}) - z0) / d), 0, kProbes - 1);
                for (int j = j0; j <= j1; j++)
                    for (int k = i0; k <= i1; k++) {
                        const float px = x0 + (float(k) + .5f) * w, pz = z0 + (float(j) + .5f) * d;
                        const float v = ((px - a.x) * (c.z - a.z) - (c.x - a.x) * (pz - a.z)) / area, t = ((b.x - a.x) * (pz - a.z) - (px - a.x) * (b.z - a.z)) / area;
                        if (v < 0 || t < 0 || v + t > 1) continue;
                        const float u = p.light[ia * 2] * (1 - v - t) + p.light[ib * 2] * v + p.light[ic * 2] * t, q = p.light[ia * 2 + 1] * (1 - v - t) + p.light[ib * 2 + 1] * v + p.light[ic * 2 + 1] * t;
                        for (int m2 = 0; m2 < 2; m2++) probes_[m2][j][k] = maps[m2]->rgba.empty() ? Vec3{.08f, .08f, .08f} : sample(*maps[m2], u, q);
                        has[j][k] = true;
                    }
            }
        }
    Vec3 mean[2];
    int n = 0;
    for (int j = 0; j < kProbes; j++)
        for (int k = 0; k < kProbes; k++)
            if (has[j][k]) n++, mean[0] = mean[0] + probes_[0][j][k], mean[1] = mean[1] + probes_[1][j][k];
    for (int m = 0; m < 2; m++) mean[m] = n ? mean[m] * (1.f / float(n)) : Vec3{.08f, .08f, .08f};
    for (int m = 0; m < 2; m++)  // a little of the whole in each one: what stands is lit from more places than the floor
        for (int j = 0; j < kProbes; j++)
            for (int k = 0; k < kProbes; k++) probes_[m][j][k] = has[j][k] ? blend(probes_[m][j][k], mean[m], .45f) : mean[m];
}

void WorldView::setBook(const model::Mat4& at, float much) {
    if (!book_) {
        book_ = std::make_unique<model::Model>();
        std::string why;
        if (!model::loadGlb(platform::assetPath("props/book.glb"), *book_, why)) logf("the book: %s", why.c_str());
    }
    bookAt_ = at, holds_ = book_->meshes.empty() ? 0 : much;
}

void WorldView::measure() {
    auto high = [&](float x, float z, float most) {  // what is highest under a point, up to there
        float y = -1;
        for (const auto& m : loaded_->model.meshes)
            for (const auto& p : m.parts)
                for (size_t i = 0; i + 2 < p.indices.size(); i += 3) {
                    const Vec3 a = p.vertices[p.indices[i]].at, b = p.vertices[p.indices[i + 1]].at, c = p.vertices[p.indices[i + 2]].at;
                    if (std::min({a.x, b.x, c.x}) > x || std::max({a.x, b.x, c.x}) < x || std::min({a.z, b.z, c.z}) > z || std::max({a.z, b.z, c.z}) < z || std::min({a.y, b.y, c.y}) > most) continue;
                    const float area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
                    if (std::fabs(area) < 1e-7f) continue;
                    const float v = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / area, t = ((b.x - a.x) * (z - a.z) - (x - a.x) * (b.z - a.z)) / area;
                    if (v < 0 || t < 0 || v + t > 1) continue;
                    if (const float q = a.y * (1 - v - t) + b.y * v + c.y * t; q <= most) y = std::max(y, q);
                }
        return y;
    };
    bool any = false;
    for (world::Spot& s : world_.spots) {
        const float dx = std::sin(s.turn), dz = std::cos(s.turn);
        std::vector<float> all;
        if ((s.what == "sit" || s.what == "sleep") && s.at.y > .12f) {
            for (float a : {-.10f, 0.f, .10f})
                for (float b : {-.08f, .06f, .18f}) all.push_back(high(s.at.x + a * dz + b * dx, s.at.z - a * dx + b * dz, s.at.y + .30f));
            std::sort(all.begin(), all.end());
            if (all[4] > .12f) s.at.y = all[4], any = true;
        } else if (s.what == "work" && s.hands <= 0) {
            for (float a : {-.15f, 0.f, .15f}) all.push_back(high(s.at.x + dx * .45f + a * dz, s.at.z + dz * .45f - a * dx, 1.15f));
            std::sort(all.begin(), all.end());
            if (all[1] > .45f) s.hands = all[1], any = true;
        }
    }
    if (any) changed();
}

void WorldView::lightAt(float x, float z, Vec3& day, Vec3& lamp) const {
    const float u = std::clamp((x - world_.floor[0]) / (world_.floor[2] - world_.floor[0]) * kProbes - .5f, 0.f, float(kProbes - 1)), v = std::clamp((z - world_.floor[1]) / (world_.floor[3] - world_.floor[1]) * kProbes - .5f, 0.f, float(kProbes - 1));
    const int i = std::min(int(u), kProbes - 2), j = std::min(int(v), kProbes - 2);
    const float a = u - float(i), b = v - float(j);
    for (int m = 0; m < 2; m++) {
        const Vec3 q = blend(blend(probes_[m][j][i], probes_[m][j][i + 1], a), blend(probes_[m][j + 1][i], probes_[m][j + 1][i + 1], a), b) * world_.scale;
        (m ? lamp : day) = q;
    }
}

void WorldView::changed() {
    held_.clear();
    std::vector<world::Block> more;
    std::vector<world::Spot> spots;
    for (size_t i = 0; i < world_.things.size(); i++) {
        const world::Thing& t = world_.things[i];
        held_.push_back(hold(t.kind));
        const world::Kind* k = world::find(kinds(), t.kind);
        if (!k) continue;
        if (t.kind == "point") {
            world::Spot s;
            s.id = "point-" + std::to_string(i + 1), s.what = t.touch.empty() ? "stand" : t.touch, s.at = t.at, s.turn = t.turn[0] * kRad, s.thing = int(i);
            if (t.at.y > .05f) s.fromX = t.at.x + std::sin(s.turn) * .6f, s.fromZ = t.at.z + std::cos(s.turn) * .6f, s.hasFrom = true;
            spots.push_back(s);
            continue;
        }
        const float turn = t.turn[0] * kRad, w = k->w * t.size, d = k->d * t.size;
        if (w > 0 && t.at.y < .5f && !k->hangs) more.push_back({t.at.x, t.at.z, w, d, turn});
        if (!k->spot.empty()) {
            world::Spot s;
            s.id = "thing-" + std::to_string(i + 1) + "-" + t.kind, s.what = k->spot, s.turn = turn, s.thing = int(i);
            s.at = t.at + Vec3{std::sin(turn) * d * .05f, k->seat * t.size, std::cos(turn) * d * .05f};
            s.fromX = t.at.x + std::sin(turn) * (d / 2 + .42f), s.fromZ = t.at.z + std::cos(turn) * (d / 2 + .42f), s.hasFrom = true;
            spots.push_back(s);
        }
    }
    touched_.resize(world_.things.size(), -10);
    life_.set(world_, spots, more, .28f);
}

bool WorldView::setSky(const rooms::Sky& sky) {
    sky_ = sky;
    return true;
}

void WorldView::update(double time, double hour) {
    const float dt = std::clamp(float(time - time_), 0.f, .1f);
    time_ = time, hour_ = fixedHour_ >= 0 ? fixedHour_ : hour;
    const bool dark = hour_ >= 18.2 || hour_ < 7.6, auto_ = world_.lampsWhen == 1 || (world_.lampsWhen == 0 && dark);
    if (!lampsAsked_) lampsOn_ = auto_;
    lit_ += ((lampsOn_ ? 1.f : 0.f) - lit_) * (1 - std::exp(-dt * 7));
    if (sky_.kind == rooms::Sky::Kind::Storm && time - flashAt_ > 9 + 7 * std::sin(time * .37)) flashAt_ = time;
    if (flashAt_ > time) flashAt_ = time;
    if (pending_ != -1 && (life_.took() || !life_.uses())) {  // its hand has got there, or it was called to something else
        const int i = pending_;
        pending_ = -1;
        if (i == -2) setLamps(!lampsOn_);
        else use(size_t(i));
    }
}

model::Camera WorldView::camera() const {
    model::Camera c = world_.camera;
    Vec3 back = c.at - c.look;
    const float yaw = yaw_ + leanX_ * .055f, pitch = pitch_ - leanY_ * .03f;
    const float flat = std::hypot(back.x, back.z), up = std::atan2(back.y, flat) + pitch, far = std::sqrt(dot(back, back)) * zoom_, a = std::atan2(back.x, back.z) + yaw;
    back = Vec3{std::sin(a) * std::cos(up), std::sin(up), std::cos(a) * std::cos(up)} * far;
    if (near_ > 0) {  // near whoever lives there: it takes some two thirds of the height
        const Vec3 at = life_.at(), mid{at.x, at.y + tall_ * .52f, at.z};
        const float want = tall_ / (.60f * 2 * std::tan(c.fov / 2)), n = near_;
        c.look = blend(c.look, mid, n);
        back = blend(back, unit(Vec3{back.x * .6f, std::max(.12f, back.y * .5f), back.z}) * want * zoom_, n);
    }
    c.at = c.look + back;
    // It stays inside the room: only the side of whoever looks is open.
    c.at.y = std::clamp(c.at.y, .22f, 2.55f);
    if (c.at.z < world_.floor[3] + .3f) c.at.x = std::clamp(c.at.x, world_.floor[0] + .1f, world_.floor[2] - .1f), c.at.z = std::max(c.at.z, world_.floor[1] + .8f);
    c.shift = shift_;
    return c;
}
void WorldView::orbit(float x, float y, float zoom) {
    yaw_ = std::clamp(yaw_ + x, -.62f, .62f), pitch_ = std::clamp(pitch_ + y, -.17f, .34f), zoom_ = std::clamp(zoom_ * zoom, .42f, 1.12f);
}

Mat4 WorldView::placeOf(const world::Thing& t, double now) const {
    const size_t i = size_t(&t - world_.things.data());
    const world::Kind* k = world::find(kinds(), t.kind);
    const float since = i < touched_.size() ? float(now - touched_[i]) : 10;
    float spin = t.turn[0] * kRad, up = 0, wide = 1;
    const std::string& what = t.touch.empty() && k ? k->touch : t.touch;
    if (since < 1.6f && what == "spin") spin += 2 * kPi * step(0, 1.6f, since);
    if (since < .7f && what == "jump") up = .16f * std::sin(since / .7f * kPi) * (1 - since), wide = 1 + .06f * std::sin(since * 22) * (1 - since / .7f);
    const model::Quat q = model::turn({0, 1, 0}, spin) * model::turn({1, 0, 0}, t.turn[1] * kRad) * model::turn({0, 0, 1}, t.turn[2] * kRad);
    return model::compose(t.at + Vec3{0, up, 0}, q, {t.size * wide, t.size / wide, t.size * wide});
}

void WorldView::shot(model::Shot& s) const {
    const float h = float(hour_), day = std::min(step(5.8f, 8.6f, h), 1 - step(17.8f, 20.6f, h)), dusk = std::clamp(std::max(1 - std::fabs(h - 18.9f) / 1.7f, 1 - std::fabs(h - 7.3f) / 1.3f), 0.f, 1.f);
    using K = rooms::Sky::Kind;
    const float grey = sky_.falls() || sky_.kind == K::Fog || sky_.kind == K::Clouds ? .35f + .5f * sky_.much : 0;
    s.base = &loaded_->model;
    s.day = loaded_->dayMap.rgba.empty() ? nullptr : &loaded_->dayMap, s.lamps = loaded_->lampMap.rgba.empty() ? nullptr : &loaded_->lampMap;
    s.scale = world_.scale;
    Vec3 sun = blend(Vec3{1, .99f, .96f}, Vec3{1.20f, .66f, .38f}, dusk * .85f) * day;
    sun = blend(sun, Vec3{.55f, .60f, .68f} * day, grey);
    const float flash = flashAt_ <= time_ && time_ - flashAt_ < .5 ? float(std::exp(-(time_ - flashAt_) * 9) * (.6 + .4 * std::sin((time_ - flashAt_) * 60))) : 0;
    s.dayTint = (sun + Vec3{.055f, .078f, .150f} * (1 - day) * (1 - grey * .5f) + Vec3{.5f, .55f, .8f} * flash) * world_.dayPower;
    s.lampTint = times(Vec3{2.1f, 2.1f, 2.1f}, {world_.lampTint[0], world_.lampTint[1], world_.lampTint[2]}) * (lit_ * world_.lampPower * (1 - .55f * day));
    s.ambient = Vec3{.010f, .012f, .020f};
    s.sunWay = world_.sunWay;
    s.exposure = 1.05f + .75f * (1 - day);
    for (const auto& b : world_.bulbs) {
        model::Shot::Lamp l = b;
        l.color = times(b.color, {world_.lampTint[0], world_.lampTint[1], world_.lampTint[2]}) * (lit_ * world_.lampPower * .55f);
        s.bulbs.push_back(l);
    }
    for (size_t i = 0; i < world_.things.size(); i++) {
        const world::Thing& t = world_.things[i];
        const world::Kind* k = world::find(kinds(), t.kind);
        model::Shot::Thing q;
        q.model = held_[i]->there && held_[i]->error.empty() ? &held_[i]->model : nullptr;
        q.at = placeOf(t, time_), q.tint = {t.tint[0], t.tint[1], t.tint[2]}, q.chosen = int(i) == chosen_;
        lightAt(t.at.x, t.at.z, q.day, q.lamp);
        q.day = times(q.day, s.dayTint), q.lamp = times(q.lamp, s.lampTint);
        const bool on = k && k->lamp && t.on;
        q.on = k && k->lamp ? on ? 1.f : .02f : 1;
        if (on && s.bulbs.size() < size_t(model::Shot::kLamps)) s.bulbs.push_back({q.at.point({k->bulb[0], k->bulb[1], k->bulb[2]}), times({k->color[0], k->color[1], k->color[2]}, q.tint) * (k->power * (1 - .55f * day)), .8f});
        if (k && k->w > 0 && t.at.y < .1f && !k->hangs) s.blobs.push_back({t.at, std::max(k->w, k->d) * t.size * .62f, .55f});
        s.things.push_back(q);
    }
    if (tall_ > 0) {  // whoever lives there
        const Vec3 at = life_.at();
        s.blobs.insert(s.blobs.begin(), {{at.x, 0, at.z}, (who_.model ? .24f : tall_ * .30f), (who_.model ? .45f : .62f) * (1 - std::min(1.f, at.y * 2.4f))});
    }
    if (who_.model) {
        s.body = who_;
        const Vec3 at = life_.at();
        lightAt(at.x, at.z, s.body.day, s.body.lamp);
        s.body.day = times(s.body.day, s.dayTint) * 1.9f + Vec3{.12f, .12f, .14f}, s.body.lamp = times(s.body.lamp, s.lampTint) * 1.45f;
        if (book_ && holds_ > .01f) {
            model::Shot::Thing q;
            q.model = book_.get(), q.at = bookAt_, q.day = s.body.day, q.lamp = s.body.lamp;
            s.things.push_back(q);
        }
    }
    std::copy(world_.window, world_.window + 5, s.window);
    s.view = world_.view == "hills" ? 1 : world_.view == "sea" ? 2 : world_.view == "sky" ? 3 : 0;
    s.hour = h, s.time = float(std::fmod(time_, 3600.));
    s.rain = sky_.kind == K::Rain || sky_.kind == K::Storm ? sky_.much : 0, s.snow = sky_.kind == K::Snow ? sky_.much : 0, s.fog = sky_.kind == K::Fog ? sky_.much : sky_.kind == K::Clouds ? .25f * sky_.much : 0, s.flash = flash, s.glass = world_.glass;
    s.dust = .25f + .75f * day;
    s.mirror = mirror_, s.bloom = bloom_, s.shadows = shadows_;
    s.camera = camera();
}

WorldView::Actor WorldView::actor() const {
    Actor a;
    const model::Camera c = camera();
    a.at = life_.at();
    float u, v, far, u2, v2, f2;
    if (c.project(a.at, kAspect, u, v, far) && c.project(a.at + Vec3{0, tall_, 0}, kAspect, u2, v2, f2)) a.x = u, a.y = v, a.height = std::max(.01f, v - v2), a.far = far;
    const Vec3 to = c.at - (a.at + Vec3{0, tall_ / 2, 0});
    a.yaw = life_.yaw() - std::atan2(to.x, to.z), a.pitch = std::atan2(to.y, std::hypot(to.x, to.z));
    if (settled_) {
        model::Shot s;  // only its tints
        s.base = nullptr;
        lightAt(a.at.x, a.at.z, a.day, a.lamp);
        shot(s);
        a.day = times(a.day, s.dayTint) * s.exposure, a.lamp = times(a.lamp, s.lampTint) * s.exposure;
    }
    return a;
}

LiveScene::Light WorldView::ambient() const {
    if (!settled_ || !drawn_) return {hour_ >= 18.5 || hour_ < 7 ? Color{.86f, .80f, .84f, 1} : Color{1, 1, 1, 1}, 0};
    const Actor a = actor();
    const Vec3 l = (a.day + a.lamp) * 1.1f + Vec3{.05f, .05f, .06f};
    auto tone = [](float x) { return std::clamp(std::sqrt(x * (1 + x * .06f) / (1 + x * .42f)) * 1.06f, .20f, 1.05f); };
    return {{tone(l.x), tone(l.y), tone(l.z), 1}, 0};
}

std::string WorldView::use(size_t i) {
    if (i >= world_.things.size()) return "";
    world::Thing& t = world_.things[i];
    const world::Kind* k = world::find(kinds(), t.kind);
    const std::string what = !t.touch.empty() ? t.touch : k ? k->touch : "none";
    if (what == "none") return "";
    touched_[i] = time_;
    if (what == "switch") t.on = !t.on;
    if (what == "go") life_.ask("thing-" + std::to_string(i + 1) + "-" + t.kind, world::Life::By::Owner);
    return t.kind;
}

std::string WorldView::touch(float u, float v) {
    if (!drawn_) return "";
    const int i = hit(u, v);
    // Somebody with arms goes and does it with its hand.
    auto send = [&](Vec3 what, int which) {
        if (!who_.model || life_.leg() <= 0 || pending_ != -1) return false;
        if (!life_.useAt(what, .42f, world::Life::By::Owner)) return false;
        return pending_ = which, true;
    };
    if (i >= 0) {
        const world::Thing& t = world_.things[size_t(i)];
        const world::Kind* k = world::find(kinds(), t.kind);
        const std::string& what = t.touch.empty() && k ? k->touch : t.touch;
        if (what != "go" && what != "none" && held_[size_t(i)]->there && send(t.at + Vec3{0, std::min(1.15f, (held_[size_t(i)]->model.high.y) * t.size * .8f), 0}, i)) return t.kind;
        return use(size_t(i));
    }
    // A lamp of the room: it puts them all on, or out.
    const model::Camera c = camera();
    for (const auto& b : world_.bulbs) {
        float x, y, far;
        if (c.project(b.at, kAspect, x, y, far) && std::hypot((x - u) * kAspect, y - v) < .30f / far) {
            if (b.at.y > 1.9f || !send({b.at.x, std::min(b.at.y, 1.25f), b.at.z}, -2)) setLamps(!lampsOn_);
            return "lamp";
        }
    }
    // Where something is done, and then the floor.
    float least = .075f;
    const world::Spot* best = nullptr;
    for (const world::Spot& s : life_.spots()) {
        float x, y, far;
        if ((s.what == "sit" || s.what == "sleep") && s.at.y > .1f && c.project(s.at, kAspect, x, y, far))
            if (const float d = std::hypot((x - u) * kAspect, y - v); d < least) least = d, best = &s;
    }
    if (best) return life_.ask(best->id, world::Life::By::Owner), "spot";
    if (Vec3 p; c.ground(u, v, kAspect, 0, p) && p.x > world_.floor[0] - .2f && p.x < world_.floor[2] + .2f && p.z > world_.floor[1] - .2f && p.z < world_.floor[3] + .3f) {
        const world::Point q = life_.floor().nearest(p.x, p.z);
        if (std::hypot(q.x - p.x, q.z - p.z) < .4f && life_.go(q.x, q.z, world::Life::By::Owner)) return "floor";
    }
    if (world_.window[2] > world_.window[0]) {
        float x0, y0, x1, y1, far;
        if (c.project({world_.window[0], world_.window[1], world_.window[4]}, kAspect, x0, y0, far) && c.project({world_.window[2], world_.window[3], world_.window[4]}, kAspect, x1, y1, far) && u > x0 && u < x1 && v < y0 && v > y1) return "window";
    }
    return "";
}

int WorldView::hit(float u, float v) const {
    const model::Camera c = camera();
    Vec3 from, way;
    c.ray(u, v, kAspect, from, way);
    int best = -1;
    float least = 1e9f;
    for (size_t i = 0; i < world_.things.size(); i++) {
        if (!held_[i]->there || !held_[i]->error.empty()) continue;
        const model::Model& m = held_[i]->model;
        const world::Thing& t = world_.things[i];
        // The ray, in the thing's own measures, against its box; one that is thin gets some air round it.
        const Mat4 own = model::compose({}, model::turn({0, 1, 0}, t.turn[0] * kRad) * model::turn({1, 0, 0}, t.turn[1] * kRad) * model::turn({0, 0, 1}, t.turn[2] * kRad), {1, 1, 1});
        const Vec3 rx = own.way({1, 0, 0}), ry = own.way({0, 1, 0}), rz = own.way({0, 0, 1});
        const Vec3 o = from - t.at, a{dot(o, rx) / t.size, dot(o, ry) / t.size, dot(o, rz) / t.size}, d{dot(way, rx) / t.size, dot(way, ry) / t.size, dot(way, rz) / t.size};
        float in = 0, out = 1e9f;
        const float lo[3] = {m.low.x, m.low.y, m.low.z}, hi[3] = {m.high.x, m.high.y, m.high.z}, p[3] = {a.x, a.y, a.z}, q[3] = {d.x, d.y, d.z};
        for (int k = 0; k < 3; k++) {
            const float air = std::max(.02f, .06f - (hi[k] - lo[k]) / 2);
            if (std::fabs(q[k]) < 1e-7f) {
                if (p[k] < lo[k] - air || p[k] > hi[k] + air) out = -1;
                continue;
            }
            const float t0 = (lo[k] - air - p[k]) / q[k], t1 = (hi[k] + air - p[k]) / q[k];
            in = std::max(in, std::min(t0, t1)), out = std::min(out, std::max(t0, t1));
        }
        if (in <= out && in < least) least = in, best = int(i);
    }
    return best;
}

void WorldView::still(Canvas& canvas, const Rect& r, float radius, float light, float alpha) {
    static const char* const names[] = {"still-day.jpg", "still-night.jpg"};
    const bool dark = hour_ >= 18.7 || hour_ < 7.2;
    SDL_Texture*& t = stills_[dark];
    if (!t) {
        media::Picture p;
        std::string why;
        if (!media::loadPicture(world_.folder + "/" + names[dark], p, why)) p.width = p.height = 1, p.rgba = {26, 30, 42, 255};
        t = SDL_CreateTexture(canvas.renderer(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.width, p.height);
        if (!t) return;
        SDL_UpdateTexture(t, nullptr, p.rgba.data(), p.width * 4), SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear), SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        Canvas::count(p.rgba.size());
    }
    canvas.image(t, r, radius, {0, 0, 1, 1}, alpha, light);
}

void WorldView::draw(Canvas& canvas, const Rect& r, float radius, float light, float alpha) {
    const int w = int(r.w * canvas.scale()) / 2 * 2, h = int(r.h * canvas.scale()) / 2 * 2;
    if (w < 640 || !noScene_.empty() || !ready()) return still(canvas, r, radius, light, alpha);
    if (!scene_) {
        scene_ = model::Scene::make(canvas.renderer(), noScene_);
        if (!scene_) {
            if (noScene_.empty()) noScene_ = "?";
            logf("world: %s: its pictures are shown", noScene_.c_str());
            return still(canvas, r, radius, light, alpha);
        }
    }
    model::Shot s;
    shot(s);
    SDL_Texture* t = scene_->draw(s, w, h);
    if (!t) {
        noScene_ = "it could not be drawn";
        logf("world: it could not be drawn: its pictures are shown");
        return drawn_ = false, still(canvas, r, radius, light, alpha);
    }
    drawn_ = true;
    canvas.image(t, r, radius, {0, 0, 1, 1}, alpha, light);
}

void WorldView::drawFront(Canvas& canvas, const Rect& r, const Rect& part, float light, float alpha) {
    if (!drawn_ || !scene_ || alpha < .99f || who_.model) return;
    const int w = int(r.w * canvas.scale()) / 2 * 2, h = int(r.h * canvas.scale()) / 2 * 2;
    if (w < 640) return;
    model::Shot s;
    shot(s);
    const float k = canvas.scale();
    const SDL_Rect in{int((part.x - r.x) * k) - 4, int((part.y - r.y) * k) - 4, int(part.w * k) + 8, int(part.h * k) + 8};
    SDL_Texture* t = scene_->front(s, actor().far - tall_ * .06f, w, h, in);
    if (!t) return;
    const Uint8 l = Uint8(std::clamp(light, 0.f, 1.f) * 255);
    SDL_SetTextureColorMod(t, l, l, l);
    const SDL_FRect to{r.x * k, r.y * k, r.w * k, r.h * k};
    SDL_RenderCopyF(canvas.renderer(), t, nullptr, &to);
}
}  // namespace mnx::ui
