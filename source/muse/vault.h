// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <functional>
#include <string>

#include "core/sync.h"
#include "muse/link_setup.h"
#include "muse/noise.h"

namespace mnx::muse {
struct Secrets {
    std::string sdkToken, access, refresh, apiUrl, noiseHost, vmId, bridgeCode;
    double savedAt = 0;      // when the tokens came (Unix time)
    double refreshHold = 0;  // no refresh before this: the last one may have been taken with no answer
    std::array<uint8_t, 32> proofKey{};
    uint8_t flags = 0;
    bool paired() const { return !access.empty() && !refresh.empty(); }
};

// The secrets, in one file encrypted with AES-256-GCM. The key comes from this console and a random salt, so a copy of
// the card does not open elsewhere. It does not protect from other homebrew on this same console: nothing there can.
// Any thread may use it. Nothing in it is ever logged.
class Vault final : public CredentialStore {
public:
    explicit Vault(std::string path);
    Secrets get() const;
    bool put(const Secrets& secrets);
    // Changes something of what there is NOW. With get() and put(), what another thread did in between would be lost.
    // `f` gives false to leave it as it is, and then so does this.
    bool change(const std::function<bool(Secrets&)>& f);
    std::array<uint8_t, 6> address();  // this gadget's identity: random, local, made once
    std::string nodeId();
    const Mutex& refreshing() const { return refreshing_; }  // held while a token is refreshed: the link and a call share it
    bool damaged() const { return damaged_; }

    bool has() const override { return get().paired(); }
    bool replace(const Credentials& c) override;
    bool erase() override;  // the pairing; the SDK token and the identity stay

    // Another file, encrypted the same way: what was said in the chat. `magic`: eight characters that say which.
    static bool keep(const std::string& path, std::string body, const char* magic);
    static bool open(const std::string& path, std::string& body, const char* magic, size_t most);
    static bool validSdkToken(const std::string& token);  // the format gadgets.muse.ai gives
    bool setSdkToken(const std::string& token);
    // Takes the token from a text file and deletes the file. False when there is a file and it is no good.
    bool importSdkToken(const std::string& path, bool& found);

private:
    bool load();
    bool save();
    const std::string path_;
    mutable Mutex mutex_;
    Mutex refreshing_;
    Secrets secrets_;
    std::array<uint8_t, 6> address_{};
    bool damaged_ = false;
};
}  // namespace mnx::muse
