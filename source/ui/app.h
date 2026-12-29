// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "audio/microphone.h"
#include "audio/output.h"
#include "avatar/avatar.h"
#include "core/config.h"
#include "core/events.h"
#include "diagnostics/decoder_test.h"
#include "diagnostics/report.h"
#include "muse/session.h"
#include "platform/platform.h"
#include "rooms/room.h"
#include "ui/canvas.h"
#include "ui/input.h"
#include "ui/room_view.h"
#include "ui/sky.h"

namespace mnx::ui {
enum class Screen { Rooms, Avatar, Diagnostics, Settings };
constexpr int kScreens = 4;

class App {
public:
    App(SDL_Renderer* renderer, const Clock& clock, std::unique_ptr<muse::Transport> transport,
        std::unique_ptr<audio::CaptureDevice> microphone);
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
    void updateSystem();
    void updateReport();
    void runChecks();
    void changeSetting(int row, int step);
    void saveConfig();
    void toggleMicrophone();
    void say(const std::string& text);
    media::Clip::DecoderFactory hardware() const;

    void drawIntro();
    void drawHeader(float alpha);
    void drawRooms(float alpha);
    void drawFull();
    void drawAvatar(float alpha);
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
    muse::Session session_;
    rooms::Catalog catalog_;
    std::vector<std::unique_ptr<RoomView>> views_;
    audio::Output output_;  // after the views: it lets go of their players first
    audio::Microphone microphone_;
    diag::Report report_;
    diag::DecoderTest decoderTest_;

    Screen screen_ = Screen::Rooms;
    bool intro_ = true, full_ = false, running_ = true, suspended_ = false;
    double start_, now_ = 0, last_ = 0, screenAt_ = 0, introEndAt_ = -10, skyTime_ = 5.6, hudAt_ = -10;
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
    std::string toast_;
    double toastAt_ = -10;
};
}  // namespace mnx::ui
