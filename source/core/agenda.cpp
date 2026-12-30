// MuseNX2 — SPDX-License-Identifier: MIT
#include "core/agenda.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/json.h"
#include "core/zip.h"

namespace mnx {
namespace {
const cJSON* get(const cJSON* o, const char* k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
double number(const cJSON* o, const char* k, double usual, double low, double high) {
    const cJSON* v = get(o, k);
    return cJSON_IsNumber(v) && std::isfinite(v->valuedouble) ? std::clamp(v->valuedouble, low, high) : usual;
}
}  // namespace

bool Agenda::load(const std::string& path) {
    std::vector<uint8_t> d;
    if (!isFile(path)) std::rename((path + ".new").c_str(), path.c_str());
    if (!readFile(path, d, 200000)) return false;
    const Json j = parseJson(std::string(d.begin(), d.end()));
    if (!j) return false;
    alarms.clear(), notes.clear(), timers.clear();
    const cJSON* e;
    cJSON_ArrayForEach(e, get(j.get(), "alarms")) {
        Alarm a;
        a.hour = int(number(e, "hour", 8, 0, 23)), a.minute = int(number(e, "minute", 0, 0, 59)), a.days = unsigned(number(e, "days", 127, 0, 127)), a.on = !cJSON_IsFalse(get(e, "on")), a.text = str(e, "text").substr(0, 200), a.rang = (long long)number(e, "rang", 0, 0, 99999999);
        if (alarms.size() < kMostAlarms) alarms.push_back(a);
    }
    cJSON_ArrayForEach(e, get(j.get(), "notes")) {
        Note n;
        n.text = str(e, "text").substr(0, 400), n.at = number(e, "at", 0, 0, 1e11), n.done = cJSON_IsTrue(get(e, "done")), n.told = cJSON_IsTrue(get(e, "told"));
        if (notes.size() < kMostNotes && !n.text.empty()) notes.push_back(n);
    }
    workMinutes = int(number(j.get(), "work", 25, 5, 90)), restMinutes = int(number(j.get(), "rest", 5, 1, 30));
    first_ = true;
    return true;
}

bool Agenda::save(const std::string& path) const {
    Json j = newObject();
    cJSON_AddNumberToObject(j.get(), "format", 1), cJSON_AddNumberToObject(j.get(), "work", workMinutes), cJSON_AddNumberToObject(j.get(), "rest", restMinutes);
    cJSON *a = cJSON_AddArrayToObject(j.get(), "alarms"), *n = cJSON_AddArrayToObject(j.get(), "notes");
    for (const Alarm& k : alarms) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddItemToArray(a, o);
        cJSON_AddNumberToObject(o, "hour", k.hour), cJSON_AddNumberToObject(o, "minute", k.minute), cJSON_AddNumberToObject(o, "days", k.days), cJSON_AddBoolToObject(o, "on", k.on), cJSON_AddStringToObject(o, "text", k.text.c_str()), cJSON_AddNumberToObject(o, "rang", double(k.rang));
    }
    for (const Note& k : notes) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddItemToArray(n, o);
        cJSON_AddStringToObject(o, "text", k.text.c_str()), cJSON_AddNumberToObject(o, "at", k.at), cJSON_AddBoolToObject(o, "done", k.done), cJSON_AddBoolToObject(o, "told", k.told);
    }
    const std::string body = text(j.get()), next = path + ".new";
    FILE* f = std::fopen(next.c_str(), "wb");
    if (!f) return false;
    const bool good = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    if (std::fclose(f) || !good) return std::remove(next.c_str()), false;
#ifdef __SWITCH__
    std::remove(path.c_str());
#endif
    return std::rename(next.c_str(), path.c_str()) == 0;
}

void Agenda::focus(bool on) {
    focus_ = on ? Focus::Work : Focus::Off;
    left_ = on ? workMinutes * 60 : 0, rounds_ = 0;
}

std::vector<Agenda::Said> Agenda::update(double now, int year, int month, int day, int weekday, int hour, int minute, double passed) {
    std::vector<Said> out;
    const long long today = year * 10000LL + month * 100 + day;
    for (Alarm& a : alarms) {
        const int since = (hour * 60 + minute) - (a.hour * 60 + a.minute);
        if (!a.on || a.rang == today || (a.days && !(a.days >> weekday & 1)) || since < 0) continue;
        // One of some minutes ago is told, late, if the program has just opened; an older one is let go.
        if (since > 0 && !(first_ && since <= 30)) {
            if (first_ || since > 1) {
                if (first_) a.rang = today, changed = true;
                continue;
            }
        }
        a.rang = today, changed = true;
        if (!a.days) a.on = false;
        out.push_back({Said::Kind::Alarm, a.text, first_ && since > 1});
    }
    for (Note& n : notes)
        if (!n.done && !n.told && n.at > 0 && now >= n.at) n.told = changed = true, out.push_back({Said::Kind::Note, n.text, now - n.at > 120});
    for (Timer& t : timers)
        if (t.on && (t.left -= passed) <= 0) t.on = false, t.left = 0, out.push_back({Said::Kind::Timer, t.text, false});
    if (focus_ != Focus::Off && (left_ -= passed) <= 0) {
        const bool worked = focus_ == Focus::Work;
        if (worked) rounds_++;
        focus_ = worked ? Focus::Rest : Focus::Work;
        left_ = (worked ? rounds_ % 4 == 0 ? restMinutes * 3 : restMinutes : workMinutes) * 60;
        out.push_back({worked ? Said::Kind::Rest : Said::Kind::Work, "", false});
    }
    first_ = false;
    return out;
}
}  // namespace mnx
