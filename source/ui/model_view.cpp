// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/model_view.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "platform/platform.h"

namespace mnx::ui {
namespace {
constexpr float kPi = 3.14159265f, kBlend = .32f;
void near(float& v, float goal, float speed, float dt) { v += (goal - v) * (1 - std::exp(-dt * speed)); }
}  // namespace

ModelView::ModelView(const std::string& file) : file_(file) {
    // Reading it and its pictures takes tenths of a second: not in the thread that draws.
    thread_ = SDL_CreateThread([](void* me) {
        platform::enterWorker();
        ModelView& v = *static_cast<ModelView*>(me);
        if (!model::loadGlb(v.file_, v.model_, v.error_)) logf("model %s: %s", v.file_.c_str(), v.error_.c_str());
        v.loaded_ = true;
        return 0;
    }, "model", this);
    if (!thread_) error_ = "no thread", loaded_ = true;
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
    pose_ = std::make_unique<model::Pose>(model_);
    body_ = model_.node("body"), eyes_ = model_.node("eyes");
    if (body_ < 0) body_ = model_.node("head");
    for (const model::Node& n : model_.nodes)
        if (n.name.rfind("leaf", 0) == 0 || n.name.rfind("ear", 0) == 0 || n.name.rfind("tail", 0) == 0 || n.name.rfind("hair", 0) == 0) swings_.push_back({int(&n - &model_.nodes[0])});
    bytes_ = model_.vertices * sizeof(model::Vertex) * 2;
    for (const media::Picture& p : model_.pictures) bytes_ += p.rgba.size();
    logf("model %s: %d triangles, %d joints, %d clips", file_.c_str(), int(model_.triangles), int(model_.skins.empty() ? 0 : model_.skins[0].joints.size()), int(model_.clips.size()));
    return true;
}

void ModelView::start(const std::string& name, bool loop, double at) {
    int c = model_.clip(name);
    if (c < 0) c = model_.clip("idle");
    if (c < 0 && !model_.clips.empty()) c = 0;
    playing_ = name;
    if (c < 0) return;
    for (Track& t : tracks_) t.out = true;
    tracks_.push_back({c, at, tracks_.empty() ? 1.f : 0.f, loop, false});
    if (tracks_.size() > 5) tracks_.erase(tracks_.begin());
}

void ModelView::update(float dt, const Now& n) {
    if (!ready()) return;
    std::string want = n.expression.empty() ? "idle" : n.expression;
    if (want == "connecting" || model_.clip(want) < 0) want = "idle";
    static const char* const once[] = {"wave", "happy", "surprised", "look", "stretch"};
    // Something small of its own, when nobody asks anything of it: it looks round, it stretches. Never the same one twice.
    if (want == "idle") {
        if (n.at < whimEnd_) want = playing_;
        else if (n.at > nextWhim_) {
            seed_ = seed_ * 1103515245u + 12345u;
            const int kind = int(seed_ >> 16) % 5, which = kind == lastWhim_ ? (kind + 1) % 5 : kind;
            lastWhim_ = which;
            const char* const whim = which == 0 ? "stretch" : which < 3 ? "look" : "idle";
            const int c = model_.clip(whim);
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
    for (Swing& s : swings_) {
        for (int k = 0; k < 2; k++) {
            const float h = dt / 2, pullX = (side - before_[0]) * 9, pullZ = (fore - before_[1]) * 9;
            s.vx += (-120 * s.x - 7 * s.vx - pullX * 30) * h, s.vz += (-120 * s.z - 7 * s.vz - pullZ * 30) * h;
            s.x += s.vx * h, s.z += s.vz * h;
        }
        s.x = std::clamp(s.x, -26.f, 26.f), s.z = std::clamp(s.z, -20.f, 20.f);
        pose_->add(s.node, model::turn({0, 0, 1}, s.x * kPi / 180) * model::turn({1, 0, 0}, s.z * kPi / 180));
    }
    before_[0] = side, before_[1] = fore;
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
    pose_->shape("blink", std::max(0.f, blink_ - happy_)), pose_->shape("happy", happy_), pose_->shape("wide", big_), pose_->shape("sad", sad_ * (1 - blink_));
    const float total = std::max(1.f, open_ + round_ + wide_ + smile_);
    pose_->shape("open", open_ * (1 - round_ * .6f) / total), pose_->shape("round", round_ / total), pose_->shape("mouth-wide", wide_ / total), pose_->shape("smile", smile_ * (1 - open_ * .5f) / total), pose_->shape("mouth-sad", sad_);
    pose_->settle();
}

bool ModelView::draw(SDL_Renderer* renderer, Canvas& canvas, float x, float y, float height, float alpha, float light, Rect& bounds) {
    if (!ready()) return false;
    if (!stage_) stage_ = model::Stage::make(renderer, gpu_);
    const float tall = model_.high.y - model_.low.y, wide = std::max(model_.high.x - model_.low.x, tall * .5f);
    // Room over its head and at its sides, for whoever jumps or opens the arms.
    const float up = 1.34f, across = std::max(1.f, wide / tall) * 1.30f;
    model::Eye eye;
    eye.height = tall * up;
    eye.to = {(model_.low.x + model_.high.x) / 2, model_.low.y + tall * (up / 2 - .06f), (model_.low.z + model_.high.z) / 2};
    eye.at = eye.to + model::Vec3{0, tall * .16f, tall * 3.2f};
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
    canvas.sprite(t, {broad / float(tw), 0, 0, high / float(th), x - broad / 2, top}, {0, 0, tw, th}, Color{light, light, light, alpha});
    bounds = {x - height * wide / tall / 2, y - height, height * wide / tall, height};
    return true;
}
}  // namespace mnx::ui
