// MuseNX2 — SPDX-License-Identifier: MIT
#include <SDL2/SDL.h>

#include "core/log.h"
#include "platform/platform.h"
#include "ui/app.h"

namespace {
// SDL's window on the console is made before anything else can fail, so an error has no screen: it goes to the log.
int fail(const char* what) {
    mnx::logf("%s: %s", what, SDL_GetError());
    mnx::logClose();
    SDL_Quit();
    mnx::platform::exit();
    return 1;
}
}  // namespace

int main(int, char**) {
    using namespace mnx;
    const bool assets = platform::init();
    logOpen(platform::dataPath("musenx2.log").c_str());
    if (!assets) logf("the application's files do not open");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    SDL_SetHint(SDL_HINT_RENDER_BATCHING, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_TIMER) < 0) return fail("SDL_Init");
    SDL_Window* window = SDL_CreateWindow("MuseNX2", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1920, 1080, 0);
    if (!window) return fail("SDL_CreateWindow");
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) return fail("SDL_CreateRenderer");
    {
        SystemClock clock;
        ui::InputReader reader;
        // No transport to Muse in this version: the session says so, and nothing pretends to be connected.
        ui::App app(renderer, clock, nullptr, audio::makeCaptureDevice());
        while (app.frame(reader.read(1920, 1080))) {
        }
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    logf("closed");
    logClose();
    SDL_Quit();
    platform::exit();
    return 0;
}
