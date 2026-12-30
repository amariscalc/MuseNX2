// MuseNX2 — SPDX-License-Identifier: MIT
#include "core/zip.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <set>

#include "stb_image.h"

namespace mnx {
namespace {
uint32_t crc(const uint8_t* p, size_t n) {
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    uint32_t c = ~0u;
    while (n--) c = table[(c ^ *p++) & 255] ^ (c >> 8);
    return ~c;
}
uint32_t get(const uint8_t* p, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= uint32_t(p[i]) << (8 * i);
    return v;
}
void put(std::vector<uint8_t>& out, uint32_t v, int n) {
    for (int i = 0; i < n; i++) out.push_back(uint8_t(v >> (8 * i)));
}
struct Entry {
    std::string name;
    uint32_t method, crc, packed, size, at;
};
}  // namespace

bool isFile(const std::string& path) {
    struct stat s;
    return stat(path.c_str(), &s) == 0 && S_ISREG(s.st_mode);
}
bool isFolder(const std::string& path) {
    struct stat s;
    return stat(path.c_str(), &s) == 0 && S_ISDIR(s.st_mode);
}
bool copyFile(const std::string& from, const std::string& to) {
    FILE *a = std::fopen(from.c_str(), "rb"), *b = a ? std::fopen(to.c_str(), "wb") : nullptr;
    char d[16384];
    bool ok = a && b;
    for (size_t n; ok && (n = std::fread(d, 1, sizeof d, a)) > 0;) ok = std::fwrite(d, 1, n, b) == n;
    if (a) std::fclose(a);
    if (b) ok = std::fclose(b) == 0 && ok;
    return ok;
}
size_t fileSize(const std::string& path) {
    struct stat s;
    return stat(path.c_str(), &s) == 0 ? size_t(s.st_size) : 0;
}

std::vector<std::string> listFolder(const std::string& folder, bool folders) {
    std::vector<std::string> out;
    if (DIR* d = opendir(folder.c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            if (name[0] != '.' && (folders ? isFolder(folder + "/" + name) : isFile(folder + "/" + name))) out.push_back(name);
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool readFile(const std::string& path, std::vector<uint8_t>& out, size_t most) {
    const size_t size = fileSize(path);
    FILE* f = size && size <= most ? std::fopen(path.c_str(), "rb") : nullptr;
    if (!f) return false;
    out.resize(size);
    const bool ok = std::fread(out.data(), 1, size, f) == size;
    std::fclose(f);
    return ok;
}

void removeFolder(const std::string& folder) {
    if (folder.size() < 4) return;
    for (const std::string& sub : listFolder(folder, true)) {
        for (const std::string& f : listFolder(folder + "/" + sub, false)) std::remove((folder + "/" + sub + "/" + f).c_str());
        ::rmdir((folder + "/" + sub).c_str());
    }
    for (const std::string& f : listFolder(folder, false)) std::remove((folder + "/" + f).c_str());
    ::rmdir(folder.c_str());
}

bool plainName(const std::string& name) {
    if (name.empty() || name.size() > 64 || name[0] == '.' || name.back() == '.') return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(uint8_t(c)) || std::strchr(" ._-()", c); });
}

bool unzip(const std::string& path, const std::string& folder, const ZipLimits& limits, std::string& error) {
    auto no = [&](const char* why) {
        error = why;
        return false;
    };
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return no("the ZIP cannot be read");
    struct Close {
        FILE* f;
        ~Close() { std::fclose(f); }
    } close{f};
    const size_t size = fileSize(path);
    if (size < 22 || size > limits.all) return no("the ZIP is too big, or empty");
    std::vector<uint8_t> tail(std::min<size_t>(size, 22 + 65535));
    if (std::fseek(f, -long(tail.size()), SEEK_END) != 0 || std::fread(tail.data(), 1, tail.size(), f) != tail.size()) return no("the ZIP cannot be read");
    long end = -1;
    for (long i = long(tail.size()) - 22; i >= 0 && end < 0; i--)
        if (get(&tail[size_t(i)], 4) == 0x06054b50) end = i;
    if (end < 0) return no("it is not a ZIP");
    const size_t count = get(&tail[size_t(end) + 10], 2), bytes = get(&tail[size_t(end) + 12], 4), at = get(&tail[size_t(end) + 16], 4);
    if (count > limits.files || bytes > 4u << 20 || at + bytes > size) return no("the ZIP has too many files, or is damaged");
    std::vector<uint8_t> list(bytes);
    if (std::fseek(f, long(at), SEEK_SET) != 0 || std::fread(list.data(), 1, bytes, f) != bytes) return no("the ZIP is damaged");
    std::vector<Entry> entries;
    size_t p = 0, whole = 0;
    std::set<std::string> seen;
    for (size_t i = 0; i < count; i++) {
        if (p + 46 > bytes || get(&list[p], 4) != 0x02014b50) return no("the ZIP is damaged");
        const size_t name = get(&list[p + 28], 2), more = name + get(&list[p + 30], 2) + get(&list[p + 32], 2);
        if (p + 46 + more > bytes) return no("the ZIP is damaged");
        Entry e{std::string(reinterpret_cast<char*>(&list[p + 46]), name), get(&list[p + 10], 2), get(&list[p + 16], 4), get(&list[p + 20], 4), get(&list[p + 24], 4), get(&list[p + 42], 4)};
        const bool secret = get(&list[p + 8], 2) & 1;
        p += 46 + more;
        if (e.name.empty() || e.name.back() == '/' || e.name.rfind("__MACOSX", 0) == 0) continue;
        if (secret) return no("the ZIP has a password");
        if (e.size > limits.each || (whole += e.size) > limits.all) return no("what the ZIP has inside is too big");
        entries.push_back(e);
    }
    // A single folder around everything says nothing.
    std::string top;
    for (size_t i = 0; i < entries.size(); i++) {
        const std::string first = entries[i].name.substr(0, entries[i].name.find('/') == std::string::npos ? 0 : entries[i].name.find('/') + 1);
        if (!i) top = first;
        if (first != top) top.clear();
    }
    if (entries.empty()) return no("the ZIP is empty");
    if (top == "actions/") top.clear();
    for (const Entry& e : entries) {
        const std::string name = e.name.substr(top.size());
        const size_t slash = name.find('/');
        const std::string sub = slash == std::string::npos ? "" : name.substr(0, slash), file = slash == std::string::npos ? name : name.substr(slash + 1);
        if (file.empty() || file[0] == '.') continue;
        if (!plainName(file) || (!sub.empty() && !plainName(sub)) || !seen.insert(name).second) return no("the ZIP has a file with a name that is not right");
        uint8_t head[30];
        if (std::fseek(f, long(e.at), SEEK_SET) != 0 || std::fread(head, 1, 30, f) != 30 || get(head, 4) != 0x04034b50 ||
            std::fseek(f, long(get(head + 26, 2) + get(head + 28, 2)), SEEK_CUR) != 0 || e.packed > size)
            return no("the ZIP is damaged");
        std::vector<uint8_t> packed(e.packed), data;
        if (std::fread(packed.data(), 1, packed.size(), f) != packed.size()) return no("the ZIP is cut");
        if (e.method == 0 && e.packed == e.size) {
            data.swap(packed);
        } else if (e.method == 8) {
            data.resize(e.size);
            const int n = stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(data.data()), int(data.size()), reinterpret_cast<const char*>(packed.data()), int(packed.size()));
            if (n != int(e.size)) return no("the ZIP is damaged");
        } else {
            return no("the ZIP uses a compression that is not supported");
        }
        if (crc(data.data(), data.size()) != e.crc) return no("the ZIP is damaged");
        if (!sub.empty()) ::mkdir((folder + "/" + sub).c_str(), 0777);
        FILE* out = std::fopen((folder + "/" + name).c_str(), "wb");
        const bool ok = out && std::fwrite(data.data(), 1, data.size(), out) == data.size();
        if ((out && std::fclose(out) != 0) || !ok) return no("the card is full");
    }
    return true;
}

bool zipFolder(const std::string& folder, const std::string& path, std::string& error) {
    std::vector<std::string> names = listFolder(folder, false);
    for (const std::string& sub : listFolder(folder, true))
        for (const std::string& f : listFolder(folder + "/" + sub, false)) names.push_back(sub + "/" + f);
    FILE* out = names.empty() ? nullptr : std::fopen(path.c_str(), "wb");
    if (!out) return error = names.empty() ? "the folder is empty" : "it cannot be written", false;
    std::vector<uint8_t> list, data, head;
    uint32_t at = 0;
    bool ok = true;
    for (const std::string& name : names) {
        if (!readFile(folder + "/" + name, data, 64u << 20)) data.clear();
        const uint32_t sum = crc(data.data(), data.size()), size = uint32_t(data.size());
        auto common = [&](std::vector<uint8_t>& o) {  // version, flags, method, time, date (1980-01-01: the same folder gives the same file)
            put(o, 20, 2), put(o, 0x800, 2), put(o, 0, 2), put(o, 0, 2), put(o, 0x21, 2), put(o, sum, 4), put(o, size, 4), put(o, size, 4);
            put(o, uint32_t(name.size()), 2), put(o, 0, 2);
        };
        head.clear();
        put(head, 0x04034b50, 4);
        common(head);
        head.insert(head.end(), name.begin(), name.end());
        put(list, 0x02014b50, 4), put(list, 20, 2);
        common(list);
        put(list, 0, 2), put(list, 0, 2), put(list, 0, 2), put(list, 0, 4), put(list, at, 4);
        list.insert(list.end(), name.begin(), name.end());
        ok = ok && std::fwrite(head.data(), 1, head.size(), out) == head.size() && std::fwrite(data.data(), 1, data.size(), out) == data.size();
        at += uint32_t(head.size() + data.size());
    }
    const uint32_t bytes = uint32_t(list.size());
    put(list, 0x06054b50, 4), put(list, 0, 4), put(list, uint32_t(names.size()), 2), put(list, uint32_t(names.size()), 2), put(list, bytes, 4), put(list, at, 4), put(list, 0, 2);
    ok = ok && std::fwrite(list.data(), 1, list.size(), out) == list.size();
    ok = std::fclose(out) == 0 && ok;
    if (!ok) {
        std::remove(path.c_str());
        error = "the card is full";
    }
    return ok;
}
}  // namespace mnx
