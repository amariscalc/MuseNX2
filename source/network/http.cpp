// MuseNX2 — SPDX-License-Identifier: MIT
#include "network/http.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "core/version.h"

namespace mnx::net {
namespace {
constexpr size_t kMostHead = 32 * 1024, kMostBody = 1024 * 1024;

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool clean(const std::string& s) { return s.find_first_of("\r\n") == std::string::npos; }
}  // namespace

bool Url::parse(const std::string& text, Url& out) {
    const size_t scheme = text.compare(0, 8, "https://") == 0 ? 8 : text.compare(0, 6, "wss://") == 0 ? 6 : 0;
    if (!scheme || !clean(text)) return false;
    size_t slash = text.find('/', scheme);
    std::string host = text.substr(scheme, slash == std::string::npos ? std::string::npos : slash - scheme);
    out.path = slash == std::string::npos ? "/" : text.substr(slash);
    out.port = 443;
    size_t colon = host.find(':');
    if (colon != std::string::npos) {
        out.port = std::atoi(host.c_str() + colon + 1);
        host.resize(colon);
    }
    out.host = host;
    return !host.empty() && out.port > 0 && out.port < 65536 && host.find('@') == std::string::npos;
}

std::string Response::header(const std::string& name) const {
    for (const auto& h : headers)
        if (h.first == lower(name)) return h.second;
    return "";
}

double Response::retryAfter() const {
    const std::string s = header("retry-after");
    if (s.empty() || s.size() > 6 || !std::all_of(s.begin(), s.end(), [](char c) { return std::isdigit(uint8_t(c)); })) return -1;
    return std::min(86400, std::atoi(s.c_str()));
}

std::string buildHead(const std::string& method, const Url& url, const Headers& headers) {
    std::string s = method + " " + url.path + " HTTP/1.1\r\nHost: " + url.host + "\r\nUser-Agent: MuseNX2/" MUSENX2_VERSION " (Nintendo Switch 2 homebrew)\r\n";
    for (const auto& h : headers)
        if (clean(h.first) && clean(h.second)) s += h.first + ": " + h.second + "\r\n";
    return s + "\r\n";
}

bool readHead(TlsStream& stream, double seconds, const std::atomic<bool>* cancel, Response& out, std::string& rest) {
    const double end = monotonic() + seconds;
    std::string data;
    size_t stop;
    while ((stop = data.find("\r\n\r\n")) == std::string::npos) {
        uint8_t block[2048];
        if (data.size() > kMostHead || monotonic() > end || (cancel && *cancel)) return false;
        const int n = stream.read(block, sizeof block, 100);
        if (n < 0) return false;
        data.append(reinterpret_cast<char*>(block), size_t(n));
    }
    rest = data.substr(stop + 4);
    data.resize(stop);
    size_t line = data.find("\r\n");
    if (data.compare(0, 7, "HTTP/1.") != 0 || data.size() < 12) return false;
    out.status = std::atoi(data.c_str() + 9);
    while (line != std::string::npos) {
        const size_t from = line + 2;
        line = data.find("\r\n", from);
        const std::string one = data.substr(from, line == std::string::npos ? std::string::npos : line - from);
        const size_t colon = one.find(':');
        if (colon != std::string::npos) out.headers.push_back({lower(one.substr(0, colon)), trim(one.substr(colon + 1))});
    }
    return out.status >= 100 && out.status < 600;
}

HttpResult request(const Trust& trust, const std::string& method, const std::string& text, const Headers& headers,
                   const std::string& body, double seconds, const std::atomic<bool>* cancel, Response& out, std::string& error) {
    Url url;
    out = {};
    if (!Url::parse(text, url)) {
        error = "url";
        return HttpResult::NotSent;
    }
    const double end = monotonic() + seconds;
    TlsStream stream;
    if (!stream.open(url.host, url.port, trust, seconds, cancel, error)) return HttpResult::NotSent;
    Headers all = headers;
    all.push_back({"Connection", "close"});
    all.push_back({"Accept", "application/json"});
    if (method != "GET") all.push_back({"Content-Length", std::to_string(body.size())});
    if (!stream.write(buildHead(method, url, all) + body)) {
        error = "send";
        return HttpResult::NotSent;
    }
    auto none = [&](const char* why) {
        error = why;
        out.status = 0;
        return HttpResult::NoAnswer;
    };
    std::string data;
    do {  // 1xx answers come before the real one
        out = {};
        if (!readHead(stream, end - monotonic(), cancel, out, data)) return none("no answer");
    } while (out.status < 200);
    auto more = [&] {
        uint8_t block[4096];
        while (monotonic() < end && !(cancel && *cancel)) {
            const int n = stream.read(block, sizeof block, 100);
            if (n < 0) return false;
            if (n) {
                data.append(reinterpret_cast<char*>(block), size_t(n));
                return true;
            }
        }
        return false;
    };
    if (lower(out.header("transfer-encoding")).find("chunked") != std::string::npos) {
        for (;;) {
            size_t line;
            while ((line = data.find("\r\n")) == std::string::npos)
                if (data.size() > 100 || !more()) return none("body cut");
            char* stop = nullptr;
            const unsigned long size = std::strtoul(data.c_str(), &stop, 16);
            if (stop == data.c_str() || size > kMostBody || out.body.size() + size > kMostBody) return none("body");
            while (data.size() < line + 2 + size + 2)
                if (!more()) return none("body cut");
            if (!size) break;
            out.body.append(data, line + 2, size);
            data.erase(0, line + 2 + size + 2);
        }
    } else if (!out.header("content-length").empty()) {
        const unsigned long size = std::strtoul(out.header("content-length").c_str(), nullptr, 10);
        if (size > kMostBody) return none("body");
        while (data.size() < size)
            if (!more()) return none("body cut");
        out.body = data.substr(0, size);
    } else {
        while (data.size() <= kMostBody && more()) {
        }
        out.body = data.substr(0, kMostBody);
    }
    return HttpResult::Ok;
}
}  // namespace mnx::net
