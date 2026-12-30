// MuseNX2 — SPDX-License-Identifier: MIT
#include "world/life.h"

#include <algorithm>
#include <cmath>

namespace mnx::world {
namespace {
constexpr float kPi = 3.14159265f, kWalk = .62f, kSeat = .9f;  // metres a second; seconds to sit down
float turnTo(float from, float to, float most) {
    float d = std::remainder(to - from, 2 * kPi);
    return from + std::clamp(d, -most, most);
}
}  // namespace

const char* Life::name(By by) { return by == By::Itself ? "itself" : by == By::Owner ? "owner" : "muse"; }

void Life::set(const World& w, const std::vector<Spot>& extra, const std::vector<Block>& more, float body) {
    std::vector<Block> blocks = w.blocks;
    blocks.insert(blocks.end(), more.begin(), more.end());
    body_ = body;
    floor_.set(w.floor, blocks, body);
    spots_ = w.spots;
    spots_.insert(spots_.end(), extra.begin(), extra.end());
    home_ = floor_.nearest(w.start[0], w.start[1]);
    // What cannot be reached is not asked for: something of its owner's may be in the way.
    spots_.erase(std::remove_if(spots_.begin(), spots_.end(), [&](const Spot& s) { return floor_.way(home_, s.hasFrom ? Point{s.fromX, s.fromZ} : Point{s.at.x, s.at.z}).empty(); }), spots_.end());
    if (seat_ <= 0 && !floor_.free(at_.x, at_.z)) {  // something has been put where it was
        const Point p = floor_.nearest(at_.x, at_.z);
        at_ = {p.x, 0, p.z};
    }
    if (has_ && !plan_.spot.empty() && !spot(plan_.spot)) free();
    if (!way_.empty()) way_ = floor_.way({at_.x, at_.z}, way_.back());
}
const Spot* Life::spot(const std::string& id) const {
    for (const Spot& s : spots_)
        if (s.id == id) return &s;
    return nullptr;
}
void Life::home() { place(home_.x, home_.z); }
void Life::place(float x, float z) {
    const Point p = floor_.nearest(x, z);
    at_ = {p.x, 0, p.z};
    seat_ = speed_ = 0, sat_ = has_ = hasBefore_ = false;
    way_.clear(), where_.clear(), doing_ = "stand", by_ = By::Itself;
    wantYaw_ = 0;
}
void Life::free() {
    has_ = hasBefore_ = false;
    way_.clear();
    until_ = now_ + 1;
    if (sat_) sat_ = false;
    by_ = By::Itself;
}

bool Life::ask(const std::string& what, By by, double seconds) {
    const Spot* s = spot(what);
    if (!s) {  // by what is done there: the nearest
        float least = 1e9f;
        for (const Spot& k : spots_)
            if (k.what == what)
                if (const float d = std::hypot(k.at.x - at_.x, k.at.z - at_.z); d < least) least = d, s = &k;
    }
    if (!s) return false;
    begin({s->id, {}, by, seconds}, now_);
    hasBefore_ = false;
    return true;
}
bool Life::go(float x, float z, By by) {
    const Point p = floor_.nearest(x, z);
    if (floor_.way({at_.x, at_.z}, p).empty()) return false;
    begin({"", p, by, 0}, now_);
    hasBefore_ = false;
    return true;
}

void Life::begin(const Plan& p, double now) {
    if (has_ && plan_.spot == p.spot && !p.spot.empty() && where_ == p.spot) {  // it is there already
        plan_ = p, by_ = p.by, until_ = now + (p.seconds > 0 ? p.seconds : 40);
        return;
    }
    plan_ = p, has_ = true, by_ = p.by;
    sat_ = false;      // it gets up first
    where_.clear();
    Point to = p.to;
    if (const Spot* s = spot(p.spot)) to = s->hasFrom ? Point{s->fromX, s->fromZ} : Point{s->at.x, s->at.z};
    way_ = floor_.way({seat_ > 0 ? footAt_.x : at_.x, seat_ > 0 ? footAt_.z : at_.z}, to);
    if (way_.empty()) way_.push_back(floor_.nearest(to.x, to.z));
    lately_.push_back(p.spot);
    if (lately_.size() > 3) lately_.pop_front();
}

Life::Plan Life::idea(double hour) {
    auto random = [&] { return seed_ = seed_ * 1103515245u + 12345u, float(seed_ >> 16 & 0x7fff) / 32768; };
    // How much each thing calls, by the hour: at night sleep and rest, in the morning the window, by day all of it.
    const bool night = hour >= 23 || hour < 7, late = hour >= 21, morning = hour >= 7 && hour < 11;
    auto calls = [&](const Spot& s) -> float {
        if (s.what == "sleep") return night ? 6 : late ? 1.2f : .12f;
        if (s.what == "sit") return night ? 1.5f : late ? 3 : 2;
        if (s.what == "look") return morning ? 3 : night ? .6f : 1.7f;
        if (s.what == "play") return night ? .1f : 1.8f;
        if (s.what == "work") return night ? .1f : late ? .6f : 1.6f;
        return 1.4f;
    };
    float sum = 0;
    std::vector<std::pair<float, const Spot*>> all;
    for (const Spot& s : spots_) {
        if (std::find(lately_.begin(), lately_.end(), s.id) != lately_.end() && spots_.size() > lately_.size()) continue;
        all.push_back({sum += calls(s), &s});
    }
    Plan p;
    if (all.empty() || random() < .18f) {  // a walk with no aim
        const Point to = floor_.nearest(home_.x + (random() - .5f) * 2.6f, home_.z + (random() - .5f) * 1.2f);
        p.to = to, p.seconds = 5 + 9 * double(random());
        return p;
    }
    const float r = random() * sum;
    for (const auto& [upTo, s] : all)
        if (r <= upTo) {
            p.spot = s->id;
            const double base = s->what == "sleep" ? 120 : s->what == "sit" ? 38 : s->what == "work" ? 32 : s->what == "play" ? 20 : 13;
            p.seconds = base * (.7 + .9 * double(random()));
            break;
        }
    return p;
}

void Life::arrive(double now) {
    const Spot* s = has_ ? spot(plan_.spot) : nullptr;
    speed_ = 0;
    until_ = now + (plan_.seconds > 0 ? plan_.seconds : plan_.by == By::Itself ? 10 : 45);
    if (!s) {
        where_.clear(), doing_ = "stand";
        if (plan_.by != By::Muse) wantYaw_ = 0;
        return;
    }
    where_ = s->id;
    wantYaw_ = s->turn;
    if (s->hasFrom || s->at.y > .03f || s->what == "sit" || s->what == "sleep") sat_ = true, seatAt_ = s->at, footAt_ = at_;
}

void Life::walk(float dt, double now) {
    if (way_.empty()) return;
    const float dx = way_[0].x - at_.x, dz = way_[0].z - at_.z, far = std::hypot(dx, dz);
    const bool last = way_.size() == 1;
    if (far < (last ? .025f : .10f)) {
        way_.erase(way_.begin());
        if (way_.empty()) arrive(now);
        return;
    }
    wantYaw_ = std::atan2(dx, dz);
    const float off = std::fabs(std::remainder(wantYaw_ - yaw_, 2 * kPi));
    // It turns before it goes, slows where it turns, and stops little by little.
    float want = kWalk * std::clamp(1.25f - off * 1.1f, 0.f, 1.f);
    if (last) want = std::min(want, .10f + far * 1.5f);
    speed_ += std::clamp(want - speed_, -dt * 2.4f, dt * 1.5f);
    const float step = std::min(far, speed_ * dt);
    at_.x += dx / far * step, at_.z += dz / far * step;
    steps_ += step;
    doing_ = "walk";
}

void Life::update(float dt, const Now& n) {
    now_ = n.at;
    if (n.attends && !attends_) {  // it leaves what it was doing, and will remember it
        attends_ = true;
        if (has_ && plan_.by == By::Itself) before_ = plan_, hasBefore_ = true;
        else hasBefore_ = false;
        // Where it sits it can listen as well: it only comes when it is lying, or with its back to who speaks.
        const Spot* s = spot(where_);
        const bool here = has_ && way_.empty() && (!s || ((s->what == "sit" || s->what == "stand") && std::fabs(std::remainder(s->turn, 2 * kPi)) < 1.2f));
        if (!here && !(has_ && plan_.by == By::Muse && !way_.empty())) {
            const Point near = std::hypot(at_.x - home_.x, at_.z - home_.z) < 1.1f && seat_ <= 0 && at_.z > home_.z - .5f ? Point{at_.x, at_.z} : home_;
            begin({"", near, By::Owner, 1e9}, n.at);
        }
    }
    if (n.attends) attendedAt_ = n.at;
    else if (attends_ && n.at - attendedAt_ > 4) {
        attends_ = false;
        if (hasBefore_) begin(before_, n.at), hasBefore_ = false;  // back to what it was
        else until_ = std::min(until_, n.at + 3), by_ = has_ ? plan_.by : By::Itself;
    }
    // Up and down from where it sits.
    const float goal = sat_ ? 1 : 0, was = seat_;
    if (way_.empty() || seat_ > 0) seat_ = std::clamp(seat_ + (goal > seat_ ? dt : -dt) / kSeat, 0.f, 1.f);
    if (seat_ > 0 || was > 0) {
        const float v = seat_ * seat_ * (3 - 2 * seat_), hop = std::sin(v * kPi) * .10f;
        at_ = footAt_ + (seatAt_ - footAt_) * v;
        at_.y += hop;
        if (seat_ <= 0) at_ = footAt_;
        const Spot* s = spot(where_);
        doing_ = sat_ && s && seat_ > .45f ? s->what : "stand";
    } else if (!n.still || n.attends) {
        walk(dt, n.at);
    }
    if (way_.empty() && seat_ <= 0) {
        speed_ = std::max(0.f, speed_ - dt * 3);
        const Spot* s = spot(where_);
        doing_ = s ? s->what : "stand";
        if (attends_ && (!s || s->what != "sit")) wantYaw_ = 0;
    }
    if (attends_ && seat_ >= 1 && doing_ == "sit") wantYaw_ = yaw_ + std::remainder(0 - yaw_, 2 * kPi) * .35f;
    yaw_ = turnTo(yaw_, wantYaw_, dt * (speed_ > .1f ? 4.2f : 3.2f));
    if (attends_ || n.still || !way_.empty() || (seat_ > 0 && seat_ < 1)) return;
    if (n.asleep && doing_ != "sleep") {  // nobody is there: to bed, if it has one
        if (!(has_ && spot(plan_.spot) && spot(plan_.spot)->what == "sleep")) {
            for (const Spot& s : spots_)
                if (s.what == "sleep") return begin({s.id, {}, By::Itself, 1e9}, n.at);
        }
        return;
    }
    if (n.at > until_ && !(n.asleep && doing_ == "sleep")) begin(idea(n.hour), n.at);
}
}  // namespace mnx::world
