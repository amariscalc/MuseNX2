// MuseNX2 — SPDX-License-Identifier: MIT
#include "media/loader.h"

#include "platform/platform.h"

namespace mnx::media {
PictureLoader* PictureLoader::shared = nullptr;

PictureLoader::PictureLoader() {
    thread_ = SDL_CreateThread([](void* me) {
        platform::enterWorker();
        static_cast<PictureLoader*>(me)->run();
        return 0;
    }, "pictures", this);
}

PictureLoader::~PictureLoader() {
    {
        Lock lock(mutex_);
        stop_ = true;
        changed_.wake();
    }
    if (thread_) SDL_WaitThread(thread_, nullptr);
}

void PictureLoader::work(Job& j) {
    if (j.gif) {
        if (!loadGif(j.path, j.pictures, j.error)) j.pictures.clear();
    } else {
        Picture p;
        if (loadPicture(j.path, p, j.error)) j.pictures.push_back(std::move(p));
    }
    for (Picture& p : j.pictures)
        if (j.matte.kind != Matte::Kind::None) j.plain = cutOut(j.matte, p.rgba, p.width, p.height) && j.plain;
    j.done = true;
}

void PictureLoader::run() {
    for (;;) {
        Ticket next;
        {
            Lock lock(mutex_);
            while (!stop_ && jobs_.empty()) changed_.wait(mutex_, 500);
            if (stop_) return;
            next = std::move(jobs_.front());
            jobs_.pop_front();
        }
        if (next.use_count() > 1) work(*next);  // whoever wanted it may have gone
    }
}

PictureLoader::Ticket PictureLoader::ask(const std::string& path, const Matte& matte, bool gif) {
    auto job = std::make_shared<Job>();
    job->path = path, job->matte = matte, job->gif = gif;
    if (!thread_) return work(*job), job;
    Lock lock(mutex_);
    jobs_.push_back(job);
    changed_.wake();
    return job;
}

PictureLoader::Ticket PictureLoader::want(const std::string& path, const Matte& matte, bool gif) {
    if (shared) return shared->ask(path, matte, gif);
    auto job = std::make_shared<Job>();
    job->path = path, job->matte = matte, job->gif = gif;
    return work(*job), job;
}

bool PictureLoader::upload(size_t bytes) {
    if (left_ < kEachPicture && bytes > left_) return false;
    left_ -= std::min(left_, bytes);
    return true;
}
}  // namespace mnx::media
