// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "model/animator.h"

namespace mnx::model {
// Somebody with a skeleton who does things: which movement goes now, how it passes to the next one, what goes over it (it
// speaks while it walks, it breathes while it sits), where it looks, and its feet, its hands and its pelvis on what there is
// in the room. The movements are the Animator's; here is when, how much and where.
class Actor {
public:
    // `bones`: what its owner has said of its skeleton. Null: `why`. Not in the thread that draws.
    static std::unique_ptr<Actor> make(const Model& model, const std::map<std::string, std::string>& bones, const Motions* motions, std::string& why);
    struct Now {
        double at = 0;
        std::string mood = "idle";     // a state of the conversation, or a reaction that lasts a while
        bool speaking = false, asleep = false;
        float energy = 1, gazeX = 0, gazeY = 0;                    // -1 to 1, of the screen
        const std::map<std::string, std::string>* clips = nullptr; // its owner's choice: movement -> the one that takes its place
        // In a room of three dimensions, in metres. Out of one it stays where it is.
        bool inside = false;
        Vec3 root;                     // where it stands
        float yaw = 0, scale = 1;      // metres for each unit of the model
        std::string doing;             // walk, sit, sleep, look, play, work, read, dance, use, stand
        float speed = 0, steps = 0, turned = 0;
        std::string stage;             // a movement that goes with the room: sitting down, getting up; `part` of it is done
        float part = 0;
        Vec3 pelvis;                   // the point of the seat, or of the bed, where it goes
        float seated = 0, flat = 0;    // how much it is there, and how much it lies
        bool looks = false;            // at `eyes`: whoever is before the screen, or something of the room
        Vec3 eyes;
        float desk = 0;                // how high is what its hands are on; 0: nothing
        Vec3 touch;                    // what a hand goes to
        float touching = 0;
    };
    void update(float dt, const Now& now, Pose& pose);

    // The studio plays what it is told, and nothing else goes on.
    struct Show {
        int first = -1, second = -1;
        float mix = 0;                 // of the second
        double at = 0;                 // seconds of the first
        bool fixes = false;            // with its feet on the floor, breath and gaze
    };
    void show(const Show& show) { show_ = show, shows_ = true; }
    void unshow() { shows_ = false; }

    const Humanoid& human() const { return human_; }
    const Animator& animator() const { return *animator_; }
    const std::string& playing() const { return playing_; }        // of the whole body
    const std::string& over() const { return overName_; }          // and what goes over it
    struct Contact {
        Vec3 at;                       // in the model's space
        float weight = 0;              // how much it is held there
        int bone = 0;
    };
    const std::vector<Contact>& contacts() const { return contacts_; }
    // From the model's space to the room, and back.
    Mat4 matrix(const Now& now) const;
    float slid() const { return slid_; }  // how far a foot that is on the floor has gone since it stepped there, metres: it should be nothing

private:
    Actor() = default;
    int clip(const std::string& name, const Now& now) const;
    std::string wanted(const Now& now, bool& byWalk, bool& byTurn);
    void feet(float dt, const Now& now, Pose& pose, bool stands);
    void gaze(float dt, const Now& now, Pose& pose);
    void hands(const Now& now, Pose& pose);
    Vec3 toModel(const Now& now, Vec3 p) const;
    Vec3 toRoom(const Now& now, Vec3 p) const;

    const Model* model_ = nullptr;
    Humanoid human_;
    std::unique_ptr<Animator> animator_;
    struct Track {
        std::string name;
        int clip = -1;
        double from = 0;
        enum class By { Clock, Steps, Turn, Stage } by = By::Clock;
        float weight = 0, part = 0;
        bool here = true;
    };
    std::vector<Track> whole_, upper_;
    std::string playing_, overName_, whim_;
    double nextWhim_ = 7, whimEnd_ = -1, nextGlance_ = 5, glanceEnd_ = -1, stride_ = 0, stepAt_ = 0;
    float steps_ = 0, turned_ = 0, turnRate_ = 0, yaw_ = 0, pitch_ = 0, eyeX_ = 0, eyeY_ = 0, slid_ = 0, seatFeet_ = 0, touch_ = 0, desk_ = 0;
    bool known_ = false, shows_ = false;
    unsigned seed_ = 17;
    int eyes_ = -1, eye_[2] = {-1, -1};
    struct Foot {
        Vec3 at;                       // in the room, where it stepped
        Vec3 was;                      // where its movement had it
        bool held = false, steps = false;
        float weight = 0;
    } feet_[2];
    Show show_;
    std::vector<Contact> contacts_;
};
}  // namespace mnx::model
