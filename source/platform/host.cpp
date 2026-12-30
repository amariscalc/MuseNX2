// MuseNX2 — SPDX-License-Identifier: MIT
#ifndef __SWITCH__
#include "platform/platform.h"

#include <SDL2/SDL.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

#include <cstdio>
#include <cstdlib>

#include "audio/microphone.h"
#include "muse/native_radio.h"

namespace mnx::platform {
namespace {
std::string variable(const char* key, const char* fallback) {
    const char* v = std::getenv(key);
    return v ? v : fallback;
}
}  // namespace

bool init() {
    mkdir(dataPath("").c_str(), 0755);
    mkdir(dataPath("rooms").c_str(), 0755);
    return true;
}
void exit() {}
std::string audioOutput() { return ""; }
void abandon() { std::_Exit(70); }
const char* name() { return "Computer (development)"; }
std::string assetPath(const std::string& relative) { return variable("MUSENX2_ASSETS", "assets") + "/" + relative; }
std::string dataPath(const std::string& relative) { return variable("MUSENX2_DATA", "build/host/data") + "/" + relative; }
std::string firmware() { return SDL_GetPlatform(); }
void enterWorker() {}
Network network() { return {true, variable("MUSENX2_NETWORK", "1") == "1", true, 3}; }
int battery(bool& charging) {
    charging = false;
    return -1;
}
bool docked() { return true; }

bool randomBytes(uint8_t* out, size_t size) {
    FILE* f = std::fopen("/dev/urandom", "rb");
    bool ok = f && std::fread(out, 1, size, f) == size;
    if (f) std::fclose(f);
    return ok;
}

std::string deviceSecret() { return variable("MUSENX2_DEVICE", "a computer"); }
std::string localAddress() { return "127.0.0.1"; }
bool askText(const std::string&, size_t, std::string&) { return false; }

bool memory(uint64_t& used, uint64_t& total) {
    long pages = 0, x = 0;
    FILE* f = std::fopen("/proc/self/statm", "r");
    if (!f) return false;
    const bool ok = std::fscanf(f, "%ld %ld", &x, &pages) == 2;
    std::fclose(f);
    used = uint64_t(pages) * 4096, total = 4ull << 30;
    return ok;
}
int64_t freeSpace() {
    struct statvfs s;
    return ::statvfs(dataPath("").c_str(), &s) == 0 ? int64_t(s.f_bavail) * int64_t(s.f_frsize) : -1;
}

void describe(diag::Report& report) {
    report.set("system", diag::Status::Available, SDL_GetPlatform());
    report.set("sockets", diag::Status::Available, localAddress());
}
void probeAnnounce(diag::Report& report, double) { report.set("ble_announce", diag::Status::Unsupported, "console only"); }
void probeBluetooth(diag::Report& report) {
    report.set("ble_central", diag::Status::Unsupported, "console only");
    report.set("ble_scan", diag::Status::Unsupported, "console only");
    report.set("ble_peripheral", diag::Status::Unsupported, "console only");
}
}  // namespace mnx::platform

namespace mnx::audio {
namespace {
class SdlCapture final : public CaptureDevice {
public:
    ~SdlCapture() override { close(); }
    Open open(std::string& error) override {
        if (SDL_GetNumAudioDevices(1) <= 0) return Open::NoDevice;
        SDL_AudioSpec want{}, have{};
        want.freq = 48000;
        want.format = AUDIO_S16SYS;
        want.channels = 1;
        want.samples = 512;
        id_ = SDL_OpenAudioDevice(nullptr, 1, &want, &have, 0);
        if (!id_) {
            error = SDL_GetError();
            return Open::Failed;
        }
        SDL_PauseAudioDevice(id_, 0);
        return Open::Ok;
    }
    void close() override {
        if (id_) SDL_CloseAudioDevice(id_);
        id_ = 0;
    }
    int rate() const override { return 48000; }
    int channels() const override { return 1; }
    std::string name() const override { return "SDL"; }
    bool read(std::vector<int16_t>& out) override {
        size_t n = SDL_GetQueuedAudioSize(id_) / 2;
        out.resize(n);
        out.resize(SDL_DequeueAudio(id_, out.data(), Uint32(n * 2)) / 2);
        return true;
    }

private:
    SDL_AudioDeviceID id_ = 0;
};
}  // namespace
std::unique_ptr<CaptureDevice> makeCaptureDevice() { return std::make_unique<SdlCapture>(); }
}  // namespace mnx::audio

namespace mnx::muse {
std::unique_ptr<GattPort> makeGattPort() { return nullptr; }
}  // namespace mnx::muse
#endif
