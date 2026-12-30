// MuseNX2 — SPDX-License-Identifier: MIT
#ifdef __SWITCH__
#include "platform/platform.h"

#include <SDL2/SDL.h>
#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include "audio/microphone.h"
#include "core/log.h"

extern "C" u32 __nx_applet_exit_mode;  // of libounce: 1, the end of the program is the end of the process
u32 __nx_applet_exit_mode = 0;

extern "C" __attribute__((weak)) void mi_process_info(size_t* elapsed, size_t* user, size_t* system, size_t* rss, size_t* peakRss, size_t* commit, size_t* peakCommit, size_t* faults);

namespace mnx::platform {
namespace {
constexpr char kData[] = "sdmc:/switch/MuseNX2/";
bool romfs = false, nifm = false, psm = false, sockets = false;
Result socketsResult = 0;
SDL_atomic_t workers;
// The console asks to close, from HOME: then the program has to end as an installed one does. Going back to the loader would
// leave a black screen. Without the lock, the console ends a program at once and in the middle of whatever it does; with it, it
// waits up to 15 seconds.
AppletHookCookie hook;
bool asked = false, locked = false;
void heard(AppletHookType what, void*) {
    if (what == AppletHookType_OnExitRequest) asked = true;
}

std::string code(Result rc) {
    char text[32];
    SDL_snprintf(text, sizeof text, "0x%08x", unsigned(rc));
    return text;
}
}  // namespace

bool init() {
    appletHook(&hook, heard, nullptr);
    locked = R_SUCCEEDED(appletLockExit());
    romfs = R_SUCCEEDED(romfsInit());
    nifm = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    psm = R_SUCCEEDED(psmInitialize());
    socketsResult = socketInitializeDefault();
    sockets = R_SUCCEEDED(socketsResult);
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/MuseNX2", 0777);
    mkdir("sdmc:/switch/MuseNX2/rooms", 0777);
    return romfs;
}

void exit() {
    if (sockets) socketExit();
    if (psm) psmExit();
    if (nifm) nifmExit();
    if (romfs) romfsExit();
    psm = nifm = romfs = sockets = false;
    appletUnhook(&hook);
    if (asked) __nx_applet_exit_mode = 1;
    if (locked) appletUnlockExit();
    locked = false;
}

void abandon() {
    if (locked) appletUnlockExit();
    svcExitProcess();
    for (;;) svcSleepThread(1'000'000'000);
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
    if (R_FAILED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) ||
        R_FAILED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)))
        return false;
    // The heap takes all the memory when the program starts, so to the system it is all in use, and libounce's malloc is
    // mimalloc, which knows how much of it has been given.
    size_t none[5], given = 0;
    if (mi_process_info) mi_process_info(&none[0], &none[1], &none[2], &none[3], &none[4], &given, &none[0], &none[1]);
    if (given) used = std::min<uint64_t>(used, given);
    return true;
}

std::string audioOutput() {
    AudioDeviceName name{};
    if (R_FAILED(auddevInitialize())) return "";
    const Result rc = auddevGetActiveAudioDeviceName(&name);
    auddevExit();
    return R_SUCCEEDED(rc) ? std::string(name.name, strnlen(name.name, sizeof name.name)) : "";
}

int64_t freeSpace() {
    s64 bytes = 0;
    FsFileSystem* card = fsdevGetDeviceFileSystem("sdmc");
    return card && R_SUCCEEDED(fsFsGetFreeSpace(card, "/", &bytes)) ? int64_t(bytes) : -1;
}

std::string deviceSecret() {
    SetSysSerialNumber serial{};
    Result rc = setsysInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = setsysGetSerialNumber(&serial);
        setsysExit();
    }
    // With no serial the vault still encrypts, but a copy would open on another console: it is said in the report.
    return R_SUCCEEDED(rc) && serial.number[0] ? std::string(serial.number, strnlen(serial.number, sizeof serial.number)) : "";
}

std::string localAddress() {
    u32 ip = 0;
    if (!nifm || R_FAILED(nifmGetCurrentIpAddress(&ip)) || !ip) return "";
    char text[20];
    SDL_snprintf(text, sizeof text, "%u.%u.%u.%u", ip & 255, ip >> 8 & 255, ip >> 16 & 255, ip >> 24);
    return text;
}

bool askText(const std::string& title, size_t most, std::string& out) {
    SwkbdConfig keyboard;
    if (R_FAILED(swkbdCreate(&keyboard, 0))) return false;
    std::string text(most + 1, '\0');
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, title.c_str());
    swkbdConfigSetStringLenMax(&keyboard, u32(most));
    const Result rc = swkbdShow(&keyboard, &text[0], text.size());
    swkbdClose(&keyboard);
    if (R_SUCCEEDED(rc)) out = text.c_str();
    std::memset(&text[0], 0, text.size());
    return R_SUCCEEDED(rc);
}

void describe(diag::Report& report) {
    using diag::Status;
    u64 mask = 0;
    int cores = 0;
    if (R_SUCCEEDED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)))
        for (int i = 0; i < 64; i++) cores += int(mask >> i & 1);
    const AppletType type = appletGetAppletType();
    report.set("system", Status::Available,
               "firmware " + firmware() + ", " + std::to_string(cores) + " cores, " + (docked() ? "docked, " : "handheld, ") +
                   (type == AppletType_Application || type == AppletType_SystemApplication ? "application" : "applet " + std::to_string(int(type))));
    // An applet has little memory, and several videos may not fit.
    report.set("mode", type == AppletType_Application || type == AppletType_SystemApplication ? Status::Available : Status::Pending,
               type == AppletType_Application || type == AppletType_SystemApplication ? "" : "applet mode: less memory");
    report.set("sockets", sockets ? Status::Available : Status::Error, sockets ? localAddress() : code(socketsResult));
    // A key of this chip's own would be better than the serial number (docs/SECURITY.md). It is only asked whether the service opens.
    const Result spl = splCryptoInitialize();
    if (R_SUCCEEDED(spl)) splCryptoExit();
    report.set("secure_keys", R_SUCCEEDED(spl) ? Status::Pending : Status::Unsupported, "spl:mig " + code(spl) + (R_SUCCEEDED(spl) ? ", not used yet" : ""));
    report.set("vault_key", deviceSecret().empty() ? Status::Pending : Status::Available, deviceSecret().empty() ? "not tied to this console" : "");
}

void probeBluetooth(diag::Report& report) {
    using diag::Status;
    // The services of any application (btm:u): scanning for devices, which is what a central does first.
    Result rc = btmuInitialize();
    if (R_FAILED(rc)) {
        report.set("ble_central", Status::Error, "btmuInitialize " + code(rc));
        report.set("ble_scan", Status::Error, "no service");
    } else {
        report.set("ble_central", Status::Available, "btm:u open");
        BtdrvBleAdvertisePacketParameter filter{};
        std::string how;
        bool found = false;
        for (u16 id : {u16(1), u16(0xffff)}) {  // the two that libounce documents
            rc = btmuGetBleScanFilterParameter(id, &filter);
            how += "filter " + std::to_string(id) + " " + code(rc) + "; ";
            if (R_SUCCEEDED(rc)) {
                found = true;
                break;
            }
        }
        if (!found) {
            report.set("ble_scan", Status::Error, how);
        } else {
            Event event{};
            const Result events = btmuAcquireBleScanEvent(&event);
            rc = btmuStartBleScanForGeneral(filter);
            how += "start " + code(rc) + "; event " + code(events);
            if (R_SUCCEEDED(rc)) {
                bool signalled = false;
                if (R_SUCCEEDED(events)) signalled = R_SUCCEEDED(eventWait(&event, 3'000'000'000ull));
                else svcSleepThread(3'000'000'000ll);
                static BtdrvBleScanResult results[10];
                u8 total = 0;
                const Result got = btmuGetBleScanResultsForGeneral(results, 10, &total);
                const Result stop = btmuStopBleScanForGeneral();
                how += std::string(signalled ? " signalled" : " silent") + "; results " + code(got) + ", " + std::to_string(int(total)) + "; stop " + code(stop);
                rc = got;
            }
            if (R_SUCCEEDED(events)) eventClose(&event);
            report.set("ble_scan", R_SUCCEEDED(rc) ? Status::Available : Status::Error, how);
        }
        btmuExit();
    }
    // The other role, which pairing needs. Here the service is only asked whether it opens: muse/native_radio tells, step
    // by step, whether a server can be made with it (ble_server in the report).
    rc = btdrvInitialize();
    if (R_SUCCEEDED(rc)) btdrvExit();
    report.set("ble_peripheral", R_SUCCEEDED(rc) ? Status::Available : Status::Error, "btdrv " + code(rc) + (R_SUCCEEDED(rc) ? ", open" : ""));
}

void probeAnnounce(diag::Report& report, double seconds) {
    using diag::Status;
    Result rc = btdrvInitialize();
    std::string how = "btdrv " + code(rc);
    if (R_FAILED(rc)) return report.set("ble_announce", Status::Error, how);
    BtdrvBleAdvertisePacketData data{};
    data.adv_data_mask = BtdrvBleAdBit_Flags | BtdrvBleAdBit_Manufacturer;
    data.flag = BtdrvBleAdFlag_GeneralDiscovery;
    const u8 mark[] = {0xff, 0xff, 'M', 'N', 'X', '2'};  // 0xffff: the company number for tests
    data.manu_data_len = sizeof mark;
    std::memcpy(data.manu_data, mark, sizeof mark);
    const Result set = btdrvSetBleAdvertiseData(&data);
    const Result on = R_SUCCEEDED(set) ? btdrvSetBleVisibility(true, false) : set;  // seen, and nobody may connect
    if (R_SUCCEEDED(on)) svcSleepThread(s64(seconds * 1e9));
    const Result off = R_SUCCEEDED(on) ? btdrvSetBleVisibility(false, false) : on;
    btdrvExit();
    how += "; data " + code(set) + "; visible " + code(on) + "; hidden " + code(off);
    // What it answers is not what goes out: only another device can see it.
    report.set("ble_announce", R_FAILED(on) ? Status::Error : Status::Pending, how + (R_FAILED(on) ? "" : "; look for MNX2 with a phone's scanner"));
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
        if (!wanted_.empty() && wanted_ != name_)
            for (u32 i = 1; i < count && i < 4; i++)
                if (wanted_ == names[i]) {  // another one: the default that audinInitialize opened closes first
                    char given[0x100] = {};
                    u32 hz = 0, many = 0;
                    PcmFormat format;
                    AudioInState state;
                    serviceClose(audinGetServiceSession_AudioIn());
                    rc = audinOpenAudioIn(names[i], given, 48000, 2, &hz, &many, &format, &state);
                    if (R_FAILED(rc)) return failed(error, "audinOpenAudioIn", rc);
                    name_ = names[i];
                }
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

    std::vector<std::string> names() override {
        std::vector<std::string> all;
        char names[4][0x100] = {};
        u32 count = 0;
        const bool open = service_;
        if (!open && R_FAILED(audinInitialize())) return all;
        if (R_SUCCEEDED(audinListAudioIns(&names[0][0], 4, &count)))
            for (u32 i = 0; i < std::min<u32>(count, 4); i++) all.emplace_back(names[i], strnlen(names[i], 0x100));
        if (!open) audinExit();
        return all;
    }
    void choose(const std::string& name) override { wanted_ = name; }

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
    std::string wanted_;
    std::string name_;
    bool service_ = false, started_ = false;
};
}  // namespace
std::unique_ptr<CaptureDevice> makeCaptureDevice() { return std::make_unique<AudinCapture>(); }
}  // namespace mnx::audio
#endif
