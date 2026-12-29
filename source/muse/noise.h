// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace mnx::muse {
using Bytes = std::vector<uint8_t>;

// One direction of a Noise session: AES-256-GCM with a counter. After any failure it does nothing more.
class Cipher {
public:
    Cipher();
    ~Cipher();
    Cipher(Cipher&&) noexcept;
    Cipher& operator=(Cipher&&) noexcept;
    bool setKey(const uint8_t key[32]);
    bool keyed() const { return keyed_; }
    bool encrypt(const Bytes& ad, const Bytes& plain, Bytes& out);
    bool decrypt(const Bytes& ad, const uint8_t* data, size_t size, Bytes& out);

private:
    struct Gcm;
    std::unique_ptr<Gcm> gcm_;
    uint64_t nonce_ = 0;
    bool keyed_ = false, dead_ = false;
};

// The initiator of Noise_XX_25519_AESGCM_SHA256 with an empty prologue, as in the SDK's linux/src/musegadget/noise.
// Order: message1(), readMessage2(), message3(), split(). Any failure ends the handshake.
class NoiseInitiator {
public:
    NoiseInitiator();
    bool message1(Bytes& out);
    bool readMessage2(const Bytes& in);
    bool message3(Bytes& out);
    bool split(Cipher& send, Cipher& receive);

private:
    using Key = std::array<uint8_t, 32>;
    void mixHash(const uint8_t* data, size_t size);
    bool mixKey(const Key& input);
    bool seal(const Bytes& plain, Bytes& out);
    bool open(const uint8_t* data, size_t size, Bytes& out);
    static bool makePair(Key& secret, Key& open);
    static bool agree(const Key& secret, const Key& open, Key& out);
    Key hash_{}, chain_{}, secret_{}, remote_{};
    Cipher cipher_;
    int step_ = 0;
};
}  // namespace mnx::muse
