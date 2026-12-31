// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "audio/gain.h"
#include "audio/lips.h"
#include "audio/microphone.h"
#include "audio/output.h"
#include "audio/vad.h"
#include "avatar/avatar.h"
#include "avatar/pack.h"
#include "core/agenda.h"
#include "core/closing.h"
#include "core/config.h"
#include "core/events.h"
#include "core/guard.h"
#include "core/pace.h"
#include "diagnostics/checkup.h"
#include "diagnostics/report.h"
#include "media/loader.h"
#include "muse/avatar_sync.h"
#include "muse/commands.h"
#include "muse/pairing.h"
#include "muse/session.h"
#include "muse/voice_client.h"
#include "muse/wifi_transport.h"
#include "network/weather.h"
#include "platform/platform.h"
#include "rooms/room.h"
#include "ui/avatar_view.h"
#include "ui/canvas.h"
#include "ui/input.h"
#include "ui/room_view.h"
#include "ui/sky.h"

namespace mnx::ui {
enum class Screen { Rooms, Library, Avatar, Muse, Diagnostics, Settings };
constexpr int kScreens = 6;

class App {
public:
    // With `live`, and no transport given, it makes the real one, which connects once the console is paired.
    App(SDL_Renderer* renderer, const Clock& clock, std::unique_ptr<muse::Transport> transport,
        std::unique_ptr<audio::CaptureDevice> microphone, bool live = false, Guard* guard = nullptr);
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
    const audio::Microphone& microphone() const { return microphone_; }
    void changeSetting(int row, int step);
    bool wizardShowing() const { return wizard_ >= 0; }
    int fullRoom() const { return fullRoom_; }
    const muse::Commands& commands() const { return commands_; }
    bool talking() const { return talking_; }
    bool demo() const { return demo_; }
    bool companion() const { return companion_; }
    bool companionListening() const { return listening_; }
    void setCompanion(bool on);
    bool safe() const { return safe_; }
    // How long the main loop may rest after a picture: nobody is there, and nothing moves fast.
    double rest() const;
    float quality() const;  // of the pixels of a room at full screen: Pace
    const Pace& pace() const { return pace_; }
    void setSettingGroup(int group);
    net::Weather& weather() { return weather_; }
    void setClosing(Closing* closing) { closing_ = closing; }  // who is told of each step of the way out
    void setStarted(double seconds) { startedIn_ = seconds; }  // what it took to get here, before the App
    std::string doing() const;                                 // in a word or two, for the watchdog and the guard
    muse::VoiceClient& voice() { return voice_; }
    muse::Chat& chat() { return chat_; }
    void openChat(bool open);
    void startCreator(int index);
    void openDesk(bool open);
    Agenda& agenda() { return agenda_; }
    const std::string& ringing() const { return ringing_; }
    bool creating() const { return creating_; }
    void press(int id) { act(id); }  // for the tests: as a finger on a button
    void sendChat(const std::string& text);
    bool chatOpen() const { return chatOpen_; }
    void bench() { startBench(); }
    bool benching() const { return bench_ >= 0; }
    void setThing(int index) { propAt_ = index; }
    void changeThingRow(int row, int step) { changeThing(row, step); }
    const muse::AvatarSync& sync() const { return avatarSync_; }
    void refreshLook() { refreshMuse(); }
    muse::Vault& vault() { return vault_; }
    net::Trust& trust() { return trust_; }
    const std::string& caption() const { return caption_; }
    std::string reportText(bool json);
    // The characters.
    std::string characterOf(int room) const;
    std::string motionName();  // what the animation studio plays
    AvatarView* castView(const std::string& id);
    const avatar::Cast& cast() const { return cast_; }
    bool asleep() const { return asleep_; }
    void setSleepAfter(double seconds) { sleepAfter_ = seconds; }
    void setHour(double hour) { fakeHour_ = hour, systemAt_ = -10; }  // for the tests: another time of the day
    const rooms::Room& draft() const { return draft_; }
    bool editing() const { return editing_; }
    bool importing() const { return importer_ != nullptr; }
    muse::AvatarSync& avatarSync() { return avatarSync_; }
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
    void act(int id);
    void go(Screen screen);
    void choose(int index);
    void openRoom(int index);
    void closeRoom();
    void leaveIntro();
    void updateRooms();
    void updateMuse();
    void addCommands();
    muse::Waker waker_{[] { return double(SDL_GetPerformanceCounter() % 1000) / 1000; }};  // before the session and the voice
    std::unique_ptr<muse::Transport> connectWith(std::unique_ptr<muse::Transport> given, bool live);
    void drawLink(const Rect& right, const muse::LinkInfo& link, float a);
    void nextRoom(int side);
    void wizardNext(int step);
    void startCheckup();
    void updateCheckup();
    bool saveReport();
    void enterToken();
    void enterBridgeCode();
    void updateSystem();
    void updateReport();
    void runChecks();
    void saveConfig();
    void toggleMicrophone();
    void toggleTalk();
    void stopTalking();
    void updateTalk();
    void handleTalk(Button button);
    void drawTalk(float hud);
    void drawVoiceBars(float x, float y, float w, float h, float alpha);
    float talkLevel() const;
    void updateCompanion(float dt);
    void drawCompanion();
    void drawThread(float in);
    static std::string radioKey();  // this version on this firmware: what one could not, another may
    Rect cameraRect() const;
    void mark(const std::string& what);
    void learnFromLastStart();
    void toggleDemo();
    void updateDemo();
    void drawDemo(float a);
    void newCaption(const std::string& text);
    void updateCaption(float dt);
    void drawCaption(float low);
    void nextProfile(int step);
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
    void loadCast();
    void updateCast(float dt);
    bool touchCharacter(AvatarView* view, float x, float y);
    void express(const std::string& what, double seconds = 1.8);
    void chooseCharacter(const std::string& id);
    void handleAvatars(Button button);
    void movePlace(int row, float step);
    struct Personality {
        std::string id, name, about, text;
    };
    std::vector<Personality> personalities() const;
    void usePersonality();
    void tellPersonality();
    static std::string guide();
    void addAvatarCommands();
    void startImport();
    void updateImport();
    void exportFolder(const std::string& folder, const std::string& id);
    std::vector<int> shelf() const;
    int placeRoom(const std::string& id);
    void handleLibrary(Button button);
    void startEditor(int index);
    void remember();
    void stepBack(bool forward);
    void keepDraft();
    void dropDraft();
    bool resumeDraft();
    std::string whereIs(const std::string& picture) const;
    std::vector<std::string> pictures() const;
    std::vector<rooms::Prop> shelfOfThings() const;
    void putThing(int which);
    std::vector<size_t> together(int index) const;
    void arrange(int step);
    void handleShelf(Button b);
    void drawShelf(float a);
    std::string thingName(const rooms::Prop& p) const;
    void addThing();
    void changeThing(int row, int step);
    void removeThing();
    void grab(float x, float y);
    void carry(float x, float y);
    void pinch(float grow, float twist);
    void changeDraft(int row, int step);
    void handleEditor(Button button);
    struct Place {
        float x, y, height;
    };
    Place placeOf(int index, const Rect& r) const;
    void say(const std::string& text);
    media::Clip::DecoderFactory hardware() const;

    void drawIntro();
    void drawHeader(float alpha);
    void drawRooms(float alpha);
    void drawFull();
    void drawAvatars(float alpha);
    void drawStates(const Rect& panel, float alpha);
    void drawPreview(const std::string& id, const Rect& r, float alpha);
    void drawLibrary(float alpha);
    void drawEditor(float alpha);
    void drawThumb(int index, const Rect& r, float radius, float alpha);
    void drawCharacter(int index, const Rect& r, float light, float alpha);
    void drawMuse(float alpha);
    void drawWizard();
    void drawStats();
    void drawBackdrop();
    void drawClock(float x, float y, float size, float alpha);
    void focus(const Rect& r, float radius, float alpha);
    float effects() const;
    rooms::Sky outside() const;
    void updateWeather();
    void keepLips(const AvatarView& view);
    void refreshMuse();         // asks the account for its Muse's look now
    std::string standIn() const;  // who is there in the place of the original Muse, when it has been chosen and has not come
    void useMicrophone();
    void testMicrophone();
    void keepSaid();
    void loadChat();
    void saveChat(bool now);
    void dropChat();
    void writeChat();
    void updateChat(float dt);
    bool handleChat(Button button);  // true: it was for the chat
    bool actChat(int id);
    void drawChat();
    void drawChatDot(const Rect& r, float alpha);
    void startBench();
    void endBench(bool whole);
    void updateBench(double passed);
    void updateCamera(float dt);
    void updateLives(float dt);
    // The studio of a character of three dimensions: its movements, its face, its colours and what it wears.
    avatar::Dress dressOf(const std::string& id) const;
    std::string dressPath(const std::string& id) const;
    int castPages();
    float dressSize(const std::string& id);  // of a character, by its owner
    struct Choice {
        std::string name, value, id;
        bool can = true;
    };
    std::vector<Choice> studioRows();
    void studioChange(int row, int step);
    void handleStudio(Button button);
    bool actStudio(int id);
    void drawStudio(const Rect& panel, float alpha);
    ModelView* motionBody();  // of the chosen character, once it is read
    void updateMotion(float dt);
    std::vector<Choice> motionRows();
    void motionChange(int row, int step);
    void handleMotion(Button button);
    bool actMotion(int id);
    void drawBones(const ModelView& model, float alpha, bool contacts);
    void drawMotionStage(const Rect& stage, AvatarView& view, float alpha);
    void drawMotion(const Rect& panel, float alpha);
    void drawStudioStage(const Rect& stage, AvatarView& view, float alpha);
    // The desk of Companion.
    void updateDesk(float dt);
    void settleFocus();
    bool handleDesk(Button button);
    bool actDesk(int id);
    void addDeskCommands();
    void addLifeCommands();
    void drawDesk();
    void drawRing();
    void drawDay(const Rect& r, float alpha);
    void drawFace(float x, float y, float size, float alpha);
    // Aurora Creator: the editor of the rooms of three dimensions.
    WorldView* creatorView();
    void endCreator();
    void keepCreator();
    void creatorRemember();
    void creatorStep(bool forward);
    std::vector<size_t> creatorGroup(int index);
    void creatorAdd(const std::string& kind);
    void creatorRemove();
    void creatorCopy();
    void creatorArrange(int step);
    void creatorSave();
    void creatorChange(int row, int step);
    std::vector<int> creatorRows();
    void creatorSay(int row, std::string& name, std::string& value);
    bool handleCreator(Button button);
    bool actCreator(int id);
    bool touchCreator(const Touch& touch);
    void creatorPinch(float grow, float twist);
    int creatorPoint(float x, float y);
    void drawCreator();
    std::string doesName(const std::string& what);
    SDL_Texture* thingPicture(const world::Kind& kind);
    void drawNight(float dt);
    Config::Pace profile() const { return docked_ && config_.paceDock ? Config::Pace(config_.paceDock - 1) : config_.pace; }
    void askPlace();
    void drawAreas(float alpha);
    void drawLiveThumb(int index, const Rect& r, float alpha);
    void fling(float speed);
    std::vector<int> editRows() const;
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
    Guard* guard_;
    bool safe_;
    media::PictureLoader loader_;  // before whatever asks it for a picture
    Canvas canvas_;
    Sky sky_;
    Config config_;
    EventBus bus_;
    avatar::Machine avatar_;
    net::Trust trust_;
    muse::Vault vault_;
    muse::Commands commands_;
    muse::Chat chat_;                      // before the session, whose link moves it
    muse::WifiTransport* link_ = nullptr;  // the session's, when it is the real one
    muse::Session session_;
    muse::Pairing pairing_;
    rooms::Catalog catalog_;
    std::vector<std::unique_ptr<RoomView>> views_;
    avatar::Cast cast_;
    struct OnStage {
        std::unique_ptr<AvatarView> view;
        double used = 0;
    };
    std::map<std::string, OnStage> castViews_;
    std::map<std::string, SDL_Texture*> previews_;
    std::vector<std::string> castOrder_;
    muse::AvatarSync avatarSync_;
    struct Thumbs;
    struct ThumbsDelete {
        void operator()(Thumbs* t) const;
    };
    std::unique_ptr<Thumbs, ThumbsDelete> thumbs_;
    audio::Output output_;  // after the views: it lets go of their players first
    audio::Microphone microphone_;
    audio::Echo echo_;
    audio::Vad vad_;
    muse::VoiceClient voice_;  // after the output, whose voice it fills: it ends first
    diag::Report report_;
    diag::DecoderTest decoderTest_;
    diag::Checkup checkup_;
    net::Weather weather_;
    Pace pace_;

    Screen screen_ = Screen::Rooms;
    bool intro_ = true, full_ = false, running_ = true, suspended_ = false;
    double start_, now_ = 0, last_ = 0, screenAt_ = 0, introEndAt_ = -10, skyTime_ = 5.6, hudAt_ = -10;
    bool companion_ = false, listening_ = false, listenFailed_ = false;
    bool companionDone_ = false, steadySaid_ = false;
    float near_ = 0;  // how near the camera is, 0 to 1
    double companionAt_ = 0, chipAt_ = -10, saidAt_ = -1, heardAt_ = -1, calledAt_ = 0, mindAt_ = 0;
    bool demo_ = false;
    int demoLine_ = 0, demoStep_ = 0;
    double demoAt_ = 0, demoLong_ = 0, captionShown_ = 0;
    float updateMs_ = 0, drawMs_ = 0;
    uint64_t frames_ = 0, late_ = 0;
    double pairSince_ = 0;  // since when it looks for the bridge
    int wizard_ = -1, museRow_ = 0, slideFrom_ = -1, slideSide_ = 1;
    double slideAt_ = -10, wizardAt_ = 0, checkMicAt_ = -10, frameWorst_ = 0, frameWindow_ = 0;
    float frameWorstShown_ = 0;
    Rect focus_;
    double focusAt_ = -10, startedIn_ = 0, dragTime_ = 0, shelfSince_ = 0;
    int focusScreen_ = -1, slideDir_ = 1, settingGroup_ = 0, diagPage_ = 0, areaAt_ = 0, shelfWas_ = -1;
    float dragSpeed_ = 0, lastDragY_ = 0, checkBefore_ = 0, checkAfter_ = 0;
    bool checkRang_ = false, firstSeen_ = false;
    std::vector<int> settingRows_;  // of the group that shows, by their numbers in changeSetting()
    struct Live {
        SDL_Texture* texture = nullptr;
        double at = -100;
    };
    std::map<std::string, Live> liveThumbs_;  // the drawn rooms, small: one is painted again in each picture, not all
    double liveThumbAt_ = -1;
    std::map<std::string, media::PictureLoader::Ticket> previewsComing_;
    bool checking_ = false, checkMic_ = false, forgetAsked_ = false;
    uint32_t promptBefore_ = 0, promptPress_ = 0;
    float fullAt_ = 0, scroll_ = 0, fps_ = 60;
    int fullRoom_ = 0, selected_ = 0, setting_ = 0, preview_ = 0, diagTop_ = 0;
    Color accent_;
    std::vector<Tap> taps_;
    bool touching_ = false, dragged_ = false;
    float touchX_ = 0, touchY_ = 0, dragFrom_ = 0, lastX_ = 0, lastY_ = 0;
    platform::Network network_;
    int battery_ = -1, hour_ = 12, wantOpen_ = -1;
    double hourNow_ = 12, fakeHour_ = -1, wantAt_ = 0;
    bool charging_ = false, wasUp_ = false, testReported_ = true, testHardware_ = false;
    double systemAt_ = -10, reportAt_ = -10;
    // Talking.
    static constexpr size_t kBars = 28;
    std::vector<int16_t> before_;  // the last that the microphone has heard, clean
    std::string lastThread_;       // the last conversation, which goes on if it is soon
    double lastTalkAt_ = -1e9, heldAt_ = -10, noisyFor_ = 0, bargedAt_ = -10, moodShown_ = -10;
    size_t moodAt_ = 0;
    float likely_ = 0, threadAt_ = 0, threadLevel_ = 0;
    bool talkedBefore_ = false;
    audio::Lips lips_;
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
    // The characters, the library and the editor.
    Closing* closing_ = nullptr;
    bool placing_ = false, mouthSaid_ = false;  // its owner is putting the mouth of a character; it has been told of it
    audio::Gain gain_;
    bool docked_ = false;
    PropsView shelfView_;
    bool choosing_ = false;
    int chosenAt_ = 0, arrangeBy_ = 3;
    float guideX_ = -1, guideY_ = -1;
    int bench_ = -1;            // which trial of the test of the pace; -1: none
    double benchAt_ = -1, benchThink_ = 0, benchDraw_ = 0, bench3d_ = 0;
    bool benchOpen_ = false, benchCompanion_ = false;
    std::vector<float> benchTimes_;
    std::vector<std::string> benchLines_;
    std::pair<std::string, std::string> benchWas_;
    struct Bubble {
        std::string text, when;
        std::vector<std::string> lines;
        float wide = 0;
        bool mine = false, voice = false, done = true;
        int state = 0;
    };
    std::map<std::string, Bubble> chatLines_;
    std::vector<std::string> chatOrder_;
    std::string chatFelt_;
    bool chatOpen_ = false, chatList_ = false, chatThinks_ = false, chatPaired_ = false;
    float chatAt_ = 0, chatScroll_ = 0, chatShown_ = 0;
    int chatPick_ = 0;
    uint64_t chatSeen_ = 0, chatSaved_ = 0;
    double chatSavedAt_ = 0;
    Agenda agenda_;
    bool desk_ = false;
    int deskTab_ = 0, deskRow_ = 0, deskMonth_ = 0, routine_ = -1;
    float deskAt_ = 0;
    double deskClock_ = 0, ringAt_ = -100, ringNext_ = 0, routineAt_ = -100;
    std::string ringing_;
    int studioTab_ = 0, studioRow_ = 0, studioWear_ = 0;
    float studioYaw_ = 0, studioPitch_ = .05f, studioZoom_ = 1;
    std::string studioShows_;
    std::string motionWho_;
    int motionTab_ = 0, motionRow_ = 0, motionA_ = 0, motionB_ = 0, motionSpeed_ = 3, motionShows_ = 0;
    float motionMix_ = 0;
    double motionAt_ = 0;
    bool motionPlays_ = true, motionFixes_ = false;
    std::vector<uint8_t> motionMarks_;
    Rect motionLine_{0, 0, 1, 1};
    double studioAt_ = -10;
    std::unique_ptr<AvatarView> studioOld_;  // the one that shows while its new clothes are read
    std::string studioWho_;
    bool creating_ = false, creatorShelf_ = false, creatorDrag_ = false, creatorCarried_ = false, creatorPinched_ = false, creatorOut_ = false;
    int creatorAt_ = 0, creatorThing_ = -1, creatorRow_ = 0, creatorMode_ = 0, creatorPick_ = 0, creatorBy_ = 3, creatorHour_ = 0, creatorLamp_ = 0;
    float creatorGrab_[2] = {0, 0}, creatorGuide_[2] = {1e9f, 1e9f};
    world::World creatorWas_;
    bool creatorDirty_ = false;
    double creatorKeptAt_ = 0;
    std::vector<std::pair<world::World, int>> creatorUndo_, creatorRedo_;
    std::map<std::string, SDL_Texture*> thingPictures_;
    int way_ = -1;              // which bridge the assistant explains; -1: none in particular
    float night_ = 0;
    float cameraX_ = 0, cameraY_ = 0;
    float micLevel_ = 0;
    double micTest_ = -1;       // until when the microphone is open to look at its level, in the settings
    std::vector<std::string> micNames_;
    std::string sizeOf_;
    float size_ = 1;
    int castPage_ = 0, castAt_ = 0, personaAt_ = 0, placeRow_ = 0, pats_ = 0, shelf_ = 0, shelfAt_ = 0, editRow_ = 0, draftAt_ = 0;
    bool onlyHere_ = false, asleep_ = false, held_ = false, editing_ = false, eraseAsked_ = false, dragCast_ = false;
    double awakeAt_ = 0, patAt_ = -10, touchAt_ = 0, sleepAfter_ = 240;
    rooms::Room draft_;
    std::string draftAvatar_;
    struct Step {
        rooms::Room room;
        std::string avatar;
        int at, prop;
    };
    std::vector<Step> undo_, redo_;
    int propAt_ = -1, grabbed_ = -1;  // the thing that is chosen, and the one that a finger carries (-1: the character)
    float grabX_ = 0, grabY_ = 0;
    bool onThings_ = false, draftChanged_ = false, grabbedYet_ = false;
    double draftAtTime_ = 0;
    struct {
        std::vector<std::string> zips, avatars, rooms, failed;
        std::string problem, stiff;
        int moves = 0;
    } imports_;  // the thread's until imported_
    SDL_Thread* importer_ = nullptr;
    std::atomic<bool> imported_{false};
    std::string toast_;
    double toastAt_ = -10;
};
}  // namespace mnx::ui
