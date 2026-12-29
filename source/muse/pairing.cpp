// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/pairing.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "core/log.h"
#include "core/version.h"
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
}  // namespace

Pairing::Pairing(Vault& vault, const net::Trust& trust, const Clock& clock, int port)
    : vault_(vault), trust_(trust), clock_(clock), port_(port) {
    LinkSetup::Options o;
    o.address = vault.address();
    o.version = MUSENX2_VERSION;
    o.random = platform::randomBytes;
    setup_ = std::make_unique<LinkSetup>(std::move(o), *this, vault_);
}

const char* Pairing::stateName(State s) {
    static const char* const names[] = {"closed", "waiting for the bridge", "waiting for the phone", "pairing", "asking the user", "checking with Muse", "paired", "failed"};
    return names[size_t(s)];
}

std::string Pairing::name() const { return setup_->advertisedName(); }
uint32_t Pairing::promptShown() const { return setup_->waitingForUser() ? setup_->promptShown() : 0; }
bool Pairing::accept(uint32_t shown) { return setup_->confirm(shown); }
void Pairing::reject() { setup_->dismiss(); }

void Pairing::enter(State s, const std::string& detail) {
    detail_ = detail;
    if (s == state_) return;
    logf("pairing: %s%s%s", stateName(s), detail.empty() ? "" : ": ", detail.c_str());
    state_ = s;
}

bool Pairing::open(std::string& error) {
    close();
    LinkSetup::Options o;  // again: the SDK token may have changed
    o.address = vault_.address();
    o.version = MUSENX2_VERSION;
    o.sdkToken = vault_.get().sdkToken;
    o.random = platform::randomBytes;
    o.verify = [this](const Credentials& c) { verify(c); };
    o.onEvent = [this](LinkSetup::Event e) {
        using E = LinkSetup::Event;
        if (e == E::Started) enter(State::Pairing);
        if (e == E::Prompt) enter(State::Prompt);
        if (e == E::Confirmed) enter(State::Pairing);
        if (e == E::NoSdkToken) logf("pairing: there is no SDK token, and Muse will refuse");
        if (e == E::Timeout) enter(State::WaitingPhone, "timeout");
        if (e == E::Paired) enter(State::Paired);
        if (e == E::StorageFailed) enter(State::Failed, "storage");
        if (e == E::Ended && state_ != State::Paired && state_ != State::Failed) enter(State::WaitingPhone, detail_);
    };
    setup_ = std::make_unique<LinkSetup>(std::move(o), *this, vault_);
    listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(uint16_t(port_));
    int on = 1;
    if (listener_ >= 0) ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    if (!setup_->ready() || listener_ < 0 || ::bind(listener_, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0 || ::listen(listener_, 1) < 0) {
        error = "port " + std::to_string(port_) + ": " + std::to_string(errno);
        close();
        enter(State::Failed, error);
        return false;
    }
    socklen_t size = sizeof a;
    if (!port_ && ::getsockname(listener_, reinterpret_cast<sockaddr*>(&a), &size) == 0) port_ = ntohs(a.sin_port);
    quiet(listener_);
    enter(State::WaitingBridge);
    return true;
}

void Pairing::drop() {
    if (phone_) setup_->disconnected();
    phone_ = greeted_ = false;
    if (socket_ >= 0) ::close(socket_);
    socket_ = -1;
    in_.clear();
    out_.clear();
}

void Pairing::close() {
    cancel_ = true;
    if (checker_) SDL_WaitThread(checker_, nullptr);
    checker_ = nullptr;
    cancel_ = false;
    drop();
    if (listener_ >= 0) ::close(listener_);
    listener_ = -1;
    enter(State::Closed);
}

bool Pairing::put(char type, const std::string& data) {
    if (socket_ < 0 || out_.size() + data.size() > kMostQueued) return false;
    out_.insert(out_.end(), {uint8_t(type), uint8_t(data.size()), uint8_t(data.size() >> 8)});
    out_.insert(out_.end(), data.begin(), data.end());
    return true;
}

SetupPeripheral::Notify Pairing::notify(const uint8_t* data, size_t size) {
    if (!phone_) return Notify::Failed;
    return put('N', std::string(reinterpret_cast<const char*>(data), size)) ? Notify::Queued : Notify::Busy;
}
void Pairing::disconnect() { put('X', ""); }

void Pairing::handle(char type, const uint8_t* data, size_t size) {
    const uint32_t ms = uint32_t(clock_.now() * 1000);
    const uint16_t mtu = size >= 2 ? uint16_t(data[0] | data[1] << 8) : 23;
    switch (type) {
        case 'C':
            if (phone_) setup_->disconnected();
            phone_ = true;
            setup_->connected(ms);
            setup_->mtu(mtu);
            break;
        case 'M': setup_->mtu(mtu); break;
        case 'W':
            if (phone_) setup_->receive(data, size);
            break;
        case 'D':
            if (phone_) setup_->disconnected();
            phone_ = false;
            break;
        default: break;
    }
}

void Pairing::verify(const Credentials& c) {
    enter(State::Checking);
    if (checker_) SDL_WaitThread(checker_, nullptr);
    candidate_ = c;
    checked_ = 0;
    checker_ = SDL_CreateThread([](void* p) {
        Pairing& me = *static_cast<Pairing*>(p);
        platform::enterWorker();
        std::vector<Vm> vms;
        const int status = Api(me.trust_, &me.cancel_).fetchVms(apiRoot(me.candidate_.apiUrl), me.candidate_.accessToken, vms);
        me.checked_ = status == 200 && !vms.empty() ? 1 : status ? 2 : 3;
        return 0;
    }, "pairing check", this);
    if (!checker_) checked_ = 3;
}

void Pairing::update() {
    if (listener_ < 0) return;
    if (state_ == State::Checking && checked_) {
        const int r = checked_;
        checked_ = 0;
        candidate_ = {};
        if (r != 1) detail_ = r == 2 ? "Muse refused the tokens" : "Muse does not answer";
        setup_->verified(r == 1);
    }
    if (socket_ < 0) {
        sockaddr_in from{};
        socklen_t size = sizeof from;
        socket_ = ::accept(listener_, reinterpret_cast<sockaddr*>(&from), &size);
        if (socket_ < 0) return;
        quiet(socket_);
        int on = 1;
        ::setsockopt(socket_, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
        char text[INET_ADDRSTRLEN] = "";
        ::inet_ntop(AF_INET, &from.sin_addr, text, sizeof text);
        logf("pairing: bridge at %s", text);
    }
    auto lost = [&] {
        drop();
        if (state_ != State::Paired && state_ != State::Failed) enter(State::WaitingBridge, "the bridge went away");
    };
    uint8_t block[2048];
    ssize_t n;
    while ((n = ::recv(socket_, block, sizeof block, 0)) > 0) in_.insert(in_.end(), block, block + n);
    const bool ended = n == 0 || (n < 0 && !again());
    size_t at = 0;
    while (in_.size() - at >= 3) {
        const size_t size = size_t(in_[at + 1]) | size_t(in_[at + 2]) << 8;
        if (size > kMostFrame) return lost();
        if (in_.size() - at - 3 < size) break;
        const char type = char(in_[at]);
        const uint8_t* data = in_.data() + at + 3;
        if (!greeted_) {
            if (type != 'H' || size != 11 || std::memcmp(data, "MNX2BRIDGE1", 11) != 0) return lost();
            greeted_ = true;
            put('A', name());
            enter(State::WaitingPhone);
        } else {
            handle(type, data, size);
        }
        at += 3 + size;
    }
    in_.erase(in_.begin(), in_.begin() + long(at));
    setup_->poll(uint32_t(clock_.now() * 1000));
    while (!out_.empty()) {
        n = ::send(socket_, out_.data(), out_.size(), kQuiet);
        if (n <= 0) break;
        out_.erase(out_.begin(), out_.begin() + n);
    }
    if (ended) lost();
}
}  // namespace mnx::muse
