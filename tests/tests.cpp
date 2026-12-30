// MuseNX2 — SPDX-License-Identifier: MIT
// Host tests. FakeTransport and FakeMic are mocks: they stand in for Muse and for a microphone.
#include <SDL2/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <sys/stat.h>
#include "core/ini.h"
#include "ui/app.h"
#include "muse/link_setup.h"
#include "audio/vad.h"
#include "audio/voice.h"
#include "muse/voice_protocol.h"
#include "muse/wifi_transport.h"
#include "muse/commands.h"
#include "muse/envelope.h"
#include "muse/vault.h"
using namespace mnx;
static int failed = 0, checks = 0;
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
static void player() {
    ManualClock c; media::Player p(kRoom, c); p.play(); double last = -1; bool forward = true;
    for (int i = 0; i < 60 * 14; i++) {
        for (int w = 0; w < 400 && p.stats().queued < media::Player::kQueue; w++) SDL_Delay(1);
        if (p.update()) { double t = p.current()->timeline; if (last >= 0 && std::fabs(t - last - 1 / 30.) > .002) forward = false; last = t; }
        c.advance(1 / 60.);
    }
    auto s = p.stats(); CHECK(forward); CHECK(last > 13.8); CHECK(s.loops >= 2); CHECK(s.opens == 1); CHECK(s.dropped == 0 && s.slips == 0);
    p.pause(); double at = p.timeline(); c.advance(5); CHECK(!p.update() && p.timeline() == at); p.play(); c.advance(.04); CHECK(p.update());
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
    audio::Vad v; const std::vector<int16_t> hum = tone(480, 100, 24000, 150), loud = tone(480, 300, 24000, 9000), burst(480, 32767); for (int i = 0; i < 100; i++) v.add(hum.data(), 480, 24000); CHECK(!v.voice()); v.add(loud.data(), 480, 24000); CHECK(v.voice() && !v.clipping()); for (int i = 0; i < 10; i++) v.add(hum.data(), 480, 24000); CHECK(v.voice()); for (int i = 0; i < 20; i++) v.add(hum.data(), 480, 24000); CHECK(!v.voice()); v.add(burst.data(), 480, 24000); CHECK(v.clipping());
}
static void copyFile(const std::string& from, const std::string& to) { FILE *a = std::fopen(from.c_str(), "rb"), *b = std::fopen(to.c_str(), "wb"); char x[4096]; size_t n; while (a && b && (n = std::fread(x, 1, sizeof x, a)) > 0) std::fwrite(x, 1, n, b); if (a) std::fclose(a); if (b) std::fclose(b); }
static void museRooms() {
    const std::string f = platform::dataPath("rooms/x-muserooms"); ::mkdir(f.c_str(), 0755); ::mkdir((f + "/actions").c_str(), 0755);
    for (const char* n : {"/background.mp4", "/background-night.mp4", "/actions/listening.mp4", "/actions/speak-night.mp4", "/actions/wave.mp4"}) copyFile(kRoom, f + n);
    rooms::Room r; std::string e; CHECK(rooms::loadRoom(f, r, e)); CHECK(r.clip("loop", false) == f + "/background.mp4" && r.clip("loop", true) == f + "/background-night.mp4"); CHECK(r.clip("listen", true) == f + "/actions/listening.mp4" && r.clip("speak", false).empty()); CHECK(r.actions == std::vector<std::string>{"wave"});
    std::string p; using W = muse::WifiTransport; CHECK(W::cleanPath("/workspace/a room.mp4", p) && p == "workspace/a%20room.mp4"); CHECK(!W::cleanPath("../secret", p) && !W::cleanPath("a/../b", p) && !W::cleanPath("a//b", p) && !W::cleanPath("", p) && !W::cleanPath("a\nb", p));
    Config c; c.rooms["a"].avatar = 2; c.rooms["a"].favourite = true; c.rooms["b"]; c.talk = TalkMode::PushToTalk; c.videos = 2; const std::string q = platform::dataPath("t.ini"); CHECK(c.save(q)); c = Config::load(q); CHECK(c.rooms.size() == 1 && c.rooms["a"].avatar == 2 && c.rooms["a"].favourite && c.rooms["a"].sound && c.talk == TalkMode::PushToTalk && c.videos == 2);
    muse::Commands k; std::string held; k.addLater("slow", "x", "{\"a\":{\"type\":\"string\"}}", [&](const cJSON*, const std::string& id) { held = id; return std::string(); }, "{\"b\":{\"type\":\"string\"}}"); CHECK(k.invoke("{\"id\":\"9\",\"command\":\"slow\",\"params\":{\"a\":\"1\"}}").empty() && held == "9"); CHECK(k.invoke("{\"id\":\"9\",\"command\":\"slow\"}").find("a is required") != std::string::npos); CHECK(k.describe("d", "0").find("\"optional\":{\"b\"") != std::string::npos); CHECK(muse::Commands::result("9", nullptr, "").find("\"ok\":true") != std::string::npos);
    ManualClock t; avatar::Machine m(t); m.apply(avatar::Trigger::ConnectStarted); m.apply(avatar::Trigger::Connected); bool noisy = false; m.onChange([&](avatar::State, avatar::State) { noisy |= !m.quiet(); }); for (int i = 0; i < 400; i++) { m.converse(avatar::State::Thinking); t.advance(.5); m.update(); } CHECK(m.state() == avatar::State::Thinking && !noisy);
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
    { SystemClock c; ui::App a(r, c, nullptr, nullptr);
      auto run = [&](double s) { double e = c.now() + s; while (c.now() < e) a.frame({}); };
      auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); };
      run(2.4); CHECK(a.introShowing()); shot(r, "intro.bmp"); run(1.3); CHECK(!a.introShowing()); CHECK(a.wizardShowing()); run(.5); shot(r, "wizard.bmp");
      for (int i = 0; i < 3; i++) press(ui::Button::A); CHECK(a.wizardShowing()); press(ui::Button::B); press(ui::Button::A); press(ui::Button::A); CHECK(!a.wizardShowing() && a.config().setupDone); run(1.2); shot(r, "rooms.bmp");
      media::Player* p = a.view(0)->player(); const int textures = a.view(0)->texturesCreated(); double before = p->timeline(), t0 = c.now();
      ui::Input tap; tap.touches = {{ui::Touch::Kind::Down, 640, 300}, {ui::Touch::Kind::Up, 640, 300}}; a.frame(tap); CHECK(a.fullScreen()); run(.9); CHECK(a.fullAmount() == 1); shot(r, "full.bmp");
      { const Uint32* px = static_cast<const Uint32*>(target->pixels); const Uint32 corner = px[200 * 1280 + 1200]; CHECK(((corner >> 16 & 255) + (corner >> 8 & 255) + (corner & 255)) > 60); }  // the whole picture is there
      CHECK(a.view(0)->player() == p && p->stats().opens == 1 && a.view(0)->texturesCreated() == textures); CHECK(std::fabs((p->timeline() - before) - (c.now() - t0)) < .3);
      
      press(ui::Button::Y); CHECK(a.config().stats); run(.1); press(ui::Button::Right); CHECK(a.fullScreen() && a.fullRoom() == 1); run(.2); shot(r, "slide.bmp"); run(.6); media::Player* q = a.view(1)->player(); CHECK(q->stats().opens == 1 && q->playing() && !p->playing()); press(ui::Button::Left); run(.6); CHECK(a.fullRoom() == 0 && p->playing() && p->stats().opens == 1 && a.view(0)->player() == p);
      { const std::string answer = a.commands().invoke("{\"id\":\"1\",\"method\":\"link.invoke\",\"command\":\"rooms.show\",\"params\":{\"room\":\"2-tide-room\"}}"); CHECK(answer.find("\"ok\":true") != std::string::npos && a.selected() == 1); CHECK(a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.show\",\"params\":{\"room\":\"../x\"}}").find("no such room") != std::string::npos); a.commands().invoke("{\"id\":\"2\",\"command\":\"rooms.home\"}"); CHECK(!a.fullScreen()); }
      run(.6); press(ui::Button::Left); run(.6); press(ui::Button::A); run(.6); CHECK(a.fullScreen() && a.fullRoom() == 0);
      press(ui::Button::B); run(.7); CHECK(!a.fullScreen() && a.fullAmount() == 0 && p->stats().opens == 1);
      press(ui::Button::R); CHECK(a.screen() == ui::Screen::Avatar); run(.3); press(ui::Button::Right); run(.5); shot(r, "avatar.bmp"); press(ui::Button::R); CHECK(a.screen() == ui::Screen::Muse); run(.5); shot(r, "muse.bmp"); press(ui::Button::R); run(.3); press(ui::Button::A); run(3); { ui::Input d; for (int i = 0; i < 5; i++) d.pressed.push_back(ui::Button::Down); a.frame(d); } run(.4); shot(r, "diagnostics.bmp"); CHECK(a.report().find("clock") && a.report().find("vault")->status == diag::Status::Available); for (int i = 0; i < 40 && !a.report().find("tls_check"); i++) run(1); CHECK(a.report().find("tls_check") && a.report().find("tls_api"));
      CHECK(a.report().find("muse")->status == diag::Status::Unsupported && a.report().find("link_setup")->status == diag::Status::Available);
      press(ui::Button::R); run(.4); shot(r, "settings.bmp"); for (int i = 0; i < 13; i++) press(ui::Button::Down); { const std::string all = a.reportText(true); Json j = parseJson(all); CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(j.get(), "checks")) > 30); CHECK(all.find("127.0.0.1") == std::string::npos && all.find("(hidden)") != std::string::npos); press(ui::Button::A); CHECK(a.reportText(false).find("127.0.0.1") == std::string::npos); press(ui::Button::A); CHECK(a.reportText(false).find("127.0.0.1") != std::string::npos); }
      press(ui::Button::B); run(.4); press(ui::Button::X); CHECK(!a.talking() && a.fullScreen()); run(.6);  // not paired: it says so, and no call begins
      { const int at = a.catalog().find("x-muserooms"); CHECK(at >= 0); a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.home\"}"); for (int i = 0; i < 6; i++) { press(ui::Button::Right); run(.5); } press(ui::Button::A); run(.6); CHECK(a.fullRoom() == at); const std::string once = a.commands().invoke("{\"id\":\"1\",\"command\":\"scene.action\",\"params\":{\"name\":\"wave\"}}"); CHECK(once.find("\"playing\":\"wave\"") != std::string::npos); media::Player* main = a.view(at)->player(); run(1.5); CHECK(a.view(at)->player() != main); run(6.2); CHECK(a.view(at)->player() == main && main->stats().opens == 1); CHECK(a.commands().invoke("{\"id\":\"1\",\"command\":\"scene.action\",\"params\":{\"name\":\"none\"}}").find("\"ok\":false") != std::string::npos); } }
    SDL_DestroyRenderer(r); SDL_FreeSurface(target);
}
int main() {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); platform::init();
    machine(); buffers(); settings(); session(); messages(); vault(); voice(); jitter(); echo(); protocol(); museRooms(); cycles(); player(); application(); SDL_Quit();
    std::printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
