// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <string>
#include <vector>

namespace mnx::ui {
enum class Button { A, B, X, Y, L, R, Plus, Minus, Left, Up, Right, Down };

struct Touch {
    enum class Kind { Down, Move, Up } kind;
    float x, y;  // in 1280 x 720
};

struct Input {
    std::vector<Button> pressed, released;
    std::vector<Touch> touches;
    bool quit = false, hidden = false, shown = false;
    float pinch = 1, twist = 0;  // two fingers: how much they have parted, and turned in degrees, since the last picture
    float lookX = 0, lookY = 0;  // the right stick, -1 to 1: the camera
    bool lost = false;  // a controller went away: what it held is let go
    bool has(Button b) const {
        for (Button p : pressed)
            if (p == b) return true;
        return false;
    }
};

// SDL's events as MuseNX2's input: Joy-Con (as a pair or in the console), a Pro Controller and the touch screen. On a
// computer, the keyboard and the mouse.
class InputReader {
public:
    InputReader();
    ~InputReader();
    Input read(float width, float height);
    std::string pads() const;  // what is connected, for the diagnostics

private:
    void stick(int axis, int value, Input& input);
    void addPads();
    std::vector<SDL_Joystick*> pads_;
    int stick_[2] = {};
    float look_[2] = {};
    void hold(Button b, bool down);
    Uint64 repeatAt_ = 0, padAt_ = 0;
    int repeats_ = 0, held_ = -1;  // the arrow of the cross that is down
    SDL_FingerID finger_ = -1, second_ = -1;
    SDL_FPoint at_[2] = {};
};
}  // namespace mnx::ui
