// MuseNX2 — SPDX-License-Identifier: MIT
#include "ui/input.h"

#include <cmath>

#include <cstdlib>

namespace mnx::ui {
namespace {
constexpr int kPush = 18000, kRelease = 11000;
constexpr Uint64 kFirstRepeat = 420, kRepeat = 170, kQuick = 85;
constexpr int kSlowOnes = 5;  // then it goes faster
bool arrow(Button b) { return b == Button::Left || b == Button::Right || b == Button::Up || b == Button::Down; }

// The order of the console's SDL joystick (SDL_sysjoystick.c, pad_mapping_default). The sticks also come as buttons
// 16 to 23: they are read as axes, for their repetition.
bool fromPad(int n, Button& b) {
    switch (n) {
        case 0: b = Button::A; return true;
        case 1: b = Button::B; return true;
        case 2: b = Button::X; return true;
        case 3: b = Button::Y; return true;
        case 6: case 8: b = Button::L; return true;
        case 7: case 9: b = Button::R; return true;
        case 10: b = Button::Plus; return true;
        case 11: b = Button::Minus; return true;
        case 12: b = Button::Left; return true;
        case 13: b = Button::Up; return true;
        case 14: b = Button::Right; return true;
        case 15: b = Button::Down; return true;
        default: return false;
    }
}

bool fromKey(SDL_Keycode k, Button& b) {
    switch (k) {
        case SDLK_RETURN: b = Button::A; return true;
        case SDLK_ESCAPE: case SDLK_BACKSPACE: b = Button::B; return true;
        case SDLK_x: b = Button::X; return true;
        case SDLK_y: b = Button::Y; return true;
        case SDLK_q: b = Button::L; return true;
        case SDLK_e: b = Button::R; return true;
        case SDLK_PLUS: case SDLK_p: b = Button::Plus; return true;
        case SDLK_MINUS: b = Button::Minus; return true;
        case SDLK_LEFT: b = Button::Left; return true;
        case SDLK_UP: b = Button::Up; return true;
        case SDLK_RIGHT: b = Button::Right; return true;
        case SDLK_DOWN: b = Button::Down; return true;
        default: return false;
    }
}
}  // namespace

InputReader::InputReader() { addPads(); }

void InputReader::addPads() {
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        SDL_Joystick* pad = SDL_JoystickOpen(i);
        if (!pad) continue;
        bool known = false;
        for (SDL_Joystick* p : pads_) known |= p == pad;
        if (known) SDL_JoystickClose(pad);  // SDL counts how many times it is open
        else pads_.push_back(pad);
    }
}

std::string InputReader::pads() const {
    std::string s;
    for (SDL_Joystick* pad : pads_)
        if (SDL_JoystickGetAttached(pad)) s += (s.empty() ? "" : ", ") + std::string(SDL_JoystickName(pad) ? SDL_JoystickName(pad) : "?");
    return s;
}

InputReader::~InputReader() {
    for (SDL_Joystick* pad : pads_) SDL_JoystickClose(pad);
}

void InputReader::stick(int axis, int value, Input& input) {
    if (axis == 2 || axis == 3) look_[axis - 2] = std::abs(value) < 6500 ? 0 : float(value) / 32768;
    if (axis != 0 && axis != 1) return;
    int& held = stick_[axis];
    const int size = std::abs(value), side = value < 0 ? -1 : 1;
    if (held && (size < kRelease || side != held)) held = 0;
    if (!held && size > kPush) {
        held = side;
        input.pressed.push_back(axis ? (side < 0 ? Button::Up : Button::Down) : (side < 0 ? Button::Left : Button::Right));
        repeatAt_ = SDL_GetTicks64() + kFirstRepeat;
        repeats_ = 0;
    }
}

void InputReader::hold(Button b, bool down) {
    if (!arrow(b)) return;
    if (down) held_ = int(b), padAt_ = SDL_GetTicks64() + kFirstRepeat, repeats_ = 0;
    else if (held_ == int(b)) held_ = -1;
}

Input InputReader::read(float width, float height) {
    Input input;
    SDL_Event e;
    Button b;
    auto touch = [&](Touch::Kind kind, float x, float y) { input.touches.push_back({kind, x * 1280, y * 720}); };
    while (SDL_PollEvent(&e)) switch (e.type) {
            case SDL_QUIT: input.quit = true; break;
            case SDL_WINDOWEVENT:
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) input.hidden = true;
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) input.shown = true;
                break;
            case SDL_JOYBUTTONDOWN:
                if (fromPad(e.jbutton.button, b)) input.pressed.push_back(b), hold(b, true);
                break;
            case SDL_JOYBUTTONUP:
                if (fromPad(e.jbutton.button, b)) input.released.push_back(b), hold(b, false);
                break;
            case SDL_JOYDEVICEADDED: addPads(); break;
            case SDL_JOYDEVICEREMOVED:
                for (size_t i = pads_.size(); i-- > 0;)
                    if (SDL_JoystickInstanceID(pads_[i]) == e.jdevice.which) {
                        SDL_JoystickClose(pads_[i]);
                        pads_.erase(pads_.begin() + long(i));
                    }
                input.lost = true;
                held_ = -1, stick_[0] = stick_[1] = 0, look_[0] = look_[1] = 0;
                break;
            case SDL_JOYAXISMOTION: stick(e.jaxis.axis, e.jaxis.value, input); break;
            case SDL_KEYDOWN:
                if (fromKey(e.key.keysym.sym, b) && !e.key.repeat) input.pressed.push_back(b);
                break;
            case SDL_KEYUP:
                if (fromKey(e.key.keysym.sym, b)) input.released.push_back(b);
                break;
            case SDL_FINGERDOWN:  // one finger touches, and a second one can only pinch and turn with it
                if (finger_ != -1 && second_ == -1 && finger_ != e.tfinger.fingerId) second_ = e.tfinger.fingerId, at_[1] = {e.tfinger.x * 16, e.tfinger.y * 9};
                if (finger_ == -1) {
                    at_[0] = {e.tfinger.x * 16, e.tfinger.y * 9};
                    finger_ = e.tfinger.fingerId;
                    touch(Touch::Kind::Down, e.tfinger.x, e.tfinger.y);
                }
                break;
            case SDL_FINGERMOTION:
                if (e.tfinger.fingerId == finger_ || e.tfinger.fingerId == second_) {
                    const SDL_FPoint o{at_[1].x - at_[0].x, at_[1].y - at_[0].y};
                    at_[e.tfinger.fingerId == second_] = {e.tfinger.x * 16, e.tfinger.y * 9};
                    const SDL_FPoint n{at_[1].x - at_[0].x, at_[1].y - at_[0].y};
                    const float before = std::hypot(o.x, o.y), after = std::hypot(n.x, n.y);
                    if (second_ != -1 && before > .5f && after > .5f) {
                        input.pinch *= after / before;
                        input.twist += std::remainder(std::atan2(n.y, n.x) - std::atan2(o.y, o.x), 6.2831853f) * 57.29578f;
                    }
                }
                if (second_ == -1 && finger_ == e.tfinger.fingerId) touch(Touch::Kind::Move, e.tfinger.x, e.tfinger.y);
                break;
            case SDL_FINGERUP:
                if (second_ == e.tfinger.fingerId) second_ = -1;
                if (finger_ == e.tfinger.fingerId) {
                    second_ = -1;
                    finger_ = -1;
                    touch(Touch::Kind::Up, e.tfinger.x, e.tfinger.y);
                }
                break;
            case SDL_MOUSEBUTTONDOWN:
                if (e.button.which != SDL_TOUCH_MOUSEID) touch(Touch::Kind::Down, float(e.button.x) / width, float(e.button.y) / height);
                break;
            case SDL_MOUSEMOTION:
                if (e.motion.which != SDL_TOUCH_MOUSEID && e.motion.state)
                    touch(Touch::Kind::Move, float(e.motion.x) / width, float(e.motion.y) / height);
                break;
            case SDL_MOUSEBUTTONUP:
                if (e.button.which != SDL_TOUCH_MOUSEID) touch(Touch::Kind::Up, float(e.button.x) / width, float(e.button.y) / height);
                break;
            default: break;
        }
    if ((stick_[0] || stick_[1]) && SDL_GetTicks64() >= repeatAt_) {
        repeatAt_ = SDL_GetTicks64() + (++repeats_ > kSlowOnes ? kQuick : kRepeat);
        if (stick_[0]) input.pressed.push_back(stick_[0] < 0 ? Button::Left : Button::Right);
        if (stick_[1]) input.pressed.push_back(stick_[1] < 0 ? Button::Up : Button::Down);
    }
    if (input.hidden) held_ = -1;
    if (held_ >= 0 && SDL_GetTicks64() >= padAt_) {
        padAt_ = SDL_GetTicks64() + (++repeats_ > kSlowOnes ? kQuick : kRepeat);
        input.pressed.push_back(Button(held_));
    }
    input.lookX = look_[0], input.lookY = look_[1];
    return input;
}
}  // namespace mnx::ui
