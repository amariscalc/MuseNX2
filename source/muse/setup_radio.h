// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>
#include <string>

#include "muse/noise.h"
#include "muse/transport.h"

namespace mnx::muse {
// The Bluetooth LE peripheral that Muse Link setup needs, whoever has it: the console itself or another machine. Pairing
// does not know which. All is called from the main loop, and nothing blocks.
class SetupRadio {
public:
    struct Event {
        enum class Kind { Ready, Gone, Connected, Mtu, Write, Disconnected } kind;  // Ready: it announces. The rest is the phone's
        uint16_t mtu = 23;
        Bytes data;
    };
    virtual ~SetupRadio() = default;
    virtual const char* name() const = 0;
    virtual bool open(const std::string& announced, std::string& error) = 0;
    virtual void close() = 0;
    virtual bool next(Event& event) = 0;
    virtual SetupPeripheral::Notify notify(const uint8_t* data, size_t size) = 0;
    virtual void disconnect() = 0;
    virtual void flush() {}
    virtual int port() const { return 0; }
};

// A bridge on the local network: tools/ble_bridge.py, or firmware/esp32s3-bridge. Each message is a type byte, a
// little-endian 16-bit length, and that many bytes.
//   bridge -> console  'H' "MNX2BRIDGE1" | 'C' connected (MTU, 2 bytes) | 'M' MTU | 'W' a write on RX | 'D' disconnected
//   console -> bridge  'A' the name to announce | 'N' a notification on TX | 'X' disconnect the phone
std::unique_ptr<SetupRadio> makeBridgeRadio(int port);

// The console's own radio, when it can do it. Empty: it cannot, and `why` says so (docs/BLUETOOTH.md).
std::unique_ptr<SetupRadio> makeNativeRadio(std::string& why);
}  // namespace mnx::muse
