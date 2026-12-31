// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <atomic>
#include <map>
#include <memory>
#include <string>

#include "avatar/dress.h"
#include "model/actor.h"
#include "model/stage.h"
#include "ui/canvas.h"

namespace mnx::ui {
// A character in 3D that is there: its clips pass from one to the next, it looks, blinks, speaks with the sound, its loose
// parts come behind, and with nothing to do it does something small now and then, not always the same.
class ModelView {
public:
    // `dress`: how its owner wants it, or an empty one. `wear`: the folders where what it wears is looked for.
    explicit ModelView(const std::string& file, const avatar::Dress& dress = {}, const std::vector<std::string>& wear = {});
    ~ModelView();
    struct Now {
        std::string expression;        // a state, or a reaction that lasts a while
        bool speaking = false, asleep = false;
        float gazeX = 0, gazeY = 0, voice = 0, low = 0, mid = 0, high = 0;
        float energy = 1;              // of the hour: less at night
        bool blink = false;
        std::string stance;            // over what it does: walk, sit, lie, work, play, look; empty: on its feet
        float steps = 0;               // metres walked, for its legs
        float tall = 1;                // how tall it is in the room, in the same metres
        double at = 0;                 // the clock
        double since = 0;              // when the expression began
        model::Actor::Now room;        // in a room of three dimensions: where it is and what it does there
        float every = 0;               // seconds between one pose and the next: far or small, it needs fewer
    };
    void update(float dt, const Now& now);
    // From where it is seen: its turn against whoever looks, and how high they are, in radians.
    void setView(float yaw, float pitch) { viewYaw_ = yaw, viewPitch_ = pitch; }
    const model::Model& model() const { return model_; }
    void dressAgain(const avatar::Dress& dress) { dress_ = dress; }  // the names of its clips and shapes; colours and clothes need a new view
    int clipOf(const std::string& what) const;            // -1: it has none
    std::string shapeOf(const std::string& what) const;   // empty: it has none
    void setLight(const model::Light& light) { light_ = light; }
    // Its feet at (x, y), `height` tall. The rectangle that it takes comes back in `bounds`.
    bool draw(SDL_Renderer* renderer, Canvas& canvas, float x, float y, float height, float alpha, float light, Rect& bounds);
    bool ready();                      // it has come from the card
    const std::string& error() const { return error_; }
    const char* stage() const { return stage_ ? stage_->name() : ""; }
    double ms() const { return stage_ ? stage_->ms() : 0; }
    size_t bytes() const { return bytes_; }
    const std::string& playing() const { return playing_; }
    size_t triangles() const { return model_.triangles; }
    // Its body, if it has a skeleton that is understood; null, and why() says what it lacks.
    model::Actor* actor() { return settled_ ? actor_.get() : nullptr; }
    const model::Actor* actor() const { return settled_ ? actor_.get() : nullptr; }
    const std::string& why() const { return why_; }
    const model::Pose* pose() const { return pose_.get(); }
    const model::Mat4& place() const { return place_; }  // from its own space to the room, in the last pose
    double moveMs() const { return moveMs_; }            // what its movement costs each picture, on this processor
    // From a point of the model to the interface, as it was drawn the last time.
    bool project(const model::Vec3& p, float& x, float& y) const;
    // The movements that all share: the library's and those of its owner. Read once; again() after bringing some in.
    static std::shared_ptr<const model::Motions> motions();
    static void again();

private:
    void start(const std::string& clip, bool loop, double at);
    struct Track {
        int clip = 0;
        double at = 0;
        float weight = 0;
        bool loop = true, out = false;
    };
    struct Swing {  // a part that comes behind
        int node = -1;
        float x = 0, z = 0, vx = 0, vz = 0;
    };
    void dressUp();  // its colours, and what it wears: in the thread that reads it
    void face(const std::string& what, float weight);
    void swing(float dt, float side, float fore);
    void stand(float dt, const Now& now);
    void expression(float dt, const Now& now);
    model::Eye eye_;
    float aspect_ = 1;
    std::string file_, error_, playing_;
    avatar::Dress dress_;
    std::vector<std::string> wear_;
    struct Over {  // a stance that comes and goes over the rest
        const char* name;
        float weight = 0;
    } over_[5] = {{"walk"}, {"sit"}, {"lie"}, {"work"}, {"play"}};
    float viewYaw_ = 0, viewPitch_ = 0, waddle_ = 0, sink_ = 0;
    std::vector<std::string> shapeNames_;
    mutable std::map<std::string, int> clipKnown_;
    mutable std::map<std::string, std::string> shapeKnown_;
    model::Model model_;
    std::unique_ptr<model::Pose> pose_;
    std::shared_ptr<const model::Motions> motions_;
    std::unique_ptr<model::Actor> actor_;
    std::string why_;
    model::Mat4 place_;
    double moveMs_ = 0;
    float owed_ = 0;                   // seconds since the last pose
    float shown_[3] = {0, 0, 1};       // where it was drawn: x, y, height
    std::unique_ptr<model::Stage> stage_;
    SDL_Thread* thread_ = nullptr;
    std::atomic<bool> loaded_{false};
    bool settled_ = false, gpu_ = true;
    std::vector<Track> tracks_;
    std::vector<Swing> swings_;
    model::Light light_;
    int body_ = -1, eyes_ = -1;
    float yaw_ = 0, pitch_ = 0, blink_ = 0, open_ = 0, round_ = 0, wide_ = 0, smile_ = 0, sad_ = 0, happy_ = 0, big_ = 0, before_[2] = {0, 0};
    double nextWhim_ = 6, whimEnd_ = -1;
    unsigned seed_ = 11;
    int lastWhim_ = -1;
    size_t bytes_ = 0;
};
}  // namespace mnx::ui
