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
        enum class Kind { Ready, Gone, Connected, Mtu, Write, Disconnected, Status, Refused } kind;  // Ready: it announces. The rest is the phone's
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
    virtual void setCode(const std::string&) {}  // before open()
    virtual void done() {}                       // it is paired: whoever lends the radio can forget what it was told
};

// A bridge on the local network: tools/ble_bridge.py, or firmware/esp32s3-bridge. Each message is a type byte, a
// little-endian 16-bit length, and that many bytes.
//   bridge -> console  'H' "MNX2BRIDGE1" | 'C' connected (MTU, 2 bytes) | 'M' MTU | 'W' a write on RX | 'D' disconnected
//   console -> bridge  'P' paired: delete what you were told for this |
//                      'A' the name to announce | 'N' a notification on TX | 'X' disconnect the phone
//
// With the bridge's code nobody writes an address, and each side knows that the other has the code:
//   console, UDP broadcast to kFindPort  "MNX2FIND2" | Nc (16) | TCP port (2) | HMAC(K, "find" | Nc | port)
//   bridge, over TCP to whoever sent it  'H' "MNX2BRIDGE2" | Nb (16) | HMAC(K, "bridge" | Nc | Nb)
//   console                              'K' HMAC(K, "console" | Nb | Nc), and then as above
//   bridge, now and then                 'S' firmware | signal | seconds on | free memory
// HMAC is SHA-256 and K = SHA-256("MuseNX2 bridge v2|" | code), whose 16 letters are 80 random bits. It proves who is
// there and does not hide what goes: that is already encrypted between the phone and the console. With a code, a bridge
// without it is refused; without one, the first kind of bridge goes on working.
constexpr int kFindPort = 39521;
std::unique_ptr<SetupRadio> makeBridgeRadio(int port, int findPort = kFindPort);
bool cleanCode(const std::string& typed, std::string& code);  // "abcd-efgh-..." to its 16 letters; false: it is not one
void bridgeProof(const std::string& code, const char* who, const uint8_t* a, size_t an, const uint8_t* b, size_t bn, uint8_t out[32]);

}  // namespace mnx::muse
