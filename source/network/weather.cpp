// MuseNX2 — SPDX-License-Identifier: MIT
#include "network/weather.h"

#include <cmath>
#include <cstdio>

#include "core/json.h"
#include "core/log.h"
#include "network/http.h"
#include "platform/platform.h"

namespace mnx::net {
namespace {
constexpr size_t kMostAnswer = 64 * 1024;
}

std::string Weather::encoded(const std::string& s) {
    std::string out;
    char hex[4];
    for (const char c : s) {
        const auto b = static_cast<unsigned char>(c);
        if ((b >= '0' && b <= '9') || (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || b == '-' || b == '_' || b == '.' || b == '~') out += c;
        else std::snprintf(hex, sizeof hex, "%%%02X", unsigned(b)), out += hex;
    }
    return out;
}

bool Weather::parsePlace(const std::string& json, Place& out) {
    Json j = parseJson(json);
    const cJSON* first = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(j.get(), "results"), 0);
    const cJSON *la = cJSON_GetObjectItemCaseSensitive(first, "latitude"), *lo = cJSON_GetObjectItemCaseSensitive(first, "longitude");
    if (!cJSON_IsNumber(la) || !cJSON_IsNumber(lo) || std::fabs(la->valuedouble) > 90 || std::fabs(lo->valuedouble) > 180) return false;
    std::string name = str(first, "name");
    const std::string country = str(first, "country_code");
    if (name.empty() || name.size() > 80) return false;
    if (country.size() == 2) name += ", " + country;
    for (char& c : name)
        if (static_cast<unsigned char>(c) < ' ' || c == '=' || c == '#') c = ' ';
    out = {name, float(la->valuedouble), float(lo->valuedouble)};
    return true;
}

bool Weather::parseSky(const std::string& json, rooms::Sky& out) {
    Json j = parseJson(json);
    const cJSON* now = cJSON_GetObjectItemCaseSensitive(j.get(), "current");
    const cJSON *code = cJSON_GetObjectItemCaseSensitive(now, "weather_code"), *degrees = cJSON_GetObjectItemCaseSensitive(now, "temperature_2m");
    if (!cJSON_IsNumber(code) || code->valuedouble < 0 || code->valuedouble > 99) return false;
    out = rooms::skyOf(int(code->valuedouble));
    out.real = true;
    if (cJSON_IsNumber(degrees)) out.degrees = float(degrees->valuedouble);
    return true;
}

bool Weather::begin() {
    if (running_) return false;
    if (thread_) SDL_WaitThread(thread_, nullptr);
    running_ = true, cancel_ = false;
    thread_ = SDL_CreateThread([](void* me) {
        platform::enterWorker();
        static_cast<Weather*>(me)->run();
        return 0;
    }, "weather", this);
    if (!thread_) running_ = false;
    return thread_ != nullptr;
}

void Weather::stop() {
    cancel_ = true;
    if (thread_) SDL_WaitThread(thread_, nullptr);
    thread_ = nullptr;
}

void Weather::find(const std::string& town, const std::string& language) {
    if (running_) stop();
    searching_ = true;
    url_ = "https://geocoding-api.open-meteo.com/v1/search?name=" + encoded(town) + "&count=1&format=json&language=" + language;
    if (begin()) return;
    Lock lock(mutex_);
    searched_ = true, searchOk_ = false;
}

bool Weather::found(Place& out, bool& ok) {
    Lock lock(mutex_);
    if (!searched_) return false;
    searched_ = false;
    ok = searchOk_, out = place_;
    return true;
}

void Weather::update(bool wanted, const Place& place, double now) {
    if (!wanted || running_ || now < next_) return;
    char url[200];
    std::snprintf(url, sizeof url, "https://api.open-meteo.com/v1/forecast?latitude=%.1f&longitude=%.1f&current=temperature_2m,weather_code", double(place.latitude), double(place.longitude));
    url_ = url;
    searching_ = false;
    next_ = now + kAgain;  // run() has no clock of the main loop's: a good answer is known by its age
    if (has()) {
        Lock lock(mutex_);
        const double age = monotonic() - at_;
        if (age < kEvery) return void(next_ = now + kEvery - age);
    }
    begin();
}

void Weather::run() {
    Response answer;
    std::string error;
    const bool ok = request(trust_, "GET", url_, {{"Accept", "application/json"}}, "", 15, &cancel_, answer, error) == HttpResult::Ok && answer.status == 200 && answer.body.size() < kMostAnswer;
    Place place;
    rooms::Sky sky;
    const bool good = ok && (searching_ ? parsePlace(answer.body, place) : parseSky(answer.body, sky));
    logf("weather: %s", good ? searching_ ? "the town was found" : "it came" : error.empty() ? ("no answer that serves, HTTP " + std::to_string(answer.status)).c_str() : error.c_str());
    {
        Lock lock(mutex_);
        if (searching_) {
            searched_ = true, searchOk_ = good, place_ = place, at_ = -1e9;
        } else if (good) {
            sky_ = sky, at_ = monotonic();
        }
        state_ = good ? "it answers" : error.empty() ? "HTTP " + std::to_string(answer.status) : error;
    }
    running_ = false;
}

bool Weather::has() const {
    Lock lock(mutex_);
    return monotonic() - at_ < kOld;
}
rooms::Sky Weather::sky() const {
    Lock lock(mutex_);
    return sky_;
}
std::string Weather::state() const {
    Lock lock(mutex_);
    return state_;
}
}  // namespace mnx::net
