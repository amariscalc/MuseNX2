// MuseNX2 — SPDX-License-Identifier: MIT
// The editor: a room out of a background, a character and things, put in their place with a finger. Every change can be
// undone, and the draft is kept on the card while it is being made.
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
constexpr int kEditRows = 15, kSounds = 7, kThingRows = 11, kSeenRows = 10, kShelfAcross = 4;
// In which order the rows of a room are seen; the numbers are changeDraft()'s.
constexpr int kOrder[kEditRows] = {0, 1, 2, 3, 4, 5, 6, 10, 11, 12, 13, 14, 7, 8, 9};
constexpr size_t kMostSteps = 60;
constexpr unsigned kAccents[] = {0x40D6C6, 0x68B8FF, 0x967AFF, 0xFF7FB2, 0xFF9E6B, 0xFFD166, 0x8BD96B, 0xE8EDF5};
const char* const kAmbiences[] = {"", "garden", "rain", "night", "fire", "city", "space"};
template <class T> int placeIn(const std::vector<T>& list, const T& v) {
    const auto i = std::find(list.begin(), list.end(), v);
    return i == list.end() ? 0 : int(i - list.begin());
}
template <class T> const T& turn(const std::vector<T>& list, const T& v, int step) { return list[size_t((placeIn(list, v) + step + int(list.size())) % int(list.size()))]; }
const std::map<std::string, std::pair<const char*, const char*>>& kThingNames() {
        static const std::map<std::string, std::pair<const char*, const char*>> names{{"plant", {"Planta", "Plant"}}, {"lamp", {"Lámpara", "Lamp"}}, {"clock", {"Reloj", "Clock"}}, {"picture", {"Cuadro", "Picture"}}, {"candle", {"Vela", "Candle"}}, {"cushion", {"Cojín", "Cushion"}}, {"rug", {"Alfombra", "Rug"}}, {"shelf", {"Estante", "Shelf"}}, {"lights", {"Guirnalda", "Lights"}}, {"mobile", {"Móvil", "Mobile"}}, {"vase", {"Jarrón", "Vase"}}, {"table", {"Mesa", "Table"}}, {"window", {"Ventana al cielo", "Window to the sky"}}, {"lantern", {"Farolillo", "Lantern"}}, {"neon", {"Neón", "Neon"}}, {"aquarium", {"Acuario", "Aquarium"}}, {"radio", {"Radio", "Radio"}}, {"fountain", {"Fuente", "Fountain"}}, {"weather", {"Cambia el tiempo", "The next weather"}}, {"sound", {"Sonido sí o no", "Sound on or off"}},
            {"still", {"Quieto", "Still"}}, {"sway", {"Se mece", "It sways"}}, {"float", {"Flota", "It floats"}}, {"spin", {"Gira", "It spins"}}, {"pulse", {"Late", "It beats"}}, {"none", {"Nada", "Nothing"}}, {"switch", {"Se enciende", "On and off"}}, {"jump", {"Salta", "It jumps"}}, {"talk", {"Conversar", "Talk"}}, {"wave", {"Saluda", "A greeting"}}};
    return names;
}
}  // namespace

// ---- Steps back and forward, and the draft on the card -------------------------------------------------------------

void App::remember() {
    undo_.push_back({draft_, draftAvatar_, draftAt_, propAt_});
    if (undo_.size() > kMostSteps) undo_.erase(undo_.begin());
    redo_.clear();
    draftChanged_ = true;
}

void App::stepBack(bool forward) {
    std::vector<Step>&from = forward ? redo_ : undo_, &to = forward ? undo_ : redo_;
    if (from.empty()) return say(forward ? tr("No hay nada que rehacer", "Nothing to redo") : tr("No hay nada que deshacer", "Nothing to undo"));
    to.push_back({draft_, draftAvatar_, draftAt_, propAt_});
    draft_ = from.back().room, draftAvatar_ = from.back().avatar, draftAt_ = from.back().at, propAt_ = from.back().prop;
    from.pop_back();
    draftChanged_ = true;
}

void App::keepDraft() {
    if (!editing_ || !draftChanged_ || touching_ || now_ - draftAtTime_ < 2) return;
    draftAtTime_ = now_;
    draftChanged_ = false;
    const std::string f = platform::dataPath("draft");
    ::mkdir(f.c_str(), 0777);
    rooms::Room r = draft_;
    if (!r.base.empty()) r.scene.clear();
    if (!rooms::saveRoom(f, r)) return logf("editor: the draft could not be kept");
    Config::Room p;  // what a room.ini does not have
    if (FILE* o = std::fopen((f + "/draft.txt").c_str(), "wb")) {
        std::fprintf(o, "%s\n%s\n%s\n", draft_.id.empty() ? "-" : draft_.id.c_str(), draftAvatar_.empty() ? "-" : draftAvatar_.c_str(), views_[size_t(draftAt_)]->room().id.c_str());
        std::fclose(o);
    }
}

void App::dropDraft() {
    choosing_ = false;
    editing_ = eraseAsked_ = false;
    removeFolder(platform::dataPath("draft"));
    if (draftAt_ < int(views_.size())) views_[size_t(draftAt_)]->props().set(views_[size_t(draftAt_)]->room().props);
}

bool App::resumeDraft() {
    const std::string f = platform::dataPath("draft");
    std::vector<uint8_t> raw;
    if (views_.empty() || !readFile(f + "/draft.txt", raw, 1000)) return false;
    std::vector<std::string> l(1);
    for (uint8_t c : raw) c == '\n' ? l.push_back("") : l.back().push_back(char(c));
    rooms::Room r;
    std::string error;
    const int at = l.size() > 2 ? catalog_.find(l[2]) : -1;
    if (at < 0 || !(rooms::loadRoom(f, r, error) || !r.base.empty())) return removeFolder(f), false;
    startEditor(at);
    const rooms::Room was = draft_;
    draft_.titleEs = r.titleEs, draft_.titleEn = r.titleEn, draft_.r = r.r, draft_.g = r.g, draft_.b = r.b, draft_.props = r.props, draft_.ambience = r.ambience;
    draft_.light = r.light, draft_.lightPower = r.lightPower, draft_.hours = r.hours, draft_.weather = r.weather, draft_.shadows = r.shadows;
    draft_.drawnAvatar = r.drawnAvatar, draft_.avatarX = r.avatarX, draft_.avatarY = r.avatarY, draft_.avatarSize = r.avatarSize;
    draft_.id = l[0] == "-" ? "" : l[0], draft_.base = r.base;
    draftAvatar_ = l[1] == "-" ? "" : l[1];
    say(tr("Aquí está tu borrador", "Here is your draft"));
    return true;
}

std::string App::whereIs(const std::string& picture) const {
    if (!draft_.id.empty())
        if (const std::string own = platform::dataPath("rooms/" + draft_.id + "/" + picture); isFile(own)) return own;
    return platform::dataPath("props/" + picture);
}

std::vector<int> App::editRows() const { return {std::begin(kOrder), std::end(kOrder)}; }

// ---- The room ------------------------------------------------------------------------------------------------------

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
        draft_.shadows = true;
    }
    undo_.clear(), redo_.clear();
    propAt_ = -1;
    onThings_ = draftChanged_ = false;
    editRow_ = 0;
    eraseAsked_ = false;
    editing_ = true;
}

void App::changeDraft(int row, int step) {
    if (row != 9) eraseAsked_ = false;
    if (row < 8 || row > 9) remember();
    draftChanged_ = true;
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
            for (int i = 0; i < kSounds; i++)
                if (draft_.ambience == kAmbiences[i]) at = i;
            draft_.ambience = kAmbiences[(at + step + kSounds) % kSounds];
            break;
        }
        case 10: draft_.light = turn(rooms::Room::lights(), draft_.light, step); break;
        case 11: draft_.lightPower = std::clamp(draft_.lightPower + .1f * float(step), 0.f, 1.f); break;
        case 12: draft_.hours = turn(std::vector<std::string>{"", "day", "dusk", "night"}, draft_.hours, step); break;
        case 13: draft_.weather = turn(rooms::Room::weathers(), draft_.weather, step); break;
        case 14: draft_.shadows = !draft_.shadows; break;
        case 8: {
            const std::string shelf = platform::dataPath("rooms");
            ::mkdir(shelf.c_str(), 0777);
            if (draft_.id.empty())
                for (int n = 1; draft_.id.empty() || isFolder(shelf + "/" + draft_.id) || catalog_.find(draft_.id) >= 0; n++) draft_.id = "my-room-" + std::to_string(n);
            ::mkdir((shelf + "/" + draft_.id).c_str(), 0777);
            if (!draft_.base.empty()) draft_.scene.clear();  // the base gives it
            for (const rooms::Prop& p : draft_.props)  // the pictures go with the room
                if (p.kind == "image" && !isFile(shelf + "/" + draft_.id + "/" + p.file) && !copyFile(whereIs(p.file), shelf + "/" + draft_.id + "/" + p.file)) return say(p.file + tr(": no se ha podido copiar", ": it could not be copied"));
            if (!rooms::saveRoom(shelf + "/" + draft_.id, draft_)) return say(tr("No se ha podido guardar", "It could not be saved"));
            dropDraft();
            const int i = placeRoom(draft_.id);
            if (i < 0) return say(tr("No se ha podido guardar", "It could not be saved"));
            Config::Room p = prefs(i);
            p.avatar = draftAvatar_, p.size = 1, p.x = p.y = 0;
            setPrefs(i, p);
            choose(i);
            return say(tr("Habitación guardada", "Room saved"));
        }
        case 9: {
            if (draft_.id.empty()) return dropDraft();
            if (!eraseAsked_) return eraseAsked_ = true, say(tr("Pulsa otra vez para borrarla del todo", "Press again to delete it for good"));
            const std::string id = draft_.id;
            for (const rooms::Room& r : catalog_.rooms)
                if (r.base == id) return say(tr("Otra habitación usa su vídeo", "Another room uses its video"));
            dropDraft();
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

// ---- Its things ----------------------------------------------------------------------------------------------------

// The pictures that the user has left in /props, after the things that MuseNX2 draws.
std::vector<std::string> App::pictures() const {
    std::vector<std::string> out;
    for (const std::string& f : listFolder(platform::dataPath("props"), false))
        if (plainName(f) && f.size() > 4 && (f.compare(f.size() - 4, 4, ".png") == 0 || f.compare(f.size() - 4, 4, ".jpg") == 0)) out.push_back(f);
    return out;
}

std::string App::thingName(const rooms::Prop& p) const {
    if (p.kind == "image") return p.file.substr(0, p.file.rfind('.'));
    const auto i = kThingNames().find(p.kind);
    return i == kThingNames().end() ? p.kind : tr(i->second.first, i->second.second);
}

// The shelf: all that there is to put, seen as it is.
std::vector<rooms::Prop> App::shelfOfThings() const {
    std::vector<rooms::Prop> all;
    for (const std::string& k : rooms::propKinds()) all.emplace_back().kind = k;
    for (const std::string& f : pictures()) all.emplace_back().kind = "image", all.back().file = f;
    return all;
}

void App::addThing() {
    if (draft_.props.size() >= rooms::kMostProps) return say(tr("No caben más objetos", "No more things fit"));
    choosing_ = true;
    chosenAt_ = std::clamp(chosenAt_, 0, int(shelfOfThings().size()) - 1);
}

void App::putThing(int which) {
    const std::vector<rooms::Prop> all = shelfOfThings();
    choosing_ = false;
    if (which < 0 || which >= int(all.size()) || draft_.props.size() >= rooms::kMostProps) return;
    chosenAt_ = which;
    remember();
    rooms::Prop p = all[size_t(which)];
    p.x = .3f + .1f * float(draft_.props.size() % 5), p.y = .62f;
    draft_.props.push_back(p);
    propAt_ = int(draft_.props.size()) - 1;
    onThings_ = true, editRow_ = 0;
}

void App::changeThing(int row, int step) {
    if (propAt_ < 0 || propAt_ >= int(draft_.props.size())) return addThing();
    remember();
    rooms::Prop& p = draft_.props[size_t(propAt_)];
    switch (row) {
        case 0: {  // what it is: the ones of MuseNX2 and then the user's pictures
            std::vector<std::string> all = rooms::propKinds();
            const size_t own = all.size();
            for (const std::string& f : pictures()) all.push_back("image:" + f);
            const std::string now = p.kind == "image" ? "image:" + p.file : p.kind, next = turn(all, now, step);
            if (size_t(placeIn(all, next)) < own) p.kind = next, p.file.clear();
            else p.kind = "image", p.file = next.substr(6);
            break;
        }
        case 1: p.size = std::clamp(p.size + .02f * float(step), .02f, 1.5f); break;
        case 2: p.turn = std::remainder(p.turn + 5 * float(step), 360.f); break;
        case 3: p.alpha = std::clamp(p.alpha + .1f * float(step), .1f, 1.f); break;
        case 4: p.front = !p.front; break;
        case 5: {  // its order among the others
            const int to = std::clamp(propAt_ + step, 0, int(draft_.props.size()) - 1);
            std::swap(draft_.props[size_t(propAt_)], draft_.props[size_t(to)]);
            propAt_ = to;
            break;
        }
        case 6: p.moves = turn(rooms::propMoves(), p.moves, step); break;
        case 7: p.touch = turn(rooms::propTouches(), p.touch, step); break;
        case 9: p.group = (p.group + step + 6) % 6; break;
        case 10: arrange(step); break;
        case 8:
            if (step > 0 && draft_.props.size() < rooms::kMostProps) {
                rooms::Prop copy = p;
                copy.x = std::min(1.f, copy.x + .05f);
                draft_.props.push_back(copy);
                propAt_ = int(draft_.props.size()) - 1;
            }
            break;
        default: break;
    }
}

// Those of its group, or it alone.
std::vector<size_t> App::together(int index) const {
    std::vector<size_t> out;
    if (index < 0 || index >= int(draft_.props.size())) return out;
    const int g = draft_.props[size_t(index)].group;
    for (size_t i = 0; i < draft_.props.size(); i++)
        if (int(i) == index || (g && draft_.props[i].group == g)) out.push_back(i);
    return out;
}

// The things of a group, one after another in the same way: on one floor, on one line, or with the same room between them.
void App::arrange(int step) {
    std::vector<size_t> all = together(propAt_);
    if (all.size() < 2) return say(tr("Ponle antes el mismo grupo a dos objetos o más", "Give the same group to two things or more first"));
    arrangeBy_ = (arrangeBy_ + step + 4) % 4;
    std::sort(all.begin(), all.end(), [&](size_t a, size_t b) { return draft_.props[a].x < draft_.props[b].x; });
    const rooms::Prop to = draft_.props[size_t(propAt_)];
    const float first = draft_.props[all.front()].x, last = draft_.props[all.back()].x;
    for (size_t k = 0; k < all.size(); k++) {
        rooms::Prop& p = draft_.props[all[k]];
        if (arrangeBy_ == 0) p.y = std::clamp(to.y + (to.size - p.size) / 2, 0.f, 1.f);
        if (arrangeBy_ == 1) p.y = to.y;
        if (arrangeBy_ == 2) p.x = to.x;
        if (arrangeBy_ == 3) p.x = first + (last - first) * float(k) / float(all.size() - 1);
    }
    const char* const es[] = {"Apoyados a la misma altura", "Centrados en una línea", "Uno sobre otro", "Repartidos por igual"};
    const char* const en[] = {"On the same floor", "On one line", "One over another", "The same room between them"};
    say(tr(es[arrangeBy_], en[arrangeBy_]));
}

void App::removeThing() {
    if (propAt_ < 0 || propAt_ >= int(draft_.props.size())) return;
    remember();
    const std::vector<size_t> all = together(propAt_);
    for (size_t k = all.size(); k-- > 0;) draft_.props.erase(draft_.props.begin() + long(all[k]));
    propAt_ = std::min(propAt_, int(draft_.props.size()) - 1);
}

// A finger on the room: it takes what it touches, a thing or the character, and carries it.
void App::grab(float x, float y) {
    const float u = (x - kEditStage.x) / kEditStage.w, v = (y - kEditStage.y) / kEditStage.h;
    PropsView& things = views_[size_t(draftAt_)]->props();
    things.set(draft_.props);
    const bool chosen = onThings_ && things.over(propAt_, u, v);  // the one that is marked goes first, whatever is over it
    const int i = chosen ? propAt_ : things.hit(u, v);
    const std::string who = characterOf(draftAt_);
    AvatarView* c = who.empty() ? nullptr : castView(who);
    const bool on = c && c->hit(x, y) != AvatarView::Part::None;
    grabbed_ = i >= 0 && (chosen || !on || draft_.props[size_t(i)].front) ? i : on || i < 0 ? -1 : i;
    if (grabbed_ >= 0) {
        propAt_ = grabbed_;
        if (!onThings_) onThings_ = true, editRow_ = 0;
        grabX_ = draft_.props[size_t(grabbed_)].x - u, grabY_ = draft_.props[size_t(grabbed_)].y - v;
    } else {
        onThings_ = onThings_ && !on;
        grabX_ = on ? draft_.avatarX - u : 0, grabY_ = on ? draft_.avatarY - v : 0;
    }
    grabbedYet_ = false;
}

void App::carry(float x, float y) {
    if (!grabbedYet_) remember(), grabbedYet_ = true;
    const float u = (x - kEditStage.x) / kEditStage.w + grabX_, v = (y - kEditStage.y) / kEditStage.h + grabY_;
    if (grabbed_ >= 0 && grabbed_ < int(draft_.props.size())) {
        rooms::Prop& p = draft_.props[size_t(grabbed_)];
        const std::vector<size_t> group = together(grabbed_);
        // It catches on the middle, and on what the others have: their centres, and the floor where they stand.
        float gx = std::clamp(u, 0.f, 1.f), gy = std::clamp(v, 0.f, 1.f), bestX = .012f, bestY = .016f;
        guideX_ = guideY_ = -1;
        auto tryX = [&](float line) { if (const float d = std::fabs(u - line); d < bestX) bestX = d, gx = guideX_ = line; };
        auto tryY = [&](float line, float shift) { if (const float d = std::fabs(v + shift - line); d < bestY) bestY = d, gy = line - shift, guideY_ = line; };
        tryX(.5f), tryY(.5f, 0);
        for (size_t i = 0; i < draft_.props.size(); i++)
            if (std::find(group.begin(), group.end(), i) == group.end()) tryX(draft_.props[i].x), tryY(draft_.props[i].y, 0), tryY(draft_.props[i].y + draft_.props[i].size / 2, p.size / 2);
        const float dx = gx - p.x, dy = gy - p.y;
        for (size_t i : group) draft_.props[i].x = std::clamp(draft_.props[i].x + dx, 0.f, 1.f), draft_.props[i].y = std::clamp(draft_.props[i].y + dy, 0.f, 1.f);
    } else {
        draft_.avatarX = std::clamp(u, 0.f, 1.f), draft_.avatarY = std::clamp(v, 0.f, 1.f);
    }
    draftChanged_ = true;
}

void App::pinch(float grow, float twist) {
    if (!grabbedYet_) remember(), grabbedYet_ = true;
    if (grabbed_ >= 0 && grabbed_ < int(draft_.props.size())) {
        rooms::Prop& p = draft_.props[size_t(grabbed_)];
        const float cx = p.x, cy = p.y;
        for (size_t i : together(grabbed_)) {  // the others go nearer or further from the one that is held
            rooms::Prop& q = draft_.props[i];
            q.size = std::clamp(q.size * grow, .02f, 1.5f);
            if (&q == &p) q.turn = std::remainder(q.turn + twist, 360.f);
            else q.x = std::clamp(cx + (q.x - cx) * grow, 0.f, 1.f), q.y = std::clamp(cy + (q.y - cy) * grow, 0.f, 1.f);
        }
    } else {
        draft_.avatarSize = std::clamp(draft_.avatarSize * grow, .08f, 1.f);
    }
    draftChanged_ = true;
}

// ---- The screen ----------------------------------------------------------------------------------------------------

void App::handleShelf(Button b) {
    const int n = int(shelfOfThings().size()), side = b == Button::Right ? 1 : b == Button::Left ? -1 : 0, down = b == Button::Down ? 1 : b == Button::Up ? -1 : 0;
    if (b == Button::B || b == Button::Plus) choosing_ = false;
    if (side || down) chosenAt_ = std::clamp(chosenAt_ + side + down * kShelfAcross, 0, n - 1);
    if (b == Button::A) putThing(chosenAt_);
}

void App::drawShelf(float a) {
    const std::vector<rooms::Prop> all = shelfOfThings();
    const Rect panel{846, 96, 394, 556};
    canvas_.glass(panel, 24, a);
    canvas_.text(panel.x + 22, panel.y + 28, tr("Biblioteca de objetos", "The shelf of things"), Font::Bold, 18, kWhite.alpha(a));
    const int rows = 5, top = std::clamp(chosenAt_ / kShelfAcross - rows + 1, 0, std::max(0, (int(all.size()) + kShelfAcross - 1) / kShelfAcross - rows));
    std::vector<rooms::Prop> shown;
    std::vector<Rect> cells;
    for (int k = 0; k < rows * kShelfAcross; k++) {
        const int i = top * kShelfAcross + k;
        if (i >= int(all.size())) break;
        const Rect r{panel.x + 15 + float(k % kShelfAcross) * 92, panel.y + 52 + float(k / kShelfAcross) * 99, 88, 95};
        canvas_.round(r, 14, Color{1, 1, 1, .07f * a}, Color{1, 1, 1, .05f * a});
        if (i == chosenAt_) focus(r, 14, a);
        taps_.push_back({r, kShelfThing + i});
        cells.push_back(r);
        rooms::Prop p = all[size_t(i)];
        p.size = 1;
        shown.push_back(p);
    }
    // Each one as large as its place lets it be: wide things by their width.
    shelfView_.set(shown);
    shelfView_.folders({platform::dataPath("props")});
    shelfView_.update(now_, 21);
    const Rect whole{panel.x, panel.y, panel.w, panel.h};
    for (size_t i = 0; i < shown.size(); i++) {
        const float wide = std::max(.2f, shelfView_.wide(int(i))), tall = std::min(62.f, 74 / wide);
        shown[i].size = tall / whole.h, shown[i].x = (cells[i].cx() - whole.x) / whole.w, shown[i].y = (cells[i].y + 42 - whole.y) / whole.h;
    }
    shelfView_.set(shown);
    shelfView_.draw(canvas_, whole, false, kWhite, a);
    for (size_t i = 0; i < shown.size(); i++) canvas_.text(cells[i].cx(), cells[i].y + 84, thingName(shown[i]), Font::Regular, 12, kMuted.alpha(a), Align::Center, 82);
    drawHints({{"A", tr("Poner", "Put")}, {"B", tr("Volver", "Back")}}, a);
}

void App::handleEditor(Button b) {
    if (choosing_) return handleShelf(b);
    const int rows = onThings_ ? kThingRows : kEditRows;
    if (b == Button::B) return dropDraft();
    if (b == Button::L) return stepBack(false);
    if (b == Button::R) return stepBack(true);
    if (b == Button::Plus) return onThings_ = !onThings_, editRow_ = 0, void(propAt_ = propAt_ < 0 && !draft_.props.empty() ? 0 : propAt_);
    if (b == Button::Up || b == Button::Down) editRow_ = (editRow_ + (b == Button::Down ? 1 : rows - 1)) % rows;
    const int side = b == Button::Right ? 1 : b == Button::Left ? -1 : 0;
    if (b == Button::X) return changeDraft(8, 1);
    if (onThings_) {
        if (side && (editRow_ != 8 || side > 0)) changeThing(editRow_, side);
        if (b == Button::A) editRow_ == 8 ? changeThing(8, 1) : addThing();
        if (b == Button::Minus) removeThing();
        if (b == Button::Y && !draft_.props.empty()) propAt_ = (propAt_ + 1) % int(draft_.props.size());
        return;
    }
    const int row = kOrder[size_t(std::clamp(editRow_, 0, kEditRows - 1))];
    if (side && row != 8 && row != 9 && row != 1) changeDraft(row, side);
    if (b == Button::A) changeDraft(row, 1);
    if (b == Button::Y && !draft_.id.empty()) exportFolder(platform::dataPath("rooms/" + draft_.id), draft_.id);
}

void App::drawEditor(float a) {
    keepDraft();
    canvas_.text(46, 118, draft_.id.empty() ? tr("Nueva habitación", "New room") : tr("Editar habitación", "Edit the room"), Font::Bold, 26, kWhite.alpha(a), Align::Left, 268);
    // What is being changed is what is seen: the room, its light, its things and its character, all moving.
    RoomView& v = *views_[size_t(draftAt_)];
    v.props().set(draft_.props);
    v.props().folders({platform::dataPath("rooms/" + (draft_.id.empty() ? "-" : draft_.id)), platform::dataPath("props"), v.room().path});
    if (v.live()) {
        v.live()->setAccent({draft_.r, draft_.g, draft_.b, 1});
        drawThumb(draftAt_, kEditStage, 0, a);
    } else {
        drawThumb(draftAt_, kEditStage, 0, a);
        v.props().update(now_, v.hour(), v.sky());
        v.props().draw(canvas_, kEditStage, false, v.light(), a, draft_.shadows, 0);
    }
    if (v.live() || v.visible()) drawCharacter(draftAt_, kEditStage, 1, a);
    else if (AvatarView* c = castView(characterOf(draftAt_))) {  // the video is not open: the picture has its shape
        const float h = kEditStage.h * draft_.avatarSize;
        c->draw(canvas_, kEditStage.x + kEditStage.w * draft_.avatarX, kEditStage.y + kEditStage.h * draft_.avatarY + h / 2, h, a);
    }
    v.props().draw(canvas_, kEditStage, true, v.light(), a, draft_.shadows, v.live() ? v.live()->ambient().side : 0);
    v.preview(draft_, outside(), hourNow_);
    v.drawAir(canvas_, draft_, kEditStage, effects(), a);
    if (onThings_ && propAt_ >= 0 && propAt_ < int(draft_.props.size())) {
        const rooms::Prop& p = draft_.props[size_t(propAt_)];
        const float x = kEditStage.x + p.x * kEditStage.w, y = kEditStage.y + p.y * kEditStage.h, h = p.size * kEditStage.h / 2 + 8, r = p.turn * 3.14159f / 180, beat = .65f + .25f * float(std::sin(now_ * 4));
        const float wide = (h - 8) * v.props().wide(propAt_) + 8;
        std::vector<SDL_FPoint> frame;
        for (const auto& [u, w] : {std::pair{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}, {-1.f, -1.f}}) frame.push_back({x + std::cos(r) * u * wide - std::sin(r) * w * h, y + std::sin(r) * u * wide + std::cos(r) * w * h});
        canvas_.stroke(frame, 2.4f, kWhite.alpha(beat * a), accent_.alpha(beat * a));
        if (p.touch != "none") canvas_.ellipse(frame[1].x, frame[1].y, 7, 7, kMint.alpha(a), kMint.alpha(a));  // it answers a finger
    }
    canvas_.outline(kEditStage, 4, 2.4f, Color{draft_.r, draft_.g, draft_.b, a});
    canvas_.text(kEditStage.x, kEditStage.y + kEditStage.h + 28, tr("Arrastra con un dedo. Con dos, cambia el tamaño y gira.", "Drag with a finger. With two, make it bigger and turn it."), Font::Regular, 16, kMuted.alpha(a));
    button({322, 98, 124, 36}, tr("Deshacer", "Undo"), kUndo, false, undo_.empty() ? a * .4f : a);
    button({454, 98, 114, 36}, tr("Rehacer", "Redo"), kRedo, false, redo_.empty() ? a * .4f : a);
    button({576, 98, 120, 36}, tr("Habitación", "Room"), kEditRoom, !onThings_, a);
    button({704, 98, 124, 36}, tr("Objetos", "Things") + std::string(draft_.props.empty() ? "" : " (" + std::to_string(draft_.props.size()) + ")"), kEditThings, onThings_, a);
    if (onThings_ && touching_ && dragged_ && grabbed_ >= 0) {  // what it has caught on
        if (guideX_ >= 0) canvas_.round({kEditStage.x + guideX_ * kEditStage.w - .75f, kEditStage.y, 1.5f, kEditStage.h}, .7f, kMint.alpha(.8f * a), kMint.alpha(.8f * a));
        if (guideY_ >= 0) canvas_.round({kEditStage.x, kEditStage.y + guideY_ * kEditStage.h - .75f, kEditStage.w, 1.5f}, .7f, kMint.alpha(.8f * a), kMint.alpha(.8f * a));
    }
    if (choosing_) return drawShelf(a);
    struct Row {
        std::string name, value;
    };
    std::vector<Row> rows;
    if (onThings_) {
        const bool some = propAt_ >= 0 && propAt_ < int(draft_.props.size());
        const rooms::Prop p = some ? draft_.props[size_t(propAt_)] : rooms::Prop();
        auto name = [&](const std::string& k) { auto i = kThingNames().find(k); return i == kThingNames().end() ? k : std::string(tr(i->second.first, i->second.second)); };
        rows = {{tr("Qué es", "What it is"), p.kind == "image" ? p.file : name(p.kind)}, {tr("Tamaño", "Size"), format("%.0f %%", double(p.size) * 100)}, {tr("Giro", "Turn"), format("%.0f°", double(p.turn))}, {tr("Opacidad", "Opacity"), format("%.0f %%", double(p.alpha) * 100)},
                {tr("Capa", "Layer"), p.front ? tr("Delante", "In front") : tr("Detrás", "Behind")}, {tr("Orden", "Order"), some ? std::to_string(propAt_ + 1) + " / " + std::to_string(draft_.props.size()) : "-"}, {tr("Movimiento", "Movement"), name(p.moves)}, {tr("Al tocarlo", "When touched"), name(p.touch)}, {tr("Duplicar", "Duplicate"), ""}};
        const size_t many = together(propAt_).size();
        rows.push_back({tr("Grupo", "Group"), !p.group ? tr("Va solo", "By itself") : format("%.0f", double(p.group)) + "  (" + std::to_string(many) + ")"});
        rows.push_back({tr("Alinear el grupo", "Arrange the group"), many < 2 ? "-" : "‹ ›"});
        if (!some) rows.assign(1, {tr("Añadir un objeto", "Add a thing"), "+"});
    } else {
        const rooms::Room& base = v.room();
        const int c = cast_.find(draftAvatar_);
        const char* const sounds[] = {tr("Ninguno", "None"), tr("Jardín", "Garden"), tr("Lluvia", "Rain"), tr("Noche", "Night"), tr("Fuego", "Fire"), tr("Ciudad", "City"), tr("Espacio", "Space")};
        int sound = 0;
        for (int i = 0; i < kSounds; i++)
            if (draft_.ambience == kAmbiences[i]) sound = i;
        rows = {{tr("Fondo", "Background"), draft_.base.empty() ? tr("Su propio vídeo", "Its own video") : tr(base.titleEs.c_str(), base.titleEn.c_str())}, {tr("Nombre", "Name"), tr(draft_.titleEs.c_str(), draft_.titleEn.c_str())}, {tr("Color", "Colour"), ""},
                {tr("Personaje", "Character"), draftAvatar_.empty() ? draft_.drawnAvatar ? tr("El de siempre", "The usual one") : tr("El del vídeo", "The video's") : c >= 0 ? tr(cast_.packs[size_t(c)].nameEs.c_str(), cast_.packs[size_t(c)].nameEn.c_str()) : draftAvatar_ == "none" ? tr("Nadie", "Nobody") : "Muse"},
                {tr("Tamaño", "Size"), format("%.0f %%", double(draft_.avatarSize) * 100)}, {tr("Izquierda y derecha", "Left and right"), format("%.0f", double(draft_.avatarX) * 100)}, {tr("Abajo y arriba", "Down and up"), format("%.0f", 100 - double(draft_.avatarY) * 100)},
                {tr("Ambiente", "Ambience"), sounds[sound]}, {tr("Guardar", "Save"), ""}, {draft_.id.empty() ? tr("Descartar", "Discard") : eraseAsked_ ? tr("¿Borrar de verdad?", "Really delete it?") : tr("Borrar", "Delete"), ""}};
        static const std::map<std::string, std::pair<const char*, const char*>> says{{"clock", {"La de la hora", "That of the hour"}}, {"warm", {"Cálida", "Warm"}}, {"cool", {"Fría", "Cool"}}, {"dusk", {"Atardecer", "Dusk"}}, {"night", {"Noche", "Night"}}, {"accent", {"Del color de la sala", "The room's colour"}}, {"day", {"Siempre de día", "Always day"}},
            {"sky", {"El de fuera", "What there is outside"}}, {"rain", {"Lluvia", "Rain"}}, {"snow", {"Nieve", "Snow"}}, {"fog", {"Niebla", "Fog"}}, {"leaves", {"Hojas", "Leaves"}}, {"petals", {"Pétalos", "Petals"}}, {"fireflies", {"Luciérnagas", "Fireflies"}}, {"dust", {"Motas de luz", "Motes of light"}}, {"stars", {"Destellos", "Sparks"}}};
        auto say1 = [&](const std::string& k, const char* none) { auto i = says.find(k); return i == says.end() ? std::string(none) : std::string(tr(i->second.first, i->second.second)); };
        rows.push_back({tr("Luz", "Light"), say1(draft_.light, tr("Tal como es", "As it is"))});
        rows.push_back({tr("Fuerza de la luz", "How much of it"), draft_.light.empty() ? "-" : format("%.0f %%", double(draft_.lightPower) * 100)});
        rows.push_back({tr("Hora", "Time"), draft_.hours.empty() ? tr("La real", "The real one") : draft_.hours == "dusk" ? tr("Siempre al atardecer", "Always dusk") : draft_.hours == "night" ? tr("Siempre de noche", "Always night") : tr("Siempre de día", "Always day")});
        rows.push_back({tr("En el aire", "In the air"), say1(draft_.weather, tr("Nada", "Nothing"))});
        rows.push_back({tr("Sombras de los objetos", "Shadows of the things"), draft_.shadows ? tr("Sí", "On") : "No"});
    }
    const int seen = onThings_ ? 9 : kSeenRows;  // the buttons are under the things'
    const int count = int(rows.size()), top = std::clamp(editRow_ - seen + 2, 0, std::max(0, count - seen));
    for (int k = 0; k < std::min(seen, count); k++) {
        const int at = top + k, i = onThings_ ? at : kOrder[size_t(at)];
        const bool save = !onThings_ && i == 8;
        const Rect r{846, 96 + float(k) * 56, 394, 50};
        if (save) canvas_.round(r, 17, accent_.alpha(.85f * a), accent_.alpha(.85f * a));
        else canvas_.glass(r, 17, a);
        if (at == editRow_) focus(r, 17, a);
        const Color ink = save ? Color{.03f, .07f, .12f, a} : !onThings_ && i == 9 ? Color{1, .55f, .58f, a} : kWhite.alpha(a);
        canvas_.text(r.x + 20, r.cy(), rows[size_t(i)].name, Font::Bold, 17, ink);
        if (!onThings_ && i == 2) canvas_.ellipse(r.x + r.w - 34, r.cy(), 13, 13, Color{draft_.r, draft_.g, draft_.b, a}, Color{draft_.r, draft_.g, draft_.b, a});
        else canvas_.text(r.x + r.w - 20, r.cy(), rows[size_t(i)].value, Font::Regular, 16, kMuted.alpha(a), Align::Right, 200);
        taps_.push_back({r, (onThings_ ? kThing : kEdit) + i});
    }
    if (count > seen) {
        const float track = float(seen) * 56 - 8, h = track * seen / float(count);
        canvas_.round({1246, 97 + (track - h) * float(top) / float(count - seen), 4, h}, 2, Color{1, 1, 1, .3f * a}, Color{1, 1, 1, .3f * a});
    }
    if (onThings_) {
        button({846, 606, 192, 46}, tr("Añadir", "Add"), kAddThing, true, a);
        button({1048, 606, 192, 46}, tr("Quitar", "Take away"), kRemoveThing, false, draft_.props.empty() ? a * .4f : a);
        return drawHints({{"A", tr("Añadir", "Add")}, {"Y", tr("Siguiente", "Next")}, {"−", tr("Quitar", "Take away")}, {"L R", tr("Deshacer y rehacer", "Undo and redo")}, {"+", tr("Habitación", "Room")}, {"X", tr("Guardar", "Save")}}, a);
    }
    drawHints({{"‹ ›", tr("Cambiar", "Change")}, {"+", tr("Objetos", "Things")}, {"L R", tr("Deshacer y rehacer", "Undo and redo")}, {"X", tr("Guardar", "Save")}, {"Y", tr("Exportar ZIP", "Take out a ZIP")}, {"B", tr("Salir", "Leave")}}, a);
}
}  // namespace mnx::ui
