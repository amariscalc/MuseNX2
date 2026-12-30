// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "audio/microphone.h"
#include "audio/output.h"
#include "audio/vad.h"
#include "avatar/avatar.h"
#include "core/config.h"
#include "core/events.h"
#include "diagnostics/checkup.h"
#include "diagnostics/report.h"
#include "muse/commands.h"
#include "muse/pairing.h"
#include "muse/session.h"
#include "muse/voice_client.h"
#include "muse/wifi_transport.h"
#include "platform/platform.h"
#include "rooms/room.h"
#include "ui/canvas.h"
#include "ui/input.h"
#include "ui/room_view.h"
#include "ui/sky.h"

namespace mnx::ui {
enum class Screen { Rooms, Avatar, Muse, Diagnostics, Settings };
constexpr int kScreens = 5;

class App {
public:
    // With `live`, and no transport given, it makes the real one, which connects once the console is paired.
    App(SDL_Renderer* renderer, const Clock& clock, std::unique_ptr<muse::Transport> transport,
        std::unique_ptr<audio::CaptureDevice> microphone, bool live = false);
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // One picture: takes the input, moves everything and draws. False when the user leaves.
    bool frame(const Input& input);

    // What the tests look at.
    Screen screen() const { return screen_; }
    bool introShowing() const { return intro_; }
    bool fullScreen() const { return full_; }
    float fullAmount() const { return fullAt_; }
    int selected() const { return selected_; }
    RoomView* view(int index) { return size_t(index) < views_.size() ? views_[size_t(index)].get() : nullptr; }
    avatar::Machine& avatar() { return avatar_; }
    const diag::Report& report() const { return report_; }
    const rooms::Catalog& catalog() const { return catalog_; }
    Config& config() { return config_; }
    muse::Session& session() { return session_; }
    audio::Output& output() { return output_; }
    bool wizardShowing() const { return wizard_ >= 0; }
    int fullRoom() const { return fullRoom_; }
    const muse::Commands& commands() const { return commands_; }
    bool talking() const { return talking_; }
    muse::VoiceClient& voice() { return voice_; }
    muse::Vault& vault() { return vault_; }
    net::Trust& trust() { return trust_; }
    const std::string& caption() const { return caption_; }
    std::string reportText(bool json);
    void setPads(const std::string& pads) { pads_ = pads; }

private:
    struct Tap {
        Rect area;
        int id;
    };
    const char* tr(const char* es, const char* en) const { return config_.language == Language::English ? en : es; }

    void handleEvent(const Event& event);
    void handleButton(Button button);
    void handleTouch(const Touch& touch);
    void tapped(float x, float y);
    void act(int id);
    void go(Screen screen);
    void choose(int index);
    void openRoom(int index);
    void closeRoom();
    void leaveIntro();
    void updateRooms();
    void updateMuse();
    void addCommands();
    std::unique_ptr<muse::Transport> connectWith(std::unique_ptr<muse::Transport> given, bool live);
    void nextRoom(int side);
    void wizardNext(int step);
    void startCheckup();
    void updateCheckup();
    bool saveReport();
    void enterToken();
    void updateSystem();
    void updateReport();
    void runChecks();
    void changeSetting(int row, int step);
    void saveConfig();
    void toggleMicrophone();
    void toggleTalk();
    void stopTalking();
    void updateTalk();
    void handleTalk(Button button);
    void drawTalk(float hud);
    void drawVoiceBars(float x, float y, float w, float h, float alpha);
    float talkLevel() const;
    std::string talkEnd(muse::VoiceClient::End end) const;
    std::vector<std::string> wrap(const std::string& text, Font font, float size, float width);
    std::string scenePath(const std::string& file) const;
    int reloadScene();
    void addSceneCommands();
    void updateScenes();
    std::string playOnce(const std::string& name, double& seconds);
    std::string hideNetwork(std::string text);
    int videosAtOnce();
    Config::Room prefs(int index) const;
    void setPrefs(int index, const Config::Room& prefs);
    void announce();
    void say(const std::string& text);
    media::Clip::DecoderFactory hardware() const;

    void drawIntro();
    void drawHeader(float alpha);
    void drawRooms(float alpha);
    void drawFull();
    void drawAvatar(float alpha);
    void drawMuse(float alpha);
    void drawWizard();
    void drawStats();
    void button(const Rect& r, const std::string& text, int id, bool strong, float alpha, bool focus = false);
    void drawDiagnostics(float alpha);
    void drawSettings(float alpha);
    void drawHints(const std::vector<std::pair<std::string, std::string>>& hints, float alpha);
    void drawToast();
    void drawRoom(int index, const Rect& r, float radius, float light, float alpha);
    Rect cardRect(int index) const;
    std::string stateName(avatar::State state) const;
    std::string sessionText() const;
    Color accent() const;

    SDL_Renderer* renderer_;
    const Clock& clock_;
    Canvas canvas_;
    Sky sky_;
    Config config_;
    EventBus bus_;
    avatar::Machine avatar_;
    net::Trust trust_;
    muse::Vault vault_;
    muse::Commands commands_;
    muse::WifiTransport* link_ = nullptr;  // the session's, when it is the real one
    muse::Session session_;
    muse::Pairing pairing_;
    rooms::Catalog catalog_;
    std::vector<std::unique_ptr<RoomView>> views_;
    audio::Output output_;  // after the views: it lets go of their players first
    audio::Microphone microphone_;
    audio::Echo echo_;
    audio::Vad vad_;
    muse::VoiceClient voice_;  // after the output, whose voice it fills: it ends first
    diag::Report report_;
    diag::DecoderTest decoderTest_;
    diag::Checkup checkup_;

    Screen screen_ = Screen::Rooms;
    bool intro_ = true, full_ = false, running_ = true, suspended_ = false;
    double start_, now_ = 0, last_ = 0, screenAt_ = 0, introEndAt_ = -10, skyTime_ = 5.6, hudAt_ = -10;
    int wizard_ = -1, museRow_ = 0, slideFrom_ = -1, slideSide_ = 1;
    double slideAt_ = -10, wizardAt_ = 0, checkMicAt_ = -10, frameWorst_ = 0, frameWindow_ = 0;
    float frameWorstShown_ = 0;
    bool checking_ = false, checkMic_ = false, forgetAsked_ = false;
    uint32_t promptBefore_ = 0, promptPress_ = 0;
    float fullAt_ = 0, scroll_ = 0, fps_ = 60;
    int fullRoom_ = 0, selected_ = 0, setting_ = 0, preview_ = 0, diagTop_ = 0;
    Color accent_;
    std::vector<Tap> taps_;
    bool touching_ = false, dragged_ = false;
    float touchX_ = 0, touchY_ = 0, dragFrom_ = 0, lastX_ = 0, lastY_ = 0;
    platform::Network network_;
    int battery_ = -1, hour_ = 12;
    bool charging_ = false, wasUp_ = false, testReported_ = true, testHardware_ = false;
    double systemAt_ = -10, reportAt_ = -10;
    // Talking.
    static constexpr size_t kBars = 28;
    bool talking_ = false, muted_ = false, micFailed_ = false, replying_ = false, holdButton_ = false, holdTouch_ = false;
    std::vector<int16_t> heard_, clean_;
    std::string caption_, wrapped_;
    std::vector<std::string> captionLines_;
    double captionAt_ = -10, barAt_ = 0;
    float bars_[kBars] = {};
    // A video that plays once, and the copy of one that Muse has made.
    std::string once_, copyTo_, copySaved_;
    int onceRoom_ = -1;
    double onceEnd_ = 0;
    // What the diagnostics keep.
    std::string pads_;
    int settingTop_ = 0, touches_ = 0, buttons_ = 0, atOnce_ = 3, stalls_ = 0;
    double slowSince_ = -1, worstEver_ = 0;
    bool shareNetwork_ = false, shareAsked_ = false, announceAsked_ = false;
    SDL_Thread* announcer_ = nullptr;
    std::atomic<bool> announced_{false};
    diag::Report announceReport_;
    std::string toast_;
    double toastAt_ = -10;
};
}  // namespace mnx::ui
