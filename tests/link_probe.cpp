// MuseNX2 — SPDX-License-Identifier: MIT
// The real link and the real pairing, driven by tests/interop.py: servers and phone are the test's, on this machine.
#include <SDL2/SDL.h>
#include <cmath>
#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include "core/log.h"
#include "model/stage.h"
#include "muse/commands.h"
#include "muse/pairing.h"
#include "muse/session.h"
#include "muse/voice_client.h"
#include "muse/wifi_transport.h"
#include "platform/platform.h"
#include "core/zip.h"
#include "ui/app_ids.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <deque>

#include "muse/native_radio.h"
#include "ui/app.h"
#include "ui/live_scene.h"
#include "ui/room_view.h"
#include "ui/world_view.h"
using namespace mnx;
static void say(const std::string& s) { std::printf("%s\n", s.c_str()); std::fflush(stdout); }
// A made-up GATT stack, as btdrv.h describes it: the number in the registration is junk, the server is the third, and what
// "broken" does is what libounce fears: it takes the calls and never answers. A phone comes over a socket.
struct FakeGatt final : muse::GattPort {
    static int port; static std::string undone; std::string how; int listener = -1, phone = -1; std::deque<Event> events; std::vector<uint8_t> in; std::string name; bool on = false;
    explicit FakeGatt(const std::string& h) : how(h) { listener = ::socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); ::bind(listener, reinterpret_cast<sockaddr*>(&a), sizeof a); ::listen(listener, 1); socklen_t n = sizeof a; ::getsockname(listener, reinterpret_cast<sockaddr*>(&a), &n); port = ntohs(a.sin_port); ::fcntl(listener, F_SETFL, O_NONBLOCK); }
    ~FakeGatt() override { ::close(listener); if (phone >= 0) ::close(phone); }
    uint32_t open() override { return how == "closed" ? 0x1015 : 0; } void close() override { undone += "closed "; } uint32_t rename(const std::string& n) override { name = n; return 0; }
    uint32_t registerServer() override { events.push_back({Event::Kind::Registered, 0, 0xcd, 0, 0, Attribute::Service, {}}); return 0; } uint32_t unregisterServer(uint8_t s) override { undone += "server" + std::to_string(s) + " "; return 0; }
    uint32_t add(uint8_t s, Attribute w) override { if (how != "broken" && s == 3 && !(how == "half" && w == Attribute::Tx)) events.push_back({Event::Kind::Added, 0, 3, 0, uint16_t(40 + int(w) * 2), w, {}}); return 0; }
    uint32_t enable(uint8_t) override { return 0; } uint32_t announce(bool o) override { on = o; undone += o ? "" : "silent "; return 0; } uint32_t disconnect(uint8_t) override { return 0; }
    void put(char t, const uint8_t* d, size_t n) { std::vector<uint8_t> m{uint8_t(t), uint8_t(n), uint8_t(n >> 8)}; m.insert(m.end(), d, d + n); if (phone >= 0) (void)!::send(phone, m.data(), m.size(), MSG_NOSIGNAL); }
    uint32_t notify(uint8_t s, const uint8_t* d, size_t n) override { if (s != 3 || n > 20) return 1; put('N', d, n); return 0; }
    bool next(Event& e) override {
        if (on && phone < 0 && (phone = ::accept(listener, nullptr, nullptr)) >= 0) { ::fcntl(phone, F_SETFL, O_NONBLOCK); put('A', reinterpret_cast<const uint8_t*>(name.data()), name.size()); }
        uint8_t b[2048]; ssize_t n; while (phone >= 0 && (n = ::recv(phone, b, sizeof b, 0)) > 0) in.insert(in.end(), b, b + n);
        while (in.size() >= 3 && in.size() >= 3u + in[1] + in[2] * 256u) { const size_t z = in[1] + in[2] * 256u; const std::vector<uint8_t> d(in.begin() + 3, in.begin() + 3 + long(z)); if (in[0] == 'C') events.push_back({Event::Kind::Connected, 0, 3, 9, 0, Attribute::Service, {}}); if (in[0] == 'W') events.push_back({Event::Kind::Written, 0, 3, 9, 42, Attribute::Rx, muse::Bytes(d.begin(), d.end())}); in.erase(in.begin(), in.begin() + 3 + long(z)); }
        if (events.empty()) return false; e = events.front(); events.pop_front(); return true;
    }
};
int FakeGatt::port = 0; std::string FakeGatt::undone;

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "", ca = argc > 2 ? argv[2] : "";
    const int port = argc > 3 ? std::atoi(argv[3]) : 0; const double seconds = argc > 4 ? std::atof(argv[4]) : 6;
    if (mode == "chat") {  // the SDK's own examples of a chat: "new", events, "end", and the texts that are left
        std::unique_ptr<muse::Chat> c;
        for (std::string l; std::getline(std::cin, l);) {
            if (l == "new") { c = std::make_unique<muse::Chat>(); c->followed(200); }
            else if (l == "end") { Json j(cJSON_CreateArray()); for (const auto& m : c->current().messages) cJSON_AddItemToArray(j.get(), cJSON_CreateString(m.done ? m.text.c_str() : ("NOT DONE " + m.text).c_str())); say(text(j.get())); }
            else c->event(l);
        }
        return 0;
    }
    if (mode == "voice") {  // tests/voice_diff.py: one line in, what the protocol does with it out
        std::unique_ptr<muse::VoiceProtocol> v; bool dead = false;
        for (std::string l; std::getline(std::cin, l);) {
            if (l.rfind("new ", 0) == 0) { v = std::make_unique<muse::VoiceProtocol>(l.substr(4), "d"); dead = false; continue; }
            if (l == "end") { say("end"); continue; }
            if (dead) continue;
            std::vector<muse::VoiceEvent> e; std::string error, cancel; bool ok = true;
            if (l == "!") cancel = v->interrupt(e);
            else { l += "\n"; const size_t cut = l.size() / 3; const auto* p = reinterpret_cast<const uint8_t*>(l.data()); ok = v->feed(p, cut, e, error) && v->feed(p + cut, l.size() - cut, e, error); }
            if (!ok) { say("[\"error\"]"); dead = true; continue; }
            Json out(cJSON_CreateArray());
            auto add = [&](const char* k, const std::string* a = nullptr, const std::string* b = nullptr) { cJSON* x = cJSON_CreateArray(); cJSON_AddItemToArray(x, cJSON_CreateString(k)); for (auto* s : {a, b}) if (s) cJSON_AddItemToArray(x, cJSON_CreateString(s->c_str())); cJSON_AddItemToArray(out.get(), x); return x; };
            using K = muse::VoiceEvent::Kind;
            for (auto& x : e) switch (x.kind) {
                case K::Audio: cJSON_AddItemToArray(add("audio", &x.id), cJSON_CreateNumber(double(x.pcm.size()))); break;
                case K::Flush: add("flush"); break;
                case K::Started: add("started", &x.id, &x.text); break;
                case K::Done: add("done", &x.id, &x.text); break;
                case K::Words: add("words", &x.id, &x.text); break;
                case K::AllWords: add("all", &x.id, &x.text); break;
                case K::Working: cJSON_AddItemToArray(add("working"), cJSON_CreateBool(x.on)); break;
                case K::Suppressed: add("suppressed"); break;
                case K::Stop: cJSON_AddItemToArray(out.get(), cJSON_CreateString("stop")); dead = true; break;
                default: break;
            }
            if (!cancel.empty()) { Json c = parseJson(cancel); const std::string id = str(c.get(), "response_id"); add("cancel", &id); }
            if (!dead) { cJSON* x = add("state"); for (bool b : {v->ready(), v->held(), v->working()}) cJSON_AddItemToArray(x, cJSON_CreateBool(b)); cJSON_AddItemToArray(x, cJSON_CreateNumber(double(v->openTurns()))); }
            say(text(out.get()));
        }
        return 0;
    }
    platform::init(); SystemClock clock; net::Trust trust;
    if (!net::Trust::load(ca, trust)) return say("no ca"), 2;
    if (mode == "weather") {  // the client of the weather against the mock
        for (const char* h : {"api.open-meteo.com", "geocoding-api.open-meteo.com"}) trust.routes[h] = {"127.0.0.1", port};
        net::Weather w(trust); net::Weather::Place p; bool ok = false; auto wait = [&] { for (int i = 0; i < 1000 && !w.found(p, ok); i++) SDL_Delay(5); };
        w.find("Nowhere at all", "es"); wait(); say("none " + std::to_string(ok)); w.find("Madrid", "es"); wait(); say("place " + std::to_string(ok) + " " + p.name);
        for (int i = 0; i < 1000 && !w.has(); i++) w.update(true, p, i * .005), SDL_Delay(5); for (int i = 0; i < 50; i++) w.update(true, p, 10 + i), SDL_Delay(2);
        const auto s = w.sky(); char t[60]; std::snprintf(t, sizeof t, "sky %s %s %.1f", s.kind == rooms::Sky::Kind::Snow ? "snow" : "?", s.real ? "real" : "made up", double(s.degrees)); say(t); return 0;
    }
    if (mode == "tls") {  // argv[5]: the name to check
        net::TlsStream t; std::string e; trust.routes[argv[5]] = {"127.0.0.1", port};
        say(t.open(argv[5], 443, trust, 5, nullptr, e) ? "ok " + t.info().version + " " + t.info().cipher : "refused " + e); return 0;
    }
    for (const char* h : {"api.muse.ai", "hatch.metaaivm.com"}) trust.routes[h] = {"127.0.0.1", port};
    muse::Vault vault(platform::dataPath("probe-vault.bin"));
    if (mode == "stuck") {  // a way out that does not end: the program has to end all the same, and say where
        Guard g; g.begin(platform::dataPath(""), platform::dataPath("musenx2.log"), "t"); logOpen(platform::dataPath("musenx2.log").c_str()); g.steady(); Closing c(g, 1); c.begin(); c.step("a thing that never ends"); for (;;) SDL_Delay(100);
    }
    if (mode == "model") {  // a glTF in each of its clips: model CA PORT SECONDS FILE OUT.bmp gpu|processor
        SDL_Init(SDL_INIT_VIDEO); const bool gpu = argc > 7 && std::string(argv[7]) == "gpu"; if (gpu) SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
        SDL_Window* win = gpu ? SDL_CreateWindow("m", 0, 0, 1280, 720, SDL_WINDOW_OPENGL) : nullptr; SDL_Surface* t = gpu ? nullptr : SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = gpu ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED) : SDL_CreateSoftwareRenderer(t);
        model::Model m; std::string e; if (!r || !model::loadGlb(argv[5], m, e)) { say("no " + e + SDL_GetError()); return 1; }
        auto stage = model::Stage::make(r, gpu); say("stage " + std::string(stage->name())); say(std::to_string(m.triangles) + " triangles, " + std::to_string(m.clips.size()) + " clips"); double ms = 0; int n = 0;
        model::Eye eye; eye.to = {0, .92f, 0}, eye.at = {.35f, 1.35f, 6}, eye.height = 2.35f; SDL_SetRenderDrawColor(r, 52, 60, 84, 255); SDL_RenderClear(r);
        for (int warm = 0; warm < 2; warm++) for (size_t i = 0; i < std::min<size_t>(12, m.clips.size()); i++) { model::Pose p(m); p.play(int(i), m.clips[i].seconds * .35, 1, true); const std::string& c = m.clips[i].name; if (c == "speaking") p.shape("open", 1); if (c == "happy") p.shape("happy", 1), p.shape("smile", 1); if (c == "sleeping") p.shape("blink", 1), p.shape("round", .5f); if (c == "surprised") p.shape("wide", 1), p.shape("round", 1); if (c == "sad") p.shape("sad", 1), p.shape("mouth-sad", 1); if (c == "wave") p.shape("smile", 1); p.settle();
            SDL_Texture* x = stage->draw(r, m, p, {}, eye, 640, 720); if (warm) ms += stage->ms(), n++; SDL_SetTextureBlendMode(x, SDL_BLENDMODE_BLEND); const SDL_Rect to{int(i % 4) * 320, int(i / 4) * 240, 213 + 60, 240}; if (warm) SDL_RenderCopy(r, x, nullptr, &to); }
        if (argc > 8) {  // and alone, with its transparency, for the gallery: 640x720 RGBA
            model::Pose p(m); p.play(m.clip("idle"), 1, 1, true); p.shape("smile", .8f); p.settle(); SDL_Texture* x = stage->draw(r, m, p, {}, eye, 1280, 1440); std::vector<uint8_t> px(1280 * 1440 * 4); SDL_SetRenderTarget(r, x); SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_RGBA32, px.data(), 1280 * 4); SDL_SetRenderTarget(r, nullptr); if (FILE* f = std::fopen(argv[8], "wb")) std::fwrite(px.data(), 1, px.size(), f), std::fclose(f);
        }
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch); SDL_SaveBMP(s, argv[6]); say("ms " + std::to_string(ms / n)); stage.reset(); SDL_Quit(); return 0;
    }
    if (mode == "look") {  // the application drawn by OpenGL ES, as on the console: look CA PORT SECONDS AVATAR ROOM FOLDER [HOUR]
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2"); SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear"); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); SDL_Window* win = SDL_CreateWindow("m", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL); SDL_Renderer* r = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED); SDL_RendererInfo info; SDL_GetRendererInfo(r, &info); say(std::string("renderer ") + info.name);
        { Config c; c.setupDone = true; c.intro = false; c.avatar = argv[5]; c.lastRoom = argv[6]; c.demo = true; c.save(platform::dataPath("config.ini")); ui::App a(r, clock, nullptr, nullptr); if (argc > 8) a.setHour(std::atof(argv[8])); auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); };
          auto shot = [&](double s, const char* n) { int f = 0; const double b = clock.now(); for (const double e = b + s; clock.now() < e; f++) a.frame({}); SDL_Surface* o = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 24, SDL_PIXELFORMAT_RGB24); a.frame({}); SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_RGB24, o->pixels, o->pitch); SDL_SaveBMP(o, (std::string(argv[7]) + "/" + n).c_str()); SDL_FreeSurface(o); say(std::string(n) + " " + std::to_string(double(f) / (clock.now() - b)) + " fps"); };
          using B = ui::Button; shot(3, "look-home.bmp"); press(B::A); shot(seconds, "look-full.bmp"); { ui::Input d; d.touches = {{ui::Touch::Kind::Down, 20, 300}}; a.frame(d); } shot(3, "look-left.bmp"); { ui::Input d; d.touches = {{ui::Touch::Kind::Move, 1250, 300}}; a.frame(d); } shot(.1, "x.bmp"); { ui::Input d; d.touches = {{ui::Touch::Kind::Up, 1250, 300}}; a.frame(d); } press(B::X); shot(5, "look-talk.bmp"); press(B::X); press(B::Plus); shot(3, "look-companion.bmp"); { ui::Input d; d.touches = {{ui::Touch::Kind::Down, 200, 500}, {ui::Touch::Kind::Up, 200, 500}}; a.frame(d); } shot(.3, "look-quick.bmp"); }
        SDL_Quit(); return 0;
    }
    if (mode == "bench") {  // the test of the pace, on this machine: bench CA PORT SECONDS
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2"); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); SDL_Window* win = SDL_CreateWindow("m", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL); SDL_Renderer* r = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
        { Config c; c.setupDone = true; c.intro = false; c.save(platform::dataPath("config.ini")); ui::App a(r, clock, nullptr, nullptr); for (const double e = clock.now() + 1; clock.now() < e;) a.frame({}); a.bench(); for (const double e = clock.now() + 120; a.benching() && clock.now() < e;) a.frame({}); say(a.benching() ? "cut" : "done"); }
        SDL_Quit(); return 0;
    }
    if (mode == "writing") {  // the application writing to the mock: writing CA PORT SECONDS
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(t);
        { Config c; c.setupDone = true; c.intro = false; c.language = Language::English; c.avatar = "candela-plush"; c.lastRoom = "0b-glasshouse"; c.save(platform::dataPath("config.ini")); muse::Vault v(platform::dataPath("vault.bin")); muse::Secrets s; s.access = "ACCESS-1"; s.refresh = "REFRESH-1"; s.savedAt = double(time(nullptr)); v.erase(); v.put(s); }
        auto run = [&](bool again) { ui::App a(r, clock, nullptr, nullptr, true); net::Trust& tr = a.trust(); net::Trust::load(ca, tr); tr.routes = trust.routes; using St = muse::Chat::State;
            auto until = [&](double s, auto done) { const double e = clock.now() + s; while (clock.now() < e && !done()) a.frame({}); return done(); };
            auto all = [&] { return a.chat().current().messages; }; auto last = [&] { const auto m = all(); return m.empty() ? std::string() : m.back().text; }; auto shot = [&](const char* n) { SDL_SaveBMP(t, platform::dataPath(n).c_str()); };
            auto tell = [&](const char* what, bool good, bool words = false) { say(std::string(what) + (good ? " 1" : " 0") + (words ? " " + last() : "")); }; auto rest = [&](double s) { until(s, [] { return false; }); };
            if (again) { say("kept " + std::to_string(a.chat().talks().size()) + " " + last()); a.vault().erase(); rest(.6); tell("dropped", all().empty() && !isFile(platform::dataPath("chat.bin"))); return; }
            tell("open", until(8, [&] { return a.session().state() == muse::SessionState::Open; })); tell("history", until(5, [&] { return all().size() >= 2; }), true); a.openChat(true); rest(1.5);
            a.sendChat("What is the weather like on Mars?"); tell("sending", all().back().state == St::Sending); tell("thinks", until(5, [&] { return a.avatar().state() == avatar::State::Thinking; })); rest(.5); shot("chat-thinking.bmp");
            tell("answer", until(8, [&] { const auto m = all(); return m.size() >= 4 && !m.back().mine && m.back().done; }), true); say("count " + std::to_string(all().size())); rest(1.2); shot("chat.bmp"); tell("rests", until(3, [&] { return a.avatar().state() == avatar::State::Idle; }));
            a.sendChat("refuse this"); tell("refused", until(5, [&] { return all().back().state == St::Failed; })); rest(.5); a.sendChat("cut the link"); tell("lost", until(6, [&] { return all().back().state == St::Failed; })); tell("back", until(12, [&] { return a.chat().following(); }));
            a.chat().start(); rest(.3); a.sendChat("a side of it"); tell("side", until(8, [&] { const auto m = all(); return m.size() >= 2 && m.back().done && !m.back().mine; }), true); say("thread " + a.chat().currentId());
            a.chat().heard("Said aloud, once.", a.chat().currentId()); a.chat().heard("said aloud, once", a.chat().currentId()); say("aloud " + std::to_string(all().size())); { ui::Input i; i.pressed.push_back(ui::Button::L); a.frame(i); } rest(.6); shot("chat-list.bmp"); };
        run(false); run(true); SDL_Quit(); return 0;
    }
    if (mode == "acts") {  // the movements of a model, drawn by the engine: acts CA MODEL.glb OUT.bmp FRAMES NAME...
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2"); SDL_Init(SDL_INIT_VIDEO); SDL_Window* win = SDL_CreateWindow("m", 0, 0, 640, 360, SDL_WINDOW_OPENGL); SDL_Renderer* r = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
        model::Model m; std::string e; if (!model::loadGlb(argv[3], m, e)) return say(e), 1; const auto motions = model::Motions::load(platform::assetPath("animations/library.vrma"), platform::dataPath("animations")); const Uint64 t0 = SDL_GetPerformanceCounter(); auto actor = model::Actor::make(m, {}, motions.get(), e);
        const model::Humanoid h = model::humanoidOf(m); std::printf("%d bones by %s; missing: %s; leg %.3f seat %.3f trunk %.3f thigh %.3f head %.3f kind %s\n", h.found, h.from.c_str(), h.missing.c_str(), double(h.leg), double(h.seat), double(h.trunk), double(h.thigh), double(h.headRadius), m.kind.c_str()); if (!actor) return say(e), 1;
        std::printf("made in %.0f ms, %.0f KB, %d movements\n", double(SDL_GetPerformanceCounter() - t0) * 1000 / double(SDL_GetPerformanceFrequency()), double(actor->animator().bytes()) / 1024, int(actor->animator().moves().size()));
        const int frames = std::atoi(argv[5]), size = std::getenv("MUSENX2_CLEAR") ? 640 : 240; std::vector<std::string> names; for (int i = 6; i < argc; i++) names.push_back(argv[i]); auto stage = model::Stage::make(r); model::Pose p(m); SDL_Surface* sheet = SDL_CreateRGBSurfaceWithFormat(0, frames * size, int(names.size()) * size, 32, SDL_PIXELFORMAT_ARGB8888); SDL_FillRect(sheet, nullptr, std::getenv("MUSENX2_CLEAR") ? 0 : 0xff20283a);
        for (size_t n = 0; n < names.size(); n++) { const int c = actor->animator().find(names[n]); if (c < 0) { say("no " + names[n]); continue; } for (int f = 0; f < frames; f++) { const auto& mv = actor->animator().moves()[size_t(c)]; model::Actor::Show s; s.first = c, s.at = double(mv.seconds) * f / (mv.loop ? frames : frames - 1), s.fixes = false; actor->show(s); actor->update(.03f, {}, p); model::Eye eye; const float tall = m.high.y - m.low.y; eye.to = {(m.low.x + m.high.x) / 2, m.low.y + tall * .5f, 0}; eye.height = tall * 1.35f; const float yaw = .6f; eye.at = eye.to + h.front * model::Vec3{std::sin(yaw), .12f, std::cos(yaw)} * (tall * 3.2f);
            if (SDL_Texture* t = stage->draw(r, m, p, model::Light(), eye, size, size)) { SDL_SetRenderTarget(r, t); SDL_Surface* one = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888); SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_ARGB8888, one->pixels, one->pitch); SDL_SetRenderTarget(r, nullptr); SDL_SetSurfaceBlendMode(one, SDL_BLENDMODE_BLEND); SDL_Rect to{f * size, int(n) * size, size, size}; SDL_BlitSurface(one, nullptr, sheet, &to); SDL_FreeSurface(one); } } }
        SDL_SaveBMP(sheet, argv[4]); return 0;
    }
    if (mode == "portraits") {  // the small pictures of the 3D library, and the still ones of the 3D rooms: portraits CA PORT SECONDS FOLDER
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2"); SDL_Init(SDL_INIT_VIDEO); SDL_Window* win = SDL_CreateWindow("m", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL); SDL_Renderer* r = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED); const std::string out = argv[5];
        auto keep = [&](SDL_Texture* t, int w, int h, const std::string& name) { SDL_SetRenderTarget(r, t); SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888); SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch); SDL_SaveBMP(s, (out + "/" + name + ".bmp").c_str()); SDL_FreeSurface(s); SDL_SetRenderTarget(r, nullptr); };
        { for (const char* folder : {"things3d", "wear"}) for (const auto& k : world::loadLibrary(platform::assetPath(folder), "/none")) { model::Model m; std::string e; if (k.file.empty() || !model::loadGlb(k.file, m, e)) continue; auto stage = model::Stage::make(r); /* a stage lives with its model */ model::Pose p(m); p.settle(); model::Eye eye; const model::Vec3 size = m.high - m.low; const float most = std::max({size.x, size.y, size.z}); eye.to = (m.low + m.high) * .5f; eye.height = most * 1.22f; eye.at = eye.to + model::Vec3{most * 1.1f, most * .85f, most * 3}; if (SDL_Texture* t = stage->draw(r, m, p, model::Light(), eye, 256, 256)) keep(t, 256, 256, std::string(folder) + "-" + k.id); } }
        for (const std::string& id : listFolder(platform::assetPath("rooms"), true)) { const std::string f = platform::assetPath("rooms/" + id); if (!isFile(f + "/world.json")) continue; for (const double h : {13., 22.5}) { ui::Canvas c(r); ui::WorldView v(f, ""); v.setBody(0); while (!v.ready()) SDL_Delay(5); for (int i = 0; i < 40; i++) v.update(i * .05, h); SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 1280, 720); c.begin(); c.into(t, 1); v.draw(c, {0, 0, 1280, 720}, 0, 1, 1); c.back(); keep(t, 1280, 720, id + (h < 18 ? "@day" : "@night")); SDL_DestroyTexture(t); say(id + " " + std::to_string(v.ms())); } }
        SDL_Quit(); return 0;
    }
    if (mode == "tour") {  // the pictures of the documents, drawn by OpenGL ES with a clock that waits for each picture: tour CA PORT FOLDER WHICH [film]
        struct Steps final : Clock { double t = 1; double now() const override { return t; } } steps;
        const std::string out = argv[4], which = argc > 5 ? argv[5] : "all"; const bool film = argc > 6; int filmed = 0; bool filming = false;
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2"); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); const int W = film ? 960 : 1920, H = film ? 540 : 1080; SDL_Window* win = SDL_CreateWindow("m", 0, 0, W, H, SDL_WINDOW_OPENGL); SDL_Renderer* r = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
        { Config c; c.setupDone = true; c.intro = which == "intro"; c.language = Language::English; c.avatar = "candela-3d"; c.lastRoom = "0c-aurora-loft-3d"; c.demo = true; c.save(platform::dataPath("config.ini")); }
        { ui::App a(r, steps, nullptr, nullptr); using B = ui::Button;
          auto save = [&](const std::string& n) { SDL_Surface* o = SDL_CreateRGBSurfaceWithFormat(0, W, H, 24, SDL_PIXELFORMAT_RGB24); SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_RGB24, o->pixels, o->pitch); SDL_SaveBMP(o, (out + "/" + n + ".bmp").c_str()); SDL_FreeSurface(o); };
          auto run = [&](double s) { for (const double e = steps.t + s; steps.t < e;) { steps.t += 1. / 15; a.frame({}); if (filming) { char n[20]; std::snprintf(n, sizeof n, "f%04d", filmed++); save(n); } else SDL_Delay(3); } }; auto press = [&](B b, int n = 1) { while (n-- > 0) { ui::Input i; i.pressed.push_back(b); a.frame(i); } }; auto shot = [&](const char* n) { a.frame({}); save(n); say(n); };
          auto room = [&](const char* id) { a.commands().invoke(std::string("{\"id\":\"1\",\"command\":\"rooms.show\",\"params\":{\"room\":\"") + id + "\"}}"); }; auto wait = [&] { for (int i = 0; i < 400; i++) { SDL_Delay(5); if (ui::RoomView* v = a.view(a.selected()); v && (!v->world() || v->world()->ready())) break; } run(.4); };
          auto life = [&] { return &a.view(a.selected())->world()->life(); }; a.setSleepAfter(1e6);
          if (which == "intro") { run(1.1); shot("intro-1"); run(.9); shot("intro-2"); run(1.0); shot("intro-3"); }
          else if (which == "life") { a.setHour(16.5); wait(); press(B::A); run(2); filming = film; life()->ask("sofa", world::Life::By::Owner, 60); run(film ? 9 : 10); shot("life-sofa"); if (film) { life()->go(1.1f, -.2f, world::Life::By::Owner); run(6); } else { life()->ask("window", world::Life::By::Owner, 60); run(8); shot("life-window"); a.setHour(22); life()->ask("records", world::Life::By::Owner, 60); run(10); shot("life-records"); } }
          else if (which == "alive") {  // walks, sits, reads, dances, waves and speaks, one after the other
              a.setHour(16.5); wait(); press(B::A); run(2); filming = film; life()->ask("sofa", world::Life::By::Owner, 60); run(8.5); if (!film) shot("alive-sofa"); life()->ask("books", world::Life::By::Owner, 60); run(8.5); if (!film) shot("alive-read"); life()->ask("middle", world::Life::By::Owner, 60); run(7); if (!film) shot("alive-dance"); }
          else if (which == "motion") {
              a.setHour(15); wait(); press(B::R, 2); run(.6); a.press(605); SDL_Delay(600); run(1.2); auto pick = [&](const char* name) { for (int i = 0; i < 60 && a.motionName() != name; i++) a.press(5010 + 2); run(.1); }; pick("walk"); if (!film) { run(.4); shot("motion-walk"); a.press(5001); run(.4); shot("motion-bones"); a.press(5002); run(.6); shot("motion-diagnosis"); a.press(5000); pick("sit_down"); run(.8); shot("motion-sit"); }
              else { filming = true; run(2.6); pick("speaking"); run(2.8); pick("sit_down"); run(1.3); pick("stand_up"); run(1); pick("wave"); run(2.5); pick("dance"); run(2); } }
          else if (which == "read") { a.setHour(16.5); wait(); press(B::A); run(1.5); life()->ask("books", world::Life::By::Owner, 60); run(5.5); filming = film; run(6); if (!film) shot("alive-reads"); }
          else if (which == "talk") { a.setHour(17); wait(); press(B::A); run(2); life()->go(-1.7f, .9f, world::Life::By::Owner); run(6); filming = film; press(B::X); run(film ? 10 : 6); if (!film) shot("talk-room"); }
          else if (which == "guest") {  // somebody else's model, from the card, with a skeleton of its own
              ::mkdir(platform::dataPath("import").c_str(), 0755); copyFile("/tmp/musenx2-guest.glb", platform::dataPath("import/Guest.glb")); a.setHour(16.5); wait(); press(B::R, 2); run(.6); a.press(ui::kImport); SDL_Delay(4000); run(1.5); for (int i = 0; i < 14 && a.characterOf(a.selected()) != "Guest"; i++) press(B::Right), press(B::A), run(.2); SDL_Delay(1500); run(1); a.press(605); run(1); for (int i = 0; i < 160 && a.motionName() != "walk"; i++) a.press(5010 + 2); run(.6); shot("guest-studio"); a.press(604); a.press(600); press(B::B); run(1); press(B::A); run(3); filming = film; life()->ask("sofa", world::Life::By::Owner, 60); run(film ? 10 : 12); if (!film) shot("guest-room"); }
          else if (which == "bed") { room("0e-moonlight-bedroom-3d"); a.setHour(22.3); wait(); press(B::A); run(2); filming = film; life()->ask("bed", world::Life::By::Owner, 60); run(8.5); if (!film) shot("bed-lies"); life()->go(.9f, .5f, world::Life::By::Owner); run(8); if (!film) shot("bed-up"); }
          else if (which == "work") { room("0d-rainy-studio-3d"); a.setHour(20); wait(); press(B::A); run(2); filming = film; life()->ask("desk", world::Life::By::Owner, 60); run(9); if (!film) shot("work-desk"); }
          else if (which == "day") { a.setHour(9.5); wait(); press(B::A); run(5); filming = film; for (double h = 9.5; h < 23.5; h += film ? .2 : 3.4) { a.setHour(h); run(film ? .07 : 1); if (!film) shot(("day-" + std::to_string(int(h))).c_str()); } }
          else if (which == "creator") { a.setHour(17); wait(); a.startCreator(a.selected()); run(1.5); a.press(3910); run(1); shot("creator-shelf"); const auto& k = ui::WorldView::kinds(); auto add = [&](const char* id, float x, float z, float turn, float y = 0) { for (size_t i = 0; i < k.size(); i++) if (k[i].id == id) a.press(3500 + int(i)); auto& t = a.view(a.selected())->world()->world().things.back(); if (y > 0) t.at.y = y; t.at.x = x, t.at.z = z, t.turn[0] = turn; a.view(a.selected())->world()->changed(); if (film) run(.9); }; filming = film; add("lantern", -2.3f, .9f, 0); add("globe", -1.45f, -.52f, 0, .37f); add("aquarium", 1.4f, -1.95f, 0, .02f); add("monstera", 2.55f, .9f, 0); add("pouf", .2f, .1f, 20); SDL_Delay(200); if (film) { auto& t = a.view(a.selected())->world()->world().things.back(); for (int i = 0; i < 24; i++) t.at.x -= .05f, t.at.z -= i < 12 ? .02f : 0, t.turn[0] += 6, a.view(a.selected())->world()->changed(), run(.06); press(B::Right, 3); run(.6); a.setHour(21.5); run(1); filming = false; } run(1); shot("creator"); { ui::Input i; i.touches = {{ui::Touch::Kind::Down, 0, 0}}; } press(B::Plus); run(.5); shot("creator-light"); }
          else if (which == "import") {  // a model of the library, brought in from the card as anybody's would be
              a.setHour(15); wait(); ::mkdir(platform::dataPath("import").c_str(), 0755); copyFile(platform::assetPath("things3d/globe.glb"), platform::dataPath("import/Globe.glb")); press(B::R, 2); run(.6); a.press(ui::kImport); SDL_Delay(3000); run(1.5); for (int i = 0; i < 12 && a.characterOf(a.selected()) != "Globe"; i++) press(B::Right), press(B::A), run(.2); SDL_Delay(800); run(1); shot("import"); a.press(604); SDL_Delay(600); run(1.5); shot("import-studio"); }
          else if (which == "studio") { a.setHour(15); wait(); press(B::R, 2); run(.8); shot("avatars"); a.press(604); SDL_Delay(400); run(1); shot("studio"); for (int t = 0; t < 1; t++) { a.press(3704); run(.4); for (int i = 0; i < 8; i++) press(B::Down); } a.press(3710); run(.2); SDL_Delay(600); run(1); a.press(3710 + 3 * 12); run(.2); SDL_Delay(600); run(1); shot("studio-clothes"); a.press(3703); run(.5); press(B::Down); press(B::Right, 4); SDL_Delay(600); run(1); shot("studio-colours"); a.press(3701); run(.4); a.press(3710 + 27); run(2); shot("studio-movements"); }
          else if (which == "desk") { room("0e-moonlight-bedroom-3d"); a.setHour(22.3); run(.3); wait(); press(B::Plus); run(4); a.agenda().notes.push_back({"Water the plants", double(time(nullptr)) + 7200, false, false}); a.agenda().notes.push_back({"Return the library book", double(time(nullptr)) + 90000, false, false}); a.agenda().timers.push_back({754, 1500, true, "Tea"}); run(1); life()->home(); run(1.5); shot("companion"); life()->home(); a.openDesk(true); run(2); shot("desk"); a.press(3203); a.press(3346); run(2); shot("desk-focus"); a.openDesk(false); a.press(3346); a.agenda().timers.clear(); room("0d-rainy-studio-3d"); }
          else if (which == "rooms") { for (const auto& [id, h] : std::vector<std::pair<const char*, double>>{{"0c-aurora-loft-3d", 11}, {"0c-aurora-loft-3d", 21.5}, {"0d-rainy-studio-3d", 22}, {"0e-moonlight-bedroom-3d", 23}}) { room(id); a.setHour(h); run(.5); wait(); if (std::string(id)[1] == 'c' && h < 12) { shot("home-3d"); } if (!a.fullScreen()) press(B::A); run(5); shot((std::string(id) + (h < 12 ? "-day" : "")).c_str()); } }
        }
        SDL_Quit(); return 0;
    }
    if (mode == "leave") {  // the way out in the middle of something: leave CA PORT SECONDS call|link|video. How long it takes, and that nothing stays
        struct Mic final : audio::CaptureDevice { Open open(std::string&) override { return Open::Ok; } void close() override { closed++; } int rate() const override { return 48000; } int channels() const override { return 1; } std::string name() const override { return "mock"; } bool read(std::vector<int16_t>& o) override { o.assign(480, 40); return true; } int closed = 0; };
        const std::string what = argv[5]; SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(t); double began = 0;
        { muse::Vault v(platform::dataPath("vault.bin")); muse::Secrets q; q.access = "ACCESS-1", q.refresh = "REFRESH-1", q.savedAt = double(time(nullptr)); v.erase(); v.put(q); Config c; c.setupDone = true; c.intro = false; c.save(platform::dataPath("config.ini")); }
        { ui::App a(r, clock, nullptr, std::make_unique<Mic>(), true); net::Trust::load(ca, a.trust()); a.trust().routes = trust.routes; auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); }; auto run = [&](double s) { for (const double e = clock.now() + s; clock.now() < e;) a.frame({}); };
          run(1); press(ui::Button::A); run(.6); if (what == "call") press(ui::Button::X); run(seconds); say("was " + std::string(muse::Session::name(a.session().state())) + (a.talking() ? " talking" : "") + (a.voice().info().waking ? " waking" : "")); began = clock.now(); }
        say("left " + std::to_string(int((clock.now() - began) * 1000))); int threads = 0;
#ifdef __linux__
        if (FILE* f = std::fopen("/proc/self/status", "r")) { char l[200]; while (std::fgets(l, sizeof l, f)) std::sscanf(l, "Threads: %d", &threads); std::fclose(f); }
#endif
        SDL_Quit(); say("threads " + std::to_string(threads)); return 0;
    }
    if (mode == "asleep") {  // the application with a Muse that is suspended: what its owner sees. asleep CA PORT SECONDS
        muse::Vault vault(platform::dataPath("vault.bin")); muse::Secrets q; q.access = "ACCESS-1", q.refresh = "REFRESH-1", q.savedAt = double(time(nullptr)); vault.put(q);
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(t);
        { Config c; c.setupDone = true; c.intro = false; c.save(platform::dataPath("config.ini")); ui::App a(r, clock, nullptr, nullptr, true); net::Trust::load(ca, a.trust()); a.trust().routes = trust.routes; auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); }; auto shot = [&](double s, const char* n) { for (const double e = clock.now() + s; clock.now() < e;) a.frame({}); SDL_SaveBMP(t, platform::dataPath(n).c_str()); };
          using B = ui::Button; for (int i = 0; i < 3; i++) press(B::R); shot(3.5, "link-asleep.bmp"); shot(seconds, "link-awake.bmp"); say(std::string("session ") + muse::Session::name(a.session().state())); }
        SDL_Quit(); return 0;
    }
    if (mode == "bust") {  // the character of the folder in argv 4, while it speaks: MUSENX2_DATA has it in avatars/snowy
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(t);
        { Config c; c.setupDone = true; c.intro = false; c.avatar = "snowy"; c.lastRoom = "0b-glasshouse"; c.save(platform::dataPath("config.ini")); ui::App a(r, clock, nullptr, nullptr); auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); }; auto shot = [&](double s, const char* n) { for (const double e = clock.now() + s; clock.now() < e;) a.frame({}); SDL_SaveBMP(t, platform::dataPath(n).c_str()); };
          using B = ui::Button; shot(2.5, "bust-home.bmp"); press(B::R); press(B::R); for (int i = 0; i < 3; i++) press(B::Y); for (int i = 0; i < 6; i++) press(B::Down); press(B::A); shot(1, "bust-put.bmp"); ui::Input d; const float x = float(std::atof(argv[4])), y = float(std::atof(argv[5])); d.touches = {{ui::Touch::Kind::Down, x, y}, {ui::Touch::Kind::Up, x, y}}; a.frame(d); shot(.35, "bust-one.bmp"); shot(.9, "bust-two.bmp"); shot(1.1, "bust-three.bmp"); press(B::A); shot(.3, "bust-end.bmp"); }
        SDL_Quit(); return 0;
    }
    if (mode == "shots") {  // the pictures of the README: the program as it comes
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(t);
        { Config c; c.setupDone = true; c.intro = false; c.language = Language::English; c.avatar = "candela-plush"; c.save(platform::dataPath("config.ini")); ui::App a(r, clock, nullptr, nullptr); auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); }; auto shot = [&](double s, const char* n) { for (const double e = clock.now() + s; clock.now() < e;) a.frame({}); SDL_SaveBMP(t, platform::dataPath(n).c_str()); };
          using B = ui::Button; shot(2, "rooms.bmp"); press(B::R); shot(2, "library.bmp"); press(B::X); shot(1, "editor.bmp"); press(B::B); { const int plain = a.catalog().find("b-plain-room"); for (int i = 0; i < 40; i++) press(B::Right); (void)plain; press(B::X); press(B::Plus); press(B::A); shot(.4, "shelf.bmp"); press(B::B);
            struct Put { int kind; float x, y; float grow; }; auto go = [&](float u, float v) { return SDL_FPoint{44 + 784 * u, 142 + 441 * v}; }; int n = 0;
            for (const Put& q : {Put{6, .5f, .86f, 1.3f}, {8, .5f, .13f, .8f}, {3, .27f, .33f, 1.3f}, {7, .78f, .36f, .9f}, {1, .88f, .62f, 2.4f}, {0, .13f, .68f, 1.5f}, {2, .52f, .36f, .8f}}) { press(B::A); press(B::A); const float x = .3f + .1f * float(n++ % 5); for (int k = 0; k < q.kind; k++) press(B::Right); const auto f = go(x, .62f), t2 = go(q.x, q.y); ui::Input d; d.touches = {{ui::Touch::Kind::Down, f.x, f.y}, {ui::Touch::Kind::Move, t2.x, t2.y}}; a.frame(d); d = {}; d.pinch = q.grow; a.frame(d); d = {}; d.touches = {{ui::Touch::Kind::Up, t2.x, t2.y}}; a.frame(d); }
            shot(1, "things.bmp"); press(B::B); } press(B::R); press(B::Right); press(B::A); shot(.9, "avatars.bmp"); press(B::Y); press(B::Y); for (int i = 0; i < 3; i++) press(B::Down); press(B::A); shot(4, "personality.bmp"); press(B::B); press(B::Right); shot(3, "attic.bmp"); press(B::Right); shot(3, "glasshouse.bmp"); for (int i = 0; i < 2; i++) press(B::Left); a.setHour(22.5); a.setSleepAfter(2); shot(1, "x.bmp"); press(B::A); shot(6, "night.bmp"); a.setHour(19.3); a.setSleepAfter(400); for (int i = 0; i < 2; i++) press(B::Y); shot(3, "monitor.bmp"); press(B::Y); a.changeSetting(16, 1); press(B::Plus); shot(5.4, "companion.bmp"); a.changeSetting(16, 1); press(B::B); press(B::B); for (int i = 0; i < 2; i++) press(B::L); press(B::A); shot(16, "diagnosis.bmp"); press(B::B); for (int i = 0; i < 3; i++) press(B::R); press(B::X); shot(.6, "pairing.bmp"); press(B::R); press(B::R); press(B::X); shot(.5, "settings.bmp"); }
        SDL_Quit(); return 0;
    }
    if (mode == "props") {  // a sheet of all the things, by day and in the dark, for whoever draws them
        SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(t);
        { ui::Canvas c(r); const auto& kinds = rooms::propKinds(); for (int dark = 0; dark < 4; dark++) { rooms::Room room; room.scene = "plain"; room.shadows = true; room.light = dark ? "night" : ""; room.weather = dark == 2 ? "sky" : dark == 3 ? "leaves" : ""; for (size_t i = 0; i < kinds.size(); i++) { rooms::Prop p; p.kind = kinds[i]; p.x = .09f + .163f * float(i % 6); p.y = .2f + .3f * float(i / 6); p.size = .2f; room.props.push_back(p); }
              ui::RoomView v(room, clock, {}); rooms::Sky s; s.kind = rooms::Sky::Kind::Rain; s.much = .8f; v.setPlaying(true); for (int k = 0; k < 40; k++) { v.setHour(dark == 1 ? 22 : 12); v.setSky(s); v.update(r); SDL_Delay(16); } c.begin(); v.draw(c, {0, 0, 1280, 720}, 0, 1, 1); v.drawAir(c, v.room(), {0, 0, 1280, 720}, 1, 1); SDL_RenderFlush(r); SDL_SaveBMP(t, platform::dataPath("props" + std::to_string(dark) + ".bmp").c_str()); } }
        SDL_DestroyRenderer(r); SDL_FreeSurface(t); return 0;
    }
    if (mode == "app") {  // the whole application against the mock, with a made-up microphone: a conversation and a scene
        struct Mic final : audio::CaptureDevice {
            const Clock& c; double from = -1, at = 0; bool loud = true; explicit Mic(const Clock& k) : c(k) {}
            Open open(std::string&) override { from = at = c.now(); return Open::Ok; } void close() override {} int rate() const override { return 48000; } int channels() const override { return 1; } std::string name() const override { return "mock"; }
            bool read(std::vector<int16_t>& o) override { const double now = c.now(); for (; at < now; at += 1 / 48000.) o.push_back(int16_t((at - from > .3 && at - from < 1 ? 6000 : 40) * std::sin(at * 2700))); return true; }
        };
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO);
        SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
        { Config c; c.setupDone = true; c.intro = false; c.save(platform::dataPath("config.ini")); muse::Vault v(platform::dataPath("vault.bin")); muse::Secrets s; s.access = "ACCESS-1"; s.refresh = "REFRESH-1"; s.savedAt = double(time(nullptr)); v.erase(); v.put(s); }
        { ui::App a(r, clock, nullptr, std::make_unique<Mic>(clock), true);
          net::Trust& t = a.trust(); net::Trust::load(ca, t); t.routes = trust.routes;
          auto press = [&](ui::Button b) { ui::Input i; i.pressed.push_back(b); a.frame(i); };
          auto until = [&](double s, auto done) { const double e = clock.now() + s; while (clock.now() < e && !done()) a.frame({}); return done(); };
          auto shot = [&](const char* n) { SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 24, SDL_PIXELFORMAT_RGB24); SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_RGB24, s->pixels, s->pitch); SDL_SaveBMP(s, platform::dataPath(n).c_str()); SDL_FreeSurface(s); };
          using S = avatar::State; auto is = [&](S s) { return [&a, s] { return a.avatar().state() == s; }; };
          say(std::string("open ") + (until(8, [&] { return a.session().state() == muse::SessionState::Open; }) ? "1" : "0"));
          say(std::string("scene ") + (until(10, [&] { return a.catalog().find("muse-scene") >= 0; }) ? "1" : "0"));
          until(2, [&] { return a.view(a.selected()) && a.view(a.selected())->visible() && false; });
          say(std::string("muse ") + (until(75, [&] { return a.cast().find("muse") >= 0; }) ? "1" : "0")); a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.show\",\"params\":{\"room\":\"4-valley-study\"}}"); until(1.5, [] { return false; }); say("shows " + a.characterOf(a.selected())); shot("muse-look.bmp"); a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.home\"}"); until(.6, [] { return false; });
          press(ui::Button::R); press(ui::Button::R); press(ui::Button::Y); press(ui::Button::Y); for (int i = 0; i < 3; i++) press(ui::Button::Down); press(ui::Button::A); press(ui::Button::X); until(1.5, [] { return false; }); press(ui::Button::Y); press(ui::Button::Y); press(ui::Button::B); until(.5, [] { return false; });
          { const int had = a.sync().kept(); a.refreshLook(); const bool same = until(25, [&] { return a.sync().kept() >= had + 4 && !a.sync().busy(); }); until(1, [] { return false; }); say(std::string("again-look ") + (same && a.cast().find("muse") >= 0 ? "1 " : "0 ") + std::to_string(a.sync().kept() - had)); }
          for (int i = 0; i < 9 && a.catalog().rooms[size_t(a.selected())].id != "muse-scene"; i++) press(ui::Button::Right);
          until(1.5, [] { return false; }); say("chosen " + a.catalog().rooms[size_t(a.selected())].id);
          press(ui::Button::A); until(1, [&] { return a.fullAmount() >= 1; }); media::Player* room = a.view(a.selected())->player(); const double at = room->timeline(), t0 = clock.now();
          press(ui::Button::X); say(std::string("calling ") + (a.talking() ? "1" : "0")); shot("calling.bmp");
          for (S s : {S::Listening, S::Thinking, S::Speaking}) { say(std::string(avatar::Machine::name(s)) + (until(6, is(s)) ? " 1" : " 0")); until(.45, [] { return false; }); shot((std::string("talk-") + avatar::Machine::name(s) + ".bmp").c_str()); }
          { const int calls = a.voice().info().calls; a.commands().invoke("{\"id\":\"1\",\"command\":\"avatar.choose\",\"params\":{\"avatar\":\"candela\"}}"); until(.3, [] { return false; }); say(std::string("swap ") + (a.talking() ? "1 " : "0 ") + (a.voice().info().calls == calls ? "1" : "0")); } say("caption " + a.caption()); press(ui::Button::B); until(.5, [] { return false; }); say(std::string("still ") + (a.talking() && !a.fullScreen() ? "1" : "0")); press(ui::Button::A); until(.5, [] { return false; });
          say(std::string("again ") + (until(6, is(S::Listening)) ? "1" : "0")); say(std::string("same ") + (a.view(a.selected())->player() == room && room->stats().opens == 1 && std::fabs((room->timeline() - at) - (clock.now() - t0)) < .5 ? "1" : "0"));
          a.commands().invoke("{\"id\":\"1\",\"command\":\"rooms.show\",\"params\":{\"room\":\"4-valley-study\"}}"); until(5.2, [] { return false; }); shot("talk-study.bmp");
          press(ui::Button::X); say(std::string("over ") + (until(7, [&] { return !a.talking(); }) ? "1" : "0")); say(std::string("end ") + muse::VoiceClient::endName(a.voice().info().end) + " " + std::to_string(a.voice().info().acknowledged)); say("bars " + a.report().find("voice")->detail); say("look " + std::to_string(fileSize(platform::dataPath("avatars/muse/idle.mp4"))) + " " + std::to_string(fileSize(platform::dataPath("avatars/muse/working.mp4")))); a.vault().erase(); until(.5, [] { return false; }); say(std::string("gone ") + (a.cast().find("muse") < 0 && !isFolder(platform::dataPath("avatars/muse")) ? "1" : "0")); }
        SDL_DestroyRenderer(r); SDL_FreeSurface(target); SDL_Quit(); return 0;
    }
    if (mode == "call") {  // argv[5]: what the user does. The microphone and the speaker are made up and go in real time
        const std::string does = argc > 5 ? argv[5] : "";
        muse::Secrets s; if (does != "unpaired") { s.access = "ACCESS-1"; s.refresh = "REFRESH-1"; s.savedAt = double(time(nullptr)); } vault.erase(); vault.put(s);
        audio::Voice voice; muse::VoiceClient c(vault, trust, voice); muse::VoiceClient::Options o; o.idle = does == "idle" ? 1.2 : 45; o.tries = 2; if (does == "flaky") o.steady = .4; if (does == "before") o.thread = "thread-9";
        c.start(o); std::vector<int16_t> tone(480), out(2048); uint64_t mic = 0, spk = 0; size_t heard = 0; bool did = false; double live = 0; const double t0 = clock.now(); auto last = muse::VoiceClient::State::Off;
        for (; clock.now() - t0 < 25 && c.active(); SDL_Delay(2)) {
            const double t = clock.now() - t0; const auto i = c.info();
            for (; mic < uint64_t(t * 50); mic++) { const double since = live ? clock.now() - live : -1; for (size_t k = 0; k < 480; k++) tone[k] = int16_t((since >= 0 && since < .6 && does != "idle" ? 6000 : 40) * std::sin(double(mic * 480 + k) * .115)); c.hear(tone.data(), 480); }
            for (; spk < uint64_t(t * 48000 / 1024); spk++) { std::fill(out.begin(), out.end(), int16_t(0)); heard += voice.mix(out.data(), 1024); }
            if (i.state != last) { last = i.state; if (last == muse::VoiceClient::State::Live) { live = clock.now(); say("live"); } }
            muse::VoiceEvent e; while (c.next(e)) { using K = muse::VoiceEvent::Kind; if (e.kind == K::Words) say("words " + e.text); if (e.kind == K::Working) say(e.on ? "working" : "rests"); if (e.kind == K::Stop) say("stop"); if (e.kind == K::Flush) say("flush"); }
            if (does == "mute") c.setSilent(true);
            if (live && !did && does == "interrupt" && voice.speaking() && heard > 9600) { did = true; c.interrupt(); }
            if (live && !did && does == "over" && voice.speaking() && heard > 9600) { did = true; std::vector<int16_t> said(9600); for (size_t k = 0; k < said.size(); k++) said[k] = int16_t(9000 * std::sin(double(k) * .1)); c.interrupt(said.data(), said.size()); }
            if (live && does != "wait" && clock.now() - live > seconds) c.hangUp();
        }
        const auto i = c.info(); say(std::string("end ") + muse::VoiceClient::endName(i.end)); say("ack " + std::to_string(i.acknowledged)); say("calls " + std::to_string(i.calls)); say("heard " + std::to_string(heard)); say("reply " + std::to_string(int(i.replyMs))); say("gaps " + std::to_string(voice.gaps()));
    } else if (mode == "link") {
        muse::Secrets s; s.access = "ACCESS-1"; s.refresh = "REFRESH-1"; s.savedAt = argc > 5 ? 0 : double(time(nullptr)); vault.put(s);
        muse::Commands c; int shown = 0; c.setGuide("# MuseNX2");
        c.add("rooms.show", "Shows a room.", "{\"room\":{\"type\":\"string\",\"description\":\"Its id.\"}}", [&](const cJSON* p, cJSON* out) { shown++; cJSON_AddStringToObject(out, "room", str(p, "room").c_str()); return std::string(); });
        EventBus bus; auto t = std::make_unique<muse::WifiTransport>(vault, trust, [&] { return c.describe("Test", "0"); }); auto& link = *t;
        muse::Session session(std::move(t), clock, bus, [] { return 0.; });
        bus.subscribe([&](const Event& e) { if (e.type == EventType::SessionChanged) say(std::string("session ") + muse::Session::name(muse::SessionState(e.value))); });
        session.setNetwork(true); session.setPaired(true);
        for (double end = clock.now() + seconds; clock.now() < end; SDL_Delay(5)) {
            session.update(); bus.dispatch(); std::vector<uint8_t> m;
            while (link.receive(m)) { const std::string r = c.invoke(std::string(m.begin(), m.end())); link.send({r.begin(), r.end()}); }
        }
        say("name " + link.info().museName); say("shown " + std::to_string(shown)); say("access " + vault.get().access); say("paired " + std::to_string(vault.has()));
    } else if (mode == "scenes") {  // every drawn room, at the hours that are given: scenes CA PORT FOLDER HOUR...
        SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
        { ui::Canvas canvas(r); for (const std::string& name : ui::LiveScene::names()) for (int i = 5; i < argc; i++) { auto s = ui::LiveScene::make(name); const double hour = std::atof(argv[i]); const bool poke = hour < 0;
              for (int k = 0; k < 90; k++) { if (poke && k == 20) for (float u = .06f; u < 1; u += .11f) for (float v = .1f; v < 1; v += .2f) s->touch(u, v); s->update(100 + k / 30., std::fabs(hour)); }
              canvas.begin(); const Uint64 a = SDL_GetPerformanceCounter(); s->draw(canvas, {0, 0, 1280, 720}, 0, 1, 1); SDL_RenderFlush(r); const double ms = double(SDL_GetPerformanceCounter() - a) * 1000 / double(SDL_GetPerformanceFrequency());
              SDL_SaveBMP(target, (std::string(argv[4]) + "/" + name + "-" + argv[i] + ".bmp").c_str()); say(name + " " + argv[i] + " " + std::to_string(ms) + " ms"); } }
        SDL_DestroyRenderer(r); SDL_FreeSurface(target);
    } else if (mode == "soak") {  // rooms, characters, screens and calls to the demonstration, one after another: memory has to settle
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO); SDL_Surface* target = SDL_CreateRGBSurfaceWithFormat(0, 640, 360, 32, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
        auto resident = [] { long pages = 0, x = 0; if (FILE* f = std::fopen("/proc/self/statm", "r")) { if (std::fscanf(f, "%ld %ld", &x, &pages) != 2) pages = 0; std::fclose(f); } return double(pages) * 4 / 1024; };
        { ui::App a(r, clock, nullptr, nullptr); a.changeSetting(16, 1); unsigned seed = 1; long frames = 0, rounds = 0; double first = 0, most = 0; using B = ui::Button;
          const B all[] = {B::A, B::B, B::X, B::Left, B::Right, B::Up, B::Down, B::L, B::R, B::Y, B::Right, B::Left};
          for (const double from = clock.now(); clock.now() - from < seconds; frames++) { ui::Input in; seed = seed * 1103515245u + 12345u; if (frames % 9 == 0) in.pressed.push_back(all[(seed >> 16) % 12]); if (frames % 23 == 0) { const float x = float((seed >> 8) % 1280), y = float((seed >> 18) % 720); in.touches = {{ui::Touch::Kind::Down, x, y}, {ui::Touch::Kind::Move, x + float(seed % 60), y}, {ui::Touch::Kind::Up, x + float(seed % 60), y}}; }
              a.frame(in); const double m = resident(); most = std::max(most, m); if (clock.now() - from > seconds * .4 && !first) first = m; if (++rounds % 400 == 0) say("memory " + std::to_string(int(m)) + " MB"); }
          say("frames " + std::to_string(frames) + " settled " + std::to_string(int(first)) + " MB end " + std::to_string(int(resident())) + " MB most " + std::to_string(int(most)) + " MB rooms " + std::to_string(a.catalog().rooms.size())); }
        SDL_DestroyRenderer(r); SDL_FreeSurface(target);
    } else if (mode == "pair") {
        vault.erase(); vault.setSdkToken("mgst_" + std::string(42, 'T') + "A");
        { muse::Secrets c = vault.get(); c.bridgeCode = argc > 5 ? argv[5] : ""; vault.put(c); } const std::string fake = argc > 7 ? argv[7] : ""; muse::Pairing p(vault, trust, clock, 0, argc > 6 ? std::atoi(argv[6]) : muse::kFindPort); if (!fake.empty()) { p.setNative(std::make_unique<FakeGatt>(fake), [](const std::string& s) { if (!s.empty()) say("step " + s); }); p.wantNative(true); } std::string e; if (!p.open(e)) return say("closed " + e), 1;
        say("port " + std::to_string(p.native() ? FakeGatt::port : p.port())); muse::Pairing::State last = p.state(); uint32_t before = 0;
        for (double end = clock.now() + seconds; clock.now() < end; SDL_Delay(2)) {
            p.update();
            if (p.state() != last) { last = p.state(); say(std::string("state ") + muse::Pairing::stateName(last)); }
            if (p.promptShown() && before == p.promptShown()) p.accept(before);  // the user, one picture later
            before = p.promptShown();
            if (last == muse::Pairing::State::Paired) end = std::min(end, clock.now() + .5);
        }
        say("native " + std::string(p.native() ? "yes" : "no: ") + p.nativeWhy()); p.close(); if (!fake.empty()) say("undone " + FakeGatt::undone); say("bridge " + p.bridge()); say("refused " + std::to_string(p.refused())); const auto s = vault.get(); say("access " + s.access); say("vm " + s.vmId); say("node " + vault.nodeId());
    }
    return 0;
}
