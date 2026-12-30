// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
#include <cstdint>
#include <string>

namespace mnx::rooms {
// The weather that there is outside, for the rooms that show it.
struct Sky {
    enum class Kind { Clear, Clouds, Fog, Rain, Snow, Storm } kind = Kind::Clear;
    float much = 0;             // 0 to 1
    bool real = false;          // it comes from the weather service; otherwise MuseNX2 makes it up
    float degrees = 0;          // Celsius, of a real one
    bool falls() const { return kind == Kind::Rain || kind == Kind::Snow || kind == Kind::Storm; }
};

// The codes of the World Meteorological Organization, as Open-Meteo's documents list them.
inline Sky skyOf(int code) {
    using K = Sky::Kind;
    auto is = [](K k, float m) { Sky s; s.kind = k, s.much = m; return s; };
    if (code <= 1) return is(K::Clear, 0);
    if (code <= 3) return is(K::Clouds, code == 2 ? .5f : 1);
    if (code == 45 || code == 48) return is(K::Fog, .8f);
    if (code >= 51 && code <= 57) return is(K::Rain, .35f);
    if (code == 61 || code == 66 || code == 80) return is(K::Rain, .45f);
    if (code == 63 || code == 81) return is(K::Rain, .7f);
    if (code == 65 || code == 67 || code == 82) return is(K::Rain, 1);
    if (code == 71 || code == 77 || code == 85) return is(K::Snow, .45f);
    if (code == 73) return is(K::Snow, .7f);
    if (code == 75 || code == 86) return is(K::Snow, 1);
    if (code >= 95 && code <= 99) return is(K::Storm, 1);
    return {};
}

// A made-up weather that changes every two hours and is the same for whoever looks at the same time.
inline Sky madeUp(int64_t day, double hour, int month) {
    const auto part = [](double v) { return v - std::floor(v); };
    const double turn = std::floor(hour / 2) + double(day) * 12, a = part(std::sin(turn * 12.9898) * 43758.5453), b = part(std::sin(turn * 78.233) * 12543.123);
    Sky s;
    const bool cold = month == 12 || month <= 2;
    if (a < .45) s.kind = Sky::Kind::Clear;
    else if (a < .65) s.kind = Sky::Kind::Clouds;
    else if (a < .72) s.kind = Sky::Kind::Fog;
    else if (a < .95) s.kind = cold && b > .4 ? Sky::Kind::Snow : Sky::Kind::Rain;
    else s.kind = Sky::Kind::Storm;
    s.much = s.kind == Sky::Kind::Clear ? 0 : float(.4 + .6 * b);
    return s;
}
}  // namespace mnx::rooms
