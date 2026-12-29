// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "network/tls.h"

namespace mnx::net {
using Headers = std::vector<std::pair<std::string, std::string>>;

struct Url {
    std::string host, path;
    int port = 443;
    static bool parse(const std::string& text, Url& out);  // https only
};

struct Response {
    int status = 0;
    Headers headers;
    std::string body;
    std::string header(const std::string& name) const;  // any case; empty if it is not there
    double retryAfter() const;                          // seconds; -1 without one
};

enum class HttpResult {
    Ok,       // an answer came, whatever its status
    NotSent,  // the server never had the whole request
    NoAnswer, // it may have had it
};

// One request, one connection. Redirects are given back as they come: a credential never follows one.
HttpResult request(const Trust& trust, const std::string& method, const std::string& url, const Headers& headers,
                   const std::string& body, double seconds, const std::atomic<bool>* cancel, Response& out, std::string& error);

// Reads the status line and the headers; what came after them stays in `rest`.
bool readHead(TlsStream& stream, double seconds, const std::atomic<bool>* cancel, Response& out, std::string& rest);
std::string buildHead(const std::string& method, const Url& url, const Headers& headers);
}  // namespace mnx::net
