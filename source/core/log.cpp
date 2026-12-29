// MuseNX2 — SPDX-License-Identifier: MIT
#include "core/log.h"

#include <SDL2/SDL.h>
#include <cstdarg>
#include <cstdio>

namespace mnx {
namespace {
FILE* file = nullptr;
SDL_SpinLock lock = 0;
}  // namespace

bool logOpen(const char* path) {
    logClose();
    file = std::fopen(path, "w");
    return file != nullptr;
}

void logClose() {
    if (file) std::fclose(file);
    file = nullptr;
}

void logf(const char* format, ...) {
    char line[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    SDL_AtomicLock(&lock);
    if (file) {
        std::fprintf(file, "[%9.3f] %s\n", SDL_GetTicks64() / 1000.0, line);
        std::fflush(file);
    }
#ifndef __SWITCH__
    std::fprintf(stderr, "%s\n", line);
#endif
    SDL_AtomicUnlock(&lock);
}
}  // namespace mnx
