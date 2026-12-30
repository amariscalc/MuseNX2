// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <memory>
#include <string>

#include "avatar/avatar.h"
#include "avatar/pack.h"
#include "core/clock.h"
#include "media/player.h"
#include "ui/canvas.h"

namespace mnx::ui {
// A character on the screen, whatever it is made of. It gets the state and the level of the voice, and knows how to
// blink, to sleep, to react to a finger and to pass from one thing to the next. It draws over any room.
class AvatarView {
public:
    AvatarView(const avatar::Pack& pack, const Clock& clock, media::Clip::DecoderFactory hardware);
    ~AvatarView();
    AvatarView(const AvatarView&) = delete;
    AvatarView& operator=(const AvatarView&) = delete;

    void setState(avatar::State state, const avatar::Look& look, bool asleep);
    // happy, surprised, sad, wave, think, wake... for a while; then the state's own comes back.
    void react(const std::string& expression, double seconds = 1.8);
    std::string expression() const { return clock_.now() < reactEnd_ ? reaction_ : ""; }
    void setPlaying(bool playing);  // out of sight, its videos rest
    void update(SDL_Renderer* renderer);
    // Its feet are at (x, y). `height` is what the room gives it.
    void draw(Canvas& canvas, float x, float y, float height, float alpha = 1, float light = 1);

    enum class Part { None, Head, Body };
    Part hit(float px, float py) const;  // where it was drawn the last time
    Rect bounds() const { return bounds_; }
    const avatar::Pack& pack() const { return pack_; }
    bool visible() const;
    std::string error() const { return error_; }
    std::string showing() const { return showing_; }
    size_t bytes() const;
    int opens() const;  // videos opened since it was made
    float weight(const std::string& what) const;

private:
    struct Clip {
        std::unique_ptr<media::Player> player;
        VideoTexture video;
        std::vector<SDL_Texture*> pictures;  // of a GIF, or loose ones
        std::vector<double> until;           // when each picture ends
        SDL_Texture* sheet = nullptr;
        int width = 0, height = 0;           // of one picture
        double began = 0;
        bool failed = false;
        size_t bytes = 0;
    };
    Clip* clip(const std::string& name, SDL_Renderer* renderer);
    bool drawClip(Canvas& canvas, const std::string& name, float x, float y, float height, float alpha, float light);
    void drawLayers(Canvas& canvas, float x, float y, float height, float alpha, float light);
    SDL_Texture* texture(SDL_Renderer* renderer, media::Picture picture, const media::Matte& matte, int& w, int& h);
    void freeClip(Clip& c);

    const avatar::Pack pack_;
    const Clock& clock_;
    const media::Clip::DecoderFactory hardware_;
    std::map<std::string, Clip> clips_;
    std::vector<SDL_Texture*> layers_;
    std::vector<SDL_Point> sizes_;
    std::map<std::string, float> weights_;
    avatar::State state_ = avatar::State::Idle;
    avatar::Look look_;
    bool asleep_ = false, playing_ = false, loaded_ = false;
    std::string reaction_, showing_, before_, error_;
    double reactAt_ = -10, reactEnd_ = -10, changedAt_ = -10, last_ = 0, blinkAt_ = 2, born_;
    float voice_ = 0;
    unsigned blinks_ = 0;
    size_t bytes_ = 0;
    Rect bounds_;
};
}  // namespace mnx::ui
