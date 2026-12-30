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
#include "muse/wifi_transport.h"

namespace mnx::muse {
namespace {
constexpr char kIdentity[] = "/api/gadget/identity", kPrefix[] = "/api/gadget/identity/avatar?";
constexpr double kEvery = 15 * 60, kPending = 20, kFailed = 180;
constexpr size_t kMostClip = 8u << 20, kMostStill = 4u << 20;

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
    revision = text;
    const cJSON* avatar = cJSON_GetObjectItemCaseSensitive(result, "avatar");
    auto url = [&](const cJSON* variants, std::string& out) {
        // The light one: its plain, white background is the one that comes out well.
        for (const char* key : {"light", "dark"}) {
            out = str(variants, key);
            const bool plain = std::all_of(out.begin(), out.end(), [](char c) { return c >= '!' && c <= '~' && c != '#' && c != '\\'; });
            if (out.rfind(kPrefix, 0) == 0 && out.size() < 1024 && plain) return true;
        }
        return false;
    };
    std::string path;
    if (url(cJSON_GetObjectItemCaseSensitive(avatar, "image"), path)) pieces.push_back({"still", path});
    const cJSON* videos = cJSON_GetObjectItemCaseSensitive(avatar, "video_variants");
    // The six that the SDK's own client knows (esp32/main/avatar_clip_refs.c); a Muse lists the ones that it has.
    for (const char* kind : {"idle", "waking", "working", "making_something", "waiting_for_subagents", "milestone_level_up"})
        if (url(cJSON_GetObjectItemCaseSensitive(videos, kind), path)) pieces.push_back({kind, path});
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
        busy_ = link->fetchGadget("avatar:" + p.kind, p.path, to + "/" + p.kind + ".part", p.kind == "still" ? kMostStill : kMostClip, false);
    } else {
        ::mkdir(to.c_str(), 0777);
        busy_ = reading_ = link->fetchGadget("avatar:identity", kIdentity, to + "/identity.part", 256 * 1024, true);
        if (busy_) state_ = "asking";
    }
    if (!busy_) next_ = clock_.now() + 1;  // another copy goes first
    return false;
}

bool AvatarSync::done(const std::string&, const std::string& to, const std::string& error) {
    busy_ = false;
    const bool identity = reading_;
    reading_ = false;
    if (!error.empty()) {
        std::remove(to.c_str());
        state_ = error == "pending" ? "Muse is making it" : error;
        // A clip that is missing is left out; the rest may still be a character.
        if (!identity && error != "pending" && tries_ >= 2 && !left_.empty()) return tries_ = 0, left_.erase(left_.begin()), left_.empty() && commit();
        tries_++;
        if (tries_ > 12) tries_ = 0, left_.clear();
        next_ = clock_.now() + (error == "pending" ? kPending : identity ? kFailed : 3);
        return false;
    }
    tries_ = 0;
    if (!identity) {
        left_.erase(left_.begin());
        return left_.empty() && commit();
    }
    std::vector<uint8_t> d;
    readFile(to, d, 256 * 1024);
    std::remove(to.c_str());
    next_ = clock_.now() + kEvery;
    if (!parse(std::string(d.begin(), d.end()), revision_, all_) || all_.empty()) return state_ = "this Muse gives no avatar", false;
    if (revision_ == saved() && isFolder(folder_)) return state_ = "up to date", false;
    left_ = all_;
    next_ = 0;
    state_ = "downloading";
    return false;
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
    removeFolder(folder_);
    if (std::rename(fresh.c_str(), folder_.c_str()) != 0) return state_ = "it could not be saved", false;
    state_ = "up to date";
    logf("avatar: Muse's own look has been copied, %d pieces", int(all_.size()));
    return true;
}
}  // namespace mnx::muse
