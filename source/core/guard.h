// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>

#include "core/sync.h"

namespace mnx {
// What is left on the card so that the next start knows how this one ended. Each delicate step is written down before it
// is taken; if the console stops there, that word is the last one. After two starts that did not get to be steady, the
// third is a safe one: with only what cannot fail.
class Guard {
public:
    // Reads how the last one ended and begins this one. `log` is kept as LOG.previous when it ended badly.
    void begin(const std::string& folder, const std::string& log, const std::string& version);
    void step(const std::string& what);  // before it: "decoder", "radio: service"... From any thread
    void passed();                       // it is over, and it went well
    // What the user is doing, once it is steady: it is told if the program did not close by itself. It is no accusation:
    // turning the console off leaves the same.
    void doing(const std::string& what);
    const std::string& lastDoing() const { return lastDoing_; }
    void steady();                       // it has worked for a while: what comes after is not a bad start
    void end();                          // it closes as it should
    void nextSafe();                     // the user asks for it

    bool safe() const { return safe_; }
    bool crashed() const { return !lastStep_.empty(); }           // the last one stopped in the middle of something
    const std::string& lastStep() const { return lastStep_; }     // where
    const std::string& lastVersion() const { return lastVersion_; }
    int badStarts() const { return bad_; }
    static constexpr int kMostBad = 2;

private:
    void write(const std::string& state, const std::string& what);
    std::string path_, version_, lastStep_, lastVersion_;
    std::string state_ = "starting", doing_, lastDoing_;
    int bad_ = 0;
    bool safe_ = false, asked_ = false;
    Mutex mutex_;
};
}  // namespace mnx
