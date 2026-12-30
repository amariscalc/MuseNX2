// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/native_radio.h"

#include <deque>

#include "core/log.h"

namespace mnx::muse {
namespace {
constexpr double kAnswer = 1.2;       // seconds that a step may take to be answered
constexpr uint8_t kMostServers = 8;  // the numbers to try, if the system does not say its own
constexpr size_t kPayload = 20;       // of a notification with the smallest MTU: no event tells of another
constexpr int kPasses = 2;            // whole tries before it gives up
constexpr double kRest = .8;          // between one and the next: the system takes a moment to forget the server
constexpr double kMute = 25;          // a phone that connects and says nothing keeps nobody else out for longer
constexpr double kStuck = 6;          // with notifications that nobody takes
constexpr int kMostAnnounce = 6;      // announcing that fails, one second after another

class NativeRadio final : public SetupRadio {
public:
    NativeRadio(std::unique_ptr<GattPort> port, std::function<double()> now, std::function<void(const std::string&)> mark, bool rehearsal = false)
        : port_(std::move(port)), now_(std::move(now)), mark_(std::move(mark)), rehearsal_(rehearsal) {}
    ~NativeRadio() override { close(); }
    const char* name() const override { return "console"; }

    bool open(const std::string& announced, std::string& error) override {
        close();
        announced_ = announced;
        pass_ = 1;
        if (begin()) return true;
        error = "the console's Bluetooth: " + why_;
        close();
        return false;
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
        rx_ = 0;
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
        if (port_->notify(server_, data, size)) {
            if (stuckAt_ < 0) stuckAt_ = now_();
            return N::Busy;
        }
        stuckAt_ = -1;
        return N::Queued;
    }
    void disconnect() override {
        if (connected_) port_->disconnect(uint8_t(connection_));
    }

private:
    //  Off -> Register -> Service -> Rx -> Tx -> Descriptor -> Ready <-> a phone (connected_, then heard_)
    //            ^                                    |
    //            +------------- Rest <----------------+  a step that fails; after kPasses, Off and Kind::Gone
    enum class Step { Off, Register, Service, Rx, Tx, Descriptor, Ready, Rest };

    bool begin() {
        opened_ = true;
        why_.clear();
        if (!took("open", port_->open()) || (!rehearsal_ && !took("name", port_->rename(announced_))) || !took("register", port_->registerServer())) return false;
        enter(Step::Register);
        return true;
    }

    // Undoes what there is and, if there is a pass left, begins again in a moment.
    void fail(const std::string& why) {
        logf("console radio: pass %d: %s", pass_, why.c_str());
        if (pass_ >= kPasses) return giveUp(why);
        const int next = pass_ + 1;
        close();
        pass_ = next;
        opened_ = true;  // what is on is only the wait
        enter(Step::Rest);
    }
    bool announce() {
        if (rehearsal_) return true;
        announcedAt_ = now_();
        const bool ok = took("announce", port_->announce(true));
        fails_ = ok ? 0 : fails_ + 1;
        return ok;
    }
    void lost() {  // the phone has gone, by itself or not
        connected_ = heard_ = false;
        stuckAt_ = -1;
        events_.push_back({Event::Kind::Disconnected, 0, {}});
        announce();
    }
    // With the server up: the phone that says nothing, the notifications that nobody takes, and the announcing that fell.
    void watch() {
        const double now = now_();
        if (connected_ && ((!heard_ && now - connectedAt_ > kMute) || (stuckAt_ >= 0 && now - stuckAt_ > kStuck))) {
            logf("console radio: %s", heard_ ? "the phone takes nothing" : "the phone says nothing");
            port_->disconnect(uint8_t(connection_));
            return lost();  // its own event, if it comes, finds nobody
        }
        if (!connected_ && fails_ && now - announcedAt_ > 1) {
            announce();
            if (fails_ >= kMostAnnounce) giveUp("it does not announce: " + why_);
        }
    }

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
        fail("no server takes the service" + (why_.empty() ? ", and none answers" : ": " + why_));
    }

    void advance() {
        if (step_ == Step::Rest) {
            if (now_() - at_ < kRest) return;
            if (!begin()) fail(why_);
            return;
        }
        GattPort::Event e;
        while (opened_ && step_ != Step::Rest && port_->next(e)) take(e);
        if (opened_ && step_ == Step::Ready) return watch();
        if (!opened_ || step_ == Step::Rest || step_ == Step::Off || now_() - at_ < (step_ == Step::Service ? kAnswer / 3 : kAnswer)) return;
        if (step_ == Step::Register || step_ == Step::Service) return tryServer();  // the event may be lost, not the server
        fail(step_ == Step::Rx ? "RX has no answer" : step_ == Step::Tx ? "TX has no answer" : "the descriptor has no answer");
    }

    void take(const GattPort::Event& e) {
        using K = GattPort::Event::Kind;
        using A = GattPort::Attribute;
        switch (e.kind) {
            case K::Registered:
                if (step_ != Step::Register) return;
                if (e.result) return fail("the server was refused");
                return tryServer();  // libounce says that the number in this event is junk
            case K::Added:
                if (e.result || step_ == Step::Ready || step_ == Step::Register) return;  // what fails has its time to run out
                if (step_ == Step::Service && e.what == A::Service) {
                    server_ = uint8_t(e.server ? e.server : try_);
                    if (!ask(Step::Rx, "rx", A::Rx)) fail(why_);
                } else if (step_ == Step::Rx && e.what == A::Rx) {
                    rx_ = e.attribute;
                    if (!ask(Step::Tx, "tx", A::Tx)) fail(why_);
                } else if (step_ == Step::Tx && e.what == A::Tx) {
                    if (!ask(Step::Descriptor, "descriptor", A::Descriptor)) fail(why_);
                } else if (step_ == Step::Descriptor && e.what == A::Descriptor) {
                    mark("announce");
                    if (!took("enable", port_->enable(server_)) || !announce()) return fail(why_);
                    enter(Step::Ready);
                    events_.push_back({Event::Kind::Ready, 0, {}});
                }
                return;
            case K::Connected:
                if (step_ != Step::Ready || e.result) return;
                if (connected_ && e.connection != connection_) return void(port_->disconnect(uint8_t(e.connection)));  // one phone
                connected_ = true, connection_ = e.connection;
                heard_ = false, connectedAt_ = now_(), stuckAt_ = -1;
                events_.push_back({Event::Kind::Connected, uint16_t(kPayload + 3), {}});
                return;
            case K::Disconnected:
                if (!connected_ || e.connection != connection_) return;
                if (step_ == Step::Ready) return lost();
                connected_ = false;
                return;
            case K::Subscribed: logf("console radio: the phone has subscribed"); return;
            case K::Written:
                if (connected_ && e.connection == connection_ && e.attribute == rx_ && !e.result) heard_ = true, events_.push_back({Event::Kind::Write, 0, e.data});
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
    const bool rehearsal_;
    std::string announced_;
    int pass_ = 1, fails_ = 0;
    double connectedAt_ = 0, stuckAt_ = -1, announcedAt_ = 0;
    bool opened_ = false, connected_ = false, heard_ = false;
    uint8_t server_ = 0, try_ = 0;
    uint16_t rx_ = 0;
    uint32_t connection_ = 0;
};
}  // namespace

std::unique_ptr<SetupRadio> makeNativeRadio(std::unique_ptr<GattPort> port, std::function<double()> now, std::function<void(const std::string&)> mark) {
    return port ? std::make_unique<NativeRadio>(std::move(port), std::move(now), std::move(mark)) : nullptr;
}

bool rehearseNative(std::unique_ptr<GattPort> port, const std::function<double()>& now, const std::function<void()>& rest, std::function<void(const std::string&)> mark, std::string& detail) {
    if (!port) return detail = "this machine has none", false;
    NativeRadio radio(std::move(port), now, std::move(mark), true);
    if (!radio.open("", detail)) return false;
    const double began = now();
    for (SetupRadio::Event e; now() - began < 20; rest())
        while (radio.next(e)) {
            if (e.kind == SetupRadio::Event::Kind::Gone) return detail.assign(e.data.begin(), e.data.end()), false;
            if (e.kind != SetupRadio::Event::Kind::Ready) continue;
            char text[80];
            std::snprintf(text, sizeof text, "a server with its service, in %.1f s; nothing was announced", now() - began);
            return detail = text, true;
        }
    return detail = "it never ended", false;
}
}  // namespace mnx::muse
