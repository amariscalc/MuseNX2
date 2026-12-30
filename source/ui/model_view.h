// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <atomic>
#include <memory>
#include <string>

#include "model/stage.h"
#include "ui/canvas.h"

namespace mnx::ui {
// A character in 3D that is there: its clips pass from one to the next, it looks, blinks, speaks with the sound, its loose
// parts come behind, and with nothing to do it does something small now and then, not always the same.
class ModelView {
public:
    explicit ModelView(const std::string& file);
    ~ModelView();
    struct Now {
        std::string expression;        // a state, or a reaction that lasts a while
        bool speaking = false, asleep = false;
        float gazeX = 0, gazeY = 0, voice = 0, low = 0, mid = 0, high = 0;
        float energy = 1;              // of the hour: less at night
        bool blink = false;
        double at = 0;                 // the clock
        double since = 0;              // when the expression began
    };
    void update(float dt, const Now& now);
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
    std::string file_, error_, playing_;
    model::Model model_;
    std::unique_ptr<model::Pose> pose_;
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
