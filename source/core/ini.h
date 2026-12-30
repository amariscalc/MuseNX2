// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>

namespace mnx {
// key = value lines; '#' and ';' start a comment line. No sections.
class Ini {
public:
    static Ini parse(const std::string& text);
    static bool load(const std::string& path, Ini& out);
    // Writes beside the file and renames, so that a power cut never leaves half a file.
    bool save(const std::string& path) const;

    std::string get(const std::string& key, const std::string& fallback = "") const;
    int getInt(const std::string& key, int fallback, int low, int high) const;
    bool getBool(const std::string& key, bool fallback) const;
    void set(const std::string& key, const std::string& value) { values_[key] = value; }
    const std::map<std::string, std::string>& all() const { return values_; }
    std::string text() const;

private:
    std::map<std::string, std::string> values_;
};
}  // namespace mnx
