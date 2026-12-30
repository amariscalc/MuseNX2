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
    c.stats = ini.getBool("stats", c.stats);
    c.setupDone = ini.getBool("setup_done", c.setupDone);
    c.volume = ini.getInt("volume", c.volume, 0, 100);
    c.voiceVolume = ini.getInt("voice_volume", c.voiceVolume, 0, 100);
    c.talk = ini.get("talk") == "push" ? TalkMode::PushToTalk : TalkMode::Open;
    c.talkOver = ini.getBool("talk_over", c.talkOver);
    c.captions = ini.getBool("captions", c.captions);
    c.immersive = ini.getBool("immersive", c.immersive);
    c.videos = ini.getInt("videos", c.videos, 0, 3);
    c.lastRoom = ini.get("last_room");
    c.avatar = ini.get("avatar", c.avatar);
    c.personality = ini.get("personality");
    c.ambience = ini.getBool("ambience", c.ambience);
    c.museSeen = ini.getBool("muse_seen", false);
    c.companion = ini.getBool("companion", false);
    c.companionListens = ini.getBool("companion_listens", false);
    c.consoleRadio = ini.getBool("console_radio", false);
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
    ini.set("stats", stats ? "1" : "0");
    ini.set("setup_done", setupDone ? "1" : "0");
    ini.set("volume", std::to_string(volume));
    ini.set("voice_volume", std::to_string(voiceVolume));
    ini.set("talk", talk == TalkMode::PushToTalk ? "push" : "open");
    ini.set("talk_over", talkOver ? "1" : "0");
    ini.set("captions", captions ? "1" : "0");
    ini.set("immersive", immersive ? "1" : "0");
    ini.set("videos", std::to_string(videos));
    ini.set("last_room", lastRoom);
    ini.set("avatar", avatar);
    ini.set("personality", personality);
    ini.set("ambience", ambience ? "1" : "0");
    ini.set("muse_seen", museSeen ? "1" : "0");
    ini.set("companion", companion ? "1" : "0");
    ini.set("companion_listens", companionListens ? "1" : "0");
    ini.set("console_radio", consoleRadio ? "1" : "0");
    ini.set("demo", demo ? "1" : "0");
    ini.set("hush", std::to_string(hush));
    ini.set("longest", std::to_string(longest));
    ini.set("sleep_fps", std::to_string(sleepFps));
    ini.set("profile", profile);
    for (const auto& [id, k] : characters) {
        char v[32];
        std::snprintf(v, sizeof v, "%.2f,", double(k.bounce));
        if (!k.usual()) ini.set("character." + id, v + k.shadow);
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
