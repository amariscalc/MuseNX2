// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace mnx::net {
// Whom to believe, and nothing else: there is no way to turn the validation off.
struct Trust {
    std::string roots;  // PEM
    // Only the tests fill this: a name goes to another address, and its certificate is still checked against the name.
    std::map<std::string, std::pair<std::string, int>> routes;
    static bool load(const std::string& path, Trust& out);
};

struct TlsInfo {
    std::string address, version, cipher;
    double dnsMs = 0, connectMs = 0, handshakeMs = 0;
};

// A TLS 1.2 connection over a TCP socket. The certificate chain, its dates and the server's name are always checked.
// One thread uses it; `cancel` may be set by any other.
class TlsStream {
public:
    TlsStream();
    ~TlsStream();
    TlsStream(const TlsStream&) = delete;
    TlsStream& operator=(const TlsStream&) = delete;

    bool open(const std::string& host, int port, const Trust& trust, double seconds, const std::atomic<bool>* cancel,
              std::string& error);
    // Bytes read; 0 when none came in `ms`; -1 when the connection has ended.
    int read(uint8_t* out, size_t size, int ms);
    bool write(const uint8_t* data, size_t size, int ms = 15000);
    bool write(const std::string& s) { return write(reinterpret_cast<const uint8_t*>(s.data()), s.size()); }
    void close();
    const TlsInfo& info() const { return info_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    TlsInfo info_;
};

double monotonic();
std::string base64(const uint8_t* data, size_t size);
void sha256(const void* data, size_t size, uint8_t out[32]);
}  // namespace mnx::net
