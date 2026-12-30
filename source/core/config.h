// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>

namespace mnx {
enum class Language { Spanish, English };
enum class DecoderChoice { Automatic, Software, Hardware };
enum class TalkMode { Open, PushToTalk };

struct Config {
    Language language = Language::Spanish;
    DecoderChoice decoder = DecoderChoice::Automatic;
    std::string hardwareProved;  // the version whose hardware decoder passed its test here: Automatic uses it then
    bool intro = true;
    bool movingSky = true;
    bool sound = true;
    int monitor = 0;         // over the full screen: 0 nothing, 1 the pace, 2 everything
    bool setupDone = false;  // the first-run assistant
    int volume = 80;         // 0 to 100
    int voiceVolume = 100;   // of Muse alone
    int roomVolume = 100, ambienceVolume = 100;  // of the rooms' own music, and of what sounds in them
    int voiceTone = 0;       // semitones that its voice goes up or down here
    TalkMode talk = TalkMode::Open;
    int micGain = 0;         // how loud the microphone goes: 0 by itself, 1 lower, 2 as it is, 3 louder, 4 much louder
    std::string micName;     // which one; empty: the console's choice
    bool talkOver = false;   // the microphone stays open while Muse speaks, with the echo taken out
    bool captions = true;    // what Muse says, on the screen and nowhere else
    bool keepChat = true;    // what is written and said in the chat stays on the card, encrypted
    bool immersive = false;  // at full screen nothing is over the room but what the user calls
    bool nightDim = true;    // in Companion, at night, the screen goes down
    int clockFace = 0;       // of Companion's clock: thin figures, hands, small, none
    bool routines = true;    // good morning and good night, in Companion
    bool lastCompanion = false;  // it was in Companion when it was closed
    bool wander = true;      // in the rooms of three dimensions, the character goes about its own things
    bool liveCamera = true;  // in rooms with depth, the camera moves a little
    int videos = 0;          // how many may play at once; 0: MuseNX2 decides
    std::string lastRoom;
    std::string avatar = "muse";     // the usual character, by id
    std::string personality;         // its id; empty: Muse as it is
    bool ambience = true;            // the sound of the rooms that are drawn
    bool museSeen = false;           // the account's Muse has come once, and was put in its place
    bool companion = false;          // it opens in it
    bool companionListens = false;   // in it, a voice may begin a conversation: the microphone is open meanwhile
    enum class Radio { Automatic, Console, Bridge } radio = Radio::Automatic;  // who lends the Bluetooth to pair
    std::string radioRefused;        // the version and firmware whose own radio could not: Automatic does not insist
    bool bargeIn = true;             // speaking over Muse stops it
    enum class Quiet { Automatic, On, Off } quiet = Quiet::Automatic;  // lowers the steady noise of the microphone
    enum class Pace { Automatic, Quality, Saver } pace = Pace::Automatic;
    int paceDock = 0;                // the same in the dock: 0 as the other, then automatic, quality, saver
    bool weather = false;            // the sky of the rooms is that of `place`
    std::string place;               // a town, and where Open-Meteo says that it is
    float latitude = 0, longitude = 0;
    bool demo = false;               // without an account, X plays a demonstration that says that it is one
    int hush = 45;                   // seconds with nobody speaking before it hangs up
    int longest = 15;                // minutes of a conversation without a pause
    int sleepFps = 30;               // pictures a second while nobody is there; 0: always all
    std::string profile;             // who is using it; empty: the first one
    bool touchTalk = true;           // holding a finger on the character begins a conversation

    struct Room {
        std::string avatar;  // its character's id; empty: the usual one, "none": nobody
        float size = 1, x = 0, y = 0;  // of the character, against what the room says
        bool sound = true;
        bool favourite = false;
        bool usual() const { return avatar.empty() && size == 1 && x == 0 && y == 0 && sound && !favourite; }
    };
    struct Character {  // how its owner wants each one
        float bounce = 1;   // how much it moves
        std::string shadow; // empty: its own; shape, oval or none
        std::string mouth;  // of one of one piece: avatar::Lips, as text
        bool usual() const { return bounce == 1 && shadow.empty() && mouth.empty(); }
    };
    std::map<std::string, Character> characters;
    std::map<std::string, Room> rooms;  // by id; only those that are not as usual

    // A missing file or a bad value gives the default; it never fails.
    static Config load(const std::string& path);
    bool save(const std::string& path) const;
};
}  // namespace mnx
