// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "core/sync.h"
#include "media/picture.h"

namespace mnx::media {
// Reads and decodes pictures in a thread, so that a big one does not stop the drawing. Whoever asks looks at `done`, and
// makes its texture from the thread that draws, a few megabytes for each picture of the screen.
class PictureLoader {
public:
    struct Job {
        std::string path;
        Matte matte;
        bool gif = false;
        std::atomic<bool> done{false};
        // From here, only once it is done.
        std::vector<Picture> pictures;  // empty: it failed, and `error` says why
        std::string error;
        bool plain = true;              // its background could be taken away, if that was asked
    };
    using Ticket = std::shared_ptr<Job>;  // letting go of it is enough to change one's mind
    static constexpr size_t kEachPicture = 8u << 20;

    PictureLoader();
    ~PictureLoader();
    Ticket ask(const std::string& path, const Matte& matte = {}, bool gif = false);
    void frame() { left_ = kEachPicture; }  // once for each picture of the screen
    // Whether so many bytes may go to the GPU in this picture. The first ones always may.
    bool upload(size_t bytes);

    static PictureLoader* shared;  // the application's; without one, everything is done at once
    static Ticket want(const std::string& path, const Matte& matte = {}, bool gif = false);
    static bool may(size_t bytes) { return !shared || shared->upload(bytes); }

private:
    static void work(Job& job);
    void run();
    Mutex mutex_;
    Condition changed_;
    std::deque<Ticket> jobs_;
    bool stop_ = false;
    size_t left_ = kEachPicture;
    SDL_Thread* thread_ = nullptr;
};
}  // namespace mnx::media
