// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "muse/setup_radio.h"

namespace mnx::muse {
// The console's Bluetooth LE server, as libounce's btdrv.h and bt.h document it. The platform fills it; the tests have a
// made-up one. Every call says what the system answered, and 0 is that it took it.
class GattPort {
public:
    enum class Attribute { Service, Rx, Tx, Descriptor };
    struct Event {
        enum class Kind { Registered, Added, Connected, Disconnected, Written, Subscribed } kind;
        uint32_t result = 0;
        uint32_t server = 0, connection = 0;
        uint16_t attribute = 0;
        Attribute what = Attribute::Service;  // of Added
        Bytes data;
    };
    virtual ~GattPort() = default;
    virtual uint32_t open() = 0;
    virtual void close() = 0;
    virtual uint32_t rename(const std::string& name) = 0;  // the adapter's, which is what is announced. close() puts it back
    virtual uint32_t registerServer() = 0;
    virtual uint32_t unregisterServer(uint8_t server) = 0;
    virtual uint32_t add(uint8_t server, Attribute what) = 0;
    virtual uint32_t enable(uint8_t server) = 0;
    virtual uint32_t announce(bool on) = 0;
    virtual uint32_t notify(uint8_t server, const uint8_t* data, size_t size) = 0;
    virtual uint32_t disconnect(uint8_t connection) = 0;
    virtual bool next(Event& event) = 0;
};
std::unique_ptr<GattPort> makeGattPort();  // null: this machine has none

// EXPERIMENTAL. Pairing with the console's own radio. libounce documents all that it needs, and also says that adding
// services and characteristics has "broken behaviour due to internal bugs": only a console can tell whether it works.
// It goes step by step, says each one before it takes it, and undoes all when it ends. A step with no answer makes it
// begin again, once; then it gives up (Kind::Gone), and Pairing goes on with a bridge. With a phone, it does not let one
// that says nothing, or takes nothing, keep the place.
std::unique_ptr<SetupRadio> makeNativeRadio(std::unique_ptr<GattPort> port, std::function<double()> now, std::function<void(const std::string&)> mark = {});

// The same steps with no name changed, nothing announced and no phone: whether this console lets a server be made. It
// blocks for some seconds, `rest` between one look and the next.
bool rehearseNative(std::unique_ptr<GattPort> port, const std::function<double()>& now, const std::function<void()>& rest,
                    std::function<void(const std::string&)> mark, std::string& detail);
}  // namespace mnx::muse
