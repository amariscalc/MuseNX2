// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>

#include "core/clock.h"
#include "muse/api.h"
#include "muse/link_setup.h"
#include "muse/noise.h"

namespace mnx::muse {
// Pairing needs a Bluetooth LE peripheral that notifies, and libounce has none that works (docs/BLUETOOTH.md). So the
// radio is another machine's: tools/ble_bridge.py announces the console and passes the bytes of the two characteristics
// over the local network. The protocol runs whole in the console, and what matters travels encrypted between it and the
// phone: the bridge cannot read the tokens, and only the owner of the console accepts.
//
// Each message: a type byte, a little-endian 16-bit length, and that many bytes.
//   bridge -> console  'H' "MNX2BRIDGE1" | 'C' connected (MTU, 2 bytes) | 'M' MTU | 'W' a write on RX | 'D' disconnected
//   console -> bridge  'A' the name to announce | 'N' a notification on TX | 'X' disconnect the phone
class Pairing final : public SetupPeripheral {
public:
    static constexpr int kPort = 39520;
    enum class State { Closed, WaitingBridge, WaitingPhone, Pairing, Prompt, Checking, Paired, Failed };

    Pairing(Vault& vault, const net::Trust& trust, const Clock& clock, int port = kPort);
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
    static const char* stateName(State s);

private:
    Notify notify(const uint8_t* data, size_t size) override;
    void disconnect() override;
    bool put(char type, const std::string& data);
    void drop();
    void handle(char type, const uint8_t* data, size_t size);
    void enter(State s, const std::string& detail = "");
    void verify(const Credentials& c);

    Vault& vault_;
    const net::Trust& trust_;
    const Clock& clock_;
    std::unique_ptr<LinkSetup> setup_;
    State state_ = State::Closed;
    std::string detail_;
    int port_, listener_ = -1, socket_ = -1;
    Bytes in_, out_;
    bool greeted_ = false, phone_ = false;
    SDL_Thread* checker_ = nullptr;
    std::atomic<bool> cancel_{false};
    std::atomic<int> checked_{0};  // 0 at work, 1 taken, 2 refused, 3 no answer
    Credentials candidate_;
};
}  // namespace mnx::muse
