// MuseNX2 — SPDX-License-Identifier: MIT
#include "model/animator.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "core/log.h"
#include "core/zip.h"
#include "ozz/animation/offline/additive_animation_builder.h"
#include "ozz/animation/offline/animation_builder.h"
#include "ozz/animation/offline/animation_optimizer.h"
#include "ozz/animation/offline/raw_animation.h"
#include "ozz/animation/offline/raw_skeleton.h"
#include "ozz/animation/offline/skeleton_builder.h"
#include "ozz/animation/runtime/animation.h"
#include "ozz/animation/runtime/blending_job.h"
#include "ozz/animation/runtime/ik_two_bone_job.h"
#include "ozz/animation/runtime/sampling_job.h"
#include "ozz/animation/runtime/skeleton.h"
#include "ozz/base/maths/simd_math.h"
#include "ozz/base/maths/simd_quaternion.h"
#include "ozz/base/maths/soa_transform.h"

namespace mnx::model {
namespace {
constexpr float kRate = 30;  // samples a second, before what is not needed is taken away
constexpr size_t kMostMoves = 160;
namespace oa = ozz::animation;
namespace om = ozz::math;

Mat4 turnOnly(const Mat4& m) {
    Mat4 r;
    const Vec3 x = unit(Vec3{m.m[0], m.m[1], m.m[2]}), y = unit(Vec3{m.m[4], m.m[5], m.m[6]}), z = unit(Vec3{m.m[8], m.m[9], m.m[10]});
    const float v[16] = {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1};
    std::copy(v, v + 16, r.m);
    return r;
}
// A point of the model's space, seen from a node.
Vec3 within(const Mat4& m, Vec3 p) {
    const Vec3 x{m.m[0], m.m[1], m.m[2]}, y{m.m[4], m.m[5], m.m[6]}, z{m.m[8], m.m[9], m.m[10]}, d = p - Vec3{m.m[12], m.m[13], m.m[14]};
    return {dot(d, x) / std::max(1e-12f, dot(x, x)), dot(d, y) / std::max(1e-12f, dot(y, y)), dot(d, z) / std::max(1e-12f, dot(z, z))};
}
bool endsWith(const std::string& s, const char* e) {
    const std::string x = e;
    return s.size() > x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}
}  // namespace

std::shared_ptr<const Motions> Motions::load(const std::string& library, const std::string& mine) {
    auto out = std::make_shared<Motions>();
    auto take = [&](const std::string& path, const std::string& file, bool own) {
        auto s = std::make_unique<Source>();
        std::string error;
        if (!loadGlb(path, s->model, error, true)) return void((out->refused.push_back(file + ": " + error), logf("movements %s: %s", file.c_str(), error.c_str())));
        s->human = humanoidOf(s->model);
        if (!s->human.good()) {
            out->refused.push_back(file + ": it needs " + s->human.missing), logf("movements %s: it needs %s", file.c_str(), s->human.missing.c_str());
            return;
        }
        s->file = own ? file : "", s->mine = own;
        out->all.push_back(std::move(s));
    };
    take(library, "library", false);
    for (const std::string& f : listFolder(mine, false))
        if (out->all.size() < 24 && (endsWith(f, ".vrma") || endsWith(f, ".glb"))) take(mine + "/" + f, f, true);
    return out;
}

struct Animator::Inside {
    struct Kept {
        ozz::unique_ptr<oa::Animation> animation;
    };
    struct Playing {
        int move;
        float ratio, weight;
        Part part;
        bool over, added;
    };
    struct Slot {
        oa::SamplingJob::Context context;
        ozz::vector<om::SoaTransform> locals;
    };
    const Model* model = nullptr;
    ozz::unique_ptr<oa::Skeleton> skeleton;
    std::vector<int> node;                       // of each joint of ozz's
    std::vector<Move> moves;
    std::vector<Kept> kept;
    std::vector<Playing> now;
    std::map<int, std::unique_ptr<Slot>> slots;  // one for each movement that plays: it remembers where it was
    ozz::vector<om::SoaTransform> out;
    std::array<ozz::vector<om::SimdFloat4>, 4> masks;  // of each Part
    ozz::vector<om::SimdFloat4> whole;           // what the parts leave to the whole
    int last = 0;
};
Animator::Animator() : in_(std::make_unique<Inside>()) {}
Animator::~Animator() = default;
const std::vector<Animator::Move>& Animator::moves() const { return in_->moves; }
int Animator::playing() const { return in_->last; }

int Animator::find(const std::string& name) const {
    for (const int turn : {0, 1, 2})
        for (size_t i = 0; i < in_->moves.size(); i++) {
            const Move& m = in_->moves[i];
            const int kind = m.from.empty() ? 1 : m.from == "model" ? 2 : 0;
            if (kind == turn && m.name == name) return int(i);
        }
    return -1;
}

std::unique_ptr<Animator> Animator::make(const Model& m, const Humanoid& h, const Motions* motions, std::string& why) {
    if (!h.good()) return why = "it needs " + h.missing, nullptr;
    std::unique_ptr<Animator> a(new Animator);
    Inside& in = *a->in_;
    in.model = &m;
    // Its skeleton: every node, so that nothing is lost of what hangs from it.
    oa::offline::RawSkeleton raw;
    struct Up {
        static void add(const Model& m, int i, oa::offline::RawSkeleton::Joint::Children& to) {
            const Node& n = m.nodes[size_t(i)];
            to.emplace_back();
            auto& j = to.back();
            j.name = std::to_string(i).c_str();
            j.transform.translation = om::Float3(n.move.x, n.move.y, n.move.z), j.transform.rotation = om::Quaternion(n.turn.x, n.turn.y, n.turn.z, n.turn.w), j.transform.scale = om::Float3(n.scale.x, n.scale.y, n.scale.z);
            for (int c : n.children) add(m, c, j.children);
        }
    };
    for (size_t i = 0; i < m.nodes.size(); i++)
        if (m.nodes[i].parent < 0) Up::add(m, int(i), raw.roots);
    in.skeleton = oa::offline::SkeletonBuilder()(raw);
    if (!in.skeleton) return why = "its skeleton cannot be made", nullptr;
    std::vector<int> jointOf(m.nodes.size(), 0);
    for (const char* name : in.skeleton->joint_names()) jointOf[size_t(std::atoi(name))] = int(in.node.size()), in.node.push_back(std::atoi(name));
    const size_t joints = in.node.size(), soa = size_t(in.skeleton->num_soa_joints());
    // Which part of the body each joint is of.
    const auto share = [&](int bone, Part p) -> float {
        if (p == Part::All) return 1;
        if (bone < 0) return 0;
        const int k = bone >= right(kShoulder) ? bone - kRight : bone;
        const bool arm = k >= kShoulder && k != kUpperLeg && k != kLowerLeg && k != kFoot && k != kToes;
        if (p == Part::Head) return k == kHead ? 1 : k == kNeck ? .8f : 0;
        if (p == Part::Arms) return arm ? 1 : k == kUpperChest ? .3f : 0;
        return arm || k == kHead || k == kNeck || k == kUpperChest ? 1 : k == kChest ? .8f : k == kSpine ? .4f : 0;
    };
    for (size_t p = 0; p < in.masks.size(); p++) {
        std::vector<float> w(soa * 4, 0);
        for (size_t j = 0; j < joints; j++) w[j] = share(h.bone[size_t(in.node[j])], Part(p));
        for (size_t s = 0; s < soa; s++) in.masks[p].push_back(om::simd_float4::LoadPtrU(&w[s * 4]));
    }
    in.out.resize(soa), in.whole.resize(soa);

    auto keep = [&](oa::offline::RawAnimation& r, Move move) {
        if (in.moves.size() >= kMostMoves) return;
        oa::offline::RawAnimation less;
        oa::offline::AnimationOptimizer fewer;
        fewer.setting.tolerance = .0008f * h.leg, fewer.setting.distance = h.leg * .35f;
        ozz::unique_ptr<oa::Animation> made;
        if (move.added) {
            std::vector<om::Transform> still;  // what it is added to: the T pose, which is its first picture
            for (const auto& t : r.tracks) still.push_back({t.translations[0].value, t.rotations[0].value, t.scales[0].value});
            if (!oa::offline::AdditiveAnimationBuilder()(r, ozz::span<const om::Transform>(still.data(), still.size()), &less)) return;
            made = oa::offline::AnimationBuilder()(less);
        } else if (fewer(r, *in.skeleton, &less)) made = oa::offline::AnimationBuilder()(less);
        if (!made) return void(logf("movement %s: it cannot be kept", move.name.c_str()));
        in.kept.push_back({std::move(made)}), in.moves.push_back(std::move(move));
    };
    auto begin = [&](oa::offline::RawAnimation& r, float seconds) {
        r.duration = std::max(.034f, seconds), r.tracks.resize(joints);
        for (size_t j = 0; j < joints; j++) {
            const Node& n = m.nodes[size_t(in.node[j])];
            r.tracks[j].translations.push_back({0, om::Float3(n.move.x, n.move.y, n.move.z)}), r.tracks[j].rotations.push_back({0, om::Quaternion(n.turn.x, n.turn.y, n.turn.z, n.turn.w)}), r.tracks[j].scales.push_back({0, om::Float3(n.scale.x, n.scale.y, n.scale.z)});
        }
    };

    Pose still(m);
    // Those of others: what each bone turns from the T pose, seen from the front, is the same for both bodies.
    if (motions)
        for (const auto& s : motions->all) {
            const Humanoid& g = s->human;
            Pose from(s->model);
            const std::string stem = s->file.substr(0, s->file.find_last_of('.'));
            for (size_t c = 0; c < s->model.clips.size(); c++) {
                const Clip& clip = s->model.clips[c];
                if (clip.seconds > 180) continue;
                oa::offline::RawAnimation r;
                begin(r, clip.seconds);
                const int n = std::max(1, int(std::ceil(r.duration * kRate)));
                std::vector<Quat> world(m.nodes.size());
                for (int f = 0; f <= n; f++) {
                    const float t = r.duration * float(f) / float(n);
                    from.rest(), from.play(int(c), std::min(double(t), double(clip.seconds) * .999999), 1, false), from.settle();
                    std::array<Quat, kBones> way;
                    for (int b = 0; b < kBones; b++) {
                        if (g.has(b)) way[size_t(b)] = unit(back(g.front) * facing(from, g.node[size_t(b)]) * back(g.rest[size_t(b)]) * g.front);
                        else way[size_t(b)] = boneParent(b) >= 0 ? way[size_t(boneParent(b))] : Quat{};
                    }
                    for (int i : m.order) {
                        const int up = m.nodes[size_t(i)].parent, b = h.bone[size_t(i)];
                        const Quat above = up >= 0 ? world[size_t(up)] : Quat{};
                        if (b < 0 || h.node[size_t(b)] != i) {
                            world[size_t(i)] = unit(above * m.nodes[size_t(i)].turn);
                            continue;
                        }
                        world[size_t(i)] = unit(h.front * way[size_t(b)] * back(h.front) * h.rest[size_t(b)]);
                        const Quat own = unit(back(above) * world[size_t(i)]);
                        auto& keys = r.tracks[size_t(jointOf[size_t(i)])];
                        if (!f) keys.rotations[0].value = om::Quaternion(own.x, own.y, own.z, own.w);
                        else keys.rotations.push_back({t, om::Quaternion(own.x, own.y, own.z, own.w)});
                        if (b != kHips) continue;
                        const Vec3 went = back(g.front) * (place(from, g, kHips) - g.at[kHips]) * (1 / g.leg), to = h.at[kHips] + h.front * went * h.leg;
                        const Vec3 at = up >= 0 ? within(still.world(up), to) : to;
                        if (!f) keys.translations[0].value = om::Float3(at.x, at.y, at.z);
                        else keys.translations.push_back({t, om::Float3(at.x, at.y, at.z)});
                    }
                }
                keep(r, {!s->mine ? clip.name : clip.name.empty() || s->model.clips.size() == 1 ? stem : stem + ": " + clip.name, s->file, r.duration, clip.stride, clip.loop, clip.added});
            }
        }
    // The model's own, as they are.
    for (size_t c = 0; c < m.clips.size(); c++) {
        const Clip& clip = m.clips[c];
        if (clip.seconds > 180) continue;
        oa::offline::RawAnimation r;
        begin(r, clip.seconds);
        std::vector<uint8_t> moved(m.nodes.size(), 0);
        for (const Channel& k : clip.channels) moved[size_t(k.node)] = uint8_t(moved[size_t(k.node)] | (k.what == Channel::What::Move ? 1 : k.what == Channel::What::Turn ? 2 : k.what == Channel::What::Scale ? 4 : 0));
        const int n = std::max(1, int(std::ceil(r.duration * kRate)));
        for (int f = 0; f <= n; f++) {
            const float t = r.duration * float(f) / float(n);
            still.rest(), still.play(int(c), std::min(double(t), double(clip.seconds) * .999999), 1, false);
            for (size_t i = 0; i < m.nodes.size(); i++) {
                if (!moved[i]) continue;
                auto& keys = r.tracks[size_t(jointOf[i])];
                const Pose::Local& l = still.local(int(i));
                if (!f) keys.translations.clear(), keys.rotations.clear(), keys.scales.clear();
                if (!f || moved[i] & 1) keys.translations.push_back({t, om::Float3(l.move.x, l.move.y, l.move.z)});
                if (!f || moved[i] & 2) keys.rotations.push_back({t, om::Quaternion(l.turn.x, l.turn.y, l.turn.z, l.turn.w)});
                if (!f || moved[i] & 4) keys.scales.push_back({t, om::Float3(l.scale.x, l.scale.y, l.scale.z)});
            }
        }
        keep(r, {clip.name, "model", r.duration, 0, clip.loop, false});
    }
    if (in.moves.empty()) return why = "there are no movements for it", nullptr;
    return a;
}

size_t Animator::bytes() const {
    size_t n = 0;
    for (const auto& k : in_->kept) n += k.animation->size();
    return n;
}

void Animator::begin() { in_->now.clear(); }
void Animator::play(int move, double at, float weight) {
    if (move < 0 || move >= int(in_->moves.size()) || weight <= .001f) return;
    const Move& m = in_->moves[size_t(move)];
    const double t = std::max(0., at) / double(m.seconds);
    in_->now.push_back({move, float(m.loop ? t - std::floor(t) : std::min(1., t)), weight, Part::All, false, m.added});
}
void Animator::over(int move, double at, float weight, Part part) {
    const size_t n = in_->now.size();
    play(move, at, std::min(1.f, weight));
    if (in_->now.size() > n) in_->now.back().part = part, in_->now.back().over = true;
}
void Animator::add(int move, double at, float weight) {
    const size_t n = in_->now.size();
    play(move, at, weight);
    if (in_->now.size() > n) in_->now.back().added = true;
}

void Animator::blend(Pose& pose) {
    Inside& in = *in_;
    // Nobody remembers for ever where a movement was.
    for (auto i = in.slots.begin(); i != in.slots.end();)
        if (std::none_of(in.now.begin(), in.now.end(), [&](const Inside::Playing& p) { return p.move == i->first; })) i = in.slots.erase(i);
        else ++i;
    ozz::vector<oa::BlendingJob::Layer> layers, added;
    in.last = 0;
    // The whole leaves to each part what is over it.
    const om::SimdFloat4 one = om::simd_float4::one(), zero = om::simd_float4::zero();
    for (auto& w : in.whole) w = one;
    float base = 0;
    for (const auto& p : in.now) {
        if (p.over && !p.added)
            for (size_t s = 0; s < in.whole.size(); s++) in.whole[s] = om::Max(zero, in.whole[s] * (one - in.masks[size_t(p.part)][s] * om::simd_float4::Load1(p.weight)));
        else if (!p.added) base += p.weight;
    }
    for (const auto& p : in.now) {
        auto& slot = in.slots[p.move];
        if (!slot) {
            slot = std::make_unique<Inside::Slot>();
            slot->context.Resize(int(in.node.size())), slot->locals.resize(in.out.size());
        }
        oa::SamplingJob read;
        read.animation = in.kept[size_t(p.move)].animation.get(), read.context = &slot->context, read.ratio = p.ratio, read.output = ozz::make_span(slot->locals);
        if (!read.Run()) continue;
        in.last++;
        oa::BlendingJob::Layer l;
        l.transform = ozz::make_span(slot->locals);
        l.weight = p.added || p.over ? p.weight : p.weight / std::max(1e-6f, base);
        l.joint_weights = p.over ? ozz::make_span(in.masks[size_t(p.part)]) : p.added ? ozz::span<const om::SimdFloat4>() : ozz::make_span(in.whole);
        (p.added ? added : layers).push_back(l);
    }
    oa::BlendingJob mix;
    mix.threshold = .02f, mix.layers = ozz::make_span(layers), mix.additive_layers = ozz::make_span(added), mix.rest_pose = in.skeleton->joint_rest_poses(), mix.output = ozz::make_span(in.out);
    if (!mix.Run()) return;
    for (size_t s = 0; s < in.out.size(); s++) {
        om::SimdFloat4 t[4], q[4], k[4];
        om::Transpose3x4(&in.out[s].translation.x, t), om::Transpose4x4(&in.out[s].rotation.x, q), om::Transpose3x4(&in.out[s].scale.x, k);
        for (size_t c = 0; c < 4 && s * 4 + c < in.node.size(); c++) {
            float a[4], b[4], d[4];
            om::StorePtrU(t[c], a), om::StorePtrU(q[c], b), om::StorePtrU(k[c], d);
            pose.local(in.node[s * 4 + c]) = {{a[0], a[1], a[2]}, {d[0], d[1], d[2]}, unit(Quat{b[0], b[1], b[2], b[3]})};
        }
    }
    pose.settle();
}

// ---- Over a pose -------------------------------------------------------------------------------------------------------------
Quat facing(const Pose& p, int node) {
    const Mat4 m = turnOnly(p.world(node));
    return quatOf({m.m[0], m.m[1], m.m[2]}, {m.m[4], m.m[5], m.m[6]}, {m.m[8], m.m[9], m.m[10]});
}
void turnBone(Pose& p, const Humanoid& h, int bone, Quat by) {
    if (!h.has(bone)) return;
    const int n = h.node[size_t(bone)];
    const Quat own = facing(p, n), local = p.local(n).turn, above = unit(own * back(local));  // the turn of what it hangs from
    p.local(n).turn = unit(back(above) * (h.front * by * back(h.front)) * own);
    p.settle();
}
void shiftHips(Pose& p, const Humanoid& h, Vec3 by) {
    const int n = h.node[kHips];
    const Vec3 to = place(p, h, kHips) + by;
    // What it hangs from does not move: its matrix is found from the node's own.
    Pose::Local& l = p.local(n);
    const Mat4& m = p.world(n);
    const Quat above = unit(facing(p, n) * back(l.turn));
    const float k = std::sqrt(m.m[0] * m.m[0] + m.m[1] * m.m[1] + m.m[2] * m.m[2]) / std::max(1e-9f, std::fabs(l.scale.x));
    l.move = l.move + back(above) * (to - place(p, h, kHips)) * (1 / std::max(1e-9f, k));
    p.settle();
}
bool reach(Pose& p, const Humanoid& h, int side, bool leg, Vec3 to, Vec3 pole, float weight) {
    const int a = h.node[size_t(sided(leg ? kUpperLeg : kUpperArm, side))], b = h.node[size_t(sided(leg ? kLowerLeg : kLowerArm, side))], c = h.node[size_t(sided(leg ? kFoot : kHand, side))];
    if (a < 0 || b < 0 || c < 0 || weight <= 0) return false;
    auto matrix = [&](int n) {
        const float* m = p.world(n).m;
        om::Float4x4 o;
        for (int k = 0; k < 4; k++) o.cols[k] = om::simd_float4::LoadPtrU(m + k * 4);
        return o;
    };
    const om::Float4x4 s = matrix(a), m = matrix(b), e = matrix(c);
    oa::IKTwoBoneJob job;
    // The way that opens the knee or the elbow, seen from its own joint, by how it is in the T pose.
    const int mid = sided(leg ? kLowerLeg : kLowerArm, side);
    const Vec3 hinge = back(h.rest[size_t(mid)]) * (h.front * (leg ? Vec3{-1, 0, 0} : Vec3{0, side ? -1.f : 1.f, 0}));
    job.target = om::simd_float4::Load(to.x, to.y, to.z, 0), job.pole_vector = om::simd_float4::Load(pole.x, pole.y, pole.z, 0), job.mid_axis = om::simd_float4::Load(hinge.x, hinge.y, hinge.z, 0);
    job.weight = std::min(1.f, weight), job.soften = .97f, job.start_joint = &s, job.mid_joint = &m, job.end_joint = &e;
    om::SimdQuaternion first, second;
    bool there = false;
    job.start_joint_correction = &first, job.mid_joint_correction = &second, job.reached = &there;
    if (!job.Run()) return false;
    for (const auto& [n, q] : {std::pair<int, om::SimdQuaternion*>{a, &first}, {b, &second}}) {
        float v[4];
        om::StorePtrU(q->xyzw, v);
        if (std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) && std::isfinite(v[3])) p.local(n).turn = unit(p.local(n).turn * Quat{v[0], v[1], v[2], v[3]});
    }
    p.settle();
    return there;
}
}  // namespace mnx::model
