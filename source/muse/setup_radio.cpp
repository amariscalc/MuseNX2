// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/setup_radio.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <deque>

#include "core/log.h"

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
    explicit BridgeRadio(int port) : port_(port) {}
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
        return true;
    }

    void close() override {
        drop();
        events_.clear();
        if (listener_ >= 0) ::close(listener_);
        listener_ = -1;
    }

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

    void read() {
        if (listener_ < 0) return;
        if (socket_ < 0) {
            socket_ = ::accept(listener_, nullptr, nullptr);
            if (socket_ < 0) return;
            quiet(socket_);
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
                if (type != 'H' || size != 11 || std::memcmp(data, "MNX2BRIDGE1", 11) != 0) return drop();
                greeted_ = true;
                put('A', announced_.data(), announced_.size());
                events_.push_back({K::Ready, 0, {}});
            } else if (type == 'C') {
                events_.push_back({K::Connected, mtu, {}});
            } else if (type == 'M') {
                events_.push_back({K::Mtu, mtu, {}});
            } else if (type == 'W') {
                events_.push_back({K::Write, 0, Bytes(data, data + size)});
            } else if (type == 'D') {
                events_.push_back({K::Disconnected, 0, {}});
            }
            at += 3 + size;
        }
        in_.erase(in_.begin(), in_.begin() + long(at));
        if (ended) drop();
    }

    std::string announced_;
    int port_, listener_ = -1, socket_ = -1;
    bool greeted_ = false;
    Bytes in_, out_;
    std::deque<Event> events_;
};
}  // namespace

std::unique_ptr<SetupRadio> makeBridgeRadio(int port) { return std::make_unique<BridgeRadio>(port); }

// Muse Link setup needs a GATT server that notifies. libounce 20261127 has none: btdrv.h documents its calls to add
// services and characteristics as broken by the system's own bugs, says that RegisterGattServer does not give the
// server's number back, and has no call to notify. When one appears, this is the only place to change.
std::unique_ptr<SetupRadio> makeNativeRadio(std::string& why) {
    why = "no GATT server that notifies";
    return nullptr;
}
}  // namespace mnx::muse
