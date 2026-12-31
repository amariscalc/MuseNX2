// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <memory>
#include <string>

#include "avatar/lips.h"
#include "avatar/avatar.h"
#include "avatar/pack.h"
#include "avatar/rig.h"
#include "core/clock.h"
#include "media/loader.h"
#include "media/player.h"
#include "ui/model_view.h"
#include "ui/canvas.h"

namespace mnx::ui {
// A character on the screen, whatever it is made of. It gets the state and the level of the voice, and knows how to
// blink, to sleep, to react to a finger and to pass from one thing to the next. It draws over any room.
class AvatarView {
public:
    AvatarView(const avatar::Pack& pack, const Clock& clock, media::Clip::DecoderFactory hardware, const avatar::Dress& dress = {}, const std::vector<std::string>& wear = {});
    ~AvatarView();
    AvatarView(const AvatarView&) = delete;
    AvatarView& operator=(const AvatarView&) = delete;

    void setState(avatar::State state, const avatar::Look& look, bool asleep);
    // happy, surprised, sad, wave, think, wake... for a while; then the state's own comes back.
    void react(const std::string& expression, double seconds = 1.8);
    std::string expression() const { return clock_.now() < reactEnd_ ? reaction_ : ""; }
    void setEnergy(float energy) { energy_ = energy; }  // of the hour: 1 by day, less at night
    const ModelView* model() const { return model_.get(); }
    ModelView* model() { return model_.get(); }
    void setPlaying(bool playing);  // out of sight, its videos rest
    void update(SDL_Renderer* renderer);
    // The light of the room where it stands: what it does to its colours, and from which side it comes (-1 to 1).
    void setLight(Color tint, float side) { tint_ = tint, side_ = side; }
    // How it is in a room where it moves about: what it does there (walk, sit, lie…), the metres it has walked, how it is
    // turned against whoever looks and how high they are, and its height in metres. Empty: on its feet and facing.
    struct Stance {
        std::string doing;
        float steps = 0, yaw = 0, pitch = 0, tall = 1;
        bool inside = false;  // the room gives it its shadow
    };
    void setStance(const Stance& s) { stance_ = s; }
    void placed(Canvas& canvas, float x, float y, float height, float alpha);  // drawn by the room: what goes round it, and where a finger finds it
    void setRoom(const model::Actor::Now& room, float every) { room_ = room, every_ = every; }
    const Stance& stance() const { return stance_; }
    // Where it looks, -1 to 1. On its own it looks around now and then.
    void nod();  // it has heard
    void lookAt(float x, float y, double seconds = 2.5);
    // Its feet are at (x, y). `height` is what the room gives it.
    void draw(Canvas& canvas, float x, float y, float height, float alpha = 1, float light = 1);

    // The mouth of a character of one piece: where it is, and how it is put there. While it is being put, it opens and closes.
    bool speechless() const { return pack_.builtin < 0 && pack_.model.empty() && pack_.layers.empty() && !pack_.animations.count("speaking"); }
    void setLips(const avatar::Lips& lips) { lips_ = lips; }
    const avatar::Lips& lips() const { return lips_; }
    void placing(bool on) { placing_ = on; }
    bool placeLips(float px, float py);              // a point of the screen, over it
    bool moveLips(float x, float y, float wider);    // from where they are, in parts of its picture
    bool lipsFound() const;

    enum class Part { None, Head, Body };
    Part hit(float px, float py) const;  // where it was drawn the last time
    Rect bounds() const { return bounds_; }
    const avatar::Pack& pack() const { return pack_; }
    bool visible() const;
    std::string error() const { return error_; }
    std::string showing() const { return showing_; }
    size_t bytes() const;
    int opens() const;  // videos opened since it was made
    float weight(const std::string& what) const { return rig_.weight(what); }
    const avatar::Rig& rig() const { return rig_; }
    size_t particles() const { return bits_.size(); }

private:
    struct Clip {
        std::unique_ptr<media::Player> player;
        VideoTexture video;
        std::vector<SDL_Texture*> pictures;  // of a GIF, or loose ones
        std::vector<double> until;           // when each picture ends
        SDL_Texture* sheet = nullptr;
        int width = 0, height = 0;           // of one picture
        double began = 0;
        bool failed = false, sharp = false;  // sharp: it has an edge of its own, and can throw its shape as a shadow
        Rect box{0, 0, 1, 1};                // what is not empty, 0 to 1
        size_t bytes = 0;
        std::vector<media::PictureLoader::Ticket> coming;
        avatar::Greys greys;
        float mouthX = -1, mouthY = -1;      // where its mouth is now; negative: not found
        int lost = 0;
    };
    void drawLips(Canvas& canvas, const Clip& c, const Canvas::Affine& m, const SDL_Rect& from, float alpha, float light);
    Clip* clip(const std::string& name, SDL_Renderer* renderer);
    bool drawClip(Canvas& canvas, const std::string& name, float x, float y, float height, float alpha, float light);
    void drawLayers(Canvas& canvas, float x, float y, float height, float alpha, float light);
    void ready(const std::string& name, Clip& c, SDL_Renderer* renderer);
    SDL_Texture* texture(SDL_Renderer* renderer, const media::Picture& picture, int& w, int& h, Rect* box = nullptr);
    void face(std::string& eyes, std::string& mouth) const;
    void updateBits(float dt);
    void drawBits(Canvas& canvas, float alpha);
    void drawShadow(Canvas& canvas, float x, float y, float height, float alpha);
    void freeClip(Clip& c);

    Stance stance_;
    model::Actor::Now room_;
    float every_ = 0;
    std::unique_ptr<ModelView> model_;
    SDL_Renderer* renderer_ = nullptr;
    float energy_ = 1;
    const avatar::Pack pack_;
    const Clock& clock_;
    const media::Clip::DecoderFactory hardware_;
    std::map<std::string, Clip> clips_;
    std::vector<SDL_Texture*> layers_;
    std::vector<SDL_Point> sizes_;
    avatar::Rig rig_;
    struct Bit {  // a small thing in the air, in the character's own canvas
        int from;
        float x, y, vx, vy, age, life, turn, size;
    };
    std::vector<Bit> bits_;
    std::vector<float> due_;
    std::vector<SDL_Texture*> bitPictures_;
    std::vector<SDL_Point> bitSizes_;
    std::vector<media::PictureLoader::Ticket> layersComing_, bitsComing_;
    Color tint_{1, 1, 1, 1};
    float side_ = 0, gazeX_ = 0, gazeY_ = 0, squash_ = 0, squashSpeed_ = 0, lean_ = 0, leanSpeed_ = 0;
    float aura_ = 0, rise_ = 0;
    double gazeUntil_ = -1, glanceAt_ = 3;
    unsigned seed_ = 7;
    std::vector<Canvas::Affine> joints_;
    Canvas::Affine canvas_{};  // from the character's canvas to the screen, the last time
    avatar::State state_ = avatar::State::Idle;
    avatar::Look look_;
    bool asleep_ = false, playing_ = false, loaded_ = false;
    std::string reaction_, showing_, before_, error_;
    double reactAt_ = -10, reactEnd_ = -10, changedAt_ = -10, last_ = 0, blinkAt_ = 2, born_;
    float voice_ = 0;
    unsigned blinks_ = 0;
    std::string shape_ = "closed";  // the mouth that shows, and since when
    double thinksSince_ = 0, shapeAt_ = -1, beatAt_ = -1;
    avatar::Lips lips_;
    bool placing_ = false;
    float wide_ = 1;                // how wide the mouth is with this sound
    Canvas::Affine drawn_{};        // from the picture to the screen, the last time
    SDL_Point drawnSize_{0, 0};
    float slow_ = 0;                // the voice's usual height, to know its stresses
    size_t bytes_ = 0;
    Rect bounds_;
};
}  // namespace mnx::ui
