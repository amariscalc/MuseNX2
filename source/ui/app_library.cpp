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
constexpr int kAcross = 4, kDown = 2, kEditRows = 10;
constexpr unsigned kAccents[] = {0x40D6C6, 0x68B8FF, 0x967AFF, 0xFF7FB2, 0xFF9E6B, 0xFFD166, 0x8BD96B, 0xE8EDF5};
const char* const kAmbiences[] = {"", "garden", "rain", "night"};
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
    if (b == Button::X) startEditor(i);
    if (b == Button::Y) {
        Config::Room p = prefs(i);
        p.favourite = !p.favourite;
        setPrefs(i, p);
    }
}

void App::drawThumb(int i, const Rect& r, float radius, float a) {
    RoomView& v = *views_[size_t(i)];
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

void App::drawLibrary(float a) {
    const char* const names[] = {tr("Todas", "All"), tr("Favoritas", "Favourites"), tr("Mías", "Mine")};
    float x = 46;
    for (int i = 0; i < 3; i++) {
        const float w = canvas_.textWidth(names[i], Font::Bold, 17) + 38;
        const Rect r{x, 98, w, 38};
        canvas_.round(r, 19, (i == shelf_ ? accent_ : kPanel).alpha(a), (i == shelf_ ? accent_ : kPanel).alpha(a));
        canvas_.text(r.cx(), r.cy(), names[i], Font::Bold, 17, (i == shelf_ ? Color{.03f, .07f, .12f, 1} : kMuted).alpha(a), Align::Center);
        taps_.push_back({r, kShelf + i});
        x += w + 10;
    }
    button({888, 96, 164, 42}, tr("Importar ZIP", "Bring in a ZIP"), kImport, false, a);
    button({1064, 96, 172, 42}, tr("Nueva habitación", "New room"), kNew, true, a);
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
        canvas_.outline({r.x - 2, r.y - 2, r.w + 4, r.h + 4}, 14, at == shelfAt_ ? 3 : 1.2f, at == shelfAt_ ? Color{room.r, room.g, room.b, a} : Color{1, 1, 1, .16f * a});
        canvas_.text(r.x + 4, r.y + r.h + 22, tr(room.titleEs.c_str(), room.titleEn.c_str()), Font::Bold, 18, kWhite.alpha(a), Align::Left, 250);
        const std::string who = characterOf(i);
        const int c = cast_.find(who);
        canvas_.text(r.x + 4, r.y + r.h + 44, c >= 0 ? tr(cast_.packs[size_t(c)].nameEs.c_str(), cast_.packs[size_t(c)].nameEn.c_str()) : tr("Sin personaje aparte", "No separate character"), Font::Regular, 14, kMuted.alpha(a), Align::Left, 270);
        if (prefs(i).favourite) canvas_.ellipse(r.x + r.w - 12, r.y + r.h + 22, 6, 6, Color{1, .52f, .62f, a}, Color{1, .52f, .62f, a});
        taps_.push_back({{r.x, r.y, r.w, r.h + 56}, kBooks + at});
    }
    drawHints({{"A", tr("Abrir", "Open")}, {"X", tr("Editar", "Edit")}, {"Y", tr("Favorita", "Favourite")}, {"−", tr("Importar", "Bring in")}, {"+", tr("Filtro", "Filter")}, {"B", tr("Habitaciones", "Rooms")}}, a);
}

// ---- The editor ----------------------------------------------------------------------------------------------------

void App::startEditor(int index) {
    if (views_.empty()) return;
    draftAt_ = std::clamp(index, 0, int(views_.size()) - 1);
    const rooms::Room& from = views_[size_t(draftAt_)]->room();
    const Config::Room p = prefs(draftAt_);
    draft_ = from;
    draftAvatar_ = p.avatar;
    // What was moved in Avatars becomes the room's own.
    draft_.avatarX = std::clamp(draft_.avatarX + p.x, 0.f, 1.f), draft_.avatarY = std::clamp(draft_.avatarY + p.y + from.avatarSize * (1 - p.size) * .5f, 0.f, 1.f), draft_.avatarSize = std::clamp(draft_.avatarSize * p.size, .02f, 1.f);
    if (!from.fromUser) {  // what comes with MuseNX2 is not changed: a new one leans on it
        draft_.id.clear();
        draft_.base = from.id;
        draft_.titleEs += tr(" (mía)", " (mine)"), draft_.titleEn += " (mine)";
        draft_.fromUser = true;
    }
    editRow_ = 0;
    eraseAsked_ = false;
    editing_ = true;
}

void App::changeDraft(int row, int step) {
    if (row != 9) eraseAsked_ = false;
    switch (row) {
        case 0: {
            if (draft_.base.empty()) return say(tr("Esta habitación tiene su propio vídeo", "This room has a video of its own"));
            for (int k = 0, i = draftAt_; k < int(views_.size()); k++) {
                i = (i + step + int(views_.size())) % int(views_.size());
                const rooms::Room& r = views_[size_t(i)]->room();
                if (!r.base.empty()) continue;  // only from the ones that have something of their own
                draftAt_ = i;
                draft_.base = r.id;
                break;
            }
            break;
        }
        case 1: {
            std::string s;
            if (platform::askText(tr("Nombre de la habitación", "The room's name"), 40, s) && !s.empty()) draft_.titleEs = draft_.titleEn = s;
            break;
        }
        case 2: {
            int at = 0;
            for (int i = 0; i < 8; i++)
                if (std::fabs(float(kAccents[i] >> 16 & 255) / 255 - draft_.r) + std::fabs(float(kAccents[i] >> 8 & 255) / 255 - draft_.g) < .02f) at = i;
            const unsigned c = kAccents[(at + step + 8) % 8];
            draft_.r = float(c >> 16 & 255) / 255, draft_.g = float(c >> 8 & 255) / 255, draft_.b = float(c & 255) / 255;
            break;
        }
        case 3: {  // "", the usual one, and then each character
            int at = 0;
            const int n = int(castOrder_.size()) + 1;
            for (int i = 1; i < n; i++)
                if (castOrder_[size_t(i - 1)] == draftAvatar_) at = i;
            at = (at + step + n) % n;
            draftAvatar_ = at ? castOrder_[size_t(at - 1)] : "";
            draft_.drawnAvatar = draftAvatar_ != "none";
            break;
        }
        case 4: draft_.avatarSize = std::clamp(draft_.avatarSize + float(step) * .02f, .08f, 1.f); break;
        case 5: draft_.avatarX = std::clamp(draft_.avatarX + float(step) * .02f, 0.f, 1.f); break;
        case 6: draft_.avatarY = std::clamp(draft_.avatarY - float(step) * .02f, 0.f, 1.f); break;
        case 7: {
            int at = 0;
            for (int i = 0; i < 4; i++)
                if (draft_.ambience == kAmbiences[i]) at = i;
            draft_.ambience = kAmbiences[(at + step + 4) % 4];
            break;
        }
        case 8: {
            const std::string shelf = platform::dataPath("rooms");
            ::mkdir(shelf.c_str(), 0777);
            if (draft_.id.empty())
                for (int n = 1; draft_.id.empty() || isFolder(shelf + "/" + draft_.id) || catalog_.find(draft_.id) >= 0; n++) draft_.id = "my-room-" + std::to_string(n);
            ::mkdir((shelf + "/" + draft_.id).c_str(), 0777);
            if (!draft_.base.empty()) draft_.scene.clear();  // the base gives it
            if (!rooms::saveRoom(shelf + "/" + draft_.id, draft_)) return say(tr("No se ha podido guardar", "It could not be saved"));
            editing_ = false;
            const int i = placeRoom(draft_.id);
            if (i < 0) return say(tr("No se ha podido guardar", "It could not be saved"));
            Config::Room p = prefs(i);
            p.avatar = draftAvatar_, p.size = 1, p.x = p.y = 0;
            setPrefs(i, p);
            choose(i);
            return say(tr("Habitación guardada", "Room saved"));
        }
        case 9: {
            if (draft_.id.empty()) return void(editing_ = false);
            if (!eraseAsked_) return eraseAsked_ = true, say(tr("Pulsa otra vez para borrarla del todo", "Press again to delete it for good"));
            const std::string id = draft_.id;
            for (const rooms::Room& r : catalog_.rooms)
                if (r.base == id) return say(tr("Otra habitación usa su vídeo", "Another room uses its video"));
            editing_ = eraseAsked_ = false;
            output_.setRoom(nullptr);
            if (const int i = catalog_.find(id); i >= 0) views_[size_t(i)]->setPlaying(false), views_[size_t(i)]->release(true);
            removeFolder(platform::dataPath("rooms/" + id));
            config_.rooms.erase(id);
            saveConfig();
            placeRoom(id);
            return say(tr("Habitación borrada", "Room deleted"));
        }
        default: break;
    }
}

void App::handleEditor(Button b) {
    if (b == Button::B) return void(editing_ = false);
    if (b == Button::Up || b == Button::Down) editRow_ = (editRow_ + (b == Button::Down ? 1 : kEditRows - 1)) % kEditRows;
    if (b == Button::Left || b == Button::Right) {
        if (editRow_ < 8 && editRow_ != 1) changeDraft(editRow_, b == Button::Right ? 1 : -1);
    }
    if (b == Button::A) changeDraft(editRow_, 1);
    if (b == Button::X) changeDraft(8, 1);
    if (b == Button::Y && !draft_.id.empty()) exportFolder(platform::dataPath("rooms/" + draft_.id), draft_.id);
}

void App::drawEditor(float a) {
    canvas_.text(46, 118, draft_.id.empty() ? tr("Nueva habitación", "New room") : tr("Editar habitación", "Edit the room"), Font::Bold, 26, kWhite.alpha(a));
    drawThumb(draftAt_, kEditStage, 0, a);
    if (views_[size_t(draftAt_)]->live() || views_[size_t(draftAt_)]->visible()) drawCharacter(draftAt_, kEditStage, 1, a);
    else if (AvatarView* v = castView(characterOf(draftAt_))) {  // the video is not open: the picture has its shape
        const float h = kEditStage.h * draft_.avatarSize;
        v->draw(canvas_, kEditStage.x + kEditStage.w * draft_.avatarX, kEditStage.y + kEditStage.h * draft_.avatarY + h / 2, h, a);
    }
    canvas_.outline(kEditStage, 4, 2.4f, Color{draft_.r, draft_.g, draft_.b, a});
    canvas_.text(kEditStage.x, kEditStage.y + kEditStage.h + 30, tr("Arrastra el personaje con el dedo para ponerlo en su sitio", "Drag the character with a finger to its place"), Font::Regular, 16, kMuted.alpha(a));
    const rooms::Room& base = views_[size_t(draftAt_)]->room();
    const int c = cast_.find(draftAvatar_);
    const char* const sounds[] = {tr("Ninguno", "None"), tr("Jardín", "Garden"), tr("Lluvia", "Rain"), tr("Noche", "Night")};
    int sound = 0;
    for (int i = 0; i < 4; i++)
        if (draft_.ambience == kAmbiences[i]) sound = i;
    const struct { std::string name, value; } rows[kEditRows] = {
        {tr("Fondo", "Background"), draft_.base.empty() ? tr("Su propio vídeo", "Its own video") : tr(base.titleEs.c_str(), base.titleEn.c_str())}, {tr("Nombre", "Name"), tr(draft_.titleEs.c_str(), draft_.titleEn.c_str())}, {tr("Color", "Colour"), ""},
        {tr("Personaje", "Character"), draftAvatar_.empty() ? draft_.drawnAvatar ? tr("El de siempre", "The usual one") : tr("El del vídeo", "The video's") : c >= 0 ? tr(cast_.packs[size_t(c)].nameEs.c_str(), cast_.packs[size_t(c)].nameEn.c_str()) : draftAvatar_ == "none" ? tr("Nadie", "Nobody") : "Muse"},
        {tr("Tamaño", "Size"), format("%.0f %%", double(draft_.avatarSize) * 100)}, {tr("Izquierda y derecha", "Left and right"), format("%.0f", double(draft_.avatarX) * 100)}, {tr("Abajo y arriba", "Down and up"), format("%.0f", 100 - double(draft_.avatarY) * 100)},
        {tr("Ambiente", "Ambience"), sounds[sound]}, {tr("Guardar", "Save"), ""}, {draft_.id.empty() ? tr("Descartar", "Discard") : eraseAsked_ ? tr("¿Borrar de verdad?", "Really delete it?") : tr("Borrar", "Delete"), ""}};
    for (int i = 0; i < kEditRows; i++) {
        const Rect r{846, 96 + float(i) * 56, 394, 50};
        canvas_.round(r, 17, (i == 8 ? accent_.alpha(.85f) : kPanel).alpha(a), (i == 8 ? accent_.alpha(.85f) : kPanel).alpha(a));
        if (i == editRow_) canvas_.outline(r, 17, 2.2f, kWhite.alpha(.8f * a));
        const Color ink = i == 8 ? Color{.03f, .07f, .12f, a} : i == 9 ? Color{1, .55f, .58f, a} : kWhite.alpha(a);
        canvas_.text(r.x + 20, r.cy(), rows[i].name, Font::Bold, 17, ink);
        if (i == 2) canvas_.ellipse(r.x + r.w - 34, r.cy(), 13, 13, Color{draft_.r, draft_.g, draft_.b, a}, Color{draft_.r, draft_.g, draft_.b, a});
        else canvas_.text(r.x + r.w - 20, r.cy(), rows[i].value, Font::Regular, 16, kMuted.alpha(a), Align::Right, 200);
        taps_.push_back({r, kEdit + i});
    }
    drawHints({{"‹ ›", tr("Cambiar", "Change")}, {"A", tr("Aceptar", "Accept")}, {"X", tr("Guardar", "Save")}, {"Y", tr("Exportar ZIP", "Take out a ZIP")}, {"B", tr("Salir sin guardar", "Leave without saving")}}, a);
}
}  // namespace mnx::ui
