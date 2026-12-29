// MuseNX2 — SPDX-License-Identifier: MIT
// The real link and the real pairing, driven by tests/interop.py: servers and phone are the test's, on this machine.
#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include "core/log.h"
#include "muse/commands.h"
#include "muse/pairing.h"
#include "muse/session.h"
#include "muse/wifi_transport.h"
#include "platform/platform.h"
using namespace mnx;
static void say(const std::string& s) { std::printf("%s\n", s.c_str()); std::fflush(stdout); }
int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "", ca = argc > 2 ? argv[2] : "";
    const int port = argc > 3 ? std::atoi(argv[3]) : 0; const double seconds = argc > 4 ? std::atof(argv[4]) : 6;
    platform::init(); SystemClock clock; net::Trust trust;
    if (!net::Trust::load(ca, trust)) return say("no ca"), 2;
    if (mode == "tls") {  // argv[5]: the name to check
        net::TlsStream t; std::string e; trust.routes[argv[5]] = {"127.0.0.1", port};
        say(t.open(argv[5], 443, trust, 5, nullptr, e) ? "ok " + t.info().version + " " + t.info().cipher : "refused " + e); return 0;
    }
    for (const char* h : {"api.muse.ai", "hatch.metaaivm.com"}) trust.routes[h] = {"127.0.0.1", port};
    muse::Vault vault(platform::dataPath("probe-vault.bin"));
    if (mode == "link") {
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
