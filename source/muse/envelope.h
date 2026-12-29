// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "muse/noise.h"

namespace mnx::muse {
// The messages inside a Noise session (the SDK's noise/framing.py and noise/envelope.py): protobuf by hand, as there.
enum class Service { Daemon = 0, Gadget = 6 };

struct Frame {
    enum class Kind { None, Response, Body, Reset } kind = Kind::None;
    int64_t stream = 0;
    int status = 0;  // of a response, or a reset's code
    Bytes body;
    bool end = false;
    std::string reason;
    std::vector<std::pair<std::string, std::string>> headers;  // of a response
    std::string header(const std::string& name) const;         // any case; empty if it is not there
};

struct RequestOut {
    std::string verb, path;
    std::vector<std::pair<std::string, std::string>> headers;
    Bytes body;
    bool end = true;
};

Bytes encodeRequest(Service service, int64_t stream, const RequestOut& request);
Bytes encodeBody(Service service, int64_t stream, const Bytes& data, bool end);
Bytes encodeReset(Service service, int64_t stream);
bool decodeResponse(const Bytes& data, Frame& out);  // false: malformed, and the session ends

// Splits a message into the pieces that fit a Noise message, and puts them together again.
constexpr size_t kPiece = 65489, kMostPieces = 256, kMostAssemblies = 16, kMostMessage = 16 * 1024 * 1024;
std::vector<Bytes> split(const Bytes& message, int64_t id);
class Assembler {
public:
    enum class Result { Done, More, Bad };
    Result add(const Bytes& piece, double now, Bytes& out);

private:
    struct Pending {
        std::map<uint32_t, Bytes> pieces;
        uint32_t total;
        size_t bytes;
        double since;
    };
    std::map<int64_t, Pending> pending_;
    bool bad_ = false;
};

// The control stream: a little-endian length and that many bytes of JSON.
class JsonSplitter {
public:
    static constexpr size_t kMost = 4 * 1024 * 1024;
    bool add(const Bytes& data, std::vector<std::string>& out);  // false: a length over the limit
    static Bytes pack(const std::string& json);

private:
    Bytes buffer_;
};
}  // namespace mnx::muse
