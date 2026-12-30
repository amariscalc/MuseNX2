// MuseNX2 — SPDX-License-Identifier: MIT
// The real link and the real pairing, driven by tests/interop.py: servers and phone are the test's, on this machine.
#include <SDL2/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include "core/log.h"
#include "muse/commands.h"
#include "muse/pairing.h"
#include "muse/session.h"
#include "muse/voice_client.h"
#include "muse/wifi_transport.h"
#include "platform/platform.h"
using namespace mnx;
static void say(const std::string& s) { std::printf("%s\n", s.c_str()); std::fflush(stdout); }
int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "", ca = argc > 2 ? argv[2] : "";
    const int port = argc > 3 ? std::atoi(argv[3]) : 0; const double seconds = argc > 4 ? std::atof(argv[4]) : 6;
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
    if (mode == "tls") {  // argv[5]: the name to check
        net::TlsStream t; std::string e; trust.routes[argv[5]] = {"127.0.0.1", port};
        say(t.open(argv[5], 443, trust, 5, nullptr, e) ? "ok " + t.info().version + " " + t.info().cipher : "refused " + e); return 0;
    }
    for (const char* h : {"api.muse.ai", "hatch.metaaivm.com"}) trust.routes[h] = {"127.0.0.1", port};
    muse::Vault vault(platform::dataPath("probe-vault.bin"));
    if (mode == "call") {  // argv[5]: what the user does. The microphone and the speaker are made up and go in real time
        const std::string does = argc > 5 ? argv[5] : "";
        muse::Secrets s; if (does != "unpaired") { s.access = "ACCESS-1"; s.refresh = "REFRESH-1"; s.savedAt = double(time(nullptr)); } vault.erase(); vault.put(s);
        audio::Voice voice; muse::VoiceClient c(vault, trust, voice); muse::VoiceClient::Options o; o.idle = does == "idle" ? 1.2 : 45; o.tries = 2;
        c.start(o); std::vector<int16_t> tone(480), out(2048); uint64_t mic = 0, spk = 0; size_t heard = 0; bool did = false; double live = 0; const double t0 = clock.now(); auto last = muse::VoiceClient::State::Off;
        for (; clock.now() - t0 < 25 && c.active(); SDL_Delay(2)) {
            const double t = clock.now() - t0; const auto i = c.info();
            for (; mic < uint64_t(t * 50); mic++) { const double since = live ? clock.now() - live : -1; for (size_t k = 0; k < 480; k++) tone[k] = int16_t((since >= 0 && since < .6 && does != "idle" ? 6000 : 40) * std::sin(double(mic * 480 + k) * .115)); c.hear(tone.data(), 480); }
            for (; spk < uint64_t(t * 48000 / 1024); spk++) { std::fill(out.begin(), out.end(), int16_t(0)); heard += voice.mix(out.data(), 1024); }
            if (i.state != last) { last = i.state; if (last == muse::VoiceClient::State::Live) { live = clock.now(); say("live"); } }
            muse::VoiceEvent e; while (c.next(e)) { using K = muse::VoiceEvent::Kind; if (e.kind == K::Words) say("words " + e.text); if (e.kind == K::Working) say(e.on ? "working" : "rests"); if (e.kind == K::Stop) say("stop"); if (e.kind == K::Flush) say("flush"); }
            if (does == "mute") c.setSilent(true);
            if (live && !did && does == "interrupt" && voice.speaking() && heard > 9600) { did = true; c.interrupt(); }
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
    } else if (mode == "pair") {
        vault.erase(); vault.setSdkToken("mgst_" + std::string(42, 'T') + "A");
        muse::Pairing p(vault, trust, clock, 0); std::string e; if (!p.open(e)) return say("closed " + e), 1;
        say("port " + std::to_string(p.port())); muse::Pairing::State last = p.state(); uint32_t before = 0;
        for (double end = clock.now() + seconds; clock.now() < end; SDL_Delay(2)) {
            p.update();
            if (p.state() != last) { last = p.state(); say(std::string("state ") + muse::Pairing::stateName(last)); }
            if (p.promptShown() && before == p.promptShown()) p.accept(before);  // the user, one picture later
            before = p.promptShown();
            if (last == muse::Pairing::State::Paired) end = std::min(end, clock.now() + .5);
        }
        const auto s = vault.get(); say("access " + s.access); say("vm " + s.vmId); say("node " + vault.nodeId());
    }
    return 0;
}
