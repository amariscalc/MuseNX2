// MuseNX2 — SPDX-License-Identifier: MIT
// Host tests. FakeTransport and FakeMic are mocks: they stand in for Muse and for a microphone.
#include <SDL2/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <deque>
#include <sys/stat.h>
#include <unistd.h>
#include "core/guard.h"
#include "core/pace.h"
#include "core/watchdog.h"
#include "audio/lips.h"
#include "avatar/mood.h"
#include "diagnostics/advice.h"
#include "media/loader.h"
#include "muse/native_radio.h"
#include "muse/pairing.h"
#include "network/weather.h"
#include "ui/atmosphere.h"
#include "core/ini.h"
#include "ui/app.h"
#include "muse/link_setup.h"
#include "audio/vad.h"
#include "audio/babble.h"
#include "avatar/pack.h"
#include "core/zip.h"
#include "avatar/dress.h"
#include "core/agenda.h"
#include "muse/chat.h"
#include "ui/world_view.h"
#include "world/life.h"
#include <set>
#include "audio/gain.h"
#include "avatar/lips.h"
#include "model/gltf.h"
#include "media/picture.h"
#include "media/picture.h"
#include "muse/avatar_sync.h"
#include "ui/avatar_view.h"
#include "audio/voice.h"
#include "muse/voice_protocol.h"
#include "muse/wifi_transport.h"
#include "muse/commands.h"
#include "muse/envelope.h"
#include "muse/vault.h"
using namespace mnx;
static int failed = 0, checks = 0;
#define CHECK_QUIET(x) do { if (!(x)) { failed++; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
#define CHECK(x) do { checks++; if (!(x)) { failed++; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static const std::string kRoom = "assets/rooms/1-aurora-loft/loop.mp4";

static void machine() {
    using namespace avatar;
    ManualClock c; Machine m(c); int changes = 0; m.onChange([&](State, State) { changes++; });
    CHECK(!m.apply(Trigger::UserDone)); CHECK(m.apply(Trigger::ConnectStarted)); CHECK(!m.apply(Trigger::UserSpeaks));
    CHECK(m.apply(Trigger::Connected)); CHECK(m.apply(Trigger::UserSpeaks)); CHECK(m.apply(Trigger::UserDone));
    CHECK(m.apply(Trigger::ReplyStarts)); CHECK(m.state() == State::Speaking); CHECK(m.apply(Trigger::UserSpeaks)); CHECK(changes == 6);
    m.preview(State::Error); CHECK(m.previewing()); m.endPreview(); CHECK(m.state() == State::Listening);
    m.apply(Trigger::UserDone); c.advance(91); m.update(); CHECK(m.state() == State::Error); c.advance(9); m.update(); CHECK(m.state() == State::Disconnected);
}
static void buffers() {
    audio::PcmRing r(100, 1); int16_t in[60], out[60]; for (int i = 0; i < 60; i++) in[i] = int16_t(i + 1);
    CHECK(r.write(in, 60, 0) == 60); CHECK(r.readAt(10, out, 20) == 20 && out[0] == 11); CHECK(r.write(in, 10, 65) == 10);
    CHECK(r.readAt(58, out, 10) == 10 && out[0] == 59 && out[3] == 0 && out[7] == 1); CHECK(r.write(in, 60, 5000) == 0 || r.available() <= 100);
    media::FrameQueue q(2); CHECK(q.push({})); CHECK(q.push({})); CHECK(!q.push({}));
    audio::Resampler s; std::vector<int16_t> v(4800), o; CHECK(s.open(48000, 1, 24000, 1)); CHECK(s.convert(v.data(), 4800, o) && s.flush(o)); CHECK(std::abs(int(o.size()) - 2400) < 40); CHECK(!s.open(0, 1, 1, 1));
}
static void settings() {
    const std::string p = platform::dataPath("t.ini"); Config c; c.volume = 30; c.language = Language::English; CHECK(c.save(p));
    Config d = Config::load(p); CHECK(d.volume == 30 && d.language == Language::English); CHECK(Config::load("/none").volume == 80);
    Ini i = Ini::parse("volume = 900\n#x\nbad\n k=v \n"); CHECK(i.getInt("volume", 80, 0, 100) == 80 && i.get("k") == "v");
    EventBus b(2); int n = 0; b.subscribe([&](const Event&) { n++; if (n < 3) b.post({EventType::Error, 0, ""}); });
    for (int k = 0; k < 3; k++) b.post({EventType::Error, k, ""}); CHECK(b.dropped() == 1); CHECK(b.dispatch() == 2 && n == 2); CHECK(b.dispatch() == 2);
}
struct FakeTransport final : muse::Transport {
    Status status = Status::Connecting; muse::LinkError why = muse::LinkError::Unreachable; int starts = 0, stops = 0;
    const char* name() const override { return "mock"; } bool start(std::string&) override { starts++; status = Status::Connecting; return true; }
    void stop() override { stops++; } Status poll() override { return status; } muse::LinkError lastError() const override { return why; }
    bool send(const std::vector<uint8_t>&) override { return true; } bool receive(std::vector<uint8_t>&) override { return false; }
};
static void session() {
    ManualClock c; EventBus b; auto t = std::make_unique<FakeTransport>(); FakeTransport& f = *t; muse::Session s(std::move(t), c, b, [] { return 0.; });
    using S = muse::SessionState; using T = muse::Transport::Status;
    s.setNetwork(true); CHECK(f.starts == 0); s.setPaired(true); CHECK(f.starts == 1 && s.state() == S::Connecting);
    f.status = T::Down; s.update(); CHECK(s.state() == S::Waiting && std::fabs(s.secondsToRetry() - 2) < 1e-6); c.advance(2.1); s.update(); f.status = T::Down; s.update(); CHECK(std::fabs(s.secondsToRetry() - 4) < 1e-6);
    c.advance(4.1); s.update(); f.status = T::Open; s.update(); CHECK(s.state() == S::Open); c.advance(31); f.status = T::Down; s.update(); CHECK(std::fabs(s.secondsToRetry() - 1) < 1e-6);
    c.advance(1.1); s.update(); f.status = T::Down; f.why = muse::LinkError::Refused; s.update(); CHECK(std::fabs(s.secondsToRetry() - 15) < 1e-6); s.setNetwork(false); CHECK(s.state() == S::Offline);
    std::string d; CHECK(muse::LinkSetup::selfTest(d));
}
static void writeText(const std::string& path, const std::string& s);
static void player() {
    ManualClock c; media::Player p(kRoom, c); p.play(); double last = -1; bool forward = true;
    for (int i = 0; i < 60 * 14; i++) {
        for (int w = 0; w < 400 && p.stats().queued < media::Player::kQueue; w++) SDL_Delay(1);
        if (p.update()) { double t = p.current()->timeline; if (last >= 0 && std::fabs(t - last - 1 / 30.) > .002) forward = false; last = t; }
        c.advance(1 / 60.);
    }
    auto s = p.stats(); CHECK(forward); CHECK(last > 13.8); CHECK(s.loops >= 2); CHECK(s.opens == 1); CHECK(s.dropped == 0 && s.slips == 0);
    p.pause(); double at = p.timeline(); c.advance(5); CHECK(!p.update() && p.timeline() == at); p.play(); c.advance(.04); CHECK(p.update());
    {   // the console's paths begin like the address of a protocol: "sdmc:/..."
        const std::string card = platform::dataPath("sdmc:"); ::mkdir(card.c_str(), 0755); std::vector<uint8_t> all; CHECK(readFile(kRoom, all, 64 << 20)); writeText(card + "/room.mp4", std::string(all.begin(), all.end())); char before[4096]; CHECK(getcwd(before, sizeof before) && chdir(platform::dataPath("").c_str()) == 0);
        media::Clip clip; std::string e; CHECK(clip.open("sdmc:/room.mp4", {}, e)); CHECK(e.empty() && clip.info().width > 0); media::VideoFrame f; media::AudioChunk a; CHECK(clip.next(f, a) != media::Clip::Item::Error && clip.rewind()); CHECK(chdir(before) == 0);
    }
    media::Player bad("missing.mp4", c); for (int w = 0; w < 500 && bad.state() == media::Player::State::Loading; w++) SDL_Delay(1); CHECK(bad.state() == media::Player::State::Failed && !bad.error().empty());
}
static void messages() {
    using namespace muse;
    Bytes big(kPiece * 2 + 5); for (size_t i = 0; i < big.size(); i++) big[i] = uint8_t(i * 7);
    auto pieces = split(big, -5); Assembler a; Bytes out; CHECK(pieces.size() == 3);
    CHECK(a.add(pieces[2], 0, out) == Assembler::Result::More && a.add(pieces[0], 0, out) == Assembler::Result::More && a.add(pieces[1], 0, out) == Assembler::Result::Done && out == big);
    CHECK(a.add(pieces[0], 0, out) == Assembler::Result::More && a.add(pieces[0], 0, out) == Assembler::Result::Bad && a.add(split({1}, 2)[0], 0, out) == Assembler::Result::Bad);
    Assembler old; old.add(pieces[0], 0, out); CHECK(old.add(pieces[0], 61, out) == Assembler::Result::More);  // it had expired
    CHECK(split(Bytes(kPiece * kMostPieces + 1), 1).empty());
    Frame f; CHECK(!decodeResponse({}, f)); CHECK(!decodeResponse({0x0a, 0x05, 1}, f)); CHECK(!decodeResponse({0x0a, 0x02, 0x12, 0x00}, f));
    CHECK(decodeResponse({0x0a, 0x09, 0x08, 0x03, 0x22, 0x05, 0x0a, 0x01, 'x', 0x10, 0x01}, f) && f.stream == 3 && f.kind == Frame::Kind::Body && f.body == Bytes{'x'} && f.end);
    srand(1); for (int i = 0; i < 20000; i++) { Bytes b(size_t(rand() % 40)); for (auto& c : b) c = uint8_t(rand()); decodeResponse(b, f); Assembler x; x.add(b, 0, out); }  // nothing breaks it
    JsonSplitter j; std::vector<std::string> l; Bytes p = JsonSplitter::pack("{}"); CHECK(j.add({0, 0, 0, 0, p[0]}, l) && l.empty()); CHECK(j.add(Bytes(p.begin() + 1, p.end()), l) && l.size() == 1 && l[0] == "{}"); CHECK(!j.add({255, 255, 255, 255}, l));
    bool ok; auto v = parseVms("{\"vm_list\":[{\"vm_url\":\"wss://abc.x/\",\"vm_auth_token\":\"t\"},{\"vm_id\":\"b\",\"vm_url\":\"u\",\"vm_auth_token\":\"t\",\"default\":true},{\"vm_id\":\"c\"}]}", ok);
    CHECK(ok && v.size() == 2 && v[0].session() == "abc"); CHECK(chooseVm(v, "")->id == "b" && chooseVm(v, "abc") == &v[0] && chooseVm(v, "gone")->id == "b"); CHECK(!chooseVm({}, "")); parseVms("{\"error_title\":\"x\",\"vm_list\":[]}", ok); CHECK(!ok); parseVms("no", ok); CHECK(!ok);
    CHECK(noiseHost("evil.example") == "hatch.metaaivm.com" && apiRoot("https://evil.example") == "https://api.muse.ai");
    net::Url u; CHECK(!net::Url::parse("http://api.muse.ai/", u) && !net::Url::parse("https://a@b/", u) && net::Url::parse("wss://h/p?q", u) && u.path == "/p?q");
}
static void vault() {
    using namespace muse;
    const std::string path = platform::dataPath("t-vault.bin"), txt = platform::dataPath("t-token.txt"), token = "mgst_" + std::string(42, 'a') + "A"; std::remove(path.c_str()); std::string node;
    CHECK(Vault::validSdkToken(token) && !Vault::validSdkToken("mgst_x") && !Vault::validSdkToken("mgst_" + std::string(42, 'a') + "B"));
    { Vault v(path); node = v.nodeId(); CHECK(node.size() == 13 && !v.has()); FILE* f = std::fopen(txt.c_str(), "w"); std::fprintf(f, "\xef\xbb\xbf%s\r\n", token.c_str()); std::fclose(f); bool found; CHECK(v.importSdkToken(txt, found) && found); CHECK(!std::fopen(txt.c_str(), "r"));
      Credentials c; c.accessToken = "SECRET-ACCESS"; c.refreshToken = "r"; CHECK(v.replace(c) && v.has()); }
    { Vault v(path); CHECK(v.get().access == "SECRET-ACCESS" && v.get().sdkToken == token && v.nodeId() == node); CHECK(v.erase() && !v.has() && v.get().sdkToken == token); Credentials c; c.accessToken = "SECRET-ACCESS"; c.refreshToken = "r"; v.replace(c); }
    FILE* f = std::fopen(path.c_str(), "rb"); std::string raw(8192, 0); raw.resize(std::fread(&raw[0], 1, raw.size(), f)); std::fclose(f); CHECK(raw.find("SECRET") == std::string::npos && raw.find("mgst_") == std::string::npos);
    SDL_setenv("MUSENX2_DEVICE", "another console", 1); { Vault v(path); CHECK(v.damaged() && !v.has()); } SDL_setenv("MUSENX2_DEVICE", "a computer", 1); { Vault v(path); CHECK(v.has()); }
}
static void voice() {
    audio::Voice v; std::vector<int16_t> in(audio::Voice::kBlock, 8000), out(2048), b; CHECK(v.push(in.data(), in.size())); CHECK(v.mix(out.data(), 1024) == 0);  // it waits for more
    for (int i = 0; i < 8; i++) v.push(in.data(), in.size()); CHECK(v.mix(out.data(), 1024) == 1024 && v.speaking() && out[1000] > 7000 && out[1000] == out[1001]);
    v.finish(); size_t n = 1024; while (size_t k = v.mix(out.data(), 1024)) n += k; CHECK(n > 8400 && n < 8800 && v.gaps() == 0 && !v.speaking());
    audio::PcmRing mic(24000, 1); mic.write(in.data(), 400, 0); CHECK(!audio::Voice::take(mic, b)); mic.write(in.data(), 100, 400); CHECK(audio::Voice::take(mic, b) && b.size() == 480 && mic.available() == 20);
}
// ---- 0.3.0
static std::vector<int16_t> tone(size_t n, double hz, double rate, double loud) { std::vector<int16_t> v(n); for (size_t i = 0; i < n; i++) v[i] = int16_t(loud * std::sin(2 * 3.14159265 * hz * double(i) / rate)); return v; }
static double rmsOf(const int16_t* s, size_t n) { double e = 0; for (size_t i = 0; i < n; i++) e += double(s[i]) * s[i]; return std::sqrt(e / double(n ? n : 1)); }
static void jitter() {
    // A reply whose blocks of 40 ms come up to 90 ms late, in the time of the speaker: it may break at first, and the wait adapts.
    audio::Voice v; const auto block = tone(960, 300, 24000, 6000); std::vector<int16_t> out(2048); std::mt19937 r(5); size_t heard = 0; uint64_t early = 0; double next = 0; int sent = 0;
    for (int k = 0; k < 3000; k++) { const double t = k * 1024 / 48000.; while (next <= t && next < 58) { v.push(block.data(), 960); sent++; next = std::max(next, sent * .04 + double(r() % 90) / 1000); } std::fill(out.begin(), out.end(), int16_t(0)); heard += v.mix(out.data(), 1024); if (t < 20) early = v.gaps(); }
    CHECK(v.gaps() < 12 && v.gaps() - early <= 2); CHECK(v.wait() >= .08 && v.wait() <= .4); CHECK(heard > 48000 * 50);
    v.clear(); CHECK(!v.audible() && !v.speaking() && v.waiting() == 0); const std::vector<int16_t> none(960); v.push(none.data(), 960); CHECK(!v.audible()); v.push(block.data(), 960); CHECK(v.audible()); v.finish(); while (v.mix(out.data(), 1024)) {} CHECK(!v.audible());
    v.clear(); size_t kept = 0; while (kept < 2000 && v.push(block.data(), 960)) kept++; CHECK(kept > 490 && kept < 501);  // 20 s, and it says no
    audio::Output o; v.clear(); for (int i = 0; i < 30; i++) o.voice().push(tone(960, 200, 24000, 32000).data(), 960); o.play(avatar::Cue::Connect); o.setVolume(1); int top = 0, flat = 0; for (int i = 0; i < 12; i++) { o.mix(out.data(), 1024); for (int16_t s : out) { top = std::max(top, std::abs(int(s))); flat += std::abs(int(s)) >= 32767; } } CHECK(top <= 32100 && flat == 0 && o.limited() > 0);
    o.setVoiceVolume(0); o.voice().clear(); for (int i = 0; i < 10; i++) o.voice().push(block.data(), 960); for (int i = 0; i < 20; i++) o.mix(out.data(), 1024); o.voice().clear(); for (int i = 0; i < 10; i++) o.voice().push(block.data(), 960); o.mix(out.data(), 1024); CHECK(rmsOf(out.data(), 2048) < 1);
}
static void echo() {
    // A made-up room: the speaker comes back 95 ms later, through two reflections. Then somebody talks at the same time.
    audio::Echo e; std::mt19937 r(3); std::normal_distribution<double> d; const int seconds = 14; std::vector<double> far(size_t(24000) * seconds); double low = 0;
    for (size_t i = 0; i < far.size(); i++) { low = low * .85 + d(r) * .15; far[i] = low * 9000 * (.55 + .45 * std::sin(double(i) / 24000 * 5)); }
    std::vector<int16_t> clean, near = tone(far.size(), 700, 24000, 2500); double dirty = 0, left = 0, both = 0, best = 0; size_t n1 = 0, n2 = 0;
    for (size_t at = 0; at + 480 <= far.size(); at += 480) {
        std::vector<int16_t> spk(1920), mic(480); for (size_t i = 0; i < 480; i++) { for (int c = 0; c < 4; c++) spk[i * 4 + size_t(c)] = int16_t(far[at + i]); auto f = [&](size_t back) { return at + i >= back ? far[at + i - back] : 0.; }; const bool talk = at > size_t(24000) * 12; mic[i] = int16_t(.45 * f(2280) + .22 * f(2700) + .12 * f(3500) + (talk ? near[at + i] : 0)); }
        e.played(spk.data(), 960); clean.clear(); e.clean(mic.data(), 480, clean); const double t = double(at) / 24000;
        if (t > 8 && t < 12) dirty += rmsOf(mic.data(), 480), left += rmsOf(clean.data(), clean.size()), n1++, best = e.removed(); if (t > 12.5) both += rmsOf(clean.data(), clean.size()), n2++;
    }
    const double db = 20 * std::log10(dirty / std::max(left, 1.)); std::printf("echo (made up): %.0f dB less, near voice at %.0f of %.0f\n", db, both / double(n2), 2500 / std::sqrt(2)); CHECK(db > 15); CHECK(both / double(n2) > 900); CHECK(best > 15);
    audio::Vad v; const std::vector<int16_t> hum = tone(480, 100, 24000, 150), loud = tone(480, 300, 24000, 9000), burst(480, 32767); for (int i = 0; i < 100; i++) v.add(hum.data(), 480, 24000); CHECK(!v.voice()); v.add(loud.data(), 480, 24000); v.add(loud.data(), 480, 24000); CHECK(v.voice() && !v.clipping()); for (int i = 0; i < 10; i++) v.add(hum.data(), 480, 24000); CHECK(v.voice()); for (int i = 0; i < 20; i++) v.add(hum.data(), 480, 24000); CHECK(!v.voice()); v.add(burst.data(), 480, 24000); CHECK(v.clipping());
}
static void museRooms() {
    const std::string f = platform::dataPath("rooms/x-muserooms"); ::mkdir(f.c_str(), 0755); ::mkdir((f + "/actions").c_str(), 0755);
    for (const char* n : {"/background.mp4", "/background-night.mp4", "/actions/listening.mp4", "/actions/speak-night.mp4", "/actions/wave.mp4"}) copyFile(kRoom, f + n);
    rooms::Room r; std::string e; CHECK(rooms::loadRoom(f, r, e)); CHECK(r.clip("loop", false) == f + "/background.mp4" && r.clip("loop", true) == f + "/background-night.mp4"); CHECK(r.clip("listen", true) == f + "/actions/listening.mp4" && r.clip("speak", false).empty()); CHECK(r.actions == std::vector<std::string>{"wave"});
    std::string p; using W = muse::WifiTransport; CHECK(W::cleanPath("/workspace/a room.mp4", p) && p == "workspace/a%20room.mp4"); CHECK(!W::cleanPath("../secret", p) && !W::cleanPath("a/../b", p) && !W::cleanPath("a//b", p) && !W::cleanPath("", p) && !W::cleanPath("a\nb", p));
    Config c; c.rooms["a"].avatar = "candela"; c.rooms["a"].size = 1.25f; c.rooms["a"].x = -.1f; c.rooms["a"].favourite = true; c.rooms["b"]; c.talk = TalkMode::PushToTalk; c.videos = 2; const std::string q = platform::dataPath("t.ini"); CHECK(c.save(q)); c = Config::load(q); CHECK(c.rooms.size() == 1 && c.rooms["a"].avatar == "candela" && std::fabs(c.rooms["a"].size - 1.25f) < .01f && std::fabs(c.rooms["a"].x + .1f) < .01f && c.rooms["a"].y == 0 && c.rooms["a"].favourite && c.rooms["a"].sound && c.talk == TalkMode::PushToTalk && c.videos == 2);
    muse::Commands k; std::string held; k.addLater("slow", "x", "{\"a\":{\"type\":\"string\"}}", [&](const cJSON*, const std::string& id) { held = id; return std::string(); }, "{\"b\":{\"type\":\"string\"}}"); CHECK(k.invoke("{\"id\":\"9\",\"command\":\"slow\",\"params\":{\"a\":\"1\"}}").empty() && held == "9"); CHECK(k.invoke("{\"id\":\"9\",\"command\":\"slow\"}").find("a is required") != std::string::npos); CHECK(k.describe("d", "0").find("\"optional\":{\"b\"") != std::string::npos); CHECK(muse::Commands::result("9", nullptr, "").find("\"ok\":true") != std::string::npos);
    ManualClock t; avatar::Machine m(t); m.apply(avatar::Trigger::ConnectStarted); m.apply(avatar::Trigger::Connected); bool noisy = false; m.onChange([&](avatar::State, avatar::State) { noisy |= !m.quiet(); }); for (int i = 0; i < 400; i++) { m.converse(avatar::State::Thinking); t.advance(.5); m.update(); } CHECK(m.state() == avatar::State::Thinking && !noisy);
}
// ---- 0.4.0
static void writeText(const std::string& path, const std::string& s) { FILE* f = std::fopen(path.c_str(), "wb"); if (f) std::fwrite(s.data(), 1, s.size(), f), std::fclose(f); }
static void zips() {
    const std::string a = platform::dataPath("zip-a"), b = platform::dataPath("zip-b"), z = platform::dataPath("t.zip"); std::string e; for (const std::string& d : {a, b}) removeFolder(d), ::mkdir(d.c_str(), 0755); ::mkdir((a + "/actions").c_str(), 0755);
    writeText(a + "/one.txt", std::string(5000, 'x')); writeText(a + "/actions/two.txt", "2"); CHECK(zipFolder(a, z, e)); CHECK(unzip(z, b, {}, e)); std::vector<uint8_t> d; CHECK(readFile(b + "/one.txt", d, 9999) && d.size() == 5000 && d[4999] == 'x' && isFile(b + "/actions/two.txt"));
    std::vector<uint8_t> whole; readFile(z, whole, 1 << 20); auto damaged = [&](auto change) { auto w = whole; change(w); writeText(z, std::string(w.begin(), w.end())); removeFolder(b); ::mkdir(b.c_str(), 0755); return unzip(z, b, {}, e); };
    CHECK(!damaged([](auto& w) { w[60] ^= 1; })); CHECK(!damaged([](auto& w) { w.resize(w.size() - 30); })); CHECK(!damaged([](auto& w) { w.assign(40, 0); })); CHECK(!damaged([](auto& w) { for (size_t i = 0; i + 7 < w.size(); i++) if (!std::memcmp(&w[i], "one.txt", 7)) std::memcpy(&w[i], "../o.tx", 7); })); CHECK(!isFile(platform::dataPath("o.tx")));
    ZipLimits few; few.each = 100; writeText(z, std::string(whole.begin(), whole.end())); CHECK(!unzip(z, b, few, e)); std::mt19937 r(9); int opened = 0; for (int i = 0; i < 400; i++) opened += damaged([&](auto& w) { for (int k = 0; k < 6; k++) w[r() % w.size()] = uint8_t(r()); }); CHECK(opened < 40);
    // One made by Python, with compression and a folder around.
    CHECK(std::system(("cd " + platform::dataPath("") + " && rm -f py.zip && python3 -c \"import zipfile; z=zipfile.ZipFile('py.zip','w',zipfile.ZIP_DEFLATED); z.writestr('Hero/avatar.json','{}'+' '*3000); z.writestr('Hero/idle.png','n'*2000)\"").c_str()) == 0); removeFolder(b); ::mkdir(b.c_str(), 0755); CHECK(unzip(platform::dataPath("py.zip"), b, {}, e) && fileSize(b + "/avatar.json") == 3002); removeFolder(a); removeFolder(b); CHECK(!isFolder(a));
}
static void mattes() {
    media::Matte m; CHECK(media::Matte::parse("#00ff00", m) && m.g == 255 && m.kind == media::Matte::Kind::Colour); CHECK(!media::Matte::parse("green", m)); CHECK(media::Matte::parse("white", m));
    // White around, a dark ring, and white inside it: the inside is the character's.
    int w = 64; std::vector<uint8_t> px(64 * 64 * 4, 255); for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { const double d = std::hypot(x - 32, y - 32); if (d > 12 && d < 20) for (int c = 0; c < 3; c++) px[size_t(y * 64 + x) * 4 + size_t(c)] = 30; }
    auto alpha = [&](int x, int y) { return int(px[size_t(y * w + x) * 4 + 3]); }; const auto plain = px; CHECK(media::cutOut(m, px, w, 64) && alpha(1, 1) == 0 && alpha(32, 32) == 255 && alpha(32, 16) == 255);
    px = plain; std::mt19937 r(1); for (auto& v : px) v = uint8_t(r()); const auto noise = px; CHECK(!media::cutOut(m, px, w, 64) && px == noise);  // no plain background: untouched
    px.assign(64 * 64 * 4, 255); for (int y = 0; y < 64; y++) for (int x = 32; x < 64; x++) for (int c = 0; c < 3; c++) px[size_t(y * 64 + x) * 4 + size_t(c)] = y < 32 ? 0 : 255; media::Matte::parse("beside", m); media::cutOut(m, px, w, 64); CHECK(w == 32 && alpha(5, 5) == 0 && alpha(5, 50) == 255);
}
// A white bust with a thin outline that has a hole, cut by the bottom of the picture: what 0.7.0 emptied.
static void bust() {
    const int W = 400, H = 400; media::Matte m; media::Matte::parse("border", m); media::Ground ground; int emptied = 0, left = 0;
    auto draw = [&](int dx, bool hole) { std::vector<uint8_t> px(size_t(W * H) * 4, 255); for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { const double d = std::hypot(x - 200 - dx, (y - 400) / 1.5); uint8_t* p = &px[size_t(y * W + x) * 4]; if (d < 120 && d > 115 && !(hole && y > 250 && y < 253)) p[0] = p[1] = p[2] = 20; if (std::hypot(x - 170 - dx, y - 290) < 12) p[0] = 200, p[1] = p[2] = 30; } return px; };
    for (int k = 0; k < 40; k++) { auto px = draw(int(12 * std::sin(k * .4)), k % 3 == 0); int w = W; CHECK(media::cutOut(m, px, w, H, &ground)); const int dx = int(12 * std::sin(k * .4)); emptied += px[size_t(360 * W + 200 + dx) * 4 + 3] != 255 || px[size_t(399 * W + 200 + dx) * 4 + 3] != 255 || px[size_t(255 * W + 200 + dx) * 4 + 3] != 255; left += px[size_t(100 * W + 20) * 4 + 3] != 0 || px[size_t(395 * W + 10) * 4 + 3] != 0; }
    CHECK(emptied == 0 && left == 0);
    media::Picture white; white.width = W, white.height = H, white.rgba = draw(0, false); media::Picture black = white; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (std::hypot(x - 200, (y - 400) / 1.5) >= 120) for (int c = 0; c < 3; c++) black.rgba[size_t(y * W + x) * 4 + size_t(c)] = 0;
    CHECK(media::alike(white) > .8f && media::alike(black) < .1f);
    // Its mouth is found where the picture goes, and is not found in another picture.
    auto frame = [&](std::vector<uint8_t>& px) { media::VideoFrame f; f.width = W, f.height = H, f.format = media::PixelFormat::Rgba, f.plane[0] = px.data(), f.stride[0] = W * 4; return f; };
    auto px = draw(0, false); avatar::Greys g; g.take(frame(px)); avatar::Lips l; l.x = 170 / 400.f, l.y = 290 / 400.f, l.w = .12f; g.look(l); const avatar::Lips again = avatar::Lips::parse(l.text()); CHECK(again.set() && again.look == l.look && std::fabs(again.x - l.x) < .001f && !avatar::Lips::parse("1,2").set() && !avatar::Lips::parse(".5,.5,.2,zz").set());
    px = draw(10, false); g.take(frame(px)); float x = l.x, y = l.y; CHECK(g.find(l, x, y) && std::fabs(x * 400 - 180) < 2 && std::fabs(y * 400 - 290) < 2); x = -1; CHECK(g.find(l, x, y) && std::fabs(x * 400 - 180) < 2); std::fill(px.begin(), px.end(), uint8_t(255)); g.take(frame(px)); x = l.x, y = l.y; CHECK(!g.find(l, x, y));
}
// Another tone: a note goes up by an octave, and lasts the same.
static void tones() {
    for (int t : {0, 12, -12}) { audio::Voice v; v.setTone(t); std::vector<int16_t> in(24000); for (size_t i = 0; i < in.size(); i++) in[i] = int16_t(9000 * std::sin(6.2831853 * 300 * double(i) / 24000)); CHECK(v.push(in.data(), in.size())); v.finish(); std::vector<int16_t> out(48000 * 2); size_t n = 0; for (size_t k = 0; k < 100; k++) n += v.mix(&out[k * 960], 480); CHECK(n > 47000); int turns = 0; for (size_t i = 4800; i < 43200; i++) turns += out[i * 2] < 0 && out[i * 2 + 2] >= 0; const double hz = turns / .8, want = 300 * std::pow(2, t / 12.); CHECK(std::fabs(hz - want) < want * .06); }
}
// A model of the project's own: it is read, it moves, and a broken one is only an error.
static void models() {
    const std::string path = platform::assetPath("avatars/candela-3d/candela.glb"); model::Model m; std::string e; CHECK(model::loadGlb(path, m, e)); CHECK(m.triangles > 20000 && m.skins.size() == 1 && m.pictures.size() == 5 && m.clip("speaking") >= 0 && m.node("body") >= 0 && m.high.y - m.low.y > 1.5f);
    for (const char* c : {"idle", "look", "stretch", "listening", "thinking", "speaking", "wave", "happy", "surprised", "sad", "sleeping"}) CHECK(m.clip(c) >= 0);
    model::Pose p(m); CHECK(p.hasShape("blink") && p.hasShape("open") && !p.hasShape("zzz")); const int hand = m.node("hand.L"); p.settle(); const float low = p.world(hand).m[13]; p.play(m.clip("wave"), 1, 1, false); p.settle(); CHECK(p.world(hand).m[13] > low + .3f);
    p.rest(); p.play(m.clip("wave"), 1, .5f, false); p.settle(); const float half = p.world(hand).m[13]; CHECK(half > low + .05f);  // half of the way is between
    for (int c = 0; c < int(m.clips.size()); c++) for (double t = 0; t < 10; t += .37) { p.rest(); p.play(c, t, 1, true); p.settle(); for (size_t i = 0; i < m.nodes.size(); i++) for (float v : p.world(int(i)).m) if (!std::isfinite(v) || std::fabs(v) > 50) { CHECK(false); t = 99; } }
    std::vector<uint8_t> d; readFile(path, d, 64 << 20); std::mt19937 r(5); model::Model b; int taken = 0;
    for (int i = 0; i < 60; i++) { std::vector<uint8_t> x = d; for (int k = 0; k < 12; k++) x[20 + r() % 30000] = uint8_t(r()); if (i % 5 == 0) x.resize(r() % x.size()); taken += model::parseGlb(x.data(), x.size(), b, e); } CHECK(taken < 60); CHECK(!model::parseGlb(d.data(), 27, b, e) && !e.empty());
    SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 320, 180, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* sr = SDL_CreateSoftwareRenderer(t); { SystemClock c; avatar::Pack k; CHECK(avatar::loadPack(platform::assetPath("avatars/candela-3d"), k, e) && !k.model.empty()); ui::AvatarView v(k, c, {}); avatar::Look look; look.voice = .8f, look.mid = .5f; ui::Canvas canvas(sr);
      auto go = [&](double s, avatar::State st) { for (const double end = c.now() + s; c.now() < end;) { v.setState(st, look, false); v.setPlaying(true); v.update(sr); canvas.begin(); v.draw(canvas, 640, 700, 600); canvas.end(); } }; go(1.5, avatar::State::Idle); CHECK(v.visible() && v.error().empty() && v.model() && std::string(v.model()->stage()) == "processor" && v.bounds().h > 300); go(.6, avatar::State::Speaking); CHECK(v.model()->playing() == "speaking"); v.react("wave", 1); go(.4, avatar::State::Idle); CHECK(v.model()->playing() == "wave"); CHECK(!v.speechless()); }
    SDL_DestroyRenderer(sr); SDL_FreeSurface(t);
}
static void gains() {
    std::mt19937 r(3); auto rms = [](const std::vector<int16_t>& x) { double s = 0; for (int16_t v : x) s += double(v) * v; return std::sqrt(s / double(x.size())); }; int phase = 0;
    auto voice = [&](int loud) { std::vector<int16_t> x(480); for (auto& v : x) v = int16_t(loud * std::sin(phase++ * .11)); return x; };
    audio::Gain g; double out = 0; for (int i = 0; i < 400; i++) { auto x = voice(900); g.run(x, true, 24000); out = rms(x); } CHECK(out > 2200 && out < 3500 && g.now() <= audio::Gain::kMost);  // a low voice comes up
    for (int i = 0; i < 400; i++) { auto x = voice(120); g.run(x, false, 24000); } const float kept = g.now(); CHECK(kept > 3);  // with nobody, it does not move
    for (int i = 0; i < 40; i++) { auto x = voice(30000); g.run(x, true, 24000); int top = 0; for (int16_t v : x) top = std::max(top, std::abs(int(v))); CHECK(top <= 32767); out = rms(x); } CHECK(g.now() <= .51f);  // and a loud one comes down soon
    g.setFixed(4); g.reset(); auto x = voice(20000); g.run(x, true, 24000); int same = 0; for (size_t i = 1; i < x.size(); i++) same += x[i] == x[i - 1] && std::abs(int(x[i])) > 32000; CHECK(same < 200 && g.now() == 4);
}
static void packs() {
    avatar::Cast cast; cast.scan(platform::assetPath("avatars"), false); CHECK(cast.problems.empty() && cast.find("candela") >= 0 && cast.find("lumi") >= 0); const avatar::Pack candela = cast.packs[size_t(cast.find("candela"))]; CHECK(candela.layers.size() > 20 && candela.nameEs == "Candela");
    const std::string f = platform::dataPath("avatars/test-hero"); ::mkdir(platform::dataPath("avatars").c_str(), 0755); removeFolder(f); ::mkdir(f.c_str(), 0755); avatar::Pack p; std::string e; CHECK(!avatar::loadPack(f, p, e)); copyFile(kRoom, f + "/idle.mp4"); copyFile(kRoom, f + "/talking.mp4"); CHECK(avatar::loadPack(f, p, e) && p.animations.count("speaking") && p.nearest("listening") == "idle" && p.nearest("speaking") == "speaking" && p.nearest("surprised") == "idle");
    copyFile(platform::assetPath("avatars/candela/eyes-open.png"), f + "/s.png"); auto json = [&](const char* j) { writeText(f + "/avatar.json", j); return avatar::loadPack(f, p, e); };
    CHECK(json("{\"animations\":{\"listen\":{\"sheet\":\"s.png\",\"columns\":4,\"rows\":2,\"frames\":7,\"fps\":10}}}") && p.animations["listening"].frames == 7); CHECK(!json("{\"animations\":{\"idle\":\"../idle.mp4\"}}")); CHECK(!json("{\"animations\":{\"idle\":\"none.mp4\"}}")); CHECK(!json("[]") && !json("{")); CHECK(!json("{\"layers\":[{\"name\":\"a\",\"parent\":\"b\"},{\"name\":\"b\"}]}"));
    SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(target); { ui::Canvas canvas(r); canvas.begin(); ManualClock c; ui::AvatarView v(candela, c, {}); avatar::Look look{1, 1, 1, .3f, 1, 0};
      auto step = [&](double s, avatar::State st, float voice, bool sleep) { look.voice = voice; for (double t = 0; t < s; t += .02) c.advance(.02), v.setState(st, look, sleep), v.update(r); SDL_SetRenderDrawColor(r, 0, 0, 0, 255); SDL_RenderClear(r); v.draw(canvas, 640, 700, 600); SDL_RenderFlush(r); const Uint8* d = static_cast<Uint8*>(target->pixels); return std::vector<Uint8>(d, d + 1280 * 720 * 4); };
      const auto idle = step(1, avatar::State::Idle, 0, false), talk = step(1, avatar::State::Speaking, .8f, false), sleep = step(2, avatar::State::Idle, 0, true); CHECK(idle != talk && talk != sleep && idle != sleep); CHECK(v.error().empty() && v.weight("sleeping") > .9f && v.weight("speaking") < .1f); const ui::Rect b = v.bounds(); CHECK(v.hit(b.cx(), b.y + b.h * .3f) == ui::AvatarView::Part::Head && v.hit(b.cx(), b.y + b.h * .8f) == ui::AvatarView::Part::Body && v.hit(b.x + 3, b.y + 3) == ui::AvatarView::Part::None);
      v.react("happy", 1); CHECK(v.expression() == "happy"); step(1.2, avatar::State::Idle, 0, false); CHECK(v.expression() != "happy"); }
    { SystemClock c; json("{\"matte\":\"none\",\"animations\":{\"idle\":\"idle.mp4\",\"speaking\":\"talking.mp4\",\"wave\":{\"sheet\":\"s.png\",\"columns\":2,\"rows\":2}}}"); ui::AvatarView v(p, c, {}); avatar::Look look; auto go = [&](double s, avatar::State st) { for (const double end = c.now() + s; c.now() < end; SDL_Delay(5)) v.setState(st, look, false), v.setPlaying(true), v.update(r); }; go(.6, avatar::State::Idle); CHECK(v.visible() && v.showing() == "idle"); for (int i = 0; i < 6; i++) go(.4, i % 2 ? avatar::State::Idle : avatar::State::Speaking); CHECK(v.showing() == "idle" && v.opens() == 2); v.react("wave", .5); go(.2, avatar::State::Idle); CHECK(v.showing() == "wave"); go(.6, avatar::State::Idle); CHECK(v.showing() == "idle" && v.opens() == 2 && v.bytes() < 60u << 20); }
    SDL_DestroyRenderer(r); SDL_FreeSurface(target); std::string rev; std::vector<muse::AvatarSync::Piece> pc; using A = muse::AvatarSync; const std::string at = "/api/gadget/identity/avatar?v=1";
    CHECK(A::parse("{\"ok\":true,\"result\":{\"updated_ms\":5,\"avatar\":{\"image\":{\"dark\":\"" + at + "\"},\"video_variants\":{\"idle\":{\"light\":\"" + at + "l\",\"dark\":\"" + at + "d\"},\"working\":null}}}}", rev, pc) && pc.size() == 2 && pc[1].kind == "idle" && pc[1].path == at + "l"); CHECK(A::parse("{\"ok\":true,\"result\":{\"avatar\":{\"image\":{\"light\":\"https://other/x\"}}}}", rev, pc) && pc.empty()); CHECK(A::parse("{\"ok\":true,\"result\":{\"avatar\":{\"video_variants\":{\"idle\":{\"light\":\"" + at + "\"},\"making_something\":{\"light\":\"" + at + "m\"},\"milestone_level_up\":{\"dark\":\"" + at + "l\"},\"other\":{\"light\":\"" + at + "\"}}}}}", rev, pc) && pc.size() == 3 && pc[1].kind == "making_something" && pc[2].path == at + "l"); CHECK(!A::parse("{\"ok\":false}", rev, pc) && !A::parse("x", rev, pc));
}
static void ambience() {
    audio::Output o; o.setVolume(1); std::vector<int16_t> out(2048); auto loud = [&](int blocks) { double s = 0; for (int i = 0; i < blocks; i++) o.mix(out.data(), 1024), s += rmsOf(out.data(), 2048); return s / blocks; };
    CHECK(loud(20) == 0); o.setPlace(0, 0); o.setAmbience("garden", 1, false); loud(60); const double day = loud(200); CHECK(day > 5 && day < 3000); o.setAmbience("rain", 1, true); CHECK(loud(100) > 5); o.setPlace(-1, 0); loud(60); { double left = 0, right = 0; for (int i = 0; i < 100; i++) { o.mix(out.data(), 1024); for (size_t k = 0; k < 2048; k += 2) left += std::abs(out[k]), right += std::abs(out[k + 1]); } CHECK(left > right * 2 && right > 0); }
    o.setAmbience("", 1, true); loud(80); CHECK(loud(20) < 1);
}
static void protocol() {
    // The rules that an instant of a call needs, one by one. tests/voice_diff.py compares the whole with Meta's client.
    using P = muse::VoiceProtocol; using K = muse::VoiceEvent::Kind; std::vector<muse::VoiceEvent> e; std::string error; auto feed = [&](P& p, const std::string& s) { e.clear(); return p.feed(reinterpret_cast<const uint8_t*>(s.data()), s.size(), e, error); };
    const std::string hello = "{\"type\":\"hatch.voice.session\",\"call_id\":\"c\",\"session_id\":\"s\",\"thread_id\":\"t\"}\n", sound = "{\"type\":\"response.audio.delta\",\"delta\":\"0AfQBw==\"}\n";
    { P p("c", "d"); CHECK(!feed(p, sound)); } { P p("c", "d"); CHECK(!feed(p, "[1]\n")); } { P p("c", "d", "other"); CHECK(!feed(p, hello)); }
    P p("c", "d"); CHECK(feed(p, hello.substr(0, 30)) && e.empty() && feed(p, hello.substr(30)) && e.size() == 1 && e[0].kind == K::Ready && p.thread() == "t"); CHECK(feed(p, sound) && e.size() == 1 && e[0].pcm.size() == 2 && e[0].pcm[0] == 2000);
    CHECK(!feed(p, hello)); CHECK(P::ended("{\"ok\":true,\"result\":{\"ok\":true}}") && !P::ended("{\"ok\":true}")); CHECK(p.ending(1000.5, 1000.5).find("1970-01-01T00:16:40.500+00:00") != std::string::npos);
    { P q("c", "d"); CHECK(!feed(q, std::string(P::kMostLine + 1, ' '))); }
}
static void cycles() {
    // Many comings and goings: nothing is left behind.
    SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 64, 36, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(target); SystemClock c;
    { rooms::Room room; std::string e; rooms::loadRoom(platform::dataPath("rooms/x-muserooms"), room, e); ui::RoomView v(room, c, {}); v.setPlaying(true); size_t most = 0, players = 0; int changes = 0;
      for (int i = 0; i < 60; i++) { static const char* const clips[] = {"loop", "listen", "speak", "wave"}; v.setClip(clips[i % 4], i % 2); for (int k = 0; k < 6; k++) { v.update(r); SDL_Delay(4); } if (i % 10 == 9) { v.setPlaying(false); v.release(i % 20 == 19); v.setPlaying(true); changes++; } most = std::max(most, v.bytes()); players = std::max(players, v.players()); }
      CHECK(changes == 6 && players <= 5); CHECK(most < 80u << 20); v.setPlaying(false); v.release(true); CHECK(v.bytes() == 0 && v.players() == 0); }
    SDL_DestroyRenderer(r); SDL_FreeSurface(target);
}
static void shot(SDL_Renderer* r, const char* name) {
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 24, SDL_PIXELFORMAT_RGB24); SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_RGB24, s->pixels, s->pitch);
    SDL_SaveBMP(s, platform::dataPath(name).c_str()); SDL_FreeSurface(s);
}
static void application() {
    SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
    std::remove(platform::dataPath("config.ini").c_str());
    { SystemClock c; ui::App a(r, c, nullptr, nullptr); a.setHour(12);
      auto run = [&](double s) { double e = c.now() + s; while (c.now() < e) a.frame({}); };
      auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); };
      run(1.7); CHECK(a.introShowing()); shot(r, "intro.bmp"); run(1.3); CHECK(!a.introShowing()); CHECK(a.wizardShowing()); run(.5); shot(r, "wizard.bmp");
      for (int i = 0; i < 3; i++) press(ui::Button::A); CHECK(a.wizardShowing()); press(ui::Button::B); press(ui::Button::A); press(ui::Button::A); CHECK(!a.wizardShowing() && a.config().setupDone); run(1.2); shot(r, "rooms.bmp");
      media::Player* p = a.view(0)->player(); const int textures = a.view(0)->texturesCreated(); double before = p->timeline(), t0 = c.now();
      ui::Input tap; tap.touches = {{ui::Touch::Kind::Down, 640, 300}, {ui::Touch::Kind::Up, 640, 300}}; a.frame(tap); CHECK(a.fullScreen()); run(.9); CHECK(a.fullAmount() == 1); shot(r, "full.bmp");
      { const Uint32* px = static_cast<const Uint32*>(target->pixels); const Uint32 corner = px[200 * 1280 + 1200]; CHECK(((corner >> 16 & 255) + (corner >> 8 & 255) + (corner & 255)) > 60); }  // the whole picture is there
      CHECK(a.view(0)->player() == p && p->stats().opens == 1 && a.view(0)->texturesCreated() == textures); CHECK(std::fabs((p->timeline() - before) - (c.now() - t0)) < .3);
      
      press(ui::Button::Y); CHECK(a.config().monitor); run(.1); press(ui::Button::Right); CHECK(a.fullScreen() && a.fullRoom() == 1); run(.2); shot(r, "slide.bmp"); run(.6); media::Player* q = a.view(1)->player(); CHECK(q->stats().opens == 1 && q->playing() && !p->playing()); press(ui::Button::Left); run(.6); CHECK(a.fullRoom() == 0 && p->playing() && p->stats().opens == 1 && a.view(0)->player() == p);
      { const std::string answer = a.commands().invoke("{\"id\":\"1\",\"method\":\"link.invoke\",\"command\":\"rooms.show\",\"params\":{\"room\":\"0a-rainy-attic\"}}"); CHECK(answer.find("\"ok\":true") != std::string::npos && a.selected() == 1); CHECK(a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.show\",\"params\":{\"room\":\"../x\"}}").find("no such room") != std::string::npos); a.commands().invoke("{\"id\":\"2\",\"command\":\"rooms.home\"}"); CHECK(!a.fullScreen()); }
      run(.6); press(ui::Button::Left); run(.6); press(ui::Button::A); run(.6); CHECK(a.fullScreen() && a.fullRoom() == 0);
      press(ui::Button::B); run(.7); CHECK(!a.fullScreen() && a.fullAmount() == 0 && p->stats().opens == 1);
      press(ui::Button::R); CHECK(a.screen() == ui::Screen::Library); run(1.5); shot(r, "library.bmp"); const size_t rooms = a.catalog().rooms.size();
      press(ui::Button::X); CHECK(a.editing()); run(.6); { ui::Input d; d.touches = {{ui::Touch::Kind::Down, 400, 400}, {ui::Touch::Kind::Move, 250, 420}, {ui::Touch::Kind::Up, 250, 420}}; a.frame(d); } for (int i = 0; i < 3; i++) press(ui::Button::Down); press(ui::Button::Right); press(ui::Button::Right); run(.6); shot(r, "editor.bmp"); press(ui::Button::X); CHECK(!a.editing() && a.catalog().rooms.size() == rooms + 1); { const int mine = a.catalog().find("my-room-1"); CHECK(mine >= 0 && a.selected() == mine && a.catalog().rooms[size_t(mine)].base == "0-winter-lounge" && a.catalog().rooms[size_t(mine)].avatarX < .45f && a.characterOf(mine) == "candela-plush"); run(1); CHECK(a.view(mine)->visible());
        a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.home\"}"); press(ui::Button::R); for (int i = 0; i < 30; i++) press(ui::Button::Right); press(ui::Button::X); CHECK(a.editing()); press(ui::Button::Up); press(ui::Button::A); CHECK(a.editing()); press(ui::Button::A); CHECK(!a.editing() && a.catalog().rooms.size() == rooms && !isFolder(platform::dataPath("rooms/my-room-1"))); }
      { ::mkdir(platform::dataPath("import").c_str(), 0755); std::string e; CHECK(zipFolder(platform::assetPath("avatars/candela"), platform::dataPath("import/friend.zip"), e)); CHECK(zipFolder(platform::assetPath("rooms/0a-rainy-attic"), platform::dataPath("import/sea.zip"), e)); writeText(platform::dataPath("import/bad.zip"), "no"); press(ui::Button::Minus); for (int i = 0; i < 100 && a.importing(); i++) run(.05); CHECK(!a.importing() && a.cast().find("friend") >= 0 && a.catalog().find("sea") >= 0 && a.catalog().rooms.size() == rooms + 1); CHECK(isFile(platform::dataPath("import/bad.zip")) && !isFile(platform::dataPath("import/friend.zip"))); }
      press(ui::Button::R); CHECK(a.screen() == ui::Screen::Avatar); run(.3); press(ui::Button::Right); press(ui::Button::A); CHECK(a.config().avatar == "candela-plush" && a.characterOf(0) == "candela-plush"); run(1); shot(r, "avatars.bmp"); { ui::Input d; d.touches = {{ui::Touch::Kind::Down, 320, 300}, {ui::Touch::Kind::Up, 320, 300}}; a.frame(d); run(.1); CHECK(a.castView("candela-plush")->expression() == "happy"); } press(ui::Button::Y); press(ui::Button::Right); run(.5); shot(r, "avatar.bmp"); press(ui::Button::Y); press(ui::Button::Down); press(ui::Button::Down); press(ui::Button::Down); press(ui::Button::A); CHECK(a.config().personality == "curious" && a.commands().invoke("{\"id\":\"1\",\"command\":\"device.guide\"}").find("curious friend") != std::string::npos); run(.3); shot(r, "personality.bmp"); press(ui::Button::Y); for (int i = 0; i < 4; i++) press(ui::Button::Right); run(.5); shot(r, "place.bmp"); { bool any = false; for (auto& [id, p] : a.config().rooms) any |= p.size > 1.1f; CHECK(any); } press(ui::Button::Y); press(ui::Button::R); CHECK(a.screen() == ui::Screen::Muse); run(.5); shot(r, "muse.bmp"); press(ui::Button::R); run(.3); press(ui::Button::A); run(3); { ui::Input d; for (int i = 0; i < 5; i++) d.pressed.push_back(ui::Button::Down); a.frame(d); } run(.4); shot(r, "diagnostics.bmp"); CHECK(a.report().find("clock") && a.report().find("vault")->status == diag::Status::Available); for (int i = 0; i < 40 && !a.report().find("tls_check"); i++) run(1); CHECK(a.report().find("tls_check") && a.report().find("tls_api"));
      CHECK(a.report().find("muse")->status == diag::Status::Unsupported && a.report().find("link_setup")->status == diag::Status::Available);
      press(ui::Button::R); run(.4); shot(r, "settings.bmp"); a.setSettingGroup(3); press(ui::Button::Down); { const std::string all = a.reportText(true); Json j = parseJson(all); CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(j.get(), "checks")) > 30); CHECK(all.find("127.0.0.1") == std::string::npos && all.find("(hidden)") != std::string::npos); press(ui::Button::A); CHECK(a.reportText(false).find("127.0.0.1") == std::string::npos); press(ui::Button::A); CHECK(a.reportText(false).find("127.0.0.1") != std::string::npos); }
      press(ui::Button::B); run(.4); { a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.home\"}"); const int at = a.catalog().find("4-valley-study"); for (int i = 0; i < 30 && a.selected() != at; i++) press(a.selected() < at ? ui::Button::Right : ui::Button::Left); run(.8); press(ui::Button::A); run(.8); CHECK(a.fullScreen() && a.view(at)->live()); shot(r, "study.bmp"); ui::Input d; d.touches = {{ui::Touch::Kind::Down, 1062, 372}, {ui::Touch::Kind::Up, 1062, 372}}; a.frame(d); run(.4); CHECK(a.castView("candela-plush")->expression() == "surprised"); run(1.2); shot(r, "door.bmp"); a.setHour(19); run(.4); shot(r, "dusk.bmp"); a.setHour(22.5); a.setSleepAfter(.5); run(1.6); CHECK(a.asleep()); shot(r, "asleep.bmp"); const ui::Rect b = a.castView("candela-plush")->bounds(); d.touches = {{ui::Touch::Kind::Down, b.cx(), b.y + b.h * .4f}, {ui::Touch::Kind::Up, b.cx(), b.y + b.h * .4f}}; a.frame(d); a.setSleepAfter(300); a.setHour(11); run(.1); CHECK(!a.asleep()); press(ui::Button::B); run(.6); for (int i = 0; i < 9 && a.selected(); i++) press(ui::Button::Left); run(.8); }
      press(ui::Button::X); CHECK(!a.talking() && a.fullScreen()); run(.6);  // not paired: it says so, and no call begins
      { const int at = a.catalog().find("x-muserooms"); CHECK(at >= 0); a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.home\"}"); for (int i = 0; i < 30 && a.selected() != at; i++) { press(ui::Button::Right); run(.5); } press(ui::Button::A); run(.6); CHECK(a.fullRoom() == at); const std::string once = a.commands().invoke("{\"id\":\"1\",\"command\":\"scene.action\",\"params\":{\"name\":\"wave\"}}"); CHECK(once.find("\"playing\":\"wave\"") != std::string::npos); media::Player* main = a.view(at)->player(); run(1.5); CHECK(a.view(at)->player() != main); run(6.2); CHECK(a.view(at)->player() == main && main->stats().opens == 1); CHECK(a.commands().invoke("{\"id\":\"1\",\"command\":\"scene.action\",\"params\":{\"name\":\"none\"}}").find("\"ok\":false") != std::string::npos); } }
    SDL_DestroyRenderer(r); SDL_FreeSurface(target);
}
// 0.5.0: joints with keys and springs, the mouth's shape, drawn rooms, things in a room, the bridge's proof.
static void rig() {
    const std::string f = platform::dataPath("avatars/test-rig"); ::mkdir(platform::dataPath("avatars").c_str(), 0755); removeFolder(f); ::mkdir(f.c_str(), 0755); avatar::Pack p; std::string e;
    auto json = [&](const std::string& j) { writeText(f + "/manifest.json", j.c_str()); return avatar::loadPack(f, p, e); };
    const std::string head = "{\"layers\":[{\"name\":\"body\",\"motions\":[{\"what\":\"rotate\",\"amount\":20,\"with\":\"happy\"}]},{\"name\":\"ear\",\"parent\":\"body\",\"spring\":{\"stiffness\":80,\"damping\":5}},{\"name\":\"m1\",\"mouth\":\"closed\",\"depth\":10},{\"name\":\"m2\",\"mouth\":\"aa\"}],\"clips\":{";
    CHECK(json(head + "\"wave\":{\"seconds\":1,\"blend\":0.1,\"priority\":2,\"tracks\":[{\"layer\":\"body\",\"what\":\"x\",\"keys\":[[0,0],[0.5,100,\"back\"],[1,0]]}]},\"low\":{\"with\":\"wave\",\"seconds\":1,\"loop\":true,\"tracks\":[{\"layer\":\"body\",\"what\":\"x\",\"keys\":[[0,-50]]}]}},\"particles\":[{\"shape\":\"heart\",\"with\":\"happy\",\"rate\":20}],\"shadow\":\"oval\",\"trim\":true}"));
    CHECK(p.clips.size() == 2 && p.emitters.size() == 1 && p.shadow.kind == avatar::Shadow::Kind::Oval && p.trim && p.layers[1].spring == 80 && p.layers[2].depth == 10);
    CHECK(!json(head + "\"x\":{\"tracks\":[{\"layer\":\"nobody\",\"what\":\"x\",\"keys\":[[0,0]]}]}}}") && !json(head + "\"x\":{\"tracks\":[{\"layer\":\"body\",\"what\":\"x\",\"keys\":[[1,0],[0.5,1]]}]}}}")); CHECK(!json("{\"layers\":[{\"name\":\"a\"}],\"particles\":[{\"shape\":\"knife\"}]}") && !json("{\"layers\":[{\"name\":\"a\"}],\"shadow\":\"red\"}"));
    CHECK(json(head + "\"wave\":{\"seconds\":1,\"blend\":0.1,\"priority\":2,\"tracks\":[{\"layer\":\"body\",\"what\":\"x\",\"keys\":[[0,0],[0.5,100],[1,0]]}]},\"low\":{\"with\":\"wave\",\"seconds\":1,\"loop\":true,\"tracks\":[{\"layer\":\"body\",\"what\":\"x\",\"keys\":[[0,-50]]}]}}}"));
    avatar::Rig r(p); avatar::Rig::Now n; n.expression = "idle", n.mouth = "closed", n.eyes = "open"; auto go = [&](double s) { for (int i = 0; i < int(s * 60); i++) r.update(1 / 60.f, n); }; go(.5); CHECK(r.poses()[2].shown == 1 && r.poses()[3].shown == 0 && std::fabs(r.poses()[1].turn) < .01f);
    n.mouth = "aa"; r.update(1 / 60.f, n); CHECK(r.poses()[2].shown > 0 && r.poses()[2].shown < 1 && r.poses()[3].shown > 0); go(.4); CHECK(r.poses()[2].shown == 0 && r.poses()[3].shown == 1);  // one mouth becomes the other
    n.expression = "happy"; go(.1); const float late = r.poses()[1].turn; CHECK(late < -1); go(3); CHECK(std::fabs(r.poses()[1].turn) < .6f && r.poses()[0].turn > 19);                                       // the ear arrives late, and arrives
    n.expression = "wave"; go(.5); CHECK(r.clip() == "wave" && r.poses()[0].x > 80); go(.8); CHECK(r.clip() == "low" && r.poses()[0].x < -40); n.expression = "idle"; go(1.5); CHECK(r.clip().empty() && std::fabs(r.poses()[0].x) < .01f);
    n.gazeX = 1; go(1); CHECK(r.poses()[2].x > 9.5f); for (int i = 0; i < 400; i++) { n.expression = i % 3 ? "happy" : "sad"; r.hit(200); r.update(.1f, n); } CHECK(std::isfinite(r.poses()[1].turn) && std::fabs(r.poses()[1].turn) <= 41);
    CHECK(avatar::keyed({{0, 0, avatar::Ease::Linear}, {1, 10, avatar::Ease::Linear}}, .5f) == 5 && avatar::keyed({{0, 3, avatar::Ease::Linear}, {1, 10, avatar::Ease::Hold}}, .9f) == 3); removeFolder(f);
    auto mouth = [](auto wave) { audio::MouthReader m; std::vector<int16_t> s(9600); for (size_t i = 0; i < s.size(); i++) s[i] = int16_t(wave(double(i) / 48000) * 9000); m.read(s.data(), 4800); return m.read(s.data() + 4800, 4800); }; auto tone = [](double t, double hz) { return std::sin(6.2831853 * hz * t); }; using M = audio::Mouth::Shape; unsigned seed = 1;
    CHECK(mouth([&](double) { return 0.; }).shape() == M::Closed); CHECK(mouth([&](double t) { return tone(t, 420); }).shape() == M::Oo); CHECK(mouth([&](double t) { return tone(t, 300) * .6 + tone(t, 2200) * .6; }).shape() == M::Ee); CHECK(mouth([&](double) { seed = seed * 1664525u + 1013904223u; return seed >> 16 & 1 ? .6 : -.6; }).shape() == M::Ss);
}
static void things() {
    const std::string f = platform::dataPath("rooms/test-things"); ::mkdir(platform::dataPath("rooms").c_str(), 0755); removeFolder(f); ::mkdir(f.c_str(), 0755); rooms::Room r, b; std::string e; r.base = "1-aurora-loft"; r.titleEs = r.titleEn = "Things"; rooms::Prop p; p.kind = "lamp", p.x = .25f, p.size = .3f, p.turn = 30, p.front = true, p.moves = "sway", p.touch = "switch"; r.props = {p, {}}; r.props[1].x = .8f;
    CHECK(rooms::saveRoom(f, r) && rooms::loadRoom(f, b, e) && b.props.size() == 2 && b.props[0].kind == "lamp" && b.props[0].front && b.props[0].turn == 30 && b.props[0].touch == "switch" && std::fabs(b.props[1].x - .8f) < .001f);
    writeText(f + "/props.json", "{\"props\":[{\"kind\":\"bomb\"},{\"kind\":\"image\",\"image\":\"../../secret.png\"},{\"kind\":\"vase\",\"x\":99,\"size\":-4,\"touch\":\"run\"}]}"); { const auto q = rooms::loadProps(f); CHECK(q.size() == 1 && q[0].x == 1.2f && q[0].size == .02f && q[0].touch == "none"); }
    ui::PropsView v; v.set(r.props); CHECK(v.hit(.25f, .5f) == 0 && v.hit(.8f, .5f) == 1 && v.hit(.5f, .1f) == -1 && v.touch(0) == "switch" && v.touch(1).empty() && v.touch(7).empty()); removeFolder(f);
    SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 640, 360, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* s = SDL_CreateSoftwareRenderer(target); { ui::Canvas canvas(s); auto sum = [&] { uint64_t n = 0; for (int i = 0; i < 640 * 360; i++) n = n * 31 + static_cast<const Uint32*>(target->pixels)[i]; return n; };
      for (const std::string& name : ui::LiveScene::names()) { auto l = ui::LiveScene::make(name); CHECK(l); if (!l) continue; auto look = [&](double at, double hour) { l->update(at, hour); canvas.begin(); l->draw(canvas, {0, 0, 1280, 720}, 0, 1, 1); SDL_RenderFlush(s); return sum(); }; const uint64_t day = look(10, 12), later = look(14, 12), night = look(14.1, 23); CHECK((name == "plain" || day != later) && later != night);
          std::string did; for (float u = .05f; u < 1; u += .06f) for (float w = .05f; w < 1; w += .08f) did += l->touch(u, w); CHECK(did.empty() == (name == "plain")); CHECK(std::isfinite(l->ambient().tint.r) && l->ambient().tint.r > .2f); }
      std::vector<rooms::Prop> all; for (const std::string& k : rooms::propKinds()) { rooms::Prop q; q.kind = k; all = {q}; v.set(all); canvas.begin(); SDL_RenderClear(s); SDL_RenderFlush(s); const uint64_t none = sum(); v.update(1, 12); v.draw(canvas, {0, 0, 1280, 720}, false, {1, 1, 1, 1}, 1); SDL_RenderFlush(s); CHECK(sum() != none); } } SDL_DestroyRenderer(s); SDL_FreeSurface(target);
    CHECK(!ui::LiveScene::make("nowhere"));
    std::string c; CHECK(muse::cleanCode("abcd-efgh-jkmn-p234", c) && c == "ABCDEFGHJKMNP234"); CHECK(!muse::cleanCode("abcd-efgh-jkmn-p23", c) && !muse::cleanCode("abcd-efgh-jkmn-p230", c) && !muse::cleanCode("", c)); uint8_t x[32], y[32], one[16] = {1}, two[16] = {2}; muse::bridgeProof("ABCDEFGHJKMNP234", "bridge", one, 16, two, 16, x); muse::bridgeProof("ABCDEFGHJKMNP234", "console", one, 16, two, 16, y); CHECK(std::memcmp(x, y, 32) != 0); muse::bridgeProof("ABCDEFGHJKMNP235", "bridge", one, 16, two, 16, y); CHECK(std::memcmp(x, y, 32) != 0);
}
static void editor() {
    SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(target); ::mkdir(platform::dataPath("props").c_str(), 0755); copyFile(platform::assetPath("avatars/candela/eyes-open.png"), platform::dataPath("props/mine.png"));
    { SystemClock c; ui::App a(r, c, nullptr, nullptr); auto run = [&](double s) { for (double e = c.now() + s; c.now() < e;) a.frame({}); }; auto press = [&](ui::Button b, int n = 1) { while (n-- > 0) { ui::Input i; i.pressed.push_back(b); a.frame(i); } }; auto drag = [&](float x, float y, float u, float v, float pinch = 1, float twist = 0) { ui::Input d; d.touches = {{ui::Touch::Kind::Down, x, y}, {ui::Touch::Kind::Move, u, v}}; a.frame(d); d = {}; d.pinch = pinch, d.twist = twist; a.frame(d); d = {}; d.touches = {{ui::Touch::Kind::Up, u, v}}; a.frame(d); };
      using B = ui::Button; run(.2); if (a.introShowing()) press(B::A); run(.6); press(B::R); run(.4); press(B::X); CHECK(a.editing()); press(B::Plus); press(B::A); CHECK(a.draft().props.empty()); run(.2); shot(r, "shelf.bmp"); press(B::A); CHECK(a.draft().props.size() == 1); press(B::Left); CHECK(a.draft().props[0].kind == "image" && a.draft().props[0].file == "mine.png"); run(.3);
      const float x0 = a.draft().props[0].x, y0 = a.draft().props[0].y; auto X = [](float u) { return 44 + 784 * u; }; auto Y = [](float v) { return 142 + 441 * v; }; drag(X(x0), Y(y0), X(.7f), Y(.3f), 1.5f, 20); { const auto& p = a.draft().props[0]; CHECK(std::fabs(p.x - .7f) < .02f && std::fabs(p.y - .3f) < .02f && std::fabs(p.size - .3f) < .01f && std::fabs(p.turn - 20) < .1f); } press(B::L); CHECK(std::fabs(a.draft().props[0].x - x0) < .001f && a.draft().props[0].turn == 0); press(B::R); CHECK(std::fabs(a.draft().props[0].x - .7f) < .02f);
      { const float ax = a.draft().avatarX, ay = a.draft().avatarY, size = a.draft().avatarSize; drag(X(.7f), Y(.3f), X(ax), Y(ay)); run(.1); drag(X(ax), Y(ay), X(.7f), Y(.3f), 1.1f); CHECK(a.draft().avatarX == ax && a.draft().avatarSize == size && std::fabs(a.draft().props[0].x - .7f) < .02f); }  // over the character, the marked thing goes first
      press(B::Down, 7); press(B::Right); CHECK(a.draft().props[0].touch == "switch"); run(2.3); CHECK(isFile(platform::dataPath("draft/props.json"))); shot(r, "things.bmp"); }
    { SystemClock c; ui::App a(r, c, nullptr, nullptr); auto run = [&](double s) { for (double e = c.now() + s; c.now() < e;) a.frame({}); }; auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); }; using B = ui::Button;  // it was closed in the middle: the draft is there
      run(.2); if (a.introShowing()) press(B::A); run(.6); press(B::R); run(.4); ui::Input t; t.touches = {{ui::Touch::Kind::Down, 1150, 117}, {ui::Touch::Kind::Up, 1150, 117}}; a.frame(t); CHECK(a.editing() && a.draft().props.size() == 1 && a.draft().props[0].touch == "switch"); press(B::X); CHECK(!a.editing() && !isFolder(platform::dataPath("draft"))); const int i = a.catalog().find("my-room-1"); CHECK(i >= 0 && a.catalog().rooms[size_t(i)].props.size() == 1 && isFile(platform::dataPath("rooms/my-room-1/mine.png"))); }
    { SystemClock c; ui::App a(r, c, nullptr, nullptr); auto run = [&](double s) { for (double e = c.now() + s; c.now() < e;) a.frame({}); }; auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); }; using B = ui::Button; run(.2); if (a.introShowing()) press(B::A); run(.7);
      press(B::A); run(.8); CHECK(a.fullScreen()); press(B::X); CHECK(!a.demo() && !a.talking()); a.changeSetting(16, 1); CHECK(a.config().demo); press(B::X); CHECK(a.demo() && !a.talking() && a.microphone().state() == audio::Microphone::State::Closed); run(4.2); CHECK(a.output().voice().waiting() > 0 || a.output().voice().speaking()); shot(r, "demo.bmp"); press(B::X); CHECK(!a.demo() && a.output().voice().waiting() == 0); a.changeSetting(16, 1);
      const int volume = a.config().volume; ::mkdir(platform::dataPath("profiles").c_str(), 0755); Config other; other.volume = 30; other.avatar = "candela"; CHECK(other.save(platform::dataPath("profiles/ana.ini"))); a.changeSetting(20, 1); CHECK(a.config().profile == "ana" && a.config().volume == 30 && a.config().avatar == "candela" && a.config().setupDone); a.changeSetting(20, -1); CHECK(a.config().profile.empty() && a.config().volume == volume); removeFolder(platform::dataPath("profiles")); }
    { SystemClock c; ui::App a(r, c, nullptr, nullptr); auto run = [&](double s) { for (double e = c.now() + s; c.now() < e;) a.frame({}); }; auto press = [&](ui::Button b, int n = 1) { while (n-- > 0) { ui::Input i; i.pressed.push_back(b); a.frame(i); } }; using B = ui::Button;  // groups, the shelf and what it catches on
      run(.2); if (a.introShowing()) press(B::A); run(.6); press(B::R); run(.4); press(B::X); CHECK(a.editing()); press(B::Plus); for (int k = 0; k < 3; k++) { press(B::A); press(B::Right); press(B::A); } const auto& P = a.draft().props; CHECK(P.size() == 3 && P[0].kind != P[1].kind && P[1].kind != P[2].kind);
      auto X = [](float u) { return 44 + 784 * u; }; auto Y = [](float v) { return 142 + 441 * v; }; auto drag = [&](float x, float y, float u, float v, float pinch = 1) { ui::Input d; d.touches = {{ui::Touch::Kind::Down, x, y}, {ui::Touch::Kind::Move, u, v}}; a.frame(d); d = {}; d.pinch = pinch; a.frame(d); d = {}; d.touches = {{ui::Touch::Kind::Up, u, v}}; a.frame(d); };
      drag(X(P[2].x), Y(P[2].y), X(.80f), Y(.35f)); CHECK(std::fabs(P[2].x - .80f) < .02f); drag(X(.80f), Y(.35f), X(.505f), Y(.35f)); CHECK(P[2].x == .5f);  // the middle holds it
      drag(X(P[2].x), Y(P[2].y), X(.80f), Y(.33f)); a.setThing(1), a.changeThingRow(9, 1), a.setThing(2), a.changeThingRow(9, 1); const float dx = P[2].x - P[1].x, dy = P[2].y - P[1].y; drag(X(P[2].x), Y(P[2].y), X(.70f), Y(.41f)); CHECK(std::fabs(P[2].x - P[1].x - dx) < .001f && std::fabs(P[2].y - P[1].y - dy) < .001f && P[0].group == 0);
      a.changeThingRow(10, 1); CHECK(std::fabs(P[1].y + P[1].size / 2 - P[2].y - P[2].size / 2) < .001f); press(B::L); CHECK(std::fabs(P[2].y - P[1].y - dy) < .001f); press(B::Minus); CHECK(P.size() == 1); press(B::L); CHECK(P.size() == 3); press(B::B); CHECK(!a.editing());
      const std::string none = a.commands().invoke("{\"id\":\"1\",\"command\":\"room.touch\",\"params\":{\"thing\":\"lamp\"}}"); CHECK(none.find("nothing there") != std::string::npos); CHECK(a.commands().invoke("{\"id\":\"2\",\"command\":\"room.things\"}").find("\"things\"") != std::string::npos); }
    { const std::string f = platform::dataPath("g"); ::mkdir(f.c_str(), 0755); rooms::Prop p; p.group = 3; CHECK(rooms::saveProps(f, {p}) && rooms::loadProps(f)[0].group == 3); removeFolder(f); }
    if (std::getenv("BENCH")) { SystemClock c; ui::App a(r, c, nullptr, nullptr); a.bench(); for (const double e = c.now() + 90; a.benching() && c.now() < e;) a.frame({}); CHECK(!a.benching() && isFile(platform::dataPath("hardware-test.txt"))); }
    { audio::Vad v; std::vector<int16_t> quiet(480, 20), knock(480, 9000); for (int i = 0; i < 20; i++) v.add(quiet.data(), 480, 24000); v.add(knock.data(), 480, 24000); CHECK(!v.voice()); v.add(quiet.data(), 480, 24000); CHECK(!v.voice()); for (int i = 0; i < 3; i++) v.add(knock.data(), 480, 24000); CHECK(v.voice()); const auto s = audio::babble("Hola, a ti."); CHECK(s.size() > 12000 && *std::max_element(s.begin(), s.end()) > 3000); }
    removeFolder(platform::dataPath("rooms/my-room-1")); removeFolder(platform::dataPath("props")); SDL_DestroyRenderer(r); SDL_FreeSurface(target);
}
// 0.6.0: how a start remembers the last one, and Companion.
static void guard() {
    const std::string f = platform::dataPath("guard/"), log = f + "log.txt"; ::mkdir(f.c_str(), 0755); std::remove((f + "start.txt").c_str()); writeText(log, "the old log");
    { Guard g; g.begin(f, log, "1"); CHECK(!g.safe() && !g.crashed()); g.step("decoder: hardware test"); }  // it stops here
    { Guard g; g.begin(f, log, "1"); CHECK(!g.safe() && g.crashed() && g.lastStep() == "decoder: hardware test" && g.badStarts() == 1 && isFile(log + ".previous")); g.step("audio"); }
    { Guard g; g.begin(f, log, "1"); CHECK(g.safe() && g.lastStep() == "audio" && g.badStarts() == 2); g.steady(); }  // twice in a row: safe. And closed from outside once it worked
    { Guard g; g.begin(f, log, "1"); CHECK(!g.safe() && !g.crashed()); g.steady(); g.step("radio: rx"); }
    { Guard g; g.begin(f, log, "1"); CHECK(!g.safe() && g.crashed() && g.lastStep() == "radio: rx" && g.badStarts() == 0); g.end(); }
    { Guard g; g.begin(f, log, "1"); CHECK(!g.safe() && !g.crashed()); g.nextSafe(); g.end(); }
    { Guard g; g.begin(f, log, "1"); CHECK(g.safe() && !g.crashed()); g.end(); }
    { Guard g; g.begin(f, log, "1"); CHECK(!g.safe()); g.step("x"); } { Guard g; g.begin(f, log, "1"); g.step("x"); } { Guard g; g.begin(f, log, "2"); CHECK(!g.safe()); }  // another version has its own chances
    writeText(f + "start.txt", "\xff\xfe junk \n\n\n\n\n\n-7"); { Guard g; g.begin(f, log, "1"); CHECK(!g.safe()); g.end(); } writeText(f + "start.txt", ""); { Guard g; g.begin(f, log, "1"); CHECK(!g.safe() && !g.crashed()); g.end(); } removeFolder(platform::dataPath("guard"));
}
static void audit() {  // what the review of 0.6.0 found
    { audio::Output o; std::string e; o.open(e); SystemClock c; for (int i = 0; i < 12; i++) { auto p = std::make_unique<media::Player>(platform::assetPath("rooms/1-aurora-loft/loop.mp4"), c); p->play(); o.setRoom(p.get()); SDL_Delay(15); p.reset(); SDL_Delay(5); } CHECK(true); }  // its sound is being read while it goes: ASan and TSan look at it
    const std::string f = platform::dataPath("audit.bin"); std::remove(f.c_str()); std::remove((f + ".new").c_str()); std::string node; { muse::Vault v(f); node = v.nodeId(); muse::Secrets s; s.access = "A", s.refresh = "R", s.bridgeCode = "ABCDEFGHJKMNP234"; CHECK(v.put(s)); }
    std::rename(f.c_str(), (f + ".new").c_str()); { muse::Vault v(f); CHECK(v.nodeId() == node && v.get().access == "A"); }  // cut between deleting and naming
    { muse::Vault v(f); const muse::Secrets before = v.get(); v.erase(); CHECK(!v.change([&](muse::Secrets& s) { return s.refresh == before.refresh && (s.access = "NEW", true); }) && !v.has() && v.get().bridgeCode == "ABCDEFGHJKMNP234"); } std::remove(f.c_str());
}
static void companion() {
    SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(target); using B = ui::Button; { Config c = Config::load(platform::dataPath("config.ini")); c.intro = false; c.setupDone = true; c.avatar = "candela"; c.demo = false; c.save(platform::dataPath("config.ini")); }
    { SystemClock c; ui::App a(r, c, nullptr, nullptr); auto run = [&](double s) { for (double e = c.now() + s; c.now() < e;) a.frame({}); }; auto press = [&](B b) { ui::Input i; i.pressed.push_back(b); a.frame(i); }; auto tap = [&](float x, float y) { ui::Input i; i.touches = {{ui::Touch::Kind::Down, x, y}, {ui::Touch::Kind::Up, x, y}}; a.frame(i); };
      run(.4); for (int i = 0; i < 40 && a.catalog().rooms[size_t(a.selected())].id != "5-hearth-room"; i++) press(B::Right); run(.5); press(B::A); run(.8); const float before = a.castView("candela")->bounds().h; press(B::Plus); CHECK(a.companion() && a.fullScreen()); run(3.4); const ui::Rect body = a.castView("candela")->bounds(); CHECK(body.h > before * 1.2f && body.x > 0 && body.x + body.w < 1280 && body.y > 0 && body.y + body.h < 720);  // near, and whole
      CHECK(!a.talking() && a.microphone().state() == audio::Microphone::State::Closed); shot(r, "companion.bmp"); a.changeSetting(22, 1); run(.6); CHECK(!a.companionListening()); a.changeSetting(22, 1);  // with nobody to call, the microphone stays closed
      tap(640, 60); run(.2); tap(100, 48); CHECK(!a.companion() && a.fullScreen()); run(3); CHECK(std::fabs(a.castView("candela")->bounds().h - before) < before * .06f); press(B::Plus); press(B::B); CHECK(!a.companion() && a.fullScreen()); press(B::B); CHECK(!a.fullScreen()); }
    { const std::string f = platform::dataPath(""); std::remove((f + "start.txt").c_str()); { Guard g; g.begin(f, f + "x.log", "1"); g.step("radio: tx"); } Config k = Config::load(f + "config.ini"); k.radio = Config::Radio::Console; k.save(f + "config.ini"); SystemClock c; Guard g; g.begin(f, f + "x.log", "1");
      { ui::App a(r, c, nullptr, nullptr, false, &g); CHECK(a.config().radio == Config::Radio::Bridge && !a.safe()); const diag::Item* i = a.report().find("last_run"); CHECK(i && i->status == diag::Status::Error && i->detail.find("radio: tx") != std::string::npos); }  // what stopped it is off
      Guard h; h.begin(f, f + "x.log", "1"); CHECK(h.safe()); { ::mkdir(platform::dataPath("rooms").c_str(), 0755); ui::App a(r, c, nullptr, nullptr, false, &h); CHECK(a.safe()); for (const rooms::Room& m : a.catalog().rooms) CHECK(!m.fromUser); for (int i = 0; i < 30; i++) a.frame({}); ui::Input p; p.pressed.push_back(B::A); a.frame(p); CHECK(a.fullScreen()); } h.end(); std::remove((f + "start.txt").c_str()); }
    SDL_DestroyRenderer(r); SDL_FreeSurface(target);
}
// ---- 0.7.0 ----
// A made-up Bluetooth stack, moved by hand. `deaf`: how many whole passes nobody answers.
struct HandGatt final : muse::GattPort {
    std::deque<Event> events; std::string log; int deaf = 0, passes = 0, failsToAnnounce = 0; bool busy = false, on = false; int disconnects = 0;
    uint32_t open() override { passes++; log += "o"; return 0; } void close() override { log += "c"; on = false; } uint32_t rename(const std::string&) override { log += "n"; return 0; }
    uint32_t registerServer() override { events.push_back({Event::Kind::Registered, 0, 0xEE, 0, 0, Attribute::Service, {}}); return 0; } uint32_t unregisterServer(uint8_t) override { log += "u"; return 0; }
    uint32_t add(uint8_t s, Attribute w) override { if (passes > deaf && s == 2) events.push_back({Event::Kind::Added, 0, 2, 0, uint16_t(40 + int(w)), w, {}}); return 0; } uint32_t enable(uint8_t) override { return 0; }
    uint32_t announce(bool o) override { if (o && failsToAnnounce > 0) return failsToAnnounce--, 5; on = o; if (o) log += "a"; return 0; } uint32_t notify(uint8_t, const uint8_t*, size_t) override { return busy ? 7 : 0; } uint32_t disconnect(uint8_t) override { disconnects++; return 0; }
    bool next(Event& e) override { if (events.empty()) return false; e = events.front(); events.pop_front(); return true; }
};
static void radio() {
    using K = muse::SetupRadio::Event::Kind; using G = muse::GattPort::Event; ManualClock c; std::string error, how; muse::SetupRadio::Event e;
    auto make = [&](HandGatt*& g) { auto p = std::make_unique<HandGatt>(); g = p.get(); return muse::makeNativeRadio(std::move(p), [&] { return c.now(); }); };
    auto run = [&](muse::SetupRadio& r, double s) { std::vector<K> all; for (double t = 0; t < s; t += .05) { while (r.next(e)) all.push_back(e.kind); c.advance(.05); } return all; };
    HandGatt* g; { auto r = make(g); CHECK(r->open("x", error)); CHECK(run(*r, 3) == std::vector<K>{K::Ready} && g->on && g->passes == 1); }
    { auto r = make(g); g->deaf = 1; r->open("x", error); CHECK(run(*r, 9) == std::vector<K>{K::Ready} && g->passes == 2 && g->on); }                                // the second pass can
    { auto r = make(g); g->deaf = 9; r->open("x", error); CHECK(run(*r, 20) == std::vector<K>{K::Gone} && g->passes == 2 && !g->on && g->log.substr(g->log.size() - 1) == "c"); }
    { auto r = make(g); r->open("x", error); run(*r, 2); g->events.push_back({G::Kind::Connected, 0, 2, 4, 0, muse::GattPort::Attribute::Service, {}}); CHECK(run(*r, 5) == std::vector<K>{K::Connected}); g->on = false; CHECK(run(*r, 25) == std::vector<K>{K::Disconnected} && g->disconnects == 1 && g->on);  // it said nothing
      g->events.push_back({G::Kind::Connected, 0, 2, 5, 0, muse::GattPort::Attribute::Service, {}}); g->events.push_back({G::Kind::Written, 0, 2, 5, 41, muse::GattPort::Attribute::Rx, {1}}); CHECK(run(*r, 60) == (std::vector<K>{K::Connected, K::Write})); g->busy = true; const uint8_t b = 1; CHECK(r->notify(&b, 1) == muse::SetupPeripheral::Notify::Busy); CHECK(run(*r, 8) == std::vector<K>{K::Disconnected});
      g->busy = false; g->failsToAnnounce = 3; g->on = false; g->events.push_back({G::Kind::Connected, 0, 2, 6, 0, muse::GattPort::Attribute::Service, {}}); g->events.push_back({G::Kind::Disconnected, 0, 2, 6, 0, muse::GattPort::Attribute::Service, {}}); run(*r, 6); CHECK(g->on); g->failsToAnnounce = 99; g->events.push_back({G::Kind::Connected, 0, 2, 7, 0, muse::GattPort::Attribute::Service, {}}); g->events.push_back({G::Kind::Disconnected, 0, 2, 7, 0, muse::GattPort::Attribute::Service, {}}); CHECK(run(*r, 12).back() == K::Gone); }
    { auto p = std::make_unique<HandGatt>(); std::string* log = &p->log; std::string seen; const bool ok = muse::rehearseNative(std::move(p), [&] { return c.now(); }, [&] { seen = *log; c.advance(.05); }, {}, how); CHECK(ok && seen.find('n') == std::string::npos && seen.find('a') == std::string::npos); }  // no name, no announcing
    { auto p = std::make_unique<HandGatt>(); p->deaf = 9; CHECK(!muse::rehearseNative(std::move(p), [&] { return c.now(); }, [&] { c.advance(.05); }, {}, how) && how.find("no server") == 0); CHECK(!muse::rehearseNative(nullptr, [&] { return 0.; }, [] {}, {}, how)); }
    // The console alone first; when nobody finds it, a bridge is looked for too, and a phone that does come closes that.
    muse::Vault v(platform::dataPath("radio-vault.bin")); net::Trust t; muse::Pairing p(v, t, c, 0, 1); auto own = std::make_unique<HandGatt>(); g = own.get(); p.setNative(std::move(own)); p.wantNative(true); CHECK(p.open(error) && p.native()); auto go = [&](double s) { for (double k = 0; k < s; k += .05) p.update(), c.advance(.05); };
    go(3); CHECK(p.state() == muse::Pairing::State::WaitingPhone && !p.alsoBridge()); go(muse::Pairing::kAlone); CHECK(p.native() && p.alsoBridge()); g->events.push_back({G::Kind::Connected, 0, 2, 4, 0, muse::GattPort::Attribute::Service, {}}); go(.2); CHECK(!p.alsoBridge() && p.native()); p.close();
    p.wantNative(true, true); CHECK(p.open(error)); go(muse::Pairing::kAlone + 5); CHECK(p.native() && !p.alsoBridge()); p.close(); p.wantNative(false); CHECK(p.open(error) && !p.native()); p.close();
}
static void speaking() {
    // The same made-up room as in echo(): its own echo is nobody, and somebody who speaks over it is heard soon.
    audio::Echo e; std::mt19937 r(5); std::normal_distribution<double> d; std::vector<double> far(24000 * 16); double low = 0; for (size_t i = 0; i < far.size(); i++) { low = low * .85 + d(r) * .15; far[i] = low * 9000 * (.55 + .45 * std::sin(double(i) / 24000 * 5)) * (std::fmod(double(i) / 24000, 4) < 3.2); }
    std::vector<int16_t> clean; double heard = -1; int false1 = 0; const std::vector<int16_t> near = tone(far.size(), 700, 24000, 2600);
    for (size_t at = 0; at + 480 <= far.size(); at += 480) { const double t = double(at) / 24000; std::vector<int16_t> spk(1920), mic(480); for (size_t i = 0; i < 480; i++) { for (int c = 0; c < 4; c++) spk[i * 4 + size_t(c)] = int16_t(far[at + i]); auto f = [&](size_t b) { return at + i >= b ? far[at + i - b] : 0.; }; mic[i] = int16_t(.40 * f(2280) + .20 * f(2700) + .1 * f(3500) + d(r) * 20 + (t > 13 ? near[at + i] : 0)); }
        e.played(spk.data(), 960); clean.clear(); e.clean(mic.data(), 480, clean); if (e.over()) { if (t < 13) false1++, e.heardOver(); else if (heard < 0) heard = t - 13; } }
    std::printf("speaking over (made up): heard after %.2f s, %d false\n", heard, false1); CHECK(false1 == 0 && heard > .1 && heard < .6);
    // A steady noise goes down, and a voice over it stays.
    audio::Echo q; q.setQuiet(true); double before = 0, after = 0, voiced = 0; const std::vector<int16_t> none(1920); for (int k = 0; k < 500; k++) { std::vector<int16_t> mic(480); const bool talk = k > 400; for (size_t i = 0; i < 480; i++) mic[i] = int16_t(d(r) * 500 + (talk ? 5000 * std::sin(double(size_t(k) * 480 + i) * .06) : 0)); q.played(none.data(), 960); clean.clear(); q.clean(mic.data(), 480, clean); if (k > 200 && !talk) before += rmsOf(mic.data(), 480), after += rmsOf(clean.data(), 480); if (k > 440) voiced += rmsOf(clean.data(), 480) / 59; }
    std::printf("steady noise (made up): %.0f dB less; the voice over it at %.0f of 3535\n", 20 * std::log10(before / after), voiced); CHECK(before / after > 2.5 && voiced > 2200);
    // The mouth is that of what is heard, not of what has just been mixed.
    audio::Voice v; const std::vector<int16_t> loud = tone(4800, 400, 24000, 12000); v.push(loud.data(), 4800); v.finish(); std::vector<int16_t> out(2048); v.mix(out.data(), 1024); CHECK(v.mouth().level > .3f && v.mouthHeard(.2).level == 0); v.mix(out.data(), 1024); v.mix(out.data(), 1024); CHECK(v.mouthHeard(.03).level > .3f);
    audio::Lips l; audio::Mouth m{.12f, .10f, .03f, .01f}, o; for (int i = 0; i < 30; i++) o = l.follow(m, 1 / 60.f); CHECK(o.level > .5f && o.low > o.mid && o.mid > o.high); m = {.02f, .02f, 0, 0}; for (int i = 0; i < 4; i++) o = l.follow(m, 1 / 60.f); CHECK(o.level < .2f); for (int i = 0; i < 60; i++) o = l.follow({}, 1 / 60.f); CHECK(o.level == 0);
    using avatar::moodOf; CHECK(moodOf("¡Hola, Alberto!") == "wave" && moodOf("Lo siento mucho.") == "sad" && moodOf("Jajaja, qué bueno.") == "happy" && moodOf("Son las tres y cuarto.").empty() && moodOf("Wow, I didn't expect that.") == "surprised" && moodOf("Déjame pensar.") == "thinking" && moodOf("I'm sorry to hear that!") == "sad" && moodOf("").empty() && moodOf("El hotel tiene bar.").empty());
}
static void pace() {
    Pace p; auto go = [&](double s, double ms, double work) { for (double t = 0; t < s; t += ms / 1000) p.frame(ms / 1000, work / 1000); };
    go(5, 16.7, 5); CHECK(p.scale() == 1); CHECK(std::fabs(p.figures().fps - 60) < 1); p.frame(.05, .01); CHECK(p.figures().worst > 49 && p.figures().low < 40 && p.back(0) > 49);
    go(1.9, 25, 6); CHECK(p.scale() < 1); go(4, 16.7, 6); const float one = p.scale(); CHECK(one < 1); go(8, 16.7, 6); CHECK(p.scale() > one);                       // fewer pixels helped, and later they come back
    Pace q; for (int i = 0; i < 400; i++) q.frame(.025, .02); CHECK(q.scale() == 1);                                                                             // they did not help: it is not a matter of pixels
    Pace s; for (int i = 0; i < 100; i++) s.frame(3, .1); CHECK(s.scale() == 1 && s.figures().fps == 0);
}
static void skies() {
    using K = rooms::Sky::Kind; CHECK(rooms::skyOf(0).kind == K::Clear && rooms::skyOf(3).kind == K::Clouds && rooms::skyOf(45).kind == K::Fog && rooms::skyOf(65).much == 1 && rooms::skyOf(86).kind == K::Snow && rooms::skyOf(95).kind == K::Storm && rooms::skyOf(40).kind == K::Clear);
    int kinds[6] = {}; bool sound = true; for (int d = 0; d < 200; d++) for (int h = 0; h < 24; h += 2) { const auto s = rooms::madeUp(d, h, 6); kinds[int(s.kind)]++; sound = sound && !s.real && s.much >= 0 && s.much <= 1 && s.kind != K::Snow; } CHECK(sound); CHECK(kinds[0] > 800 && kinds[3] > 200 && rooms::madeUp(5, 10.1, 1).kind == rooms::madeUp(5, 11.9, 1).kind);
    net::Weather::Place p; rooms::Sky s; using W = net::Weather; CHECK(W::parsePlace("{\"results\":[{\"name\":\"Berlin\",\"latitude\":52.52437,\"longitude\":13.41053,\"country_code\":\"DE\"}]}", p) && p.name == "Berlin, DE" && std::fabs(p.latitude - 52.524f) < .01f); CHECK(!W::parsePlace("{}", p) && !W::parsePlace("{\"results\":[{\"name\":\"x\",\"latitude\":200,\"longitude\":0}]}", p) && !W::parsePlace("no", p));
    CHECK(W::parseSky("{\"current\":{\"time\":\"2026-12-30T12:00\",\"temperature_2m\":7.5,\"weather_code\":63}}", s) && s.real && s.kind == K::Rain && s.degrees == 7.5f); CHECK(!W::parseSky("{\"current\":{}}", s) && !W::parseSky("{\"current\":{\"weather_code\":1000}}", s) && !W::parseSky("", s)); CHECK(W::encoded("San Sebastián/x&y") == "San%20Sebasti%C3%A1n%2Fx%26y");
    // A room keeps its light and its air, and what is not known in them is left out.
    const std::string f = platform::dataPath("rooms/lit"); ::mkdir(platform::dataPath("rooms").c_str(), 0755); removeFolder(f); ::mkdir(f.c_str(), 0755); rooms::Room r, q; std::string e; r.scene = "plain", r.titleEn = "Lit", r.light = "night", r.lightPower = .9f, r.weather = "petals", r.hours = "dusk", r.shadows = true; for (const std::string& k : rooms::propKinds()) { rooms::Prop o; o.kind = k, o.touch = "weather"; r.props.push_back(o); } CHECK(rooms::saveRoom(f, r) && rooms::loadRoom(f, q, e) && q.light == "night" && std::fabs(q.lightPower - .9f) < .01f && q.weather == "petals" && q.hours == "dusk" && q.shadows && q.props.size() == rooms::propKinds().size() && q.props[0].touch == "weather" && q.hour(3) > 19);
    writeText(f + "/room.ini", "scene = plain\nlight = laser\nweather = frogs\nhours = 25\n"); CHECK(rooms::loadRoom(f, q, e) && q.light.empty() && q.weather.empty() && q.hours.empty() && !q.shadows && q.hour(3) == 3); removeFolder(f);
    // On the screen: the night takes the light away, and a lamp gives it back around it. A room that asks for nothing is not touched.
    SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 640, 360, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* g = SDL_CreateSoftwareRenderer(t); { ui::Canvas c(g); ui::Atmosphere air; auto at = [&](int x, int y) { return int(static_cast<uint8_t*>(t->pixels)[y * t->pitch + x * 4 + 1]); }; auto draw = [&](const rooms::Room& room, const std::vector<ui::Atmosphere::Lamp>& lamps, const rooms::Sky& sky) { SDL_SetRenderDrawColor(g, 200, 200, 200, 255); SDL_RenderClear(g); air.update(12, 12, sky); air.draw(c, room, {0, 0, 1280, 720}, {0, 0, 1280, 720}, lamps, true, 1, 1); SDL_RenderFlush(g); };
      rooms::Room plain; draw(plain, {}, {}); CHECK(at(100, 100) == 200); draw(r, {}, {}); r.weather.clear(); draw(r, {{320, 360, 200, ui::Color{1, .8f, .5f, .9f}}}, {}); const int lit = at(160, 180), dark = at(560, 60); CHECK(dark < 110 && lit > dark + 60);
      for (const std::string& w : rooms::Room::weathers()) { rooms::Room o; o.weather = w; for (int k = 0; k < 6; k++) { rooms::Sky sky; sky.kind = K(k), sky.much = 1; draw(o, {}, sky); } } CHECK(SDL_GetRenderTarget(g) == nullptr);
      // Fewer pixels for the room, and the same screen.
      c.end(); c.begin(); c.beginScene(.6f); CHECK(SDL_GetRenderTarget(g) != nullptr); c.fill({0, 0, 1280, 720}, ui::Color{0, 1, 0, 1}, ui::Color{0, 1, 0, 1}); c.endScene(); CHECK(SDL_GetRenderTarget(g) == nullptr); SDL_RenderFlush(g); CHECK(at(5, 5) > 250 && at(634, 354) > 250); c.end(); CHECK(c.counts().draws == 2);
      for (const char* n : {"study", "hearth", "skyline", "rain-shelter", "far-orbit"}) { auto live = ui::LiveScene::make(n); rooms::Sky sky; sky.kind = K::Storm, sky.much = 1; live->update(1, 12); CHECK(live->setSky(sky)); live->update(1.1, 12); live->draw(c, {0, 0, 1280, 720}, 0, 1, 1); } }
    SDL_DestroyRenderer(g); SDL_FreeSurface(t);
}
static void muses() {  // the clips that only Muse has: long work, and a joy
    const std::string f = platform::dataPath("avatars/finer"); removeFolder(f); ::mkdir(f.c_str(), 0755); for (const char* n : {"idle", "working", "making", "milestone"}) copyFile(kRoom, f + "/" + n + ".mp4"); writeText(f + "/avatar.json", "{\"format\":1,\"name\":\"F\",\"matte\":\"none\",\"animations\":{\"idle\":\"idle.mp4\",\"thinking\":\"working.mp4\",\"making\":\"making.mp4\",\"milestone\":\"milestone.mp4\"}}"); avatar::Pack p; std::string e; CHECK(avatar::loadPack(f, p, e) && p.nearest("speaking") == "idle");
    SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 64, 64, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(t); { ManualClock c; ui::AvatarView v(p, c, {}); avatar::Look look; auto go = [&](double s, avatar::State st) { for (double k = 0; k < s; k += .05) v.setState(st, look, false), v.setPlaying(true), v.update(r), c.advance(.05), SDL_Delay(4); }; go(1, avatar::State::Idle); CHECK(v.showing() == "idle"); go(3, avatar::State::Thinking); CHECK(v.showing() == "thinking"); go(5, avatar::State::Thinking); CHECK(v.showing() == "making"); go(1, avatar::State::Idle); v.react("happy", 2); go(1, avatar::State::Idle); CHECK(v.showing() == "milestone"); } SDL_DestroyRenderer(r); SDL_FreeSurface(t); removeFolder(f);
}
static void helpers() {
    using S = diag::Status; diag::Report r; auto find = [&](const char* id) { for (const auto& a : diag::areas(r)) if (std::string(a.id) == id) return a; return diag::Area(); }; CHECK(diag::areas(r).size() == 7 && find("audio").status == S::Pending); r.set("ble_central", S::Available, ""); r.set("ble_peripheral", S::Available, ""); CHECK(find("bluetooth").status == S::Pending); r.set("ble_server", S::Error, ""); CHECK(find("bluetooth").status == S::Error && find("bluetooth").first == "ble_server"); r.set("ble_server", S::Available, ""); CHECK(find("bluetooth").status == S::Available);
    r.set("tls_api", S::Available, ""); r.set("tls_link", S::Available, ""); r.set("tls_check", S::Available, ""); CHECK(find("tls").status == S::Available && find("services").status == S::Available); r.set("sdk_token", S::Pending, ""); CHECK(find("services").status == S::Pending && find("services").first == "sdk_token"); r.set("clock", S::Error, ""); CHECK(find("tls").first == "clock"); r.set("network", S::Pending, ""); CHECK(find("wifi").first == "network"); for (const auto& a : diag::areas(r)) CHECK(!a.sayEs.empty() && !a.sayEn.empty());
    { media::PictureLoader l; auto a = l.ask("assets/avatars/candela/none.png"); const auto files = listFolder("assets/avatars/candela", false); std::string png; for (const auto& f : files) if (f.size() > 4 && f.substr(f.size() - 4) == ".png") png = f; auto b = l.ask("assets/avatars/candela/" + png); for (int i = 0; i < 500 && !(a->done && b->done); i++) SDL_Delay(2); CHECK(a->done && a->pictures.empty() && !a->error.empty() && b->done && b->pictures.size() == 1); l.frame(); CHECK(l.upload(20u << 20) && !l.upload(1u << 20)); l.frame(); CHECK(l.upload(1000) && l.upload(1000)); for (int i = 0; i < 50; i++) l.ask("assets/avatars/candela/" + png); }  // and it ends with work left
    { const std::string f = platform::dataPath(""); std::remove((f + "start.txt").c_str()); { Guard g; g.begin(f, f + "x.log", "1"); g.doing("too soon"); g.steady(); g.doing("companion, talking"); } Guard g; g.begin(f, f + "x.log", "1"); CHECK(!g.crashed() && !g.safe() && g.lastDoing() == "companion, talking" && g.badStarts() == 0); g.steady(); g.doing("rooms"); g.end(); Guard h; h.begin(f, f + "x.log", "1"); CHECK(h.lastDoing().empty()); h.end(); }
    { Watchdog w(.3); for (int i = 0; i < 30; i++) w.beat(), SDL_Delay(20); CHECK(w.stops() == 0); w.doing("a test"); SDL_Delay(1300); CHECK(w.stops() == 1); w.beat(); w.rest(true); SDL_Delay(900); CHECK(w.stops() == 1); }
}
// Going into Companion and out of it is a matter of the camera: nothing begins again.
static void continuity() {
    SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 640, 360, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(t); { Config c; c.setupDone = true, c.intro = false, c.avatar = "candela", c.lastRoom = "1-aurora-loft"; c.save(platform::dataPath("config.ini")); }
    { SystemClock c; ui::App a(r, c, nullptr, nullptr); auto run = [&](double s) { for (const double e = c.now() + s; c.now() < e;) a.frame({}); }; auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); };
      run(1.2); press(ui::Button::A); run(.8); CHECK(a.fullScreen()); ui::AvatarView* v = a.castView("candela"); media::Player* p = a.view(a.selected())->player(); const double at = p->timeline(), t0 = c.now(); press(ui::Button::Plus); CHECK(a.companion()); run(1); press(ui::Button::B); CHECK(!a.companion() && a.fullScreen()); run(.6); press(ui::Button::Plus); run(.3); press(ui::Button::Plus); run(.3);
      CHECK(a.castView("candela") == v && a.view(a.selected())->player() == p && p->stats().opens == 1 && std::fabs(p->timeline() - at - (c.now() - t0)) < .3);
      for (int k = 0; k < 3; k++) press(ui::Button::Y), run(.1); CHECK(a.config().monitor == 0); a.changeSetting(27, 1); CHECK(a.quality() == 1); a.changeSetting(27, 1); CHECK(a.quality() < 1 && a.rest() > 0); run(.3); shot(r, "saver.bmp"); a.changeSetting(27, 1); CHECK(a.config().pace == Config::Pace::Automatic);
      press(ui::Button::B); run(.5); press(ui::Button::R); run(1.2); shot(r, "library-alive.bmp"); for (int k = 0; k < 3; k++) press(ui::Button::R); run(.4); shot(r, "areas.bmp"); press(ui::Button::Left); run(.1); shot(r, "details.bmp"); press(ui::Button::R); for (int k = 0; k < 4; k++) { a.setSettingGroup(k); for (int i = 0; i < 12; i++) press(ui::Button::Down); run(.1); } shot(r, "settings-group.bmp");
      a.changeSetting(28, 1); CHECK(!a.config().weather); const std::string all = a.reportText(false); CHECK(all.find("startup") != std::string::npos);
      ui::Input in; in.touches = {{ui::Touch::Kind::Down, 10, 300}, {ui::Touch::Kind::Move, 90, 305}, {ui::Touch::Kind::Move, 180, 305}}; a.frame(in); CHECK(a.screen() == ui::Screen::Rooms); }  // from the edge: back
    SDL_DestroyRenderer(r); SDL_FreeSurface(t);
}
// The rooms of three dimensions: their file, where one can walk, and whoever lives there.
static void worlds() {
    const std::string f = platform::dataPath("w1"); ::mkdir(platform::dataPath("").c_str(), 0755); ::mkdir(f.c_str(), 0755); std::string e;
    auto write = [&](const std::string& name, const std::string& body) { FILE* o = std::fopen((f + "/" + name).c_str(), "wb"); std::fwrite(body.data(), 1, body.size(), o); std::fclose(o); };
    { world::World w; for (const char* bad : {"", "{", "[]", "{\"format\":2,\"base\":\"a.glb\"}", "{\"format\":1}", "{\"format\":1,\"base\":\"../a.glb\"}", "{\"format\":1,\"base\":\"a.glb\",\"floor\":[0,0,0.1,3]}"}) { write("world.json", bad); CHECK(!world::loadWorld(f, w, e) && !e.empty()); } }
    for (const char* id : {"0c-aurora-loft-3d", "0d-rainy-studio-3d", "0e-moonlight-bedroom-3d"}) {  // each spot of ours can be walked to
        world::World w; CHECK(world::loadWorld(platform::assetPath(std::string("rooms/") + id), w, e)); CHECK(w.spots.size() >= 6 && w.blocks.size() >= 6 && w.bulbs.size() >= 2);
        world::Floor floor; floor.set(w.floor, w.blocks, .285f); const world::Point home = floor.nearest(w.start[0], w.start[1]); int far = 0;
        for (const auto& s : w.spots) { const world::Point to = s.hasFrom ? world::Point{s.fromX, s.fromZ} : world::Point{s.at.x, s.at.z}, q = floor.nearest(to.x, to.z); const auto way = floor.way(home, to); const bool good = !way.empty() && std::hypot(q.x - to.x, q.z - to.z) < .45f; far += !good; if (!good) std::printf("%s: %s cannot be reached (%.2f)\n", id, s.id.c_str(), double(std::hypot(q.x - to.x, q.z - to.z))); world::Point at = home; for (const auto& p : way) { CHECK(floor.straight(at, p)); at = p; } }
        CHECK(far == 0);
        world::Life l; l.set(w, {}, {}, .285f); l.home(); double t = 0; std::set<std::string> did; bool through = false; world::Life::Now n; n.hour = 15;
        for (int i = 0; i < 30 * 900; i++) { t += 1 / 30.; n.at = t; l.update(1 / 30.f, n); did.insert(l.doing()); if (l.doing() == "walk") { const world::Point q = floor.nearest(l.at().x, l.at().z); through |= std::hypot(q.x - l.at().x, q.z - l.at().z) > .13f; } CHECK_QUIET(std::isfinite(l.at().x) && std::isfinite(l.yaw())); }
        CHECK(did.count("walk") && did.count("sit") && did.size() >= 4 && !through && l.steps() > 10);
        // It is called in the middle of something, comes, and goes back to it.
        l.home(); CHECK(l.ask("sleep", world::Life::By::Muse) && l.by() == world::Life::By::Muse); CHECK(!l.ask("fly", world::Life::By::Muse)); l.home(); std::string was; for (int i = 0; i < 30 * 200 && !(l.doing() == "look" || l.doing() == "play" || l.doing() == "work"); i++) t += 1 / 30., n.at = t, l.update(1 / 30.f, n); was = l.where(); CHECK(!was.empty() && l.by() == world::Life::By::Itself);
        n.attends = true; for (int i = 0; i < 30 * 12; i++) t += 1 / 30., n.at = t, l.update(1 / 30.f, n); CHECK(l.attending() && l.doing() == "stand" && std::fabs(std::remainder(l.yaw(), 6.2831853f)) < .2f && std::hypot(l.at().x - home.x, l.at().z - home.z) < 1.3f);
        n.attends = false; for (int i = 0; i < 30 * 16; i++) t += 1 / 30., n.at = t, l.update(1 / 30.f, n); CHECK(l.where() == was);
        n.asleep = true; for (int i = 0; i < 30 * 40; i++) t += 1 / 30., n.at = t, l.update(1 / 30.f, n); CHECK(l.doing() == "sleep");
    }
    { world::World w; w.things = {}; world::Thing t; t.kind = "lantern", t.at = {1.25f, .5f, -.75f}, t.turn[0] = 45, t.turn[1] = -10, t.size = 1.5f, t.on = false, t.group = 3, t.tint[1] = .5f, t.touch = "spin"; w.things = {t}; w.dayPower = .4f, w.lampsWhen = 2, w.camera.fov = .5f; CHECK(world::saveChanges(f, w)); world::World k; CHECK(world::loadChanges(f, k) && k.things.size() == 1); const world::Thing& q = k.things[0]; CHECK(q.kind == t.kind && q.at.x == t.at.x && q.at.z == t.at.z && q.turn[1] == -10 && q.size == 1.5f && !q.on && q.group == 3 && q.tint[1] == .5f && q.touch == "spin" && std::fabs(k.dayPower - .4f) < .001f && k.lampsWhen == 2 && std::fabs(k.camera.fov - .5f) < .001f); }
    { const auto lib = world::loadLibrary(platform::assetPath("things3d"), "/none"); CHECK(lib.size() == 24); int bad = 0; for (const auto& k : lib) { if (k.id == "point") continue; model::Model m; if (!model::loadGlb(k.file, m, e) || m.vertices > 12000 || m.low.y < -.75f) bad++, std::printf("%s: %s\n", k.id.c_str(), e.c_str()); if (k.spot == "sit") CHECK(k.w > 0 && k.seat > .2f); } CHECK(bad == 0); for (const auto& k : world::loadLibrary(platform::assetPath("wear"), "/none")) if (k.id != "point") { model::Model m; CHECK(model::loadGlb(k.file, m, e)); } }
    { model::Camera c; float u, v, far; CHECK(c.project({0, 1, 0}, 16.f / 9, u, v, far) && std::fabs(u - .5f) < .001f && std::fabs(v - .5f) < .001f); c.shift = -.4f; CHECK(c.project({.6f, 0, .4f}, 16.f / 9, u, v, far)); model::Vec3 p; CHECK(c.ground(u, v, 16.f / 9, 0, p) && std::fabs(p.x - .6f) < .01f && std::fabs(p.z - .4f) < .01f); CHECK(!c.project({0, 0, 9}, 16.f / 9, u, v, far)); }
    { ui::WorldView v(platform::assetPath("rooms/0c-aurora-loft-3d"), ""); CHECK(!v.failed()); for (int i = 0; i < 400 && !v.ready(); i++) SDL_Delay(10); CHECK(v.ready() && v.bytes() > 100000); v.world().things.resize(1); v.world().things[0].kind = "armchair", v.world().things[0].at = {.3f, 0, -.4f}; v.changed(); for (int i = 0; i < 200; i++) SDL_Delay(2), v.update(i * .02, 12); CHECK(v.life().spots().back().what == "sit"); float U, V, far; CHECK(v.camera().project({.3f, .4f, -.4f}, ui::WorldView::kAspect, U, V, far) && v.hit(U, V) == 0 && v.hit(.02f, .02f) == -1); CHECK(v.use(0) == "armchair" && v.life().by() == world::Life::By::Owner); v.setLamps(true); CHECK(v.lampsLit()); v.sleep(); CHECK(v.bytes() == 0); }
    { SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(s); Config c; c.setupDone = true; c.intro = false; c.avatar = "candela-3d"; c.lastRoom = "0e-moonlight-bedroom-3d"; c.save(platform::dataPath("config.ini")); SystemClock k;
      { ui::App a(r, k, nullptr, nullptr); using B = ui::Button; auto run = [&](double q) { for (const double z = k.now() + q; k.now() < z;) a.frame({}); }; auto press = [&](B b, int n = 1) { while (n-- > 0) { ui::Input i; i.pressed.push_back(b); a.frame(i); } };  // with no GPU the room is its pictures, and all the rest is there
        run(.6); a.startCreator(a.selected()); CHECK(a.creating() && a.fullScreen()); run(.6); press(B::A); press(B::A); auto& w = *a.view(a.selected())->world(); CHECK(w.world().things.size() == 1); press(B::Right, 3); CHECK(w.world().things[0].size > 1.2f); press(B::Down); press(B::Right, 2); CHECK(w.world().things[0].turn[0] == 30); a.press(3911); CHECK(w.world().things.size() == 2); press(B::L); CHECK(w.world().things.size() == 1); press(B::R); CHECK(w.world().things.size() == 2); press(B::Minus); CHECK(w.world().things.size() == 1); press(B::Plus); press(B::Left, 2); CHECK(std::fabs(w.world().dayPower - .8f) < .01f);
        run(4.5); CHECK(isFile(platform::dataPath("draft3d/changes.json")));
        press(B::X); CHECK(!a.creating() && !isFile(platform::dataPath("draft3d/changes.json"))); run(.4); const int mine = a.catalog().find("my-world-1"); CHECK(mine >= 0 && a.catalog().rooms[size_t(mine)].base == "0e-moonlight-bedroom-3d"); CHECK(a.view(mine)->world() && a.view(mine)->world()->world().things.size() == 1); const int from = a.catalog().find("0e-moonlight-bedroom-3d"); CHECK(from >= 0 && a.view(from)->world()->world().things.empty());
        { const std::string z = platform::dataPath("w1.zip"), out = platform::dataPath("w1out"); ::mkdir(out.c_str(), 0755); CHECK(zipFolder(platform::dataPath("rooms/my-world-1"), z, e) && unzip(z, out, {}, e)); world::World k; CHECK(world::loadChanges(out, k) && k.things.size() == 1); removeFolder(out); std::remove(z.c_str()); }
        a.startCreator(mine); run(.5); press(B::A); press(B::A); run(4.5); CHECK(isFile(platform::dataPath("draft3d/changes.json"))); a.view(mine)->world()->world().things.resize(1); a.startCreator(mine); CHECK(a.view(mine)->world()->world().things.size() == 2); press(B::L); CHECK(a.view(mine)->world()->world().things.size() == 1); press(B::B, 3); run(.4); CHECK(!a.creating());
        const std::string said = a.commands().invoke("{\"id\":\"1\",\"command\":\"avatar.go\",\"params\":{\"to\":\"sleep\"}}"); CHECK(said.find("going") != std::string::npos); CHECK(a.commands().invoke("{\"id\":\"2\",\"command\":\"avatar.places\"}").find("\"asked_by\":\"muse\"") != std::string::npos);
        CHECK(a.commands().invoke("{\"id\":\"3\",\"command\":\"desk.timer\",\"params\":{\"minutes\":0.002,\"text\":\"tea\"}}").find("minutes") != std::string::npos); run(1); CHECK(a.ringing().find("tea") != std::string::npos); press(B::A); CHECK(a.ringing().empty()); }
      SDL_DestroyRenderer(r); SDL_FreeSurface(s); std::remove(platform::dataPath("config.ini").c_str()); }
    removeFolder(f);
}
static void agenda() {
    Agenda a; Agenda::Alarm k; k.hour = 8, k.minute = 30, k.days = 31; a.alarms = {k}; auto at = [&](int wd, int h, int m, double passed = 1) { return a.update(1e9, 2026, 12, 28 + wd, wd, h, m, passed); };
    CHECK(at(0, 8, 29).empty()); auto s = at(0, 8, 30); CHECK(s.size() == 1 && s[0].kind == Agenda::Said::Kind::Alarm && !s[0].late); CHECK(at(0, 8, 30).empty() && at(0, 8, 31).empty()); CHECK(at(1, 8, 30).size() == 1); Agenda b; b.alarms = {k}; CHECK(b.update(1e9, 2027, 1, 2, 5, 8, 30, 1).empty());  // a Saturday
    Agenda c; c.alarms = {k}; s = c.update(1e9, 2026, 12, 28, 0, 8, 45, 0); CHECK(s.size() == 1 && s[0].late); Agenda d; d.alarms = {k}; CHECK(d.update(1e9, 2026, 12, 28, 0, 12, 0, 0).empty() && d.update(1e9, 2026, 12, 28, 0, 12, 1, 1).empty());
    k.days = 0; Agenda o; o.alarms = {k}; CHECK(o.update(1e9, 2026, 12, 28, 0, 8, 30, 1).size() == 1 && !o.alarms[0].on);
    Agenda t; t.timers.push_back({3, 3, true, "x"}); CHECK(t.update(0, 2026, 1, 1, 3, 1, 1, 2).empty() && t.update(0, 2026, 1, 1, 3, 1, 1, 2).size() == 1 && !t.timers[0].on); t.notes.push_back({"n", 100, false, false}); CHECK(t.update(99, 2026, 1, 1, 3, 1, 1, 1).empty() && t.update(100, 2026, 1, 1, 3, 1, 1, 1).size() == 1 && t.update(101, 2026, 1, 1, 3, 1, 1, 1).empty());
    t.workMinutes = 1, t.restMinutes = 1; t.focus(true); int rests = 0; for (int i = 0; i < 60 * 9; i++) for (const auto& q : t.update(0, 2026, 1, 1, 3, 1, 1, 1)) rests += q.kind == Agenda::Said::Kind::Rest; CHECK(rests == 4 && t.rounds() == 4); t.focus(false); CHECK(t.focusing() == Agenda::Focus::Off);
    const std::string f = platform::dataPath("agenda-test.json"); a.notes.push_back({"\"ñ\"\n", 5e8, true, true}); CHECK(a.save(f)); Agenda z; CHECK(z.load(f) && z.alarms.size() == 1 && z.alarms[0].days == 31 && z.notes.size() == 1 && z.notes[0].text == a.notes[0].text && z.notes[0].done); std::remove(f.c_str());
}
static void dress() {
    const std::string f = platform::dataPath("dress-test.json"); avatar::Dress d; d.clips["wave"] = "Hello", d.clips["sad"] = "-", d.shapes["open"] = "jawOpen", d.paints["skin"].g = .5f, d.paints["skin"].hidden = true, d.turn = 90, d.size = 1.2f; avatar::Dress::Wear w; w.what = "hat", w.at[1] = .9f, w.size = 1.1f; d.wear = {w}; CHECK(!d.usual() && d.save(f)); avatar::Dress k; CHECK(avatar::Dress::load(f, k) && k.clips == d.clips && k.shapes == d.shapes && k.paints["skin"].hidden && k.paints["skin"].g == .5f && k.wear.size() == 1 && k.wear[0].what == "hat" && std::fabs(k.wear[0].at[1] - .9f) < .001f && k.turn == 90);
    { FILE* o = std::fopen(f.c_str(), "wb"); std::fputs("{\"wear\":[{\"what\":\"../../x\"},{\"what\":\"a/b\"},{\"what\":\"hat\",\"size\":1e9}]}", o); std::fclose(o); } CHECK(avatar::Dress::load(f, k) && k.wear.size() == 1 && k.wear[0].size == 5); CHECK(avatar::Dress().save(f) && !isFile(f));
    CHECK(avatar::guessClip("walk", {"mixamo.com", "Walking"}) == "Walking" && avatar::guessClip("idle", {"Armature|Idle", "x"}) == "Armature|Idle" && avatar::guessClip("wave", {"a"}).empty() && avatar::guessShape("open", {"browInnerUp", "jawOpen"}) == "jawOpen" && avatar::guessShape("blink", {"Fcl_EYE_Close", "Fcl_MTH_A"}) == "Fcl_EYE_Close" && avatar::guessShape("open", {"Fcl_MTH_A"}) == "Fcl_MTH_A");
    model::Model m, hat; std::string e; CHECK(model::loadGlb(platform::assetPath("avatars/candela-3d/candela.glb"), m, e) && model::loadGlb(platform::assetPath("wear/hat.glb"), hat, e)); const size_t t = m.triangles; CHECK(model::attach(m, hat, m.node("body"), {0, 1, 0}, {}, {1, 1, 1}) && m.triangles == t + hat.triangles && m.order.size() == m.nodes.size()); model::Pose p(m); p.play(m.clip("walk"), .3, 1, true), p.settle(); CHECK(std::fabs(p.world(int(m.nodes.size()) - 1).m[13] - 1.42f) < .1f);
    // A .gltf with its parts inside, made into one piece.
    { FILE* o = std::fopen(f.c_str(), "wb"); std::fputs("{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":36,\"uri\":\"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\"}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}", o); std::fclose(o); std::vector<uint8_t> g; model::Model one; CHECK(model::packGltf(f, g, e) && model::parseGlb(g.data(), g.size(), one, e) && one.triangles == 1 && one.high.x == 1); }
    { FILE* o = std::fopen(f.c_str(), "wb"); std::fputs("{\"buffers\":[{\"byteLength\":3,\"uri\":\"../secret\"}]}", o); std::fclose(o); std::vector<uint8_t> g; CHECK(!model::packGltf(f, g, e) && e.find("folder") != std::string::npos); } std::remove(f.c_str());
}
static void chats() {
    muse::Chat c; CHECK(!c.say("  \n ") && c.say(" hola ")); muse::Chat::Out o; CHECK(c.next(o) && o.text == "hola" && o.id.empty() && !c.next(o)); c.answered(o, 0, ""); CHECK(c.current().messages[0].state == muse::Chat::State::Failed); c.retry(o.key); CHECK(c.next(o)); c.answered(o, 200, "{\"ok\":true,\"result\":{\"message_id\":\"m1\"}}"); CHECK(c.current().messages[0].key == "m1" && c.busy());
    c.followed(200); c.event("{\"type\":\"event\",\"event\":\"message.user\",\"seq\":4,\"payload\":{\"message_id\":\"m1\",\"display_text\":\"hola\"}}"); CHECK(c.current().messages.size() == 1); c.event("{\"type\":\"event\",\"event\":\"message.user\",\"seq\":3,\"payload\":{\"message_id\":\"old\",\"display_text\":\"viejo\"}}"); CHECK(c.current().messages.size() == 1);
    for (const char* bad : {"", "{", "null", "[]", "{\"type\":\"event\"}", "{\"type\":\"event\",\"event\":\"delta.text_append\",\"payload\":{\"message_id\":5,\"text\":[]}}"}) c.event(bad), c.history(bad); CHECK(c.current().messages.size() == 1);
    for (int i = 0; i < 40; i++) c.start(), c.say("n" + std::to_string(i)), c.next(o), c.answered(o, 200, "{}"); CHECK(c.talks().size() <= muse::Chat::kMostTalks && c.talks()[0].id.empty()); muse::Chat k; k.load(c.save()); CHECK(k.talks().size() == c.talks().size() && k.current().messages.back().text == "n39"); k.load("{\"talks\":[{\"id\":\"x\"}]}"); CHECK(k.talks().size() == c.talks().size()); k.forget(k.currentId()); CHECK(k.currentId().empty()); k.clear(); CHECK(k.talks().size() == 1);
    std::string t; const std::string f = platform::dataPath("kept"); CHECK(muse::Vault::keep(f, "secreto", "ABCDEFGH") && muse::Vault::open(f, t, "ABCDEFGH", 1000) && t == "secreto" && !muse::Vault::open(f, t, "ABCDEFGX", 1000) && !muse::Vault::open(f, t, "ABCDEFGH", 20)); std::vector<uint8_t> raw; CHECK(readFile(f, raw, 1000) && std::string(raw.begin(), raw.end()).find("secreto") == std::string::npos); std::remove(f.c_str());
}
int main() {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); platform::init();
    agenda(); dress(); chats(); worlds(); machine(); buffers(); settings(); session(); messages(); vault(); voice(); jitter(); echo(); protocol(); museRooms(); zips(); mattes(); bust(); tones(); gains(); models(); packs(); ambience(); cycles(); player(); application(); rig(); things(); editor(); guard(); audit(); companion(); radio(); speaking(); pace(); skies(); muses(); helpers(); continuity(); SDL_Quit();
    std::printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
