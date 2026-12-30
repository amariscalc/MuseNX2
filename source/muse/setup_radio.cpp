// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/setup_radio.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <algorithm>
#include <cstring>
#include <vector>
#include <deque>

#include <mbedtls/md.h>

#include <cctype>
#include <ctime>

#include "core/log.h"
#include "network/tls.h"
#include "platform/platform.h"

namespace mnx::muse {
namespace {
#ifdef MSG_NOSIGNAL
constexpr int kQuiet = MSG_NOSIGNAL;  // a closed socket is an error, not a signal
#else
constexpr int kQuiet = 0;
#endif
constexpr size_t kMostFrame = 1024, kMostQueued = 32 * 1024;
void quiet(int fd) { ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }
bool again() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }

class BridgeRadio final : public SetupRadio {
public:
    BridgeRadio(int port, int find) : port_(port), findPort_(find) {}
    ~BridgeRadio() override { close(); }
    const char* name() const override { return "bridge"; }
    int port() const override { return port_; }

    bool open(const std::string& announced, std::string& error) override {
        close();
        announced_ = announced;
        listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        a.sin_port = htons(uint16_t(port_));
        int on = 1;
        if (listener_ >= 0) ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
        if (listener_ < 0 || ::bind(listener_, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0 || ::listen(listener_, 1) < 0) {
            error = "port " + std::to_string(port_) + ": " + std::to_string(errno);
            close();
            return false;
        }
        socklen_t size = sizeof a;
        if (!port_ && ::getsockname(listener_, reinterpret_cast<sockaddr*>(&a), &size) == 0) port_ = ntohs(a.sin_port);
        quiet(listener_);
        if (!code_.empty()) {
            finder_ = ::socket(AF_INET, SOCK_DGRAM, 0);
            if (finder_ >= 0) ::setsockopt(finder_, SOL_SOCKET, SO_BROADCAST, &on, sizeof on), quiet(finder_);
            findAt_ = 0;
        }
        return true;
    }

    void close() override {
        drop();
        events_.clear();
        if (listener_ >= 0) ::close(listener_);
        listener_ = -1;
        if (finder_ >= 0) ::close(finder_);
        finder_ = -1;
    }
    void setCode(const std::string& code) override { code_ = code; }

    SetupPeripheral::Notify notify(const uint8_t* data, size_t size) override {
        return put('N', data, size) ? SetupPeripheral::Notify::Queued : SetupPeripheral::Notify::Busy;
    }
    void disconnect() override { put('X', nullptr, 0); }

    bool next(Event& event) override {
        if (events_.empty()) read();
        if (events_.empty()) return false;
        event = std::move(events_.front());
        events_.pop_front();
        return true;
    }

    void flush() override {
        while (socket_ >= 0 && !out_.empty()) {
            const ssize_t n = ::send(socket_, out_.data(), out_.size(), kQuiet);
            if (n <= 0) break;
            out_.erase(out_.begin(), out_.begin() + n);
        }
    }

private:
    bool put(char type, const void* data, size_t size) {
        if (socket_ < 0 || out_.size() + size > kMostQueued) return false;
        out_.insert(out_.end(), {uint8_t(type), uint8_t(size), uint8_t(size >> 8)});
        const auto* p = static_cast<const uint8_t*>(data);
        out_.insert(out_.end(), p, p + size);
        return true;
    }

    void drop() {
        if (socket_ >= 0) {
            ::close(socket_);
            events_.push_back({Event::Kind::Gone, 0, {}});
        }
        socket_ = -1;
        greeted_ = false;
        in_.clear();
        out_.clear();
    }

    // Its question goes to everybody in the local network, and only who has the code can answer it.
    void find() {
        if (finder_ < 0 || socket_ >= 0 || net::monotonic() < findAt_) return;
        findAt_ = net::monotonic() + 1.5;
        if (!platform::randomBytes(ours_, 16)) return;
        uint8_t m[9 + 16 + 2 + 32];
        std::memcpy(m, "MNX2FIND2", 9);
        std::memcpy(m + 9, ours_, 16);
        m[25] = uint8_t(port_), m[26] = uint8_t(port_ >> 8);
        bridgeProof(code_, "find", ours_, 16, m + 25, 2, m + 27);
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(uint16_t(findPort_));
        std::vector<in_addr_t> where{htonl(INADDR_BROADCAST)};
        in_addr mine{};
        if (inet_aton(platform::localAddress().c_str(), &mine)) where.push_back(mine.s_addr | htonl(255));  // some routers only pass this one
        if (findPort_ != kFindPort) where = {htonl(INADDR_LOOPBACK)};                                       // the tests'
        for (in_addr_t a : where) to.sin_addr.s_addr = a, ::sendto(finder_, m, sizeof m, kQuiet, reinterpret_cast<sockaddr*>(&to), sizeof to);
    }

    bool greet(const uint8_t* d, size_t size) {
        if (code_.empty()) return size == 11 && std::memcmp(d, "MNX2BRIDGE1", 11) == 0;
        uint8_t proof[32], answer[32];
        if (size != 11 + 16 + 32 || std::memcmp(d, "MNX2BRIDGE2", 11) != 0) return false;
        bridgeProof(code_, "bridge", ours_, 16, d + 11, 16, proof);
        uint8_t differs = 0;
        for (int i = 0; i < 32; i++) differs |= uint8_t(proof[i] ^ d[27 + i]);
        if (differs) return false;
        bridgeProof(code_, "console", d + 11, 16, ours_, 16, answer);
        return put('K', answer, 32);
    }

    void read() {
        if (listener_ < 0) return;
        find();
        if (socket_ < 0) {
            socket_ = ::accept(listener_, nullptr, nullptr);
            if (socket_ < 0) return;
            quiet(socket_);
            since_ = net::monotonic();
            int on = 1;
            ::setsockopt(socket_, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
            logf("pairing: a bridge has connected");  // its address stays out of the log
        }
        uint8_t block[2048];
        ssize_t n;
        while ((n = ::recv(socket_, block, sizeof block, 0)) > 0) in_.insert(in_.end(), block, block + n);
        const bool ended = n == 0 || (n < 0 && !again());
        size_t at = 0;
        while (in_.size() - at >= 3) {
            const size_t size = size_t(in_[at + 1]) | size_t(in_[at + 2]) << 8;
            if (size > kMostFrame) return drop();
            if (in_.size() - at - 3 < size) break;
            const char type = char(in_[at]);
            const uint8_t* data = in_.data() + at + 3;
            const uint16_t mtu = size >= 2 ? uint16_t(data[0] | data[1] << 8) : 23;
            using K = Event::Kind;
            if (!greeted_) {
                if (type != 'H' || !greet(data, size)) {
                    logf("pairing: a bridge without the right code was turned away");
                    drop();
                    events_.push_back({K::Refused, 0, {}});
                    return;
                }
                greeted_ = true;
                put('A', announced_.data(), announced_.size());
                events_.push_back({K::Ready, 0, {}});
            } else if (type == 'C') {
                events_.push_back({K::Connected, mtu, {}});
            } else if (type == 'M') {
                events_.push_back({K::Mtu, mtu, {}});
            } else if (type == 'W') {
                events_.push_back({K::Write, 0, Bytes(data, data + size)});
            } else if (type == 'S') {
                events_.push_back({K::Status, 0, Bytes(data, data + std::min<size_t>(size, 120))});
            } else if (type == 'D') {
                events_.push_back({K::Disconnected, 0, {}});
            }
            at += 3 + size;
        }
        in_.erase(in_.begin(), in_.begin() + long(at));
        if (ended || (!greeted_ && net::monotonic() - since_ > 5)) drop();  // whoever says nothing does not keep the place
    }

    std::string announced_;
    int port_, findPort_, listener_ = -1, socket_ = -1, finder_ = -1;
    std::string code_;
    uint8_t ours_[16] = {};
    double findAt_ = 0, since_ = 0;
    bool greeted_ = false;
    Bytes in_, out_;
    std::deque<Event> events_;
};
}  // namespace

std::unique_ptr<SetupRadio> makeBridgeRadio(int port, int find) { return std::make_unique<BridgeRadio>(port, find); }

bool cleanCode(const std::string& typed, std::string& code) {
    code.clear();
    for (char c : typed) {
        if (c == '-' || c == ' ') continue;
        c = char(std::toupper(uint8_t(c)));
        if (!std::strchr("ABCDEFGHJKLMNPQRSTUVWXYZ23456789", c)) return false;
        code += c;
    }
    return code.size() == 16;
}

void bridgeProof(const std::string& code, const char* who, const uint8_t* a, size_t an, const uint8_t* b, size_t bn, uint8_t out[32]) {
    const std::string seed = "MuseNX2 bridge v2|" + code;
    uint8_t key[32];
    net::sha256(seed.data(), seed.size(), key);
    Bytes m(who, who + std::strlen(who));
    m.insert(m.end(), a, a + an);
    m.insert(m.end(), b, b + bn);
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, 32, m.data(), m.size(), out);
}

// Muse Link setup needs a GATT server that notifies. libounce 20261127 has none: btdrv.h documents its calls to add
// services and characteristics as broken by the system's own bugs, says that RegisterGattServer does not give the
// server's number back, and has no call to notify. When one appears, this is the only place to change.
std::unique_ptr<SetupRadio> makeNativeRadio(std::string& why) {
    why = "no GATT server that notifies";
    return nullptr;
}
}  // namespace mnx::muse
