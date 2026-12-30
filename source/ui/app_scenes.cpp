// MuseNX2 — SPDX-License-Identifier: MIT
// The scene that Muse makes for this screen. The commands' names, parameters and limits are those of MuseRooms
// (RoomControls.kt), so that a Muse that knows how to make its rooms can make this one.
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "ui/app.h"

namespace mnx::ui {
namespace {
constexpr char kScene[] = "muse-scene";
constexpr size_t kMostVideo = 24 * 1024 * 1024, kMostActions = 16;

const char kBrief[] =
    "# A scene for MuseNX2\n\nA Nintendo Switch 2: 1920x1080 when it is docked, and a smaller 16:9 screen in the hand. Scenes are videos, with no HTML.\n\n"
    "- H.264 MP4 (yuv420p, no B-frames is easiest), up to 24 MiB, 1280x720 at 24 or 30 fps is a good size, up to 1920x1080. A MuseRooms panorama (3:1) also "
    "works: it fills the height, and its middle is what is seen.\n- `display.set_scene` takes the main loop: 5 to 15 seconds, whose end meets its beginning. "
    "With `time` night, the one that shows from 18:00 to 6:00.\n- `scene.add_action` with the names connect, listen, think, speak and sleep gives a loop to each "
    "state of the conversation: the same room and camera, and you doing that. NAME-night is its night version.\n- Any other name is a short video that "
    "`scene.action` plays once, and then the loop comes back.\n- Sound is optional (AAC). Something must move.\n";

bool plain(const std::string& name) {
    if (name.empty() || name.size() > 32) return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}

// Opens it and decodes one picture: a file that does not play never takes the place of one that does.
std::string checkVideo(const std::string& path, media::ClipInfo& info) {
    media::Clip clip;
    std::string error;
    if (!clip.open(path, {}, error)) return "not a video that this device plays: " + error;
    info = clip.info();
    if (info.width < 64 || info.height < 64 || info.width > 1920 || info.height > 1080) return "the size must be 1920x1080 at most";
    if (info.fps > 61) return "60 frames each second at most";
    media::VideoFrame frame;
    media::AudioChunk sound;
    for (int i = 0; i < 400; i++) {
        const auto item = clip.next(frame, sound);
        if (item == media::Clip::Item::Video) return "";
        if (item == media::Clip::Item::Error || item == media::Clip::Item::End) break;
    }
    return "its pictures do not decode";
}
}  // namespace

std::string App::scenePath(const std::string& file) const { return platform::dataPath(std::string("rooms/") + kScene + (file.empty() ? "" : "/" + file)); }

int App::reloadScene() {
    const std::string folder = scenePath("");
    rooms::Room room;
    std::string error;
    const bool there = rooms::loadRoom(folder, room, error);
    room.fromUser = true;
    int i = catalog_.find(kScene);
    output_.setRoom(nullptr);
    if (there && i >= 0) {
        catalog_.rooms[size_t(i)] = room;
        views_[size_t(i)] = std::make_unique<RoomView>(room, clock_, hardware());
    } else if (there) {
        i = int(views_.size());
        catalog_.rooms.push_back(room);
        views_.push_back(std::make_unique<RoomView>(room, clock_, hardware()));
    } else if (i >= 0) {
        if (fullRoom_ == i) full_ = false, fullAt_ = 0;
        catalog_.rooms.erase(catalog_.rooms.begin() + i);
        views_.erase(views_.begin() + i);
        if (selected_ >= i) selected_ = std::max(0, selected_ - 1);
        fullRoom_ = std::min(fullRoom_, std::max(0, int(views_.size()) - 1));
        slideFrom_ = -1;
        i = -1;
    }
    once_.clear();
    return i;
}

void App::addSceneCommands() {
    const char* const path = "{\"path\":{\"type\":\"string\",\"description\":\"Path on this VM, e.g. workspace/room.mp4. H.264 MP4 up to 24 MiB.\"}}";
    auto ask = [this](const std::string& id, const std::string& from, const std::string& to, const std::string& saved) {
        const size_t dot = from.find_last_of('.');
        if (dot == std::string::npos || from.substr(dot) != ".mp4") return std::string("give an MP4 video");
        std::string clean;
        if (!muse::WifiTransport::cleanPath(from, clean)) return std::string("that path is not right");
        if (!link_) return std::string("there is no link to copy it");
        ::mkdir(scenePath("").c_str(), 0777);
        ::mkdir(scenePath("actions").c_str(), 0777);
        if (!link_->fetch(id, from, scenePath("coming.part"), kMostVideo)) return std::string("another file is being copied");
        copyTo_ = to;
        copySaved_ = saved;
        return std::string();
    };
    commands_.addLater("display.set_scene", "Show a scene that you made on this VM: a seamless looping video. Read scene.brief first.", path,
                       [this, ask](const cJSON* p, const std::string& id) {
                           std::string time = str(p, "time");
                           if (time.empty()) time = "day";
                           if (time != "day" && time != "night") return std::string("time is day or night");
                           return ask(id, str(p, "path"), time == "night" ? "background-night.mp4" : "background.mp4", time);
                       },
                       "{\"time\":{\"type\":\"string\",\"description\":\"day (default) or night: from 18:00 to 6:00.\"}}");
    commands_.addLater("scene.add_action", "Save a video as a state's loop (connect, listen, think, speak, sleep) or as an action that plays once.",
                       "{\"name\":{\"type\":\"string\",\"description\":\"Lowercase letters, digits, - or _, up to 32.\"},\"path\":{\"type\":\"string\",\"description\":\"H.264 MP4 on this VM, up to 24 MiB.\"}}",
                       [this, ask](const cJSON* p, const std::string& id) {
                           const std::string name = str(p, "name");
                           if (!plain(name)) return std::string("name: lowercase letters, digits, - or _, up to 32");
                           const int i = catalog_.find(kScene);
                           if (i >= 0 && catalog_.rooms[size_t(i)].clips.size() >= kMostActions + 2 && !catalog_.rooms[size_t(i)].clips.count(name))
                               return std::string("up to 16 actions: remove one first");
                           return ask(id, str(p, "path"), "actions/" + name + ".mp4", name);
                       });
    commands_.add("display.clear_scene", "Remove your scene: all (default), day or night.", "{}", [this](const cJSON* p, cJSON* out) {
        std::string time = str(p, "time");
        if (time.empty()) time = "all";
        if (time != "all" && time != "day" && time != "night") return std::string("time is all, day or night");
        const int i = catalog_.find(kScene);
        if (i >= 0) output_.setRoom(nullptr), views_[size_t(i)]->setPlaying(false), views_[size_t(i)]->release(true);  // nothing has the files open
        if (time != "night") std::remove(scenePath("background.mp4").c_str());
        if (time != "day") std::remove(scenePath("background-night.mp4").c_str());
        reloadScene();
        cJSON_AddStringToObject(out, "removed", time.c_str());
        return std::string();
    }, "{\"time\":{\"type\":\"string\",\"description\":\"all (default), day or night.\"}}");
    const char* const named = "{\"name\":{\"type\":\"string\",\"description\":\"The action's name.\"}}";
    commands_.add("scene.action", "Play a saved action once in the room that shows; the loop then comes back by itself.", named, [this](const cJSON* p, cJSON* out) {
        const std::string name = str(p, "name");
        double seconds = 0;
        const std::string error = playOnce(name, seconds);
        if (!error.empty()) return error;
        cJSON_AddStringToObject(out, "playing", name.c_str());
        cJSON_AddNumberToObject(out, "seconds", std::round(seconds * 10) / 10);
        return std::string();
    });
    commands_.add("scene.remove_action", "Delete a saved action.", named, [this](const cJSON* p, cJSON* out) {
        const std::string name = str(p, "name");
        if (!plain(name)) return std::string("no such action");
        const int i = catalog_.find(kScene);
        if (i >= 0) output_.setRoom(nullptr), views_[size_t(i)]->setPlaying(false), views_[size_t(i)]->release(true);
        cJSON_AddBoolToObject(out, "removed", std::remove(scenePath("actions/" + name + ".mp4").c_str()) == 0);
        reloadScene();
        return std::string();
    });
    commands_.add("scene.list", "The scene that is saved and the names of its actions.", "{}", [this](const cJSON*, cJSON* out) {
        const int i = catalog_.find(kScene);
        cJSON_AddBoolToObject(out, "day", i >= 0 && catalog_.rooms[size_t(i)].clips.count("loop"));
        cJSON_AddBoolToObject(out, "night", i >= 0 && catalog_.rooms[size_t(i)].clips.count("loop-night"));
        cJSON_AddStringToObject(out, "now", rooms::isNight(hour_) ? "night" : "day");
        cJSON* list = cJSON_AddArrayToObject(out, "actions");
        if (i >= 0)
            for (const auto& [name, file] : catalog_.rooms[size_t(i)].clips)
                if (name.rfind("loop", 0) != 0) cJSON_AddItemToArray(list, cJSON_CreateString(name.c_str()));
        return std::string();
    });
    commands_.add("scene.brief", "How to make a scene for this screen. Read it before you make or change one.", "{}", [](const cJSON*, cJSON* out) {
        cJSON_AddStringToObject(out, "brief", kBrief);
        return std::string();
    });
}

std::string App::playOnce(const std::string& name, double& seconds) {
    if (views_.empty()) return "there are no rooms";
    RoomView& v = *views_[size_t(selected_)];
    const auto& actions = v.room().actions;
    if (std::find(actions.begin(), actions.end(), name) == actions.end()) return "the room that shows has no action with that name";
    media::Clip clip;
    std::string error;
    if (!clip.open(v.room().clip(name, rooms::isNight(hour_)), {}, error)) return error;
    seconds = clip.info().duration;
    v.restart(name, rooms::isNight(hour_));
    once_ = name;
    onceRoom_ = selected_;
    onceEnd_ = now_ + seconds + 3;  // if it never gets to show
    return "";
}

// The end of a copy from the VM: it is checked, and only then takes its place.
void App::updateScenes() {
    if (!once_.empty()) {
        const media::Player* p = onceRoom_ == selected_ && onceRoom_ < int(views_.size()) ? views_[size_t(onceRoom_)]->playerOf(once_, rooms::isNight(hour_)) : nullptr;
        // It leaves a little before its end, so that the fade does not show it beginning again.
        if (now_ > onceEnd_ || onceRoom_ != selected_ || (p && p->info().duration > 0 && p->timeline() > p->info().duration - .4)) once_.clear();
    }
    muse::WifiTransport::Fetched f;
    if (!link_ || !link_->fetched(f)) return;
    Json out = newObject();
    std::string error = f.error;
    media::ClipInfo info;
    if (error.empty()) error = checkVideo(f.to, info);
    if (error.empty()) {
        const int i = catalog_.find(kScene);
        if (i >= 0) output_.setRoom(nullptr), views_[size_t(i)]->setPlaying(false), views_[size_t(i)]->release(true);
        const std::string to = scenePath(copyTo_);
        std::remove(to.c_str());
        if (std::rename(f.to.c_str(), to.c_str()) != 0) error = "it could not be saved";
        if (FILE* ini = std::fopen(scenePath("room.ini").c_str(), "wx")) {
            std::fputs("title = Muse's scene\ntitle_es = La escena de Muse\ntext = Made by your Muse for this screen\ntext_es = Hecha por tu Muse para esta pantalla\naccent = #8F7BFF\n", ini);
            std::fclose(ini);
        }
        const int now = reloadScene();
        if (error.empty() && now >= 0 && copyTo_.rfind("background", 0) == 0 && !intro_ && wizard_ < 0) {
            choose(now);
            if (full_) fullRoom_ = now;
            say(tr("Muse ha hecho una escena nueva", "Muse has made a new scene"));
        }
    } else {
        std::remove(f.to.c_str());
    }
    logf("scene: %s, %u KB%s%s", copySaved_.c_str(), unsigned(f.size / 1024), error.empty() ? "" : ", ", error.c_str());
    if (error.empty()) {
        cJSON_AddStringToObject(out.get(), "saved", copySaved_.c_str());
        cJSON_AddNumberToObject(out.get(), "width", info.width);
        cJSON_AddNumberToObject(out.get(), "height", info.height);
        cJSON_AddNumberToObject(out.get(), "bytes", double(f.size));
    }
    const std::string answer = muse::Commands::result(f.id, std::move(out), error);
    if (muse::Transport* t = session_.transport()) t->send({answer.begin(), answer.end()});
}
}  // namespace mnx::ui
