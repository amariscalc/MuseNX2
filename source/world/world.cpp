// MuseNX2 — SPDX-License-Identifier: MIT
#include "world/world.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/json.h"
#include "core/zip.h"

namespace mnx::world {
namespace {
constexpr float kRad = 3.14159265f / 180;
const cJSON* get(const cJSON* o, const char* k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
float number(const cJSON* o, const char* k, float usual, float low, float high) {
    const cJSON* v = get(o, k);
    return cJSON_IsNumber(v) && std::isfinite(v->valuedouble) ? std::clamp(float(v->valuedouble), low, high) : usual;
}
bool numbers(const cJSON* list, float* out, int n, float low = -50, float high = 50) {
    if (cJSON_GetArraySize(list) < n) return false;
    float v[8];
    for (int i = 0; i < n; i++) {
        const cJSON* e = cJSON_GetArrayItem(list, i);
        if (!cJSON_IsNumber(e) || !std::isfinite(e->valuedouble)) return false;
        v[i] = std::clamp(float(e->valuedouble), low, high);
    }
    std::copy(v, v + n, out);
    return true;
}
bool vec(const cJSON* list, Vec3& out, float low = -50, float high = 50) {
    float v[3];
    if (!numbers(list, v, 3, low, high)) return false;
    return out = {v[0], v[1], v[2]}, true;
}
std::string file(const cJSON* o, const char* k) {  // a name of its own folder, and nothing else
    const std::string s = str(o, k);
    return s.size() < 80 && s.find('/') == std::string::npos && s.find('\\') == std::string::npos && s.find("..") == std::string::npos ? s : "";
}
cJSON* list(std::initializer_list<float> v) {
    cJSON* a = cJSON_CreateArray();
    for (float x : v) cJSON_AddItemToArray(a, cJSON_CreateNumber(std::round(double(x) * 1000) / 1000));
    return a;
}
Json read(const std::string& path) {
    std::vector<uint8_t> d;
    if (!readFile(path, d, 1u << 20)) return Json();
    return parseJson(std::string(d.begin(), d.end()));
}
void readThings(const cJSON* from, std::vector<Thing>& out) {
    const cJSON* e;
    cJSON_ArrayForEach(e, from) {
        Thing t;
        t.kind = str(e, "kind");
        if (out.size() >= kMostThings || !validId(t.kind) || !vec(get(e, "at"), t.at, -12, 12)) continue;
        numbers(get(e, "turn"), t.turn, 3, -360, 360), numbers(get(e, "tint"), t.tint, 3, 0, 3);
        t.size = number(e, "size", 1, .2f, 4), t.group = int(number(e, "group", 0, 0, 9));
        t.on = !cJSON_IsFalse(get(e, "on"));
        t.touch = str(e, "touch").substr(0, 12);
        out.push_back(t);
    }
}
bool writeWhole(const std::string& path, const std::string& body) {
    const std::string next = path + ".new";
    FILE* f = std::fopen(next.c_str(), "wb");
    if (!f) return false;
    const bool good = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    if (std::fclose(f) || !good) return std::remove(next.c_str()), false;
#ifdef __SWITCH__
    std::remove(path.c_str());
#endif
    return std::rename(next.c_str(), path.c_str()) == 0;
}
}  // namespace

bool validId(const std::string& id) {
    return !id.empty() && id.size() <= 48 && id[0] != '.' && std::all_of(id.begin(), id.end(), [](char c) { return std::isalnum(uint8_t(c)) || c == '-' || c == '_' || c == '.' || c == ' ' || uint8_t(c) >= 0x80; });
}

bool loadWorld(const std::string& folder, World& w, std::string& error) {
    const Json j = read(folder + "/world.json");
    if (!j) return error = "world.json is not there, or it is not right", false;
    if (number(j.get(), "format", 0, 0, 1e6f) < 1 || number(j.get(), "format", 0, 0, 1e6f) >= 2) return error = "world.json is of a later version", false;
    w.folder = folder, w.base = file(j.get(), "base");
    if (w.base.empty()) return error = "world.json names no base", false;
    const cJSON* light = get(j.get(), "light");
    w.day = file(light, "day"), w.lamps = file(light, "lamps"), w.scale = number(light, "scale", 6, .1f, 64);
    numbers(get(j.get(), "floor"), w.floor, 4, -12, 12), numbers(get(j.get(), "window"), w.window, 5, -20, 20), numbers(get(j.get(), "start"), w.start, 2, -12, 12);
    if (w.floor[2] - w.floor[0] < .5f || w.floor[3] - w.floor[1] < .5f) return error = "its floor is too small", false;
    const cJSON *camera = get(j.get(), "camera"), *e;
    vec(get(camera, "at"), w.camera.at), vec(get(camera, "look"), w.camera.look), w.camera.fov = number(camera, "fov", 27, 10, 90) * kRad;
    w.view = str(j.get(), "view"), w.weather = str(j.get(), "weather"), w.glass = number(j.get(), "glass", .1f, 0, 1);
    vec(get(j.get(), "sun"), w.sunWay);
    cJSON_ArrayForEach(e, get(j.get(), "lamps")) {
        model::Shot::Lamp l;
        if (w.bulbs.size() < 6 && vec(get(e, "at"), l.at) && vec(get(e, "color"), l.color, 0, 10)) l.size = number(e, "size", 1, .05f, 5), w.bulbs.push_back(l);
    }
    cJSON_ArrayForEach(e, get(j.get(), "spots")) {
        Spot s;
        s.id = str(e, "id"), s.what = str(e, "do");
        if (w.spots.size() >= 40 || s.id.empty() || s.id.size() > 40 || !vec(get(e, "at"), s.at, -12, 12)) continue;
        s.turn = number(e, "turn", 0, -720, 720) * kRad;
        s.hands = number(e, "hands", 0, 0, 2);
        float from[2];
        if (numbers(get(e, "from"), from, 2, -12, 12)) s.fromX = from[0], s.fromZ = from[1], s.hasFrom = true;
        w.spots.push_back(s);
    }
    cJSON_ArrayForEach(e, get(j.get(), "blocks")) {
        float v[5];
        if (w.blocks.size() < 80 && numbers(e, v, 5, -12, 12)) w.blocks.push_back({v[0], v[1], std::fabs(v[2]), std::fabs(v[3]), v[4]});
    }
    readThings(get(j.get(), "things"), w.things);
    return true;
}

bool loadChanges(const std::string& folder, World& w) {
    if (!isFile(folder + "/changes.json") && isFile(folder + "/changes.json.new")) std::rename((folder + "/changes.json.new").c_str(), (folder + "/changes.json").c_str());
    const Json j = read(folder + "/changes.json");
    if (!j || number(j.get(), "format", 0, 0, 1e6f) < 1 || number(j.get(), "format", 0, 0, 1e6f) >= 2) return false;
    if (get(j.get(), "things")) w.things.clear(), readThings(get(j.get(), "things"), w.things);
    const cJSON *camera = get(j.get(), "camera"), *light = get(j.get(), "light");
    vec(get(camera, "at"), w.camera.at, -12, 12), vec(get(camera, "look"), w.camera.look, -12, 12), w.camera.fov = number(camera, "fov", w.camera.fov / kRad, 10, 90) * kRad;
    w.dayPower = number(light, "window", 1, 0, 2), w.lampPower = number(light, "lamps", 1, 0, 2), w.lampsWhen = int(number(light, "when", 0, 0, 2));
    numbers(get(light, "tint"), w.lampTint, 3, 0, 3);
    return true;
}

bool saveChanges(const std::string& folder, const World& w) {
    Json j = newObject();
    cJSON_AddNumberToObject(j.get(), "format", 1);
    cJSON* things = cJSON_AddArrayToObject(j.get(), "things");
    for (const Thing& t : w.things) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddItemToArray(things, o);
        cJSON_AddStringToObject(o, "kind", t.kind.c_str());
        cJSON_AddItemToObject(o, "at", list({t.at.x, t.at.y, t.at.z}));
        cJSON_AddItemToObject(o, "turn", list({t.turn[0], t.turn[1], t.turn[2]}));
        cJSON_AddNumberToObject(o, "size", std::round(double(t.size) * 1000) / 1000);
        if (!t.on) cJSON_AddFalseToObject(o, "on");
        if (t.group) cJSON_AddNumberToObject(o, "group", t.group);
        if (t.tint[0] != 1 || t.tint[1] != 1 || t.tint[2] != 1) cJSON_AddItemToObject(o, "tint", list({t.tint[0], t.tint[1], t.tint[2]}));
        if (!t.touch.empty()) cJSON_AddStringToObject(o, "touch", t.touch.c_str());
    }
    cJSON* camera = cJSON_AddObjectToObject(j.get(), "camera");
    cJSON_AddItemToObject(camera, "at", list({w.camera.at.x, w.camera.at.y, w.camera.at.z})), cJSON_AddItemToObject(camera, "look", list({w.camera.look.x, w.camera.look.y, w.camera.look.z}));
    cJSON_AddNumberToObject(camera, "fov", std::round(double(w.camera.fov / kRad) * 100) / 100);
    cJSON* light = cJSON_AddObjectToObject(j.get(), "light");
    cJSON_AddNumberToObject(light, "window", std::round(double(w.dayPower) * 100) / 100), cJSON_AddNumberToObject(light, "lamps", std::round(double(w.lampPower) * 100) / 100), cJSON_AddNumberToObject(light, "when", w.lampsWhen);
    cJSON_AddItemToObject(light, "tint", list({w.lampTint[0], w.lampTint[1], w.lampTint[2]}));
    return writeWhole(folder + "/changes.json", text(j.get()));
}

std::vector<Kind> loadLibrary(const std::string& assets, const std::string& mine) {
    std::vector<Kind> all;
    const Json j = read(assets + "/library.json");
    const cJSON* e;
    cJSON_ArrayForEach(e, get(j.get(), "things")) {
        Kind k;
        k.id = str(e, "id");
        if (!validId(k.id)) continue;
        k.es = str(e, "es"), k.en = str(e, "en"), k.file = assets + "/" + k.id + ".glb", k.touch = str(e, "touch"), k.spot = str(e, "spot");
        k.height = number(e, "height", .5f, .01f, 4), k.w = number(e, "w", .4f, 0, 4), k.d = number(e, "d", .4f, 0, 4), k.seat = number(e, "seat", .45f, 0, 2), k.hangs = cJSON_IsTrue(get(e, "hangs"));
        numbers(get(e, "at"), k.place, 3, -3, 3);
        if (const cJSON* l = get(e, "lamp")) k.lamp = numbers(get(l, "at"), k.bulb, 3, -4, 4), numbers(get(l, "color"), k.color, 3, 0, 10), k.power = number(l, "power", 1, 0, 20);
        all.push_back(k);
    }
    {  // a place to do something, which is only seen in the creator
        Kind k;
        k.id = "point", k.es = "Punto de interacción", k.en = "Interaction point", k.touch = "none", k.w = k.d = 0, k.height = .1f;
        all.push_back(k);
    }
    for (const std::string& f : listFolder(mine, false)) {
        if (f.size() < 5 || f.compare(f.size() - 4, 4, ".glb") || !validId(f) || all.size() > 200) continue;
        Kind k;
        k.id = "my-" + f.substr(0, f.size() - 4), k.es = k.en = f.substr(0, f.size() - 4), k.file = mine + "/" + f, k.touch = "none", k.mine = true;
        all.push_back(k);
    }
    return all;
}
const Kind* find(const std::vector<Kind>& all, const std::string& id) {
    for (const Kind& k : all)
        if (k.id == id) return &k;
    return nullptr;
}
}  // namespace mnx::world
