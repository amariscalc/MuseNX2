// MuseNX2 — SPDX-License-Identifier: MIT
// The part of App that has to do with Muse: the link, its commands, pairing, the first-run assistant and the full test.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "core/version.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr int kSteps = 4;
using Pair = muse::Pairing::State;

const char kGuide[] =
    "# MuseNX2\n\nA Nintendo Switch 2 that shows animated rooms. Its owner chooses a room by touch or with the controllers, and the "
    "avatar in it changes with the state of the conversation.\n\n## What you can do\n\n- `rooms.list`: the rooms, and which one is chosen.\n"
    "- `rooms.show`: shows one at full screen, by its `id`.\n- `rooms.home`: goes back to the list of rooms.\n"
    "- `device.status`: version, room, network and battery.\n- `scene.brief`, then `display.set_scene` and `scene.add_action`: make a scene of your own "
    "for this screen, and one loop for each state of a conversation.\n- `scene.action`: play a saved action once.\n- `avatar.list`, `avatar.choose`: the characters that it has.\n- `avatar.places`, `avatar.go`: in the rooms in three dimensions, where the character can go, and to send it there, as to sit.\n- `desk.timer`, `desk.note`: a timer, or something to be remembered, on the screen.\n- `room.things`, `room.touch`: what its owner has put in the room, and to touch it, as a lamp.\n- `avatar.react`: the character shows happy, surprised, sad or wave for a moment. Use it now and then, when it fits what you say.\n\n## Voice\n\nIts owner starts and ends a "
    "voice conversation with a button. You cannot start one, and the microphone is only open during it.\n\n## Limits\n\nIt has no camera, and it only answers while "
    "the application is open.\n";
}  // namespace

std::unique_ptr<muse::Transport> App::connectWith(std::unique_ptr<muse::Transport> given, bool live) {
    if (given || !live) return given;
    auto real = std::make_unique<muse::WifiTransport>(vault_, trust_, [this] { return commands_.describe("MuseNX2", MUSENX2_VERSION); });
    real->setWaker(&waker_);
    real->setChat(&chat_);
    link_ = real.get();
    return real;
}

// What Muse may ask of whoever lives in a room of three dimensions. It is told apart from what it does by itself.
void App::addLifeCommands() {
    auto here = [this]() -> WorldView* { return views_.empty() || creating_ ? nullptr : views_[size_t(full_ ? fullRoom_ : selected_)]->world(); };
    commands_.add("avatar.places", "Where the character can go in the room that shows, what it does there, and what it is doing now, by itself or because it was asked.", "{}", [here](const cJSON*, cJSON* out) {
        cJSON* list = cJSON_AddArrayToObject(out, "places");
        WorldView* w = here();
        if (!w) return cJSON_AddStringToObject(out, "note", "this room is not one where it moves about"), std::string();
        for (const world::Spot& s : w->life().spots()) {
            cJSON* o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "id", s.id.c_str()), cJSON_AddStringToObject(o, "does", s.what.c_str());
            cJSON_AddItemToArray(list, o);
        }
        cJSON_AddStringToObject(out, "doing", w->life().doing().c_str()), cJSON_AddStringToObject(out, "at", w->life().where().c_str()), cJSON_AddStringToObject(out, "asked_by", world::Life::name(w->life().by()));
        return std::string();
    });
    commands_.add("avatar.go", "Sends the character to a place of the room, by its id or by what is done there (sit, sleep, look, play, work, stand). It goes back to its own things after a while.", "{\"to\":{\"type\":\"string\"}}", [here](const cJSON* p, cJSON* out) {
        WorldView* w = here();
        if (!w) return std::string("this room is not one where it moves about");
        if (!w->life().ask(str(p, "to"), world::Life::By::Muse, num(p, "minutes") > 0 ? std::min(60., num(p, "minutes")) * 60 : 0)) return std::string("there is no such place: see avatar.places");
        cJSON_AddBoolToObject(out, "going", true);
        return std::string();
    }, "{\"minutes\":{\"type\":\"number\",\"description\":\"How long it stays.\"}}");
}

std::string App::guide() { return kGuide; }

void App::addAvatarCommands() {
    commands_.add("avatar.list", "The characters on this device, and the one that shows.", "{}", [this](const cJSON*, cJSON* out) {
        cJSON* list = cJSON_AddArrayToObject(out, "avatars");
        for (const avatar::Pack& p : cast_.packs) {
            cJSON* one = cJSON_CreateObject();
            cJSON_AddStringToObject(one, "id", p.id.c_str());
            cJSON_AddStringToObject(one, "name", p.nameEn.c_str());
            cJSON_AddItemToArray(list, one);
        }
        cJSON_AddStringToObject(out, "shows", characterOf(full_ ? fullRoom_ : selected_).c_str());
        cJSON_AddBoolToObject(out, "asleep", asleep_);
        return std::string();
    });
    commands_.add("avatar.choose", "Changes the character, when the owner asks for it. A conversation goes on.", "{\"avatar\":{\"type\":\"string\",\"description\":\"The id, from avatar.list.\"}}", [this](const cJSON* p, cJSON*) {
        if (cast_.find(str(p, "avatar")) < 0) return std::string("no such avatar");
        chooseCharacter(str(p, "avatar"));
        return std::string();
    });
    commands_.add("avatar.react", "The character shows an expression for a moment.", "{\"expression\":{\"type\":\"string\",\"description\":\"happy, surprised, sad or wave\"}}", [this](const cJSON* p, cJSON*) {
        const std::string e = str(p, "expression");
        if (e != "happy" && e != "surprised" && e != "sad" && e != "wave") return std::string("expression: happy, surprised, sad or wave");
        express(e, 2.4);
        return std::string();
    });
}

// The transport's thread reads the list: it is complete before the session starts, and does not change after.
void App::addCommands() {
    commands_.add("rooms.list", "Lists the rooms on this device, and which one is chosen.", "{}", [this](const cJSON*, cJSON* out) {
        cJSON* list = cJSON_AddArrayToObject(out, "rooms");
        for (const auto& v : views_) {
            cJSON* one = cJSON_CreateObject();
            cJSON_AddStringToObject(one, "id", v->room().id.c_str());
            cJSON_AddStringToObject(one, "title", v->room().titleEn.c_str());
            cJSON_AddItemToArray(list, one);
        }
        cJSON_AddStringToObject(out, "chosen", views_.empty() ? "" : views_[size_t(selected_)]->room().id.c_str());
        return std::string();
    });
    commands_.add("rooms.show", "Shows a room at full screen.", "{\"room\":{\"type\":\"string\",\"description\":\"The room's id, from rooms.list.\"}}",
                  [this](const cJSON* params, cJSON* out) {
                      const int i = catalog_.find(str(params, "room"));
                      if (i < 0) return std::string("no such room");
                      if (wizard_ >= 0 || intro_) return std::string("the owner is setting up the device");
                      go(Screen::Rooms);
                      openRoom(i);
                      cJSON_AddBoolToObject(out, "shown", full_);
                      return std::string(full_ ? "" : "the room is not ready yet");
                  });
    commands_.add("rooms.home", "Goes back to the list of rooms.", "{}", [this](const cJSON*, cJSON*) {
        closeRoom();
        go(Screen::Rooms);
        return std::string();
    });
    commands_.add("device.status", "Version, room, network and battery of this device.", "{}", [this](const cJSON*, cJSON* out) {
        cJSON_AddStringToObject(out, "version", MUSENX2_VERSION);
        cJSON_AddStringToObject(out, "room", views_.empty() ? "" : views_[size_t(selected_)]->room().id.c_str());
        cJSON_AddBoolToObject(out, "full_screen", full_);
        cJSON_AddBoolToObject(out, "wifi", network_.wifi);
        if (battery_ >= 0) cJSON_AddNumberToObject(out, "battery_percent", battery_);
        cJSON_AddBoolToObject(out, "in_conversation", talking_);
        return std::string();
    });
    // Muse and the things of the room, as a finger would touch them: only what its owner has put, and only what they do.
    commands_.add("room.things", "The things that its owner has put in the room that shows, and what each one does when it is touched.", "{}", [this](const cJSON*, cJSON* out) {
        cJSON* list = cJSON_AddArrayToObject(out, "things");
        if (views_.empty()) return std::string();
        if (const WorldView* w = views_[size_t(full_ ? fullRoom_ : selected_)]->world()) {
            int n = 1;
            for (const world::Thing& t : w->world().things) {
                const world::Kind* k = world::find(WorldView::kinds(), t.kind);
                cJSON* one = cJSON_CreateObject();
                cJSON_AddNumberToObject(one, "number", n++), cJSON_AddStringToObject(one, "kind", t.kind.c_str()), cJSON_AddStringToObject(one, "touch", !t.touch.empty() ? t.touch.c_str() : k ? k->touch.c_str() : "none");
                cJSON_AddItemToArray(list, one);
            }
            cJSON_AddBoolToObject(out, "lamps_lit", w->lampsLit());
            return std::string();
        }
        const std::vector<rooms::Prop>& all = views_[size_t(full_ ? fullRoom_ : selected_)]->props().props();
        for (size_t i = 0; i < all.size(); i++) {
            cJSON* one = cJSON_CreateObject();
            cJSON_AddNumberToObject(one, "number", double(i + 1));
            cJSON_AddStringToObject(one, "kind", all[i].kind.c_str());
            cJSON_AddStringToObject(one, "touch", all[i].touch.c_str());
            cJSON_AddItemToArray(list, one);
        }
        return std::string();
    });
    commands_.add("room.touch", "Touches one of the things of the room: a lamp is lit or put out, a clock turns, and so on.", "{\"thing\":{\"type\":\"string\",\"description\":\"Its number, or its kind, from room.things.\"}}", [this](const cJSON* p, cJSON* out) {
        const cJSON* v = cJSON_GetObjectItemCaseSensitive(p, "thing");
        const std::string which = cJSON_IsNumber(v) ? std::to_string(v->valueint) : str(p, "thing");
        if (views_.empty() || editing_ || creating_) return std::string("the owner is busy with the rooms");
        if (WorldView* w = views_[size_t(full_ ? fullRoom_ : selected_)]->world()) {
            if (which == "lamps") return w->setLamps(!w->lampsLit()), cJSON_AddBoolToObject(out, "lamps_lit", w->lampsLit()), std::string();
            for (size_t i = 0; i < w->world().things.size(); i++)
                if (which == std::to_string(i + 1) || which == w->world().things[i].kind)
                    if (const std::string did = w->use(i); !did.empty()) return cJSON_AddStringToObject(out, "touched", did.c_str()), std::string();
            return std::string("nothing there answers to a touch; \"lamps\" lights those of the room");
        }
        PropsView& things = views_[size_t(full_ ? fullRoom_ : selected_)]->props();
        for (size_t i = 0; i < things.props().size(); i++) {
            const rooms::Prop& q = things.props()[i];
            if ((which != std::to_string(i + 1) && which != q.kind) || q.touch == "none") continue;
            const std::string did = things.touch(int(i));
            if (did == "wave") express("wave");
            if (AvatarView* c = castView(characterOf(full_ ? fullRoom_ : selected_))) c->lookAt((q.x - .5f) * 1.6f, (q.y - .5f) * 1.2f, 1.6);
            cJSON_AddStringToObject(out, "touched", q.kind.c_str());
            return std::string();
        }
        return std::string("nothing there answers to a touch");
    });
    addDeskCommands();
    addLifeCommands();
    addSceneCommands();
    addAvatarCommands();
}

std::string App::radioKey() { return std::string(MUSENX2_VERSION) + "/" + platform::firmware(); }

void App::updateMuse() {
    if (pairing_.state() != Pair::WaitingBridge) pairSince_ = now_;
    pairing_.update();
    // Automatic remembers whether the console's own radio could, so that the next time does not wait for it.
    const std::string refused = pairing_.nativeWhy().empty() ? pairing_.native() && pairing_.state() == Pair::Paired ? "" : config_.radioRefused : radioKey();
    if (refused != config_.radioRefused) config_.radioRefused = refused, saveConfig();
    promptBefore_ = pairing_.promptShown();
    if (!touching_) promptPress_ = promptBefore_;
    if (session_.state() == muse::SessionState::Unpaired) waker_.forget();
    session_.setPaired(vault_.has());
    // Nothing waits for a network that is not there, and a pairing in progress has the credentials half changed.
    if (muse::Transport* t = session_.transport()) {
        std::vector<uint8_t> message;
        while (t->receive(message)) {
            const std::string answer = commands_.invoke(std::string(message.begin(), message.end()));
            if (!answer.empty() && !t->send({answer.begin(), answer.end()})) logf("a command's answer could not go");
        }
    }
}

void App::enterToken() {
    std::string token;
    if (!platform::askText("SDK token (mgst_...)", 64, token)) return say(tr("No se ha cambiado", "Nothing changed"));
    const size_t a = token.find_first_not_of(' '), b = token.find_last_not_of(' ');
    token = a == std::string::npos ? "" : token.substr(a, b - a + 1);
    say(vault_.setSdkToken(token) ? tr("Token guardado", "Token saved") : tr("Ese token no es válido", "That token is not valid"));
}

void App::enterBridgeCode() {
    std::string typed, code;
    if (!platform::askText(tr("Código del puente", "Bridge code"), 24, typed)) return say(tr("No se ha cambiado", "Nothing changed"));
    if (!typed.empty() && !muse::cleanCode(typed, code)) return say(tr("Son 16 letras y números, sin 0, 1, I ni O", "It is 16 letters and digits, with no 0, 1, I or O"));
    if (!vault_.change([&](muse::Secrets& s) { return s.bridgeCode = code, true; })) return say(tr("No se ha podido guardar", "It could not be saved"));
    say(code.empty() ? tr("Código borrado", "Code deleted") : tr("Puente guardado: se encontrarán solos", "Bridge saved: they will find each other"));
    if (pairing_.state() != Pair::Closed) pairing_.close(), act(kPair);  // with the new code
}

void App::nextRoom(int side) {
    const int to = fullRoom_ + side;
    if (to < 0 || to >= int(views_.size()) || now_ - slideAt_ < kSlide * .6) return;
    if (!views_[size_t(to)]->visible()) return;
    slideFrom_ = fullRoom_;
    slideSide_ = side;
    slideAt_ = now_;
    choose(to);
    fullRoom_ = selected_;
    hudAt_ = now_;
}

// ---- The full test -------------------------------------------------------------------------------------------------

void App::startCheckup() {
    if (checking_) return;
    if (talking_ || voice_.active()) return say(tr("Termina antes la conversación", "End the conversation first"));
    if (pairing_.state() != Pair::Closed) return say(tr("Cierra antes el emparejamiento", "Close the pairing first"));
    runChecks();
    checkup_.mark = [this](const std::string& what) { mark(what); };
    checkup_.partial = platform::dataPath("diagnostics.partial.txt");
    checkup_.scratch = platform::dataPath("speed-test");
    checkup_.radio = nullptr;
    if (config_.radio != Config::Radio::Bridge && !safe_ && pairing_.canNative())
        checkup_.radio = [this](std::string& how) { return muse::rehearseNative(muse::makeGattPort(), [this] { return clock_.now(); }, [] { SDL_Delay(5); }, [this](const std::string& w) { mark(w.empty() ? w : "radio: " + w); }, how); };
    if (!checkup_.start(views_.empty() ? "" : views_[size_t(selected_)]->room().clip("loop", false))) return;
    checking_ = true;
    // The microphone opens for two seconds and is measured: only then, and the header shows it.
    checkMic_ = microphone_.state() != audio::Microphone::State::Recording;
    checkMicAt_ = now_;
    if (checkMic_) microphone_.start();
    checkRang_ = false, checkBefore_ = checkAfter_ = 0;
    say(tr("Prueba completa: medio minuto. Sonará un aviso", "Full test: half a minute. A chime will sound"));
}

void App::announce() {
    if (announcer_ || checking_) return;
    if (!announceAsked_) {
        announceAsked_ = true;
        return say(tr("Usa la radio de los mandos 12 s y podría cortarlos. Pulsa otra vez", "It uses the controllers' radio for 12 s and could cut them. Press again"));
    }
    announceAsked_ = announced_ = false;
    announcer_ = SDL_CreateThread([](void* p) {
        App& me = *static_cast<App*>(p);
        platform::probeAnnounce(me.announceReport_, 12);
        me.announced_ = true;
        return 0;
    }, "announce", this);
    if (announcer_) say(tr("Anunciándose 12 s: busca MNX2 con un escáner BLE", "Announcing for 12 s: look for MNX2 with a BLE scanner"));
}

void App::updateCheckup() {
    if (announcer_ && announced_) {
        SDL_WaitThread(announcer_, nullptr);
        announcer_ = nullptr;
        for (const diag::Item& i : announceReport_.items()) {
            report_.set(i.id, i.status, i.detail);
            logf("check %s: %s | %s", i.id.c_str(), diag::statusId(i.status), i.detail.c_str());
        }
        announceReport_ = {};
        saveReport();
    }
    if (!checking_) return;
    // A chime from the speaker while the microphone listens: whether one hears the other.
    if (checkMic_ && microphone_.state() == audio::Microphone::State::Recording) {
        const double at = now_ - checkMicAt_;
        if (at > .4 && !checkRang_) checkBefore_ = std::max(checkBefore_, microphone_.level());
        if (at > 1 && !checkRang_) checkRang_ = true, output_.play(avatar::Cue::Connect);
        if (checkRang_) checkAfter_ = std::max(checkAfter_, microphone_.level());
    }
    if (checkMic_ && now_ - checkMicAt_ > 2) {
        if (checkRang_ && output_.isOpen()) {
            const bool heard = checkAfter_ > .004f && checkAfter_ > checkBefore_ * 1.8f;
            report_.set("audio_loop", heard ? diag::Status::Available : diag::Status::Pending, format(tr("silencio %.4f, con el altavoz %.4f", "quiet %.4f, with the speaker %.4f"), double(checkBefore_), double(checkAfter_)));
        }
        updateReport();  // with what it has measured
        microphone_.stop();
        checkMic_ = false;
    }
    checkup_.collect(report_);
    if (checkup_.running() || checkMic_) return;
    checkup_.collect(report_);
    checking_ = false;
    if (const diag::Item* hard = report_.find("decoder_hw"); hard && hard->status != diag::Status::Pending) {
        const std::string proved = hard->status == diag::Status::Available ? MUSENX2_VERSION : "";
        if (proved != config_.hardwareProved) {
            config_.hardwareProved = proved;
            saveConfig();
        }
    }
    say(saveReport() ? tr("Prueba terminada: diagnostics.txt guardado", "Test finished: diagnostics.txt saved") : tr("No se ha podido guardar", "It could not be saved"));
}

// The local address and this device's id say who and where it is: they go in a file only when the user says so.
std::string App::hideNetwork(std::string s) {
    if (shareNetwork_) return s;
    const std::string node = vault_.nodeId();
    for (const std::string& secret : {platform::localAddress(), node}) {
        if (secret.size() < 7) continue;
        for (size_t at; (at = s.find(secret)) != std::string::npos;) s.replace(at, secret.size(), "(hidden)");
    }
    return s;
}

std::string App::reportText(bool json) {
    updateReport();
    using diag::Status;
    if (json) {
        Json j = newObject();
        cJSON* o = j.get();
        cJSON_AddNumberToObject(o, "format", 1);
        cJSON_AddStringToObject(o, "application", MUSENX2_NAME);
        cJSON_AddStringToObject(o, "version", MUSENX2_VERSION);
        cJSON_AddStringToObject(o, "release", MUSENX2_RELEASE);
        cJSON_AddStringToObject(o, "machine", platform::name());
        cJSON_AddStringToObject(o, "firmware", platform::firmware().c_str());
        cJSON_AddBoolToObject(o, "network_data_hidden", !shareNetwork_);
        cJSON* count = cJSON_AddObjectToObject(o, "count");
        for (Status s : {Status::Available, Status::Unsupported, Status::Pending, Status::Error}) cJSON_AddNumberToObject(count, diag::statusId(s), report_.count(s));
        cJSON* checks = cJSON_AddArrayToObject(o, "checks");
        for (const diag::Item& i : report_.items()) {
            cJSON* one = cJSON_CreateObject();
            cJSON_AddStringToObject(one, "id", i.id.c_str());
            cJSON_AddStringToObject(one, "status", diag::statusId(i.status));
            cJSON_AddStringToObject(one, "detail", hideNetwork(i.detail).c_str());
            cJSON_AddItemToArray(checks, one);
        }
        cJSON* rooms = cJSON_AddArrayToObject(o, "rooms");
        for (const auto& v : views_) {
            const media::Player* p = v->player();
            if (!p) continue;
            const auto s = p->stats();
            cJSON* one = cJSON_CreateObject();
            cJSON_AddStringToObject(one, "id", v->room().id.c_str());
            cJSON_AddStringToObject(one, "decoder", p->info().decoder);
            cJSON_AddNumberToObject(one, "decoded", double(s.decoded));
            cJSON_AddNumberToObject(one, "shown", double(s.presented));
            cJSON_AddNumberToObject(one, "dropped", double(s.dropped));
            cJSON_AddNumberToObject(one, "loops", double(s.loops));
            cJSON_AddNumberToObject(one, "opens", s.opens);
            cJSON_AddNumberToObject(one, "decode_ms", s.decodeMs);
            cJSON_AddNumberToObject(one, "worst_ms", s.worstMs);
            cJSON_AddStringToObject(one, "fallback", p->fallbackReason().c_str());
            cJSON_AddItemToArray(rooms, one);
        }
        return text(o) + "\n";
    }
    char line[400];
    std::snprintf(line, sizeof line, "%s %s (%s)\n%s, firmware %s\navailable %d, unsupported %d, pending %d, error %d\n\n", MUSENX2_NAME, MUSENX2_VERSION, MUSENX2_RELEASE,
                  platform::name(), platform::firmware().c_str(), report_.count(Status::Available), report_.count(Status::Unsupported), report_.count(Status::Pending), report_.count(Status::Error));
    std::string out = line + report_.text() + "\n";
    for (const auto& v : views_) {
        const media::Player* p = v->player();
        if (!p) continue;
        const auto s = p->stats();
        std::snprintf(line, sizeof line, ": %s, decoded %llu, shown %llu, dropped %llu, loops %llu, slips %llu, %.2f ms (worst %.1f), %.1f MB, opens %d", p->info().decoder,
                      (unsigned long long)s.decoded, (unsigned long long)s.presented, (unsigned long long)s.dropped, (unsigned long long)s.loops, (unsigned long long)s.slips,
                      s.decodeMs, s.worstMs, double(s.bytes) / 1048576, s.opens);
        out += "room " + v->room().id + line + (p->fallbackReason().empty() ? "" : ", fallback: " + p->fallbackReason()) + "\n";
    }
    for (const std::string& p : catalog_.problems) out += "room not loaded: " + p + "\n";
    if (link_)
        for (const auto& [when, what] : link_->info().journal) out += format("link, %.0f s ago: ", net::monotonic() - when) + what + "\n";
    std::snprintf(line, sizeof line, "events dropped %u, hardware decoder failures %d\n", unsigned(bus_.dropped()), media::hardwareFailures());
    return hideNetwork(out + line);
}

bool App::saveReport() {
    bool ok = true;
    for (bool json : {false, true}) {
        FILE* f = std::fopen(platform::dataPath(json ? "diagnostics.json" : "diagnostics.txt").c_str(), "w");
        if (!f) return false;
        const std::string all = reportText(json);
        ok = std::fwrite(all.data(), 1, all.size(), f) == all.size() && ok;
        ok = std::fclose(f) == 0 && ok;
    }
    return ok;
}

// ---- What is seen --------------------------------------------------------------------------------------------------

void App::button(const Rect& r, const std::string& text, int id, bool strong, float a, bool focus) {
    const float radius = r.h / 2;
    if (strong) canvas_.round(r, radius, mix(accent_, kWhite, .22f).alpha(a), accent_.alpha(a));
    else canvas_.round(r, radius, Color{1, 1, 1, .13f * a}, Color{1, 1, 1, .08f * a});
    if (focus) this->focus(r, radius, a);
    canvas_.text(r.cx(), r.cy(), text, Font::Bold, 18, (strong ? Color{.03f, .07f, .12f, 1} : kWhite).alpha(a), Align::Center, r.w - 24);
    taps_.push_back({r, id});
}

void App::drawMuse(float a) {
    const Pair state = pairing_.state();
    const muse::Secrets kept = vault_.get();
    const bool paired = vault_.has(), token = !kept.sdkToken.empty(), code = !kept.bridgeCode.empty();
    const Rect left{40, 104, 470, 552}, right{534, 104, 706, 552};
    canvas_.glass(left, 28, a);
    canvas_.glass(right, 28, a);

    if (AvatarView* v = castView(characterOf(selected_).empty() ? "lumi" : characterOf(selected_))) v->draw(canvas_, left.cx(), left.y + 212, 170 / v->pack().scale, a);
    const muse::LinkInfo link = link_ ? link_->info() : muse::LinkInfo{};
    const bool open = session_.state() == muse::SessionState::Open;
    canvas_.text(left.cx(), left.y + 248, open && !link.museName.empty() ? link.museName : sessionText(), Font::Bold, 24, kWhite.alpha(a), Align::Center, left.w - 40);
    std::string below = open ? tr("Conectado con Muse", "Connected to Muse") : link.pairAgain ? tr("Hay que volver a emparejar", "Pair again") :
                        paired ? tr("Emparejado", "Paired") : tr("Aún no está emparejado", "Not paired yet");
    if (session_.state() == muse::SessionState::Waiting) below = format(tr("Nuevo intento en %.0f s", "Next try in %.0f s"), std::ceil(session_.secondsToRetry()));
    canvas_.text(left.cx(), left.y + 278, below, Font::Regular, 17, kMuted.alpha(a), Align::Center, left.w - 40);
    const char* const names[] = {state == Pair::Closed || state == Pair::Failed || state == Pair::Paired ? tr("Emparejar", "Pair") : tr("Cancelar", "Cancel"),
                                 token ? tr("Cambiar SDK token", "Change SDK token") : tr("Poner SDK token", "Set SDK token"), code ? tr("Cambiar código del puente", "Change bridge code") : tr("Código del puente", "Bridge code"), tr("Reintentar conexión", "Try to connect again"),
                                 forgetAsked_ ? tr("¿Seguro? Pulsa otra vez", "Sure? Press again") : tr("Olvidar emparejamiento", "Forget pairing")};
    for (int i = 0; i < 5; i++)
        button({left.x + 40, left.y + 302 + float(i) * 49, left.w - 80, 42}, names[i], kPair + i, i == (paired ? 3 : !token ? 1 : !code ? 2 : 0), i == 4 && !paired ? a * .45f : a, museRow_ == i);

    if (state == Pair::Prompt) {
        const float beat = .5f + .5f * float(std::sin(now_ * 4));
        canvas_.glow(right.cx(), right.y + 170, 200, 130, accent_.alpha((.25f + .2f * beat) * a));
        canvas_.text(right.cx(), right.y + 130, tr("Un teléfono quiere emparejarse", "A phone wants to pair"), Font::Bold, 30, kWhite.alpha(a), Align::Center);
        canvas_.text(right.cx(), right.y + 176, tr("Acepta solo si acabas de pedirlo tú en la app Muse.", "Accept only if you have just asked for it in the Muse app."), Font::Regular, 18, kMuted.alpha(a), Align::Center);
        canvas_.text(right.cx(), right.y + 212, pairing_.name(), Font::Bold, 18, accent_.alpha(a), Align::Center);
        button({right.cx() - 220, right.y + 270, 210, 58}, tr("A  Aceptar", "A  Accept"), kAccept, true, a);
        button({right.cx() + 10, right.y + 270, 210, 58}, tr("B  Rechazar", "B  Reject"), kReject, false, a);
        return drawHints({{"A", tr("Aceptar", "Accept")}, {"B", tr("Rechazar", "Reject")}}, a);
    }
    const bool busy = state != Pair::Closed && state != Pair::Failed && state != Pair::Paired;
    const bool bridge = busy && state != Pair::WaitingBridge;
    const bool own = pairing_.canNative() && config_.radio != Config::Radio::Bridge && config_.radioRefused != radioKey();
    std::string bridgeLine = !busy && own && !code ? tr("Elige «Emparejar»", "Choose “Pair”") : !code && !(busy && pairing_.native()) ? tr("Elige «Código del puente»", "Choose “Bridge code”") : !busy ? tr("Código guardado. Elige «Emparejar»", "Code saved. Choose “Pair”") :
                             pairing_.refused() && !bridge ? tr("Un puente tiene otro código: revisa el que has escrito", "A bridge has another code: check the one you typed") :
                             now_ - pairSince_ > 25 && !bridge ? tr("No aparece. ¿Está encendido y en esta misma red Wi-Fi?", "Not there. Is it on, and in this same Wi-Fi?") : tr("Buscando…", "Looking for it…");
    if (busy && pairing_.native()) bridgeLine = pairing_.alsoBridge() && bridge ? tr("Con el Bluetooth de la consola, y buscando también un puente", "With the console's own Bluetooth, and looking for a bridge too") : tr("Con el Bluetooth de la consola (experimental)", "With the console's own Bluetooth (experimental)");
    else if (busy && !pairing_.nativeWhy().empty() && !bridge) bridgeLine = tr("El de la consola no ha podido. Buscando un puente…", "The console's own could not. Looking for a bridge…");
    else if (bridge) {
        std::vector<std::string> said(1);
        for (char c : pairing_.bridge()) c == '|' ? said.push_back("") : said.back().push_back(c);
        bridgeLine = tr("Conectado", "Connected");
        if (said.size() >= 4) bridgeLine += "  ·  v" + said[0] + "  ·  " + said[1] + " dBm  ·  " + format("%.0f KB", std::atof(said[3].c_str()) / 1024) + (said.size() > 4 && said[4] == "brief" ? tr("  ·  olvidará el Wi-Fi", "  ·  it will forget the Wi-Fi") : "");
    }
    if (paired && !busy && state != Pair::Failed) return drawLink(right, link, a);
    struct Step {
        bool done, now;
        std::string title, text, more;
    };
    const Step shown[] = {
        {token, !token, "SDK token", tr("Créalo en gadgets.muse.ai › Account › SDK tokens.", "Create it at gadgets.muse.ai › Account › SDK tokens."),
         tr("O deja sdk_token.txt en /switch/MuseNX2/: se guarda cifrado y se borra.", "Or leave sdk_token.txt in /switch/MuseNX2/: it is kept encrypted and deleted.")},
        {bridge || paired, token && !paired && !bridge, pairing_.canNative() && config_.radio != Config::Radio::Bridge ? tr("Bluetooth: la consola o un puente", "Bluetooth: the console or a bridge") : tr("Puente Bluetooth", "Bluetooth bridge"),
         pairing_.canNative() && !code && config_.radio != Config::Radio::Bridge && config_.radioRefused != radioKey() ? tr("Primero prueba con la consola: ten los Joy-Con acoplados. Si no puede, un puente.", "It tries the console first: keep the Joy-Con attached. If it cannot, a bridge.") :
         code ? tr("Enciéndelo en la misma red: se encuentran solos. Solo para emparejar.", "Turn it on in the same network: they find each other. It is only for pairing.") :
                tr("Otro móvil Android con la app puente, un Mac, un Linux o una placa ESP32-S3.", "Another Android phone with the bridge app, a Mac, a Linux or an ESP32-S3 board."),
         bridgeLine},
        {paired, bridge, tr("App Muse del teléfono", "The phone's Muse app"),
         tr("Settings › Devices, con «Allow community devices» activado.", "Settings › Devices, with “Allow community devices” on."),
         busy ? tr("Elige ", "Choose ") + pairing_.name() : ""},
    };
    // Which bridge, and its steps one by one: the second card is turned with X or a finger.
    struct Way {
        const char *es, *en, *stepEs, *stepEn, *moreEs, *moreEn;
    };
    static const Way ways[] = {
        {"Otro móvil o tableta Android", "Another Android phone or tablet", "1. Instala MuseNX2-Bridge en otro (no el de la app Muse).  2. Ábrelo.", "1. Install MuseNX2-Bridge (not where the Muse app is).  2. Open it.", "3. Escribe aquí su código.  4. Toca Start allí y Emparejar aquí.", "3. Type its code here.  4. Touch Start there and Pair here."},
        {"Un Mac", "A Mac", "1. En Terminal, con el código del proyecto: python3 tools/mac_bridge.py", "1. In Terminal, with the project's code: python3 tools/mac_bridge.py", "2. Escribe aquí el código que muestra.  3. Emparejar.", "2. Type here the code that it shows.  3. Pair."},
        {"Un Linux con Bluetooth LE", "A Linux with Bluetooth LE", "1. Con el código del proyecto: sudo python3 tools/ble_bridge.py", "1. With the project's code: sudo python3 tools/ble_bridge.py", "2. Escribe aquí el código que muestra.  3. Emparejar.", "2. Type here the code that it shows.  3. Pair."},
        {"Una placa ESP32-S3", "An ESP32-S3 board", "1. Grábala con flash-bridge.  2. Únete a su Wi-Fi y abre http://192.168.4.1", "1. Write it with flash-bridge.  2. Join its Wi-Fi and open http://192.168.4.1", "3. Escribe aquí su código y elige Emparejar. Después no hace falta la placa.", "3. Type its code here and choose Pair. The board is not needed afterwards."},
    };
    Step steps[] = {shown[0], shown[1], shown[2]};
    if (way_ >= 0 && !busy && !paired) {
        const Way& w = ways[way_];
        steps[1].title = std::string(tr(w.es, w.en)) + "  ·  " + std::to_string(way_ + 1) + "/" + std::to_string(std::size(ways));
        steps[1].text = tr(w.stepEs, w.stepEn), steps[1].more = tr(w.moreEs, w.moreEn);
    }
    canvas_.text(right.x + 30, right.y + 40, tr("Conectar con Muse", "Connect to Muse"), Font::Bold, 23, kWhite.alpha(a));
    float y = right.y + 74;
    for (int i = 0; i < 3; i++) {
        const Step& s = steps[i];
        const Rect r{right.x + 18, y, right.w - 36, 122};
        canvas_.round(r, 20, Color{1, 1, 1, (s.now ? .11f : .045f) * a}, Color{1, 1, 1, (s.now ? .08f : .045f) * a});
        if (s.now) canvas_.outline(r, 20, 1.6f, accent_.alpha(.8f * a));
        if (i == 1 && !busy && !paired) taps_.push_back({r, kWays});
        const Color tone = s.done ? kMint : s.now ? accent_ : Color{.40f, .46f, .56f, 1};
        canvas_.ellipse(r.x + 38, r.y + 36, 17, 17, tone.alpha(a), tone.alpha(a));
        if (s.done) canvas_.stroke({{r.x + 30, r.y + 36}, {r.x + 36, r.y + 42}, {r.x + 47, r.y + 30}}, 3, Color{.03f, .07f, .12f, a}, Color{.03f, .07f, .12f, a});
        else canvas_.text(r.x + 38, r.y + 36, std::to_string(i + 1), Font::Bold, 17, Color{.03f, .07f, .12f, a}, Align::Center);
        canvas_.text(r.x + 70, r.y + 36, s.title, Font::Bold, 19, kWhite.alpha(a));
        canvas_.text(r.x + 70, r.y + 66, s.text, Font::Regular, 16, kMuted.alpha(a), Align::Left, r.w - 90);
        canvas_.text(r.x + 70, r.y + 92, s.more, i == 0 ? Font::Regular : Font::Bold, 16, (i == 0 ? kMuted : kWhite).alpha(a), Align::Left, r.w - 90);
        y += 132;
    }
    static const char* const es[] = {"Emparejamiento cerrado", "Esperando al puente…", "Esperando al teléfono…", "Emparejando…", "", "Comprobando con Muse…", "¡Emparejado!", "No se ha podido"};
    static const char* const en[] = {"Pairing closed", "Waiting for the bridge…", "Waiting for the phone…", "Pairing…", "", "Checking with Muse…", "Paired!", "It failed"};
    std::string line = tr(es[size_t(state)], en[size_t(state)]);
    if (!pairing_.detail().empty() && pairing_.detail() != "code") line += "  (" + pairing_.detail() + ")";
    canvas_.text(right.x + 30, right.y + 500, line, Font::Bold, 18, (busy ? accent_ : kMuted).alpha(a), Align::Left, right.w - 60);
    if (!link.step.empty()) canvas_.text(right.x + 30, right.y + 527, link.step, Font::Regular, 15, kMuted.alpha(a), Align::Left, right.w - 60);
    if (!busy && !paired) drawHints({{"A", tr("Elegir", "Choose")}, {"X", tr("Qué puente y cómo", "Which bridge, and how")}, {"B", tr("Habitaciones", "Rooms")}}, a);
    else drawHints({{"A", tr("Elegir", "Choose")}, {"B", tr("Habitaciones", "Rooms")}, {"L R", tr("Secciones", "Sections")}}, a);
}

// Paired, what matters is how far the link comes: each phase, the one where it is, and what was said there.
void App::drawLink(const Rect& right, const muse::LinkInfo& link, float a) {
    using P = muse::LinkPhase;
    const muse::Waker::View wake = waker_.view();
    const bool open = session_.state() == muse::SessionState::Open;
    const int at = !network_.up ? 0 : open ? 6 : link.phase == P::Rest ? 1 : link.phase <= P::Account ? 1 : link.phase == P::Edge ? 2 : link.phase == P::Secure ? 3 : 4;
    const muse::VoiceClient::Info v = voice_.info();
    const struct { const char* title; std::string text; } rows[] = {
        {tr("Red de la consola", "The console's network"), network_.up ? network_.wifi ? format("Wi-Fi %.0f/3", double(network_.bars)) : "LAN" : tr("Sin conexión", "Offline")},
        {tr("Tu cuenta", "Your account"), link.pairAgain ? tr("Muse no acepta las credenciales: empareja otra vez", "Muse does not take the credentials: pair again") : at > 1 ? tr("Credenciales aceptadas", "Credentials taken") : link.lastHttp ? "HTTP " + std::to_string(link.lastHttp) : tr("Comprobando…", "Checking…")},
        {tr("Tu Muse", "Your Muse"), at > 2 ? wake.woken ? format(tr("Despierto. Tardó %.0f s", "Awake. It took %.0f s"), wake.took) : tr("Despierto", "Awake")
                                     : wake.asleep ? wake.canWake ? format(tr("Dormido: se le está despertando, %.0f s", "Asleep: it is being woken, %.0f s"), wake.since) : tr("Dormido. Ábrelo en la app Muse", "Asleep. Open it in the Muse app") : ""},
        {tr("Enlace cifrado", "Encrypted link"), at > 3 ? link.tls.version + ", Noise XX" : ""},
        {tr("Registro en Muse", "Registered with Muse"), open ? link.museName.empty() ? tr("Hecho", "Done") : link.museName : ""},
        {tr("Conversación", "Conversation"), v.calls ? format(tr("Respuesta en %.0f ms", "Answer in %.0f ms"), std::max(0., v.replyMs)) + ", " + std::to_string(v.calls) + (v.calls == 1 ? tr(" llamada", " call") : tr(" llamadas", " calls")) : v.end != muse::VoiceClient::End::None ? talkEnd(v.end) : open ? tr("Lista. X en una habitación", "Ready. X in a room") : ""},
    };
    canvas_.text(right.x + 30, right.y + 40, tr("Conexión con Muse", "Link to Muse"), Font::Bold, 23, kWhite.alpha(a));
    for (int i = 0; i < 6; i++) {
        const bool done = i < at && !(i == 1 && link.pairAgain), now = i == at && !open;
        const float y = right.y + 88 + float(i) * 58;
        const Color tone = done ? kMint : now ? link.pairAgain || (wake.asleep && !wake.canWake) ? Color{1, .47f, .50f, 1} : accent_ : Color{.40f, .46f, .56f, 1};
        if (i < 5) canvas_.round({right.x + 47, y + 16, 2, 28}, 1, tone.alpha(.5f * a), tone.alpha(.5f * a));
        if (now) canvas_.glow(right.x + 48, y, 30, 30, tone.alpha((.25f + .25f * float(std::sin(now_ * 4))) * a));
        canvas_.ellipse(right.x + 48, y, 12, 12, tone.alpha(a), tone.alpha(a));
        if (done) canvas_.stroke({{right.x + 42, y}, {right.x + 46.5f, y + 4.5f}, {right.x + 54, y - 4}}, 2.4f, Color{.03f, .07f, .12f, a}, Color{.03f, .07f, .12f, a});
        canvas_.text(right.x + 78, y, rows[i].title, Font::Bold, 18, (i <= at ? kWhite : kMuted).alpha(a));
        canvas_.text(right.x + right.w - 30, y, rows[i].text, Font::Regular, 16, kMuted.alpha(a), Align::Right, 380);
    }
    canvas_.text(right.x + 30, right.y + 444, tr("Últimos pasos", "Last steps"), Font::Bold, 15, kMuted.alpha(a));
    const double now = net::monotonic();
    for (size_t k = 0; k < std::min<size_t>(3, link.journal.size()); k++) {
        const auto& [when, what] = link.journal[link.journal.size() - 1 - k];
        canvas_.text(right.x + 30, right.y + 470 + float(k) * 24, format(tr("hace %.0f s", "%.0f s ago"), now - when), Font::Regular, 14, kMuted.alpha(a * .8f));
        canvas_.text(right.x + 130, right.y + 470 + float(k) * 24, hideNetwork(what), Font::Regular, 14, kMuted.alpha(a), Align::Left, right.w - 160);
    }
    drawHints({{"A", tr("Elegir", "Choose")}, {"B", tr("Habitaciones", "Rooms")}, {"L R", tr("Secciones", "Sections")}}, a);
}

void App::wizardNext(int step) {
    wizardAt_ = now_;
    wizard_ = std::max(0, wizard_ + step);
    if (wizard_ < kSteps) return;
    wizard_ = -1;
    screenAt_ = introEndAt_ = now_;
    config_.setupDone = true;
    saveConfig();
}

void App::drawWizard() {
    const float a = ease(float((now_ - std::max(wizardAt_, introEndAt_)) / .35)), rise = (1 - a) * 18;
    sky_.draw(canvas_, skyTime_, .95f, .22f, kMint);
    const Rect r{190, 92 + rise, 900, 520};
    canvas_.round(r, 34, Color{.06f, .09f, .17f, .90f * a}, Color{.04f, .06f, .13f, .93f * a});
    canvas_.outline(r, 34, 1.4f, Color{1, 1, 1, .12f * a});
    static const avatar::State faces[] = {avatar::State::Idle, avatar::State::Connecting, avatar::State::Listening, avatar::State::Speaking};
    const avatar::Behaviour& b = avatar_.behaviour(faces[wizard_]);
    drawLumi(canvas_, r.x + 190, r.y + 235, 250, {b.r, b.g, b.b, b.energy, 1, wizard_ == 3 ? .4f : 0}, faces[wizard_], now_, a);

    const std::string ip = platform::localAddress();
    const bool token = !vault_.get().sdkToken.empty();
    std::string title;
    std::vector<std::string> lines;
    if (wizard_ == 0) {
        title = tr("Bienvenido a MuseNX2", "Welcome to MuseNX2");
        lines = {tr("Habitaciones animadas para tu Switch 2.", "Animated rooms for your Switch 2."), tr("Toca una para verla a pantalla completa;", "Touch one to see it at full screen;"),
                 tr("B vuelve, y a los lados están las demás.", "B goes back, and the others are to the sides.")};
    } else if (wizard_ == 1) {
        title = tr("Red", "Network");
        lines = {network_.up ? std::string(tr("Conectada", "Connected")) + (ip.empty() ? "" : "  ·  " + ip) : std::string(tr("Sin conexión", "Offline")),
                 tr("Las habitaciones funcionan sin red.", "The rooms work with no network."), tr("Solo hace falta para hablar con Muse.", "It is only needed to talk to Muse.")};
    } else if (wizard_ == 2) {
        title = "Muse";
        lines = {tr("Para conectar necesitas un SDK token, que se crea en", "To connect you need an SDK token, from"), "gadgets.muse.ai › Account › SDK tokens",
                 token ? tr("Ya hay uno guardado.", "There is one saved already.") : tr("Pulsa Y para ponerlo, o déjalo para luego.", "Press Y to set it, or leave it for later.")};
    } else {
        title = tr("Todo listo", "All set");
        lines = {tr("En «Muse» se empareja con tu teléfono;", "“Muse” is where it pairs with your phone;"), tr("después, X en una habitación para hablar.", "then, X in a room to talk."),
                 tr("«Diagnóstico» revisa la consola entera.", "“Diagnostics” checks the whole console.")};
    }
    const float x = r.x + 390;
    canvas_.text(x, r.y + 130, title, Font::Bold, 36, kWhite.alpha(a));
    for (size_t i = 0; i < lines.size(); i++) canvas_.text(x, r.y + 196 + float(i) * 34, lines[i], Font::Regular, 20, kMuted.alpha(a), Align::Left, 480);
    if (wizard_ == 0) button({x, r.y + 316, 230, 48}, config_.language == Language::Spanish ? "X  English" : "X  Español", kRows, false, a);
    if (wizard_ == 2) button({x, r.y + 316, 280, 48}, tr("Y  Poner SDK token", "Y  Set SDK token"), kToken, false, a);
    button({r.x + r.w - 240, r.y + r.h - 84, 200, 54}, wizard_ == kSteps - 1 ? tr("A  Empezar", "A  Start") : tr("A  Siguiente", "A  Next"), kWizard, true, a);
    for (int i = 0; i < kSteps; i++) {
        const Color c = i == wizard_ ? kMint : Color{1, 1, 1, .25f};
        canvas_.round({r.x + 44 + float(i) * 22, r.y + r.h - 60, i == wizard_ ? 18.f : 8.f, 8}, 4, c.alpha(a), c.alpha(a));
    }
    drawHints({{"A", tr("Siguiente", "Next")}, {"B", tr("Atrás", "Back")}, {"+", tr("Saltar", "Skip")}}, a);
}
}  // namespace mnx::ui
