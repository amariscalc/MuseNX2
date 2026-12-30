// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/vault.h"

#include <mbedtls/platform_util.h>

#include <cstdio>
#include <cstring>
#include <cctype>
#include <ctime>

#include "core/json.h"
#include "core/log.h"
#include "network/tls.h"
#include "platform/platform.h"

namespace mnx::muse {
namespace {
const char kMagic[8] = {'M', 'N', 'X', '2', 'V', 'L', 'T', '1'};
constexpr size_t kSalt = 32;

std::string hex(const uint8_t* p, size_t n) {
    std::string s;
    char b[3];
    for (size_t i = 0; i < n; i++) s += (std::snprintf(b, sizeof b, "%02x", p[i]), b);
    return s;
}
bool unhex(const std::string& s, uint8_t* p, size_t n) {
    if (s.size() != n * 2) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (std::sscanf(s.c_str() + 2 * i, "%2x", &v) != 1) return false;
        p[i] = uint8_t(v);
    }
    return true;
}
bool isThere(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f) std::fclose(f);
    return f != nullptr;
}
bool setKey(Cipher& cipher, const uint8_t* salt) {
    std::string seed = "MuseNX2 vault v1|" + platform::deviceSecret() + "|";
    seed.append(reinterpret_cast<const char*>(salt), kSalt);
    uint8_t key[32];
    net::sha256(seed.data(), seed.size(), key);
    const bool ok = cipher.setKey(key);  // a new salt for each file: a key encrypts once
    mbedtls_platform_zeroize(key, sizeof key);
    mbedtls_platform_zeroize(&seed[0], seed.size());
    return ok;
}
}  // namespace

Vault::Vault(std::string path) : path_(std::move(path)) {
    Lock lock(mutex_);
    if (!load() && !damaged_) {
        platform::randomBytes(address_.data(), address_.size());
        address_[0] = uint8_t((address_[0] & 0xfc) | 2);
        save();
    }
}

bool Vault::load() {
    if (!isThere(path_) && !isThere(path_ + ".new")) return false;
    std::string plain;
    damaged_ = true;
    if (!open(path_, plain, kMagic, 65536)) {
        logf("vault: it does not open on this machine");
        return false;
    }
    Json j = parseJson(plain);
    mbedtls_platform_zeroize(&plain[0], plain.size());
    if (!j || !unhex(str(j.get(), "address"), address_.data(), 6)) return false;
    Secrets& s = secrets_;
    s.sdkToken = str(j.get(), "sdk_token");
    s.access = str(j.get(), "access");
    s.refresh = str(j.get(), "refresh");
    s.apiUrl = str(j.get(), "api");
    s.noiseHost = str(j.get(), "noise");
    s.vmId = str(j.get(), "vm");
    s.bridgeCode = str(j.get(), "bridge");
    s.savedAt = num(j.get(), "saved_at");
    s.refreshHold = num(j.get(), "refresh_hold");
    s.flags = uint8_t(num(j.get(), "flags"));
    unhex(str(j.get(), "k"), s.proofKey.data(), 32);
    damaged_ = false;
    return true;
}

bool Vault::save() {
    Json j = newObject();
    auto add = [&](const char* key, const std::string& v) { cJSON_AddStringToObject(j.get(), key, v.c_str()); };
    add("address", hex(address_.data(), 6));
    add("sdk_token", secrets_.sdkToken);
    add("access", secrets_.access);
    add("refresh", secrets_.refresh);
    add("api", secrets_.apiUrl);
    add("noise", secrets_.noiseHost);
    add("vm", secrets_.vmId);
    add("bridge", secrets_.bridgeCode);
    add("k", hex(secrets_.proofKey.data(), 32));
    cJSON_AddNumberToObject(j.get(), "saved_at", secrets_.savedAt);
    cJSON_AddNumberToObject(j.get(), "refresh_hold", secrets_.refreshHold);
    cJSON_AddNumberToObject(j.get(), "flags", secrets_.flags);
    if (!keep(path_, text(j.get()), kMagic)) return false;
    damaged_ = false;
    return true;
}

bool Vault::keep(const std::string& path_, std::string body, const char* magic) {
    uint8_t salt[kSalt];
    Cipher cipher;
    Bytes sealed;
    bool ok = platform::randomBytes(salt, kSalt) && setKey(cipher, salt) &&
              cipher.encrypt(Bytes(magic, magic + 8), Bytes(body.begin(), body.end()), sealed);
    mbedtls_platform_zeroize(&body[0], body.size());
    const std::string next = path_ + ".new";
    FILE* f = ok ? std::fopen(next.c_str(), "wb") : nullptr;
    if (!f) return false;
    ok = std::fwrite(magic, 1, 8, f) == 8 && std::fwrite(salt, 1, kSalt, f) == kSalt && std::fwrite(sealed.data(), 1, sealed.size(), f) == sealed.size();
    ok = std::fclose(f) == 0 && ok;
#ifdef __SWITCH__
    if (ok) std::remove(path_.c_str());
#endif
    return ok && std::rename(next.c_str(), path_.c_str()) == 0;
}

bool Vault::open(const std::string& path, std::string& body, const char* magic, size_t most) {
    // The console's card does not replace a file: a cut between deleting the old one and naming the new one leaves this.
    if (FILE* whole = std::fopen(path.c_str(), "rb")) std::fclose(whole);
    else std::rename((path + ".new").c_str(), path.c_str());
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    Bytes file, plain;
    uint8_t part[16384];
    for (size_t n; file.size() <= most && (n = std::fread(part, 1, sizeof part, f)) > 0;) file.insert(file.end(), part, part + n);
    std::fclose(f);
    Cipher cipher;
    if (file.size() > most || file.size() < 8 + kSalt + 16 || std::memcmp(file.data(), magic, 8) != 0 || !setKey(cipher, file.data() + 8) ||
        !cipher.decrypt(Bytes(file.begin(), file.begin() + 8), file.data() + 8 + kSalt, file.size() - 8 - kSalt, plain))
        return false;
    body.assign(plain.begin(), plain.end());
    mbedtls_platform_zeroize(plain.data(), plain.size());
    return true;
}

Secrets Vault::get() const {
    Lock lock(mutex_);
    return secrets_;
}
bool Vault::change(const std::function<bool(Secrets&)>& f) {
    Lock lock(mutex_);
    const Secrets old = secrets_;
    if (f(secrets_) && save()) return true;
    secrets_ = old;
    return false;
}
bool Vault::put(const Secrets& s) {
    Lock lock(mutex_);
    const Secrets old = secrets_;
    secrets_ = s;
    if (save()) return true;
    secrets_ = old;
    return false;
}
std::array<uint8_t, 6> Vault::address() {
    Lock lock(mutex_);
    return address_;
}
std::string Vault::nodeId() {
    Lock lock(mutex_);
    return "gadget-" + hex(address_.data() + 3, 3);  // as mgls_stored_node_id() derives it
}

bool Vault::replace(const Credentials& c) {
    return change([&](Secrets& s) {
        s.access = c.accessToken;
        s.refresh = c.refreshToken;
        s.proofKey = c.proofKey;
        s.flags = c.flags;
        s.apiUrl = c.apiUrl;
        s.noiseHost = c.noiseHost;
        s.vmId = c.vmId;
        s.savedAt = double(std::time(nullptr));
        s.refreshHold = 0;
        return true;
    });
}

bool Vault::erase() {
    return change([](Secrets& s) {
        Secrets kept;
        kept.sdkToken = s.sdkToken;
        kept.bridgeCode = s.bridgeCode;
        s = kept;
        return true;
    });
}

bool Vault::validSdkToken(const std::string& t) {
    static const std::string last = "AEIMQUYcgkosw048";  // 43 characters of base64url carry 256 bits
    if (t.size() != 48 || t.compare(0, 5, "mgst_") != 0 || last.find(t.back()) == std::string::npos) return false;
    for (char c : t.substr(5))
        if (!std::isalnum(uint8_t(c)) && c != '_' && c != '-') return false;
    return true;
}

bool Vault::setSdkToken(const std::string& token) {
    if (!validSdkToken(token)) return false;
    return change([&](Secrets& s) { return s.sdkToken = token, true; });
}

bool Vault::importSdkToken(const std::string& path, bool& found) {
    FILE* f = std::fopen(path.c_str(), "rb");
    found = f != nullptr;
    if (!f) return true;
    char data[256];
    std::string s(data, std::fread(data, 1, sizeof data, f));
    std::fclose(f);
    const size_t at = s.find("mgst_");
    std::string token = at == std::string::npos ? "" : s.substr(at, 48);
    const bool ok = setSdkToken(token);
    if (ok) std::remove(path.c_str());
    mbedtls_platform_zeroize(data, sizeof data);
    return ok;
}
}  // namespace mnx::muse
