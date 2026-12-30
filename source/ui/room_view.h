// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <memory>

#include "media/loader.h"
#include "avatar/avatar.h"
#include "media/player.h"
#include "rooms/room.h"
#include "ui/atmosphere.h"
#include "ui/canvas.h"
#include "ui/live_scene.h"
#include "ui/props_view.h"
#include "ui/world_view.h"

namespace mnx::ui {
// One room on the screen: its players (one for each video that has been needed), its textures, and the fade between
// the video of one state and the next. It knows nothing of cards or full screen: draw() gets any rectangle.
class RoomView {
public:
    RoomView(const rooms::Room& room, const Clock& clock, media::Clip::DecoderFactory hardware);

    void setPlaying(bool playing);
    bool playing() const { return playing_; }
    // Shows the video of a state, or the usual loop when the room has none. The one before stays, paused, so that
    // coming back goes on where it was.
    void setClip(const std::string& name, bool night);
    // Opens a state's video and decodes its first pictures, so that it comes in with no wait. It does not play.
    void preload(const std::string& name, bool night);
    // Closes every video but the usual loop, or all of them: for the rooms that are far.
    void release(bool all);
    // The video of `name` begins again the next time that it shows.
    void restart(const std::string& name, bool night);
    size_t bytes() const;
    void update(SDL_Renderer* renderer);
    void draw(Canvas& canvas, const Rect& r, float radius, float light, float alpha);
    // Where a point of the video (0 to 1) falls when the video fills `r`.
    SDL_FPoint place(const Rect& r, float u, float v) const;

    const rooms::Room& room() const { return room_; }
    media::Player* playerOf(const std::string& name, bool night) const;
    media::Player* player() const { return shown_ ? shown_->player.get() : nullptr; }  // the one that shows
    int texturesCreated() const;
    size_t players() const { return tracks_.size(); }
    bool failed() const;
    std::string error() const;
    LiveScene* live() const { return live_.get(); }
    WorldView* world() const { return world_; }  // when it is in three dimensions
    PropsView& props() { return props_; }
    // What stands in the room before the character; draw() has drawn the rest.
    void drawFront(Canvas& canvas, const Rect& r, float light, float alpha);
    // Over all of it: its light, and what is in the air. `room` may be a draft of it.
    void drawAir(Canvas& canvas, const rooms::Room& room, const Rect& r, float effects, float alpha);
    void setSky(const rooms::Sky& sky);  // before update(): what there is outside
    const rooms::Sky& sky() const { return sky_; }
    // The editor's: the light, the hour and the weather of a draft of this room, before they are its own.
    void preview(const rooms::Room& draft, const rooms::Sky& sky, double hour);
    void nextWeather();                  // a finger asks for another one
    Color light() const;  // that of the room, for what stands in it
    void setHour(double hour) { hour_ = room_.hour(hour); }
    double hour() const { return hour_; }
    // Where the camera is, -1 to 1: a room with a depth.png moves by its planes. 0, 0: as it was made.
    void setCamera(float x, float y) { cameraX_ = x, cameraY_ = y; }
    bool deep() const { return !relief_.near.empty(); }
    bool visible() const { return live_ || (shown_ && shown_->texture.get()); }

private:
    struct Track {
        std::unique_ptr<media::Player> player;
        VideoTexture texture;
    };
    Track* track(const std::string& file);
    static Rect cover(const VideoTexture& t, const Rect& r);

    const rooms::Room room_;
    const Clock& clock_;
    const media::Clip::DecoderFactory hardware_;
    std::map<std::string, std::unique_ptr<Track>> tracks_;
    std::unique_ptr<LiveScene> live_;
    WorldView* world_ = nullptr;  // live_, when it is one
    Atmosphere air_;
    rooms::Sky sky_, given_;
    int asked_ = -1, told_ = -1;  // the weather that a finger has asked for, and the last one that the scene was told
    bool scenic_ = false;         // the scene shows it by itself
    double hour_ = 12;
    PropsView props_;
    Rect all(const Rect& r) const;  // the whole room, when `r` is what is seen of it
    Track *shown_ = nullptr, *wanted_ = nullptr, *before_ = nullptr;
    Canvas::Relief relief_;
    media::PictureLoader::Ticket depth_;
    float cameraX_ = 0, cameraY_ = 0;
    double fadeAt_ = -10;
    bool playing_ = false;
};
}  // namespace mnx::ui
