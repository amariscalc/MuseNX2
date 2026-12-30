// MuseNX2 — SPDX-License-Identifier: MIT
#include "core/config.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

#include "core/ini.h"

namespace mnx {
Config Config::load(const std::string& path) {
    Config c;
    Ini ini;
    if (!Ini::load(path, ini)) return c;
    c.language = ini.get("language") == "en" ? Language::English : Language::Spanish;
    const std::string decoder = ini.get("decoder");
    c.decoder = decoder == "hardware" ? DecoderChoice::Hardware : decoder == "software" ? DecoderChoice::Software : DecoderChoice::Automatic;
    c.hardwareProved = ini.get("hardware_proved");
    c.intro = ini.getBool("intro", c.intro);
    c.movingSky = ini.getBool("moving_sky", c.movingSky);
    c.sound = ini.getBool("sound", c.sound);
    c.monitor = ini.getInt("monitor", ini.getBool("stats", false) ? 2 : 0, 0, 2);
    c.setupDone = ini.getBool("setup_done", c.setupDone);
    c.volume = ini.getInt("volume", c.volume, 0, 100);
    c.voiceVolume = ini.getInt("voice_volume", c.voiceVolume, 0, 100);
    c.voiceTone = ini.getInt("voice_tone", 0, -6, 8);
    c.talk = ini.get("talk") == "push" ? TalkMode::PushToTalk : TalkMode::Open;
    c.micGain = ini.getInt("mic_gain", 0, 0, 4);
    c.micName = ini.get("mic_name");
    c.talkOver = ini.getBool("talk_over", c.talkOver);
    c.captions = ini.getBool("captions", c.captions);
    c.clockFace = ini.getInt("clock_face", c.clockFace, 0, 3);
    c.routines = ini.getBool("routines", c.routines);
    c.lastCompanion = ini.getBool("last_companion", c.lastCompanion);
    c.wander = ini.getBool("wander", c.wander);
    c.keepChat = ini.getBool("keep_chat", c.keepChat);
    c.roomVolume = ini.getInt("room_volume", c.roomVolume, 0, 100);
    c.ambienceVolume = ini.getInt("ambience_volume", c.ambienceVolume, 0, 100);
    c.immersive = ini.getBool("immersive", c.immersive);
    c.nightDim = ini.getBool("night_dim", true);
    c.liveCamera = ini.getBool("live_camera", true);
    c.videos = ini.getInt("videos", c.videos, 0, 3);
    c.lastRoom = ini.get("last_room");
    c.avatar = ini.get("avatar", c.avatar);
    c.personality = ini.get("personality");
    c.ambience = ini.getBool("ambience", c.ambience);
    c.museSeen = ini.getBool("muse_seen", false);
    c.companion = ini.getBool("companion", false);
    c.companionListens = ini.getBool("companion_listens", false);
    // Until 0.6.0 there was only a yes or a no, and no was the usual one: it says nothing of what its owner wants.
    const std::string radio = ini.get("radio");
    c.radio = radio == "console" ? Radio::Console : radio == "bridge" ? Radio::Bridge : Radio::Automatic;
    c.radioRefused = ini.get("radio_refused");
    c.bargeIn = ini.getBool("barge_in", true);
    const std::string quiet = ini.get("quiet"), pace = ini.get("pace");
    c.quiet = quiet == "on" ? Quiet::On : quiet == "off" ? Quiet::Off : Quiet::Automatic;
    c.pace = pace == "quality" ? Pace::Quality : pace == "saver" ? Pace::Saver : Pace::Automatic;
    c.paceDock = ini.getInt("pace_dock", 0, 0, 3);
    c.place = ini.get("place");
    c.latitude = std::strtof(ini.get("latitude").c_str(), nullptr), c.longitude = std::strtof(ini.get("longitude").c_str(), nullptr);
    if (!(c.latitude >= -90 && c.latitude <= 90 && c.longitude >= -180 && c.longitude <= 180)) c.place.clear();
    c.weather = ini.getBool("weather", false) && !c.place.empty();
    c.demo = ini.getBool("demo", false);
    c.hush = ini.getInt("hush", c.hush, 20, 600);
    c.longest = ini.getInt("longest", c.longest, 5, 60);
    c.sleepFps = ini.getInt("sleep_fps", c.sleepFps, 0, 60);
    c.profile = ini.get("profile");
    for (const auto& [key, value] : ini.all())
        if (key.rfind("character.", 0) == 0) {
            Character k;
            const size_t comma = value.find(',');
            const float v = std::strtof(value.c_str(), nullptr);
            if (v >= 0 && v <= 2) k.bounce = v;
            if (comma != std::string::npos) k.shadow = value.substr(comma + 1);
            if (!k.usual()) c.characters[key.substr(10)] = k;
        }
    for (const auto& [key, value] : ini.all())
        if (key.rfind("mouth.", 0) == 0 && !value.empty() && value.size() < 1024) c.characters[key.substr(6)].mouth = value;
    c.touchTalk = ini.getBool("touch_talk", c.touchTalk);
    // room.ID = avatar,sound,favourite,size,x,y. Until 0.3.0 it was only the first three, with a number for Lumi's look.
    static const char* const looks[] = {"", "lumi-sol", "lumi-nube", "lumi-gota"};
    for (const auto& [key, value] : ini.all()) {
        if (key.rfind("room.", 0) != 0) continue;
        std::vector<std::string> part{""};
        for (char x : value) {
            if (x == ',') part.push_back("");
            else part.back() += x;
        }
        if (part.size() != 3 && part.size() != 6) continue;
        Room r;
        r.avatar = part.size() == 3 ? (part[0].size() == 1 && part[0][0] >= '0' && part[0][0] <= '3' ? looks[part[0][0] - '0'] : "") : part[0];
        r.sound = part[1] != "0";
        r.favourite = part[2] == "1";
        if (part.size() == 6) {
            auto real = [](const std::string& s, float low, float high, float usual) {
                const float v = std::strtof(s.c_str(), nullptr);
                return v >= low && v <= high ? v : usual;
            };
            r.size = real(part[3], .3f, 2.5f, 1), r.x = real(part[4], -1, 1, 0), r.y = real(part[5], -1, 1, 0);
        }
        if (!r.usual()) c.rooms[key.substr(5)] = r;
    }
    return c;
}

bool Config::save(const std::string& path) const {
    Ini ini;
    ini.set("language", language == Language::English ? "en" : "es");
    ini.set("decoder", decoder == DecoderChoice::Hardware ? "hardware" : decoder == DecoderChoice::Software ? "software" : "auto");
    ini.set("hardware_proved", hardwareProved);
    ini.set("intro", intro ? "1" : "0");
    ini.set("moving_sky", movingSky ? "1" : "0");
    ini.set("sound", sound ? "1" : "0");
    ini.set("monitor", std::to_string(monitor));
    ini.set("setup_done", setupDone ? "1" : "0");
    ini.set("volume", std::to_string(volume));
    ini.set("voice_volume", std::to_string(voiceVolume));
    ini.set("voice_tone", std::to_string(voiceTone));
    ini.set("talk", talk == TalkMode::PushToTalk ? "push" : "open");
    ini.set("mic_gain", std::to_string(micGain));
    ini.set("mic_name", micName);
    ini.set("talk_over", talkOver ? "1" : "0");
    ini.set("captions", captions ? "1" : "0");
    ini.set("clock_face", std::to_string(clockFace));
    ini.set("routines", routines ? "1" : "0");
    ini.set("last_companion", lastCompanion ? "1" : "0");
    ini.set("wander", wander ? "1" : "0");
    ini.set("keep_chat", keepChat ? "1" : "0");
    ini.set("room_volume", std::to_string(roomVolume));
    ini.set("ambience_volume", std::to_string(ambienceVolume));
    ini.set("immersive", immersive ? "1" : "0");
    ini.set("night_dim", nightDim ? "1" : "0");
    ini.set("live_camera", liveCamera ? "1" : "0");
    ini.set("videos", std::to_string(videos));
    ini.set("last_room", lastRoom);
    ini.set("avatar", avatar);
    ini.set("personality", personality);
    ini.set("ambience", ambience ? "1" : "0");
    ini.set("muse_seen", museSeen ? "1" : "0");
    ini.set("companion", companion ? "1" : "0");
    ini.set("companion_listens", companionListens ? "1" : "0");
    ini.set("radio", radio == Radio::Console ? "console" : radio == Radio::Bridge ? "bridge" : "auto");
    ini.set("radio_refused", radioRefused);
    ini.set("barge_in", bargeIn ? "1" : "0");
    ini.set("quiet", quiet == Quiet::On ? "on" : quiet == Quiet::Off ? "off" : "auto");
    ini.set("pace", pace == Pace::Quality ? "quality" : pace == Pace::Saver ? "saver" : "auto");
    ini.set("pace_dock", std::to_string(paceDock));
    ini.set("weather", weather ? "1" : "0");
    if (!place.empty()) {
        char at[32];
        ini.set("place", place);
        std::snprintf(at, sizeof at, "%.2f", double(latitude)), ini.set("latitude", at);
        std::snprintf(at, sizeof at, "%.2f", double(longitude)), ini.set("longitude", at);
    }
    ini.set("demo", demo ? "1" : "0");
    ini.set("hush", std::to_string(hush));
    ini.set("longest", std::to_string(longest));
    ini.set("sleep_fps", std::to_string(sleepFps));
    ini.set("profile", profile);
    for (const auto& [id, k] : characters) {
        char v[32];
        std::snprintf(v, sizeof v, "%.2f,", double(k.bounce));
        if (k.bounce != 1 || !k.shadow.empty()) ini.set("character." + id, v + k.shadow);
        if (!k.mouth.empty()) ini.set("mouth." + id, k.mouth);
    }
    ini.set("touch_talk", touchTalk ? "1" : "0");
    for (const auto& [id, r] : rooms)
        if (!r.usual()) {
            char place[64];
            std::snprintf(place, sizeof place, ",%.3f,%.3f,%.3f", double(r.size), double(r.x), double(r.y));
            ini.set("room." + id, r.avatar + "," + (r.sound ? "1," : "0,") + (r.favourite ? "1" : "0") + place);
        }
    return ini.save(path);
}
}  // namespace mnx
