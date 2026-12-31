// MuseNX2 — SPDX-License-Identifier: MIT
// Whatever comes from outside, broken in every way: packs, rooms, things, ZIP files, settings, pictures, and what the
// network says. clang++ -fsanitize=fuzzer,address,undefined; see `make -f Makefile.host fuzz`.
#include <sys/stat.h>

#include <cstdio>
#include <string>

#include "avatar/pack.h"
#include "avatar/rig.h"
#include "core/config.h"
#include "core/guard.h"
#include "core/zip.h"
#include "avatar/dress.h"
#include "avatar/mood.h"
#include "core/agenda.h"
#include "muse/chat.h"
#include "world/life.h"
#include "network/weather.h"
#include "avatar/lips.h"
#include "model/animator.h"
#include "model/gltf.h"
#include "media/picture.h"
#include "muse/envelope.h"
#include "muse/voice_protocol.h"
#include "rooms/room.h"

using namespace mnx;
static const std::string dir = "/tmp/musenx2-fuzz/";
static void put(const std::string& name, const uint8_t* d, size_t n) {
    if (FILE* f = std::fopen((dir + name).c_str(), "wb")) std::fwrite(d, 1, n, f), std::fclose(f);
}
extern "C" int LLVMFuzzerInitialize(int*, char***) {
    for (const char* f : {"", "pack", "room", "out"}) ::mkdir((dir + f).c_str(), 0755);
    put("pack/a.png", nullptr, 0);
    return 0;
}
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* d, size_t n) {
    if (n < 1) return 0;
    const int what = *d++ % 15;
    n--;
    std::string error;
    switch (what) {
        case 0: {
            put("pack/manifest.json", d, n);
            avatar::Pack p;
            if (!avatar::loadPack(dir + "pack", p, error)) break;
            avatar::Rig r(p);
            avatar::Rig::Now now;
            for (int i = 0; i < 6; i++) now.expression = i % 2 ? "happy" : "idle", now.mouth = i % 2 ? "aa" : "closed", now.gazeX = 1, r.update(.1f, now), r.hit(100);
            break;
        }
        case 1: put("room/room.ini", d, n); { rooms::Room r; rooms::loadRoom(dir + "room", r, error); } break;
        case 2: put("room/props.json", d, n); rooms::saveProps(dir + "room", rooms::loadProps(dir + "room")); break;
        case 3: put("a.zip", d, n); { ZipLimits l; l.each = l.all = 1u << 20; unzip(dir + "a.zip", dir + "out", l, error); removeFolder(dir + "out"); ::mkdir((dir + "out").c_str(), 0755); } break;
        case 4: put("c.ini", d, n); Config::load(dir + "c.ini").save(dir + "d.ini"); break;
        case 5: put("p.png", d, n); { media::Picture p; if (n < 1 << 14) media::loadPicture(dir + "p.png", p, error); } break;
        case 6: { muse::Frame f; muse::decodeResponse(muse::Bytes(d, d + n), f); muse::Assembler a; muse::Bytes out; for (size_t i = 0; i < n; i += 40) a.add(muse::Bytes(d + i, d + std::min(n, i + 40)), double(i), out); } break;
        case 7: { muse::JsonSplitter s; std::vector<std::string> out; for (size_t i = 0; i < n; i += 7) if (!s.add(muse::Bytes(d + i, d + std::min(n, i + 7)), out)) break; } break;
        case 8: { muse::VoiceProtocol p("c", "gadget-abcdef", ""); std::vector<muse::VoiceEvent> e; for (size_t i = 0; i < n; i += 33) if (!p.feed(d + i, std::min<size_t>(33, n - i), e, error)) break; } break;
        case 9: { const std::string s(d, d + n); net::Weather::Place p; rooms::Sky k; net::Weather::parsePlace(s, p); net::Weather::parseSky(s, k); net::Weather::encoded(s); avatar::moodOf(s); } break;
        case 11: { const std::string s(d, d + n); muse::Chat c; c.followed(200); c.say("a"); size_t from = 0; for (size_t i = 0; i <= s.size(); i++) if (i == s.size() || s[i] == '\n') c.event(s.substr(from, i - from)), from = i + 1; c.history(s); muse::Chat::Out o; if (c.next(o)) c.answered(o, 200, s); c.load(s); c.save(); } break;
        case 12: put("room/world.json", d, n); { world::World w; if (world::loadWorld(dir + "room", w, error)) { world::Life l; l.set(w, {}, {}, .28f); l.home(); world::Life::Now q; for (int i = 0; i < 200; i++) q.at = i * .2, l.update(.1f, q); } } std::remove((dir + "room/world.json").c_str()); break;
        case 13: put("room/changes.json", d, n); { world::World w; world::loadChanges(dir + "room", w), world::saveChanges(dir + "room", w); } break;
        case 14: put("dress.json", d, n); { avatar::Dress a; avatar::Dress::load(dir + "dress.json", a), a.save(dir + "dress.json"); Agenda g; g.load(dir + "dress.json"); } break;
        case 10: { model::Model m; std::string e; if (model::parseGlb(d, n, m, e)) { model::Pose p(m); for (int c = 0; c < int(m.clips.size()); c++) p.play(c, .7, 1, true); p.settle(); const model::Humanoid h = model::humanoidOf(m); if (h.good()) { if (auto a = model::Animator::make(m, h, nullptr, e)) { a->begin(); for (int k = 0; k < std::min(3, int(a->moves().size())); k++) a->play(k, .4, 1), a->add(k, .1, .5f); a->blend(p); model::reach(p, h, 0, true, {.1f, .2f, .3f}, {0, 0, 1}, 1); model::shiftHips(p, h, {0, .1f, 0}); } } } if (n > 20 && n < 9000) { auto s = std::make_unique<model::Motions::Source>(); if (model::parseGlb(d, n, s->model, e, true)) { s->human = model::humanoidOf(s->model); if (s->human.good()) { model::Motions all; const model::Model& body = s->model; const model::Humanoid h = s->human; all.all.push_back(std::move(s)); model::Animator::make(body, h, &all, e); } } } avatar::Lips::parse(std::string(d, d + n)); } break;
    }
    return 0;
}
