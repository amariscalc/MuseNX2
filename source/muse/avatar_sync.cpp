// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/avatar_sync.h"

#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/json.h"
#include "core/log.h"
#include "core/zip.h"
#include "media/picture.h"
#include "muse/wifi_transport.h"

namespace mnx::muse {
namespace {
constexpr char kIdentity[] = "/api/gadget/identity", kPrefix[] = "/api/gadget/identity/avatar?";
constexpr double kEvery = 15 * 60, kPending = 20, kFailed = 180;
constexpr size_t kMostClip = 8u << 20, kMostStill = 4u << 20;

// A name for a file, out of a path.
std::string slug(const std::string& s) {
    uint64_t h = 1469598103934665603ull;
    for (char c : s) h = (h ^ uint8_t(c)) * 1099511628211ull;
    char t[20];
    std::snprintf(t, sizeof t, "%016llx", (unsigned long long)h);
    return t;
}
std::string endingOf(const std::vector<uint8_t>& d) {
    if (d.size() > 12 && !std::memcmp(d.data(), "\x89PNG", 4)) return "png";
    if (d.size() > 12 && d[0] == 0xFF && d[1] == 0xD8) return "jpg";
    if (d.size() > 12 && !std::memcmp(d.data(), "GIF8", 4)) return "gif";
    if (d.size() > 12 && !std::memcmp(&d[4], "ftyp", 4)) return "mp4";
    return "";
}
}  // namespace

bool AvatarSync::parse(const std::string& json, std::string& revision, std::vector<Piece>& pieces) {
    Json j = parseJson(json);
    const cJSON* result = cJSON_GetObjectItemCaseSensitive(j.get(), "result");
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j.get(), "ok")) || !cJSON_IsObject(result)) return false;
    pieces.clear();
    char text[32];
    std::snprintf(text, sizeof text, "%.0f", std::max(0., num(result, "updated_ms")));
    revision = std::string("2:") + text;  // the 2: what 0.7.1 does with it; what was kept before is asked for again
    const cJSON* avatar = cJSON_GetObjectItemCaseSensitive(result, "avatar");
    std::string dark;
    auto url = [&](const cJSON* variants, std::string& out) {
        // The light one: its plain, white background is the one that comes out well.
        // choose() may prefer the dark one.
        std::string both[2];
        for (int i = 0; i < 2; i++) {
            const std::string one = str(variants, i ? "dark" : "light");
            const bool plain = std::all_of(one.begin(), one.end(), [](char c) { return c >= '!' && c <= '~' && c != '#' && c != '\\'; });
            if (one.rfind(kPrefix, 0) == 0 && one.size() < 1024 && plain) both[i] = one;
        }
        out = both[0].empty() ? both[1] : both[0];
        dark = both[0].empty() ? "" : both[1];
        return !out.empty();
    };
    std::string path;
    if (url(cJSON_GetObjectItemCaseSensitive(avatar, "image"), path)) pieces.push_back({"still", path, dark});
    const cJSON* videos = cJSON_GetObjectItemCaseSensitive(avatar, "video_variants");
    // The six that the SDK's own client knows (esp32/main/avatar_clip_refs.c); a Muse lists the ones that it has.
    for (const char* kind : {"idle", "waking", "working", "making_something", "waiting_for_subagents", "milestone_level_up"})
        if (url(cJSON_GetObjectItemCaseSensitive(videos, kind), path)) pieces.push_back({kind, path, dark});
    for (const Piece& p : pieces) revision += "|" + p.path;
    return true;
}

std::string AvatarSync::saved() const {
    std::vector<uint8_t> d;
    return readFile(folder_ + "/revision", d, 16384) ? std::string(d.begin(), d.end()) : "";
}

void AvatarSync::forget() {
    removeFolder(folder_);
    removeFolder(folder_ + "-new");
    left_.clear();
    busy_ = false;
    next_ = 0;
    state_ = "waits";
}

bool AvatarSync::update(WifiTransport* link, bool open, bool paired) {
    if (!paired) {  // its owner has gone, and it goes too
        const bool was = isFolder(folder_);
        if (was || wasPaired_) forget();
        wasPaired_ = false;
        return was;
    }
    wasPaired_ = true;
    if (!link || !open || busy_ || clock_.now() < next_) return false;
    const std::string to = folder_ + "-new";
    if (!left_.empty()) {
        const Piece& p = left_.front();
        // One that has not changed is not copied again: another name, or another picture, changes the whole revision.
        const auto had = had_.find(p.path);
        busy_ = link->fetchGadget("avatar:" + p.kind, p.path, to + "/" + p.kind + ".part", p.kind.rfind("still", 0) == 0 ? kMostStill : kMostClip, false,
                                  had != had_.end() && isFile(folder_ + "/raw-" + slug(p.path)) ? had->second : "");
    } else {
        ::mkdir(to.c_str(), 0777);
        busy_ = reading_ = link->fetchGadget("avatar:identity", kIdentity, to + "/identity.part", 256 * 1024, true);
        if (busy_) state_ = "asking";
    }
    if (!busy_) next_ = clock_.now() + 1;  // another copy goes first
    return false;
}

void AvatarSync::tags(const std::string& folder, bool write) {
    if (write) {
        if (FILE* f = std::fopen((folder + "/tags").c_str(), "wb")) {
            for (const auto& [path, tag] : tags_) std::fprintf(f, "%s\t%s\n", tag.c_str(), path.c_str());
            std::fclose(f);
        }
        return;
    }
    had_.clear();
    std::vector<uint8_t> d;
    if (!readFile(folder + "/tags", d, 65536)) return;
    std::string tag, path, *into = &tag;
    for (uint8_t c : d) {
        if (c == '\t') into = &path;
        else if (c == '\n') had_[path] = tag, tag.clear(), path.clear(), into = &tag;
        else *into += char(c);
    }
}

bool AvatarSync::done(const std::string&, const std::string& to, const std::string& given, const std::string& tag) {
    std::string error = given;
    if (!reading_ && !left_.empty()) {
        const std::string &path = left_.front().path, raw = "/raw-" + slug(path);
        if (error == "the same") {  // the one that is kept serves
            error = copyFile(folder_ + raw, to) ? "" : "the copy that was kept cannot be read";
            if (error.empty()) tags_[path] = had_[path], kept_++;
        } else if (error.empty() && tag.size() > 2 && tag[0] == '"' && tag.size() < 200 && tag.find_first_of("\t\n") == std::string::npos) tags_[path] = tag;  // a strong one
        else if (error.empty()) tags_.erase(path);
        if (error.empty() && tags_.count(path)) copyFile(to, folder_ + "-new" + raw);
    }
    busy_ = false;
    const bool identity = reading_;
    reading_ = false;
    if (!error.empty()) {
        std::remove(to.c_str());
        state_ = error == "pending" ? "Muse is making it" : error;
        // A clip that is missing is left out; the rest may still be a character.
        if (!identity && error != "pending" && tries_ >= 2 && !left_.empty()) {
            const bool still = left_.front().kind == "still-dark";
            tries_ = 0, left_.erase(left_.begin());
            if (still) choose();
            return left_.empty() && commit();
        }
        tries_++;
        if (tries_ > 12) tries_ = 0, left_.clear();
        next_ = clock_.now() + (error == "pending" ? kPending : identity ? kFailed : 3);
        return false;
    }
    tries_ = 0;
    if (!identity) {
        const bool still = left_.front().kind == "still-dark";
        left_.erase(left_.begin());
        if (still) choose();
        return left_.empty() && commit();
    }
    std::vector<uint8_t> d;
    readFile(to, d, 256 * 1024);
    std::remove(to.c_str());
    next_ = clock_.now() + kEvery;
    if (!parse(std::string(d.begin(), d.end()), revision_, all_) || all_.empty()) return state_ = "this Muse gives no avatar", false;
    if (revision_ == saved() && isFolder(folder_)) return state_ = "up to date", false;
    left_ = all_;
    tags_.clear();
    tags(folder_, false);
    if (all_[0].kind == "still" && !all_[0].dark.empty()) left_.insert(left_.begin() + 1, {"still-dark", all_[0].dark, ""});
    next_ = 0;
    state_ = "downloading";
    return false;
}

void AvatarSync::choose() {
    const std::string light = folder_ + "-new/still.part", dark = folder_ + "-new/still-dark.part";
    media::Picture a, b;
    std::string e;
    const bool one = media::loadPicture(light, a, e), other = media::loadPicture(dark, b, e);
    const float white = one ? media::alike(a) : 1, black = other ? media::alike(b) : 1;
    // On white it has its whole outline, so a little of white in it is not enough to change.
    const bool change = other && white > .06f && black < white * .6f;
    logf("avatar: %.0f %% of it is like the white behind it, %.0f %% like the black: %s", double(white) * 100, double(black) * 100, change ? "black" : "white");
    if (!change) return void(std::remove(dark.c_str()));
    std::remove(light.c_str());
    std::rename(dark.c_str(), light.c_str());
    for (Piece& p : left_)
        if (!p.dark.empty()) p.path = p.dark;
}

bool AvatarSync::commit() {
    const std::string fresh = folder_ + "-new";
    std::string animations;
    bool idle = false;
    std::string still;
    for (const Piece& p : all_) {
        std::vector<uint8_t> d;
        const std::string part = fresh + "/" + p.kind + ".part";
        if (!readFile(part, d, kMostClip)) continue;
        const std::string e = endingOf(d), file = p.kind + "." + e;
        if (e.empty() || (p.kind != "still" && e != "mp4")) {
            std::remove(part.c_str());
            continue;
        }
        std::remove((fresh + "/" + file).c_str());
        if (std::rename(part.c_str(), (fresh + "/" + file).c_str()) != 0) continue;
        if (p.kind == "still") still = file;
        idle |= p.kind == "idle";
        const char* name = p.kind == "still" ? "still" : p.kind == "waking" ? "connecting" : p.kind == "working" ? "thinking" : p.kind == "making_something" ? "making" : p.kind == "waiting_for_subagents" ? "waiting" : p.kind == "milestone_level_up" ? "milestone" : "idle";
        animations += std::string(animations.empty() ? "" : ",\n  ") + "\"" + name + "\": \"" + file + "\"";
    }
    next_ = clock_.now() + kEvery;
    if (animations.empty()) return state_ = "its files are not of a kind that this device shows", false;
    if (!idle && !still.empty()) animations += ",\n  \"idle\": \"" + still + "\"";
    auto write = [&](const char* name, const std::string& s) {
        FILE* f = std::fopen((fresh + "/" + name).c_str(), "wb");
        const bool ok = f && std::fwrite(s.data(), 1, s.size(), f) == s.size();
        return f && std::fclose(f) == 0 && ok;
    };
    const std::string json = "{\"format\": 1, \"name\": {\"es\": \"Muse original\", \"en\": \"Original Muse\"}, \"author\": \"Meta\", \"license\": \"Only for its owner's devices\",\n"
                             " \"text\": {\"es\": \"El aspecto de tu Muse, descargado de tu cuenta\", \"en\": \"Your Muse's own look, from your account\"},\n \"matte\": \"border\", \"trim\": true, \"scale\": 1.1"
                             + (still.empty() || still == "still.gif" ? "" : ", \"preview\": \"" + still + "\"") + ",\n \"animations\": {\n  " + animations + "}}\n";
    if (!write("avatar.json", json) || !write("revision", revision_)) return state_ = "the card is full", false;
    tags(fresh, true);
    removeFolder(folder_);
    if (std::rename(fresh.c_str(), folder_.c_str()) != 0) return state_ = "it could not be saved", false;
    state_ = "up to date";
    logf("avatar: Muse's own look has been copied, %d pieces", int(all_.size()));
    return true;
}
}  // namespace mnx::muse
