// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>
#include <vector>

#include "media/loader.h"
#include "rooms/props.h"
#include "ui/atmosphere.h"
#include "ui/canvas.h"

namespace mnx::ui {
// The things that somebody has put in a room, on the screen: their pictures, how they move and what a finger does.
class PropsView {
public:
    ~PropsView();
    PropsView() = default;
    PropsView(const PropsView&) = delete;
    PropsView& operator=(const PropsView&) = delete;
    void set(const std::vector<rooms::Prop>& props) { props_ = props, feels_.resize(props.size()); }
    const std::vector<rooms::Prop>& props() const { return props_; }
    // Where to look for a picture, one folder after another.
    void folders(std::vector<std::string> f) { folders_ = std::move(f); }
    void update(double time, double hour, const rooms::Sky& sky = {});
    // The whole room is `r`. Only those that go before the character, or only the others.
    // `side`: where the light comes from, -1 to 1; with `shadows`, the things that stand on the floor throw one.
    void draw(Canvas& canvas, const Rect& r, bool front, Color light, float alpha, bool shadows = false, float side = 0);
    // The ones that give light, on the screen, for Atmosphere.
    std::vector<Atmosphere::Lamp> lamps(const Rect& r) const;
    bool window() const;                 // there is one: the weather is seen through it
    float wide(int index) const;         // its width against its height
    int hit(float u, float v) const;     // the one on top at a point of the room, or -1
    bool over(int index, float u, float v) const;
    std::string touch(int index);        // what its owner asked for it: talk, wave, or that it was touched
    size_t bytes() const { return bytes_; }

private:
    struct Feel {
        float glow = 1, jump = 0, spin = 0;
        bool on = true;
    };
    struct Picture {
        SDL_Texture* texture = nullptr;
        int w = 0, h = 0;
        media::PictureLoader::Ticket coming;
    };
    Picture& picture(SDL_Renderer* renderer, const std::string& file);
    std::vector<rooms::Prop> props_;
    std::vector<Feel> feels_;
    std::vector<std::string> folders_;
    std::map<std::string, Picture> pictures_;
    double time_ = 0, last_ = 0, hour_ = 12;
    rooms::Sky sky_;
    size_t bytes_ = 0;
};
}  // namespace mnx::ui
