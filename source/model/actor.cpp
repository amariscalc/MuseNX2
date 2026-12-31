// MuseNX2 — SPDX-License-Identifier: MIT
#include "model/actor.h"

#include <algorithm>
#include <cmath>

namespace mnx::model {
namespace {
constexpr float kPi = 3.14159265f;
float smooth(float w) { return w * w * (3 - 2 * w); }
float ramp(float a, float b, float v) { return smooth(std::clamp((v - a) / (b - a), 0.f, 1.f)); }
void near(float& v, float goal, float speed, float dt) { v += (goal - v) * (1 - std::exp(-dt * speed)); }
bool oneOf(const std::string& s, std::initializer_list<const char*> all) {
    return std::any_of(all.begin(), all.end(), [&](const char* a) { return s == a; });
}
// Turns a node to a way in the model's space, whatever it hangs from.
void face(Pose& p, int node, Quat way) {
    const Quat own = facing(p, node), above = unit(own * back(p.local(node).turn));
    p.local(node).turn = unit(back(above) * way);
    p.settle();
}
}  // namespace

std::unique_ptr<Actor> Actor::make(const Model& model, const std::map<std::string, std::string>& bones, const Motions* motions, std::string& why) {
    std::unique_ptr<Actor> a(new Actor);
    a->model_ = &model;
    a->human_ = humanoidOf(model, bones);
    a->animator_ = Animator::make(model, a->human_, motions, why);
    if (!a->animator_) return nullptr;
    a->eyes_ = model.node("eyes");
    for (const auto& [name, k] : {std::pair<const char*, int>{"leftEye", 0}, {"rightEye", 1}})
        if (const auto i = model.human.find(name); i != model.human.end()) a->eye_[k] = i->second;
    return a;
}

int Actor::clip(const std::string& name, const Now& n) const {
    if (n.clips)
        if (const auto i = n.clips->find(name); i != n.clips->end() && i->second != "-")
            if (const int c = animator_->find(i->second); c >= 0) return c;
    return animator_->find(name);
}

Mat4 Actor::matrix(const Now& n) const {
    const Quat q = turn({0, 1, 0}, n.yaw) * back(human_.front);
    const Vec3 middle{human_.at[kHips].x, human_.floor, human_.at[kHips].z};
    return compose(n.root - q * middle * n.scale, q, {n.scale, n.scale, n.scale});
}
Vec3 Actor::toRoom(const Now& n, Vec3 p) const { return matrix(n).point(p); }
Vec3 Actor::toModel(const Now& n, Vec3 p) const {
    const Vec3 middle{human_.at[kHips].x, human_.floor, human_.at[kHips].z};
    return middle + human_.front * (turn({0, 1, 0}, -n.yaw) * (p - n.root)) * (1 / std::max(1e-6f, n.scale));
}

// What the whole body does now.
std::string Actor::wanted(const Now& n, bool& byWalk, bool& byTurn) {
    if (!n.stage.empty()) return n.stage;
    if (n.doing == "walk") {
        byWalk = true;
        return n.speed > 2.3f * human_.leg * n.scale ? "run" : "walk";
    }
    if (n.inside && std::fabs(turnRate_) > .5f && n.seated < .01f) return byTurn = true, turnRate_ > 0 ? "turn_left" : "turn_right";
    if (n.doing == "sit") return n.flat < .5f && n.pelvis.y < n.root.y + .12f ? "floor_sit" : n.speaking || n.mood == "speaking" ? "sit_talk" : n.asleep ? "sit_sleep" : "sit";
    if (n.doing == "sleep") return "sleep";
    const bool talks = n.speaking || oneOf(n.mood, {"speaking", "listening", "thinking", "wave", "happy", "surprised", "sad", "point"});
    if (!talks) {
        if (n.doing == "work") return "type";
        if (oneOf(n.doing, {"read", "play", "look", "dance", "use"})) return n.doing;
    }
    if (n.asleep) return "sleeping";
    if (n.speaking && !oneOf(n.mood, {"wave", "happy", "surprised", "sad", "point"})) return "speaking";
    return n.mood.empty() || n.mood == "connecting" ? "idle" : n.mood;
}

void Actor::update(float dt, const Now& n, Pose& pose) {
    dt = std::clamp(dt, 0.f, .25f);
    contacts_.clear();
    if (shows_) {  // the studio's
        animator_->begin();
        if (show_.first >= 0) {
            const Animator::Move& a = animator_->moves()[size_t(show_.first)];
            if (a.added) animator_->play(animator_->find("idle"), 0, 1), animator_->add(show_.first, show_.at, 1);
            else animator_->play(show_.first, show_.at, 1 - show_.mix);
            // The second goes at the pace of the first, so that their steps fall together.
            if (show_.second >= 0 && show_.mix > 0) animator_->play(show_.second, show_.at / double(a.seconds) * double(animator_->moves()[size_t(show_.second)].seconds), show_.mix);
        }
        if (show_.fixes) animator_->add(animator_->find("breathe"), n.at, 1);
        animator_->blend(pose);
        playing_ = show_.first >= 0 ? animator_->moves()[size_t(show_.first)].name : "", overName_.clear();
        for (int s = 0; s < 2; s++) {
            const Vec3 at = place(pose, human_, sided(kFoot, s));
            contacts_.push_back({at, at.y < human_.at[size_t(sided(kFoot, s))].y + .05f * human_.leg ? 1.f : 0.f, sided(kFoot, s)});
        }
        known_ = false;
        return;
    }
    if (!known_) steps_ = n.steps, turned_ = n.turned, known_ = true, feet_[0] = feet_[1] = {};
    const float went = n.steps - steps_, round = n.turned - turned_;
    steps_ = n.steps, turned_ = n.turned;
    if (dt > 0) near(turnRate_, round / dt, 14, dt);

    // Something of its own now and then, when nothing is asked of it: never the same one twice.
    bool byWalk = false, byTurn = false;
    std::string want = wanted(n, byWalk, byTurn), over;
    auto random = [&] { return seed_ = seed_ * 1103515245u + 12345u, float(seed_ >> 16 & 0x7fff) / 32768; };
    if (want == "idle" || want == "sit") {
        if (n.at < whimEnd_) (want == "idle" ? want : over) = whim_;
        else if (n.at > nextWhim_) {
            const char* const some[] = {"look", "stretch", "thinking", "look"};
            std::string next = some[int(random() * 3.99f)];
            if (next == whim_) next = next == "look" ? "stretch" : "look";
            if (want == "sit" && next == "stretch") next = "look";
            whim_ = next;
            const int c = clip(whim_, n);
            whimEnd_ = c < 0 ? 0 : n.at + double(animator_->moves()[size_t(c)].seconds) * (animator_->moves()[size_t(c)].loop ? 1 : .96);
            nextWhim_ = whimEnd_ + (8 + 12 * double(random())) / std::max(.4f, n.energy);
        }
    } else whimEnd_ = -1, nextWhim_ = std::max(nextWhim_, n.at + 4);
    // What the conversation asks for goes over what the legs are doing.
    const bool moodIsWhole = want == n.mood || want == "speaking" || want == "sleeping" || want == "idle", lies = n.flat > .3f;
    if (!moodIsWhole && !lies) {
        if (oneOf(n.mood, {"wave", "happy", "surprised", "sad", "point", "thinking", "listening"})) over = n.mood;
        else if ((n.speaking || n.mood == "speaking") && want != "sit_talk") over = "speaking";
    }

    // One movement passes to the next one; those that go with the steps keep their pace between them.
    auto go = [&](std::vector<Track>& all, const std::string& name, Track::By by, float fade) {
        for (Track& t : all) t.here = false;
        int c = name.empty() ? -1 : clip(name, n);
        if (c < 0 && !name.empty() && &all == &whole_) c = std::max(0, clip("idle", n));
        if (c >= 0) {
            auto i = std::find_if(all.begin(), all.end(), [&](const Track& t) { return t.name == name && t.clip == c && (t.by != Track::By::Clock || animator_->moves()[size_t(c)].loop || t.weight > .5f); });
            if (i == all.end()) {
                if (all.size() > 5) all.erase(std::min_element(all.begin(), all.end(), [](const Track& a, const Track& b) { return a.weight < b.weight; }));
                all.push_back({name, c, n.at, by, all.empty() && &all == &whole_ ? 1.f : 0.f, 0, true}), i = all.end() - 1;
            }
            i->here = true;
        }
        for (Track& t : all) t.weight = std::clamp(t.weight + (t.here ? dt : -dt) / fade, 0.f, 1.f);
        all.erase(std::remove_if(all.begin(), all.end(), [](const Track& t) { return !t.here && t.weight <= 0; }), all.end());
    };
    const bool stage = !n.stage.empty();
    go(whole_, want, stage ? Track::By::Stage : byWalk ? Track::By::Steps : byTurn ? Track::By::Turn : Track::By::Clock, stage ? .16f : byWalk || byTurn ? .22f : playing_ == "walk" || playing_ == "run" ? .30f : .38f);
    go(upper_, over, Track::By::Clock, .30f);
    playing_ = want, overName_ = over;

    float far = 0, sum = 0;
    for (const Track& t : whole_)
        if (t.by == Track::By::Steps) {
            const float s = animator_->moves()[size_t(t.clip)].stride;
            far += t.weight * (s > 0 ? s : 1.5f), sum += t.weight;
        }
    if (sum > 0) stride_ += double(went) / std::max(.02, double(far / sum * human_.leg * n.scale));
    animator_->begin();
    for (Track& t : whole_) {
        const Animator::Move& m = animator_->moves()[size_t(t.clip)];
        if (t.by == Track::By::Stage && t.here) t.part = n.part;
        const double at = t.by == Track::By::Steps ? stride_ * double(m.seconds) : t.by == Track::By::Turn ? double(std::fabs(n.turned)) / double(kPi / 2) * double(m.seconds) : t.by == Track::By::Stage ? double(t.part * m.seconds) : (n.at - t.from) * (want == "idle" || n.asleep ? double(.75f + .25f * n.energy) : 1);
        animator_->play(t.clip, at, std::max(.002f, smooth(t.weight)));
    }
    for (const Track& t : upper_) {
        const bool talk = t.name == "speaking";
        animator_->over(t.clip, n.at - t.from, smooth(t.weight) * (talk ? .88f : .95f), t.name == "listening" || t.name == "look" ? Animator::Part::Head : Animator::Part::Upper);
    }
    animator_->add(animator_->find("breathe"), n.at * (n.asleep ? .72 : playing_ == "run" ? 1.9 : 1), n.asleep ? 1.7f : playing_ == "run" ? 1.4f : 1);
    animator_->blend(pose);

    const bool stands = n.seated < .5f && n.flat < .01f && !oneOf(want, {"floor_sit", "sleep", "floor_lie_down", "floor_get_up", "floor_sit_down", "floor_stand_up", "sit", "sit_talk", "sit_sleep"});
    if (n.inside) feet(dt, n, pose, stands);
    if (!lies) gaze(dt, n, pose);
    hands(n, pose);
}

// ---- What it stands on, and what it sits on ----------------------------------------------------------------------------------
void Actor::feet(float dt, const Now& n, Pose& p, bool stands) {
    const float leg = human_.leg;
    Vec3 own[2];
    Quat way[2];
    for (int s = 0; s < 2; s++) own[s] = place(p, human_, sided(kFoot, s)), way[s] = facing(p, human_.node[size_t(sided(kFoot, s))]);
    if (n.seated > 0) {  // the pelvis goes to its place, whatever the size of the seat and of who sits
        const float high = human_.seat * (1 - n.flat) + human_.back * n.flat;
        const Vec3 to = toModel(n, n.pelvis) + Vec3{0, high, 0}, from = place(p, human_, kHips);
        shiftHips(p, human_, (to - from) * smooth(n.seated));
        contacts_.push_back({place(p, human_, kHips) - Vec3{0, high, 0}, n.seated, kHips});
        if (n.flat > 0) {  // a head as big as this one needs a pillow under it: the back rises until it lies on the bed, and not in it
            const Vec3 hips = place(p, human_, kHips), head = place(p, human_, kHead) + facing(p, human_.node[kHead]) * back(human_.rest[kHead]) * human_.headAt;
            const float low = toModel(n, n.pelvis).y + human_.headRadius * .92f - head.y, long_ = std::hypot(head.x - hips.x, head.z - hips.z);
            if (low > 0 && long_ > .01f) {
                const Vec3 out = back(human_.front) * Vec3{(head.x - hips.x) / long_, 0, (head.z - hips.z) / long_};
                turnBone(p, human_, kSpine, turn(cross(out, {0, 1, 0}), std::min(.7f, std::atan2(low, long_)) * n.flat));
            }
        }
    }
    slid_ = 0;
    for (int s = 0; s < 2; s++) {
        Foot& f = feet_[s];
        const int foot = sided(kFoot, s), node = human_.node[size_t(foot)];
        const float ankle = human_.at[size_t(foot)].y;  // over the floor, when it is flat on it
        const float rise = own[s].y - ankle;
        // On the floor it stays where it stepped until it leaves it, whatever the body does over it.
        const Vec3 room = toRoom(n, own[s]);
        const float goes = dt > 1e-5f ? std::hypot(room.x - f.was.x, room.z - f.was.z) / dt : 0;  // one that is still going forward has not stepped yet
        f.was = room;
        // Where it sits as well, if the floor is not too far for its leg: then they hang.
        const float reaches = human_.leg - ankle + human_.floor;
        const Vec3 hip = place(p, human_, sided(kUpperLeg, s)), after = place(p, human_, foot);
        const bool sits = n.seated > 0 && n.flat < .01f && n.pelvis.y > n.root.y + .12f;
        const Vec3 kept = f.held ? toModel(n, f.at) : after, down{kept.x, ankle, kept.z};
        const bool rests = sits && dot(down - hip, down - hip) < std::pow(reaches * .985f, 2.f) && (f.held || after.y - ankle < .06f * leg);
        const bool on = rests || (stands && !sits && rise < .045f * leg && (f.held || goes < .45f * leg * n.scale) && (n.speed < 2.3f * leg * n.scale || rise < .02f * leg));
        if (on && !f.held && f.weight < (f.steps ? .001f : .35f)) f.held = true, f.at = toRoom(n, sits ? Vec3{after.x, ankle, after.z} : own[s]);
        if (f.held) {
            const float off = std::hypot(room.x - f.at.x, room.z - f.at.z);
            if (!on || (!sits && off > .34f * leg * n.scale)) f.held = false;
            else if (!sits && n.speed < .06f && std::fabs(turnRate_) < .3f && off > .055f * leg * n.scale && feet_[1 - s].weight > .95f && !feet_[1 - s].steps && n.at > stepAt_) f.held = false, f.steps = true, stepAt_ = n.at + .42;  // it has stopped with its feet behind: it puts them under it, one and then the other
            else slid_ = std::max(slid_, off * (1 - f.weight));
        }
        f.weight = std::clamp(f.weight + (f.held ? dt / .05f : f.steps ? -dt / .26f : -dt / .11f), 0.f, 1.f);
        if (f.weight <= 0) f.steps = false;
        const Vec3 now = place(p, human_, foot);
        Vec3 to = now;
        float w = 0;
        const float k = smooth(f.weight), up = 1 - smooth(n.seated);
        if (stands || n.seated < 1) to = blend(now, Vec3{own[s].x, std::max(own[s].y, ankle), own[s].z}, up), w = 1;
        if (k > 0) {
            Vec3 held = toModel(n, f.at);
            held.y = sits ? ankle : std::max(own[s].y, ankle);
            to = blend(to, held, k), w = 1;
            if (f.steps) to.y += std::sin(k * kPi) * .07f * leg;
        }
        if (n.seated > 0 && n.flat < .5f) {
            // Where it sits, its feet are on the floor if they get to it, and hang if they do not.
            const float low = human_.floor + ankle - human_.floor;
            if (to.y < low) to.y = low, w = 1;
        }
        const Vec3 d = to - now;
        if (w > 0 && dot(d, d) > 1e-8f * leg * leg) {
            const Vec3 ahead = human_.front * Vec3{s ? -.10f : .10f, 0, 1}, knee = way[s] * back(human_.rest[size_t(foot)]) * human_.front * Vec3{0, 0, 1};
            reach(p, human_, s, true, to, unit(ahead + knee * .6f + Vec3{0, .15f, 0}), w);
            face(p, node, way[s]);
        }
        contacts_.push_back({place(p, human_, foot), f.held ? f.weight : 0, foot});
    }
}

// The head goes to who speaks, with the neck and a little of the back, and the eyes before all of them.
void Actor::gaze(float dt, const Now& n, Pose& p) {
    float yaw = n.gazeX * .55f, pitch = -n.gazeY * .32f, much = 1;
    const Quat head = unit(back(human_.front) * facing(p, human_.node[kHead]) * back(human_.rest[kHead]) * human_.front);
    const Vec3 way = head * Vec3{0, 0, 1};
    if (n.inside) {
        if (n.at > nextGlance_) seed_ = seed_ * 1103515245u + 12345u, glanceEnd_ = n.at + 1.6 + double(seed_ >> 16 & 1023) / 700, nextGlance_ = glanceEnd_ + 5 + double(seed_ >> 18 & 1023) / 90;
        const bool looks = (n.looks || n.at < glanceEnd_) && !n.asleep;
        const Vec3 to = unit(turn({0, 1, 0}, -n.yaw) * (n.eyes - toRoom(n, place(p, human_, kHead) + human_.front * human_.headAt)));
        const float ty = std::atan2(to.x, to.z), tp = std::asin(std::clamp(to.y, -1.f, 1.f));
        much = looks ? 1 - ramp(1.45f, 2.3f, std::fabs(ty)) : 0;
        yaw = std::remainder(ty - std::atan2(way.x, way.z), 2 * kPi) * much + yaw * (1 - much) * .5f, pitch = (tp - std::asin(std::clamp(way.y, -1.f, 1.f))) * much * .8f + pitch * (1 - much) * .5f;
    }
    if (n.asleep) yaw = pitch = 0;
    yaw = std::clamp(yaw, -1.15f, 1.15f), pitch = std::clamp(pitch, -.55f, .5f);
    near(yaw_, yaw, 4.5f, dt), near(pitch_, pitch, 4.5f, dt);
    for (const auto& [bone, k] : {std::pair<int, float>{human_.has(kUpperChest) ? kUpperChest : human_.has(kChest) ? kChest : kSpine, .14f}, {kNeck, human_.has(kNeck) ? .34f : 0.f}, {kHead, human_.has(kNeck) ? .52f : .86f}})
        if (k > 0 && std::fabs(yaw_) + std::fabs(pitch_) > .002f) turnBone(p, human_, bone, turn({0, 1, 0}, yaw_ * k) * turn({-1, 0, 0}, pitch_ * k));
    // The eyes get there first, and never stay quite still.
    const float t = float(std::fmod(n.at, 1000.)), jump = std::floor(t / .9f + std::sin(t * .37f));
    near(eyeX_, n.asleep ? 0 : std::clamp((yaw - yaw_) * 1.6f + .10f * std::sin(jump * 12.9898f), -1.f, 1.f), 26, dt), near(eyeY_, n.asleep ? 0 : std::clamp((pitch - pitch_) * 1.6f + .06f * std::sin(jump * 78.233f), -1.f, 1.f), 26, dt);
    if (eyes_ >= 0) p.move(eyes_, {eyeX_ * .010f, eyeY_ * .008f, 0});
    for (int e : eye_)
        if (e >= 0) {
            const Quat own = facing(p, e), up = unit(own * back(p.local(e).turn));
            p.local(e).turn = unit(back(up) * (human_.front * (turn({0, 1, 0}, eyeX_ * .30f) * turn({-1, 0, 0}, eyeY_ * .2f)) * back(human_.front)) * own);
        }
}

void Actor::hands(const Now& n, Pose& p) {
    const float leg = human_.leg;
    auto pole = [&](int s) { return human_.front * unit(Vec3{s ? -.7f : .7f, -.8f, -.45f}); };
    Vec3 at[2] = {place(p, human_, kHand), place(p, human_, right(kHand))};
    bool moved[2] = {false, false};
    // On a desk: both go up or down to it, and the fingers go on with what they do.
    const float on = n.desk > 0 && (playing_ == "type" || playing_ == "sit_type") && !whole_.empty() ? 1.f : 0.f;
    desk_ += (on - desk_) * .12f;
    if (desk_ > .01f && n.desk > 0) {
        const float want = toModel(n, {n.root.x, n.desk, n.root.z}).y + .10f * leg, off = (want - (at[0].y + at[1].y) / 2) * desk_;
        for (int s = 0; s < 2; s++) at[s].y += off, moved[s] = true, contacts_.push_back({at[s], desk_, sided(kHand, s)});
    }
    if (n.touching > 0) {  // the one that is nearer
        const Vec3 to = toModel(n, n.touch);
        const int s = dot(to - place(p, human_, kUpperArm), to - place(p, human_, kUpperArm)) < dot(to - place(p, human_, right(kUpperArm)), to - place(p, human_, right(kUpperArm))) ? 0 : 1;
        at[s] = blend(at[s], to, smooth(std::min(1.f, n.touching))), moved[s] = true, contacts_.push_back({to, n.touching, sided(kHand, s)});
    }
    // Neither goes into its own head nor its own body: these movements were made for somebody with another shape.
    const Vec3 head = place(p, human_, kHead) + facing(p, human_.node[kHead]) * back(human_.rest[kHead]) * human_.headAt, low = place(p, human_, kHips), high = place(p, human_, human_.has(kNeck) ? kNeck : kHead);
    for (int s = 0; s < 2; s++) {
        if (n.flat < .3f)
            if (const Vec3 d = at[s] - head; dot(d, d) < std::pow(human_.headRadius + .16f * leg, 2.f)) {
                const Vec3 ahead = human_.front * Vec3{0, -.25f, 1};
                at[s] = head + unit(d + ahead * (.35f * human_.headRadius)) * (human_.headRadius + .16f * leg), moved[s] = true;
            }
        const Vec3 axis = high - low;
        const float k = std::clamp(dot(at[s] - low, axis) / std::max(1e-9f, dot(axis, axis)), 0.f, 1.f), r = human_.trunk * 1.02f + .10f * leg;
        if (const Vec3 d = at[s] - (low + axis * k); dot(d, d) < r * r && dot(d, d) > 1e-9f) at[s] = low + axis * k + unit(d) * r, moved[s] = true;
        if (moved[s]) {
            const int node = human_.node[size_t(sided(kHand, s))];
            const Quat way = node >= 0 ? facing(p, node) : Quat{};
            reach(p, human_, s, false, at[s], pole(s), 1);
            if (node >= 0) face(p, node, way);
        }
    }
}
}  // namespace mnx::model
