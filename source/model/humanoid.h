// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <map>
#include <string>

#include "model/gltf.h"

namespace mnx::model {
// The bones of somebody with a head, two arms and two legs, by the names that VRM gives them.
enum Bone { kHips, kSpine, kChest, kUpperChest, kNeck, kHead, kShoulder, kUpperArm, kLowerArm, kHand, kUpperLeg, kLowerLeg, kFoot, kToes, kFingers, kRight = 23, kBones = 52 };
// Of the left side; `right(b)` is the same one of the other. Fifteen fingers for each hand: thumb, index, middle, ring and little.
constexpr int right(int b) { return b + kRight; }
constexpr int sided(int b, int side) { return side ? b + kRight : b; }
const char* boneName(int bone);
int boneCalled(const std::string& name);  // -1
int boneParent(int bone);                 // -1: the hips

// Which node of a model is each bone, and how the model stands when its arms are straight out: with that, a movement made for
// one body can be done by another. In canonical space the model looks to +Z, with its left at +X.
struct Humanoid {
    std::array<int, kBones> node;
    std::array<Quat, kBones> rest;   // its turn in the room, in the T pose
    std::array<Vec3, kBones> at;     // and where it is
    std::vector<int> bone;           // of each node: the bone that it goes with, or -1
    Quat front;                      // from canonical space to the model's own
    float leg = 0;                   // from its hips' joints to the floor
    float floor = 0;                 // its lowest point
    // Its volumes, in the model's measures, by the points that follow each bone.
    float seat = 0;                  // from the hips to what it sits on
    float back = 0;                  // from its middle to what it lies on
    float trunk = 0, thigh = 0;      // how thick
    Vec3 headAt;                     // the middle of its head, from the head's joint, in the T pose
    float headRadius = 0;
    int found = 0;
    std::string from;                // who said which is which: the file (VRM), the names, or its owner
    std::string missing;             // what it would need, or empty
    Humanoid() { node.fill(-1); }
    bool good() const { return missing.empty() && found > 0; }
    bool has(int b) const { return node[size_t(b)] >= 0; }
};
// `mine`: what its owner has said, bone -> node.
Humanoid humanoidOf(const Model& model, const std::map<std::string, std::string>& mine = {});
}  // namespace mnx::model
