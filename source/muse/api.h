// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

#include "muse/vault.h"
#include "network/http.h"

namespace mnx::muse {
// The servers that the SDK allows (linux/src/musegadget/server_hosts.py). The credentials go to no other.
constexpr char kApi[] = "https://api.muse.ai", kOldApi[] = "https://hatch-api.meta.ai", kNoise[] = "hatch.metaaivm.com";
std::string apiRoot(const std::string& saved);
std::string noiseHost(const std::string& saved);

struct Vm {
    std::string id, url, token, name;
    bool main = false;
    std::string session() const;  // the id to connect with
};
std::vector<Vm> parseVms(const std::string& json, bool& ok);
const Vm* chooseVm(const std::vector<Vm>& list, const std::string& preferred);

// The calls of the SDK's muse_api.py. They block: a worker thread makes them.
class Api {
public:
    Api(const net::Trust& trust, const std::atomic<bool>* cancel) : trust_(trust), cancel_(cancel) {}
    int fetchVms(const std::string& root, const std::string& access, std::vector<Vm>& out);  // HTTP status, 0: no answer
    int wake(const std::string& root, const std::string& access, const std::string& vm, double& retryAfter);
    enum class Refresh { Ok, Refused, Failed, Uncertain };
    // `used` is the access token that was refused; with it, a pair that has changed meanwhile is not refreshed again.
    Refresh refresh(Vault& vault, const std::string& node, const std::string& used = "");

private:
    const net::Trust& trust_;
    const std::atomic<bool>* cancel_;
};
}  // namespace mnx::muse
