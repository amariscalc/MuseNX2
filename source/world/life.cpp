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
    body_ = body, blocks_ = blocks;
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
    steps2_.clear(), stage_.clear(), flat_ = touch_ = 0, uses_ = false;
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
    plan_ = p, has_ = true, by_ = p.by, uses_ = false;
    sat_ = false;      // it gets up first
    where_.clear();
    Point to = p.to;
    if (const Spot* s = spot(p.spot)) to = s->hasFrom ? Point{s->fromX, s->fromZ} : Point{s->at.x, s->at.z};
    // Between a sofa and its table one goes in a file: from there it comes back by where it came.
    const Vec3 stands = seat_ > 0 ? footAt_ : at_;
    const bool narrow = narrow_ && !floor_.free(stands.x, stands.z);
    way_ = floor_.way(narrow ? floor_.nearest(out_.x, out_.z) : Point{stands.x, stands.z}, to);
    if (way_.empty()) way_.push_back(floor_.nearest(to.x, to.z));
    if (narrow) way_.insert(way_.begin(), out_);
    narrow_ = false;
    if (const Spot* s = spot(p.spot); s && leg_ > 0 && s->hasFrom && s->what == "sit" && s->at.y > .12f) {
        const float far = edge(s->at, s->turn) + .16f;
        const Point front{s->at.x + std::sin(s->turn) * far, s->at.z + std::cos(s->turn) * far};
        if (std::hypot(front.x - to.x, front.z - to.z) > .12f && true) {
            // Straight, or first to the line of the seat and then along it.
            const Point last = way_.back();
            const float along = (last.x - front.x) * std::cos(s->turn) - (last.z - front.z) * std::sin(s->turn);
            const Point corner{front.x + std::cos(s->turn) * along, front.z - std::sin(s->turn) * along};
            if (clear(last, front, .11f)) out_ = last, narrow_ = true, way_.push_back(front);
            else if (clear(last, corner, .11f) && clear(corner, front, .11f)) out_ = corner, narrow_ = true, way_.push_back(corner), way_.push_back(front);
        }
    }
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
        if (s.what == "play" || s.what == "dance") return night ? .1f : s.what == "dance" ? 1.f : 1.8f;
        if (s.what == "read") return night ? .5f : late ? 2.4f : 1.6f;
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
            const double base = s->what == "sleep" ? 120 : s->what == "sit" ? 38 : s->what == "work" ? 32 : s->what == "play" ? 20 : s->what == "read" ? 34 : s->what == "dance" ? 14 : 13;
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
    // Legs that are longer go further. Far away, or called by its owner, it hurries.
    float whole = far;
    for (size_t i = 1; i < way_.size(); i++) whole += std::hypot(way_[i].x - way_[i - 1].x, way_[i].z - way_[i - 1].z);
    const float pace = leg_ > 0 ? leg_ * (whole > 3.2f && by_ == By::Owner ? 2.9f : 1.35f) : kWalk;
    float want = pace * std::clamp(1.25f - off * 1.1f, 0.f, 1.f);
    if (last) want = std::min(want, .10f + far * 1.5f);
    speed_ += std::clamp(want - speed_, -dt * 2.4f, dt * 1.5f);
    const float step = std::min(far, speed_ * dt);
    at_.x += dx / far * step, at_.z += dz / far * step;
    steps_ += step;
    doing_ = "walk";
}

// ---- Of who has a skeleton: each change of place is a movement of its own, whose end is where the next one begins ------------
float Life::desk() const {
    const Spot* s = spot(where_);
    return s && s->what == "work" ? s->hands : 0;
}
float Life::edge(Vec3 from, float yaw) const {
    auto in = [&](float x, float z) {
        return std::any_of(blocks_.begin(), blocks_.end(), [&](const Block& b) {
            const float c = std::cos(b.turn), s = std::sin(b.turn), dx = x - b.x, dz = z - b.z;
            return std::fabs(dx * c - dz * s) < b.w / 2 && std::fabs(dx * s + dz * c) < b.d / 2;
        });
    };
    if (!in(from.x, from.z)) return thigh_ * .8f;
    float far = 0;
    while (far < 1.5f && in(from.x + std::sin(yaw) * far, from.z + std::cos(yaw) * far)) far += .02f;
    return far;
}
bool Life::clear(Point a, Point b, float wide) const {
    const int n = std::max(2, int(std::hypot(b.x - a.x, b.z - a.z) / .03f));
    for (int i = 0; i <= n; i++) {
        const float x = a.x + (b.x - a.x) * float(i) / float(n), z = a.z + (b.z - a.z) * float(i) / float(n);
        for (const Block& k : blocks_) {
            const float c = std::cos(k.turn), s = std::sin(k.turn), dx = x - k.x, dz = z - k.z;
            if (std::fabs(dx * c - dz * s) < k.w / 2 + wide && std::fabs(dx * s + dz * c) < k.d / 2 + wide) return false;
        }
    }
    return true;
}
void Life::sit(double now) {
    const Spot* s = spot(where_);
    if (!s) return void(sat_ = false);
    const bool lies = s->what == "sleep", high = seatAt_.y > .12f;
    const Vec3 feet = footAt_;
    if (!high) {  // on the floor, where it is
        if (lies) steps2_.push_back({"floor_lie_down", 3.0f, feet, feet, s->turn, 0, 1, 0, 1});
        else steps2_.push_back({"floor_sit_down", 1.1f, feet, feet, s->turn, 0, 1, 0, 0});
    } else {
        const float face = lies ? std::atan2(feet.x - seatAt_.x, feet.z - seatAt_.z) : s->turn, far = edge(seatAt_, face), in = std::min(far, thigh_ * .92f);
        // As near the edge as its thighs ask for: its knees have to bend where the seat ends.
        const Vec3 place{seatAt_.x + std::sin(face) * (far - in), seatAt_.y, seatAt_.z + std::cos(face) * (far - in)};
        steps2_.push_back({"sit_down", 1.35f, feet, place, face, 0, 1, 0, 0});
        if (lies) steps2_.push_back({"lie_down", 2.7f, place, seatAt_, s->turn, 1, 1, 0, 1});
    }
    (void)now;
}
void Life::rise() {
    const Vec3 feet = footAt_;
    if (pelvis_.y < .12f) {
        if (flat_ > .5f) steps2_.push_back({"floor_get_up", 2.4f, pelvis_, feet, yaw_, 1, 0, 1, 0});
        else steps2_.push_back({"floor_stand_up", 1.2f, pelvis_, feet, yaw_, 1, 0, 0, 0});
        return;
    }
    Vec3 place = pelvis_;
    float face = yaw_;
    if (flat_ > .5f) {
        face = std::atan2(feet.x - pelvis_.x, feet.z - pelvis_.z);
        const float far = edge(pelvis_, face), in = std::min(far, thigh_ * .92f);
        place = {pelvis_.x + std::sin(face) * (far - in), pelvis_.y, pelvis_.z + std::cos(face) * (far - in)};
        steps2_.push_back({"wake_up", 3.6f, pelvis_, place, face, 1, 1, 1, 0});
    }
    steps2_.push_back({"stand_up", 1.15f, place, feet, face, 1, 0, 0, 0});
}
bool Life::useAt(Vec3 what, float around, By by) {
    // From the side of whoever looks, or from the nearest place where it can stand.
    const Point near = floor_.nearest(what.x, what.z + around);
    if (std::hypot(near.x - what.x, near.z - what.z) > around + .75f || floor_.way({at_.x, at_.z}, near).empty()) return false;
    begin({"", near, by, 3}, now_);
    hasBefore_ = false, uses_ = true, given_ = took_ = false, touchAt_ = what;
    return true;
}

void Life::update(float dt, const Now& n) {
    now_ = n.at;
    const float before = yaw_;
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
    if (leg_ > 0) {
        if (!steps2_.empty()) {
            const Step& s = steps2_.front();
            if (stage_.empty()) stage_ = s.clip, part_ = 0, yaw0_ = yaw_;
            part_ = std::min(1.f, part_ + dt / s.seconds);
            const float v = part_ * part_ * (3 - 2 * part_);
            pelvis_ = s.from + (s.to - s.from) * v, seat_ = s.seat0 + (s.seat1 - s.seat0) * v, flat_ = s.flat0 + (s.flat1 - s.flat0) * v;
            yaw_ = yaw0_ + std::remainder(s.yaw - yaw0_, 2 * kPi) * v, wantYaw_ = yaw_;
            at_ = {pelvis_.x, (pelvis_.y > .12f ? pelvis_.y : 0) * seat_, pelvis_.z};
            const Spot* k = spot(where_);
            doing_ = flat_ > .3f ? "sleep" : seat_ > .5f && k && k->what != "sleep" ? k->what : seat_ > .5f ? "sit" : "stand";
            if (part_ >= 1) {
                if (s.seat1 <= 0) at_ = footAt_, seat_ = flat_ = 0, doing_ = "stand";
                steps2_.pop_front(), stage_.clear(), part_ = 0;
                if (steps2_.empty() && seat_ > 0) until_ = std::max(until_, n.at + 6);
            }
            return;
        }
        if (seat_ > 0) {  // there it is
            const Spot* k = spot(where_);
            doing_ = flat_ > .5f ? "sleep" : k && k->what != "sleep" ? k->what : "sit";
            if (!sat_) return rise();
        } else if (sat_) {  // its back to the seat first
            const Spot* k = spot(where_);
            wantYaw_ = k && k->what == "sleep" && seatAt_.y > .12f ? std::atan2(footAt_.x - seatAt_.x, footAt_.z - seatAt_.z) : k ? k->turn : yaw_;
            doing_ = "stand";
            if (std::fabs(std::remainder(wantYaw_ - yaw_, 2 * kPi)) < .06f) return sit(n.at);
        }
    }
    // Up and down from where it sits.
    const float goal = sat_ ? 1 : 0, was = seat_;
    if (leg_ <= 0 && (way_.empty() || seat_ > 0)) seat_ = std::clamp(seat_ + (goal > seat_ ? dt : -dt) / kSeat, 0.f, 1.f);
    if (leg_ > 0 && (seat_ > 0 || sat_)) {
    } else if (seat_ > 0 || was > 0) {
        const float v = seat_ * seat_ * (3 - 2 * seat_), hop = std::sin(v * kPi) * .10f;
        at_ = footAt_ + (seatAt_ - footAt_) * v;
        at_.y += hop;
        if (seat_ <= 0) at_ = footAt_;
        const Spot* s = spot(where_);
        doing_ = sat_ && s && seat_ > .45f ? s->what : "stand";
    } else if (!n.still || n.attends) {
        walk(dt, n.at);
    }
    if (way_.empty() && seat_ <= 0 && !(leg_ > 0 && sat_)) {
        speed_ = std::max(0.f, speed_ - dt * 3);
        const Spot* s = spot(where_);
        doing_ = s ? s->what : "stand";
        if (attends_ && (!s || s->what != "sit")) wantYaw_ = 0;
    }
    if (attends_ && leg_ <= 0 && seat_ >= 1 && doing_ == "sit") wantYaw_ = yaw_ + std::remainder(0 - yaw_, 2 * kPi) * .35f;
    // Its hand to what it was sent to: there and back.
    if (uses_ && way_.empty() && seat_ <= 0) {
        const float dx = touchAt_.x - at_.x, dz = touchAt_.z - at_.z;
        if (dx * dx + dz * dz > .0025f) wantYaw_ = std::atan2(dx, dz);
        const bool there = std::fabs(std::remainder(wantYaw_ - yaw_, 2 * kPi)) < .25f;
        doing_ = "stand";
        if (there && !given_) touch_ = std::min(1.f, touch_ + dt / .55f);
        if (touch_ >= 1 && !given_) given_ = took_ = true;
        if (given_ && (touch_ = std::max(0.f, touch_ - dt / .6f)) <= 0) uses_ = false, wantYaw_ = 0, until_ = n.at + 2.5;
    } else touch_ = std::max(0.f, touch_ - dt / .4f);
    if (leg_ <= 0 || seat_ <= 0) yaw_ = turnTo(yaw_, wantYaw_, dt * (leg_ > 0 ? speed_ > .1f ? 3.6f : 2.1f : speed_ > .1f ? 4.2f : 3.2f));
    if (leg_ > 0 && speed_ < .08f && seat_ <= 0) turned_ += std::remainder(yaw_ - before, 2 * kPi);
    if (attends_ || n.still || !way_.empty() || uses_ || (seat_ > 0 && seat_ < 1) || (leg_ > 0 && sat_ && seat_ <= 0)) return;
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
