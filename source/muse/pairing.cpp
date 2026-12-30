// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/pairing.h"

#include "core/log.h"
#include "core/version.h"
#include "platform/platform.h"

namespace mnx::muse {
Pairing::Pairing(Vault& vault, const net::Trust& trust, const Clock& clock, int port, int findPort)
    : vault_(vault), trust_(trust), clock_(clock), port_(port) {
    bridgeRadio_ = makeBridgeRadio(port_, findPort);
    radio_ = bridgeRadio_.get();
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
        if (e == E::Paired) enter(State::Paired), radio_->done();
        if (e == E::StorageFailed) enter(State::Failed, "storage");
        if (e == E::Ended && state_ != State::Paired && state_ != State::Failed) enter(State::WaitingPhone, detail_);
    };
    setup_ = std::make_unique<LinkSetup>(std::move(o), *this, vault_);
    error.clear();
    bridge_.clear();
    refused_ = 0;
    bridgeRadio_->setCode(vault_.get().bridgeCode);
    radio_ = bridgeRadio_.get();
    nativeWhy_.clear();
    second_ = false;
    readyAt_ = -1;
    if (nativeWanted_ && nativeRadio_) {
        std::string why;
        if (nativeRadio_->open(name(), why)) radio_ = nativeRadio_.get();
        else nativeWhy_ = why;  // and a bridge is still there
    }
    if (!setup_->ready() || (radio_ == bridgeRadio_.get() && !radio_->open(name(), error))) {
        if (error.empty()) error = "the pairing could not start";
        radio_->close();
        enter(State::Failed, error);
        return false;
    }
    if (native() && !nativeOnly_ && !vault_.get().bridgeCode.empty()) second_ = bridgeRadio_->open(name(), error), error.clear();
    port_ = bridgeRadio_->port();
    open_ = true;
    enter(State::WaitingBridge);
    return true;
}

// The bridge's radio is the one from here: the console's could not, or a bridge is there and no phone is yet.
void Pairing::useBridge(const std::string& why) {
    nativeWhy_ = why;
    nativeRadio_->close();
    radio_ = bridgeRadio_.get();
    readyAt_ = -1;
    std::string error;
    if (!second_ && !radio_->open(name(), error)) return enter(State::Failed, error);
    second_ = false;
    port_ = radio_->port();
    state_ = State::Closed;  // so that it is told again
    enter(State::WaitingBridge);
}

void Pairing::close() {
    cancel_ = true;
    if (checker_) SDL_WaitThread(checker_, nullptr);
    checker_ = nullptr;
    cancel_ = false;
    if (phone_) setup_->disconnected();
    phone_ = open_ = false;
    radio_->close();
    if (second_) bridgeRadio_->close();
    second_ = false;
    enter(State::Closed);
}

SetupPeripheral::Notify Pairing::notify(const uint8_t* data, size_t size) { return phone_ ? radio_->notify(data, size) : Notify::Failed; }
void Pairing::disconnect() { radio_->disconnect(); }

void Pairing::handle(const SetupRadio::Event& e) {
    using K = SetupRadio::Event::Kind;
    switch (e.kind) {
        case K::Ready:
            if (native()) readyAt_ = clock_.now();
            enter(State::WaitingPhone);
            break;
        case K::Connected:
            if (phone_) setup_->disconnected();
            phone_ = true;
            readyAt_ = -1;
            if (second_) bridgeRadio_->close(), second_ = false;  // the phone has found the console: no other is needed
            setup_->connected(uint32_t(clock_.now() * 1000));
            setup_->mtu(e.mtu);
            break;
        case K::Status: bridge_.assign(e.data.begin(), e.data.end()); break;
        case K::Refused:
            refused_++;
            detail_ = "code";
            break;
        case K::Mtu: setup_->mtu(e.mtu); break;
        case K::Write:
            if (phone_) setup_->receive(e.data.data(), e.data.size());
            break;
        case K::Disconnected:
        case K::Gone:
            if (phone_) setup_->disconnected();
            phone_ = false;
            if (native()) readyAt_ = clock_.now();
            if (e.kind == K::Gone && native()) return useBridge(std::string(e.data.begin(), e.data.end()));  // it cannot
            if (e.kind == K::Gone && state_ != State::Paired && state_ != State::Failed) enter(State::WaitingBridge, "the bridge went away");
            break;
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

void Pairing::setNative(std::unique_ptr<GattPort> port, std::function<void(const std::string&)> mark) {
    close();
    radio_ = bridgeRadio_.get();
    nativeRadio_ = makeNativeRadio(std::move(port), [this] { return clock_.now(); }, std::move(mark));
}

void Pairing::update() {
    if (!open_) return;
    if (state_ == State::Checking && checked_) {
        const int r = checked_;
        checked_ = 0;
        candidate_ = {};
        if (r != 1) detail_ = r == 2 ? "Muse refused the tokens" : "Muse does not answer";
        setup_->verified(r == 1);
    }
    SetupRadio::Event e;
    if (native() && !nativeOnly_ && !second_ && !phone_ && readyAt_ >= 0 && clock_.now() - readyAt_ > kAlone && state_ == State::WaitingPhone) {
        std::string error;
        logf("pairing: nobody finds the console: it also looks for a bridge");
        second_ = bridgeRadio_->open(name(), error);
        readyAt_ = second_ ? -1 : clock_.now();
        port_ = bridgeRadio_->port();
    }
    while (second_ && state_ != State::WaitingBridge && bridgeRadio_->next(e)) {  // the console's own has its chance first
        if (e.kind == SetupRadio::Event::Kind::Refused) refused_++;
        if (e.kind != SetupRadio::Event::Kind::Ready || phone_ || state_ == State::Paired) continue;
        logf("pairing: there is a bridge: it takes over");
        useBridge("");
        handle(e);
    }
    while (open_ && radio_->next(e)) handle(e);
    setup_->poll(uint32_t(clock_.now() * 1000));
    radio_->flush();
}
}  // namespace mnx::muse
