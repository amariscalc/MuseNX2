// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/wifi_transport.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>

#include "core/json.h"
#include "core/log.h"
#include "platform/platform.h"

namespace mnx::muse {
namespace {
constexpr double kTokenAge = 3 * 3600, kHandshake = 20, kWakeEvery = 30;
constexpr size_t kMostRegister = 256 * 1024, kMostWaiting = 64;

std::string percent(const std::string& s) {  // JavaScript's encodeURIComponent, as the SDK
    std::string out;
    char b[4];
    for (char c : s) {
        if (std::isalnum(uint8_t(c)) || std::string("-_.!~*'()").find(c) != std::string::npos) out += c;
        else out += (std::snprintf(b, sizeof b, "%%%02X", uint8_t(c)), b);
    }
    return out;
}
}  // namespace

std::string uuid() {
    uint8_t b[16];
    char s[37];
    platform::randomBytes(b, 16);
    b[6] = uint8_t((b[6] & 15) | 64);
    b[8] = uint8_t((b[8] & 63) | 128);
    std::snprintf(s, sizeof s, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2], b[3], b[4], b[5], b[6],
                  b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return s;
}

WifiTransport::WifiTransport(Vault& vault, const net::Trust& trust, std::function<std::string()> describe)
    : vault_(vault), trust_(trust), describe_(std::move(describe)) {}

bool WifiTransport::start(std::string& error) {
    stop();
    if (!vault_.has()) {
        error = "not paired";
        return false;
    }
    if (trust_.roots.empty()) {
        error = "no trusted roots";
        return false;
    }
    stop_ = false;
    status_ = Status::Connecting;
    why_ = LinkError::None;
    retry_ = 0;
    in_.clear();
    out_.clear();
    thread_ = SDL_CreateThread([](void* self) {
        platform::enterWorker();
        static_cast<WifiTransport*>(self)->run();
        return 0;
    }, "muse link", this);
    if (!thread_) error = "thread";
    return thread_ != nullptr;
}

void WifiTransport::stop() {
    stop_ = true;
    if (thread_) SDL_WaitThread(thread_, nullptr);
    thread_ = nullptr;
    Lock lock(mutex_);
    status_ = Status::Down;
}

Transport::Status WifiTransport::poll() {
    Lock lock(mutex_);
    return status_;
}
LinkError WifiTransport::lastError() const {
    Lock lock(mutex_);
    return why_;
}
double WifiTransport::retryAfter() const {
    Lock lock(mutex_);
    return retry_;
}
LinkInfo WifiTransport::info() const {
    Lock lock(mutex_);
    return info_;
}
bool WifiTransport::send(const std::vector<uint8_t>& m) {
    Lock lock(mutex_);
    if (status_ != Status::Open || out_.size() >= kMostWaiting) return false;
    out_.push_back(m);
    return true;
}
bool WifiTransport::receive(std::vector<uint8_t>& m) {
    Lock lock(mutex_);
    if (in_.empty()) return false;
    m = std::move(in_.front());
    in_.pop_front();
    return true;
}

void WifiTransport::step(const std::string& what) {
    logf("muse: %s", what.c_str());
    Lock lock(mutex_);
    info_.step = what;
}

void WifiTransport::finish(LinkError why, double retry) {
    Lock lock(mutex_);
    why_ = why;
    retry_ = retry;
    status_ = Status::Down;
}

void WifiTransport::run() {
    Api api(trust_, &stop_);
    const std::string node = vault_.nodeId();
    auto refused = [&] {
        step("the credentials were refused: pair again");
        Lock lock(mutex_);
        info_.pairAgain = true;
    };
    if (double(std::time(nullptr)) - vault_.get().savedAt > kTokenAge) {
        step("refreshing the token");
        if (api.refresh(vault_, node) == Api::Refresh::Refused) return refused(), finish(LinkError::Refused);
    }
    std::vector<Vm> vms;
    step("asking for the VM");
    int status = api.fetchVms(apiRoot(vault_.get().apiUrl), vault_.get().access, vms);
    if (status == 401 && !stop_) {
        const auto r = api.refresh(vault_, node);
        if (r == Api::Refresh::Refused) return refused(), finish(LinkError::Refused);
        if (r == Api::Refresh::Ok) status = api.fetchVms(apiRoot(vault_.get().apiUrl), vault_.get().access, vms);
    }
    {
        Lock lock(mutex_);
        info_.lastHttp = status;
        info_.pairAgain = false;
    }
    if (status == 401 || status == 403) return finish(LinkError::Refused);
    const Secrets secrets = vault_.get();
    const Vm* vm = chooseVm(vms, secrets.vmId);
    if (!vm || vm->session().empty()) {
        step(status ? "the account has no VM to connect to" : "the Muse API does not answer");
        return finish(LinkError::Unreachable);
    }
    if (!talk(*vm, secrets)) {
        // A 502, 503 or 504 is a VM that sleeps: ask for it once every 30 s at most.
        int http;
        {
            Lock lock(mutex_);
            http = info_.lastHttp;
        }
        if (http >= 502 && http <= 504 && net::monotonic() - wokeAt_ > kWakeEvery && !stop_) {
            wokeAt_ = net::monotonic();
            step("waking the VM");
            double after;
            const int woke = api.wake(apiRoot(secrets.apiUrl), secrets.access, vm->session(), after);
            if (woke == 429 || (woke == 503 && after >= 0)) return finish(LinkError::Limited, std::max(after, 30.));
        }
    }
    socket_.close();
    Lock lock(mutex_);
    status_ = Status::Down;
}

bool WifiTransport::transmit(const Bytes& envelope) {
    for (const Bytes& piece : split(envelope, pieceId_++)) {
        Bytes sealed;
        if (!seal_.encrypt({}, piece, sealed) || !socket_.send(sealed)) return false;
    }
    return true;
}

WifiTransport::Heard WifiTransport::hear(const std::string& json) {
    Json j = parseJson(json);
    if (!cJSON_IsObject(j.get())) return Heard::Go;  // malformed: left out, as the SDK does
    const std::string id = str(j.get(), "id"), method = str(j.get(), "method"), event = str(j.get(), "event");
    if (id == registerId_ && method.empty()) {
        const cJSON* error = cJSON_GetObjectItemCaseSensitive(j.get(), "error");
        if ((error && !cJSON_IsNull(error)) || cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j.get(), "ok"))) return Heard::Refused;
        step("registered with Muse");
        {
            Lock lock(mutex_);
            status_ = Status::Open;
        }
        me_ = nextStream_++;
        // Only Muse's name for the screen: a write that fails shows in the next read.
        transmit(encodeRequest(Service::Gadget, me_, {"GET", "/api/gadget/me", {{"x-request-id", uuid()}, {"x-app-id", "musegadget"}}, {}, true}));
        return Heard::Go;
    }
    if (event == "link.unpaired" || event == "node.unpaired") return Heard::Removed;
    if (method == "link.invoke") {
        Lock lock(mutex_);
        info_.messagesIn++;
        if (in_.size() < kMostWaiting) in_.emplace_back(json.begin(), json.end());
    }
    return Heard::Go;
}

bool WifiTransport::talk(const Vm& vm, const Secrets& secrets) {
    net::Response answer;
    std::string error;
    step("opening the WebSocket");
    if (!socket_.open(trust_, "wss://" + noiseHost(secrets.noiseHost) + "/v1/noise?vm_id=" + percent(vm.session()), {{"Authorization", "Bearer " + vm.token}},
                      kHandshake, &stop_, answer, error)) {
        step("the VM's link did not open: " + error);
        {
            Lock lock(mutex_);
            info_.lastHttp = answer.status;
        }
        if (answer.status == 401 || answer.status == 403) finish(LinkError::Refused);
        else if (answer.status == 429 || (answer.status == 503 && answer.retryAfter() >= 0)) finish(LinkError::Limited, answer.retryAfter());
        else finish(LinkError::Unreachable);
        return false;
    }
    {
        Lock lock(mutex_);
        info_.lastHttp = 101;
        info_.tls = socket_.info();
        info_.museName.clear();
    }
    auto closed = [&](const char* why, LinkError kind = LinkError::Closed) {
        step(why);
        finish(kind);
        return false;
    };
    step("Noise handshake");
    NoiseInitiator noise;
    Bytes message;
    const double end = net::monotonic() + kHandshake;
    if (!noise.message1(message) || !socket_.send(message)) return closed("the handshake could not start");
    net::WebSocket::Read got;
    while ((got = socket_.read(message, 100)) == net::WebSocket::Read::Nothing)
        if (stop_ || net::monotonic() > end) return closed("no answer to the handshake");
    if (got != net::WebSocket::Read::Message || !noise.readMessage2(message)) return closed("the handshake failed");
    if (!noise.message3(message) || !socket_.send(message) || !noise.split(seal_, open_)) return closed("the handshake failed");

    nextStream_ = 1;
    control_ = nextStream_++;
    registerId_ = uuid();
    Json reg = newObject(), params = parseJson(describe_());
    cJSON_AddStringToObject(reg.get(), "type", "req");
    cJSON_AddStringToObject(reg.get(), "id", registerId_.c_str());
    cJSON_AddStringToObject(reg.get(), "method", "link.register");
    if (!params) return closed("the description of the device is not right");
    cJSON_AddStringToObject(params.get(), "node_id", vault_.nodeId().c_str());
    cJSON_AddItemToObject(reg.get(), "params", params.release());
    const Bytes hello = JsonSplitter::pack(text(reg.get()));
    if (hello.size() > kMostRegister) return closed("link.register is too big");
    if (!transmit(encodeRequest(Service::Gadget, control_, {"POST", "/api/gadget/control", {}, {}, false})) ||
        !transmit(encodeBody(Service::Gadget, control_, hello, false)))
        return closed("the link closed");
    step("registering");

    Assembler assembler;
    JsonSplitter splitter;
    Bytes me;
    while (!stop_) {
        for (;;) {
            Bytes one;
            {
                Lock lock(mutex_);
                if (out_.empty()) break;
                one = std::move(out_.front());
                out_.pop_front();
                info_.messagesOut++;
            }
            if (!transmit(encodeBody(Service::Gadget, control_, JsonSplitter::pack(std::string(one.begin(), one.end())), false))) return closed("the link closed");
        }
        got = socket_.read(message, 50);
        if (got == net::WebSocket::Read::Closed) return closed("the link closed");
        if (got == net::WebSocket::Read::Nothing) {
            if (poll() == Status::Connecting && net::monotonic() > end) return closed("no answer to link.register");
            continue;
        }
        Bytes piece, whole;
        Frame frame;
        if (!open_.decrypt({}, message.data(), message.size(), piece)) return closed("a message did not decrypt");
        const auto r = assembler.add(piece, net::monotonic(), whole);
        if (r == Assembler::Result::More) continue;
        if (r == Assembler::Result::Bad || !decodeResponse(whole, frame)) return closed("a malformed message");
        if (frame.stream == me_ && me_) {
            me.insert(me.end(), frame.body.begin(), frame.body.end());
            if (frame.end && frame.kind != Frame::Kind::Reset) {
                Json j = parseJson(std::string(me.begin(), me.end()));
                const std::string name = str(cJSON_GetObjectItemCaseSensitive(j.get(), "result"), "muse_name");
                Lock lock(mutex_);
                info_.museName = name.substr(0, 80);
            }
            if (me.size() > 65536 || frame.end) me_ = 0;
            continue;
        }
        if (frame.stream != control_ || frame.kind == Frame::Kind::None) continue;
        if (frame.kind == Frame::Kind::Reset) return closed("Muse reset the control stream");
        if (frame.kind == Frame::Kind::Response && (frame.status < 200 || frame.status > 299))
            return closed("Muse refused the control stream", frame.status == 403 ? LinkError::Refused : LinkError::Closed);
        std::vector<std::string> list;
        const bool sound = splitter.add(frame.body, list);
        for (const std::string& one : list) switch (hear(one)) {
                case Heard::Go: break;
                case Heard::Refused: return closed("Muse refused link.register", LinkError::Refused);
                case Heard::Removed:
                    vault_.erase();
                    return closed("Muse removed this device", LinkError::Refused);
            }
        if (!sound) return closed("a control message is too big");
        if (frame.end) return closed("Muse ended the control stream");
    }
    finish(LinkError::Closed);
    return true;
}
}  // namespace mnx::muse
