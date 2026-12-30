// MuseNX2 — SPDX-License-Identifier: MIT
#include "avatar/rig.h"

#include <algorithm>
#include <cmath>

namespace mnx::avatar {
namespace {
constexpr float kTurn = 6.2831853f;
bool has(const std::vector<std::string>& list, const std::string& v) { return std::find(list.begin(), list.end(), v) != list.end(); }
float eased(Ease e, float v) {
    switch (e) {
        case Ease::Linear: return v;
        case Ease::Hold: return 0;
        case Ease::In: return v * v;
        case Ease::Out: return 1 - (1 - v) * (1 - v);
        case Ease::Smooth: return v * v * (3 - 2 * v);
        case Ease::Back: return 1 + 2.70158f * (v - 1) * (v - 1) * (v - 1) + 1.70158f * (v - 1) * (v - 1);
        case Ease::Bounce: return 1 - std::fabs(std::cos(v * v * kTurn * .75f)) * (1 - v);
    }
    return v;
}
}  // namespace

float keyed(const std::vector<Key>& keys, float at) {
    if (keys.empty()) return 0;
    if (at <= keys.front().at) return keys.front().value;
    for (size_t i = 1; i < keys.size(); i++)
        if (at < keys[i].at) {
            const float span = std::max(1e-4f, keys[i].at - keys[i - 1].at);
            return keys[i - 1].value + (keys[i].value - keys[i - 1].value) * eased(keys[i].ease, (at - keys[i - 1].at) / span);
        }
    return keys.back().value;
}

Rig::Rig(const Pack& pack) : pack_(pack), poses_(pack.layers.size()), springs_(pack.layers.size()) {}

float Rig::weight(const std::string& what) const {
    if (what == "always") return 1;
    auto i = weights_.find(what);
    return i == weights_.end() ? 0 : i->second;
}

void Rig::hit(float push) {
    for (size_t i = 0; i < springs_.size(); i++)
        if (pack_.layers[i].spring > 0) springs_[i].speed += push * (i % 2 ? -1.f : 1.f);
}

// A clip begins when its name does, and its keys add to the waves. Where two move the same thing the one with more
// priority wins, as far as it has come in.
void Rig::clips(float dt, const Now& now) {
    if (now.expression != last_) {
        for (Playing& p : playing_) p.leaving = p.leaving || p.clip->with != now.expression;
        for (const KeyClip& c : pack_.clips) {
            if (c.with != now.expression) continue;
            auto old = std::find_if(playing_.begin(), playing_.end(), [&](const Playing& p) { return p.clip == &c; });
            if (old != playing_.end()) old->leaving = false, old->at = c.loop ? old->at : 0;
            else playing_.push_back({&c});
        }
        std::stable_sort(playing_.begin(), playing_.end(), [](const Playing& a, const Playing& b) { return a.clip->priority < b.clip->priority; });
        last_ = now.expression;
    }
    for (Playing& p : playing_) {
        p.at += dt;
        if (p.at >= p.clip->seconds) p.clip->loop ? void(p.at = std::fmod(p.at, p.clip->seconds)) : void((p.at = p.clip->seconds, p.leaving = p.leaving || !p.clip->hold));
        const float step = p.clip->blend > 0 ? dt / p.clip->blend : 1;
        p.weight = std::clamp(p.weight + (p.leaving ? -step : step), 0.f, 1.f);
    }
    playing_.erase(std::remove_if(playing_.begin(), playing_.end(), [](const Playing& p) { return p.leaving && p.weight <= 0; }), playing_.end());
    using What = Motion::What;
    std::map<std::pair<int, int>, float> sum;
    for (const Playing& p : playing_) {
        const float w = p.weight * p.weight * (3 - 2 * p.weight);
        for (const Track& t : p.clip->tracks) {
            float& v = sum[{t.layer, int(t.what)}];
            v = v * (1 - w) + keyed(t.keys, p.at) * w;
        }
    }
    for (const auto& [key, v] : sum) {
        Pose& q = poses_[size_t(key.first)];
        switch (What(key.second)) {
            case What::X: q.x += v; break;
            case What::Y: q.y += v; break;
            case What::Rotate: q.turn += v; break;
            case What::ScaleX: q.sx += v; break;
            case What::ScaleY: q.sy += v; break;
            case What::Alpha: q.alpha += v; break;
        }
    }
}

// Ears, hair, straps: they are carried by their parent and arrive late. Small steps, so that it does not blow up when a
// picture takes long.
void Rig::springs(float dt) {
    std::vector<float> turn(poses_.size()), side(poses_.size());
    for (size_t i = 0; i < poses_.size(); i++) {
        const Layer& l = pack_.layers[i];
        const size_t p = size_t(std::max(0, l.parent));
        const float carried = l.parent >= 0 ? turn[p] : 0, x = (l.parent >= 0 ? side[p] : 0) + poses_[i].x;
        if (l.spring > 0) {
            Spring& s = springs_[i];
            if (first_) s.lastTurn = carried, s.lastX = x;
            const float moved = carried - s.lastTurn, speed = dt > 0 ? (x - s.lastX) / dt : 0, jerk = speed - s.lastSpeedX;
            s.lastTurn = carried, s.lastX = x, s.lastSpeedX = speed;
            s.angle -= moved * l.follow;                    // it stays where it was
            s.speed -= std::clamp(jerk, -900.f, 900.f) * l.follow * .12f;
            const int steps = std::max(1, int(std::ceil(dt / .004f)));
            for (int k = 0; k < steps; k++) {
                const float h = dt / float(steps);
                s.speed += (-l.spring * s.angle - l.damping * s.speed) * h;
                s.angle += s.speed * h;
            }
            s.angle = std::clamp(s.angle, -l.swing, l.swing);
            poses_[i].turn += s.angle;
        }
        turn[i] = carried + poses_[i].turn;
        side[i] = x;
    }
    first_ = false;
}

void Rig::update(float dt, const Now& now) {
    time_ += double(dt);
    for (const char* name : {"idle", "listening", "thinking", "speaking", "connecting", "sleeping", "happy", "surprised", "sad", "wave"}) {
        float& w = weights_[name];
        const bool on = now.expression == name || (now.state == name && now.expression != "sleeping");
        w += ((on ? 1.f : 0.f) - w) * (1 - std::exp(-dt * 9));
    }
    weights_["energy"] = now.energy, weights_["voice"] = now.voice;
    weights_["low"] = now.low, weights_["mid"] = now.mid, weights_["high"] = now.high;
    float &gx = weights_["gaze_x"], &gy = weights_["gaze_y"];
    gx += (now.gazeX - gx) * (1 - std::exp(-dt * 11));
    gy += (now.gazeY - gy) * (1 - std::exp(-dt * 11));

    const float t = float(std::fmod(time_, 3600.));
    for (size_t i = 0; i < poses_.size(); i++) {
        const Layer& l = pack_.layers[i];
        const float shown = poses_[i].shown;
        Pose q;
        q.alpha = l.alpha;
        for (const Motion& m : l.motions) {
            const float v = m.amount * weight(m.with) * (m.hz > 0 ? std::sin(kTurn * (m.hz * t + m.phase)) : 1);
            switch (m.what) {
                case Motion::What::X: q.x += v; break;
                case Motion::What::Y: q.y += v; break;
                case Motion::What::Rotate: q.turn += v; break;
                case Motion::What::ScaleX: q.sx += v; break;
                case Motion::What::ScaleY: q.sy += v; break;
                case Motion::What::Alpha: q.alpha += v; break;
            }
        }
        // What is nearer moves more as it looks around: some depth, with flat pictures.
        q.x += l.depth * gx, q.y += l.depth * gy * .6f;
        const bool shows = (l.eyes.empty() || has(l.eyes, now.eyes)) && (l.mouth.empty() || has(l.mouth, now.mouth)) && (l.only.empty() || has(l.only, now.expression));
        const float speed = !l.mouth.empty() ? 42 : !l.eyes.empty() ? 34 : 12;
        q.shown = first_ ? float(shows) : shown + (float(shows) - shown) * (1 - std::exp(-dt * speed));
        if (std::fabs(q.shown - float(shows)) < .02f) q.shown = float(shows);
        poses_[i] = q;
    }
    clips(dt, now);
    springs(dt);
}
}  // namespace mnx::avatar
