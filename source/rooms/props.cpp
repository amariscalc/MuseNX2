// MuseNX2 — SPDX-License-Identifier: MIT
#include "rooms/props.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/json.h"
#include "core/zip.h"

namespace mnx::rooms {
const std::vector<std::string>& propKinds() {
    static const std::vector<std::string> all{"plant", "lamp", "clock", "picture", "candle", "cushion", "rug", "shelf", "lights", "mobile", "vase", "table", "window", "lantern", "neon", "aquarium", "radio", "fountain"};
    return all;
}
const std::vector<std::string>& propMoves() {
    static const std::vector<std::string> all{"still", "sway", "float", "spin", "pulse"};
    return all;
}
const std::vector<std::string>& propTouches() {
    static const std::vector<std::string> all{"none", "switch", "jump", "spin", "talk", "wave", "weather", "sound"};
    return all;
}
static bool known(const std::vector<std::string>& list, const std::string& v) { return std::find(list.begin(), list.end(), v) != list.end(); }

std::vector<Prop> loadProps(const std::string& folder) {
    std::vector<Prop> out;
    std::vector<uint8_t> raw;
    if (!readFile(folder + "/props.json", raw, 256 * 1024)) return out;
    Json j = parseJson(std::string(raw.begin(), raw.end()));
    const cJSON* one;
    cJSON_ArrayForEach(one, cJSON_GetObjectItemCaseSensitive(j.get(), "props")) {
        if (out.size() >= kMostProps) break;
        auto real = [&](const char* key, float usual, float low, float high) {
            const cJSON* v = cJSON_GetObjectItemCaseSensitive(one, key);
            return cJSON_IsNumber(v) && std::isfinite(v->valuedouble) ? std::clamp(float(v->valuedouble), low, high) : usual;
        };
        Prop p;
        p.kind = str(one, "kind"), p.file = str(one, "image");
        if (p.kind == "image" ? !plainName(p.file) : !known(propKinds(), p.kind)) continue;
        p.x = real("x", .5f, -.2f, 1.2f), p.y = real("y", .5f, -.2f, 1.2f), p.size = real("size", .2f, .02f, 1.5f);
        p.turn = real("turn", 0, -360, 360), p.alpha = real("alpha", 1, .05f, 1);
        p.front = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(one, "front"));
        p.group = int(real("group", 0, 0, 5));
        if (const std::string m = str(one, "moves"); known(propMoves(), m)) p.moves = m;
        if (const std::string t = str(one, "touch"); known(propTouches(), t)) p.touch = t;
        out.push_back(p);
    }
    return out;
}

bool saveProps(const std::string& folder, const std::vector<Prop>& props) {
    const std::string path = folder + "/props.json";
    if (props.empty()) return std::remove(path.c_str()), true;
    Json j = newObject();
    cJSON_AddNumberToObject(j.get(), "format", 1);
    cJSON* list = cJSON_AddArrayToObject(j.get(), "props");
    for (const Prop& p : props) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddItemToArray(list, o);
        auto real = [&](const char* key, float v) { cJSON_AddNumberToObject(o, key, std::round(double(v) * 10000) / 10000); };
        cJSON_AddStringToObject(o, "kind", p.kind.c_str());
        if (p.kind == "image") cJSON_AddStringToObject(o, "image", p.file.c_str());
        real("x", p.x), real("y", p.y), real("size", p.size), real("turn", p.turn), real("alpha", p.alpha);
        cJSON_AddBoolToObject(o, "front", p.front);
        if (p.group) cJSON_AddNumberToObject(o, "group", p.group);
        cJSON_AddStringToObject(o, "moves", p.moves.c_str());
        cJSON_AddStringToObject(o, "touch", p.touch.c_str());
    }
    const std::string body = text(j.get()), next = path + ".new";
    FILE* f = std::fopen(next.c_str(), "wb");
    bool ok = f && std::fwrite(body.data(), 1, body.size(), f) == body.size();
    ok = f && std::fclose(f) == 0 && ok;
    std::remove(path.c_str());
    return ok && std::rename(next.c_str(), path.c_str()) == 0;
}
}  // namespace mnx::rooms
