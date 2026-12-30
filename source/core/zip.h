// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace mnx {
// ZIP files, to bring in and take out avatars and rooms. Only plain names inside one folder go through, and the sizes
// have limits, because these files come from anywhere.
struct ZipLimits {
    size_t files = 600, each = 64u << 20, all = 256u << 20;
};
// Extracts to `folder`, which must be there and empty. A folder that holds everything inside the ZIP is left out.
bool unzip(const std::string& path, const std::string& folder, const ZipLimits& limits, std::string& error);
// Writes the files of `folder` (and of one more level) without compressing: videos and PNG are already small.
bool zipFolder(const std::string& folder, const std::string& path, std::string& error);

// Small helpers for folders.
bool isFile(const std::string& path);
bool isFolder(const std::string& path);
bool copyFile(const std::string& from, const std::string& to);
size_t fileSize(const std::string& path);
std::vector<std::string> listFolder(const std::string& folder, bool folders);  // names, in order; none begins with a dot
bool readFile(const std::string& path, std::vector<uint8_t>& out, size_t most);
void removeFolder(const std::string& folder);  // with what it has inside, two levels at most
bool plainName(const std::string& name);       // letters, digits and a few signs: good for a file on any card
}  // namespace mnx
