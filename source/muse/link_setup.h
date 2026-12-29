// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "muse/transport.h"

namespace mnx::muse {
struct Credentials {
    std::string accessToken, refreshToken;
    std::array<uint8_t, 32> proofKey{};
    uint8_t flags = 0;
    std::string apiUrl, noiseHost, vmId;  // empty: the usual ones
};

// Where the tokens are kept: Vault in the application, memory in the tests.
class CredentialStore {
public:
    virtual ~CredentialStore() = default;
    virtual bool has() const = 0;
    virtual bool replace(const Credentials& credentials) = 0;  // all or nothing
    virtual bool erase() = 0;
};

// Muse Link setup v5, the pairing with the phone: Meta's own portable core (xplat/mg_link_setup), unchanged, behind
// the interfaces of this application. All of it runs in the thread that calls it.
class LinkSetup {
public:
    enum class Event { Started, Prompt, Confirmed, NoSdkToken, Timeout, Paired, StorageFailed, Unpaired, Ended };
    struct Options {
        std::array<uint8_t, 6> address{};  // the Bluetooth address, first byte first
        std::string version;
        std::string sdkToken;              // from https://gadgets.muse.ai/settings/sdk-tokens; never in the repository
        std::function<bool(uint8_t*, size_t)> random;
        std::function<void(Event)> onEvent;
        // Asked with the tokens that the phone has just given, before they are kept: whether Muse takes them. It answers
        // later, through verified(). Without it nothing is checked.
        std::function<void(const Credentials&)> verify;
    };

    LinkSetup(Options options, SetupPeripheral& peripheral, CredentialStore& store);
    ~LinkSetup();
    LinkSetup(const LinkSetup&) = delete;
    LinkSetup& operator=(const LinkSetup&) = delete;

    bool ready() const;
    void connected(uint32_t ms);
    void disconnected();
    void mtu(uint16_t bytes);
    void receive(const uint8_t* data, size_t size);
    void poll(uint32_t ms);
    // Which showing of the prompt is up, 0 for none. The interface notes it at the last moment with no finger on the
    // screen and no button down, and gives it back with the press: one that began before the prompt accepts nothing.
    uint32_t promptShown() const;
    bool confirm(uint32_t shownBeforePress);
    bool dismiss();
    void verified(bool ok);
    bool waitingForUser() const;

    std::string advertisedName() const;
    std::array<uint8_t, 26> advertisement() const;

    // Runs the protocol's first exchange (get_device_info, in the clear) with itself. It checks that the core works on
    // this machine and nothing more: no radio, no phone and no Muse.
    static bool selfTest(std::string& detail);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace mnx::muse
