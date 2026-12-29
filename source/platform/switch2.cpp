// MuseNX2 — SPDX-License-Identifier: MIT
#ifdef __SWITCH__
#include "platform/platform.h"

#include <SDL2/SDL.h>
#include <switch.h>
#include <sys/stat.h>

#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include "audio/microphone.h"
#include "core/log.h"

namespace mnx::platform {
namespace {
constexpr char kData[] = "sdmc:/switch/MuseNX2/";
bool romfs = false, nifm = false, psm = false;
SDL_atomic_t workers;

std::string code(Result rc) {
    char text[32];
    SDL_snprintf(text, sizeof text, "0x%08x", unsigned(rc));
    return text;
}
}  // namespace

bool init() {
    romfs = R_SUCCEEDED(romfsInit());
    nifm = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    psm = R_SUCCEEDED(psmInitialize());
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/MuseNX2", 0777);
    mkdir("sdmc:/switch/MuseNX2/rooms", 0777);
    return romfs;
}

void exit() {
    if (psm) psmExit();
    if (nifm) nifmExit();
    if (romfs) romfsExit();
    psm = nifm = romfs = false;
}

const char* name() { return "Nintendo Switch 2"; }
std::string assetPath(const std::string& relative) { return "romfs:/" + relative; }
std::string dataPath(const std::string& relative) { return kData + relative; }

std::string firmware() {
    u32 v = hosversionGet();
    return std::to_string(HOSVER_MAJOR(v)) + "." + std::to_string(HOSVER_MINOR(v)) + "." + std::to_string(HOSVER_MICRO(v));
}

void enterWorker() {
    // SDL starts every thread on the default core. The process may use several: take the next one that is not the
    // drawing's.
    u64 mask = 0;
    if (R_FAILED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))) return;
    const u32 here = svcGetCurrentProcessorNumber();
    int cores[64], count = 0;
    for (u32 i = 0; i < 64; i++)
        if ((mask >> i & 1) && i != here) cores[count++] = int(i);
    if (!count) return;
    const int core = cores[unsigned(SDL_AtomicAdd(&workers, 1)) % unsigned(count)];
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
}

Network network() {
    Network n;
    if (!nifm) return n;
    NifmInternetConnectionType type;
    NifmInternetConnectionStatus status;
    u32 bars = 0;
    n.known = true;
    if (R_FAILED(nifmGetInternetConnectionStatus(&type, &bars, &status))) return n;  // no connection answers an error
    n.up = status == NifmInternetConnectionStatus_Connected;
    n.wifi = type == NifmInternetConnectionType_WiFi;
    n.bars = int(bars);
    return n;
}

int battery(bool& charging) {
    u32 percent = 0;
    PsmChargerType charger = PsmChargerType_Unconnected;
    if (!psm || R_FAILED(psmGetBatteryChargePercentage(&percent)) || percent > 100) return -1;
    charging = R_SUCCEEDED(psmGetChargerType(&charger)) && charger != PsmChargerType_Unconnected;
    return int(percent);
}

bool docked() { return appletGetOperationMode() == AppletOperationMode_Console; }

bool randomBytes(uint8_t* out, size_t size) {
    if (R_FAILED(csrngInitialize())) return false;
    bool ok = R_SUCCEEDED(csrngGetRandomBytes(out, size));
    csrngExit();
    return ok;
}

bool memory(uint64_t& used, uint64_t& total) {
    return R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
           R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0));
}

void probe(diag::Report& report) {
    using diag::Status;
    Result rc = sslInitialize(1);
    if (R_SUCCEEDED(rc)) {
        SslContext context;
        rc = sslCreateContext(&context, SslVersion_TlsV12);
        if (R_SUCCEEDED(rc)) sslContextClose(&context);
        sslExit();
    }
    // The service answers; that a server is reached and verified is another matter, and 0.2.0's.
    if (R_SUCCEEDED(rc))
        report.set("tls", Status::Pending, "ssl: context TLS 1.2 OK, no server tried");
    else
        report.set("tls", Status::Error, "ssl " + code(rc));

    rc = btInitialize();
    if (R_SUCCEEDED(rc)) btExit();
    if (R_SUCCEEDED(rc))
        report.set("ble_central", Status::Pending, "bt: service open, no scan tried");
    else
        report.set("ble_central", Status::Error, "bt " + code(rc));

    // Pairing needs the console to be the peripheral (a GATT server that advertises). libounce declares those calls in
    // btdrv, a service of the system's; this only asks whether it opens. It changes nothing in the radio.
    rc = btdrvInitialize();
    if (R_SUCCEEDED(rc)) btdrvExit();
    if (R_SUCCEEDED(rc))
        report.set("ble_peripheral", Status::Pending, "btdrv: service open, GATT server not tried");
    else
        report.set("ble_peripheral", Status::Error, "btdrv " + code(rc));
}
}  // namespace mnx::platform

namespace mnx::audio {
namespace {
// audin gives 48 kHz blocks into buffers that it owns until it releases them.
class AudinCapture final : public CaptureDevice {
public:
    ~AudinCapture() override { close(); }

    Open open(std::string& error) override {
        char names[4][0x100] = {};
        u32 count = 0;
        Result rc = audinInitialize();
        if (R_FAILED(rc)) return failed(error, "audinInitialize", rc);
        service_ = true;
        rc = audinListAudioIns(&names[0][0], 4, &count);
        if (R_FAILED(rc)) return failed(error, "audinListAudioIns", rc);
        if (!count) {
            close();
            return Open::NoDevice;
        }
        name_ = names[0];
        rc = audinStartAudioIn();
        if (R_FAILED(rc)) return failed(error, "audinStartAudioIn", rc);
        started_ = true;
        const size_t bytes = size_t(rate()) / 50 * size_t(channels()) * 2;  // 20 ms
        const size_t size = (bytes + 0xfff) & ~size_t(0xfff);
        for (AudioInBuffer& b : buffers_) {
            b = {};
            b.buffer = memalign(0x1000, size);
            if (!b.buffer) return failed(error, "memalign", 0);
            std::memset(b.buffer, 0, size);
            armDCacheFlush(b.buffer, size);
            b.buffer_size = size;
            b.data_size = bytes;
            rc = audinAppendAudioInBuffer(&b);
            if (R_FAILED(rc)) return failed(error, "audinAppendAudioInBuffer", rc);
        }
        return Open::Ok;
    }

    void close() override {
        if (started_) audinStopAudioIn();
        if (service_) audinExit();
        started_ = service_ = false;
        for (AudioInBuffer& b : buffers_) {
            std::free(b.buffer);
            b = {};
        }
    }

    int rate() const override { return int(audinGetSampleRate()); }
    int channels() const override { return int(audinGetChannelCount()); }
    std::string name() const override { return name_; }

    bool read(std::vector<int16_t>& out) override {
        for (int i = 0; i < kBuffers; i++) {
            AudioInBuffer* b = nullptr;
            u32 count = 0;
            if (R_FAILED(audinGetReleasedAudioInBuffer(&b, &count))) return false;
            if (!count || !b) break;
            armDCacheFlush(b->buffer, b->buffer_size);
            const int16_t* samples = static_cast<const int16_t*>(b->buffer);
            out.insert(out.end(), samples, samples + b->data_size / 2);
            if (R_FAILED(audinAppendAudioInBuffer(b))) return false;
        }
        return true;
    }

private:
    static constexpr int kBuffers = 4;
    Open failed(std::string& error, const char* call, Result rc) {
        error = std::string(call) + " " + platform::code(rc);
        logf("microphone: %s", error.c_str());
        close();
        return Open::Failed;
    }
    AudioInBuffer buffers_[kBuffers] = {};
    std::string name_;
    bool service_ = false, started_ = false;
};
}  // namespace
std::unique_ptr<CaptureDevice> makeCaptureDevice() { return std::make_unique<AudinCapture>(); }
}  // namespace mnx::audio
#endif
