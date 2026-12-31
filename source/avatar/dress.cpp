// MuseNX2 — SPDX-License-Identifier: MIT
#include "avatar/dress.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/json.h"
#include "core/zip.h"

namespace mnx::avatar {
namespace {
const cJSON* get(const cJSON* o, const char* k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
float number(const cJSON* v, float usual, float low, float high) { return cJSON_IsNumber(v) && std::isfinite(v->valuedouble) ? std::clamp(float(v->valuedouble), low, high) : usual; }
void three(const cJSON* list, float* out, float low, float high) {
    if (cJSON_GetArraySize(list) == 3)
        for (int i = 0; i < 3; i++) out[i] = number(cJSON_GetArrayItem(list, i), out[i], low, high);
}
cJSON* list(const float* v) {
    cJSON* a = cJSON_CreateArray();
    for (int i = 0; i < 3; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber(std::round(double(v[i]) * 1000) / 1000));
    return a;
}
std::string plain(const std::string& s) {  // small letters and digits only
    std::string out;
    for (char c : s)
        if (std::isalnum(uint8_t(c))) out += char(std::tolower(uint8_t(c)));
    return out;
}
std::string guess(const std::vector<std::vector<std::string>>& ways, const std::vector<std::string>& names) {
    for (const auto& same : ways)  // the whole name first, and then one that has it inside
        for (const std::string& n : names)
            if (plain(n) == same[0]) return n;
    for (const auto& same : ways)
        for (const std::string& n : names)
            if (same[0].size() > 3 && plain(n).find(same[0]) != std::string::npos) return n;
    return "";
}
std::vector<std::vector<std::string>> each(std::initializer_list<const char*> all) {
    std::vector<std::vector<std::string>> out;
    for (const char* a : all) out.push_back({a});
    return out;
}
}  // namespace

const std::vector<std::string>& clipNames() {
    static const std::vector<std::string> all{"idle", "listening", "thinking", "speaking", "happy", "wave", "surprised", "sad", "sleeping", "walk", "sit", "lie", "work", "play", "look", "stretch"};
    return all;
}
const std::vector<std::string>& shapeNames() {
    static const std::vector<std::string> all{"open", "round", "mouth-wide", "smile", "mouth-sad", "blink", "happy", "wide", "sad"};
    return all;
}

std::string guessClip(const std::string& what, const std::vector<std::string>& names) {
    if (what == "idle") return guess(each({"idle", "idle01", "breathingidle", "breathing", "standingidle", "stand", "rest", "survey"}), names);
    if (what == "walk") return guess(each({"walk", "walking", "walkcycle", "walkforward", "walkinplace"}), names);
    if (what == "sit") return guess(each({"sit", "sitting", "sittingidle", "seated"}), names);
    if (what == "lie") return guess(each({"lie", "lying", "layingidle", "laying", "sleep", "sleeping"}), names);
    if (what == "sleeping") return guess(each({"sleeping", "sleep", "dozing"}), names);
    if (what == "wave") return guess(each({"wave", "waving", "hello", "greeting"}), names);
    if (what == "speaking") return guess(each({"speaking", "talk", "talking", "speak"}), names);
    if (what == "listening") return guess(each({"listening", "listen", "nod"}), names);
    if (what == "thinking") return guess(each({"thinking", "think", "pondering"}), names);
    if (what == "happy") return guess(each({"happy", "happyidle", "cheer", "cheering", "joy", "victory", "jump", "yes"}), names);
    if (what == "surprised") return guess(each({"surprised", "surprise", "reacting", "shocked"}), names);
    if (what == "sad") return guess(each({"sad", "sadidle", "crying", "disappointed", "no"}), names);
    if (what == "work") return guess(each({"work", "typing", "working"}), names);
    if (what == "play") return guess(each({"play", "dance", "dancing", "playing"}), names);
    if (what == "look") return guess(each({"look", "lookaround", "lookingaround", "lookaroundidle"}), names);
    if (what == "stretch") return guess(each({"stretch", "stretching", "armstretching", "yawn"}), names);
    return "";
}
std::string guessShape(const std::string& what, const std::vector<std::string>& names) {
    if (what == "open") return guess(each({"open", "mouthopen", "jawopen", "fclmtha", "visemeaa", "aa", "a", "mouth_a"}), names);
    if (what == "round") return guess(each({"round", "fclmtho", "visemeou", "visemeo", "ou", "oh", "mouthfunnel", "mouthpucker", "o", "u"}), names);
    if (what == "mouth-wide") return guess(each({"mouthwide", "fclmthi", "visemei", "visemee", "ih", "ee", "mouthstretchleft", "i", "e"}), names);
    if (what == "smile") return guess(each({"smile", "relaxed", "mouthsmile", "fclmthjoy", "mouthsmileleft", "fclmthfun"}), names);
    if (what == "mouth-sad") return guess(each({"mouthsad", "mouthfrown", "fclmthsorrow", "mouthfrownleft"}), names);
    if (what == "blink") return guess(each({"blink", "eyesclosed", "fcleyeclose", "eyeblink", "blinkboth", "eyeclosed"}), names);
    if (what == "happy") return guess(each({"happy", "fcleyejoy", "eyesquint", "joy"}), names);
    if (what == "wide") return guess(each({"wide", "fcleyesurprised", "eyewide", "eyeswide", "surprised"}), names);
    if (what == "sad") return guess(each({"sad", "fcleyesorrow", "sorrow", "browinnerup"}), names);
    return "";
}

bool Dress::load(const std::string& path, Dress& d) {
    d = {};
    std::vector<uint8_t> data;
    if (!readFile(path, data, 200000)) return false;
    const Json j = parseJson(std::string(data.begin(), data.end()));
    if (!j) return false;
    const cJSON* e;
    auto names = [&](const char* key, std::map<std::string, std::string>& out) {
        cJSON_ArrayForEach(e, get(j.get(), key))
            if (e->string && cJSON_IsString(e) && out.size() < 60 && std::string(e->valuestring).size() <= 120) out[std::string(e->string).substr(0, 40)] = e->valuestring;
    };
    names("clips", d.clips), names("shapes", d.shapes), names("bones", d.bones);
    cJSON_ArrayForEach(e, get(j.get(), "strength"))
        if (e->string && d.strength.size() < 40) d.strength[std::string(e->string).substr(0, 40)] = number(e, 1, 0, 3);
    cJSON_ArrayForEach(e, get(j.get(), "materials")) {
        if (!e->string || d.paints.size() >= 64) continue;
        Paint p;
        float c[3] = {1, 1, 1};
        three(get(e, "tint"), c, 0, 4);
        p.r = c[0], p.g = c[1], p.b = c[2], p.rough = number(get(e, "rough"), -1, -1, 1), p.metal = number(get(e, "metal"), -1, -1, 1), p.glow = number(get(e, "glow"), 0, 0, 4), p.hidden = cJSON_IsTrue(get(e, "hidden"));
        d.paints[std::string(e->string).substr(0, 60)] = p;
    }
    cJSON_ArrayForEach(e, get(j.get(), "wear")) {
        Wear w;
        w.what = str(e, "what"), w.node = str(e, "node").substr(0, 120);
        if (d.wear.size() >= kMostWear || w.what.empty() || w.what.size() > 60 || w.what.find_first_of("/\\:") != std::string::npos || w.what.find("..") != std::string::npos) continue;
        three(get(e, "at"), w.at, -3, 3), three(get(e, "turn"), w.turn, -360, 360), three(get(e, "tint"), w.tint, 0, 4), w.size = number(get(e, "size"), 1, .1f, 5);
        d.wear.push_back(w);
    }
    d.turn = number(get(j.get(), "turn"), 0, -360, 360), d.size = number(get(j.get(), "size"), 1, .2f, 4), d.up = number(get(j.get(), "up"), 0, -1, 1);
    return true;
}

bool Dress::save(const std::string& path) const {
    if (usual()) return std::remove(path.c_str()), true;
    Json j = newObject();
    cJSON_AddNumberToObject(j.get(), "format", 1);
    for (const auto& [key, all] : {std::pair<const char*, const std::map<std::string, std::string>*>{"clips", &clips}, {"shapes", &shapes}, {"bones", &bones}}) {
        cJSON* o = cJSON_AddObjectToObject(j.get(), key);
        for (const auto& [k, v] : *all) cJSON_AddStringToObject(o, k.c_str(), v.c_str());
    }
    cJSON* s = cJSON_AddObjectToObject(j.get(), "strength");
    for (const auto& [k, v] : strength) cJSON_AddNumberToObject(s, k.c_str(), double(v));
    cJSON* m = cJSON_AddObjectToObject(j.get(), "materials");
    for (const auto& [name, p] : paints) {
        if (p.usual()) continue;
        cJSON* o = cJSON_AddObjectToObject(m, name.c_str());
        const float c[3] = {p.r, p.g, p.b};
        cJSON_AddItemToObject(o, "tint", list(c));
        if (p.rough >= 0) cJSON_AddNumberToObject(o, "rough", double(p.rough));
        if (p.metal >= 0) cJSON_AddNumberToObject(o, "metal", double(p.metal));
        if (p.glow > 0) cJSON_AddNumberToObject(o, "glow", double(p.glow));
        if (p.hidden) cJSON_AddTrueToObject(o, "hidden");
    }
    cJSON* w = cJSON_AddArrayToObject(j.get(), "wear");
    for (const Wear& k : wear) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddItemToArray(w, o);
        cJSON_AddStringToObject(o, "what", k.what.c_str());
        if (!k.node.empty()) cJSON_AddStringToObject(o, "node", k.node.c_str());
        cJSON_AddItemToObject(o, "at", list(k.at)), cJSON_AddItemToObject(o, "turn", list(k.turn)), cJSON_AddItemToObject(o, "tint", list(k.tint));
        cJSON_AddNumberToObject(o, "size", double(k.size));
    }
    cJSON_AddNumberToObject(j.get(), "turn", double(turn)), cJSON_AddNumberToObject(j.get(), "size", double(size)), cJSON_AddNumberToObject(j.get(), "up", double(up));
    const std::string body = text(j.get());
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool good = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    return std::fclose(f) == 0 && good;
}
}  // namespace mnx::avatar
