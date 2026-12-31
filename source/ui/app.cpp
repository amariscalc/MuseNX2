// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/app.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>

#include <sys/stat.h>

#include <mbedtls/version.h>

extern "C" {
#include <libavutil/avutil.h>
}

#include "core/log.h"
#include "core/zip.h"
#include "core/version.h"
#include "diagnostics/advice.h"
#include "muse/link_setup.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr float kBudgetMs = 14;                    // of the 16.7 that 60 pictures a second leave
constexpr size_t kBudgetBytes = 320u << 20;        // rooms and characters together
constexpr double kIntro = 2.3, kIntroOut = .75;
constexpr float kFullTime = .38f;
constexpr float kStep = 1280;  // from one room to the next: each one is the whole screen
constexpr float kDragStart = 14;
constexpr float kRoomSound = .45f;  // the chosen room, seen as a card; whole at full screen
constexpr int kDiagRows = 10, kSettingRows = 7;
// The settings, by groups; the numbers are changeSetting()'s.
const std::vector<int> kGroupRows[] = {{0, 1, 2, 3, 37, 38, 14, 28, 20, 40, 9}, {4, 30, 31, 29, 25, 5, 36, 26, 6, 15, 22, 34, 21, 17, 18}, {27, 33, 39, 32, 10, 12, 11, 19, 7, 8}, {23, 13, 16, 24, 35}};
constexpr int kGroupCount = 4;

int random100(int salt) {
    uint8_t b[2] = {uint8_t(salt), 0};
    platform::randomBytes(b, 2);
    return (b[0] << 8 | b[1]) % 101;
}

}  // namespace

App::App(SDL_Renderer* renderer, const Clock& clock, std::unique_ptr<muse::Transport> transport,
         std::unique_ptr<audio::CaptureDevice> microphone, bool live, Guard* guard)
    : renderer_(renderer), clock_(clock), guard_(guard), safe_(guard && guard->safe()), canvas_(renderer), sky_(renderer),
      config_(Config::load(platform::dataPath("config.ini"))), avatar_(clock),
      vault_(platform::dataPath("vault.bin")),
      session_(connectWith(std::move(transport), live), clock, bus_, [] { return random100(1) / 100.0; }),
      pairing_(vault_, trust_, clock), avatarSync_(platform::dataPath("avatars/muse"), clock), microphone_(std::move(microphone), clock), voice_(vault_, trust_, output_.voice()), decoderTest_(clock), checkup_(clock, trust_), weather_(trust_), start_(clock.now()), accent_(kMint) {
    voice_.setWaker(&waker_);
    logf("%s %s (%s) by %s on %s, firmware %s", MUSENX2_NAME, MUSENX2_VERSION, MUSENX2_RELEASE, MUSENX2_AUTHOR,
         platform::name(), platform::firmware().c_str());
    media::PictureLoader::shared = &loader_;
    settingRows_ = kGroupRows[0];
    bool fonts = canvas_.loadFont(Font::Regular, platform::assetPath("fonts/Figtree-Medium.ttf"));
    fonts = canvas_.loadFont(Font::Bold, platform::assetPath("fonts/Figtree-Bold.ttf")) && fonts;
    fonts = canvas_.loadFont(Font::Light, platform::assetPath("fonts/Figtree-Light.ttf")) && fonts;
    if (!fonts) logf("fonts missing in the assets");

    if (!net::Trust::load(platform::assetPath("certs/ca.pem"), trust_)) logf("the trusted roots are missing: no connection will be made");
    bool found = false;
    if (!vault_.importSdkToken(platform::dataPath("sdk_token.txt"), found)) say(tr("sdk_token.txt no tiene un token válido", "sdk_token.txt has no valid token"));
    else if (found) say(tr("Token guardado y sdk_token.txt borrado", "Token saved and sdk_token.txt deleted"));

    catalog_.scan(platform::assetPath("rooms"), false);
    mark("the user's rooms");
    if (!safe_) catalog_.scan(platform::dataPath("rooms"), true);
    catalog_.settle();
    ::mkdir(platform::dataPath("avatars").c_str(), 0777);
    mark("the user's characters");
    loadCast();
    mark("rooms");
    for (const std::string& p : catalog_.problems) logf("room not loaded: %s", p.c_str());
    std::stable_sort(catalog_.rooms.begin(), catalog_.rooms.end(), [&](const rooms::Room& a, const rooms::Room& b) {
        auto liked = [&](const rooms::Room& r) { auto i = config_.rooms.find(r.id); return i != config_.rooms.end() && i->second.favourite; };
        return liked(a) && !liked(b);
    });
    for (const rooms::Room& room : catalog_.rooms) views_.push_back(std::make_unique<RoomView>(room, clock_, hardware()));
    selected_ = std::max(0, catalog_.find(config_.lastRoom));
    scroll_ = float(selected_);

    bus_.subscribe([this](const Event& e) { handleEvent(e); });
    avatar_.onChange([this](avatar::State from, avatar::State to) {
        logf("avatar: %s -> %s%s", avatar::Machine::name(from), avatar::Machine::name(to), avatar_.previewing() ? " (preview)" : "");
        if (config_.sound && !avatar_.quiet()) output_.play(avatar_.behaviour(to).cue);
        bus_.post({EventType::AvatarChanged, int(to), ""});
    });

    mark("audio");
    std::string error;
    if (output_.open(error)) report_.set("audio_out", diag::Status::Pending, "48 kHz");
    else {
        report_.set("audio_out", diag::Status::Error, error);
        logf("audio: %s", error.c_str());
    }
    output_.setVolume(config_.sound ? float(config_.volume) / 100 : 0);
    output_.setVoiceVolume(float(config_.voiceVolume) / 100);
    useMicrophone();
    output_.voice().setTone(config_.voiceTone);
    intro_ = config_.intro;
    if (!intro_) introEndAt_ = 0;
    if (!config_.setupDone) wizard_ = 0;
    addCommands();
    usePersonality();
    session_.setPaired(vault_.has());
    chatPaired_ = vault_.has();
    loadChat();
    agenda_.load(platform::dataPath("agenda.json"));
    mark("system");
    // Without it a call waits for the network instead of spending its tries.
    voice_.setOnline(true);
    updateSystem();
    runChecks();
    learnFromLastStart();
    if (safe_) intro_ = false, introEndAt_ = 0;
    if (!safe_) pairing_.setNative(muse::makeGattPort(), [this](const std::string& what) { mark(what.empty() ? what : "radio: " + what); });
    mark("first pictures");
}

App::~App() {
    auto step = [&](const char* what) { if (closing_) closing_->step(what); };
    step("conversation");
    voice_.hangUp();
    saveChat(true);
    output_.setEcho(nullptr);
    output_.setRoom(nullptr);
    step("microphone");
    microphone_.stop();
    step("speaker");  // before the rooms: nobody reads their sound any more
    output_.close();
    step("weather");
    weather_.stop();
    step("pairing");
    if (announcer_) SDL_WaitThread(announcer_, nullptr);
    pairing_.close();
    step("tests and copies");
    if (importer_) SDL_WaitThread(importer_, nullptr);
    checkup_.stop();
    media::PictureLoader::shared = nullptr;
    step("characters");
    castViews_.clear();
    step("rooms");
    views_.clear();
    for (auto& [id, t] : liveThumbs_)
        if (t.texture) SDL_DestroyTexture(t.texture);
    for (auto& [id, t] : previews_)
        if (t) SDL_DestroyTexture(t);
    for (auto& [id, t] : thingPictures_)
        if (t) SDL_DestroyTexture(t);
    step("connection");
}

media::Clip::DecoderFactory App::hardware() const {
    if (safe_) return {};
    // Automatic is the hardware only where its test has passed, with this same version.
    const bool proved = config_.decoder == DecoderChoice::Automatic && config_.hardwareProved == MUSENX2_VERSION;
    if (config_.decoder != DecoderChoice::Hardware && !proved) return {};
    return media::makeRoomHardwareDecoder;
}

Color App::accent() const {
    if (views_.empty()) return kMint;
    const rooms::Room& r = views_[size_t(selected_)]->room();
    return {r.r, r.g, r.b, 1};
}

void App::say(const std::string& text) {
    toast_ = text;
    toastAt_ = now_;
}

// ---- What happens --------------------------------------------------------------------------------------------------

void App::handleEvent(const Event& e) {
    using avatar::Trigger;
    // During a conversation the avatar is the conversation's: the control link may come and go behind it.
    if (talking_ && e.type != EventType::Error) return;
    switch (e.type) {
        case EventType::NetworkUp:
            if (avatar_.state() == avatar::State::Disconnected) avatar_.apply(Trigger::Reset);
            break;
        case EventType::NetworkDown: avatar_.apply(Trigger::LinkLost); break;
        case EventType::SessionChanged:
            switch (muse::SessionState(e.value)) {
                case muse::SessionState::Connecting: avatar_.apply(Trigger::ConnectStarted); break;
                case muse::SessionState::Open:
                    avatar_.apply(Trigger::Connected);
                    express("wave");
                    break;
                case muse::SessionState::Waiting:
                case muse::SessionState::Offline: avatar_.apply(Trigger::LinkLost); break;
                default: break;
            }
            break;
        case EventType::Error:
            logf("error: %s", e.text.c_str());
            avatar_.apply(Trigger::Failed);
            express("sad", 3);
            break;
        default: break;
    }
}

void App::go(Screen screen) {
    if (screen == screen_) return;
    editing_ = false;
    forgetAsked_ = shareAsked_ = announceAsked_ = false;
    if (screen_ == Screen::Avatar) {
        if (!talking_ && microphone_.state() == audio::Microphone::State::Recording) toggleMicrophone();
        avatar_.endPreview();
    }
    slideDir_ = int(screen) > int(screen_) ? 1 : -1;
    screen_ = screen;
    screenAt_ = now_;
    if (screen == Screen::Diagnostics) reportAt_ = -10;
}

void App::choose(int index) {
    if (views_.empty()) return;
    selected_ = std::clamp(index, 0, int(views_.size()) - 1);
}

void App::openRoom(int index) {
    if (views_.empty()) return;
    choose(index);
    if (!views_[size_t(selected_)]->visible()) return;  // no picture yet: there is nothing to make bigger
    full_ = true;
    fullRoom_ = selected_;
    hudAt_ = now_;
}

void App::closeRoom() {
    if (companion_) setCompanion(false);
    full_ = false;
}

void App::leaveIntro() {
    if (!intro_) return;
    intro_ = false;
    introEndAt_ = screenAt_ = now_;
}

void App::toggleMicrophone() {
    if (talking_) return say(tr("El micrófono está en la conversación", "The microphone is in the conversation"));
    if (checking_) return;
    if (microphone_.state() == audio::Microphone::State::Recording) {
        microphone_.stop();
        avatar_.endPreview();
        return;
    }
    using State = audio::Microphone::State;
    switch (microphone_.start()) {
        case State::Recording: avatar_.preview(avatar::State::Listening); break;
        case State::NoDevice: say(tr("No hay ningún micrófono", "There is no microphone")); break;
        default: say(std::string(tr("El micrófono ha fallado: ", "The microphone failed: ")) + microphone_.error());
    }
    updateReport();
}

void App::saveConfig() {
    if (!config_.save(platform::dataPath("config.ini")))
        say(tr("No se ha podido guardar la configuración", "The settings could not be saved"));
}

// Each profile keeps its own rooms, characters, personality and settings. The pairing is the console's, and is shared.
void App::nextProfile(int step) {
    const std::string folder = platform::dataPath("profiles");
    ::mkdir(folder.c_str(), 0777);
    std::vector<std::string> all{""};
    for (const std::string& f : listFolder(folder, false))
        if (f.size() > 4 && f.compare(f.size() - 4, 4, ".ini") == 0 && f != "main.ini") all.push_back(f.substr(0, f.size() - 4));
    size_t at = 0;
    for (size_t i = 0; i < all.size(); i++)
        if (all[i] == config_.profile) at = i;
    std::string to;
    if (step > 0 && at + 1 == all.size()) {  // after the last one, a new one
        if (!platform::askText(tr("Nombre del perfil nuevo", "Name of the new profile"), 20, to) || to.empty()) to = "";
        else if (!plainName(to) || to == "main") return say(tr("Usa letras, números y guiones", "Use letters, digits and hyphens"));
    } else to = all[(at + size_t(step + int(all.size()))) % all.size()];
    if (to == config_.profile) return;
    saveConfig();
    auto file = [&](const std::string& p) { return folder + "/" + (p.empty() ? "main" : p) + ".ini"; };
    if (!config_.save(file(config_.profile))) return say(tr("No se ha podido guardar", "It could not be saved"));
    if (isFile(file(to))) {
        const Config was = config_;
        config_ = Config::load(file(to));
        config_.setupDone = true, config_.hardwareProved = was.hardwareProved, config_.museSeen = was.museSeen;  // the console's
    }
    config_.profile = to;
    output_.setVolume(config_.sound ? float(config_.volume) / 100 : 0);
    output_.setVoiceVolume(float(config_.voiceVolume) / 100);
    output_.voice().setTone(config_.voiceTone);
    usePersonality();
    if (const int i = catalog_.find(config_.lastRoom); i >= 0) choose(i);
    saveConfig();
    say(std::string(tr("Perfil: ", "Profile: ")) + (to.empty() ? tr("Principal", "Main") : to));
}

// The way that its owner wants the microphone. In the settings it opens for a few seconds, with its sign, to see its level.
void App::useMicrophone() {
    static const float times[] = {0, .5f, 1, 2, 4};
    gain_.setFixed(times[size_t(config_.micGain)]);
    gain_.reset();
    microphone_.choose(config_.micName);
    if (screen_ != Screen::Settings || talking_ || companion_) return;
    microphone_.stop();
    vad_.reset();
    if (microphone_.start() == audio::Microphone::State::Recording) micTest_ = now_ + 8;
    else say(tr("El micrófono no se abre", "The microphone does not open"));
}

void App::testMicrophone() {
    if (micTest_ < 0) return;
    if (now_ > micTest_ || screen_ != Screen::Settings || talking_ || suspended_ || microphone_.state() != audio::Microphone::State::Recording) {
        if (!talking_) microphone_.stop();
        micTest_ = -1;
        return;
    }
    heard_.resize(microphone_.pcm().available());
    heard_.resize(microphone_.pcm().read(heard_.data(), heard_.size()));
    vad_.add(heard_.data(), heard_.size(), audio::Microphone::kRate);
    gain_.run(heard_, vad_.voice(), audio::Microphone::kRate);
    double sum = 0;
    for (int16_t s : heard_) sum += double(s) * s;
    if (!heard_.empty()) micLevel_ = std::max(float(std::sqrt(sum / double(heard_.size())) / 32768), micLevel_ * .82f);
}

void App::changeSetting(int row, int step) {
    auto turn = [](bool& b) { b = !b; };
    if (row != 13) shareAsked_ = false;
    switch (row) {
        case 0: config_.language = config_.language == Language::Spanish ? Language::English : Language::Spanish; break;
        case 1: turn(config_.sound); break;
        case 2: config_.volume = std::clamp(config_.volume + 10 * step, 0, 100); break;
        case 3: config_.voiceVolume = std::clamp(config_.voiceVolume + 10 * step, 0, 100); break;
        case 4: config_.talk = config_.talk == TalkMode::Open ? TalkMode::PushToTalk : TalkMode::Open; break;
        case 5:
            turn(config_.talkOver);
            if (config_.talkOver) say(tr("Experimental: con auriculares va mejor", "Experimental: it does better with headphones"));
            else if (talking_) say(tr("Se aplicará en la próxima conversación", "It applies in the next conversation"));
            break;
        case 6: turn(config_.captions); break;
        case 7: turn(config_.immersive); break;
        case 8: turn(config_.movingSky); break;
        case 9: turn(config_.intro); break;
        case 10: config_.monitor = (config_.monitor + step + 3) % 3; break;
        case 11:
            config_.decoder = DecoderChoice((int(config_.decoder) + step + 3) % 3);
            say(tr("Se aplicará al volver a abrir MuseNX2", "It applies the next time MuseNX2 opens"));
            break;
        case 12:
            config_.videos = (config_.videos + step + 4) % 4;
            atOnce_ = 3;
            break;
        case 16: turn(config_.demo); break;
        case 17: {
            static const int all[] = {30, 45, 90, 180, 600};
            int at = 1;
            for (int i = 0; i < 5; i++)
                if (config_.hush == all[i]) at = i;
            config_.hush = all[(at + step + 5) % 5];
            break;
        }
        case 18: config_.longest = config_.longest + 5 * step > 60 ? 5 : config_.longest + 5 * step < 5 ? 60 : config_.longest + 5 * step; break;
        case 19: config_.sleepFps = config_.sleepFps ? 0 : 30; break;
        case 20: return nextProfile(step);
        case 21: turn(config_.companion); break;
        case 22:
            turn(config_.companionListens);
            listenFailed_ = false;
            if (config_.companionListens) say(tr("En Companion el micrófono estará abierto, con su luz roja", "In Companion the microphone will be open, with its red light"));
            break;
        case 23:
            if (!pairing_.canNative()) return say(tr("Este equipo no tiene la radio: un puente", "This machine has no such radio: a bridge"));
            config_.radio = Config::Radio((int(config_.radio) + step + 3) % 3);
            config_.radioRefused.clear();  // asking for it is another chance
            say(config_.radio == Config::Radio::Automatic ? tr("Primero la consola (experimental) y, si no puede, un puente", "The console first (experimental) and, if it cannot, a bridge")
                : config_.radio == Config::Radio::Console ? tr("Solo la consola; un puente, si ella no puede", "Only the console; a bridge, if it cannot") : tr("Siempre con un puente", "Always with a bridge"));
            break;
        case 25:
            turn(config_.bargeIn);
            if (config_.bargeIn) say(tr("Habla encima de Muse y se callará. Con el altavoz muy alto puede fallar", "Speak over Muse and it stops. With a very loud speaker it may fail"));
            break;
        case 26: config_.quiet = Config::Quiet((int(config_.quiet) + step + 3) % 3); break;
        case 27:
            config_.pace = Config::Pace((int(config_.pace) + step + 3) % 3);
            pace_.reset();
            atOnce_ = 3;
            break;
        case 32: turn(config_.liveCamera); break;
        case 35: return startBench();
        case 39: turn(config_.wander); break;
        case 40: turn(config_.routines); break;
        case 36:
            turn(config_.keepChat);
            if (!config_.keepChat) std::remove(platform::dataPath("chat.bin").c_str());
            else chatSaved_ = 0;
            break;
        case 37: config_.roomVolume = std::clamp(config_.roomVolume + step * 10, 0, 100); break;
        case 38: config_.ambienceVolume = std::clamp(config_.ambienceVolume + step * 10, 0, 100); break;
        case 34: turn(config_.nightDim); break;
        case 33: config_.paceDock = (config_.paceDock + step + 4) % 4; pace_.reset(); break;
        case 30:
            config_.micGain = (config_.micGain + step + 5) % 5;
            useMicrophone();
            break;
        case 31: {
            micNames_ = microphone_.names();
            micNames_.insert(micNames_.begin(), "");
            if (micNames_.size() < 3) return say(tr("La consola solo ofrece un micrófono", "The console offers one microphone only"));
            const size_t at = size_t(std::find(micNames_.begin(), micNames_.end(), config_.micName) - micNames_.begin()) % micNames_.size();
            config_.micName = micNames_[(at + size_t(step + int(micNames_.size()))) % micNames_.size()];
            useMicrophone();
            break;
        }
        case 29:
            config_.voiceTone = config_.voiceTone + step > 8 ? -6 : config_.voiceTone + step < -6 ? 8 : config_.voiceTone + step;
            output_.voice().setTone(config_.voiceTone);
            break;
        case 28:
            if (!config_.weather) return askPlace();
            config_.weather = false, config_.place.clear(), config_.latitude = config_.longitude = 0;
            break;
        case 24:
            if (guard_) guard_->nextSafe();
            return say(tr("La próxima vez abrirá en modo seguro", "The next time it opens in safe mode"));
        case 14: turn(config_.ambience); break;
        case 15: turn(config_.touchTalk); break;
        case 13:  // not kept: it is asked for each time
            if (shareNetwork_) {
                shareNetwork_ = false;
            } else if (!shareAsked_) {
                shareAsked_ = true;
                return say(tr("El informe llevará tu IP local y el id del dispositivo. Pulsa otra vez", "The report will have your local IP and the device's id. Press again"));
            } else {
                shareNetwork_ = true;
                shareAsked_ = false;
            }
            return;
        default: return;
    }
    output_.setVolume(config_.sound ? float(config_.volume) / 100 : 0);
    output_.setVoiceVolume(float(config_.voiceVolume) / 100);
    output_.voice().setTone(config_.voiceTone);
    saveConfig();
}

Config::Room App::prefs(int index) const {
    if (index < 0 || index >= int(views_.size())) return {};
    auto i = config_.rooms.find(views_[size_t(index)]->room().id);
    return i == config_.rooms.end() ? Config::Room() : i->second;
}

void App::setPrefs(int index, const Config::Room& p) {
    if (index < 0 || index >= int(views_.size())) return;
    config_.rooms[views_[size_t(index)]->room().id] = p;
    saveConfig();
}

void App::act(int id) {
    if (actChat(id) || actCreator(id) || actStudio(id) || actMotion(id) || actDesk(id)) return;
    if (id >= kStrip && id < kStrip + 400) return id - kStrip == selected_ ? openRoom(selected_) : choose(id - kStrip);
    if (id >= kGroups && id < kGroups + kGroupCount) return setSettingGroup(id - kGroups);
    if (id >= kAreas && id < kAreas + 10) {
        const auto all = diag::areas(report_);
        areaAt_ = std::min(id - kAreas, int(all.size()) - 1);
        diagPage_ = 1, diagTop_ = 0;
        for (size_t i = 0; i < report_.items().size() && !all[size_t(areaAt_)].first.empty(); i++)
            if (report_.items()[i].id == all[size_t(areaAt_)].first) diagTop_ = int(i);
        return;
    }
    if (id >= kRows && id < kRows + 100) {
        setting_ = id - kRows;
        return changeSetting(setting_, (config_.volume >= 100 && setting_ == 2) || (config_.voiceVolume >= 100 && setting_ == 3) ? -10 : 1);
    }
    if (id >= kStatesId && id < kStatesId + avatar::kStates) {
        preview_ = id - kStatesId;
        if (!talking_ && microphone_.state() == audio::Microphone::State::Recording) microphone_.stop();
        return avatar_.preview(avatar::State(preview_));
    }
    if (id >= kBooks) {
        const auto list = shelf();
        shelfAt_ = id - kBooks;
        if (shelfAt_ >= int(list.size())) return;
        const int i = list[size_t(shelfAt_)];
        choose(i);
        scroll_ = float(i);
        go(Screen::Rooms);
        wantOpen_ = i;  // its video may still have to open
        wantAt_ = now_;
        return;
    }
    if (id >= kCast) {
        castAt_ = std::min(id - kCast, int(castOrder_.size()) - 1);
        return chooseCharacter(castOrder_[size_t(castAt_)]);
    }
    if (id >= kShelfThing && id < kCast) return putThing(id - kShelfThing);
    if (id >= kPersona) {
        const auto list = personalities();
        personaAt_ = std::min(id - kPersona, int(list.size()) - 1);
        config_.personality = list[size_t(personaAt_)].id;
        usePersonality();
        saveConfig();
        return say(tr("Muse la leerá en la guía del dispositivo", "Muse will read it in the device's guide"));
    }
    if (id >= kThing) return editRow_ = id - kThing, changeThing(editRow_, 1);
    if (id >= kEdit) {
        const auto order = editRows();
        editRow_ = int(std::find(order.begin(), order.end(), id - kEdit) - order.begin());
        return changeDraft(id - kEdit, 1);
    }
    if (id >= kShelf) return shelf_ = id - kShelf, void(shelfAt_ = 0);
    if (id >= kPlace) return placeRow_ = (id - kPlace) / 2, movePlace(placeRow_, (id - kPlace) % 2 ? 1.f : -1.f);
    if (id >= kPages) {
        if (castPage_ == 1) avatar_.endPreview();
        if (id == kPages + 5 && castPage_ != 5) studioYaw_ = .6f;  // a step is seen better from a side
        castPage_ = id - kPages;
        return;
    }
    if (id >= kCards && id < kCards + 100) return openRoom(id - kCards);
    if (id >= kTabs && id < kTabs + kScreens) return go(Screen(id - kTabs));
    switch (id) {
        case kBack: return closeRoom();
        case kMic: return toggleMicrophone();
        case kTalk: return toggleTalk();
        case kMute: return handleTalk(Button::Minus);
        case kCut:
            if (config_.talk == TalkMode::Open && output_.voice().speaking()) voice_.interrupt();
            return;
        case kAnnounce: return announce();
        case kScope:
            onlyHere_ = !onlyHere_;
            return say(onlyHere_ ? tr("Lo que elijas será solo para esta habitación", "What you choose will be for this room only") : tr("Lo que elijas será para todas", "What you choose will be for every room"));
        case kImport: return startImport();
        case kTell: return tellPersonality();
        case kNew:
            if (!resumeDraft()) startEditor(selected_);
            return;
        case kRefresh: return refreshMuse();
        case kExport: {
            const std::string who = castOrder_[size_t(castAt_)];
            const int i = cast_.find(who);
            if (i < 0) return;
            if (who == "muse") return say(tr("El aspecto de tu Muse es de Meta y no se exporta", "Your Muse's look belongs to Meta and is not taken out"));
            return exportFolder(cast_.packs[size_t(i)].path, who);
        }
        case kEndPreview: return avatar_.endPreview();
        case kUndo: return stepBack(false);
        case kRedo: return stepBack(true);
        case kEditRoom:
        case kEditThings: return onThings_ = id == kEditThings, void(editRow_ = 0);
        case kAddThing: return addThing();
        case kRemoveThing: return removeThing();
        case kChecks: return startCheckup();
        case kPair:
            if (pairing_.state() == muse::Pairing::State::Closed || pairing_.state() == muse::Pairing::State::Failed || pairing_.state() == muse::Pairing::State::Paired) {
                std::string error;
                if (vault_.get().sdkToken.empty()) return say(tr("Primero hace falta el SDK token", "The SDK token comes first"));
                pairing_.wantNative(pairing_.canNative() && !safe_ && (config_.radio == Config::Radio::Console || (config_.radio == Config::Radio::Automatic && config_.radioRefused != radioKey())), config_.radio == Config::Radio::Console);
                if (!pairing_.open(error)) say(error);
            } else {
                pairing_.close();
            }
            return;
        case kWays: way_ = way_ == 3 ? -1 : way_ + 1; return;
        case kToken: return enterToken();
        case kCode: return enterBridgeCode();
        case kRetry:
            session_.retryNow();
            return say(sessionText());
        case kForget:
            if (!vault_.has()) return;
            if (!forgetAsked_) {
                forgetAsked_ = true;
                return say(tr("Pulsa otra vez para olvidar el emparejamiento", "Press again to forget the pairing"));
            }
            forgetAsked_ = false;
            vault_.erase();
            lastThread_.clear();
            session_.setPaired(false);
            if (avatarSync_.update(nullptr, false, false)) loadCast();
            return say(tr("Emparejamiento borrado", "Pairing deleted"));
        case kAccept:
            if (!pairing_.accept(promptPress_)) say(tr("Vuelve a pulsar", "Press again"));
            return;
        case kReject: return pairing_.reject();
        case kCompanionOut: return setCompanion(false);
        case kQuickMute:
            chipAt_ = now_, muted_ = !muted_;
            return say(muted_ ? tr("Micrófono cerrado", "Microphone closed") : tr("Micrófono abierto", "Microphone open"));
        case kQuickLess:
        case kQuickMore: return chipAt_ = now_, changeSetting(2, id == kQuickMore ? 1 : -1);
        case kQuickRoom: return chipAt_ = now_, nextRoom(1);
        case kQuickSettings: return setCompanion(false), closeRoom(), go(Screen::Settings);
        case kHomeTalk: return handleButton(Button::X);
        case kHomeBefore: return choose(selected_ - 1);
        case kHomeNext: return choose(selected_ + 1);
        case kHomeChat: return openChat(true);
        case kHomeMake: return startCreator(selected_);
        case kHomeHeart: return handleButton(Button::Y);
        case kHomeSound: return handleButton(Button::Minus);
        case kDiagPage: return void(diagPage_ ^= 1);
        case kWizard: return wizardNext(1);
        case kTestSoft:
        case kTestHard: {
            if (views_.empty()) return;
            if (views_[size_t(selected_)]->live()) return say(tr("Elige antes una habitación con vídeo", "Choose a room with a video first"));
            if (talking_) return say(tr("Termina antes la conversación", "End the conversation first"));
            testHardware_ = id == kTestHard;
            media::Clip::DecoderFactory factory;
            if (testHardware_) factory = media::makeHardwareDecoder;
            if (testHardware_ && !media::makeHardwareDecoder()) return say(tr("Este equipo no lo tiene", "This machine has none"));
            testReported_ = false;
            decoderTest_.start(views_[size_t(selected_)]->room().clip("loop", false), factory);
            return;
        }
        case kSave: {
            const bool ok = saveReport();
            return say(ok ? platform::dataPath("diagnostics.txt") : tr("No se ha podido guardar", "It could not be saved"));
        }
        default: break;
    }
}

void App::handleButton(Button b) {
    if (bench_ >= 0) return b == Button::B ? endBench(false) : void();
    awakeAt_ = now_;
    if (intro_) return leaveIntro();
    if (!ringing_.empty()) return ringing_.clear();  // any button, wherever one is
    if (wizard_ >= 0) {
        if (b == Button::A || b == Button::Right) wizardNext(1);
        if (b == Button::B || b == Button::Left) wizardNext(-1);
        if (b == Button::Y && wizard_ == 2) enterToken();
        if (b == Button::X && wizard_ == 0) changeSetting(0, 1);
        if (b == Button::Plus) wizardNext(9);
        return;
    }
    if (full_) {
        if (handleCreator(b) || handleDesk(b) || handleChat(b)) return;
        if (b == Button::Down) return openDesk(true);
        if (b == Button::Up || (b == Button::Minus && !talking_)) return openChat(true);
        if (b == Button::Plus) return setCompanion(!companion_);
        if (companion_) {
            if (b == Button::B) return setCompanion(false);
            if (b != Button::X && !(talking_ && (b == Button::A || b == Button::Minus))) return void(chipAt_ = now_);
        }
        if (b == Button::B) return closeRoom();
        if (b == Button::X) toggleTalk();
        if (talking_ && (b == Button::A || b == Button::Minus)) return handleTalk(b);
        if (b == Button::Left || b == Button::Right) nextRoom(b == Button::Right ? 1 : -1);
        if (b == Button::Y) {
            config_.monitor = (config_.monitor + 1) % 3;
            saveConfig();
        }
        hudAt_ = now_;
        return;
    }
    if (talking_ && b == Button::X && screen_ != Screen::Diagnostics) return toggleTalk();  // it can always be ended
    if (editing_) return handleEditor(b);
    if (b == Button::Plus && screen_ != Screen::Library) {
        running_ = false;
        return;
    }
    if (b == Button::L) return go(Screen((int(screen_) + kScreens - 1) % kScreens));
    if (b == Button::R) return go(Screen((int(screen_) + 1) % kScreens));
    const bool asked = screen_ == Screen::Muse && pairing_.state() == muse::Pairing::State::Prompt;
    if (b == Button::B && screen_ != Screen::Rooms && !asked) return go(Screen::Rooms);
    const int side = b == Button::Right ? 1 : b == Button::Left ? -1 : 0, down = b == Button::Down ? 1 : b == Button::Up ? -1 : 0;
    switch (screen_) {
        case Screen::Rooms:
            if (side || down) choose(selected_ + (side ? side : down));
            if (b == Button::A) openRoom(selected_);
            if (b == Button::X) {
                openRoom(selected_);
                toggleTalk();
            }
            if (b == Button::Y || b == Button::Minus) {
                Config::Room p = prefs(selected_);
                if (b == Button::Y) p.favourite = !p.favourite;
                else p.sound = !p.sound;
                setPrefs(selected_, p);
                say(b == Button::Y ? (p.favourite ? tr("Favorita: saldrá la primera", "Favourite: it will come first") : tr("Ya no es favorita", "No longer a favourite"))
                                   : (p.sound ? tr("Esta habitación suena", "This room sounds") : tr("Esta habitación, en silencio", "This room is silent")));
            }
            break;
        case Screen::Library: handleLibrary(b); break;
        case Screen::Avatar: handleAvatars(b); break;
        case Screen::Muse:
            if (pairing_.state() == muse::Pairing::State::Prompt) {
                if (b == Button::A) act(kAccept);
                if (b == Button::B || b == Button::X) act(kReject);
                break;
            }
            if (down || side) museRow_ = (museRow_ + (down ? down : side) + 5) % 5;
            if (b == Button::A) act(kPair + museRow_);
            if (b == Button::X && (pairing_.state() == muse::Pairing::State::Closed || pairing_.state() == muse::Pairing::State::Failed) && !vault_.has()) act(kWays);
            break;
        case Screen::Diagnostics:
            if (down && !diagPage_) areaAt_ = std::clamp(areaAt_ + down, 0, 6);
            else if (down) diagTop_ = std::clamp(diagTop_ + down, 0, std::max(0, int(report_.items().size()) - kDiagRows));
            if (b == Button::A) act(kChecks);
            if (b == Button::X) act(kTestSoft);
            if (b == Button::Y) act(kTestHard);
            if (b == Button::Minus) act(kSave);
            if (b == Button::Right) act(kAnnounce);
            if (b == Button::Left) act(kDiagPage);
            break;
        case Screen::Settings:
            if (down) {
                const int n = int(settingRows_.size()), at = int(std::find(settingRows_.begin(), settingRows_.end(), setting_) - settingRows_.begin());
                setting_ = settingRows_[size_t((at + down + n) % n)];
            }
            if (b == Button::X) setSettingGroup((settingGroup_ + 1) % kGroupCount);
            if (b == Button::Y) setSettingGroup((settingGroup_ + kGroupCount - 1) % kGroupCount);
            if (side) changeSetting(setting_, side);
            if (b == Button::A) act(kRows + setting_);
            break;
    }
}

void App::handleTouch(const Touch& t) {
    if (creating_ && full_ && touchCreator(t)) return;
    if (t.kind == Touch::Kind::Down) {
        touching_ = true;
        dragged_ = held_ = false;
        touchAt_ = now_;
        awakeAt_ = asleep_ ? awakeAt_ : now_;
        dragCast_ = editing_ && kEditStage.has(t.x, t.y);
        if (dragCast_) grab(t.x, t.y);
        touchX_ = lastX_ = t.x;
        touchY_ = lastY_ = t.y;
        dragFrom_ = scroll_;
        dragSpeed_ = 0, dragTime_ = now_;
        promptPress_ = promptBefore_;
        touches_++;
        // The middle of the conversation's panel is a button to hold.
        if (full_ && talking_ && config_.talk == TalkMode::PushToTalk && !muted_)
            for (const Tap& tap : taps_)
                if (tap.id == kCut && tap.area.has(t.x, t.y)) {
                    holdTouch_ = true;
                    if (output_.voice().speaking()) voice_.interrupt();
                }
        return;
    }
    if (t.kind == Touch::Kind::Up) holdTouch_ = false;
    if (!touching_) return;
    if (!dragged_ && std::hypot(t.x - touchX_, t.y - touchY_) > kDragStart) dragged_ = true;
    if (dragCast_ && dragged_) {
        carry(t.x, t.y);
    }
    // A finger that comes in from the left edge goes back, as B does.
    if (dragged_ && !dragCast_ && touchX_ < 26 && t.x - touchX_ > 130 && std::fabs(t.y - touchY_) < 90 && !intro_ && wizard_ < 0) {
        touching_ = false;
        return handleButton(Button::B);
    }
    const bool lists = dragged_ && !full_ && !intro_ && wizard_ < 0 && !editing_ && (screen_ == Screen::Diagnostics || screen_ == Screen::Settings || screen_ == Screen::Library);
    if (lists) {
        const double passed = std::max(.004, now_ - dragTime_);
        dragSpeed_ += ((lastDragY_ - t.y) / float(passed) - dragSpeed_) * .5f;
        dragTime_ = now_;
        if (t.kind == Touch::Kind::Up && std::fabs(dragSpeed_) > 500) fling(dragSpeed_);
    }
    lastDragY_ = t.y;
    if (dragged_ && !intro_ && !full_ && wizard_ < 0 && screen_ == Screen::Rooms && !views_.empty()) {
        scroll_ = std::clamp(dragFrom_ - (t.x - touchX_) / kStep, -.35f, float(views_.size()) - .65f);
        // A quick flick is enough for the next room.
        const float moved = scroll_ - dragFrom_;
        choose(int(std::lround(dragFrom_ + (std::fabs(moved) > .10f ? (moved > 0 ? std::ceil(moved) : std::floor(moved)) : 0.f))));
    }
    if (chatOpen_ && full_ && touchX_ > 700) {  // the finger is on what has been said
        if (dragged_) chatScroll_ = chatShown_ = std::max(0.f, chatScroll_ + t.y - lastY_), lastY_ = t.y;
        if (dragged_ && t.kind == Touch::Kind::Up) touching_ = false;
        if (dragged_) return;
    }
    if (dragged_ && full_ && !chatOpen_ && !desk_ && !creating_ && fullAt_ >= 1 && std::fabs(t.x - touchX_) > 110) {  // one room for each swipe
        nextRoom(t.x < touchX_ ? 1 : -1);
        touching_ = false;
        return;
    }
    if (dragged_ && screen_ == Screen::Avatar && castPage_ >= 4 && !full_ && touchX_ < 600) studioYaw_ += (t.x - lastX_) * .010f, studioPitch_ = std::clamp(studioPitch_ + (t.y - lastY_) * .006f, -.45f, 1.1f), lastX_ = t.x, lastY_ = t.y;
    if (dragged_ && screen_ == Screen::Library && !editing_ && std::fabs(t.y - lastY_) > 90) {
        shelfAt_ = std::clamp(shelfAt_ + (t.y < lastY_ ? 4 : -4), 0, std::max(0, int(shelf().size()) - 1));
        lastY_ = t.y;
    }
    if (dragged_ && screen_ == Screen::Diagnostics && diagPage_ && std::fabs(t.y - lastY_) > 42) {
        diagTop_ = std::clamp(diagTop_ + (t.y < lastY_ ? 1 : -1), 0, std::max(0, int(report_.items().size()) - kDiagRows));
        lastY_ = t.y;
    }
    if (dragged_ && screen_ == Screen::Settings && std::fabs(t.y - lastY_) > 42) {
        const int at = int(std::find(settingRows_.begin(), settingRows_.end(), setting_) - settingRows_.begin());
        setting_ = settingRows_[size_t(std::clamp(at + (t.y < lastY_ ? 1 : -1), 0, int(settingRows_.size()) - 1))];
        lastY_ = t.y;
    }
    if (t.kind != Touch::Kind::Up) return;
    touching_ = false;
    if (dragged_ || held_) return;
    if (intro_) return leaveIntro();
    const bool called = full_ && now_ - hudAt_ > 3.2;
    // What is on top goes first; then the character, and then the things of a room that is drawn.
    for (size_t i = taps_.size(); i-- > 0;)
        if (taps_[i].area.has(t.x, t.y) && !(full_ && taps_[i].id >= kTabs && taps_[i].id < kStatesId)) {
            if (full_) hudAt_ = now_;
            return act(taps_[i].id);
        }
    if (creating_ && full_) return;
    if (full_ && fullAt_ >= 1) {
        if (touchCharacter(castView(characterOf(fullRoom_)), t.x, t.y)) return;
        const bool out = companion_ && now_ - chipAt_ < 3;
        if (companion_) chipAt_ = now_;  // a finger that is not on the character also asks for the way out
        {  // what its owner has put there
            RoomView& v = *views_[size_t(fullRoom_)];
            const SDL_FPoint o = v.place(cameraRect(), 0, 0), e = v.place(cameraRect(), 1, 1);
            const std::string did = v.props().touch(v.props().hit((t.x - o.x) / (e.x - o.x), (t.y - o.y) / (e.y - o.y)));
            if (!did.empty()) {
                if (config_.sound) output_.ring();
                if (did == "wave") express("wave");
                if (did == "talk") toggleTalk();
                if (did == "weather") v.nextWeather();
                if (did == "sound") {
                    Config::Room p = prefs(fullRoom_);
                    p.sound = !p.sound;
                    setPrefs(fullRoom_, p);
                }
                return;
            }
        }
        if (LiveScene* live = views_[size_t(fullRoom_)]->live()) {
            const SDL_FPoint o = views_[size_t(fullRoom_)]->place(cameraRect(), 0, 0), e = views_[size_t(fullRoom_)]->place(cameraRect(), 1, 1);
            const std::string what = live->touch((t.x - o.x) / (e.x - o.x), (t.y - o.y) / (e.y - o.y));
            if (!what.empty()) {
                if (config_.sound) output_.ring();
                if (what == "window") views_[size_t(fullRoom_)]->nextWeather();
                if (what == "door" || what == "thunder") express("surprised");
                if (what == "chime" || what == "flowers" || what == "fire") express("happy");
                if (AvatarView* v = castView(characterOf(fullRoom_))) v->lookAt((t.x - v->bounds().cx()) / 400, (t.y - v->bounds().cy()) / 300);
                return;
            }
        }
        if (out) chipAt_ = -10;  // and touching nothing takes it away
    } else if (screen_ == Screen::Avatar && placing_) {
        AvatarView* v = castView(characterOf(selected_));
        if (v && t.x < 610 && v->placeLips(t.x, t.y)) keepLips(*v), saveConfig();
        return;
    } else if (screen_ == Screen::Avatar && castPage_ != 3) {
        const std::string mine = characterOf(selected_);
        if (touchCharacter(castView(mine.empty() ? config_.avatar : mine), t.x, t.y)) return;
    }
    if (companion_) return;
    if (full_) hudAt_ = called || !config_.immersive ? now_ : -10;  // the next touch takes the controls away again
}

// ---- What moves ----------------------------------------------------------------------------------------------------

void App::updateSystem() {
    if (now_ - systemAt_ < 2) return;
    systemAt_ = now_;
    if (const bool dock = platform::docked(); dock != docked_) docked_ = dock, pace_.reset();
    network_ = platform::network();
    if (network_.known && network_.up != wasUp_) {
        wasUp_ = network_.up;
        bus_.post({network_.up ? EventType::NetworkUp : EventType::NetworkDown, 0, ""});
        session_.setNetwork(network_.up);
    }
    voice_.setOnline(!network_.known || network_.up);
    battery_ = platform::battery(charging_);
    const std::time_t t = std::time(nullptr);
    if (const std::tm* local = std::localtime(&t)) hour_ = local->tm_hour, hourNow_ = local->tm_hour + local->tm_min / 60.;
    if (fakeHour_ >= 0) hour_ = int(hourNow_ = fakeHour_);
}

// How many videos may play at once: what the user says, or fewer and fewer while the pictures do not keep up.
int App::videosAtOnce() {
    if (safe_ || profile() == Config::Pace::Saver) return 1;
    if (config_.videos) return config_.videos;
    const bool slow = fps_ < 45 && screen_ == Screen::Rooms && !full_ && !intro_ && wizard_ < 0 && !suspended_;
    if (!slow) slowSince_ = -1;
    else if (slowSince_ < 0) slowSince_ = now_;
    else if (now_ - slowSince_ > 3 && atOnce_ > 1) {
        atOnce_--;
        slowSince_ = now_;
        logf("rooms: %.0f fps, %d videos at once", double(fps_), atOnce_);
    }
    return atOnce_;
}

void App::updateRooms() {
    const int most = videosAtOnce();
    const rooms::Sky sky = outside();
    // The room that the library has under its mark comes alive after a moment.
    const std::vector<int> books = screen_ == Screen::Library && !editing_ ? shelf() : std::vector<int>();
    const int book = !books.empty() && shelfAt_ < int(books.size()) ? books[size_t(shelfAt_)] : -1;
    if (book != shelfWas_) shelfWas_ = book, shelfSince_ = now_;
    const bool alive = book >= 0 && now_ - shelfSince_ > .45;
    // With little memory (an applet), the videos of the states open when they are needed, and not before.
    uint64_t used = 0, total = 0;
    const bool roomy = !platform::memory(used, total) || total - std::min(used, total) > 400ull << 20;
    for (int i = 0; i < int(views_.size()); i++) {
        RoomView& v = *views_[size_t(i)];
        v.setHour(hourNow_);
        v.setSky(sky);
        const float away = std::fabs(float(i) - scroll_);
        const bool near = away < (most >= 2 ? .985f : .5f) || i == selected_;
        // Under the full screen the other rooms are not seen, and in the other screens none is.
        const bool sliding = i == slideFrom_ && now_ - slideAt_ < kSlide;
        const bool seen = !suspended_ && wizard_ < 0 && ((fullAt_ >= 1 ? i == fullRoom_ || sliding : near) || (i == selected_ && screen_ == Screen::Avatar && castPage_ == 3) || (alive && i == book));
        const bool night = rooms::isNight(int(v.hour()));
        const bool next = std::abs(i - selected_) <= 1;  // ready before it is needed
        const bool wanted = seen || next;
        const bool states = i == selected_ && !v.room().drawnAvatar && !v.live();
        if (wanted) {
            // The state changes the room that is chosen; the others go on with their usual loop.
            const std::string clip = i == selected_ && !once_.empty() ? once_ : states ? asleep_ ? "sleep" : avatar_.behaviour(avatar_.state()).clip : "loop";
            v.setClip(clip, night);
        }
        v.setPlaying(seen);
        if (states && v.visible() && roomy)
            for (const char* name : {"listen", "think", "speak", "connect"}) v.preload(name, night);
        else if (!seen) v.release(std::abs(i - selected_) > 2);
        v.update(renderer_);
    }
    media::Player* heard = nullptr;
    if (!views_.empty() && !suspended_ && (screen_ == Screen::Rooms || fullAt_ > 0) && prefs(selected_).sound) heard = views_[size_t(selected_)]->player();
    output_.setRoom(heard, (kRoomSound + (1 - kRoomSound) * fullAt_) * float(config_.roomVolume) / 100);
    const bool there = !views_.empty() && !suspended_ && wizard_ < 0 && !intro_ && (screen_ == Screen::Rooms || fullAt_ > 0) && prefs(selected_).sound && config_.ambience;
    if (there) {
        const rooms::Room& q = views_[size_t(selected_)]->room();
        const Place p = placeOf(selected_, cameraRect());
        output_.setPlace((q.ambienceX - .5f) * 1.6f + cameraX_ * .12f, (p.x - 640) / 640 * .5f);
    }
    output_.setAmbience(there ? views_[size_t(selected_)]->room().ambience != "none" ? views_[size_t(selected_)]->room().ambience : "" : "", (kRoomSound + (1 - kRoomSound) * fullAt_) * float(config_.ambienceVolume) / 100, rooms::isNight(int(views_.empty() ? hour_ : views_[size_t(selected_)]->hour())));
}

void App::runChecks() {
    platform::describe(report_);
    std::string detail;
    const bool ok = muse::LinkSetup::selfTest(detail);
    report_.set("link_setup", ok ? diag::Status::Available : diag::Status::Error, detail + " (self-test)");
    {
        const std::time_t t = std::time(nullptr);
        const std::tm* utc = std::gmtime(&t);
        const int year = utc ? utc->tm_year + 1900 : 0;  // the certificates have dates
        char text[40] = "";
        if (utc) std::strftime(text, sizeof text, "%Y-%m-%d %H:%M UTC", utc);
        report_.set("clock", year >= 2026 ? diag::Status::Available : diag::Status::Error, text);
    }
    report_.set("roots", trust_.roots.empty() ? diag::Status::Error : diag::Status::Available, std::to_string(trust_.roots.size() / 1024) + " KB");
    report_.set("vault", vault_.damaged() ? diag::Status::Error : diag::Status::Available, vault_.damaged() ? "it does not open here" : "AES-256-GCM");
    uint8_t random[16];
    report_.set("random", platform::randomBytes(random, sizeof random) ? diag::Status::Available : diag::Status::Error, "");
    const std::string probe = platform::dataPath("write-test");
    FILE* f = std::fopen(probe.c_str(), "w");
    const bool wrote = f && std::fputs("ok", f) >= 0;
    if (f) std::fclose(f);
    std::remove(probe.c_str());
    report_.set("storage", wrote ? diag::Status::Available : diag::Status::Error, platform::dataPath(""));
    updateReport();
}

void App::updateReport() {
    using diag::Status;
    reportAt_ = now_;
    SDL_RendererInfo info{};
    int w = 0, h = 0;
    SDL_GetRendererInfo(renderer_, &info);
    SDL_GetRendererOutputSize(renderer_, &w, &h);
    report_.set("display", Status::Available, std::string(info.name ? info.name : "?") + ", " + std::to_string(w) + "x" +
                                                  std::to_string(h) + format(", %.0f fps, %.1f ms", fps_, double(frameWorstShown_)));
    if (!views_.empty()) {
        const RoomView& v = *views_[size_t(selected_)];
        if (v.live()) {
            report_.set("room", Status::Available, tr("dibujada, sin vídeo", "drawn, with no video"));
            report_.set("room_decoder", Status::Unsupported, tr("no hace falta", "not needed"));
        } else if (const media::Player* p = v.player()) {
            const auto s = p->stats();
            const auto i = p->info();
            const Status status = p->state() == media::Player::State::Failed ? Status::Error : s.presented > 30 ? Status::Available : Status::Pending;
            report_.set("room", status, p->state() == media::Player::State::Failed ? p->error() :
                        std::to_string(i.width) + "x" + std::to_string(i.height) + format("@%.0f, %.1f ms", i.fps, s.decodeMs) + ", " +
                        std::to_string(s.presented) + tr(" imágenes, ", " pictures, ") + std::to_string(s.dropped) +
                        tr(" saltadas, ", " dropped, ") + std::to_string(s.loops) + tr(" vueltas", " loops"));
            report_.set("room_decoder", s.presented ? Status::Available : Status::Pending,
                        std::string(i.decoder) + (p->fallbackReason().empty() ? "" : " <- " + p->fallbackReason()));
        }
    } else {
        report_.set("room", Status::Error, tr("sin habitaciones", "no rooms"));
    }
    const auto test = decoderTest_.result();
    if (!testReported_ && (test.state == diag::DecoderTest::State::Passed || test.state == diag::DecoderTest::State::Failed)) {
        testReported_ = true;
        const bool ok = test.state == diag::DecoderTest::State::Passed;
        report_.set(testHardware_ ? "decoder_hw" : "decoder_sw", ok ? Status::Available : Status::Error,
                    ok ? std::to_string(test.frames) + format(" frames, %.2f ms", test.milliseconds) : test.error);
    }
    size_t bytes = 0, players = 0;
    for (const auto& v : views_) {
        bytes += v->bytes();
        players += v->players();
    }
    {
        size_t cast = 0;
        for (const auto& [id, v] : castViews_) cast += v.view->bytes();
        const std::string who = characterOf(selected_);
        AvatarView* v = who.empty() ? nullptr : castView(who);
        report_.set("avatar", !v ? Status::Pending : v->error().empty() ? Status::Available : Status::Error, who + (v && !v->error().empty() ? ": " + v->error() : "") + format(", %.1f MB, %.0f characters here", double(cast) / 1048576, double(cast_.packs.size())));
        if (v && v->model() && *v->model()->stage())
            report_.set("engine_3d", Status::Available, std::string(v->model()->stage()) + format(", %.0f triangles, %.1f ms", double(v->model()->triangles()), v->model()->ms()));
        report_.set("avatar_muse", cast_.find("muse") >= 0 ? Status::Available : Status::Pending, avatarSync_.state());
    }
    report_.set("video_memory", Status::Available, format("%.1f MB, %.0f players", double(bytes) / 1048576, double(players)));
    SDL_version sdl;
    SDL_GetVersion(&sdl);
    report_.set("libraries", Status::Available, "SDL " + std::to_string(sdl.major) + "." + std::to_string(sdl.minor) + "." + std::to_string(sdl.patch) + ", FFmpeg " + av_version_info() + ", Mbed TLS " MBEDTLS_VERSION_STRING);
    report_.set("sdk_token", vault_.get().sdkToken.empty() ? Status::Pending : Status::Available, vault_.get().sdkToken.empty() ? tr("se pone en Muse", "it is set in Muse") : tr("guardado", "saved"));
    report_.set("pairing", vault_.has() ? Status::Available : Status::Pending, vault_.has() ? vault_.nodeId() : muse::Pairing::stateName(pairing_.state()));
    if (!report_.find("decoder_sw")) report_.set("decoder_sw", Status::Pending, tr("X lo prueba", "X tries it"));
    if (!report_.find("decoder_hw")) {
        const bool has = media::makeHardwareDecoder() != nullptr;
        report_.set("decoder_hw", has ? Status::Pending : Status::Unsupported, has ? tr("Y lo prueba", "Y tries it") : "");
    }
    if (output_.isOpen()) {
        if (const std::string where = platform::audioOutput(); !where.empty()) report_.set("audio_device", Status::Available, where);
        report_.set("audio_out", output_.callbacks() > 10 ? Status::Available : Status::Pending,
                    std::string(SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?") + format(", 48 kHz, %.0f ms", output_.latency() * 1000));
    }
    switch (microphone_.state()) {
        case audio::Microphone::State::Recording:
            report_.set("microphone", microphone_.frames() ? Status::Available : Status::Pending,
                        microphone_.deviceName() + (microphone_.frames() ? format(", %.0f ms + %.0f ms", microphone_.firstBlockSeconds() * 1000, microphone_.blockSeconds() * 1000) : ""));
            break;
        case audio::Microphone::State::NoDevice: report_.set("microphone", Status::Unsupported, tr("ninguno conectado", "none connected")); break;
        case audio::Microphone::State::Failed: report_.set("microphone", Status::Error, microphone_.error()); break;
        case audio::Microphone::State::Closed:
            if (!report_.find("microphone")) report_.set("microphone", Status::Pending, tr("se prueba en Avatar", "try it in Avatar"));
    }
    report_.set("weather", !config_.weather ? Status::Unsupported : weather_.has() ? Status::Available : Status::Pending, !config_.weather ? tr("apagada", "off") : weather_.state());  // never which town
    report_.set("network", !network_.known ? Status::Error : network_.up ? Status::Available : Status::Pending,
                network_.up ? (network_.wifi ? "Wi-Fi " + std::to_string(network_.bars) + "/3" : "LAN") : tr("sin conexión", "offline"));
    const bool none = session_.state() == muse::SessionState::Unavailable;
    report_.set("muse", none ? Status::Unsupported : session_.state() == muse::SessionState::Open ? Status::Available : Status::Pending,
                none ? tr("sin transporte", "no transport") : std::string(muse::Session::name(session_.state())) + (link_ && !link_->info().step.empty() ? ": " + link_->info().step : ""));
    if (link_) {
        const muse::LinkInfo l = link_->info();
        const muse::Waker::View w = waker_.view();
        const bool on = session_.state() == muse::SessionState::Open;
        report_.set("link_phase", on ? Status::Available : l.pairAgain ? Status::Error : Status::Pending,
                    std::string(muse::WifiTransport::phaseName(l.phase)) + ", HTTP " + std::to_string(l.lastHttp) + ", " + std::to_string(l.links) + " links, " + std::to_string(session_.tries()) + " tries");
        report_.set("muse_wake", w.asleep && !w.canWake ? Status::Error : w.asleep || !w.http ? Status::Pending : Status::Available,
                    !w.asks && !w.woken ? tr("no ha hecho falta despertarlo", "it did not need to be woken") : w.asleep ? format("asleep for %.0f s, asked %.0f times", w.since, double(w.asks)) + ", HTTP " + std::to_string(w.http) + format(", again in %.0f s", w.next)
                                      : std::to_string(w.woken) + format(" times woken, the last in %.0f s", w.took));
    }
    {
        const muse::VoiceClient::Info v = voice_.info();
        const std::string end = v.end == muse::VoiceClient::End::None ? "" : std::string(", ") + muse::VoiceClient::endName(v.end);
        report_.set("voice", v.calls ? Status::Available : v.end == muse::VoiceClient::End::None || v.end == muse::VoiceClient::End::User ? Status::Pending : Status::Error,
                    v.calls ? std::to_string(v.calls) + format(" calls, ready %.1f s, reply %.0f ms", v.readySeconds, v.replyMs) + ", up " + std::to_string(v.sent) + ", dropped " +
                                  std::to_string(v.dropped) + ", gaps " + std::to_string(output_.voice().gaps()) + format(", wait %.0f ms", output_.voice().wait() * 1000) + end
                            : v.end == muse::VoiceClient::End::None ? tr("X la empieza, en una habitación", "X starts one, in a room") : v.step + end);
        report_.set("echo", config_.talkOver && echo_.removed() > 3 ? Status::Available : Status::Pending,
                    config_.talkOver ? format("SpeexDSP, %.1f dB", echo_.removed()) : tr("apagada: el micrófono descansa mientras habla Muse", "off: the microphone rests while Muse speaks"));
        report_.set("controllers", buttons_ ? Status::Available : Status::Pending, (pads_.empty() ? "" : pads_ + ", ") + std::to_string(buttons_) + tr(" pulsaciones", " presses"));
        report_.set("touch", touches_ ? Status::Available : Status::Pending, std::to_string(touches_) + tr(" toques", " touches"));
        report_.set("gpu", Status::Available, std::string(info.name ? info.name : "?") + (info.flags & SDL_RENDERER_ACCELERATED ? ", accelerated" : ", software") +
                                                  format(", textures to %.0f, %.0f fps", double(info.max_texture_width), double(fps_)));
        double busy = 0;
        int playing = 0;
        for (const auto& r : views_)
            if (const media::Player* p = r->player(); p && p->playing()) busy += p->stats().decodeMs * p->info().fps / 10, playing++;
        report_.set("cpu", Status::Available, format("%.0f videos: %.0f %% of one core", double(playing), busy));
        const float work = updateMs_ + drawMs_;
        report_.set("render", work < kBudgetMs ? Status::Available : Status::Error, format("%.1f ms to think, %.1f ms to draw", double(updateMs_), double(drawMs_)) + format(", of %.0f; %.1f %% over", double(kBudgetMs), frames_ ? 100. * double(late_) / double(frames_) : 0));
        size_t kept = 0;
        for (const auto& v : views_) kept += v->bytes();
        for (const auto& [id, v] : castViews_) kept += v.view->bytes();
        report_.set("budget", kept < kBudgetBytes ? Status::Available : Status::Error, format("%.0f of %.0f MB in pictures", double(kept) / 1048576, double(kBudgetBytes) / 1048576));
        report_.set("stability", stalls_ > 20 ? Status::Error : now_ > 600 ? Status::Available : Status::Pending,
                    format("%.0f min open, worst picture %.0f ms", now_ / 60, worstEver_ * 1000) + ", " + std::to_string(stalls_) + " over 100 ms, " + std::to_string(bus_.dropped()) + " events lost");
    }
    uint64_t used, total;
    if (platform::memory(used, total)) report_.set("memory", Status::Available, format("%.0f / %.0f MB", double(used) / 1048576, double(total) / 1048576));
}

bool App::frame(const Input& input) {
    now_ = clock_.now() - start_;
    const float dt = std::clamp(float(now_ - last_), 0.f, .1f);  // a computer without a GPU may go slower than this: then all goes slower
    if (now_ > last_) {
        frameWorst_ = std::max(frameWorst_, now_ - last_);
        if (now_ > 10) {  // once everything is open
            worstEver_ = std::max(worstEver_, now_ - last_);
            stalls_ += now_ - last_ > .1;
        }
        if (now_ - frameWindow_ > 1) {
            frameWorstShown_ = float(frameWorst_ * 1000);
            frameWorst_ = 0;
            frameWindow_ = now_;
        }
    }
    if (now_ > last_ && !suspended_ && rest() <= 0) pace_.frame(now_ - last_, double(updateMs_ + drawMs_) / 1000);
    loader_.frame();
    if (now_ > last_) fps_ += (1.f / std::max(.001f, float(now_ - last_)) - fps_) * .05f;
    last_ = now_;
    if (input.quit) return false;
    if (input.hidden) {
        suspended_ = true;
        session_.suspend();
    }
    if (input.shown) {
        suspended_ = false;
        session_.resume();
        agenda_.back();  // what fell meanwhile is told as past
    }
    buttons_ += int(input.pressed.size());
    for (Button b : input.pressed) handleButton(b);
    for (Button b : input.released)
        if (b == Button::A) holdButton_ = false;
    if (input.lost || input.hidden) holdButton_ = holdTouch_ = false;
    for (const Touch& t : input.touches) handleTouch(t);
    if (screen_ == Screen::Avatar && castPage_ >= 4 && !full_) {  // two fingers or the right stick: round the character, and nearer
        if (input.pinch != 1) studioZoom_ = std::clamp(studioZoom_ * input.pinch, .7f, 3.2f), dragged_ = true;
        studioYaw_ += input.lookX * dt * 2.6f, studioPitch_ = std::clamp(studioPitch_ + input.lookY * dt * 1.2f, -.45f, 1.1f);
    }
    if (editing_ && dragCast_ && touching_ && (input.pinch != 1 || input.twist != 0)) dragged_ = true, pinch(input.pinch, input.twist);

    if (WorldView* w = full_ && fullAt_ >= 1 ? views_[size_t(fullRoom_)]->world() : nullptr) {  // two fingers or the right stick: the camera of the room
        if (creating_ && (input.pinch != 1 || input.twist != 0)) dragged_ = true, creatorPinch(input.pinch, input.twist);
        else if (input.pinch != 1 || input.twist != 0) dragged_ = true, w->orbit(-input.twist * .012f, 0, 1 / std::clamp(input.pinch, .8f, 1.25f));
        if (input.lookX != 0 || input.lookY != 0) w->orbit(input.lookX * dt * .9f, input.lookY * dt * .5f, 1), awakeAt_ = now_;
    }
    if (intro_ && now_ > kIntro) leaveIntro();
    updateSystem();
    updateWeather();
    session_.update();
    updateMuse();
    updateCheckup();
    microphone_.update();
    updateTalk();
    testMicrophone();
    updateCamera(dt);
    updateBench(dt);
    updateDemo();
    updateCompanion(dt);
    updateChat(dt);
    updateDesk(dt);
    if ((config_.companion || config_.lastCompanion) && !companionDone_ && !intro_ && wizard_ < 0 && now_ - introEndAt_ > 1 && now_ > 2) companionDone_ = true, safe_ ? void() : setCompanion(true);
    if (guard_ && (now_ > 8 || input.hidden) && !steadySaid_) guard_->steady(), steadySaid_ = true;
    if (guard_ && steadySaid_) guard_->doing(doing());
    updateCaption(dt);
    updateScenes();
    updateImport();
    updateMotion(dt);
    updateCast(dt);
    if (wantOpen_ >= 0) {
        if (now_ - wantAt_ > 4 || screen_ != Screen::Rooms || wantOpen_ != selected_) wantOpen_ = -1;
        else if (views_[size_t(wantOpen_)]->visible()) openRoom(wantOpen_), wantOpen_ = -1;
    }
    // The mouth goes with what is heard in the room, which is some hundredths later than what has been mixed.
    const audio::Mouth lips = lips_.follow(output_.voice().mouthHeard(output_.latency()), dt);
    if (output_.voice().speaking() || lips.level > .04f) avatar_.setLevel(lips.level, lips.low, lips.mid, lips.high);
    else if (talking_) avatar_.setLevel(microphone_.level() * 6);
    else if (microphone_.state() == audio::Microphone::State::Recording) avatar_.setLevel(microphone_.level() * 6);
    // The preview of a voice: a made-up level, so that the mouth can be seen. It is only ever a preview.
    else if (avatar_.previewing()) avatar_.setLevel(float(.45 + .35 * std::sin(now_ * 7) * std::sin(now_ * 2.3)), .5f, float(.3 + .3 * std::sin(now_ * 5)), .1f);
    else avatar_.setLevel(0);
    avatar_.update();
    bus_.dispatch();

    fullAt_ = std::clamp(fullAt_ + (full_ ? dt : -dt) / kFullTime, 0.f, 1.f);
    if (!(touching_ && dragged_)) scroll_ += (float(selected_) - scroll_) * (1 - std::exp(-dt * 11));
    if (config_.movingSky) skyTime_ += dt * .45;
    accent_ = ui::mix(accent_, accent(), 1 - std::exp(-dt * 4));
    updateRooms();
    const bool watching = screen_ == Screen::Diagnostics || decoderTest_.result().state == diag::DecoderTest::State::Running;
    if (watching && now_ - reportAt_ > .5) updateReport();

    const double made = clock_.now();
    canvas_.begin();
    taps_.clear();
    if (intro_) {
        drawIntro();
    } else if (wizard_ >= 0) {
        drawWizard();
        drawToast();
    } else {
        if (fullAt_ < 1) {
            drawBackdrop();
            const float come = 1 - ease(float((now_ - screenAt_) / .30));
            const float in = config_.intro ? ease(float((now_ - introEndAt_) / kIntroOut)) : 1;
            const float alpha = in * (1 - ease(fullAt_ * 1.6f)), body = alpha * ease(float((now_ - screenAt_) / .28));
            canvas_.shift(now_ - introEndAt_ > kIntroOut ? 34 * come * float(slideDir_) : 0);  // it comes from the side of its tab
            switch (screen_) {
                case Screen::Rooms: drawRooms(body); break;
                case Screen::Library: editing_ ? drawEditor(body) : drawLibrary(body); break;
                case Screen::Avatar: drawAvatars(body); break;
                case Screen::Muse: drawMuse(body); break;
                case Screen::Diagnostics: drawDiagnostics(body); break;
                case Screen::Settings: drawSettings(body); break;
            }
            canvas_.shift(0);
            drawHeader(alpha);
            if (config_.monitor && !full_) drawStats();
        }
        if (fullAt_ > 0) drawFull();
        drawRing();
        drawToast();
    }
    const double drawn = clock_.now();
    if (!firstSeen_) {
        firstSeen_ = true;
        report_.set("startup", diag::Status::Available, format("%.0f ms to open, %.0f ms more to the first picture", startedIn_ * 1000, (drawn - start_) * 1000));
        logf("startup: %.0f ms to open, %.0f ms more to the first picture", startedIn_ * 1000, (drawn - start_) * 1000);
    }
    canvas_.end();  // it waits for the screen: that is not work
    updateMs_ += (float(made - start_ - now_) * 1000 - updateMs_) * .05f;
    drawMs_ += (float(drawn - made) * 1000 - drawMs_) * .05f;
    if (now_ > 10) frames_++, late_ += drawn - start_ - now_ > 1. / 60;
    return running_;
}

// ---- What is seen --------------------------------------------------------------------------------------------------

std::string App::stateName(avatar::State s) const {
    static const char* const es[] = {"En reposo", "Escuchando", "Pensando", "Hablando", "Conectando", "Desconectado", "Error"};
    static const char* const en[] = {"Idle", "Listening", "Thinking", "Speaking", "Connecting", "Disconnected", "Error"};
    return tr(es[size_t(s)], en[size_t(s)]);
}

std::string App::sessionText() const {
    switch (session_.state()) {
        case muse::SessionState::Unavailable: return tr("Muse: aún no disponible", "Muse: not available yet");
        case muse::SessionState::Unpaired: return tr("Muse: sin emparejar", "Muse: not paired");
        case muse::SessionState::Offline: return tr("Muse: sin red", "Muse: offline");
        case muse::SessionState::Connecting: return waker_.view().asleep ? tr("Muse: despertando", "Muse: waking") : tr("Muse: conectando", "Muse: connecting");
        case muse::SessionState::Open: return tr("Muse: conectado", "Muse: connected");
        case muse::SessionState::Waiting: return waker_.view().asleep ? waker_.view().canWake ? tr("Muse: despertando", "Muse: waking") : tr("Muse: dormido, abre la app Muse", "Muse: asleep, open the Muse app") : tr("Muse: reintentando", "Muse: retrying");
    }
    return "";
}

void App::drawIntro() {
    const float t = float(now_) * 1.3f, out = 0, light = ease(t / .9f);  // the mark then flies to its corner: drawHeader()
    sky_.draw(canvas_, 5.6 + t * .8, light, 1 - light * .85f, kMint);
    const float in = 1 - out * .6f;
    drawMark(canvas_, 565, 196 - 10 * out, 150, clamp01((t - .25f) / 1.25f), in);
    for (int k = 0; k < 3; k++) {  // rings of light go out as the mark closes
        const float v = clamp01((t - 1.2f - float(k) * .22f) / 1.3f), q = 60 + 620 * ease(v);
        if (v > 0 && v < 1) canvas_.outline({640 - q, 270 - q, 2 * q, 2 * q}, q, 2.5f, mix(kMint, kViolet, float(k) / 2).alpha(.5f * (1 - v) * in));
    }
    for (int i = 0; i < 36; i++) {
        const float an = float(i) * 2.39996f, v = clamp01((t - 1.1f - float(i % 6) * .05f) / 1.6f), q = 40 + 360 * ease(v) * (.5f + .5f * float(i % 7) / 6);
        if (v > 0 && v < 1) canvas_.glow(640 + std::cos(an) * q, 270 + std::sin(an) * q * .8f, 9, 9, mix(kCyan, kMint, float(i % 3) / 2).alpha((1 - v) * in));
    }
    const std::string name = MUSENX2_NAME;
    float x = 640 - canvas_.textWidth(name, Font::Bold, 58) / 2;
    for (size_t i = 0; i < name.size(); i++) {
        const std::string letter = name.substr(i, 1);
        const float v = ease((t - 1.05f - float(i) * .055f) / .4f);
        canvas_.text(x, 410 + (1 - v) * 16, letter, Font::Bold, 58, kWhite.alpha(v * in));
        x += canvas_.textWidth(letter, Font::Bold, 58);
    }
    canvas_.text(640, 462, MUSENX2_RELEASE, Font::Regular, 19, kMuted.alpha(ease((t - 1.6f) / .5f) * in), Align::Center);
    canvas_.text(640, 650, MUSENX2_AUTHOR, Font::Regular, 18, kMuted.alpha(ease((t - 1.8f) / .5f) * in), Align::Center);
}

void App::drawHeader(float a) {
    const float fly = config_.intro && introEndAt_ > 0 ? ease(float((now_ - introEndAt_) / kIntroOut)) : 1;
    drawMark(canvas_, 565 + (40 - 565) * fly, 196 + (26 - 196) * fly, 150 + (40 - 150) * fly, 1, fly < 1 ? 1 : a);
    canvas_.text(90, 46, MUSENX2_NAME, Font::Bold, 23, kWhite.alpha(a * ease(fly * 2 - 1)));

    const char* const names[] = {tr("Habitaciones", "Rooms"), tr("Biblioteca", "Library"), "Avatars", "Muse", tr("Diagnóstico", "Diagnostics"), tr("Ajustes", "Settings")};
    float width[kScreens], total = 0;
    for (int i = 0; i < kScreens; i++) total += width[i] = canvas_.textWidth(names[i], Font::Bold, 16) + 48;
    float x = 640 - total / 2;
    canvas_.glass({x - 5, 25, total + 10, 44}, 22, a);
    for (int i = 0; i < kScreens; i++) {
        const Rect r{x, 30, width[i], 34};
        const bool on = i == int(screen_);
        if (on) canvas_.round(r, 17, mix(accent_, kWhite, .25f).alpha(a), accent_.alpha(a));
        const Color ink = (on ? Color{.03f, .07f, .12f, 1} : kMuted).alpha(a);
        drawIcon(canvas_, i, r.x + 21, r.cy(), 8.5f, ink);
        canvas_.text(r.x + 36, r.cy(), names[i], Font::Bold, 16, ink);
        if (!full_) taps_.push_back({{r.x, 14, r.w, 62}, kTabs + i});
        x += width[i];
    }

    // Right to left: the clock, the battery, the network and Muse.
    float right = 1240;
    char clock[16];
    const std::time_t t = std::time(nullptr);
    if (const std::tm* local = std::localtime(&t); local && screen_ != Screen::Rooms) {
        std::snprintf(clock, sizeof clock, "%d:%02d", local->tm_hour, local->tm_min);
        canvas_.text(right, 47, clock, Font::Bold, 19, kWhite.alpha(a), Align::Right);
        right -= canvas_.textWidth(clock, Font::Bold, 19) + 18;
    }
    if (battery_ >= 0) {
        const Rect b{right - 30, 39, 27, 15};
        const Color c = charging_ ? kMint : battery_ <= 15 ? Color{1, .45f, .45f, 1} : kWhite;
        canvas_.outline(b, 4, 1.6f, kMuted.alpha(a));
        canvas_.round({b.x + 2.5f, b.y + 2.5f, (b.w - 5) * float(battery_) / 100, b.h - 5}, 2, c.alpha(a), c.alpha(a));
        canvas_.round({b.x + b.w + 2.5f, b.y + 5, 2.5f, 5}, 1, kMuted.alpha(a), kMuted.alpha(a));
        right -= 48;
    }
    for (int i = 0; i < 3; i++) {
        const bool lit = network_.up && (!network_.wifi || i < std::max(1, network_.bars));
        const Color c = (lit ? kWhite : Color{.45f, .50f, .60f, .7f}).alpha(a);
        const float h = 6 + 4.5f * float(i);
        canvas_.round({right - 21 + float(i) * 7, 54 - h, 4.6f, h}, 1.6f, c, c);
    }
    if (!network_.up) canvas_.stroke({{right - 22, 39}, {right - 2, 55}}, 2, Color{1, .50f, .50f, a}, Color{1, .50f, .50f, a});
    right -= 38;
    const bool open = session_.state() == muse::SessionState::Open;
    const Color dot = open ? kMint : session_.state() == muse::SessionState::Connecting ? kCyan : Color{.50f, .55f, .65f, 1};
    canvas_.ellipse(right - 4, 47, 5, 5, dot.alpha(a), dot.alpha(a));
    right -= 24;
    if (microphone_.state() == audio::Microphone::State::Recording) {  // always in sight while it listens
        const Color red{1, .36f, .40f, a};
        canvas_.glow(right - 6, 47, 18, 18, red.alpha(.5f));
        canvas_.round({right - 9, 38, 7, 12}, 3.5f, red, red);
        canvas_.stroke({{right - 13, 46}, {right - 11, 52}, {right - 5.5f, 54}, {right, 52}, {right + 2, 46}}, 1.8f, red, red);
        right -= 26;
    }
    if (avatar_.state() != avatar::State::Idle) drawIndicator(canvas_, right - 10, 47, 8, avatar_.look(), avatar_.state(), now_, a);
}

void App::drawHints(const std::vector<std::pair<std::string, std::string>>& hints, float a) {
    float x = 40;
    for (const auto& [key, text] : hints) {
        const float w = std::max(25.f, canvas_.textWidth(key, Font::Bold, 14) + 14);
        canvas_.round({x, 677, w, 25}, 12.5f, Color{1, 1, 1, .16f * a}, Color{1, 1, 1, .11f * a});
        canvas_.text(x + w / 2, 689.5f, key, Font::Bold, 14, kWhite.alpha(a), Align::Center);
        x += w + 8;
        canvas_.text(x, 689.5f, text, Font::Regular, 16, kMuted.alpha(a));
        x += canvas_.textWidth(text, Font::Regular, 16) + 24;
    }
    canvas_.text(1240, 689.5f, std::string(MUSENX2_AUTHOR) + "  ·  " MUSENX2_VERSION, Font::Regular, 15, kMuted.alpha(a * .8f), Align::Right);
}

Rect App::cardRect(int i) const { return {(float(i) - scroll_) * kStep, 0, 1280, 720}; }

// Behind everything, the chosen room: whole in Rooms, and through frosted glass in the other sections. While there is no
// room to show, the northern lights.
// The camera breathes: a slow walk that does not repeat itself, and a little towards the finger or towards whom speaks.
void App::updateCamera(float dt) {
    const bool on = config_.liveCamera && profile() != Config::Pace::Saver && !editing_ && screen_ != Screen::Avatar;
    const double t = now_ * (asleep_ ? .5 : 1);
    float x = on ? float(std::sin(t * .19) * .55 + std::sin(t * .071 + 1) * .45) : 0, y = on ? float(std::sin(t * .13 + 2) * .5) : 0;
    if (on && touching_) x += (touchX_ - 640) / 640 * .9f, y += (touchY_ - 360) / 360 * .7f;
    if (on && talking_ && output_.voice().speaking()) x *= .6f;
    cameraX_ += (std::clamp(x, -1.2f, 1.2f) - cameraX_) * (1 - std::exp(-dt * 1.8f)), cameraY_ += (std::clamp(y, -1.f, 1.f) - cameraY_) * (1 - std::exp(-dt * 1.8f));
    if (!on && std::fabs(cameraX_) < .002f && std::fabs(cameraY_) < .002f) cameraX_ = cameraY_ = 0;
    for (auto& v : views_) v->setCamera(cameraX_, cameraY_);
    updateLives(dt);
}

// Whoever lives in a room of three dimensions goes on with its day while it is seen. This is of this console: what Muse
// asks for comes by its commands, and Life tells one from the other.
void App::updateLives(float dt) {
    keepCreator();
    for (int i = 0; i < int(views_.size()); i++) {
        WorldView* w = views_[size_t(i)]->world();
        if (w) w->setWho(nullptr, nullptr, {});
        if (!w || (i != selected_ && !(full_ && i == fullRoom_))) continue;
        const bool here = full_ ? i == fullRoom_ : i == selected_, saver = profile() == Config::Pace::Saver;
        w->setQuality(saver ? 0 : 1, saver ? 0 : 1, !saver);
        w->setCamera(cameraX_, cameraY_, full_ && here ? ease(near_) : 0, full_ && here ? -.42f * ease(std::max(chatAt_, deskAt_)) : 0);
        const avatar::State s = avatar_.state();
        world::Life::Now n;
        n.at = now_, n.hour = views_[size_t(i)]->room().hour(hourNow_);
        n.attends = here && (talking_ || demo_ || (chatOpen_ && chat_.busy()) || s == avatar::State::Listening || s == avatar::State::Speaking || now_ - patAt_ < 6);
        n.still = !config_.wander || editing_ || creating_ || intro_ || wizard_ >= 0;
        n.asleep = asleep_;
        AvatarView* who = castView(characterOf(i));
        ModelView* body = who ? who->model() : nullptr;
        if (body && !body->ready()) body = nullptr;
        const model::Actor* actor = body ? body->actor() : nullptr;
        const float size = std::clamp(prefs(i).size, .6f, 1.5f), tall = (actor ? 1.42f : .95f) * size;
        if (actor) {  // in metres: how tall it is, and how long its legs are
            const model::Humanoid& h = actor->human();
            const float metre = tall * dressSize(characterOf(i)) / std::max(1e-6f, body->model().high.y - body->model().low.y);
            const model::Vec3 thigh = h.at[model::kUpperLeg] - h.at[model::kLowerLeg];
            w->life().setBody(std::sqrt(dot(thigh, thigh)) * metre, h.leg * metre);
        } else w->life().setBody(0, 0);
        w->setBody(tall);
        w->live(dt, n);
        if (!who) continue;
        const world::Life& l = w->life();
        model::Actor::Now b;
        b.inside = body && w->drawn() && screen_ != Screen::Avatar, b.root = l.root(), b.yaw = l.yaw(), b.doing = l.doing(), b.speed = l.speed(), b.steps = l.steps(), b.turned = l.turned();
        b.stage = l.stage(), b.part = l.part(), b.pelvis = l.pelvis(), b.seated = actor ? l.seat() : 0, b.flat = l.flat(), b.desk = l.desk(), b.touch = l.touching(), b.touching = l.touch();
        b.eyes = w->camera().at, b.looks = n.attends || l.attending();
        if (l.touch() > 0 || l.uses()) b.eyes = l.touching(), b.looks = true;
        who->setRoom(b, saver ? 1 / 32.f : w->actor().height < .22f ? 1 / 24.f : 0);  // small, nobody sees that it has fewer poses
        if (b.inside) w->setWho(&body->model(), body->pose(), body->place());
        if (b.inside && actor && (actor->playing() == "read" || actor->playing() == "sit_read")) {
            const model::Humanoid& h = actor->human();
            const model::Vec3 left = body->place().point(model::place(*body->pose(), h, model::kHand)), right = body->place().point(model::place(*body->pose(), h, model::right(model::kHand)));
            const model::Vec3 ahead{std::sin(b.yaw), 0, std::cos(b.yaw)};
            const float k = tall / 1.42f;
            if (dot(left - right, left - right) < .5f) w->setBook(model::compose((left + right) * .5f + ahead * (.05f * k) + model::Vec3{0, .03f * k, 0}, model::turn({0, 1, 0}, b.yaw + 3.14159f) * model::turn({1, 0, 0}, -.75f), {k, k, k}), 1);
        }
        if (AvatarView* v = here && !actor && w->life().attending() ? castView(characterOf(i)) : nullptr; v && !touching_) v->lookAt(0, -.1f, .6);
    }
}

void App::drawBackdrop() {
    canvas_.clear();
    const float home = screen_ == Screen::Rooms ? ease(float((now_ - screenAt_) / .45)) : 1 - ease(float((now_ - screenAt_) / .45)), in = config_.intro ? ease(float((now_ - introEndAt_) / kIntroOut)) : 1;
    bool ready = !views_.empty();
    for (int i = 0; i < int(views_.size()) && ready; i++)
        if (std::fabs(float(i) - scroll_) < .5f) ready = views_[size_t(i)]->visible();
    if (!ready || in < 1) sky_.draw(canvas_, skyTime_, .88f, screen_ == Screen::Rooms ? .18f : .42f, accent_);
    if (ready) {
        canvas_.beginScene(quality(), profile() != Config::Pace::Saver);
        for (int i = 0; i < int(views_.size()); i++) {
            const Rect r = cardRect(i);
            if (r.x > -1280 && r.x < 1280 && views_[size_t(i)]->visible()) drawRoom(i, r, 0, 1, in);
        }
        canvas_.endScene();
        if (home < 1 && fullAt_ <= 0) {
            canvas_.frosted(.50f, 1 - home);
            canvas_.fill({0, 0, 1280, 720}, accent_.alpha(.05f * (1 - home)), Color{.01f, .015f, .03f, (profile() == Config::Pace::Saver ? .82f : .42f) * (1 - home)});
        }
    }
}

// The time, large and thin, and the day.
void App::drawClock(float x, float y, float size, float a) {
    char clock[16], day[40];
    const std::time_t t = std::time(nullptr);
    const std::tm* local = std::localtime(&t);
    if (!local) return;
    std::snprintf(clock, sizeof clock, "%d:%02d", local->tm_hour, local->tm_min);
    static const char* const es[] = {"domingo", "lunes", "martes", "miércoles", "jueves", "viernes", "sábado"};
    static const char* const en[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* const mes[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre", "noviembre", "diciembre"};
    static const char* const month[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    const size_t w = size_t(local->tm_wday), m = size_t(local->tm_mon);
    if (config_.language == Language::English) std::snprintf(day, sizeof day, "%s, %s %d", en[w], month[m], local->tm_mday);
    else std::snprintf(day, sizeof day, "%s, %d de %s", es[w], local->tm_mday, mes[m]);
    const Color shade{0, 0, 0, .30f * a};  // it is read over a window too
    canvas_.text(x + 1.5f, y + 2.5f, clock, Font::Light, size, shade), canvas_.text(x, y, clock, Font::Light, size, kWhite.alpha(a));
    std::string below = day;
    if (config_.weather && weather_.has()) below += format("   %.0f °C  ·  Open-Meteo.com", double(weather_.sky().degrees));
    canvas_.text(x + 5, y + size * .66f + 1.5f, below, Font::Regular, size * .235f, shade), canvas_.text(x + 4, y + size * .66f, below, Font::Regular, size * .235f, kWhite.alpha(a));
}

void App::drawRoom(int index, const Rect& r, float radius, float light, float alpha) {
    RoomView& v = *views_[size_t(index)];
    v.draw(canvas_, r, radius, light, alpha);
    drawCharacter(index, r, light, alpha);
    v.drawFront(canvas_, r, light, alpha);
    v.drawAir(canvas_, v.room(), r, effects(), alpha);
}

void App::drawRooms(float a) {
    if (views_.empty()) {
        canvas_.text(640, 330, tr("No hay habitaciones", "There are no rooms"), Font::Bold, 28, kWhite.alpha(a), Align::Center);
        canvas_.text(640, 368, platform::dataPath("rooms"), Font::Regular, 18, kMuted.alpha(a), Align::Center);
        return drawHints({{"+", tr("Salir", "Exit")}}, a);
    }
    const float moving = std::fabs(scroll_ - std::round(scroll_)), text = a * (1 - ease(moving * 3.2f));
    const int shown = std::clamp(int(std::lround(scroll_)), 0, int(views_.size()) - 1), n = int(views_.size());
    const RoomView& v = *views_[size_t(shown)];
    const rooms::Room& room = v.room();
    // Shade where there are letters, and none on the character.
    canvas_.fill({0, 0, 1280, 200}, Color{.01f, .015f, .03f, .46f * a}, Color{.01f, .015f, .03f, 0});
    canvas_.fill({0, 540, 1280, 180}, Color{.01f, .015f, .03f, 0}, Color{.01f, .015f, .03f, .62f * a});
    taps_.push_back({{0, 90, 1280, 570}, kCards + shown});
    if (!v.visible() && !v.failed()) drawIndicator(canvas_, 640, 330, 12, {room.r, room.g, room.b, .5f, 1, 0}, avatar::State::Connecting, now_, a);
    drawClock(56, 158, 96, a);

    const Rect card{44, 348, 452, 288};
    canvas_.glass(card, 30, a);
    const Rect art{card.x + 24, card.y + 24, 118, 118};  // who lives there
    canvas_.round(art, 22, mix(Color{room.r, room.g, room.b, 1}, kWhite, .30f).alpha(text), mix(Color{room.r, room.g, room.b, 1}, Color{.10f, .06f, .24f, 1}, .55f).alpha(text));
    const std::string who = characterOf(shown);
    if (!who.empty()) drawPreview(who, {art.x + 8, art.y + 8, art.w - 16, art.h - 16}, text);
    const float tx = art.x + art.w + 22, tw = card.x + card.w - tx - 20;
    canvas_.text(tx, card.y + 50, v.failed() ? v.error() : tr(room.titleEs.c_str(), room.titleEn.c_str()), Font::Bold, 27, kWhite.alpha(text), Align::Left, tw);
    const auto lines = wrap(tr(room.textEs.c_str(), room.textEn.c_str()), Font::Regular, 17, tw);
    for (size_t k = 0; k < std::min<size_t>(2, lines.size()); k++) canvas_.text(tx, card.y + 82 + float(k) * 22, lines[k], Font::Regular, 17, kWhite.alpha(.80f * text), Align::Left, tw);
    // The original Muse is never replaced in silence: when it is somebody else who stands there, it says who and why.
    const std::string other = standIn();
    canvas_.text(tx, card.y + 130, other.empty() ? sessionText() : other + (vault_.has() ? tr(", mientras llega tu Muse", ", until your Muse comes") : tr(", hasta que emparejes tu Muse", ", until you pair your Muse")), Font::Regular, 15, kMuted.alpha(text), Align::Left, tw);
    // Where one is among all, as a thread that fills.
    const Rect line{card.x + 74, card.y + 171, card.w - 148, 5};
    canvas_.text(line.x - 16, line.cy(), std::to_string(shown + 1), Font::Regular, 15, kMuted.alpha(a), Align::Right), canvas_.text(line.x + line.w + 16, line.cy(), std::to_string(n), Font::Regular, 15, kMuted.alpha(a));
    canvas_.round(line, 2.5f, Color{1, 1, 1, .25f * a}, Color{1, 1, 1, .25f * a});
    const float each = line.w / float(n);
    canvas_.round({line.x + each * std::clamp(scroll_, 0.f, float(n - 1)), line.y - .5f, std::max(each, 14.f), 6}, 3, kWhite.alpha(a), kWhite.alpha(a));
    // The controls: the one before, talking, the next one; favourite and sound at the sides.
    const float cy = card.y + 234, cx = card.cx();
    const Color ink = kWhite.alpha(a);
    canvas_.ellipse(cx, cy, 35, 35, Color{1, 1, 1, .20f * a}, Color{1, 1, 1, .15f * a});
    canvas_.outline({cx - 35, cy - 35, 70, 70}, 35, 1.2f, Color{1, 1, 1, .20f * a});
    if (talking_) canvas_.stroke({{cx - 13, cy + 5}, {cx - 11, cy - 3}, {cx, cy - 7}, {cx + 11, cy - 3}, {cx + 13, cy + 5}}, 7, Color{1, .42f, .46f, a}, Color{1, .42f, .46f, a});
    else {
        canvas_.round({cx - 6.5f, cy - 19, 13, 23}, 6.5f, ink, ink);
        canvas_.stroke({{cx - 13, cy - 4}, {cx - 9, cy + 7}, {cx, cy + 11}, {cx + 9, cy + 7}, {cx + 13, cy - 4}}, 2.8f, ink, ink), canvas_.stroke({{cx, cy + 11}, {cx, cy + 18}}, 2.8f, ink, ink);
    }
    taps_.push_back({{cx - 42, cy - 42, 84, 84}, kHomeTalk});
    for (int side : {-1, 1}) {
        const float x = cx + float(side) * 74, q = float(side), dim = (side < 0 ? shown > 0 : shown + 1 < n) ? 1 : .3f;
        for (int k = 0; k < 22; k++) canvas_.fill({x - q * 7 + q * float(k) * .667f - (side < 0 ? .667f : 0), cy - 11 + float(k) * .5f, .70f, 22 - float(k)}, ink.alpha(dim), ink.alpha(dim));
        canvas_.round({x + q * 9 - 1.7f, cy - 11, 3.4f, 22}, 1.7f, ink.alpha(dim), ink.alpha(dim));
        taps_.push_back({{x - 28, cy - 36, 56, 72}, side < 0 ? kHomeBefore : kHomeNext});
    }
    const Config::Room p = prefs(shown);
    const float hx = cx - 134, sx = cx + 134;
    const Color pink = p.favourite ? Color{1, .48f, .58f, a} : ink.alpha(.75f);
    canvas_.stroke({{hx, cy + 11}, {hx - 11, cy - 1}, {hx - 11, cy - 7}, {hx - 6, cy - 10}, {hx, cy - 5}, {hx + 6, cy - 10}, {hx + 11, cy - 7}, {hx + 11, cy - 1}, {hx, cy + 11}}, p.favourite ? 5 : 2.4f, pink, pink);
    if (p.favourite) canvas_.ellipse(hx, cy - 1, 7, 6, pink, pink);
    taps_.push_back({{hx - 28, cy - 36, 56, 72}, kHomeHeart});
    canvas_.round({sx - 12, cy - 5, 7, 10}, 1.5f, ink, ink);
    for (int k = 0; k < 12; k++) canvas_.fill({sx - 6 + float(k) * .667f, cy - 5 - float(k) * .55f, .70f, 10 + float(k) * 1.1f}, ink, ink);
    if (p.sound) for (int k = 0; k < 2; k++) { const float q = 5 + 5 * float(k); canvas_.stroke({{sx + 4 + q * .5f, cy - q}, {sx + 4 + q, cy}, {sx + 4 + q * .5f, cy + q}}, 2.2f, ink, ink); }
    else canvas_.stroke({{sx + 6, cy - 5}, {sx + 15, cy + 5}}, 2.4f, ink, ink), canvas_.stroke({{sx + 15, cy - 5}, {sx + 6, cy + 5}}, 2.4f, ink, ink);
    taps_.push_back({{sx - 28, cy - 36, 56, 72}, kHomeSound});
    // Writing to Muse at one end; and at the other, for a room of three dimensions, its editor.
    const float wx = cx - 190, mx = cx + 192;
    canvas_.stroke({{wx - 11, cy + 10}, {wx - 7, cy + 5}, {wx - 11, cy + 1}, {wx - 11, cy - 6}, {wx - 7, cy - 10}, {wx + 7, cy - 10}, {wx + 11, cy - 6}, {wx + 11, cy + 1}, {wx + 7, cy + 5}, {wx - 4, cy + 5}, {wx - 11, cy + 10}}, 2.4f, ink.alpha(.8f), ink.alpha(.8f));
    for (int k = -1; k <= 1; k++) canvas_.ellipse(wx + float(k) * 5, cy - 2.5f, 1.5f, 1.5f, ink, ink);
    taps_.push_back({{wx - 30, cy - 36, 56, 72}, kHomeChat});
    if (v.world()) {
        for (const auto& [ax, ay, bx, by] : {std::array<float, 4>{0, -12, 11, -6}, {11, -6, 11, 6}, {11, 6, 0, 12}, {0, 12, -11, 6}, {-11, 6, -11, -6}, {-11, -6, 0, -12}, {-11, -6, 0, 0}, {0, 0, 11, -6}, {0, 0, 0, 12}}) canvas_.stroke({{mx + ax, cy + ay}, {mx + bx, cy + by}}, 2.2f, ink.alpha(.8f), ink.alpha(.8f));
        taps_.push_back({{mx - 28, cy - 36, 58, 72}, kHomeMake});
    }
    // The rooms beside this one, small, in a strip at the right: the finger or the arrows go through them.
    for (int k = -3; k <= 3; k++) {
        const int i = shown + k;
        const float off = float(i) - scroll_, near = std::max(0.f, 1 - std::fabs(off)), fade = clamp01(3.1f - std::fabs(off)) * a;
        if (i < 0 || i >= n || fade <= .01f || std::fabs(off) > 3.1f) continue;
        const float w = 112 + 40 * near, h = w * 9 / 16, x = 1244 - w, y = 338 + off * 80 + (off > 0 ? 1 : off < 0 ? -1 : 0) * 11 * std::min(1.f, std::fabs(off)) - h / 2;
        const Rect t{x, y, w, h};
        canvas_.round({t.x - 2, t.y - 2, t.w + 4, t.h + 4}, 15, Color{0, 0, 0, .35f * fade}, Color{0, 0, 0, .35f * fade});
        if (views_[size_t(i)]->live()) drawLiveThumb(i, t, fade * (.62f + .38f * near));
        else drawThumb(i, t, 13, fade * (.62f + .38f * near));
        if (views_[size_t(i)]->world()) {
            const Rect tag{t.x + 6, t.y + 6, 27, 16};
            canvas_.round(tag, 8, kMint.alpha(.9f * fade), kMint.alpha(.9f * fade)), canvas_.text(tag.cx(), tag.cy(), "3D", Font::Bold, 11, Color{.02f, .06f, .10f, fade}, Align::Center);
        }
        if (near > .5f) canvas_.outline({t.x - 2, t.y - 2, t.w + 4, t.h + 4}, 15, 2.6f, accent_.alpha(fade * near));
        taps_.push_back({t, kStrip + i});
    }
    drawHints({{"A", tr("Entrar", "Enter")}, {"‹ ›", tr("Habitación", "Room")}, {"X", talking_ ? tr("Colgar", "Hang up") : tr("Hablar", "Talk")}, {"Y", tr("Favorita", "Favourite")}, {"−", tr("Sonido", "Sound")}, {"L R", tr("Secciones", "Sections")}, {"+", tr("Salir", "Exit")}}, a);
}

void App::drawFull() {
    const float v = ease(fullAt_);
    const Rect r = ui::mix(cardRect(fullRoom_), cameraRect(), v);
    const float slide = ease(float((now_ - slideAt_) / kSlide));
    canvas_.beginScene(quality(), profile() != Config::Pace::Saver);  // the letters and the controls stay at the screen's own pixels
    if (fullAt_ >= 1 && slideFrom_ >= 0 && slide < 1) {  // the next room pushes this one, which stays a little behind
        const float side = float(slideSide_);
        drawRoom(slideFrom_, {-side * 1280 * slide * .45f, 0, 1280, 720}, 0, 1 - .55f * slide, 1);
        drawRoom(fullRoom_, {side * 1280 * (1 - slide), 0, 1280, 720}, 0, 1, 1);
    } else {
        drawRoom(fullRoom_, r, 0, 1, 1);
    }
    canvas_.endScene();
    if (fullAt_ < 1) return;
    if (config_.monitor) drawStats();
    if (creating_) return drawCreator();
    if (companion_) return drawCompanion(), drawDesk(), drawChat();
    const float hud = float(clamp01(float(3.2 - (now_ - hudAt_)) / .4f)) * ease(float((now_ - hudAt_) / .2));
    const rooms::Room& room = views_[size_t(fullRoom_)]->room();
    // The state is always on the screen; the rest goes away.
    if ((avatar_.state() != avatar::State::Idle && !config_.immersive) || hud > 0) {
        const float a = avatar_.state() != avatar::State::Idle && !config_.immersive ? 1 : hud;
        const std::string name = stateName(avatar_.state());
        const float w = canvas_.textWidth(name, Font::Bold, 17) + 70;
        canvas_.glass({1240 - w, 30, w, 42}, 21, a);
        drawIndicator(canvas_, 1240 - w + 28, 51, 11, avatar_.look(), avatar_.state(), now_, a);
        canvas_.text(1240 - w + 52, 51, name, Font::Bold, 17, kWhite.alpha(a));
    }
    if (hud > 0) {
        canvas_.fill({0, 560, 1280, 160}, Color{0, 0, 0, 0}, Color{.01f, .02f, .05f, .78f * hud});
        canvas_.text(40, 640, tr(room.titleEs.c_str(), room.titleEn.c_str()), Font::Bold, 26, kWhite.alpha(hud), Align::Left, 290);
        if (const rooms::Sky& s = views_[size_t(fullRoom_)]->sky(); s.real && room.weather == "sky") canvas_.text(40, 612, format("%.0f °C  ·  Open-Meteo.com", double(s.degrees)), Font::Regular, 15, kMuted.alpha(hud), Align::Left, 290);
        if (!talking_) drawHints({{"B", tr("Volver", "Back")}, {"‹ ›", tr("Habitación", "Room")}, {"−", "Chat"}, {"+", "Companion"}}, hud);
        else drawHints({{"X", tr("Colgar", "Hang up")}, {"−", tr("Micrófono", "Microphone")}, {"B", tr("Volver sin colgar", "Back, still talking")}}, hud);
        const Rect back{30, 28, 46, 46};
        canvas_.glass(back, 23, hud);
        canvas_.stroke({{57, 41}, {47, 51}, {57, 61}}, 3.4f, kWhite.alpha(hud), kWhite.alpha(hud));
        taps_.push_back({{10, 8, 90, 90}, kBack});
    }
    drawTalk(hud * (1 - chatAt_));
    if (hud > 0 && !chatOpen_) drawChatDot({1184, 88, 56, 56}, hud);
    drawDesk();
    drawChat();
}

void App::drawStates(const Rect& panel, float a) {
    const bool mic = microphone_.state() == audio::Microphone::State::Recording;
    for (int i = 0; i < avatar::kStates; i++) {
        const auto state = avatar::State(i);
        const avatar::Behaviour& b = avatar_.behaviour(state);
        const Rect r{panel.x + 18 + float(i % 2) * 297, panel.y + 66 + float(i / 2) * 66, 291, 58};
        const bool on = avatar_.state() == state, focus = preview_ == i;
        canvas_.round(r, 17, Color{1, 1, 1, (on ? .17f : .06f) * a}, Color{1, 1, 1, (on ? .12f : .05f) * a});
        if (focus) canvas_.outline(r, 17, 2, Color{b.r, b.g, b.b, a});
        canvas_.ellipse(r.x + 26, r.cy(), 7, 7, Color{b.r, b.g, b.b, a}, Color{b.r, b.g, b.b, a});
        canvas_.text(r.x + 46, r.cy(), stateName(state), Font::Bold, 18, kWhite.alpha(a));
        taps_.push_back({r, kStatesId + i});
    }
    const Rect meter{panel.x + 18, panel.y + 356, 588, 164};
    canvas_.round(meter, 20, Color{1, 1, 1, .06f * a}, Color{1, 1, 1, .04f * a});
    canvas_.text(meter.x + 22, meter.y + 30, tr("Prueba de micrófono", "Microphone test"), Font::Bold, 18, kWhite.alpha(a));
    const Rect button{meter.x + meter.w - 142, meter.y + 12, 124, 38};
    canvas_.round(button, 19, accent_.alpha(a), accent_.alpha(a));
    canvas_.text(button.cx(), button.cy(), mic ? tr("Parar", "Stop") : tr("Empezar", "Start"), Font::Bold, 17, Color{.03f, .07f, .12f, a}, Align::Center);
    taps_.push_back({button, kMic});
    const float level = mic ? clamp01(std::sqrt(microphone_.level()) * 1.6f) : 0, peak = mic ? clamp01(std::sqrt(microphone_.peak()) * 1.1f) : 0;
    const Rect bar{meter.x + 22, meter.y + 78, meter.w - 44, 12};
    canvas_.round(bar, 6, Color{1, 1, 1, .12f * a}, Color{1, 1, 1, .12f * a});
    if (level > .02f) canvas_.round({bar.x, bar.y, bar.w * level, bar.h}, 6, kMint.alpha(a), kMint.alpha(a));
    if (peak > .02f) canvas_.round({bar.x + bar.w * peak - 3, bar.y - 3, 3, 18}, 1.5f, kWhite.alpha(a), kWhite.alpha(a));
    std::string line = tr("Esta prueba no guarda el sonido ni lo envía.", "This test neither keeps nor sends the sound.");
    if (mic && microphone_.firstBlockSeconds() >= 0)
        line = format(tr("Primer sonido a los %.0f ms, bloques de %.0f ms", "First sound at %.0f ms, blocks of %.0f ms"),
                      microphone_.firstBlockSeconds() * 1000, microphone_.blockSeconds() * 1000);
    canvas_.text(meter.x + 22, meter.y + 126, line, Font::Regular, 16, kMuted.alpha(a), Align::Left, meter.w - 44);
    drawHints({{"A", tr("Ver estado", "Show state")}, {"X", tr("Estado real", "Real state")}, {"−", tr("Micrófono", "Microphone")}, {"Y", tr("Página", "Page")}, {"B", tr("Habitaciones", "Rooms")}}, a);
}

void App::drawDiagnostics(float a) {
    static const struct { const char *id, *es, *en; } names[] = {
        {"system", "Sistema", "System"}, {"mode", "Modo", "Mode"}, {"libraries", "Bibliotecas", "Libraries"},
        {"display", "Pantalla", "Display"}, {"avatar", "Personaje", "Character"}, {"engine_3d", "Motor 3D", "3D engine"}, {"avatar_muse", "Muse original (tu cuenta)", "Original Muse (your account)"}, {"room", "Habitación elegida", "Chosen room"},
        {"room_decoder", "Decodificador en uso", "Decoder in use"}, {"decoder_sw", "H.264 por software", "H.264 in software"},
        {"decoder_hw", "H.264 por hardware", "H.264 in hardware"}, {"audio_out", "Salida de audio", "Audio output"}, {"audio_device", "Por dónde suena", "Where it sounds"},
        {"microphone", "Micrófono", "Microphone"}, {"network", "Red", "Network"}, {"sockets", "Sockets", "Sockets"}, {"clock", "Reloj", "Clock"}, {"roots", "Certificados raíz", "Root certificates"},
        {"dns_api", "DNS api.muse.ai", "DNS api.muse.ai"}, {"tls_api", "TLS api.muse.ai", "TLS api.muse.ai"},
        {"dns_link", "DNS hatch.metaaivm.com", "DNS hatch.metaaivm.com"}, {"tls_link", "TLS hatch.metaaivm.com", "TLS hatch.metaaivm.com"},
        {"tls_check", "Rechazo de certificado falso", "False certificate refused"},
        {"ble_central", "Bluetooth LE central", "Bluetooth LE central"}, {"ble_scan", "Bluetooth LE: escaneo", "Bluetooth LE: scan"}, {"ble_peripheral", "Bluetooth LE periférico", "Bluetooth LE peripheral"}, {"ble_announce", "Bluetooth LE: anuncio", "Bluetooth LE: announcing"},
        {"ble_server", "Bluetooth LE: servidor propio", "Bluetooth LE: own server"}, {"card_speed", "Velocidad de la tarjeta", "The card's speed"}, {"audio_loop", "El micrófono oye el altavoz", "The microphone hears the speaker"}, {"startup", "Arranque", "Start"}, {"weather", "Meteorología", "Weather"},
        {"voice", "Conversación por voz", "Voice conversation"}, {"echo", "Cancelación de eco", "Echo cancellation"}, {"controllers", "Mandos", "Controllers"}, {"touch", "Pantalla táctil", "Touch screen"},
        {"gpu", "Dibujo (GPU)", "Drawing (GPU)"}, {"cpu", "CPU: decodificación", "CPU: decoding"}, {"stability", "Estabilidad", "Stability"},
        {"link_setup", "Emparejamiento (núcleo del SDK)", "Pairing (the SDK's core)"}, {"link_phase", "Fase de la conexión", "Phase of the link"}, {"muse_wake", "Despertar a tu Muse", "Waking your Muse"}, {"muse", "Conexión con Muse", "Link to Muse"},
        {"sdk_token", "SDK token", "SDK token"}, {"pairing", "Emparejamiento", "Pairing"}, {"vault", "Almacén cifrado", "Encrypted store"},
        {"vault_key", "Clave ligada a la consola", "Key tied to the console"}, {"secure_keys", "Claves del chip", "Keys of the chip"}, {"random", "Números aleatorios seguros", "Secure random numbers"}, {"storage", "Escritura en la tarjeta", "Writing to the card"}, {"last_run", "Cómo terminó la última vez", "How it ended the last time"}, {"safe_mode", "Modo seguro", "Safe mode"}, {"memory", "Memoria", "Memory"}, {"render", "Tiempo por imagen", "Time for each picture"}, {"budget", "Memoria de imágenes", "Pictures in memory"}, {"video_memory", "Memoria de vídeo", "Video memory"}};
    const char* const tags[] = {tr("Disponible", "Available"), tr("No soportado", "Not supported"), tr("Por verificar", "To be verified"), "Error"};
    static const Color tones[] = {{.38f, .93f, .66f, 1}, {.58f, .63f, .72f, 1}, {1, .80f, .42f, 1}, {1, .47f, .50f, 1}};
    const Rect panel{40, 104, 1200, 552};
    canvas_.glass(panel, 28, a);
    float x = panel.x + 28;
    for (int s = 0; s < 4; s++) {
        const std::string t = std::string(tags[s]) + "  " + std::to_string(report_.count(diag::Status(s)));
        canvas_.ellipse(x + 5, panel.y + 32, 5, 5, tones[s].alpha(a), tones[s].alpha(a));
        canvas_.text(x + 18, panel.y + 32, t, Font::Bold, 16, kMuted.alpha(a));
        x += canvas_.textWidth(t, Font::Bold, 16) + 46;
    }
    const bool testing = decoderTest_.result().state == diag::DecoderTest::State::Running;
    if (checking_) {
        const Rect bar{panel.x + panel.w - 268, panel.y + 28, 240, 8};
        canvas_.round(bar, 4, Color{1, 1, 1, .14f * a}, Color{1, 1, 1, .14f * a});
        canvas_.round({bar.x, bar.y, std::max(8.f, bar.w * checkup_.progress()), 8}, 4, accent_.alpha(a), accent_.alpha(a));
    } else if (testing) canvas_.text(panel.x + panel.w - 28, panel.y + 32, tr("Probando el decodificador…", "Testing the decoder…"), Font::Bold, 16, accent_.alpha(a), Align::Right);
    int row = 0, index = 0;
    if (!diagPage_) drawAreas(a);
    for (const auto& name : names) {
        if (!diagPage_) break;
        const diag::Item* item = report_.find(name.id);
        if (!item || index++ < diagTop_ || row >= kDiagRows) continue;
        const float y = panel.y + 60 + float(row) * 48;
        if (row % 2 == 0) canvas_.round({panel.x + 14, y, panel.w - 28, 46}, 14, Color{1, 1, 1, .045f * a}, Color{1, 1, 1, .045f * a});
        const Color tone = tones[size_t(item->status)];
        canvas_.text(panel.x + 34, y + 23, tr(name.es, name.en), Font::Bold, 18, kWhite.alpha(a), Align::Left, 320);
        canvas_.round({panel.x + 366, y + 9, 138, 28}, 14, tone.alpha(.17f * a), tone.alpha(.17f * a));
        canvas_.text(panel.x + 435, y + 23, tags[size_t(item->status)], Font::Bold, 15, tone.alpha(a), Align::Center);
        canvas_.text(panel.x + 526, y + 23, item->detail, Font::Regular, 16, kMuted.alpha(a), Align::Left, 640);
        row++;
    }
    const int total = int(report_.items().size());
    diagTop_ = std::clamp(diagTop_, 0, std::max(0, total - kDiagRows));
    if (total > kDiagRows && diagPage_) {
        const float track = float(kDiagRows) * 48 - 8, h = track * kDiagRows / float(total);
        canvas_.round({panel.x + panel.w - 10, panel.y + 62 + (track - h) * float(diagTop_) / float(total - kDiagRows), 4, h}, 2, Color{1, 1, 1, .3f * a}, Color{1, 1, 1, .3f * a});
    }
    drawHints({{"A", tr("Prueba completa", "Full test")}, {"X", tr("Probar software", "Test software")}, {"Y", tr("Probar hardware", "Test hardware")}, {"−", tr("Guardar informe", "Save report")}, {"›", tr("Anuncio", "Announce")}, {"‹", diagPage_ ? tr("Resumen", "Summary") : tr("Detalles", "Details")}}, a);
    // The hints are also buttons for a finger.
    const float w[] = {165, 172, 178, 178, 118, 120};
    const int ids[] = {kChecks, kTestSoft, kTestHard, kSave, kAnnounce, kDiagPage};
    float hx = 34;
    for (int i = 0; i < 6; i++) {
        taps_.push_back({{hx, 662, w[i], 56}, ids[i]});
        hx += w[i];
    }
}

void App::drawSettings(float a) {
    const Rect panel{240, 152, 800, 456};
    const char* const groups[] = {tr("General", "General"), tr("Conversación", "Conversation"), tr("Imagen", "Picture"), tr("Avanzado", "Advanced")};
    float gx = 0, wide = -10;
    for (const char* g : groups) wide += canvas_.textWidth(g, Font::Bold, 17) + 54;
    gx = 640 - wide / 2;
    for (int i = 0; i < kGroupCount; i++) {
        const Rect r{gx, 100, canvas_.textWidth(groups[i], Font::Bold, 17) + 44, 38};
        const bool on = i == settingGroup_;
        if (on) canvas_.round(r, 19, mix(accent_, kWhite, .25f).alpha(a), accent_.alpha(a));
        else canvas_.glass(r, 19, a);
        canvas_.text(r.cx(), r.cy(), groups[i], Font::Bold, 17, (on ? Color{.03f, .07f, .12f, 1} : kMuted).alpha(a), Align::Center);
        taps_.push_back({{r.x - 4, r.y - 8, r.w + 8, 54}, kGroups + i});
        gx += r.w + 10;
    }
    canvas_.glass(panel, 28, a);
    auto yes = [&](bool on) { return std::string(on ? tr("Sí", "On") : "No"); };
    const char* const decoders[] = {tr("Automático", "Automatic"), "Software (FFmpeg)", tr("Hardware (experimental)", "Hardware (experimental)")};
    const struct { std::string name, value; int bar; } rows[] = {
        {tr("Idioma", "Language"), config_.language == Language::English ? "English" : "Español", -1},
        {tr("Sonido", "Sound"), yes(config_.sound), -1},
        {tr("Volumen", "Volume"), std::to_string(config_.volume) + " %", config_.volume},
        {tr("Volumen de Muse", "Muse's volume"), std::to_string(config_.voiceVolume) + " %", config_.voiceVolume},
        {tr("Micrófono", "Microphone"), config_.talk == TalkMode::Open ? tr("Conversación continua", "Open conversation") : tr("Pulsar para hablar", "Push to talk"), -1},
        {tr("Enviar tu voz mientras Muse habla", "Send your voice while Muse speaks"), config_.talkOver ? tr("Sí (experimental)", "On (experimental)") : "No", -1},
        {tr("Subtítulos de Muse", "Muse's captions"), yes(config_.captions), -1},
        {tr("Modo inmersivo", "Immersive mode"), yes(config_.immersive), -1},
        {"Aurora", config_.movingSky ? tr("En movimiento", "Moving") : tr("Quieta", "Still"), -1},
        {tr("Introducción", "Opening"), yes(config_.intro), -1},
        {tr("Monitor de rendimiento", "Performance monitor"), config_.monitor == 0 ? "No" : config_.monitor == 1 ? tr("Solo los fps", "Only the fps") : tr("Completo", "Whole"), -1},
        {tr("Decodificador de vídeo", "Video decoder"), decoders[size_t(config_.decoder)], -1},
        {tr("Vídeos a la vez", "Videos at once"), config_.videos ? std::to_string(config_.videos) : tr("Automático", "Automatic"), -1},
        {tr("Datos de red en el informe", "Network data in the report"), shareAsked_ ? tr("¿Seguro?", "Sure?") : shareNetwork_ ? tr("Sí, esta vez", "Yes, this time") : tr("Ocultos", "Hidden"), -1},
        {tr("Sonido ambiente", "Ambient sound"), yes(config_.ambience), -1},
        {tr("Mantener el dedo para hablar", "Hold a finger to talk"), yes(config_.touchTalk), -1},
        {tr("Demostración sin cuenta", "Demonstration with no account"), yes(config_.demo), -1},
        {tr("Colgar si nadie habla", "Hang up if nobody speaks"), config_.hush < 120 ? std::to_string(config_.hush) + " s" : std::to_string(config_.hush / 60) + " min", -1},
        {tr("Conversación más larga", "Longest conversation"), std::to_string(config_.longest) + " min", -1},
        {tr("Ahorro en reposo", "Saving at rest"), config_.sleepFps ? std::to_string(config_.sleepFps) + " fps" : "No", -1},
        {tr("Perfil", "Profile"), config_.profile.empty() ? tr("Principal", "Main") : config_.profile, -1},
        {tr("Abrir en Companion", "Open in Companion"), yes(config_.companion), -1},
        {tr("Companion: llamar con la voz", "Companion: call with the voice"), config_.companionListens ? tr("Sí, micrófono abierto", "On, open microphone") : "No", -1},
        {tr("Bluetooth de la consola", "The console's Bluetooth"), !pairing_.canNative() ? tr("No lo tiene: un puente", "It has none: a bridge") : config_.radio == Config::Radio::Automatic ? tr("Automático", "Automatic") : config_.radio == Config::Radio::Console ? tr("Siempre primero", "Always first") : tr("No: un puente", "No: a bridge"), -1},
        {tr("Modo seguro", "Safe mode"), safe_ ? tr("Ahora", "Now") : tr("La próxima vez", "The next time"), -1},
        {tr("Interrumpir a Muse hablando", "Interrupt Muse by speaking"), yes(config_.bargeIn), -1},
        {tr("Reducción de ruido", "Noise reduction"), config_.quiet == Config::Quiet::Automatic ? echo_.quiet() ? tr("Automática (actuando)", "Automatic (at work)") : tr("Automática", "Automatic") : yes(config_.quiet == Config::Quiet::On), -1},
        {tr("Perfil de rendimiento", "Performance profile"), config_.pace == Config::Pace::Automatic ? tr("Automático (60 fps)", "Automatic (60 fps)") : config_.pace == Config::Pace::Quality ? tr("Calidad", "Quality") : tr("Ahorro (30 fps)", "Saving (30 fps)"), -1},
        {tr("El tiempo de tu ciudad", "Your town's weather"), config_.weather ? config_.place : weather_.busy() ? tr("Buscando…", "Looking…") : "No", -1},
        {tr("Tono de la voz de Muse", "Tone of Muse's voice"), config_.voiceTone ? format("%+.0f", double(config_.voiceTone)) + (config_.voiceTone > 0 ? tr(" más aguda", " higher") : tr(" más grave", " lower")) : tr("El suyo", "Its own"), -1},
        {tr("Sensibilidad del micrófono", "Sensitivity of the microphone"), config_.micGain == 0 ? tr("Automática", "Automatic") : config_.micGain == 1 ? tr("Baja", "Low") : config_.micGain == 2 ? "Normal" : config_.micGain == 3 ? tr("Alta", "High") : tr("Muy alta", "Very high"), -1},
        {tr("Qué micrófono", "Which microphone"), config_.micName.empty() ? tr("El de la consola", "The console's choice") : config_.micName, -1},
        {tr("Cámara viva", "Living camera"), yes(config_.liveCamera), -1},
        {tr("Rendimiento en el dock", "Performance in the dock"), config_.paceDock == 0 ? tr("Como en portátil", "As handheld") : config_.paceDock == 1 ? tr("Automático (60 fps)", "Automatic (60 fps)") : config_.paceDock == 2 ? tr("Calidad", "Quality") : tr("Ahorro (30 fps)", "Saving (30 fps)"), -1},
        {tr("Companion: bajar la luz de noche", "Companion: dim the screen at night"), yes(config_.nightDim), -1},
        {tr("Prueba de rendimiento", "Test of the pace"), tr("Un minuto", "A minute"), -1},
        {tr("Guardar el chat, cifrado", "Keep the chat, encrypted"), yes(config_.keepChat), -1},
        {tr("Música de las habitaciones", "The rooms' music"), std::to_string(config_.roomVolume) + " %", config_.roomVolume},
        {tr("Volumen del ambiente", "Volume of the ambience"), std::to_string(config_.ambienceVolume) + " %", config_.ambienceVolume},
        {tr("El personaje se mueve por la sala", "The character moves about the room"), yes(config_.wander), -1},
        {tr("Companion: buenos días y buenas noches", "Companion: good morning and good night"), yes(config_.routines), -1},
    };
    const int total = int(settingRows_.size()), at = int(std::find(settingRows_.begin(), settingRows_.end(), setting_) - settingRows_.begin());
    settingTop_ = std::clamp(settingTop_, std::max(0, at - kSettingRows + 1), std::min(at, std::max(0, total - kSettingRows)));
    for (int k = 0; k < std::min(kSettingRows, total); k++) {
        const int i = settingRows_[size_t(settingTop_ + k)];
        const Rect r{panel.x + 18, panel.y + 14 + float(k) * 60.5f, panel.w - 44, 56};
        const bool on = i == setting_;
        canvas_.round(r, 18, Color{1, 1, 1, (on ? .13f : .045f) * a}, Color{1, 1, 1, (on ? .10f : .045f) * a});
        if (on) focus(r, 18, a);
        canvas_.text(r.x + 26, r.cy(), rows[i].name, Font::Bold, 20, kWhite.alpha(a), Align::Left, 430);
        canvas_.text(r.x + r.w - 26, r.cy(), rows[i].value, Font::Regular, 19, (on ? mix(accent_, kWhite, .4f) : kMuted).alpha(a), Align::Right);
        if (rows[i].bar >= 0) {
            const Rect bar{r.x + 330, r.cy() - 4, 240, 8};
            canvas_.round(bar, 4, Color{1, 1, 1, .14f * a}, Color{1, 1, 1, .14f * a});
            if (rows[i].bar) canvas_.round({bar.x, bar.y, bar.w * float(rows[i].bar) / 100, 8}, 4, accent_.alpha(a), accent_.alpha(a));
        }
        if ((i == 30 || i == 31) && on && micTest_ > now_) {  // what Muse would hear, now: it is not sent, nor kept
            const Rect bar{r.x + 330, r.cy() - 5, 250, 10};
            const float db = std::clamp((20 * std::log10(std::max(micLevel_, 1e-4f)) + 60) / 60, 0.f, 1.f);
            const Color tone = vad_.clipping() ? Color{1, .47f, .50f, 1} : vad_.voice() ? kMint : kMuted;
            canvas_.round(bar, 5, Color{1, 1, 1, .14f * a}, Color{1, 1, 1, .14f * a});
            canvas_.round({bar.x, bar.y, std::max(10.f, bar.w * db), 10}, 5, tone.alpha(a), tone.alpha(a));
            canvas_.round({bar.x + bar.w * .667f, bar.y - 4, 2, 18}, 1, kWhite.alpha(.5f * a), kWhite.alpha(.5f * a));  // where a good voice is
            canvas_.ellipse(bar.x - 16, r.cy(), 5, 5, Color{1, .36f, .40f, a}, Color{1, .36f, .40f, a});
        }
        taps_.push_back({r, kRows + i});
    }
    const float track = panel.h - 40, h = track * kSettingRows / float(total);
    if (total > kSettingRows) canvas_.round({panel.x + panel.w - 15, panel.y + 20 + (track - h) * float(settingTop_) / float(total - kSettingRows), 4, h}, 2, Color{1, 1, 1, .3f * a}, Color{1, 1, 1, .3f * a});
    canvas_.text(640, 630, config_.weather ? tr("Datos meteorológicos de Open-Meteo.com (CC BY 4.0)", "Weather data by Open-Meteo.com (CC BY 4.0)") : sessionText(), Font::Regular, 17, kMuted.alpha(a), Align::Center);
    canvas_.text(640, 654, tr("Homebrew independiente. No es un producto de Meta ni de Nintendo.", "Independent homebrew. Not a product of Meta or Nintendo."),
                 Font::Regular, 15, kMuted.alpha(a * .75f), Align::Center);
    drawHints({{"A", tr("Cambiar", "Change")}, {"X Y", tr("Grupo", "Group")}, {"B", tr("Habitaciones", "Rooms")}}, a);
}

void App::setSettingGroup(int group) {
    settingGroup_ = std::clamp(group, 0, kGroupCount - 1);
    settingRows_ = kGroupRows[size_t(settingGroup_)];
    setting_ = settingRows_[0], settingTop_ = 0;
}

// A finger that leaves a list with speed: it goes on for some rows more.
void App::fling(float speed) {
    const int more = std::clamp(int(speed / 420), -9, 9), way = more > 0 ? 1 : -1;
    for (int k = 0; k < std::abs(more); k++) {
        if (screen_ == Screen::Diagnostics && diagPage_) diagTop_ = std::clamp(diagTop_ + way, 0, std::max(0, int(report_.items().size()) - kDiagRows));
        if (screen_ == Screen::Settings) {
            const int at = int(std::find(settingRows_.begin(), settingRows_.end(), setting_) - settingRows_.begin());
            setting_ = settingRows_[size_t(std::clamp(at + way, 0, int(settingRows_.size()) - 1))];
        }
        if (screen_ == Screen::Library && k % 3 == 0) shelfAt_ = std::clamp(shelfAt_ + 4 * way, 0, std::max(0, int(shelf().size()) - 1));
    }
}

std::string App::doing() const {
    static const char* const names[] = {"rooms", "library", "avatars", "muse", "diagnostics", "settings"};
    std::string s = companion_ ? "companion" : full_ ? "a room" : editing_ ? "editor" : names[size_t(screen_)];
    if (talking_) s += ", talking";
    if (pairing_.state() != muse::Pairing::State::Closed) s += ", pairing";
    return s;
}

// What the report means: an area for each thing that can go wrong, and what to do.
void App::drawAreas(float a) {
    const auto all = diag::areas(report_);
    static const Color tones[] = {{.38f, .93f, .66f, 1}, {.58f, .63f, .72f, 1}, {1, .80f, .42f, 1}, {1, .47f, .50f, 1}};
    for (int i = 0; i < int(all.size()); i++) {
        const diag::Area& one = all[size_t(i)];
        const Rect r{54, 160 + float(i) * 68, 1172, 62};
        const Color tone = tones[size_t(one.status)];
        canvas_.round(r, 18, Color{1, 1, 1, (i == areaAt_ ? .12f : .05f) * a}, Color{1, 1, 1, (i == areaAt_ ? .09f : .04f) * a});
        if (i == areaAt_) focus(r, 18, a);
        canvas_.ellipse(r.x + 34, r.cy(), 15, 15, tone.alpha(a), tone.alpha(a));
        const Color ink{.03f, .07f, .12f, a};
        if (one.status == diag::Status::Available) canvas_.stroke({{r.x + 27, r.cy()}, {r.x + 32, r.cy() + 5}, {r.x + 42, r.cy() - 6}}, 3, ink, ink);
        else canvas_.text(r.x + 34, r.cy(), one.status == diag::Status::Error ? "!" : one.status == diag::Status::Pending ? "?" : "-", Font::Bold, 19, ink, Align::Center);
        canvas_.text(r.x + 66, r.cy(), tr(one.titleEs.c_str(), one.titleEn.c_str()), Font::Bold, 20, kWhite.alpha(a), Align::Left, 210);
        canvas_.text(r.x + 290, r.cy(), tr(one.sayEs.c_str(), one.sayEn.c_str()), Font::Regular, 17, kMuted.alpha(a), Align::Left, 860);
        taps_.push_back({r, kAreas + i});
    }
}

void App::drawToast() {
    const float t = float(now_ - toastAt_), a = ease(t / .2f) * ease((3.4f - t) / .4f);
    if (toast_.empty() || a <= 0) return;
    const float w = std::min(1000.f, canvas_.textWidth(toast_, Font::Bold, 18) + 56);
    const Rect r{640 - w / 2, full_ || talking_ ? 92.f : 664.f, w, 48};  // under it, a conversation has its controls
    canvas_.round(r, 24, Color{.10f, .15f, .26f, .97f * a}, Color{.08f, .12f, .22f, .97f * a});
    canvas_.outline(r, 24, 1.4f, accent_.alpha(.7f * a));
    canvas_.text(640, r.cy(), toast_, Font::Bold, 18, kWhite.alpha(a), Align::Center, w - 40);
}
}  // namespace mnx::ui
