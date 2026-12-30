// MuseNX2 — SPDX-License-Identifier: MIT
// The console's decoder over a made-up one (tests/fake_console): each picture that is lent comes back before it closes,
// whenever the room is left. It says nothing of the real service.
#include <switch.h>
#include <switch2/video/decoder.h>
#include <SDL2/SDL.h>
#include <cstdio>
#include "media/player.h"
namespace mnx::media { std::unique_ptr<VideoDecoder> makeHardwareDecoder(); }
int main(int, char** argv) {
    using namespace mnx; int bad = 0; const Uint64 t0 = SDL_GetTicks64();
    for (int round = 0; round < 60; round++) {
        SystemClock c; media::VideoFrame kept;
        { media::Player p(argv[1], c, media::makeHardwareDecoder); p.play(); for (const double end = c.now() + round * .01; c.now() < end; SDL_Delay(2)) p.update(); }
    }
    bad += fakeHeldAtClose != 0 || fakeOpen != 0;
    std::printf("decoder: 60 rooms left, %d pictures not given back, %d decoders open, %d out at most, %.1f s\n", fakeHeldAtClose, fakeOpen, fakeMostHeld, double(SDL_GetTicks64() - t0) / 1000);
    return bad;
}
