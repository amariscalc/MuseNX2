// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/noise.h"

#include <mbedtls/ecp.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha256.h>

#include <cstring>

#include "platform/platform.h"

namespace mnx::muse {
namespace {
constexpr size_t kTag = 16;
constexpr uint64_t kLastNonce = (uint64_t(1) << 53) - 1;  // the SDK's limit

void hmac(const uint8_t key[32], const uint8_t* data, size_t size, uint8_t out[32]) {
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, 32, data, size, out);
}
void iv(uint64_t nonce, uint8_t out[12]) {
    std::memset(out, 0, 4);
    for (int i = 0; i < 8; i++) out[4 + i] = uint8_t(nonce >> (56 - 8 * i));
}
int randomForEcp(void*, unsigned char* out, size_t size) { return platform::randomBytes(out, size) ? 0 : -1; }
}  // namespace

struct Cipher::Gcm {
    mbedtls_gcm_context c;
    Gcm() { mbedtls_gcm_init(&c); }
    ~Gcm() { mbedtls_gcm_free(&c); }
};
Cipher::Cipher() = default;
Cipher::~Cipher() = default;
Cipher::Cipher(Cipher&&) noexcept = default;
Cipher& Cipher::operator=(Cipher&&) noexcept = default;

bool Cipher::setKey(const uint8_t key[32]) {
    gcm_ = std::make_unique<Gcm>();
    nonce_ = 0;
    dead_ = mbedtls_gcm_setkey(&gcm_->c, MBEDTLS_CIPHER_ID_AES, key, 256) != 0;
    return keyed_ = !dead_;
}

bool Cipher::encrypt(const Bytes& ad, const Bytes& plain, Bytes& out) {
    if (dead_ || !keyed_ || nonce_ >= kLastNonce) return false;
    uint8_t n[12];
    iv(nonce_++, n);
    out.resize(plain.size() + kTag);
    dead_ = mbedtls_gcm_crypt_and_tag(&gcm_->c, MBEDTLS_GCM_ENCRYPT, plain.size(), n, 12, ad.data(), ad.size(), plain.data(),
                                      out.data(), kTag, out.data() + plain.size()) != 0;
    return !dead_;
}

bool Cipher::decrypt(const Bytes& ad, const uint8_t* data, size_t size, Bytes& out) {
    if (dead_ || !keyed_ || nonce_ >= kLastNonce || size < kTag) {
        dead_ = true;
        return false;
    }
    uint8_t n[12];
    iv(nonce_++, n);
    out.resize(size - kTag);
    dead_ = mbedtls_gcm_auth_decrypt(&gcm_->c, size - kTag, n, 12, ad.data(), ad.size(), data + size - kTag, kTag, data, out.data()) != 0;
    if (dead_) out.clear();
    return !dead_;
}

NoiseInitiator::NoiseInitiator() {
    static const char name[] = "Noise_XX_25519_AESGCM_SHA256";
    std::memcpy(hash_.data(), name, sizeof name - 1);
    chain_ = hash_;
    mixHash(nullptr, 0);  // the prologue
}

void NoiseInitiator::mixHash(const uint8_t* data, size_t size) {
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    mbedtls_sha256_update(&c, hash_.data(), 32);
    if (size) mbedtls_sha256_update(&c, data, size);
    mbedtls_sha256_finish(&c, hash_.data());
    mbedtls_sha256_free(&c);
}

bool NoiseInitiator::mixKey(const Key& input) {
    uint8_t temp[32], block[33], key[32];
    hmac(chain_.data(), input.data(), 32, temp);
    const uint8_t one = 1;
    hmac(temp, &one, 1, chain_.data());
    std::memcpy(block, chain_.data(), 32);
    block[32] = 2;
    hmac(temp, block, 33, key);
    const bool ok = cipher_.setKey(key);
    mbedtls_platform_zeroize(temp, 32);
    mbedtls_platform_zeroize(key, 32);
    return ok;
}

bool NoiseInitiator::seal(const Bytes& plain, Bytes& out) {
    if (!cipher_.encrypt(Bytes(hash_.begin(), hash_.end()), plain, out)) return false;
    mixHash(out.data(), out.size());
    return true;
}

bool NoiseInitiator::open(const uint8_t* data, size_t size, Bytes& out) {
    if (!cipher_.decrypt(Bytes(hash_.begin(), hash_.end()), data, size, out)) return false;
    mixHash(data, size);
    return true;
}

// X25519 over the Montgomery curve of Mbed TLS. Keys are little-endian, as on the wire.
bool NoiseInitiator::agree(const Key& secret, const Key& open, Key& out) {
    mbedtls_ecp_group g;
    mbedtls_ecp_point p, r;
    mbedtls_mpi d;
    mbedtls_ecp_group_init(&g);
    mbedtls_ecp_point_init(&p);
    mbedtls_ecp_point_init(&r);
    mbedtls_mpi_init(&d);
    Key k = secret;
    k[0] &= 248;
    k[31] = uint8_t((k[31] & 127) | 64);
    size_t n = 0;
    const bool ok = !mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_CURVE25519) && !mbedtls_mpi_read_binary_le(&d, k.data(), 32) &&
                    !mbedtls_ecp_point_read_binary(&g, &p, open.data(), 32) && !mbedtls_ecp_mul(&g, &r, &d, &p, randomForEcp, nullptr) &&
                    !mbedtls_ecp_point_write_binary(&g, &r, MBEDTLS_ECP_PF_UNCOMPRESSED, &n, out.data(), 32) && n == 32;
    mbedtls_mpi_free(&d);
    mbedtls_ecp_point_free(&r);
    mbedtls_ecp_point_free(&p);
    mbedtls_ecp_group_free(&g);
    mbedtls_platform_zeroize(k.data(), 32);
    uint8_t any = 0;
    for (uint8_t b : out) any |= b;
    return ok && any;  // all zeros: a low-order point
}

bool NoiseInitiator::makePair(Key& secret, Key& open) {
    static const Key base = {9};
    return platform::randomBytes(secret.data(), 32) && agree(secret, base, open);
}

bool NoiseInitiator::message1(Bytes& out) {
    Key mine;
    if (step_ != 0 || !makePair(secret_, mine)) return step_ = -1, false;
    mixHash(mine.data(), 32);
    mixHash(nullptr, 0);
    out.assign(mine.begin(), mine.end());
    return step_ = 1, true;
}

bool NoiseInitiator::readMessage2(const Bytes& in) {
    if (step_ != 1 || in.size() < 32 + 48 + 16) return step_ = -1, false;
    step_ = -1;
    Key shared, their;
    Bytes plain;
    std::copy(in.begin(), in.begin() + 32, remote_.begin());
    mixHash(remote_.data(), 32);
    if (!agree(secret_, remote_, shared) || !mixKey(shared) || !open(in.data() + 32, 48, plain)) return false;
    std::copy(plain.begin(), plain.end(), their.begin());
    if (!agree(secret_, their, shared) || !mixKey(shared) || !open(in.data() + 80, in.size() - 80, plain)) return false;
    return step_ = 2, true;
}

bool NoiseInitiator::message3(Bytes& out) {
    Key secret, mine, shared;
    Bytes empty, tail;
    if (step_ != 2) return step_ = -1, false;
    step_ = -1;
    if (!makePair(secret, mine) || !seal(Bytes(mine.begin(), mine.end()), out) || !agree(secret, remote_, shared) || !mixKey(shared) ||
        !seal(empty, tail))
        return false;
    out.insert(out.end(), tail.begin(), tail.end());
    mbedtls_platform_zeroize(secret.data(), 32);
    return step_ = 3, true;
}

bool NoiseInitiator::split(Cipher& send, Cipher& receive) {
    if (step_ != 3) return false;
    step_ = 4;
    uint8_t temp[32], block[33], one[32], two[32];
    hmac(chain_.data(), nullptr, 0, temp);
    const uint8_t first = 1;
    hmac(temp, &first, 1, one);
    std::memcpy(block, one, 32);
    block[32] = 2;
    hmac(temp, block, 33, two);
    const bool ok = send.setKey(one) && receive.setKey(two);
    for (uint8_t* p : {temp, one, two, chain_.data(), secret_.data()}) mbedtls_platform_zeroize(p, 32);
    return ok;
}
}  // namespace mnx::muse
