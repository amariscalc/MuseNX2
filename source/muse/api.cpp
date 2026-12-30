// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/api.h"

#include <cctype>
#include <ctime>

#include "core/json.h"
#include "core/log.h"

namespace mnx::muse {
std::string apiRoot(const std::string& saved) { return saved == kOldApi ? kOldApi : kApi; }
std::string noiseHost(const std::string&) { return kNoise; }  // the only one there is

std::string Vm::session() const {
    if (!id.empty()) return id;
    size_t from = url.find("://");
    from = from == std::string::npos ? 0 : from + 3;
    const std::string label = url.substr(from, url.find_first_of(".:/", from) - from);
    for (char c : label)
        if (!std::isalnum(uint8_t(c)) && c != '-') return "";
    return label;
}

std::vector<Vm> parseVms(const std::string& json, bool& ok) {
    std::vector<Vm> out;
    Json j = parseJson(json);
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(j.get(), "vm_list"), *e;
    ok = cJSON_IsArray(list) && str(j.get(), "error_title").empty() && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j.get(), "backend_error_code")) &&
         str(j.get(), "backend_error_code").empty() && num(j.get(), "backend_error_code") == 0;
    if (!ok) return out;
    cJSON_ArrayForEach(e, list) {
        Vm v{str(e, "vm_id"), str(e, "vm_ws_url"), str(e, "vm_auth_token"), str(e, "vm_name"),
             bool(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "default")))};
        if (v.url.empty()) v.url = str(e, "vm_url");
        if (!v.url.empty() && !v.token.empty()) out.push_back(v);
    }
    return out;
}

const Vm* chooseVm(const std::vector<Vm>& list, const std::string& preferred) {
    if (!preferred.empty())
        for (const Vm& v : list)
            if (v.session() == preferred) return &v;
    for (const Vm& v : list)
        if (v.main) return &v;
    return list.empty() ? nullptr : &list[0];
}

int Api::fetchVms(const std::string& root, const std::string& access, std::vector<Vm>& out) {
    net::Response r;
    std::string error;
    out.clear();
    if (net::request(trust_, "GET", root + "/fetch_vms", {{"Authorization", "Bearer " + access}, {"X-API-Version", "1.0.0"}}, "", 15, cancel_, r, error) !=
        net::HttpResult::Ok) {
        logf("muse: fetch_vms: %s", error.c_str());
        return 0;
    }
    bool ok = false;
    if (r.status == 200) out = parseVms(r.body, ok);
    logf("muse: fetch_vms: HTTP %d, %d VM%s", r.status, int(out.size()), r.status == 200 && !ok ? " (an error inside)" : "");
    return r.status;
}

int Api::wake(const std::string& root, const std::string& access, const std::string& vm, double& retryAfter) {
    net::Response r;
    std::string error;
    Json body = newObject();
    cJSON_AddStringToObject(body.get(), "vm_id", vm.c_str());
    retryAfter = -1;
    if (net::request(trust_, "POST", root + "/vm/wake", {{"Authorization", "Bearer " + access}, {"X-API-Version", "1.0.0"}, {"Content-Type", "application/json"}},
                     text(body.get()), 10, cancel_, r, error) != net::HttpResult::Ok)
        return 0;
    retryAfter = r.retryAfter();
    logf("muse: vm/wake: HTTP %d", r.status);
    return r.status;
}

// The server takes a refresh token that is one behind, never two. So one that may have been used with no answer waits
// 300 s, and that is written down before it is sent.
Api::Refresh Api::refresh(Vault& vault, const std::string& node, const std::string& used) {
    Lock one(vault.refreshing());
    const Secrets s = vault.get();
    if (!used.empty() && used != s.access) return Refresh::Ok;  // another thread has just done it
    const double now = double(std::time(nullptr));
    if (now < s.refreshHold) return Refresh::Uncertain;
    // It takes seconds: meanwhile the owner may forget the pairing, or pair again. Then what comes back is of nobody.
    auto mine = [&](Secrets& v) { return v.refresh == s.refresh && !v.refresh.empty(); };
    if (!vault.change([&](Secrets& v) { return mine(v) && (v.refreshHold = now + 300, true); })) return Refresh::Failed;
    Json body = newObject();
    cJSON_AddStringToObject(body.get(), "device_id", node.c_str());
    if (!s.sdkToken.empty()) cJSON_AddStringToObject(body.get(), "sdk_token", s.sdkToken.c_str());
    const size_t colon = s.refresh.rfind(':');
    const std::string raw = colon == std::string::npos ? s.refresh : s.refresh.substr(colon + 1);
    net::Response r;
    std::string error;
    const auto sent = net::request(trust_, "POST", apiRoot(s.apiUrl) + "/device_token/refresh",
                                   {{"Authorization", "Bearer hatch_refresh:" + raw}, {"Content-Type", "application/json"}}, text(body.get()), 15, cancel_, r, error);
    logf("muse: token refresh: %s", sent == net::HttpResult::Ok ? ("HTTP " + std::to_string(r.status)).c_str() : error.c_str());
    const bool untouched = sent == net::HttpResult::NotSent || (sent == net::HttpResult::Ok && ((r.status >= 300 && r.status < 500) || r.status == 503));
    if (sent == net::HttpResult::Ok && r.status == 200) {
        Json j = parseJson(r.body);
        const cJSON* p = cJSON_GetObjectItemCaseSensitive(j.get(), "payload");
        if (!cJSON_IsObject(p)) p = j.get();
        const std::string access = str(p, "access_token"), next = str(p, "refresh_token");
        if (!access.empty() && !next.empty()) {
            const bool kept = vault.change([&](Secrets& v) {
                if (!mine(v)) return false;
                v.access = access, v.refresh = next, v.savedAt = now, v.refreshHold = 0;
                return true;
            });
            return kept ? Refresh::Ok : Refresh::Failed;
        }
    }
    if (!untouched) return Refresh::Uncertain;
    vault.change([&](Secrets& v) { return mine(v) && (v.refreshHold = 0, true); });
    return sent == net::HttpResult::Ok && r.status == 401 ? Refresh::Refused : Refresh::Failed;
}
}  // namespace mnx::muse
