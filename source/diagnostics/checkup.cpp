// MuseNX2 — SPDX-License-Identifier: MIT
#include "diagnostics/checkup.h"

#include <cstdio>

#include "core/log.h"
#include "muse/api.h"
#include "platform/platform.h"

namespace mnx::diag {
void Checkup::add(const std::string& id, Status status, const std::string& detail) {
    logf("check %s: %s%s%s", id.c_str(), statusId(status), detail.empty() ? "" : " | ", detail.c_str());
    if (FILE* f = partial.empty() ? nullptr : std::fopen(partial.c_str(), "a")) {
        std::fprintf(f, "%s: %s%s%s\n", id.c_str(), statusId(status), detail.empty() ? "" : " | ", detail.c_str());
        std::fclose(f);
    }
    Lock lock(mutex_);
    found_.set(id, status, detail);
}

void Checkup::collect(Report& report) {
    Lock lock(mutex_);
    for (const Item& i : found_.items()) report.set(i.id, i.status, i.detail);
    found_ = {};
}

bool Checkup::start(const std::string& video) {
    if (running_) return false;
    stop();
    stop_ = false;
    running_ = true;
    done_ = 0;
    video_ = video;
    thread_ = SDL_CreateThread([](void* self) {
        platform::enterWorker();
        static_cast<Checkup*>(self)->run();
        return 0;
    }, "checkup", this);
    if (!thread_) running_ = false;
    return thread_ != nullptr;
}

void Checkup::stop() {
    stop_ = true;
    if (thread_) SDL_WaitThread(thread_, nullptr);
    thread_ = nullptr;
}

void Checkup::run() {
    char text[256];
    if (!partial.empty()) std::remove(partial.c_str());
    auto step = [&](const char* what) { if (mark) mark(what); };
    step("check: network");
    auto server = [&](const char* id, const std::string& host) {
        net::TlsStream s;
        std::string error;
        const bool ok = s.open(host, 443, trust_, 12, &stop_, error);
        const net::TlsInfo& i = s.info();
        const bool named = !i.address.empty() || ok;
        std::snprintf(text, sizeof text, "%s, %.0f ms", named ? i.address.c_str() : error.c_str(), i.dnsMs);
        add(std::string("dns_") + id, named ? Status::Available : Status::Error, text);
        if (ok) std::snprintf(text, sizeof text, "%s, %s, %.0f + %.0f ms", i.version.c_str(), i.cipher.c_str(), i.connectMs, i.handshakeMs);
        else std::snprintf(text, sizeof text, "%s", error.c_str());
        add(std::string("tls_") + id, ok ? Status::Available : Status::Error, text);
        done_++;
        return ok;
    };
    const bool online = server("api", "api.muse.ai");
    if (!stop_) server("link", muse::kNoise);
    if (!stop_) {
        // The same server under a name that is not its own: a client that checks must refuse.
        net::Trust wrong = trust_;
        wrong.routes["wrong-name.invalid"] = {"api.muse.ai", 443};
        net::TlsStream s;
        std::string error;
        const bool taken = s.open("wrong-name.invalid", 443, wrong, 12, &stop_, error);
        const bool refused = !taken && error.find("certificate refused") == 0;
        add("tls_check", refused ? Status::Available : taken ? Status::Error : Status::Pending,
            refused ? "a wrong name is refused" : taken ? "A WRONG NAME WAS TAKEN" : online ? error : "offline");
        done_++;
    }
    if (!stop_) {
        step("check: bluetooth");
        Report bluetooth;
        platform::probeBluetooth(bluetooth);
        for (const Item& i : bluetooth.items()) add(i.id, i.status, i.detail);
        done_++;
    }
    for (int hardware = 0; hardware < 2 && !stop_; hardware++, done_++) {
        const char* id = hardware ? "decoder_hw" : "decoder_sw";
        media::Clip::DecoderFactory factory;
        if (hardware) factory = media::makeHardwareDecoder;
        if (video_.empty() || (hardware && !media::makeHardwareDecoder())) {
            add(id, video_.empty() ? Status::Pending : Status::Unsupported, video_.empty() ? "no room to try" : "");
            continue;
        }
        step(hardware ? "decoder: hardware test" : "check: decoder");
        decoder_.start(video_, factory);
        DecoderTest::Result r;
        while ((r = decoder_.result()).state == DecoderTest::State::Running) SDL_Delay(10);
        const bool ok = r.state == DecoderTest::State::Passed;
        std::snprintf(text, sizeof text, "%s%d frames, %.2f ms", ok ? "" : (r.error + ", ").c_str(), r.frames, r.milliseconds);
        add(id, ok ? Status::Available : Status::Error, text);
    }
    step("");
    running_ = false;
}
}  // namespace mnx::diag
