// MuseNX2 — SPDX-License-Identifier: MIT
#include "core/ini.h"

#include <cstdio>
#include <cstdlib>

namespace mnx {
namespace {
constexpr size_t kMaxFile = 64 * 1024;

std::string trim(const std::string& s) {
    const char* blank = " \t\r\n";
    size_t a = s.find_first_not_of(blank);
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(blank) - a + 1);
}
}  // namespace

Ini Ini::parse(const std::string& text) {
    Ini ini;
    size_t start = text.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0;  // Notepad's BOM
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = trim(text.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq));
        if (!key.empty()) ini.values_[key] = trim(line.substr(eq + 1));
    }
    return ini;
}

bool Ini::load(const std::string& path, Ini& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string text;
    char buffer[1024];
    size_t n;
    while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0 && text.size() < kMaxFile) text.append(buffer, n);
    bool ok = !std::ferror(f);
    std::fclose(f);
    if (ok) out = parse(text);
    return ok;
}

std::string Ini::text() const {
    std::string s;
    for (const auto& [key, value] : values_) s += key + " = " + value + "\n";
    return s;
}

bool Ini::save(const std::string& path) const {
    const std::string next = path + ".new", body = text();
    FILE* f = std::fopen(next.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    ok = std::fclose(f) == 0 && ok;
    if (!ok) {
        std::remove(next.c_str());
        return false;
    }
#ifdef __SWITCH__
    std::remove(path.c_str());  // the console's rename does not replace a file
#endif
    return std::rename(next.c_str(), path.c_str()) == 0;
}

std::string Ini::get(const std::string& key, const std::string& fallback) const {
    auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}

int Ini::getInt(const std::string& key, int fallback, int low, int high) const {
    std::string s = get(key);
    char* end = nullptr;
    long v = std::strtol(s.c_str(), &end, 10);
    if (s.empty() || *end || v < low || v > high) return fallback;
    return int(v);
}

bool Ini::getBool(const std::string& key, bool fallback) const {
    std::string s = get(key);
    if (s == "1" || s == "true" || s == "yes" || s == "on") return true;
    if (s == "0" || s == "false" || s == "no" || s == "off") return false;
    return fallback;
}
}  // namespace mnx
