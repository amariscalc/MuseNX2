// MuseNX2 — SPDX-License-Identifier: MIT
// The library, with all the rooms at a glance, and the editor, which makes new ones out of what there is.
#include <sys/stat.h>

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "core/zip.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr int kAcross = 4, kDown = 2;
}  // namespace

// The first picture of each room, decoded once by a thread: the library does not keep a video open for each one.
struct App::Thumbs {
    struct One {
        media::VideoFrame frame;
        VideoTexture texture;
        bool asked = false, there = false;
    };
    std::map<std::string, One> all;  // by file; `frame` and `there` under the mutex
    std::vector<std::string> wanted;
    Mutex mutex;
    Condition changed;
    bool stop = false;
    SDL_Thread* thread = nullptr;

    Thumbs() {
        thread = SDL_CreateThread([](void* p) {
            platform::enterWorker();
            static_cast<Thumbs*>(p)->run();
            return 0;
        }, "thumbs", this);
    }
    ~Thumbs() {
        {
            Lock lock(mutex);
            stop = true;
            changed.wake();
        }
        if (thread) SDL_WaitThread(thread, nullptr);
    }
    void run() {
        for (;;) {
            std::string file;
            {
                Lock lock(mutex);
                while (!stop && wanted.empty()) changed.wait(mutex, 500);
                if (stop) return;
                file = wanted.back();
                wanted.pop_back();
            }
            media::Clip clip;
            std::string error;
            media::VideoFrame frame;
            media::AudioChunk sound;
            bool got = false;
            if (clip.open(file, {}, error))
                for (int i = 0; i < 200 && !got; i++) {
                    const auto item = clip.next(frame, sound);
                    got = item == media::Clip::Item::Video;
                    if (item == media::Clip::Item::End || item == media::Clip::Item::Error) break;
                }
            Lock lock(mutex);
            if (got) all[file].frame = frame, all[file].there = true;
        }
    }
    VideoTexture* get(const std::string& file, SDL_Renderer* renderer) {
        Lock lock(mutex);
        One& o = all[file];
        if (!o.asked) o.asked = true, wanted.push_back(file), changed.wake();
        if (o.there) o.texture.upload(renderer, o.frame), o.frame = {}, o.there = false;
        return o.texture.get() ? &o.texture : nullptr;
    }
};
void App::ThumbsDelete::operator()(Thumbs* t) const { delete t; }

std::vector<int> App::shelf() const {
    std::vector<int> out;
    for (int i = 0; i < int(views_.size()); i++) {
        const bool ok = shelf_ == 0 || (shelf_ == 1 && prefs(i).favourite) || (shelf_ == 2 && views_[size_t(i)]->room().fromUser);
        if (ok) out.push_back(i);
    }
    return out;
}

// A room of the user's that is new, or has changed, or is not there any more. Its place among the others.
int App::placeRoom(const std::string& id) {
    rooms::Room room;
    std::string error;
    bool there = rooms::loadRoom(platform::dataPath("rooms/" + id), room, error);
    room.fromUser = true;
    if (there && !room.base.empty()) {
        rooms::Catalog one = catalog_;
        const int at = one.find(id);
        if (at >= 0) one.rooms[size_t(at)] = room;
        else one.rooms.push_back(room);
        one.settle();
        const int now = one.find(id);
        there = now >= 0;
        if (there) room = one.rooms[size_t(now)];
    }
    int i = catalog_.find(id);
    // What it brought of its own maker's is needed by its things, and joins the others; what is there is not written over.
    if (const std::string from = room.path + "/things3d"; there && isFolder(from)) {
        ::mkdir(platform::dataPath("things3d").c_str(), 0777);
        for (const std::string& f : listFolder(from, false))
            if (const std::string to = platform::dataPath("things3d/" + f); plainName(f) && !isFile(to)) copyFile(from + "/" + f, to);
        WorldView::readKinds();
    }
    output_.setRoom(nullptr);
    if (there && i >= 0) {
        catalog_.rooms[size_t(i)] = room;
        views_[size_t(i)] = std::make_unique<RoomView>(room, clock_, hardware());
    } else if (there) {
        i = int(views_.size());
        catalog_.rooms.push_back(room);
        views_.push_back(std::make_unique<RoomView>(room, clock_, hardware()));
    } else if (i >= 0) {
        if (fullRoom_ == i) full_ = false, fullAt_ = 0;
        catalog_.rooms.erase(catalog_.rooms.begin() + i);
        views_.erase(views_.begin() + i);
        if (selected_ >= i) selected_ = std::max(0, selected_ - 1);
        fullRoom_ = std::min(fullRoom_, std::max(0, int(views_.size()) - 1));
        slideFrom_ = -1;
        i = -1;
    }
    once_.clear();
    return i;
}

void App::handleLibrary(Button b) {
    const auto list = shelf();
    const int side = b == Button::Right ? 1 : b == Button::Left ? -1 : 0, down = b == Button::Down ? 1 : b == Button::Up ? -1 : 0, n = int(list.size());
    if (side || down) shelfAt_ = std::clamp(shelfAt_ + side + down * kAcross, 0, std::max(0, n - 1));
    if (b == Button::Minus) return act(kImport);
    if (b == Button::Plus) return act(kShelf + (shelf_ + 1) % 3);
    if (shelfAt_ >= n) return;
    const int i = list[size_t(shelfAt_)];
    if (b == Button::A) act(kBooks + shelfAt_);
    if (b == Button::X) views_[size_t(i)]->world() ? startCreator(i) : startEditor(i);
    if (b == Button::Y) {
        Config::Room p = prefs(i);
        p.favourite = !p.favourite;
        setPrefs(i, p);
    }
}

void App::drawThumb(int i, const Rect& r, float radius, float a) {
    RoomView& v = *views_[size_t(i)];
    if (screen_ == Screen::Library && !editing_) {
        const auto list = shelf();
        const bool chosen = shelfAt_ < int(list.size()) && list[size_t(shelfAt_)] == i;
        if (chosen && now_ - shelfSince_ > .45 && v.visible()) {  // the one under the mark is the room itself, small
            v.draw(canvas_, r, v.live() ? 0 : radius, 1, a);
            drawCharacter(i, r, 1, a);
            v.drawFront(canvas_, r, 1, a);
            return v.drawAir(canvas_, v.room(), r, effects() * .5f, a);
        }
        if (v.live()) return drawLiveThumb(i, r, a);
    }
    if (v.live()) {
        v.setPlaying(true);
        v.update(renderer_);
        return v.draw(canvas_, r, radius, 1, a);
    }
    if (!thumbs_) thumbs_.reset(new Thumbs);
    const VideoTexture* t = thumbs_->get(v.room().clip("loop", rooms::isNight(hour_)), renderer_);
    if (!t) return drawIndicator(canvas_, r.cx(), r.cy(), 9, {v.room().r, v.room().g, v.room().b, .5f, 1, 0}, avatar::State::Connecting, now_, a);
    const float video = float(t->width()) / float(t->height()), place = r.w / r.h;
    canvas_.image(t->get(), r, radius, video > place ? Rect{(1 - place / video) / 2, 0, place / video, 1} : Rect{0, (1 - video / place) / 2, 1, video / place}, a);
}

// A drawn room has a thousand shapes: small and not chosen, it is a picture of itself, painted again now and then.
void App::drawLiveThumb(int i, const Rect& r, float a) {
    RoomView& v = *views_[size_t(i)];
    Live& t = liveThumbs_[v.room().id];
    if (now_ - t.at > (t.texture ? 4 : 0) && liveThumbAt_ != now_) {
        liveThumbAt_ = now_;
        if (!t.texture && SDL_RenderTargetSupported(renderer_)) {
            t.texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, 480, 270);
            if (t.texture) SDL_SetTextureScaleMode(t.texture, SDL_ScaleModeLinear);
        }
        const bool was = v.playing();
        v.setPlaying(true);
        v.update(renderer_);
        v.setPlaying(was);
        if (!t.texture) return v.draw(canvas_, r, 0, 1, a);
        if (canvas_.into(t.texture, 480.f / 1280)) {
            const Rect whole{0, 0, 1280, 720};
            v.draw(canvas_, whole, 0, 1, 1);
            drawCharacter(i, whole, 1, 1);
            v.drawFront(canvas_, whole, 1, 1);
            v.drawAir(canvas_, v.room(), whole, .5f, 1);
            canvas_.back();
            t.at = now_;
        }
    }
    if (t.texture && t.at > 0) canvas_.image(t.texture, r, 14, {0, 0, 1, 1}, a);
}

void App::drawLibrary(float a) {
    const char* const names[] = {tr("Todas", "All"), tr("Favoritas", "Favourites"), tr("Mías", "Mine")};
    float x = 46;
    for (int i = 0; i < 3; i++) {
        const float w = canvas_.textWidth(names[i], Font::Bold, 17) + 38;
        const Rect r{x, 98, w, 38};
        if (i == shelf_) canvas_.round(r, 19, accent_.alpha(a), accent_.alpha(a));
        else canvas_.glass(r, 19, a);
        canvas_.text(r.cx(), r.cy(), names[i], Font::Bold, 17, (i == shelf_ ? Color{.03f, .07f, .12f, 1} : kMuted).alpha(a), Align::Center);
        taps_.push_back({r, kShelf + i});
        x += w + 10;
    }
    button({888, 96, 164, 42}, tr("Importar ZIP", "Bring in a ZIP"), kImport, false, a);
    button({1064, 96, 172, 42}, isFile(platform::dataPath("draft/room.ini")) ? tr("Seguir borrador", "Go on") : tr("Nueva habitación", "New room"), kNew, true, a);
    const auto list = shelf();
    shelfAt_ = std::clamp(shelfAt_, 0, std::max(0, int(list.size()) - 1));
    if (list.empty()) canvas_.text(640, 360, shelf_ == 1 ? tr("Aún no hay favoritas", "No favourites yet") : tr("Aún no has hecho ninguna", "You have not made any yet"), Font::Bold, 24, kMuted.alpha(a), Align::Center);
    const int top = std::max(0, shelfAt_ / kAcross - kDown + 1);
    for (int k = 0; k < kAcross * kDown && top * kAcross + k < int(list.size()); k++) {
        const int at = top * kAcross + k, i = list[size_t(at)];
        const rooms::Room& room = views_[size_t(i)]->room();
        const Rect r{44 + float(k % kAcross) * 300, 156 + float(k / kAcross) * 246, 290, 163};
        canvas_.round(r, 0, Color{.05f, .08f, .15f, a}, Color{.04f, .06f, .12f, a});
        drawThumb(i, r, views_[size_t(i)]->live() ? 0 : 14, a);
        canvas_.outline({r.x - 1, r.y - 1, r.w + 2, r.h + 2}, 14, 1.2f, Color{1, 1, 1, .16f * a});
        if (at == shelfAt_) focus(r, 14, a);
        canvas_.text(r.x + 4, r.y + r.h + 22, tr(room.titleEs.c_str(), room.titleEn.c_str()), Font::Bold, 18, kWhite.alpha(a), Align::Left, 250);
        const std::string who = characterOf(i);
        const int c = cast_.find(who);
        canvas_.text(r.x + 4, r.y + r.h + 44, c >= 0 ? tr(cast_.packs[size_t(c)].nameEs.c_str(), cast_.packs[size_t(c)].nameEn.c_str()) : tr("Sin personaje aparte", "No separate character"), Font::Regular, 14, kMuted.alpha(a), Align::Left, 270);
        if (prefs(i).favourite) canvas_.ellipse(r.x + r.w - 12, r.y + r.h + 22, 6, 6, Color{1, .52f, .62f, a}, Color{1, .52f, .62f, a});
        taps_.push_back({{r.x, r.y, r.w, r.h + 56}, kBooks + at});
    }
    drawHints({{"A", tr("Abrir", "Open")}, {"X", tr("Editar", "Edit")}, {"Y", tr("Favorita", "Favourite")}, {"−", tr("Importar", "Bring in")}, {"+", tr("Filtro", "Filter")}, {"B", tr("Habitaciones", "Rooms")}}, a);
}

}  // namespace mnx::ui
