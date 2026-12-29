// MuseNX2 — SPDX-License-Identifier: MIT
#include "core/config.h"

#include "core/ini.h"

namespace mnx {
Config Config::load(const std::string& path) {
    Config c;
    Ini ini;
    if (!Ini::load(path, ini)) return c;
    c.language = ini.get("language") == "en" ? Language::English : Language::Spanish;
    c.decoder = ini.get("decoder") == "hardware" ? DecoderChoice::Hardware : DecoderChoice::Software;
    c.intro = ini.getBool("intro", c.intro);
    c.movingSky = ini.getBool("moving_sky", c.movingSky);
    c.sound = ini.getBool("sound", c.sound);
    c.stats = ini.getBool("stats", c.stats);
    c.setupDone = ini.getBool("setup_done", c.setupDone);
    c.volume = ini.getInt("volume", c.volume, 0, 100);
    c.lastRoom = ini.get("last_room");
    return c;
}

bool Config::save(const std::string& path) const {
    Ini ini;
    ini.set("language", language == Language::English ? "en" : "es");
    ini.set("decoder", decoder == DecoderChoice::Hardware ? "hardware" : "software");
    ini.set("intro", intro ? "1" : "0");
    ini.set("moving_sky", movingSky ? "1" : "0");
    ini.set("sound", sound ? "1" : "0");
    ini.set("stats", stats ? "1" : "0");
    ini.set("setup_done", setupDone ? "1" : "0");
    ini.set("volume", std::to_string(volume));
    ini.set("last_room", lastRoom);
    return ini.save(path);
}
}  // namespace mnx
