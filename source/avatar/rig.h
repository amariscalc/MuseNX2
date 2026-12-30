// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>
#include <vector>

#include "avatar/pack.h"

namespace mnx::avatar {
// What moves a character with joints, apart from drawing it: how much of each state there is, waves, clips with their
// keys, and springs. The same pack and the same calls give the same pose.
class Rig {
public:
    struct Pose {
        float x = 0, y = 0, turn = 0, sx = 1, sy = 1, alpha = 1, shown = 0;  // degrees; shown: of its eyes, mouth or expression
    };
    struct Now {
        std::string expression;        // the state or the expression, by its name
        std::string state;             // the state behind it, "" if it is idle
        std::string eyes, mouth;
        float energy = 0, voice = 0, low = 0, mid = 0, high = 0;
        float gazeX = 0, gazeY = 0;    // where it looks, -1 to 1
    };
    explicit Rig(const Pack& pack);
    void update(float dt, const Now& now);
    void hit(float push);  // a finger: the springs feel it
    const std::vector<Pose>& poses() const { return poses_; }
    float weight(const std::string& what) const;
    const std::string& clip() const { return playing_.empty() ? none_ : playing_.back().clip->name; }  // the one that rules
    float eyes(const std::string& name) const;

private:
    struct Playing {
        const KeyClip* clip;
        float at = 0, weight = 0;
        bool leaving = false;
    };
    struct Spring {
        float angle = 0, speed = 0, lastTurn = 0, lastX = 0, lastSpeedX = 0;
    };
    void clips(float dt, const Now& now);
    void springs(float dt);
    const Pack& pack_;
    std::map<std::string, float> weights_;
    std::vector<Pose> poses_;
    std::vector<Spring> springs_;
    std::vector<Playing> playing_;  // by priority, the highest at the end
    std::string last_, none_;
    double time_ = 0;
    bool first_ = true;
};
float keyed(const std::vector<Key>& keys, float at);  // the value of a track at a moment
}  // namespace mnx::avatar
