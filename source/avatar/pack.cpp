// MuseNX2 — SPDX-License-Identifier: MIT
#include "avatar/pack.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/json.h"
#include "core/zip.h"

namespace mnx::avatar {
namespace {
constexpr size_t kMostLayers = 64, kMostAnimations = 40, kMostMotions = 12;

const cJSON* get(const cJSON* j, const char* key) { return cJSON_GetObjectItemCaseSensitive(j, key); }
float real(const cJSON* j, const char* key, float fallback, float low, float high) {
    const cJSON* v = get(j, key);
    return cJSON_IsNumber(v) && std::isfinite(v->valuedouble) ? std::clamp(float(v->valuedouble), low, high) : fallback;
}
std::vector<std::string> names(const cJSON* j, const char* key) {
    std::vector<std::string> out;
    const cJSON* v = get(j, key);
    if (cJSON_IsString(v)) out.push_back(v->valuestring);
    const cJSON* one;
    cJSON_ArrayForEach(one, v) if (cJSON_IsString(one) && out.size() < 240) out.push_back(one->valuestring);
    return out;
}
std::string ending(const std::string& file) {
    const size_t dot = file.find_last_of('.');
    std::string e = dot == std::string::npos ? "" : file.substr(dot + 1);
    std::transform(e.begin(), e.end(), e.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
    return e;
}
bool isPicture(const std::string& e) { return e == "png" || e == "jpg" || e == "jpeg"; }

// The names that others give to the same thing: MuseRooms, the Gadget API's clips, and plain sense.
const char* const kSame[][6] = {{"idle", "loop", "background", "standby", nullptr}, {"listening", "listen", nullptr},
                                {"thinking", "think", "working", nullptr}, {"speaking", "speak", "talking", "talk", nullptr},
                                {"sleeping", "sleep", nullptr}, {"connecting", "connect", "waking", "wake", "boot", nullptr},
                                {"happy", "celebrate", "joy", nullptr}, {"surprised", "surprise", "tap", nullptr}, {"sad", "error", nullptr},
                                {"wave", "greeting", "hello", nullptr}};
std::string canonical(const std::string& name) {
    for (const auto& row : kSame)
        for (int i = 0; row[i]; i++)
            if (name == row[i]) return row[0];
    return name;
}
const std::map<std::string, Motion::What> kWhat{{"x", Motion::What::X}, {"y", Motion::What::Y}, {"rotate", Motion::What::Rotate}, {"scale_x", Motion::What::ScaleX}, {"scale_y", Motion::What::ScaleY}, {"alpha", Motion::What::Alpha}};
}  // namespace

std::string Pack::nearest(const std::string& name) const {
    static const std::map<std::string, std::vector<const char*>> near{
        {"listening", {"idle"}}, {"thinking", {"idle"}}, {"speaking", {"happy", "idle"}}, {"sleeping", {"idle"}}, {"connecting", {"thinking", "idle"}},
        {"happy", {"wave", "idle"}}, {"surprised", {"happy", "idle"}}, {"sad", {"idle"}}, {"wave", {"happy", "idle"}}};
    if (animations.count(name)) return name;
    auto n = near.find(name);
    if (n != near.end())
        for (const char* other : n->second)
            if (animations.count(other)) return other;
    return animations.count("idle") ? "idle" : animations.empty() ? "" : animations.begin()->first;
}

bool loadPack(const std::string& folder, Pack& out, std::string& error) {
    out = Pack();
    out.path = folder;
    const size_t slash = folder.find_last_of("/:");
    out.id = slash == std::string::npos ? folder : folder.substr(slash + 1);
    auto no = [&](const std::string& why) {
        error = why;
        return false;
    };
    // Only files of this folder.
    auto fine = [&](const std::string& file) { return plainName(file) && isFile(folder + "/" + file); };
    std::string file = folder + "/avatar.json";
    if (!isFile(file)) file = folder + "/manifest.json";
    std::vector<uint8_t> raw;
    Json json;
    if (isFile(file)) {
        if (readFile(file, raw, 512 * 1024)) json = parseJson(std::string(raw.begin(), raw.end()));
        if (!cJSON_IsObject(json.get())) return no("avatar.json is not JSON");
    }
    const cJSON* j = json.get();
    auto text = [&](const char* key, std::string& es, std::string& en) {
        const cJSON* v = get(j, key);
        es = en = cJSON_IsString(v) ? v->valuestring : "";
        if (cJSON_IsObject(v)) {
            en = str(v, "en");
            es = str(v, "es");
            if (es.empty()) es = en;
            if (en.empty()) en = es;
        }
    };
    text("name", out.nameEs, out.nameEn);
    if (out.nameEs.empty()) out.nameEs = out.nameEn = out.id;
    text("text", out.textEs, out.textEn);
    out.author = str(j, "author");
    out.license = str(j, "license");
    out.trim = cJSON_IsTrue(get(j, "trim"));
    out.presence = cJSON_IsTrue(get(j, "presence"));
    out.bounce = real(j, "bounce", 1, 0, 2);
    if (const cJSON* s = get(j, "shadow"); s) {
        const std::string kind = cJSON_IsString(s) ? s->valuestring : str(s, "kind");
        if (!kind.empty() && kind != "shape" && kind != "oval" && kind != "none") return no("shadow: shape, oval or none");
        out.shadow.kind = kind == "oval" ? Shadow::Kind::Oval : kind == "none" ? Shadow::Kind::None : Shadow::Kind::Shape;
        out.shadow.alpha = real(s, "alpha", .34f, 0, 1), out.shadow.wide = real(s, "wide", .36f, .05f, 1);
    }
    out.scale = real(j, "scale", 1, .2f, 4);
    out.head = real(j, "head", .5f, 0, 1);
    if (const std::string p = str(j, "preview"); fine(p)) out.preview = p;
    else if (fine("preview.png")) out.preview = "preview.png";
    unsigned r, g, b;
    if (const std::string c = str(j, "accent"); c.size() == 7 && std::sscanf(c.c_str(), "#%2x%2x%2x", &r, &g, &b) == 3) out.r = float(r) / 255, out.g = float(g) / 255, out.b = float(b) / 255;
    if (const cJSON* v = get(j, "lumi"); cJSON_IsNumber(v)) return out.builtin = std::clamp(int(v->valuedouble), 0, 3), true;

    out.model = str(j, "model");
    if (!out.model.empty() && (!fine(out.model) || ending(out.model) != "glb")) return no("model: a .glb in the folder");

    media::Matte usual;
    if (!media::Matte::parse(str(j, "matte"), usual)) return no("matte: none, white, black, #rrggbb or beside");
    const cJSON* one;
    cJSON_ArrayForEach(one, get(j, "animations")) {
        if (!one->string || out.animations.size() >= kMostAnimations) break;
        Animation a;
        a.matte = usual;
        const std::string name = canonical(one->string);
        if (cJSON_IsString(one)) a.files = {one->valuestring};
        else {
            for (const char* key : {"file", "sheet", "video", "files", "gif"})
                if (a.files.empty()) a.files = names(one, key);
            if (get(one, "sheet")) a.kind = Animation::Kind::Sheet;
            if (get(one, "matte") && !media::Matte::parse(str(one, "matte"), a.matte)) return no(name + ": matte");
        }
        if (a.files.empty()) return no(name + ": no file");
        for (const std::string& f : a.files)
            if (!fine(f)) return no(name + ": " + f + " is not in the folder");
        const std::string e = ending(a.files[0]);
        a.columns = int(real(one, "columns", 1, 1, 64));
        a.rows = int(real(one, "rows", 1, 1, 64));
        a.frames = int(real(one, "frames", float(a.columns * a.rows), 1, float(a.columns * a.rows)));
        a.fps = real(one, "fps", 12, .1f, 60);
        a.loop = !cJSON_IsFalse(get(one, "loop"));
        if (a.kind != Animation::Kind::Sheet) a.kind = e == "gif" ? Animation::Kind::Gif : isPicture(e) ? Animation::Kind::Pictures : Animation::Kind::Video;
        if (a.kind == Animation::Kind::Video && e != "mp4") return no(name + ": MP4, PNG, JPEG or GIF");
        out.animations[name] = a;
    }
    const cJSON* canvas = get(j, "canvas");
    out.width = real(canvas, "width", 512, 16, 4096);
    out.height = real(canvas, "height", 512, 16, 4096);
    cJSON_ArrayForEach(one, get(j, "layers")) {
        if (out.layers.size() >= kMostLayers) return no("too many layers");
        Layer l;
        l.name = str(one, "name");
        l.file = str(one, "image");
        if (!l.file.empty() && !fine(l.file)) return no("layer " + l.name + ": " + l.file + " is not in the folder");
        const std::string parent = str(one, "parent");
        for (size_t i = 0; i < out.layers.size(); i++)
            if (!parent.empty() && out.layers[i].name == parent) l.parent = int(i);
        if (!parent.empty() && l.parent < 0) return no("layer " + l.name + ": its parent must come before it");
        l.x = real(one, "x", 0, -8192, 8192), l.y = real(one, "y", 0, -8192, 8192);
        l.pivotX = real(one, "pivot_x", 0, -8192, 8192), l.pivotY = real(one, "pivot_y", 0, -8192, 8192);
        l.alpha = real(one, "alpha", 1, 0, 1);
        l.eyes = names(one, "eyes"), l.mouth = names(one, "mouth"), l.only = names(one, "only");
        const cJSON* m;
        cJSON_ArrayForEach(m, get(one, "motions")) {
            auto w = kWhat.find(str(m, "what"));
            if (w == kWhat.end() || l.motions.size() >= kMostMotions) return no("layer " + l.name + ": a motion is not right");
            Motion x;
            x.what = w->second;
            if (const std::string with = str(m, "with"); !with.empty()) x.with = canonical(with);
            x.amount = real(m, "amount", 0, -4096, 4096);
            x.hz = real(m, "hz", 0, 0, 30);
            x.phase = real(m, "phase", 0, -100, 100);
            l.motions.push_back(x);
        }
        if (const cJSON* s = get(one, "spring")) {
            l.spring = cJSON_IsNumber(s) ? std::clamp(float(s->valuedouble), 0.f, 900.f) : real(s, "stiffness", 90, 0, 900);
            l.damping = real(s, "damping", 6, .2f, 60), l.follow = real(s, "follow", 1, 0, 3), l.swing = real(s, "limit", 40, 1, 180);
        }
        if (const cJSON* b = get(one, "bend")) {
            l.bend = cJSON_IsNumber(b) ? std::clamp(float(b->valuedouble), -90.f, 90.f) : real(b, "amount", 0, -90, 90);
            l.bendHz = real(b, "hz", .3f, 0, 30);
            if (const std::string with = str(b, "with"); !with.empty()) l.bendWith = canonical(with);
        }
        l.depth = real(one, "depth", 0, -400, 400);
        out.layers.push_back(l);
    }
    auto layerOf = [&](const std::string& name) {
        for (size_t i = 0; i < out.layers.size(); i++)
            if (!name.empty() && out.layers[i].name == name) return int(i);
        return -1;
    };
    cJSON_ArrayForEach(one, get(j, "clips")) {
        if (!one->string || out.clips.size() >= kMostAnimations) break;
        KeyClip c;
        c.name = one->string;
        const std::string with = str(one, "with");
        c.with = canonical(with.empty() ? c.name : with);
        c.seconds = real(one, "seconds", 1, .05f, 60), c.blend = real(one, "blend", .18f, 0, 3);
        c.priority = int(real(one, "priority", 0, -100, 100));
        c.loop = cJSON_IsTrue(get(one, "loop")), c.hold = cJSON_IsTrue(get(one, "hold"));
        const cJSON *t, *k;
        cJSON_ArrayForEach(t, get(one, "tracks")) {
            Track track;
            auto w = kWhat.find(str(t, "what"));
            track.layer = layerOf(str(t, "layer"));
            if (track.layer < 0 || w == kWhat.end() || c.tracks.size() >= kMostLayers) return no("clip " + c.name + ": a track is not right");
            track.what = w->second;
            cJSON_ArrayForEach(k, get(t, "keys")) {  // [seconds, value, "ease"]
                const cJSON *at = cJSON_GetArrayItem(k, 0), *value = cJSON_GetArrayItem(k, 1), *ease = cJSON_GetArrayItem(k, 2);
                static const std::map<std::string, Ease> kinds{{"linear", Ease::Linear}, {"smooth", Ease::Smooth}, {"in", Ease::In}, {"out", Ease::Out}, {"back", Ease::Back}, {"bounce", Ease::Bounce}, {"hold", Ease::Hold}};
                if (!cJSON_IsNumber(at) || !cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) || track.keys.size() >= 64) return no("clip " + c.name + ": keys are [seconds, value]");
                auto e = kinds.find(cJSON_IsString(ease) ? ease->valuestring : "smooth");
                if (e == kinds.end() || (!track.keys.empty() && float(at->valuedouble) <= track.keys.back().at)) return no("clip " + c.name + ": the keys' order or ease");
                track.keys.push_back({float(at->valuedouble), std::clamp(float(value->valuedouble), -8192.f, 8192.f), e->second});
            }
            c.tracks.push_back(track);
        }
        out.clips.push_back(c);
    }
    cJSON_ArrayForEach(one, get(j, "particles")) {
        if (out.emitters.size() >= 12) return no("too many particles");
        Emitter e;
        if (const std::string s = str(one, "shape"); !s.empty()) e.shape = s;
        e.file = str(one, "image");
        if (!e.file.empty() && !fine(e.file)) return no("particles: " + e.file + " is not in the folder");
        static const char* const shapes[] = {"spark", "heart", "note", "bubble", "star", "leaf", "z"};
        if (e.file.empty() && std::find(std::begin(shapes), std::end(shapes), e.shape) == std::end(shapes)) return no("particles: " + e.shape);
        if (const std::string with = str(one, "with"); !with.empty()) e.with = canonical(with);
        e.rate = real(one, "rate", 4, 0, 40), e.life = real(one, "life", 1.4f, .1f, 10), e.size = real(one, "size", 18, 1, 400);
        e.x = real(one, "x", out.width / 2, -8192, 8192), e.y = real(one, "y", 0, -8192, 8192), e.spread = real(one, "spread", 40, 0, 4096);
        e.speedX = real(one, "speed_x", 0, -4096, 4096), e.speedY = real(one, "speed_y", -60, -4096, 4096);
        e.gravity = real(one, "gravity", 0, -4096, 4096), e.turn = real(one, "turn", 0, -720, 720);
        e.layer = layerOf(str(one, "layer"));
        if (const std::string c = str(one, "color"); c.size() == 7 && std::sscanf(c.c_str(), "#%2x%2x%2x", &r, &g, &b) == 3) e.r = float(r) / 255, e.g = float(g) / 255, e.b = float(b) / 255;
        out.emitters.push_back(e);
    }
    if (out.layers.empty() && out.animations.empty() && out.model.empty())  // no list: the files' names say it
        for (const std::string& f : listFolder(folder, false)) {
            const std::string e = ending(f), base = f.substr(0, f.size() - std::min(f.size(), e.size() + 1));
            if ((e != "mp4" && e != "gif" && !isPicture(e)) || base == "preview" || !plainName(f) || out.animations.size() >= kMostAnimations) continue;
            Animation a;
            a.kind = e == "mp4" ? Animation::Kind::Video : e == "gif" ? Animation::Kind::Gif : Animation::Kind::Pictures;
            a.files = {f};
            a.matte = usual;
            if (e == "mp4" && !get(j, "matte")) a.matte.kind = media::Matte::Kind::Border;
            out.animations.emplace(canonical(base), a);
        }
    if (!out.ready()) return no("it has no animations and no layers");
    return true;
}

void Cast::scan(const std::string& folder, bool fromUser) {
    for (const std::string& name : listFolder(folder, true)) {
        Pack p;
        std::string error;
        if (!plainName(name) || !loadPack(folder + "/" + name, p, error)) {
            problems.push_back(name + ": " + (error.empty() ? "the folder's name" : error));
            continue;
        }
        p.fromUser = fromUser;
        const int old = find(p.id);
        if (old >= 0) packs[size_t(old)] = p;
        else packs.push_back(p);
    }
}

int Cast::find(const std::string& id) const {
    for (size_t i = 0; i < packs.size(); i++)
        if (packs[i].id == id) return int(i);
    return -1;
}
}  // namespace mnx::avatar
