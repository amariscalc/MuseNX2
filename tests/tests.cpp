// MuseNX2 — SPDX-License-Identifier: MIT
// Host tests. FakeTransport and FakeMic are mocks: they stand in for Muse and for a microphone.
#include <SDL2/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "core/ini.h"
#include "ui/app.h"
#include "muse/link_setup.h"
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
      run(2.4); CHECK(a.introShowing()); shot(r, "intro.bmp"); run(1.8); CHECK(!a.introShowing()); shot(r, "rooms.bmp");
      media::Player* p = a.view(0)->player(); const int textures = a.view(0)->texturesCreated(); double before = p->timeline(), t0 = c.now();
      ui::Input tap; tap.touches = {{ui::Touch::Kind::Down, 640, 300}, {ui::Touch::Kind::Up, 640, 300}}; a.frame(tap); CHECK(a.fullScreen()); run(.9); CHECK(a.fullAmount() == 1); shot(r, "full.bmp");
      { const Uint32* px = static_cast<const Uint32*>(target->pixels); const Uint32 corner = px[200 * 1280 + 1200]; CHECK(((corner >> 16 & 255) + (corner >> 8 & 255) + (corner & 255)) > 60); }  // the whole picture is there
      CHECK(a.view(0)->player() == p && p->stats().opens == 1 && a.view(0)->texturesCreated() == textures); CHECK(std::fabs((p->timeline() - before) - (c.now() - t0)) < .3);
      press(ui::Button::B); run(.7); CHECK(!a.fullScreen() && a.fullAmount() == 0 && p->stats().opens == 1);
      press(ui::Button::R); CHECK(a.screen() == ui::Screen::Avatar); run(.3); press(ui::Button::Right); run(.5); shot(r, "avatar.bmp"); press(ui::Button::R); run(.6); shot(r, "diagnostics.bmp");
      CHECK(a.report().find("muse")->status == diag::Status::Unsupported && a.report().find("link_setup")->status == diag::Status::Available);
      press(ui::Button::R); run(.4); shot(r, "settings.bmp"); }
    SDL_DestroyRenderer(r); SDL_FreeSurface(target);
}
int main() {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); platform::init();
    machine(); buffers(); settings(); session(); player(); application(); SDL_Quit();
    std::printf("%d checks, %d failed\n", checks, failed); return failed != 0;
}
