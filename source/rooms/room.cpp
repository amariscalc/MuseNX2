// MuseNX2 — SPDX-License-Identifier: MIT
#include "rooms/room.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "core/ini.h"

namespace mnx::rooms {
namespace {
bool isFile(const std::string& path) {
    struct stat s;
    return stat(path.c_str(), &s) == 0 && S_ISREG(s.st_mode);
}

float number(const Ini& ini, const char* key, float fallback, float low, float high) {
    std::string s = ini.get(key);
    char* end = nullptr;
    float v = std::strtof(s.c_str(), &end);
    return s.empty() || *end || !(v >= low && v <= high) ? fallback : v;
}
// A clip of another room (settle) has its whole path, after a "=".
std::string where(const std::string& path, const std::string& file) { return file[0] == '=' ? file.substr(1) : path + "/" + file; }
}  // namespace

const std::vector<std::string>& Room::lights() {
    static const std::vector<std::string> all{"", "clock", "warm", "cool", "dusk", "night", "accent"};
    return all;
}
const std::vector<std::string>& Room::weathers() {
    static const std::vector<std::string> all{"", "sky", "rain", "snow", "fog", "leaves", "petals", "fireflies", "dust", "stars"};
    return all;
}

bool isNight(int hour) { return hour >= 18 || hour < 6; }

std::string Room::clip(const std::string& name, bool night) const {
    if (night) {
        auto dark = clips.find(name + "-night");
        if (dark != clips.end()) return where(path, dark->second);
    }
    auto it = clips.find(name);
    if (it == clips.end()) return "";
    return where(path, it->second);
}

bool loadRoom(const std::string& folder, Room& out, std::string& error) {
    out = Room();
    out.path = folder;
    size_t slash = folder.find_last_of("/:");
    out.id = slash == std::string::npos ? folder : folder.substr(slash + 1);
    Ini ini;
    Ini::load(folder + "/room.ini", ini);  // a folder with only its videos is a room too
    static const char* const names[] = {"loop", "connect", "listen", "think", "speak", "sleep"};
    for (const char* name : names)
        for (const char* when : {"", "-night"}) {
            std::string key = std::string(name) + when, file = ini.get(key, key + ".mp4");
            // Only files of this folder.
            if (file.find('/') == std::string::npos && file.find('\\') == std::string::npos &&
                file.find(':') == std::string::npos && isFile(folder + "/" + file))
                out.clips[key] = file;
        }
    for (const char* when : {"", "-night"}) {
        const std::string file = std::string("background") + when + ".mp4";
        if (!out.clips.count(std::string("loop") + when) && isFile(folder + "/" + file)) out.clips[std::string("loop") + when] = file;
    }
    if (DIR* d = opendir((folder + "/actions").c_str())) {
        // The names that older versions of MuseRooms gave to the states.
        static const char* const old[][2] = {{"connecting", "connect"}, {"waking", "connect"}, {"listening", "listen"}, {"thinking", "think"}, {"working", "think"}, {"speaking", "speak"}, {"sleeping", "sleep"}};
        while (dirent* e = readdir(d)) {
            std::string file = e->d_name;
            if (file[0] == '.' || file.size() < 5 || file.compare(file.size() - 4, 4, ".mp4") != 0) continue;
            std::string base = file.substr(0, file.size() - 4), when;
            if (base.size() > 6 && base.compare(base.size() - 6, 6, "-night") == 0) base.resize(base.size() - 6), when = "-night";
            for (const auto& o : old)
                if (base == o[0]) base = o[1];
            if (!out.clips.count(base + when)) out.clips[base + when] = "actions/" + file;
            bool state = false;
            for (const char* name : names) state |= base == name;
            if (!state && std::find(out.actions.begin(), out.actions.end(), base) == out.actions.end()) out.actions.push_back(base);
        }
        closedir(d);
        std::sort(out.actions.begin(), out.actions.end());
    }
    if (!out.clips.count("loop") && out.clips.count("loop-night")) out.clips["loop"] = out.clips["loop-night"];
    out.scene = ini.get("scene");
    if (isFile(folder + "/world.json")) out.scene = "world", out.world = folder;
    else if (out.scene == "world") out.scene.clear();
    out.base = out.clips.count("loop") || !out.scene.empty() ? "" : ini.get("base");
    {
        const float x = std::strtof(ini.get("ambience_x", "0.5").c_str(), nullptr);
        out.ambienceX = x >= 0 && x <= 1 ? x : .5f;
    }
    out.ambience = ini.get("ambience");
    if (!out.clips.count("loop") && out.scene.empty() && out.base.empty()) {
        error = "loop.mp4";
        return false;
    }
    out.titleEn = ini.get("title", out.id);
    out.titleEs = ini.get("title_es", out.titleEn);
    out.textEn = ini.get("text");
    out.textEs = ini.get("text_es", out.textEn);
    unsigned r, g, b;
    std::string color = ini.get("accent");
    if (color.size() == 7 && std::sscanf(color.c_str(), "#%2x%2x%2x", &r, &g, &b) == 3) {
        out.r = float(r) / 255;
        out.g = float(g) / 255;
        out.b = float(b) / 255;
    }
    out.props = loadProps(folder);
    auto one = [&](const char* key, const std::vector<std::string>& known) {
        const std::string v = ini.get(key);
        return std::find(known.begin(), known.end(), v) != known.end() ? v : "";
    };
    out.light = one("light", Room::lights()), out.weather = one("weather", Room::weathers()), out.hours = one("hours", {"day", "dusk", "night"});
    out.lightPower = number(ini, "light_power", out.lightPower, 0, 1);
    out.shadows = ini.getBool("shadows", false);
    out.drawnAvatar = ini.get("avatar") == "drawn";
    out.avatarX = number(ini, "avatar_x", out.avatarX, 0, 1);
    out.avatarY = number(ini, "avatar_y", out.avatarY, 0, 1);
    out.avatarSize = number(ini, "avatar_size", out.avatarSize, .02f, 1);
    return true;
}

bool saveRoom(const std::string& folder, const Room& r) {
    Ini ini;
    Ini::load(folder + "/room.ini", ini);  // what the editor does not know stays
    char text[32];
    auto real = [&](const char* key, float v) { std::snprintf(text, sizeof text, "%.4f", double(v)), ini.set(key, text); };
    auto put = [&](const char* key, const std::string& v) { if (!v.empty()) ini.set(key, v); };
    put("title", r.titleEn), put("title_es", r.titleEs), put("text", r.textEn), put("text_es", r.textEs);
    put("scene", r.scene), put("base", r.base);
    ini.set("ambience", r.ambience);
    if (r.ambienceX != .5f) ini.set("ambience_x", std::to_string(r.ambienceX).substr(0, 5));
    std::snprintf(text, sizeof text, "#%02X%02X%02X", int(r.r * 255 + .5f), int(r.g * 255 + .5f), int(r.b * 255 + .5f));
    ini.set("accent", text);
    ini.set("light", r.light), ini.set("weather", r.weather), ini.set("hours", r.hours), ini.set("shadows", r.shadows ? "1" : "0");
    real("light_power", r.lightPower);
    ini.set("avatar", r.drawnAvatar ? "drawn" : "");
    real("avatar_x", r.avatarX), real("avatar_y", r.avatarY), real("avatar_size", r.avatarSize);
    return ini.save(folder + "/room.ini") && saveProps(folder, r.props);
}

void Catalog::settle() {
    for (size_t i = 0; i < rooms.size();) {
        Room& r = rooms[i];
        if (r.base.empty() || !r.clips.empty() || !r.scene.empty()) { i++; continue; }
        const int b = find(r.base);
        if (b < 0 || !rooms[size_t(b)].base.empty()) {
            problems.push_back(r.id + ": its base " + r.base + " is not here");
            rooms.erase(rooms.begin() + long(i));
            continue;
        }
        const Room& from = rooms[size_t(b)];
        for (const auto& [name, file] : from.clips) r.clips[name] = "=" + from.path + "/" + file;
        r.scene = from.scene, r.world = from.world;
        if (r.props.empty()) r.props = from.props;
        r.actions = from.actions;
        i++;
    }
}

int Catalog::find(const std::string& id) const {
    for (size_t i = 0; i < rooms.size(); i++)
        if (rooms[i].id == id) return int(i);
    return -1;
}

void Catalog::scan(const std::string& folder, bool fromUser) {
    DIR* d = opendir(folder.c_str());
    if (!d) return;
    std::vector<std::string> names;
    while (dirent* e = readdir(d)) {
        std::string name = e->d_name;
        struct stat s;
        if (name[0] != '.' && stat((folder + "/" + name).c_str(), &s) == 0 && S_ISDIR(s.st_mode)) names.push_back(name);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string& name : names) {
        Room room;
        std::string error;
        if (!loadRoom(folder + "/" + name, room, error)) {
            problems.push_back(name + ": " + error);
            continue;
        }
        room.fromUser = fromUser;
        int old = find(room.id);
        if (old >= 0)
            rooms[size_t(old)] = room;
        else
            rooms.push_back(room);
    }
}
}  // namespace mnx::rooms
