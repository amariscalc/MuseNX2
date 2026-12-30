// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/native_radio.h"

#include <deque>

#include "core/log.h"

namespace mnx::muse {
namespace {
constexpr double kAnswer = 1.2;       // seconds that a step may take to be answered
constexpr uint8_t kMostServers = 8;  // the numbers to try, if the system does not say its own
constexpr size_t kPayload = 20;       // of a notification with the smallest MTU: no event tells of another

class NativeRadio final : public SetupRadio {
public:
    NativeRadio(std::unique_ptr<GattPort> port, std::function<double()> now, std::function<void(const std::string&)> mark)
        : port_(std::move(port)), now_(std::move(now)), mark_(std::move(mark)) {}
    ~NativeRadio() override { close(); }
    const char* name() const override { return "console"; }

    bool open(const std::string& announced, std::string& error) override {
        close();
        opened_ = true;
        if (!took("open", port_->open()) || !took("name", port_->rename(announced)) || !took("register", port_->registerServer())) {
            error = "the console's Bluetooth: " + why_;
            close();
            return false;
        }
        enter(Step::Register);
        return true;
    }

    void close() override {
        if (!opened_) return;
        mark("close");
        port_->announce(false);
        if (connected_) port_->disconnect(uint8_t(connection_));
        if (server_) port_->unregisterServer(server_);
        port_->close();
        opened_ = connected_ = false;
        server_ = try_ = 0;
        step_ = Step::Off;
        events_.clear();
        mark("");  // nothing is half done
    }

    bool next(Event& e) override {
        if (opened_) advance();
        if (events_.empty()) return false;
        e = std::move(events_.front());
        events_.pop_front();
        return true;
    }

    SetupPeripheral::Notify notify(const uint8_t* data, size_t size) override {
        using N = SetupPeripheral::Notify;
        if (step_ != Step::Ready || !connected_ || size > kPayload) return N::Failed;
        return port_->notify(server_, data, size) ? N::Busy : N::Queued;
    }
    void disconnect() override {
        if (connected_) port_->disconnect(uint8_t(connection_));
    }

private:
    enum class Step { Off, Register, Service, Rx, Tx, Descriptor, Ready };

    void mark(const std::string& what) {
        if (mark_) mark_(what);
    }
    // The step is written down before it is taken: if the console stops there, the next start knows where.
    bool took(const char* what, uint32_t result) {
        char text[64];
        std::snprintf(text, sizeof text, "%s 0x%08x", what, unsigned(result));
        logf("console radio: %s", text);
        if (result) why_ = text;
        return !result;
    }
    void enter(Step s) { step_ = s, at_ = now_(); }

    void giveUp(const std::string& why) {
        logf("console radio: it cannot: %s", why.c_str());
        const std::string reason = why;
        close();
        events_.push_back({Event::Kind::Gone, 0, Bytes(reason.begin(), reason.end())});
    }

    bool ask(Step s, const char* what, GattPort::Attribute a) {
        mark(what);
        const bool ok = took(what, port_->add(server_ ? server_ : try_, a));
        enter(s);
        return ok;
    }

    // Asks for the service with the next number that the server may have.
    void tryServer() {
        while (++try_ <= kMostServers)
            if (ask(Step::Service, "service", GattPort::Attribute::Service)) return;
        giveUp("no server takes the service" + (why_.empty() ? ", and none answers" : ": " + why_));
    }

    void advance() {
        GattPort::Event e;
        while (opened_ && port_->next(e)) take(e);
        if (!opened_ || step_ == Step::Ready || step_ == Step::Off || now_() - at_ < (step_ == Step::Service ? kAnswer / 3 : kAnswer)) return;
        if (step_ == Step::Register || step_ == Step::Service) return tryServer();  // the event may be lost, not the server
        giveUp(step_ == Step::Rx ? "RX has no answer" : step_ == Step::Tx ? "TX has no answer" : "the descriptor has no answer");
    }

    void take(const GattPort::Event& e) {
        using K = GattPort::Event::Kind;
        using A = GattPort::Attribute;
        switch (e.kind) {
            case K::Registered:
                if (step_ != Step::Register) return;
                if (e.result) return giveUp("the server was refused");
                return tryServer();  // libounce says that the number in this event is junk
            case K::Added:
                if (e.result || step_ == Step::Ready || step_ == Step::Register) return;  // what fails has its time to run out
                if (step_ == Step::Service && e.what == A::Service) {
                    server_ = uint8_t(e.server ? e.server : try_);
                    if (!ask(Step::Rx, "rx", A::Rx)) giveUp(why_);
                } else if (step_ == Step::Rx && e.what == A::Rx) {
                    rx_ = e.attribute;
                    if (!ask(Step::Tx, "tx", A::Tx)) giveUp(why_);
                } else if (step_ == Step::Tx && e.what == A::Tx) {
                    if (!ask(Step::Descriptor, "descriptor", A::Descriptor)) giveUp(why_);
                } else if (step_ == Step::Descriptor && e.what == A::Descriptor) {
                    mark("announce");
                    if (!took("enable", port_->enable(server_)) || !took("announce", port_->announce(true))) return giveUp(why_);
                    enter(Step::Ready);
                    events_.push_back({Event::Kind::Ready, 0, {}});
                }
                return;
            case K::Connected:
                if (step_ != Step::Ready || e.result) return;
                if (connected_ && e.connection != connection_) return void(port_->disconnect(uint8_t(e.connection)));  // one phone
                connected_ = true, connection_ = e.connection;
                events_.push_back({Event::Kind::Connected, uint16_t(kPayload + 3), {}});
                return;
            case K::Disconnected:
                if (!connected_ || e.connection != connection_) return;
                connected_ = false;
                events_.push_back({Event::Kind::Disconnected, 0, {}});
                if (step_ == Step::Ready) port_->announce(true);
                return;
            case K::Written:
                if (connected_ && e.connection == connection_ && e.attribute == rx_ && !e.result) events_.push_back({Event::Kind::Write, 0, e.data});
                return;
        }
    }

    std::unique_ptr<GattPort> port_;
    std::function<double()> now_;
    std::function<void(const std::string&)> mark_;
    std::deque<Event> events_;
    std::string why_;
    Step step_ = Step::Off;
    double at_ = 0;
    bool opened_ = false, connected_ = false;
    uint8_t server_ = 0, try_ = 0;
    uint16_t rx_ = 0;
    uint32_t connection_ = 0;
};
}  // namespace

std::unique_ptr<SetupRadio> makeNativeRadio(std::unique_ptr<GattPort> port, std::function<double()> now, std::function<void(const std::string&)> mark) {
    return port ? std::make_unique<NativeRadio>(std::move(port), std::move(now), std::move(mark)) : nullptr;
}
}  // namespace mnx::muse
