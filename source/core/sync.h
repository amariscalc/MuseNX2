// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

namespace mnx {
// SDL's primitives in place of <thread> and <mutex>: they behave the same on every devkitA64 and on a computer.
class Mutex {
public:
    Mutex() : m_(SDL_CreateMutex()) {}
    ~Mutex() { SDL_DestroyMutex(m_); }
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;
    void lock() const { SDL_LockMutex(m_); }
    void unlock() const { SDL_UnlockMutex(m_); }
    SDL_mutex* raw() const { return m_; }

private:
    SDL_mutex* m_;
};

class Lock {
public:
    explicit Lock(const Mutex& m) : m_(m) { m_.lock(); }
    ~Lock() { m_.unlock(); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

private:
    const Mutex& m_;
};

class Condition {
public:
    Condition() : c_(SDL_CreateCond()) {}
    ~Condition() { SDL_DestroyCond(c_); }
    Condition(const Condition&) = delete;
    Condition& operator=(const Condition&) = delete;
    void wake() { SDL_CondBroadcast(c_); }
    void wait(const Mutex& m, unsigned ms) { SDL_CondWaitTimeout(c_, m.raw(), ms); }

private:
    SDL_cond* c_;
};
}  // namespace mnx
