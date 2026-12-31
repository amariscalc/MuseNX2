// MuseNX2 — SPDX-License-Identifier: MIT
#include "model/humanoid.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace mnx::model {
namespace {
const char* const kCentre[] = {"hips", "spine", "chest", "upperChest", "neck", "head"};
const char* const kLimb[] = {"Shoulder", "UpperArm", "LowerArm", "Hand", "UpperLeg", "LowerLeg", "Foot", "Toes", "ThumbMetacarpal", "ThumbProximal", "ThumbDistal", "IndexProximal", "IndexIntermediate", "IndexDistal", "MiddleProximal", "MiddleIntermediate", "MiddleDistal", "RingProximal", "RingIntermediate", "RingDistal", "LittleProximal", "LittleIntermediate", "LittleDistal"};
static_assert(std::size(kLimb) == size_t(kRight) && kShoulder == 6 && kBones == 6 + 2 * kRight, "the bones");

const std::array<std::string, kBones>& names() {
    static const std::array<std::string, kBones> all = [] {
        std::array<std::string, kBones> a;
        for (size_t i = 0; i < 6; i++) a[i] = kCentre[i];
        for (size_t i = 0; i < size_t(kRight); i++) a[6 + i] = std::string("left") + kLimb[i], a[6 + size_t(kRight) + i] = std::string("right") + kLimb[i];
        return a;
    }();
    return all;
}

// The words of a node's name, in small letters: "mixamorig:LeftForeArm" -> left fore arm.
std::vector<std::string> words(const std::string& name) {
    std::vector<std::string> out;
    std::string w;
    auto end = [&] {
        if (!w.empty()) out.push_back(w);
        w.clear();
    };
    const size_t colon = name.find_last_of(':');
    char before = 0;
    for (size_t i = colon == std::string::npos ? 0 : colon + 1; i < name.size(); i++) {
        const unsigned char c = uint8_t(name[i]);
        if (!std::isalnum(c)) end();
        else {
            if (before && ((std::isupper(c) && std::islower(uint8_t(before))) || (std::isdigit(c) != 0) != (std::isdigit(uint8_t(before)) != 0))) end();
            w += char(std::tolower(c));
        }
        before = std::isalnum(c) ? char(c) : 0;
    }
    return end(), out;
}
struct Name {
    int side = -1;       // 0 left, 1 right
    std::string what;    // the rest, in one piece
    bool other = false;  // one that helps others: of IK, of twist, an end
};
Name read(const std::string& name) {
    Name n;
    static const char* const helps[] = {"ik", "twist", "roll", "pole", "ctrl", "control", "target", "end", "helper", "mch", "org", "socket", "slot", "handslot", "nub"};
    for (const std::string& w : words(name)) {
        if (w == "l" || w == "left") n.side = 0;
        else if (w == "r" || w == "right") n.side = 1;
        else if (std::any_of(std::begin(helps), std::end(helps), [&](const char* h) { return w == h; })) n.other = true;
        else if (w != "def" && w != "j" && w != "bip" && w != "c" && w != "b" && w != "bone" && w != "jnt" && w != "joint" && w != "rig" && w != "mixamorig" && w != "sec" && !std::isdigit(uint8_t(w[0]))) n.what += w;
    }
    for (const auto& [word, s] : {std::pair<const char*, int>{"left", 0}, {"right", 1}})  // all in small letters: leftarm
        if (n.side < 0 && n.what.rfind(word, 0) == 0) n.side = s, n.what = n.what.substr(std::strlen(word));
    return n;
}
float part(std::vector<float>& v, float k) {
    if (v.empty()) return 0;
    const size_t i = std::min(v.size() - 1, size_t(float(v.size()) * k));
    std::nth_element(v.begin(), v.begin() + long(i), v.end());
    return v[i];
}
}  // namespace

const char* boneName(int b) { return b >= 0 && b < kBones ? names()[size_t(b)].c_str() : ""; }
int boneCalled(const std::string& name) {
    for (int i = 0; i < kBones; i++)
        if (names()[size_t(i)] == name) return i;
    return -1;
}
int boneParent(int b) {
    if (b <= 0) return -1;
    if (b < 6) return b - 1;
    const int side = b >= 6 + kRight, k = b - side * kRight;
    if (k == kShoulder) return kUpperChest;
    if (k == kUpperLeg) return kHips;
    if (k < kFingers) return b - 1;
    return (k - kFingers) % 3 ? b - 1 : sided(kHand, side);
}

Humanoid humanoidOf(const Model& m, const std::map<std::string, std::string>& mine) {
    Humanoid h;
    const size_t n = m.nodes.size();
    h.bone.assign(n, -1);
    if (m.skins.empty() && m.human.empty()) return h.missing = "skeleton", h;
    for (const auto& [name, node] : m.human)
        if (const int b = boneCalled(name); b >= 0) h.node[size_t(b)] = node;
    h.from = m.human.empty() ? "" : m.kind;
    if (m.human.empty()) {  // by their names
        std::vector<Name> all;
        for (const Node& k : m.nodes) all.push_back(read(k.name));
        auto find = [&](int side, std::initializer_list<const char*> ways) {
            for (const char* w : ways)
                for (int i : m.order)
                    if (!all[size_t(i)].other && all[size_t(i)].side == side && all[size_t(i)].what == w && m.nodes[size_t(i)].mesh < 0) return i;
            return -1;
        };
        h.node[kHips] = find(-1, {"hips", "hip", "pelvis"});
        h.node[kHead] = find(-1, {"head"});
        for (int s = 0; s < 2; s++) {
            auto put = [&](int b, int node) { h.node[size_t(sided(b, s))] = node; };
            const int thigh = find(s, {"upperleg", "upleg", "thigh", "legupper"}), arm = find(s, {"upperarm", "uparm", "armupper"});
            put(kShoulder, find(s, {"shoulder", "clavicle", "collar", "collarbone"}));
            put(kUpperArm, arm >= 0 ? arm : find(s, {"arm"})), put(kLowerArm, find(s, {"lowerarm", "forearm", "elbow", "armlower"})), put(kHand, find(s, {"hand", "wrist"}));
            put(kUpperLeg, thigh >= 0 ? thigh : find(s, {"leg", "hip"})), put(kLowerLeg, find(s, {"lowerleg", "shin", "calf", "knee", "leglower", thigh >= 0 ? "leg" : "knee"}));
            put(kFoot, find(s, {"foot", "ankle"})), put(kToes, find(s, {"toes", "toe", "toebase", "ball"}));
            const char* const fingers[5][2] = {{"thumb", "thumb"}, {"index", "findex"}, {"middle", "fmiddle"}, {"ring", "fring"}, {"little", "pinky"}};
            for (int f = 0; f < 5; f++) {  // the first three of each, as they hang from one another
                int k = 0;
                for (int i : m.order) {
                    const Name& w = all[size_t(i)];
                    if (k < 3 && !w.other && w.side == s && (w.what.find(fingers[f][0]) != std::string::npos || w.what.find(fingers[f][1]) != std::string::npos)) put(kFingers + f * 3 + k++, i);
                }
            }
        }
        // What is between the hips and the head, whatever its name: the back, and the neck.
        std::vector<int> chain;
        for (int i = h.node[kHead] < 0 ? -1 : m.nodes[size_t(h.node[kHead])].parent; i >= 0 && i != h.node[kHips]; i = m.nodes[size_t(i)].parent) chain.insert(chain.begin(), i);
        if (!chain.empty() && all[size_t(chain.back())].what.find("neck") != std::string::npos) {
            while (chain.size() > 1 && all[size_t(chain[chain.size() - 2])].what.find("neck") != std::string::npos) chain.pop_back();
            h.node[kNeck] = chain.back(), chain.pop_back();
        }
        if (!chain.empty()) h.node[kSpine] = chain[0];
        if (chain.size() > 1) h.node[kChest] = chain[chain.size() > 2 ? chain.size() / 2 : 1];
        if (chain.size() > 2) h.node[kUpperChest] = chain.back();
        h.from = "names";
    }
    for (const auto& [name, node] : mine)
        if (const int b = boneCalled(name); b >= 0) h.node[size_t(b)] = node == "-" ? -1 : m.node(node), h.from = "owner";
    for (int& i : h.node)
        if (i >= int(n)) i = -1;

    Pose pose(m);  // as it is in the file
    for (int b : {int(kHips), int(kSpine), int(kHead), int(kUpperArm), int(kLowerArm), int(kUpperLeg), int(kLowerLeg), int(kFoot), right(kUpperArm), right(kLowerArm), right(kUpperLeg), right(kLowerLeg), right(kFoot)})
        if (h.node[size_t(b)] < 0) h.missing += (h.missing.empty() ? "" : ", ") + std::string(boneName(b));
    for (int i : h.node) h.found += i >= 0;
    if (!h.missing.empty()) return h;
    auto at = [&](int b) { const Mat4& w = pose.world(h.node[size_t(b)]); return Vec3{w.m[12], w.m[13], w.m[14]}; };
    // One bone has to come from another, or nothing of what follows makes sense.
    for (int b = 1; b < kBones; b++) {
        if (h.node[size_t(b)] < 0) continue;
        int i = m.nodes[size_t(h.node[size_t(b)])].parent;
        int up = boneParent(b);
        while (up >= 0 && h.node[size_t(up)] < 0) up = boneParent(up);
        while (i >= 0 && i != h.node[size_t(up)]) i = m.nodes[size_t(i)].parent;
        if (i < 0) return h.missing = std::string(boneName(b)) + " < " + boneName(up), h;
    }
    Vec3 side = at(kUpperLeg) - at(right(kUpperLeg));
    side.y = 0, side = unit(side);
    const Vec3 up{0, 1, 0}, ahead = cross(side, up);
    h.front = quatOf(side, up, ahead);
    // The T pose: the arms out and the legs down, whatever it had. Each bone is turned the least that it needs, with what hangs from it.
    std::array<Quat, kBones> fix;
    for (int b = 0; b < kBones; b++) {
        int u = boneParent(b);
        while (u >= 0 && h.node[size_t(u)] < 0) u = boneParent(u);
        fix[size_t(b)] = u >= 0 ? fix[size_t(u)] : Quat{};
        if (h.node[size_t(b)] < 0) continue;
        const Mat4& w = pose.world(h.node[size_t(b)]);
        const Vec3 x = unit(Vec3{w.m[0], w.m[1], w.m[2]}), y = unit(Vec3{w.m[4], w.m[5], w.m[6]}), z = cross(x, y);
        h.at[size_t(b)] = u >= 0 ? h.at[size_t(u)] + fix[size_t(u)] * (at(b) - at(u)) : at(b);
        const int s = b >= 6 + kRight, k = b - s * kRight;
        const int next = k == kUpperArm || k == kLowerArm || k == kUpperLeg || k == kLowerLeg ? b + 1 : -1;
        if (b >= 6 && next >= 0 && h.node[size_t(next)] >= 0) {
            const Vec3 to = k == kUpperArm || k == kLowerArm ? side * (s ? -1.f : 1.f) : Vec3{0, -1, 0};
            fix[size_t(b)] = between(fix[size_t(b)] * (at(next) - at(b)), to) * fix[size_t(b)];
        }
        h.rest[size_t(b)] = unit(fix[size_t(b)] * quatOf(x, unit(y), unit(z)));
    }
    for (size_t b = 0; b < size_t(kBones); b++)
        if (h.node[b] >= 0) h.bone[size_t(h.node[b])] = int(b);
    for (int i : m.order)
        if (h.bone[size_t(i)] < 0 && m.nodes[size_t(i)].parent >= 0) h.bone[size_t(i)] = h.bone[size_t(m.nodes[size_t(i)].parent)];
    h.floor = m.meshes.empty() ? 0 : m.low.y;
    // With its legs straight it is a little taller than as it stood.
    auto far = [&](int a, int b) { const Vec3 d = at(a) - at(b); return std::sqrt(dot(d, d)); };
    h.leg = std::max(1e-4f, far(kUpperLeg, kLowerLeg) + far(kLowerLeg, kFoot) + at(kFoot).y - h.floor);
    h.at[kHips].y += h.leg - (at(kUpperLeg).y - h.floor);
    // How thick it is.
    std::vector<float> thigh, trunk, head;
    std::vector<Vec3> skull;
    std::vector<Vertex> v;
    const Vec3 hipJoint = at(kUpperLeg), middle = at(kHips);
    for (size_t i = 0; i < n; i++) {
        if (m.nodes[i].mesh < 0 || m.nodes[i].name.rfind("wear", 0) == 0) continue;  // what it wears is not of its body
        for (const Part& p : m.meshes[size_t(m.nodes[i].mesh)].parts) {
            pose.bend(int(i), p, v);
            for (size_t k = 0; k < v.size(); k++) {
                int b = h.bone[i];
                if (m.nodes[i].skin >= 0 && !p.joints.empty()) {
                    size_t most = 0;
                    for (size_t c = 1; c < 4; c++)
                        if (p.weights[k * 4 + c] > p.weights[k * 4 + most]) most = c;
                    b = h.bone[size_t(m.skins[size_t(m.nodes[i].skin)].joints[p.joints[k * 4 + most]])];
                }
                const Vec3 q = v[k].at;
                if (b == kUpperLeg) thigh.push_back(std::hypot(q.x - hipJoint.x, q.z - hipJoint.z));
                if (b == kHips || b == kSpine || b == kChest || b == kUpperChest) trunk.push_back(std::hypot(q.x - middle.x, q.z - middle.z));
                if (b == kHead) skull.push_back(q);
            }
        }
    }
    h.thigh = thigh.empty() ? h.leg * .13f : part(thigh, .7f), h.trunk = trunk.empty() ? h.leg * .18f : part(trunk, .6f);
    // A cloak, or an arm more than usual, is not how thick a body is.
    h.trunk = std::min(h.trunk, std::fabs(dot(at(kUpperArm) - at(right(kUpperArm)), side)) * .52f), h.thigh = std::min(h.thigh, h.leg * .25f);
    h.seat = std::max(0.f, middle.y - hipJoint.y) + h.thigh, h.back = h.trunk;
    if (!skull.empty()) {
        Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
        for (const Vec3& q : skull) low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)}, high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)};
        Vec3 sum;
        for (const Vec3& q : skull) sum = sum + q;
        const Vec3 mid = sum * (1 / float(skull.size()));
        for (const Vec3& q : skull) head.push_back(std::sqrt(dot(q - mid, q - mid)));
        h.headAt = mid - at(kHead), h.headRadius = part(head, .55f);
    } else h.headAt = {0, h.leg * .14f, 0}, h.headRadius = h.leg * .12f;
    return h;
}
}  // namespace mnx::model
