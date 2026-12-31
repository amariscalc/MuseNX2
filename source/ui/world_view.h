// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <string>

#include "model/scene.h"
#include "ui/live_scene.h"
#include "world/life.h"
#include "world/world.h"

namespace mnx::ui {
// A room in three dimensions, drawn as it goes: its light, what its owner has put in it, and whoever lives there, who walks
// behind the sofa and in front of the window. Where the machine cannot draw it so, or in a small card, its pictures are shown.
class WorldView final : public LiveScene {
public:
    // `folder` has world.json; `changes` is the folder of whoever has changed it, or empty.
    WorldView(const std::string& folder, const std::string& changes);
    ~WorldView() override;

    void update(double time, double hour) override;
    void draw(Canvas& canvas, const Rect& r, float radius, float light, float alpha) override;
    Light ambient() const override;
    bool setSky(const rooms::Sky& sky) override;
    std::string touch(float u, float v) override;  // a lamp, a thing, or the floor

    std::string use(size_t thing);                 // what a finger does with it: its kind, or empty

    bool ready();                 // all has come from the card
    bool failed() const { return !error_.empty(); }
    const std::string& error() const { return error_; }
    bool drawn() const { return drawn_; }  // in three dimensions, and not with its pictures
    void sleep();                 // out of sight: the GPU's memory is given back

    // Whoever lives there. Its feet on the screen, in parts of the room's picture, and how tall it is there.
    struct Actor {
        float x = .5f, y = .8f, height = .3f, far = 5;
        model::Vec3 at;
        float yaw = 0, pitch = 0;  // as the camera sees it
        model::Vec3 day, lamp;     // the light that there is there
    };
    Actor actor() const;
    float tall() const { return tall_; }
    void setBody(float tall) { tall_ = tall; }
    // Whoever is drawn with the room, in its depth and with its shadow: as its joints are in this picture. Null: nobody, and
    // who is there is a picture that goes over it.
    void setWho(const model::Model* model, const model::Pose* pose, const model::Mat4& at) { who_ = {model, pose, at, {}, {}}, holds_ = 0; }
    void setBook(const model::Mat4& at, float much);  // what it reads, between its hands
    bool hasWho() const { return drawn_ && who_.model; }
    world::Life& life() { return life_; }
    const world::Life& life() const { return life_; }
    void live(float dt, const world::Life::Now& now) { life_.update(dt, now); }
    // What is nearer than the actor, over it. `part` is where the actor has been drawn.
    void drawFront(Canvas& canvas, const Rect& r, const Rect& part, float light, float alpha);

    // The camera: what its owner moves, and what goes by itself. -1 to 1.
    void setCamera(float x, float y, float near, float shift) { leanX_ = x, leanY_ = y, near_ = near, shift_ = shift; }
    void orbit(float x, float y, float zoom);  // from now on; it does not go through the walls
    model::Camera camera() const;

    // The editor's.
    world::World& world() { return world_; }
    const world::World& world() const { return world_; }
    void changed();                            // things have moved: the floor and the light are looked at again
    int hit(float u, float v) const;           // the thing under a point, or -1
    bool floorAt(float u, float v, float height, model::Vec3& out) const { return camera().ground(u, v, kAspect, height, out); }
    void choose(int thing) { chosen_ = thing; }
    static const std::vector<world::Kind>& kinds();
    static void readKinds();                   // again: something has been brought in
    bool lampsLit() const { return lampsOn_; }
    void setLamps(bool on) { lampsOn_ = on, lampsAsked_ = true; }
    void setQuality(float mirror, float bloom, bool shadows) { mirror_ = mirror, bloom_ = bloom, shadows_ = shadows; }
    void setTime(double hour) { fixedHour_ = hour; }  // -1: the clock's
    double ms() const { return scene_ ? scene_->ms() : 0; }
    size_t triangles() const { return scene_ ? scene_->triangles() : 0; }
    int calls() const { return scene_ ? scene_->calls() : 0; }
    size_t bytes() const;
    static constexpr float kAspect = 16.f / 9;

private:
    struct Loaded;
    struct Held {                              // a model of the library, once, for all the rooms
        model::Model model;
        std::atomic<bool> there{false};
        std::string error;
        SDL_Thread* thread = nullptr;
        std::string file;
        ~Held();
    };
    static std::shared_ptr<Held> hold(const std::string& kind);
    void shot(model::Shot& s) const;
    void probe();                              // the light over the floor, out of the baked one
    void lightAt(float x, float z, model::Vec3& day, model::Vec3& lamp) const;
    void still(Canvas& canvas, const Rect& r, float radius, float light, float alpha);
    model::Mat4 placeOf(const world::Thing& t, double now) const;

    std::unique_ptr<Loaded> loaded_;
    world::World world_;
    world::Life life_;
    std::string error_;
    std::unique_ptr<model::Scene> scene_;
    std::string noScene_;                      // why there is not one
    bool settled_ = false, drawn_ = false, lampsOn_ = false, lampsAsked_ = false, shadows_ = true;
    std::vector<std::shared_ptr<Held>> held_;  // of each thing
    std::vector<double> touched_;              // when each thing was, to move it
    model::Vec3 probes_[2][12][12];
    double time_ = 0, hour_ = 12, fixedHour_ = -1, flashAt_ = 1e9, touchedLamps_ = -10;
    float leanX_ = 0, leanY_ = 0, near_ = 0, shift_ = 0, yaw_ = 0, pitch_ = 0, zoom_ = 1, lit_ = 0, tall_ = .95f, mirror_ = 1, bloom_ = 1;
    rooms::Sky sky_;
    model::Shot::Body who_;
    std::unique_ptr<model::Model> book_;
    model::Mat4 bookAt_;
    float holds_ = 0;
    int pending_ = -1;                         // what it has been sent to use: a thing, or -2 the lamps
    void measure();                            // how high the seats, the beds and the desks are, by the room itself
    int chosen_ = -1;
    SDL_Texture* stills_[2] = {nullptr, nullptr};
    int stillW_ = 0, stillH_ = 0;
};
}  // namespace mnx::ui
