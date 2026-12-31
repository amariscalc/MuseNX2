// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/model_view.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/log.h"
#include "platform/platform.h"

namespace mnx::ui {
namespace {
SDL_mutex* const gMotionsLock = SDL_CreateMutex();
std::shared_ptr<const model::Motions> gMotions;
constexpr float kPi = 3.14159265f, kBlend = .32f;
void near(float& v, float goal, float speed, float dt) { v += (goal - v) * (1 - std::exp(-dt * speed)); }
}  // namespace

std::shared_ptr<const model::Motions> ModelView::motions() {
    SDL_LockMutex(gMotionsLock);
    if (!gMotions) gMotions = model::Motions::load(platform::assetPath("animations/library.vrma"), platform::dataPath("animations"));
    const auto m = gMotions;
    SDL_UnlockMutex(gMotionsLock);
    return m;
}
void ModelView::again() {
    SDL_LockMutex(gMotionsLock);
    gMotions = nullptr;
    SDL_UnlockMutex(gMotionsLock);
}

ModelView::ModelView(const std::string& file, const avatar::Dress& dress, const std::vector<std::string>& wear) : file_(file), dress_(dress), wear_(wear) {
    // Reading it and its pictures takes tenths of a second: not in the thread that draws.
    thread_ = SDL_CreateThread([](void* me) {
        platform::enterWorker();
        ModelView& v = *static_cast<ModelView*>(me);
        if (!model::loadGlb(v.file_, v.model_, v.error_)) logf("model %s: %s", v.file_.c_str(), v.error_.c_str());
        else {
            v.dressUp();
            v.motions_ = motions();
            v.actor_ = model::Actor::make(v.model_, v.dress_.bones, v.motions_.get(), v.why_);
        }
        v.loaded_ = true;
        return 0;
    }, "model", this);
    if (!thread_) error_ = "no thread", loaded_ = true;
}
void ModelView::dressUp() {
    for (model::Material& m : model_.materials) {
        const auto i = dress_.paints.find(m.name);
        if (i == dress_.paints.end()) continue;
        const avatar::Dress::Paint& p = i->second;
        m.r *= p.r, m.g *= p.g, m.b *= p.b;
        if (p.rough >= 0) m.rough = std::max(.04f, p.rough), m.surface = -1;
        if (p.metal >= 0) m.metal = p.metal;
        if (p.glow > 0) m.glowR += m.r * p.glow, m.glowG += m.g * p.glow, m.glowB += m.b * p.glow;
        if (p.hidden) m.a = 0;
    }
    if (dress_.wear.empty()) return;
    model::Pose rest(model_);
    rest.settle();
    const model::Vec3 low = model_.low, high = model_.high;
    const float tall = high.y - low.y;
    for (const avatar::Dress::Wear& w : dress_.wear) {
        model::Model one;
        std::string why = "it is not here";
        for (const std::string& f : wear_)
            if (model::loadGlb(f + "/" + w.what + ".glb", one, why)) break;
        if (one.meshes.empty()) {
            logf("wear %s: %s", w.what.c_str(), why.c_str());
            continue;
        }
        for (model::Material& m : one.materials) m.r *= w.tint[0], m.g *= w.tint[1], m.b *= w.tint[2];
        int node = model_.node(w.node);
        for (const char* n : {"head", "Head", "mixamorig:Head", "J_Bip_C_Head", "body", "Body", "Spine"})
            if (node < 0) node = model_.node(n);
        if (node < 0 && !model_.order.empty()) node = model_.order[0];
        // What is worn is made for somebody one metre tall with the feet at 0. It is put so over the whole, and then hangs from the node.
        const model::Quat t = model::turn({0, 1, 0}, w.turn[0] * kPi / 180) * model::turn({1, 0, 0}, w.turn[1] * kPi / 180) * model::turn({0, 0, 1}, w.turn[2] * kPi / 180);
        const model::Vec3 at{(low.x + high.x) / 2 + w.at[0] * tall, low.y + w.at[1] * tall, (low.z + high.z) / 2 + w.at[2] * tall};
        const model::Mat4& m = rest.world(node);
        const model::Vec3 x{m.m[0], m.m[1], m.m[2]}, y{m.m[4], m.m[5], m.m[6]}, z{m.m[8], m.m[9], m.m[10]}, from = at - model::Vec3{m.m[12], m.m[13], m.m[14]};
        const float sx = std::max(1e-5f, dot(x, x)), sy = std::max(1e-5f, dot(y, y)), sz = std::max(1e-5f, dot(z, z)), k = std::sqrt(sx);
        // Its turn undone, so that it stands upright whatever the way of the bone.
        const float a = x.x / k, b = y.y / std::sqrt(sy), c = z.z / std::sqrt(sz), tr = a + b + c;
        model::Quat q;
        const float r12 = z.y / std::sqrt(sz), r21 = y.z / std::sqrt(sy), r02 = z.x / std::sqrt(sz), r20 = x.z / k, r01 = y.x / std::sqrt(sy), r10 = x.y / k;
        if (tr > 0) q = {r21 - r12, r02 - r20, r10 - r01, tr + 1};
        else if (a > b && a > c) q = {1 + a - b - c, r01 + r10, r02 + r20, r21 - r12};
        else if (b > c) q = {r01 + r10, 1 + b - a - c, r12 + r21, r02 - r20};
        else q = {r02 + r20, r12 + r21, 1 + c - a - b, r10 - r01};
        q = unit(q);
        const model::Quat back{-q.x, -q.y, -q.z, q.w};
        const float s = tall * w.size / k;
        if (!model::attach(model_, one, node, {dot(from, x) / sx, dot(from, y) / sy, dot(from, z) / sz}, back * t, {s, s, s})) logf("wear %s: too much for this character", w.what.c_str());
    }
}

ModelView::~ModelView() {
    if (thread_) SDL_WaitThread(thread_, nullptr);
}

bool ModelView::ready() {
    if (settled_) return pose_ != nullptr;
    if (!loaded_) return false;
    settled_ = true;
    if (thread_) SDL_WaitThread(thread_, nullptr);
    thread_ = nullptr;
    if (!error_.empty()) return false;
    for (const model::Mesh& m : model_.meshes) shapeNames_.insert(shapeNames_.end(), m.shapeNames.begin(), m.shapeNames.end());
    for (const model::Expression& e : model_.expressions) shapeNames_.push_back(e.name);
    pose_ = std::make_unique<model::Pose>(model_);
    if (!actor_) logf("model %s: it has no body to move: %s", file_.c_str(), why_.c_str());
    body_ = model_.node("body"), eyes_ = model_.node("eyes");
    if (body_ < 0) body_ = model_.node("head");
    for (const model::Node& n : model_.nodes)
        if (n.name.rfind("leaf", 0) == 0 || n.name.rfind("ear", 0) == 0 || n.name.rfind("tail", 0) == 0 || n.name.rfind("hair", 0) == 0) swings_.push_back({int(&n - &model_.nodes[0])});
    bytes_ = model_.vertices * sizeof(model::Vertex) * 2;
    for (const media::Picture& p : model_.pictures) bytes_ += p.rgba.size();
    logf("model %s: %d triangles, %d joints, %d clips", file_.c_str(), int(model_.triangles), int(model_.skins.empty() ? 0 : model_.skins[0].joints.size()), int(model_.clips.size()));
    return true;
}

int ModelView::clipOf(const std::string& what) const {
    const auto known = clipKnown_.find(what);
    if (known != clipKnown_.end()) return known->second;
    int c = -1;
    if (const auto i = dress_.clips.find(what); i != dress_.clips.end()) c = i->second == "-" ? -1 : model_.clip(i->second);
    else if ((c = model_.clip(what)) < 0) {
        std::vector<std::string> names;
        for (const model::Clip& k : model_.clips) names.push_back(k.name);
        const std::string g = avatar::guessClip(what, names);
        if (!g.empty()) c = model_.clip(g);
    }
    return clipKnown_[what] = c;
}
std::string ModelView::shapeOf(const std::string& what) const {
    const auto known = shapeKnown_.find(what);
    if (known != shapeKnown_.end()) return known->second;
    std::string s;
    if (const auto i = dress_.shapes.find(what); i != dress_.shapes.end()) s = i->second == "-" ? "" : i->second;
    else if (std::find(shapeNames_.begin(), shapeNames_.end(), what) != shapeNames_.end()) s = what;
    else s = avatar::guessShape(what, shapeNames_);
    return shapeKnown_[what] = s;
}
void ModelView::face(const std::string& what, float weight) {
    const std::string s = shapeOf(what);
    if (s.empty()) return;
    if (const auto k = dress_.strength.find(what); k != dress_.strength.end()) weight = std::min(1.f, weight * k->second);
    pose_->shape(s, weight);
    for (const auto& [a, b] : {std::pair<const char*, const char*>{"Left", "Right"}, {"_L", "_R"}, {"left", "right"}})  // the other half, when it comes apart
        if (const size_t i = s.rfind(a); i != std::string::npos) return pose_->shape(std::string(s).replace(i, std::string(a).size(), b), weight);
}

void ModelView::start(const std::string& name, bool loop, double at) {
    int c = clipOf(name);
    if (c < 0) c = clipOf("idle");
    if (c < 0 && !model_.clips.empty()) c = 0;
    playing_ = name;
    if (c < 0) return;
    for (Track& t : tracks_) t.out = true;
    tracks_.push_back({c, at, tracks_.empty() ? 1.f : 0.f, loop, false});
    if (tracks_.size() > 5) tracks_.erase(tracks_.begin());
}

void ModelView::update(float dt, const Now& now) {
    if (!ready()) return;
    // Far away it is seen as well with fewer poses: the last one is kept meanwhile.
    owed_ += dt;
    if (now.every > 0 && owed_ < now.every) return;
    dt = std::min(.25f, owed_), owed_ = 0;
    const Uint64 t0 = SDL_GetPerformanceCounter();
    Now n = now;
    const float unit_ = 1 / std::max(1e-6f, model_.high.y - model_.low.y);
    if (actor_) {
        model::Actor::Now& b = n.room;
        b.at = n.at, b.mood = n.expression.empty() ? "idle" : n.expression, b.speaking = n.speaking, b.asleep = n.asleep, b.energy = n.energy, b.gazeX = n.gazeX, b.gazeY = n.gazeY, b.clips = &dress_.clips;
        b.scale = n.tall * dress_.size * unit_, b.root.y += dress_.up * n.tall;
        if (!b.inside) b.doing = n.stance == "lie" ? "sleep" : n.stance, b.steps = n.steps, b.speed = n.stance == "walk" ? .01f : 0;
        actor_->update(dt, b, *pose_), playing_ = actor_->playing(), place_ = actor_->matrix(b);
        // What hangs loose comes behind: a spring that the turns of the head pull.
        const float yaw = b.gazeX * 20 + b.yaw * 57.3f, side = float(std::sin(n.at * 1.7)) * .4f + yaw * .25f, fore = float(std::sin(double(b.steps) * 9)) * 2;
        swing(dt, side, fore);
    } else stand(dt, n);
    expression(dt, n);
    pose_->settle();
    if (!actor_) {  // one with no bones goes whole: it is taken from here to there, and it is said so
        const float s = n.tall * dress_.size * unit_, lean = waddle_ * .075f;
        const model::Quat q = model::turn({0, 1, 0}, n.room.yaw + dress_.turn * kPi / 180) * model::turn({0, 0, 1}, lean);
        const model::Vec3 middle{(model_.low.x + model_.high.x) / 2, model_.low.y, (model_.low.z + model_.high.z) / 2};
        place_ = model::compose(n.room.root + model::Vec3{0, (dress_.up - sink_) * n.tall, 0} - q * middle * s, q, {s, s, s});
    }
    moveMs_ += (double(SDL_GetPerformanceCounter() - t0) * 1000 / double(SDL_GetPerformanceFrequency()) - moveMs_) * .1;
}

void ModelView::swing(float dt, float side, float fore) {
    for (Swing& s : swings_) {
        for (int k = 0; k < 2; k++) {
            const float h = std::min(dt, .05f) / 2, pullX = std::clamp(side - before_[0], -6.f, 6.f) * 9, pullZ = std::clamp(fore - before_[1], -6.f, 6.f) * 9;
            s.vx += (-120 * s.x - 7 * s.vx - pullX * 30) * h, s.vz += (-120 * s.z - 7 * s.vz - pullZ * 30) * h;
            s.x += s.vx * h, s.z += s.vz * h;
        }
        s.x = std::clamp(s.x, -26.f, 26.f), s.z = std::clamp(s.z, -20.f, 20.f);
        pose_->add(s.node, model::turn({0, 0, 1}, s.x * kPi / 180) * model::turn({1, 0, 0}, s.z * kPi / 180));
    }
    before_[0] = side, before_[1] = fore;
}

// One whose skeleton is not understood does what its own file has.
void ModelView::stand(float dt, const Now& n) {
    std::string want = n.expression.empty() ? "idle" : n.expression;
    if (want == "connecting" || clipOf(want) < 0) want = "idle";
    static const char* const once[] = {"wave", "happy", "surprised", "look", "stretch"};
    // Something small of its own, when nobody asks anything of it: it looks round, it stretches. Never the same one twice.
    if (want == "idle") {
        if (n.at < whimEnd_) want = playing_;
        else if (n.at > nextWhim_) {
            seed_ = seed_ * 1103515245u + 12345u;
            const int kind = int(seed_ >> 16) % 5, which = kind == lastWhim_ ? (kind + 1) % 5 : kind;
            lastWhim_ = which;
            const char* const whim = which == 0 ? "stretch" : which < 3 ? "look" : "idle";
            const int c = clipOf(whim);
            if (c >= 0 && which < 3) want = whim, whimEnd_ = n.at + double(model_.clips[size_t(c)].seconds) - .3;
            nextWhim_ = std::max(whimEnd_, n.at) + (9 + double((seed_ >> 20) % 100) / 7) / std::max(.4f, n.energy);
        }
    } else {
        whimEnd_ = -1, nextWhim_ = std::max(nextWhim_, n.at + 5);
    }
    if (want != playing_) start(want, std::none_of(std::begin(once), std::end(once), [&](const char* o) { return want == o; }), n.at);
    float left = 0;
    for (Track& t : tracks_) t.weight = std::clamp(t.weight + (t.out ? 0 : dt / kBlend), 0.f, 1.f), left = t.weight;
    while (tracks_.size() > 1 && left >= 1) tracks_.erase(tracks_.begin());
    pose_->rest();
    for (const Track& t : tracks_) {
        const float w = t.weight * t.weight * (3 - 2 * t.weight);
        pose_->play(t.clip, (n.at - t.at) * (want == "idle" || n.asleep ? double(.75f + .25f * n.energy) : 1), w, t.loop);
    }
    // Where it looks: first the eyes, and the body behind them.
    near(yaw_, n.asleep ? 0 : n.gazeX * 20, 5, dt), near(pitch_, n.asleep ? 0 : n.gazeY * 12, 5, dt);
    if (body_ >= 0) pose_->add(body_, model::turn({0, 1, 0}, yaw_ * kPi / 180) * model::turn({1, 0, 0}, pitch_ * kPi / 180));
    if (eyes_ >= 0) pose_->move(eyes_, {n.asleep ? 0 : std::clamp(n.gazeX - yaw_ / 20 * .5f, -1.f, 1.f) * .022f, n.asleep ? 0 : -std::clamp(n.gazeY - pitch_ / 12 * .5f, -1.f, 1.f) * .016f, 0});
    // Loose parts: a spring that the turns of the body and its steps pull.
    const float side = float(std::sin(n.at * 1.7)) * .4f + yaw_ * .25f, fore = pitch_ * .4f;
    swing(dt, side, fore);
    // How it stands, over all that. What a file has no clip for is made up with the whole of it.
    waddle_ = sink_ = 0;
    for (Over& o : over_) {
        const bool on = n.stance == o.name;
        o.weight = std::clamp(o.weight + (on ? dt : -dt) / .30f, 0.f, 1.f);
        if (o.weight <= 0) continue;
        const float w = o.weight * o.weight * (3 - 2 * o.weight);
        const int c = clipOf(o.name);
        const bool walk = !std::strcmp(o.name, "walk");
        const double turns = double(n.steps) / std::max(.05, double(n.tall) * .46);  // of its legs: a stride goes with its height
        if (c >= 0) pose_->play(c, walk ? turns * double(model_.clips[size_t(c)].seconds) : n.at, w, true);
        else if (walk) waddle_ = w * float(std::sin(turns * 2 * kPi)), sink_ -= w * .035f * float(std::fabs(std::sin(turns * 2 * kPi)));
        else if (!std::strcmp(o.name, "sit")) sink_ += w * .16f;
    }
}

void ModelView::expression(float dt, const Now& n) {
    // The face. What opens the mouth is the sound, and nothing of it says what is felt.
    const std::string& e = n.expression;
    const bool joy = e == "happy" || e == "wave";
    near(blink_, n.asleep || n.blink ? 1 : 0, n.blink ? 45 : 22, dt);
    near(happy_, e == "happy" ? 1 : 0, 14, dt), near(big_, e == "surprised" ? 1 : e == "listening" ? .25f : 0, 14, dt), near(sad_, e == "sad" ? 1 : 0, 8, dt);
    const float v = std::clamp((n.voice - .04f) / .55f, 0.f, 1.f), sum = std::max(.05f, n.low + n.mid + n.high), dark = n.low / sum, bright = (n.mid * .6f + n.high) / sum;
    near(open_, n.speaking ? v * std::clamp(1.15f - std::fabs(bright - dark) * .5f, .5f, 1.f) : 0, v > open_ ? 34 : 18, dt);
    near(round_, e == "surprised" ? .8f : n.speaking ? v * std::clamp((dark - .42f) * 2.2f, 0.f, 1.f) : n.asleep ? .35f + .15f * float(std::sin(n.at * 1.05)) : 0, 20, dt);
    near(wide_, n.speaking ? v * std::clamp((bright - .34f) * 2.f, 0.f, .9f) : 0, 20, dt);
    near(smile_, joy ? 1 : n.speaking ? .18f : 0, 12, dt);
    face("blink", std::max(0.f, blink_ - happy_)), face("happy", happy_), face("wide", big_), face("sad", sad_ * (1 - blink_));
    const float total = std::max(1.f, open_ + round_ + wide_ + smile_);
    face("open", open_ * (1 - round_ * .6f) / total), face("round", round_ / total), face("mouth-wide", wide_ / total), face("smile", smile_ * (1 - open_ * .5f) / total), face("mouth-sad", sad_);
}

bool ModelView::project(const model::Vec3& p, float& x, float& y) const {
    const float tall = model_.high.y - model_.low.y, up = 1.34f, high = shown_[2] * up, broad = high * aspect_, top = shown_[1] - high * (1 - .06f / up);
    const model::Mat4 view = model::lookAt(eye_.at, eye_.to);
    const model::Vec3 v = view.point(p), d = eye_.at - eye_.to;
    const float far = std::sqrt(dot(d, d)), k = far / std::max(.01f, -v.z) / (tall * up);
    if (v.z > -.01f * tall) return false;
    x = shown_[0] + v.x * k * high, y = top + high / 2 - v.y * k * high;
    return broad > 0;
}

bool ModelView::draw(SDL_Renderer* renderer, Canvas& canvas, float x, float y, float height, float alpha, float light, Rect& bounds) {
    if (!ready()) return false;
    renderer = canvas.renderer();
    if (!stage_) stage_ = model::Stage::make(renderer, gpu_);
    const float tall = model_.high.y - model_.low.y, wide = std::max(model_.high.x - model_.low.x, tall * .5f);
    // Room over its head and at its sides, for whoever jumps or opens the arms.
    const float up = 1.34f, across = std::max(1.f, wide / tall) * 1.30f;
    model::Eye eye;
    eye.height = tall * up;
    eye.to = {(model_.low.x + model_.high.x) / 2, model_.low.y + tall * (up / 2 - .06f), (model_.low.z + model_.high.z) / 2};
    const float yaw = viewYaw_ + dress_.turn * kPi / 180, pitch = viewPitch_ ? std::clamp(viewPitch_, -.5f, 1.2f) : .05f;
    const model::Quat front = actor_ ? actor_->human().front : model::Quat{};
    eye.at = eye.to + front * model::Vec3{-std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)} * (tall * 3.2f);
    height *= dress_.size, y += height * (sink_ - dress_.up);
    const float pixels = height * up * canvas.scale();
    const int h = std::clamp(int(std::ceil(pixels * 1.5f / 64)) * 64, 256, 1280), w = std::clamp(int(float(h) * across / up / 32) * 32, 128, 1536);
    SDL_Texture* t = stage_->draw(renderer, model_, *pose_, light_, eye, w, h);
    if (!t && gpu_) {  // it opened, and then it could not: the processor takes it from here
        logf("3D: %s could not draw it: the processor does", stage_->name());
        gpu_ = false, stage_ = model::Stage::make(renderer, false);
        t = stage_->draw(renderer, model_, *pose_, light_, eye, w, h);
    }
    if (!t) return error_ = "it cannot be drawn", false;
    const float high = height * up, broad = high * float(w) / float(h), top = y - high * (1 - .06f / up);
    int tw = 1, th = 1;
    SDL_QueryTexture(t, nullptr, nullptr, &tw, &th);
    const float lean = waddle_ * .075f, cs = std::cos(lean), sn = std::sin(lean), sx = broad / float(tw), sy = high / float(th), dy = top - y;
    canvas.sprite(t, {cs * sx, sn * sx, -sn * sy, cs * sy, x - cs * broad / 2 - sn * dy, y - sn * broad / 2 + cs * dy}, {0, 0, tw, th}, Color{light, light, light, alpha});
    shown_[0] = x, shown_[1] = y, shown_[2] = height, eye_ = eye, aspect_ = float(tw) / float(th);
    bounds = {x - height * wide / tall / 2, y - height, height * wide / tall, height};
    return true;
}
}  // namespace mnx::ui
