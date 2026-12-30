// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "diagnostics/report.h"

// All that depends on the machine. switch2.cpp is the console and host.cpp a computer, for development and tests.
namespace mnx::platform {
bool init();
void exit();
[[noreturn]] void abandon();  // ends the process now: only when the way out does not end

const char* name();
std::string assetPath(const std::string& relative);  // read only: RomFS on the console
std::string dataPath(const std::string& relative);   // the user's: /switch/MuseNX2/ on the card
std::string firmware();

// Called by each worker thread when it starts: spreads the decoders over the cores that the drawing does not use.
void enterWorker();

struct Network {
    bool known = false, up = false, wifi = false;
    int bars = 0;  // 0 to 3
};
Network network();
int battery(bool& charging);  // percent, or -1
bool docked();
bool randomBytes(uint8_t* out, size_t size);  // from the system's secure source
std::string deviceSecret();                   // what tells this console from another; never logged
std::string localAddress();                   // in the local network, "" without one
bool askText(const std::string& title, size_t most, std::string& out);  // the console's keyboard
std::string audioOutput();  // where the sound goes now, as the system calls it; "" when it does not say
bool memory(uint64_t& used, uint64_t& total);
int64_t freeSpace();  // on the card, in bytes; -1: it does not say

// What the system says about itself.
void describe(diag::Report& report);
// Takes some seconds: a worker calls it. It listens and changes nothing, so the controllers go on.
void probeBluetooth(diag::Report& report);
// Asks the console to announce itself over Bluetooth LE for some seconds, to know what this firmware lets an application
// do, and puts it back as it was. It touches the radio that the controllers use: only when the user accepts it, twice.
void probeAnnounce(diag::Report& report, double seconds);
}  // namespace mnx::platform
