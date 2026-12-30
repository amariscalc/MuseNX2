// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mnx::muse {
enum class LinkError { None, Unreachable, Refused, Limited, Closed, Asleep };  // Asleep: it was asked to wake, and takes a while

// The control link to Muse, as a session sees it: whole messages, already encrypted below. The Wi-Fi transport of the
// SDK's Linux client (WebSocket, TLS and Noise XX) is 0.2.0's work; until then the application has none and says so.
class Transport {
public:
    virtual ~Transport() = default;
    virtual const char* name() const = 0;
    virtual bool start(std::string& error) = 0;  // begins to connect; poll() says when it is done
    virtual void stop() = 0;
    enum class Status { Connecting, Open, Down };
    virtual Status poll() = 0;
    virtual LinkError lastError() const = 0;
    virtual double retryAfter() const { return 0; }
    virtual bool send(const std::vector<uint8_t>& message) = 0;
    virtual bool receive(std::vector<uint8_t>& message) = 0;
};

// The two characteristics of Muse Link setup, on a Bluetooth LE peripheral.
class SetupPeripheral {
public:
    virtual ~SetupPeripheral() = default;
    enum class Notify { Queued, Busy, Failed };
    virtual Notify notify(const uint8_t* data, size_t size) = 0;
    virtual void disconnect() = 0;
};
}  // namespace mnx::muse
