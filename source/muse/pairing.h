// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>

#include "core/clock.h"
#include "muse/api.h"
#include "muse/link_setup.h"
#include "muse/native_radio.h"
#include "muse/setup_radio.h"

namespace mnx::muse {
// Pairing with the phone's Muse app. The protocol (Meta's mg_link_setup) runs whole in the console, over a Bluetooth LE
// peripheral that SetupRadio hides: the console's own when it can, and today a bridge on the local network. What matters
// travels encrypted between the console and the phone, and only the owner of the console accepts.
class Pairing final : public SetupPeripheral {
public:
    static constexpr int kPort = 39520;
    enum class State { Closed, WaitingBridge, WaitingPhone, Pairing, Prompt, Checking, Paired, Failed };

    Pairing(Vault& vault, const net::Trust& trust, const Clock& clock, int port = kPort, int findPort = kFindPort);
    ~Pairing() override { close(); }
    bool open(std::string& error);
    void close();
    void update();
    State state() const { return state_; }
    std::string name() const;       // what the phone lists
    const std::string& detail() const { return detail_; }
    // See LinkSetup::promptShown().
    uint32_t promptShown() const;
    bool accept(uint32_t shownBeforePress);
    void reject();
    int port() const { return port_; }
    // The console's own radio, which is experimental: native_radio.h. `wanted` counts from the next open().
    void setNative(std::unique_ptr<GattPort> port, std::function<void(const std::string&)> mark = {});
    void wantNative(bool wanted, bool only = false) { nativeWanted_ = wanted, nativeOnly_ = only; }  // only: a bridge is just for when it cannot
    // With both: the console's own begins, and a bridge that shows up takes over while no phone is there. A bridge whose
    // code is known is looked for at once; without one, only after kAlone seconds with nobody finding the console.
    static constexpr double kAlone = 45;
    bool alsoBridge() const { return second_; }  // it looks for a bridge while the console announces itself
    bool canNative() const { return nativeRadio_ != nullptr; }
    bool native() const { return nativeRadio_ && radio_ == nativeRadio_.get(); }
    const std::string& nativeWhy() const { return nativeWhy_; }  // why it went to a bridge, "" if it did not
    const std::string& bridge() const { return bridge_; }  // what the bridge says of itself
    int refused() const { return refused_; }               // bridges without the right code, since it opened
    const char* radio() const { return radio_->name(); }
    static const char* stateName(State s);

private:
    Notify notify(const uint8_t* data, size_t size) override;
    void disconnect() override;
    void handle(const SetupRadio::Event& event);
    void enter(State s, const std::string& detail = "");
    void verify(const Credentials& c);

    Vault& vault_;
    const net::Trust& trust_;
    const Clock& clock_;
    std::unique_ptr<LinkSetup> setup_;
    State state_ = State::Closed;
    std::string detail_, bridge_;
    int refused_ = 0;
    std::unique_ptr<SetupRadio> bridgeRadio_, nativeRadio_;
    SetupRadio* radio_ = nullptr;  // the one in use
    std::string nativeWhy_;
    bool nativeWanted_ = false, nativeOnly_ = false, second_ = false;
    double readyAt_ = -1;  // since when the console's radio announces with nobody there
    void useBridge(const std::string& why);
    int port_;
    bool open_ = false, phone_ = false;
    SDL_Thread* checker_ = nullptr;
    std::atomic<bool> cancel_{false};
    std::atomic<int> checked_{0};  // 0 at work, 1 taken, 2 refused, 3 no answer
    Credentials candidate_;
};
}  // namespace mnx::muse
