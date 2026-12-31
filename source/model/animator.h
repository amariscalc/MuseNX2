// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "model/humanoid.h"

namespace mnx::model {
// Where movements come from: the library that comes with MuseNX2, and the .vrma or .glb that its owner leaves in animations/.
struct Motions {
    struct Source {
        std::string file;
        Model model;
        Humanoid human;
        bool mine = false;
    };
    std::vector<std::unique_ptr<Source>> all;
    std::vector<std::string> refused;  // and why
    static std::shared_ptr<const Motions> load(const std::string& library, const std::string& mine);
};

// Moves the joints of a body. The movements are those of `Motions`, taken from the skeleton that they were made for to this
// one, and the model's own. ozz-animation keeps them small, reads them, and mixes them bone by bone; what this adds is which
// bone is which, and taking a hand or a foot to a place.
class Animator {
public:
    enum class Part { All, Upper, Arms, Head };
    struct Move {
        std::string name, from;     // from: empty, of the library; "model"; or its owner's file
        float seconds = 1, stride = 0;
        bool loop = true, added = false;
    };
    // Not in the thread that draws: it takes some tenths of a second. Null: `why`.
    static std::unique_ptr<Animator> make(const Model& model, const Humanoid& human, const Motions* motions, std::string& why);
    ~Animator();
    const std::vector<Move>& moves() const;
    int find(const std::string& name) const;  // -1. Its owner's go first, and then the library's

    // Each picture: what plays, how much of it and where; then blend() leaves every joint in its place.
    void begin();
    void play(int move, double at, float weight);                  // the whole body; they are mixed by their weights
    void over(int move, double at, float weight, Part part);       // only a part of it, over what the whole does
    void add(int move, double at, float weight);                   // added to all that
    void blend(Pose& pose);
    size_t bytes() const;
    int playing() const;                                           // how many at once, in the last picture

private:
    Animator();
    struct Inside;
    std::unique_ptr<Inside> in_;
};

// ---- Over a pose that is already there. Places are the model's own, and turns are seen from its front. --------------------
inline Vec3 place(const Pose& p, const Humanoid& h, int bone) { const Mat4& m = p.world(h.node[size_t(bone)]); return {m.m[12], m.m[13], m.m[14]}; }
Quat facing(const Pose& p, int node);                              // the turn of a node in the model's space
void turnBone(Pose& p, const Humanoid& h, int bone, Quat by);      // as if a hand turned it in the air, with all that hangs from it
void shiftHips(Pose& p, const Humanoid& h, Vec3 by);
// Takes a hand or a foot to a point by its elbow or its knee (ozz's IK of two bones). `pole`: where these look. False: it is too far, and it went as far as it can.
bool reach(Pose& p, const Humanoid& h, int side, bool leg, Vec3 to, Vec3 pole, float weight);
}  // namespace mnx::model
