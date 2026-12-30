// MuseNX2 — SPDX-License-Identifier: MIT
#include <SDL2/SDL.h>

#include "core/closing.h"
#include "core/guard.h"
#include "core/log.h"
#include "core/version.h"
#include "core/watchdog.h"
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
    const Uint64 born = SDL_GetPerformanceCounter();
    const bool assets = platform::init();
    Guard guard;
    guard.begin(platform::dataPath(""), platform::dataPath("musenx2.log"), MUSENX2_VERSION);  // before the log begins again
    logOpen(platform::dataPath("musenx2.log").c_str());
    guard.step("graphics");
    if (!assets) logf("the application's files do not open");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    SDL_SetHint(SDL_HINT_RENDER_BATCHING, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_TIMER) < 0) return fail("SDL_Init");
    SDL_Window* window = SDL_CreateWindow("MuseNX2", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1920, 1080, 0);
    if (!window) return fail("SDL_CreateWindow");
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) return fail("SDL_CreateRenderer");
    Closing closing(guard, 9);  // the console waits for 15
    {
        SystemClock clock;
        ui::InputReader reader;
        const double before = double(SDL_GetPerformanceCounter() - born) / double(SDL_GetPerformanceFrequency());
        ui::App app(renderer, clock, nullptr, guard.safe() ? nullptr : audio::makeCaptureDevice(), true, &guard);
        app.setStarted(before);
        app.setClosing(&closing);
        Watchdog watch;
        for (int n = 0;; n++) {
            const double began = clock.now();
            const ui::Input input = reader.read(1920, 1080);
            if (input.hidden) watch.rest(true);
            if (input.shown) watch.rest(false);
            if (!app.frame(input)) break;
            watch.beat();
            if (n % 30 == 0) watch.doing(app.doing());
            if (n % 120 == 0) app.setPads(reader.pads());
            // Asleep, it draws less often: the battery lasts longer. A finger or a button is seen within one of these.
            const double left = app.rest() - (clock.now() - began);
            if (left > .002) SDL_Delay(Uint32(left * 1000));
        }
        closing.begin();
    }
    closing.step("window");
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    closing.step("SDL");
    SDL_Quit();
    closing.step("services");
    platform::exit();
    closing.done();
    guard.end();
    logf("closed");
    logClose();
    return 0;
}
