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
constexpr int kPages = 4;
using Pair = muse::Pairing::State;

const char kGuide[] =
    "# MuseNX2\n\nA Nintendo Switch 2 that shows animated rooms. Its owner chooses a room by touch or with the controllers, and the "
    "avatar in it changes with the state of the conversation.\n\n## What you can do\n\n- `rooms.list`: the rooms, and which one is chosen.\n"
    "- `rooms.show`: shows one at full screen, by its `id`.\n- `rooms.home`: goes back to the list of rooms.\n"
    "- `device.status`: version, room, network and battery.\n\n## Limits\n\nIt has no voice conversation yet, it does not record, and it only "
    "answers while the application is open.\n";
}  // namespace

std::unique_ptr<muse::Transport> App::connectWith(std::unique_ptr<muse::Transport> given, bool live) {
    if (given || !live) return given;
    auto real = std::make_unique<muse::WifiTransport>(vault_, trust_, [this] { return commands_.describe("MuseNX2", MUSENX2_VERSION); });
    link_ = real.get();
    return real;
}

// The transport's thread reads the list: it is complete before the session starts, and does not change after.
void App::addCommands() {
    commands_.setGuide(kGuide);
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
        return std::string();
    });
}

void App::updateMuse() {
    pairing_.update();
    promptBefore_ = pairing_.promptShown();
    if (!touching_) promptPress_ = promptBefore_;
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
    if (pairing_.state() != Pair::Closed) return say(tr("Cierra antes el emparejamiento", "Close the pairing first"));
    runChecks();
    if (!checkup_.start(views_.empty() ? "" : views_[size_t(selected_)]->room().clip("loop", false))) return;
    checking_ = true;
    // The microphone opens for two seconds and is measured: only then, and the header shows it.
    checkMic_ = microphone_.state() != audio::Microphone::State::Recording;
    checkMicAt_ = now_;
    if (checkMic_) microphone_.start();
    say(tr("Prueba completa: unos 20 segundos", "Full test: about 20 seconds"));
}

void App::updateCheckup() {
    if (!checking_) return;
    if (checkMic_ && now_ - checkMicAt_ > 2) {
        updateReport();  // with what it has measured
        microphone_.stop();
        checkMic_ = false;
    }
    checkup_.collect(report_);
    if (checkup_.running() || checkMic_) return;
    checkup_.collect(report_);
    checking_ = false;
    say(saveReport() ? tr("Prueba terminada: diagnostics.txt guardado", "Test finished: diagnostics.txt saved") : tr("No se ha podido guardar", "It could not be saved"));
}

bool App::saveReport() {
    updateReport();
    FILE* f = std::fopen(platform::dataPath("diagnostics.txt").c_str(), "w");
    if (!f) return false;
    std::fprintf(f, "%s %s (%s)\n%s, firmware %s\navailable %d, unsupported %d, pending %d, error %d\n\n%s\n", MUSENX2_NAME, MUSENX2_VERSION, MUSENX2_RELEASE,
                 platform::name(), platform::firmware().c_str(), report_.count(diag::Status::Available), report_.count(diag::Status::Unsupported),
                 report_.count(diag::Status::Pending), report_.count(diag::Status::Error), report_.text().c_str());
    for (const auto& v : views_) {
        const media::Player* p = v->player();
        if (!p) continue;
        const auto s = p->stats();
        std::fprintf(f, "room %s: %s, decoded %llu, shown %llu, dropped %llu, loops %llu, slips %llu, %.2f ms (worst %.1f), %.1f MB, opens %d%s%s\n",
                     v->room().id.c_str(), p->info().decoder, (unsigned long long)s.decoded, (unsigned long long)s.presented, (unsigned long long)s.dropped,
                     (unsigned long long)s.loops, (unsigned long long)s.slips, s.decodeMs, s.worstMs, double(s.bytes) / 1048576, s.opens,
                     p->fallbackReason().empty() ? "" : ", fallback: ", p->fallbackReason().c_str());
    }
    for (const std::string& p : catalog_.problems) std::fprintf(f, "room not loaded: %s\n", p.c_str());
    std::fprintf(f, "events dropped %u, hardware decoder failures %d\n", unsigned(bus_.dropped()), media::hardwareFailures());
    return std::fclose(f) == 0;
}

// ---- What is seen --------------------------------------------------------------------------------------------------

void App::button(const Rect& r, const std::string& text, int id, bool strong, float a, bool focus) {
    const float radius = r.h / 2;
    if (strong) canvas_.round(r, radius, mix(accent_, kWhite, .22f).alpha(a), accent_.alpha(a));
    else canvas_.round(r, radius, Color{1, 1, 1, .13f * a}, Color{1, 1, 1, .08f * a});
    if (focus) canvas_.outline({r.x - 3, r.y - 3, r.w + 6, r.h + 6}, radius + 3, 2, kWhite.alpha(.9f * a));
    canvas_.text(r.cx(), r.cy(), text, Font::Bold, 18, (strong ? Color{.03f, .07f, .12f, 1} : kWhite).alpha(a), Align::Center, r.w - 24);
    taps_.push_back({r, id});
}

void App::drawStats() {
    const RoomView& v = *views_[size_t(fullRoom_)];
    const media::Player* p = v.player();
    if (!p) return;
    const auto s = p->stats();
    const auto i = p->info();
    char line[4][120];
    std::snprintf(line[0], sizeof line[0], "%.0f fps   %.1f ms", double(fps_), double(frameWorstShown_));
    std::snprintf(line[1], sizeof line[1], "%s   %dx%d @ %.0f", i.decoder, i.width, i.height, i.fps);
    std::snprintf(line[2], sizeof line[2], tr("Decodificar %.1f ms (peor %.0f)   cola %d", "Decode %.1f ms (worst %.0f)   queue %d"), s.decodeMs, s.worstMs, int(s.queued));
    std::snprintf(line[3], sizeof line[3], tr("Saltadas %llu   vueltas %llu   %.1f MB", "Dropped %llu   loops %llu   %.1f MB"), (unsigned long long)s.dropped,
                  (unsigned long long)s.loops, double(s.bytes) / 1048576);
    const Rect r{30, 88, 400, 112};
    canvas_.round(r, 18, kPanel, kPanel);
    for (int k = 0; k < 4; k++) canvas_.text(r.x + 20, r.y + 22 + float(k) * 23, line[k], k ? Font::Regular : Font::Bold, 15, k ? kMuted : kWhite, Align::Left, r.w - 36);
}

void App::drawMuse(float a) {
    const Pair state = pairing_.state();
    const bool paired = vault_.has(), token = !vault_.get().sdkToken.empty();
    const Rect left{40, 104, 470, 552}, right{534, 104, 706, 552};
    canvas_.round(left, 28, kPanel.alpha(a), kPanel.alpha(a * .85f));
    canvas_.round(right, 28, kPanel.alpha(a), kPanel.alpha(a * .85f));

    drawLumi(canvas_, left.cx(), left.y + 126, 170, avatar_.look(), avatar_.state(), now_, a);
    const muse::LinkInfo link = link_ ? link_->info() : muse::LinkInfo{};
    const bool open = session_.state() == muse::SessionState::Open;
    canvas_.text(left.cx(), left.y + 248, open && !link.museName.empty() ? link.museName : sessionText(), Font::Bold, 24, kWhite.alpha(a), Align::Center, left.w - 40);
    std::string below = open ? tr("Conectado con Muse", "Connected to Muse") : link.pairAgain ? tr("Hay que volver a emparejar", "Pair again") :
                        paired ? tr("Emparejado", "Paired") : tr("Aún no está emparejado", "Not paired yet");
    if (session_.state() == muse::SessionState::Waiting) below = format(tr("Nuevo intento en %.0f s", "Next try in %.0f s"), std::ceil(session_.secondsToRetry()));
    canvas_.text(left.cx(), left.y + 278, below, Font::Regular, 17, kMuted.alpha(a), Align::Center, left.w - 40);
    const char* const names[] = {state == Pair::Closed || state == Pair::Failed || state == Pair::Paired ? tr("Emparejar", "Pair") : tr("Cancelar", "Cancel"),
                                 token ? tr("Cambiar SDK token", "Change SDK token") : tr("Poner SDK token", "Set SDK token"), tr("Reintentar conexión", "Try to connect again"),
                                 forgetAsked_ ? tr("¿Seguro? Pulsa otra vez", "Sure? Press again") : tr("Olvidar emparejamiento", "Forget pairing")};
    for (int i = 0; i < 4; i++)
        button({left.x + 40, left.y + 312 + float(i) * 57, left.w - 80, 46}, names[i], kPair + i, i == (token ? 0 : 1), i == 3 && !paired ? a * .45f : a, museRow_ == i);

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
    const std::string address = platform::localAddress();
    struct Step {
        bool done, now;
        std::string title, text, more;
    };
    const Step steps[] = {
        {token, !token, "SDK token", tr("Créalo en gadgets.muse.ai › Account › SDK tokens.", "Create it at gadgets.muse.ai › Account › SDK tokens."),
         tr("O deja sdk_token.txt en /switch/MuseNX2/: se guarda cifrado y se borra.", "Or leave sdk_token.txt in /switch/MuseNX2/: it is kept encrypted and deleted.")},
        {bridge || paired, busy && !bridge, tr("Puente Bluetooth", "Bluetooth bridge"),
         tr("La consola no puede anunciarse por Bluetooth. Lo hace un Linux con Bluetooth:", "The console cannot announce itself over Bluetooth. A Linux with Bluetooth does:"),
         "sudo python3 tools/ble_bridge.py " + (address.empty() ? "IP" : address)},
        {paired, bridge, tr("App Muse del teléfono", "The phone's Muse app"),
         tr("Settings › Devices, con «Allow community devices» activado.", "Settings › Devices, with “Allow community devices” on."),
         busy ? tr("Elige ", "Choose ") + pairing_.name() : ""},
    };
    canvas_.text(right.x + 30, right.y + 40, tr("Conectar con Muse", "Connect to Muse"), Font::Bold, 23, kWhite.alpha(a));
    float y = right.y + 74;
    for (int i = 0; i < 3; i++) {
        const Step& s = steps[i];
        const Rect r{right.x + 18, y, right.w - 36, 122};
        canvas_.round(r, 20, Color{1, 1, 1, (s.now ? .11f : .045f) * a}, Color{1, 1, 1, (s.now ? .08f : .045f) * a});
        if (s.now) canvas_.outline(r, 20, 1.6f, accent_.alpha(.8f * a));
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
    if (!pairing_.detail().empty()) line += "  (" + pairing_.detail() + ")";
    canvas_.text(right.x + 30, right.y + 500, line, Font::Bold, 18, (busy ? accent_ : kMuted).alpha(a), Align::Left, right.w - 60);
    if (!link.step.empty()) canvas_.text(right.x + 30, right.y + 527, link.step, Font::Regular, 15, kMuted.alpha(a), Align::Left, right.w - 60);
    drawHints({{"A", tr("Elegir", "Choose")}, {"B", tr("Habitaciones", "Rooms")}, {"L R", tr("Secciones", "Sections")}}, a);
}

void App::wizardNext(int step) {
    wizardAt_ = now_;
    wizard_ = std::max(0, wizard_ + step);
    if (wizard_ < kPages) return;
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
                 tr("Las habitaciones funcionan sin red.", "The rooms work with no network."), tr("Solo hace falta para hablar con Muse.", "It is only needed to reach Muse.")};
    } else if (wizard_ == 2) {
        title = "Muse";
        lines = {tr("Para conectar necesitas un SDK token, que se crea en", "To connect you need an SDK token, from"), "gadgets.muse.ai › Account › SDK tokens",
                 token ? tr("Ya hay uno guardado.", "There is one saved already.") : tr("Pulsa Y para ponerlo, o déjalo para luego.", "Press Y to set it, or leave it for later.")};
    } else {
        title = tr("Todo listo", "All set");
        lines = {tr("En «Muse» se empareja con tu teléfono.", "“Muse” is where it pairs with your phone."), tr("En «Diagnóstico», la prueba completa revisa", "In “Diagnostics”, the full test checks"),
                 tr("la consola y guarda el resultado.", "the console and saves the result.")};
    }
    const float x = r.x + 390;
    canvas_.text(x, r.y + 130, title, Font::Bold, 36, kWhite.alpha(a));
    for (size_t i = 0; i < lines.size(); i++) canvas_.text(x, r.y + 196 + float(i) * 34, lines[i], Font::Regular, 20, kMuted.alpha(a), Align::Left, 480);
    if (wizard_ == 0) button({x, r.y + 316, 230, 48}, config_.language == Language::Spanish ? "X  English" : "X  Español", kRows, false, a);
    if (wizard_ == 2) button({x, r.y + 316, 280, 48}, tr("Y  Poner SDK token", "Y  Set SDK token"), kToken, false, a);
    button({r.x + r.w - 240, r.y + r.h - 84, 200, 54}, wizard_ == kPages - 1 ? tr("A  Empezar", "A  Start") : tr("A  Siguiente", "A  Next"), kWizard, true, a);
    for (int i = 0; i < kPages; i++) {
        const Color c = i == wizard_ ? kMint : Color{1, 1, 1, .25f};
        canvas_.round({r.x + 44 + float(i) * 22, r.y + r.h - 60, i == wizard_ ? 18.f : 8.f, 8}, 4, c.alpha(a), c.alpha(a));
    }
    drawHints({{"A", tr("Siguiente", "Next")}, {"B", tr("Atrás", "Back")}, {"+", tr("Saltar", "Skip")}}, a);
}
}  // namespace mnx::ui
