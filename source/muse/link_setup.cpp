// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/link_setup.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "core/log.h"
#include "mg_link_setup.h"

namespace mnx::muse {
struct LinkSetup::Impl {
    Options options;
    SetupPeripheral& peripheral;
    CredentialStore& store;
    mgls_config_t config{};
    mgls_t core{};
    alignas(mgls_workspace_t) uint8_t workspace[sizeof(mgls_workspace_t)] = {};
    bool lent = false;
    int status = MGLS_E_CONFIG;
    uint32_t join = 0;

    static Credentials read(const mgls_credentials_t& in) {
        Credentials out;
        out.accessToken.assign(in.access_token, in.access_len);
        out.refreshToken.assign(in.refresh_token, in.refresh_len);
        if (in.k) std::copy(in.k, in.k + 32, out.proofKey.begin());
        out.flags = in.flags;
        if (in.api_url_v2) out.apiUrl = in.api_url_v2;
        if (in.noise_host) out.noiseHost = in.noise_host;
        if (in.preferred_vm_id) out.vmId = in.preferred_vm_id;
        return out;
    }

    Impl(Options o, SetupPeripheral& p, CredentialStore& s) : options(std::move(o)), peripheral(p), store(s) {
        config.ctx = this;
        config.bd_addr = options.address.data();
        config.firmware_version = options.version.c_str();
        config.mgcommands = 0;  // the musegadgets service is not served
        config.borrow = [](void* c, size_t need) -> void* {
            Impl& me = *static_cast<Impl*>(c);
            if (me.lent || need > sizeof me.workspace) return nullptr;
            me.lent = true;
            return me.workspace;
        };
        config.release = [](void* c, void*) { static_cast<Impl*>(c)->lent = false; };
        config.notify = [](void* c, const uint8_t* data, size_t size) {
            switch (static_cast<Impl*>(c)->peripheral.notify(data, size)) {
                case SetupPeripheral::Notify::Queued: return MGLS_OK;
                case SetupPeripheral::Notify::Busy: return MGLS_AGAIN;
                default: return -1;
            }
        };
        config.disconnect = [](void* c) { static_cast<Impl*>(c)->peripheral.disconnect(); };
        config.random = [](void* c, uint8_t* out, size_t size) {
            Impl& me = *static_cast<Impl*>(c);
            return me.options.random && me.options.random(out, size) ? 0 : -1;
        };
        config.commit = [](void* c, const mgls_credentials_t* in) {
            return static_cast<Impl*>(c)->store.replace(read(*in)) ? 0 : -1;
        };
        // The console is already on the network, so the phone's Wi-Fi name and password are not used nor kept: what is
        // checked in that step is that Muse takes the tokens.
        config.wifi = MGLS_WIFI_OPTIONAL;
        config.wifi_join = [](void* c, uint32_t token, const mgls_credentials_t* in) {
            Impl& me = *static_cast<Impl*>(c);
            me.join = token;
            mgls_wifi_progress(&me.core, token, MGLS_WIFI_CONNECTED);
            if (me.options.verify) me.options.verify(read(*in));
            else mgls_wifi_progress(&me.core, token, MGLS_WIFI_READY);
            return 0;
        };
        config.erase = [](void* c) { return static_cast<Impl*>(c)->store.erase() ? 0 : -1; };
        config.sdk_token = [](void* c, size_t* size) -> const char* {
            const std::string& token = static_cast<Impl*>(c)->options.sdkToken;
            *size = token.size();
            return token.empty() ? nullptr : token.c_str();
        };
        config.event = [](void* c, enum mgls_event e) {
            Impl& me = *static_cast<Impl*>(c);
            if (me.options.onEvent) me.options.onEvent(Event(int(e) - int(MGLS_EV_SESSION_STARTED)));
        };
        config.log = [](void*, const char* format, long a, long b) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
#pragma GCC diagnostic ignored "-Wformat-security"
            char line[200];
            snprintf(line, sizeof line, format, a, b);
#pragma GCC diagnostic pop
            logf("link setup: %s", line);
        };
        config.set_up = [](void* c) { return static_cast<Impl*>(c)->store.has(); };
        config.may_prompt = [](void*, uint32_t since) { return since >= MGLS_RESETUP_PROMPT_MS; };
        status = mgls_init(&core, &config);
    }
};

static_assert(int(LinkSetup::Event::Ended) == MGLS_EV_SESSION_ENDED - MGLS_EV_SESSION_STARTED,
              "the events follow mgls_event's order");

LinkSetup::LinkSetup(Options options, SetupPeripheral& peripheral, CredentialStore& store)
    : impl_(std::make_unique<Impl>(std::move(options), peripheral, store)) {}

LinkSetup::~LinkSetup() { mgls_abort(&impl_->core); }

bool LinkSetup::ready() const { return impl_->status == MGLS_OK; }
void LinkSetup::connected(uint32_t ms) { mgls_connected(&impl_->core, ms); }
void LinkSetup::disconnected() { mgls_disconnected(&impl_->core); }
void LinkSetup::mtu(uint16_t bytes) { mgls_mtu_changed(&impl_->core, bytes); }
void LinkSetup::receive(const uint8_t* data, size_t size) { mgls_rx(&impl_->core, data, size); }
void LinkSetup::poll(uint32_t ms) { mgls_poll(&impl_->core, ms); }
bool LinkSetup::waitingForUser() const { return mgls_confirm_armed(&impl_->core); }
uint32_t LinkSetup::promptShown() const { return mgls_prompt_seq(&impl_->core); }
bool LinkSetup::confirm(uint32_t shown) { return mgls_confirm_gesture(&impl_->core, shown); }
void LinkSetup::verified(bool ok) { mgls_wifi_progress(&impl_->core, impl_->join, ok ? MGLS_WIFI_READY : MGLS_WIFI_AUTH_FAILED); }
bool LinkSetup::dismiss() { return mgls_dismiss(&impl_->core); }

std::string LinkSetup::advertisedName() const {
    char name[30];
    size_t n = mgls_format_name(name, sizeof name, "NX2", impl_->options.address.data());
    return std::string(name, n);
}

std::array<uint8_t, 26> LinkSetup::advertisement() const {
    std::array<uint8_t, 26> out{};
    mgls_adv_build(out.data(), out.size(), impl_->store.has());
    return out;
}

namespace {
struct Collector final : SetupPeripheral {
    std::vector<uint8_t> message;
    Notify notify(const uint8_t* data, size_t size) override {
        const size_t skip = size >= 3 && data[0] == 0xFE ? 3 : 0;  // FE, index, total
        message.insert(message.end(), data + skip, data + size);
        return Notify::Queued;
    }
    void disconnect() override {}
};
struct EmptyStore final : CredentialStore {
    bool has() const override { return false; }
    bool replace(const Credentials&) override { return false; }
    bool erase() override { return true; }
};
}  // namespace

bool LinkSetup::selfTest(std::string& detail) {
    Collector phone;
    EmptyStore store;
    Options options;
    options.address = {2, 0, 0, 0, 0, 1};
    options.version = "self-test";
    options.random = [](uint8_t* out, size_t size) {  // no key is made in this exchange
        for (size_t i = 0; i < size; i++) out[i] = uint8_t(i);
        return true;
    };
    LinkSetup setup(std::move(options), phone, store);
    if (!setup.ready()) {
        detail = "mgls_init";
        return false;
    }
    static const char ask[] = "{\"action\":\"get_device_info\"}";
    setup.connected(0);
    setup.mtu(185);
    setup.receive(reinterpret_cast<const uint8_t*>(ask), sizeof ask - 1);
    for (uint32_t ms = 0; ms < 1000; ms += 50) setup.poll(ms);
    setup.disconnected();
    std::string answer(phone.message.begin(), phone.message.end());
    if (answer.find("\"device_info\"") == std::string::npos || answer.find("\"pairing_protocol\":5") == std::string::npos) {
        detail = "device_info";
        return false;
    }
    detail = "Link setup v5";
    return true;
}
}  // namespace mnx::muse
