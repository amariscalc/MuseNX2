// MuseNX2 — SPDX-License-Identifier: MIT
// Aurora Creator: a room in three dimensions, whole on the screen, and what may be done with the thing that is chosen in one
// panel of glass. A finger takes a thing and carries it over the floor; two turn it and change its size.
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/log.h"
#include "core/zip.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr size_t kMostSteps = 80;
constexpr int kAcross = 4;
constexpr Rect kSide{948, 92, 300, 536}, kShelfRect{820, 92, 428, 536};
const float kTints[][3] = {{1, 1, 1}, {1.35f, .75f, .55f}, {.60f, 1.05f, 1.20f}, {.75f, 1.25f, .70f}, {1.20f, .75f, 1.15f}, {1.35f, 1.15f, .55f}, {.45f, .48f, .55f}};
const char* const kTouches[] = {"", "none", "switch", "spin", "jump", "go"};
const char* const kDoes[] = {"stand", "look", "sit", "sleep", "work", "play", "read", "dance"};
float near5(float v) { return std::round(v * 20) / 20; }
}  // namespace

WorldView* App::creatorView() { return creating_ && creatorAt_ < int(views_.size()) ? views_[size_t(creatorAt_)]->world() : nullptr; }

void App::startCreator(int index) {
    if (index < 0 || index >= int(views_.size()) || !views_[size_t(index)]->world()) return;
    creating_ = true, creatorAt_ = index, creatorOut_ = false;
    creatorUndo_.clear(), creatorRedo_.clear();
    creatorThing_ = -1, creatorRow_ = 0, creatorMode_ = 0, creatorShelf_ = false, creatorDrag_ = false;
    creatorWas_ = views_[size_t(index)]->world()->world();
    WorldView::readKinds();
    choose(index);
    openRoom(index);
    if (!full_) wantOpen_ = index, wantAt_ = now_;
    // What was half done when the program ended comes back; a step back leaves it as the room was.
    creatorDirty_ = false;
    const std::string draft = platform::dataPath("draft3d");
    std::vector<uint8_t> whose;
    if (readFile(draft + "/room", whose, 256) && std::string(whose.begin(), whose.end()) == views_[size_t(index)]->room().id) {
        world::World kept = creatorWas_;
        kept.things.clear();
        if (world::loadChanges(draft, kept)) creatorRemember(), creatorDirty_ = false, views_[size_t(index)]->world()->world() = kept, views_[size_t(index)]->world()->changed(), say(tr("Aquí sigue lo que dejaste a medias", "Here is what you left half done"));
    }
}

// Every few seconds, if something has changed: a console that goes off takes nothing with it.
void App::keepCreator() {
    WorldView* w = creatorView();
    if (!w || !creatorDirty_ || now_ - creatorKeptAt_ < 4) return;
    creatorDirty_ = false, creatorKeptAt_ = now_;
    const std::string draft = platform::dataPath("draft3d"), id = views_[size_t(creatorAt_)]->room().id;
    ::mkdir(draft.c_str(), 0777);
    if (!world::saveChanges(draft, w->world())) return;
    if (FILE* f = std::fopen((draft + "/room").c_str(), "wb")) std::fwrite(id.data(), 1, id.size(), f), std::fclose(f);
}

void App::endCreator() {
    if (creating_) removeFolder(platform::dataPath("draft3d"));  // it was saved, or left on purpose
    if (WorldView* w = creatorView()) w->choose(-1);
    creating_ = creatorShelf_ = false;
}

void App::creatorRemember() {
    WorldView* w = creatorView();
    if (!w) return;
    creatorUndo_.push_back({w->world(), creatorThing_});
    if (creatorUndo_.size() > kMostSteps) creatorUndo_.erase(creatorUndo_.begin());
    creatorRedo_.clear();
    creatorDirty_ = true;
}
void App::creatorStep(bool forward) {
    WorldView* w = creatorView();
    auto &from = forward ? creatorRedo_ : creatorUndo_, &to = forward ? creatorUndo_ : creatorRedo_;
    if (!w || from.empty()) return say(forward ? tr("No hay nada que rehacer", "Nothing to redo") : tr("No hay nada que deshacer", "Nothing to undo"));
    to.push_back({w->world(), creatorThing_});
    w->world() = from.back().first, creatorThing_ = from.back().second;
    from.pop_back();
    creatorDirty_ = true;
    w->changed();
}

std::vector<size_t> App::creatorGroup(int index) {
    WorldView* w = creatorView();
    std::vector<size_t> out;
    if (!w || index < 0 || index >= int(w->world().things.size())) return out;
    const auto& all = w->world().things;
    for (size_t i = 0; i < all.size(); i++)
        if (int(i) == index || (all[size_t(index)].group && all[i].group == all[size_t(index)].group)) out.push_back(i);
    return out;
}

void App::creatorAdd(const std::string& kind) {
    WorldView* w = creatorView();
    const world::Kind* k = world::find(WorldView::kinds(), kind);
    if (!w || !k) return;
    if (w->world().things.size() >= world::kMostThings) return say(tr("Ya hay 40 objetos", "There are 40 things already"));
    creatorRemember();
    world::Thing t;
    t.kind = kind;
    const float* f = w->world().floor;
    t.at = {std::clamp(.2f + .25f * float(w->world().things.size() % 5), f[0], f[2]), 0, std::clamp(.1f + .2f * float(w->world().things.size() % 3), f[1], f[3])};
    if (k->hangs) t.at.y = k->lamp && k->bulb[1] < 0 ? 2.1f : 1.6f, t.at.z = k->lamp && k->bulb[1] < 0 ? 0 : w->world().window[4] + .08f;
    if (kind == "point") t.touch = "stand";
    // Something small goes on the nearest table, if there is one under it.
    w->world().things.push_back(t);
    creatorThing_ = int(w->world().things.size()) - 1, creatorShelf_ = false, creatorRow_ = 0;
    w->changed();
}

void App::creatorRemove() {
    WorldView* w = creatorView();
    const auto all = creatorGroup(creatorThing_);
    if (!w || all.empty()) return;
    creatorRemember();
    auto& things = w->world().things;
    for (size_t k = all.size(); k-- > 0;) things.erase(things.begin() + long(all[k]));
    creatorThing_ = -1;
    w->changed();
}

void App::creatorCopy() {
    WorldView* w = creatorView();
    const auto all = creatorGroup(creatorThing_);
    if (!w || all.empty() || w->world().things.size() + all.size() > world::kMostThings) return;
    creatorRemember();
    auto& things = w->world().things;
    int group = 0;
    if (all.size() > 1)
        for (int g = 1; g <= 9 && !group; g++)
            if (std::none_of(things.begin(), things.end(), [&](const world::Thing& t) { return t.group == g; })) group = g;
    for (size_t i : all) {
        world::Thing t = things[i];
        t.at.x += .35f, t.group = group;
        things.push_back(t);
    }
    creatorThing_ = int(things.size()) - 1;
    w->changed();
}

// In a row, at the same distance, facing the same way, or against the wall.
void App::creatorArrange(int step) {
    WorldView* w = creatorView();
    std::vector<size_t> all = creatorGroup(creatorThing_);
    if (!w || all.empty()) return;
    auto& things = w->world().things;
    creatorBy_ = (creatorBy_ + step + 4) % 4;
    if (creatorBy_ != 3 && all.size() < 2) return say(tr("Ponle antes el mismo grupo a dos objetos o más", "Give the same group to two things or more first"));
    creatorRemember();
    const world::Thing to = things[size_t(creatorThing_)];
    std::sort(all.begin(), all.end(), [&](size_t a, size_t b) { return things[a].at.x < things[b].at.x; });
    const float first = things[all.front()].at.x, last = things[all.back()].at.x;
    for (size_t k = 0; k < all.size(); k++) {
        world::Thing& t = things[all[k]];
        if (creatorBy_ == 0) t.at.z = to.at.z;
        if (creatorBy_ == 1) t.at.x = first + (last - first) * float(k) / float(all.size() - 1);
        if (creatorBy_ == 2) t.turn[0] = to.turn[0];
        if (creatorBy_ == 3) {
            const world::Kind* q = world::find(WorldView::kinds(), t.kind);
            t.at.z = w->world().floor[1] - .22f + (q ? q->d : .3f) * t.size / 2, t.turn[0] = 0;
        }
    }
    const char* const es[] = {"En fila", "A la misma distancia", "Mirando al mismo lado", "Contra la pared del fondo"};
    const char* const en[] = {"In a row", "At the same distance", "Facing the same way", "Against the back wall"};
    say(tr(es[creatorBy_], en[creatorBy_]));
    w->changed();
}

void App::creatorSave() {
    WorldView* w = creatorView();
    if (!w) return;
    const world::World made = w->world();
    rooms::Room room = views_[size_t(creatorAt_)]->room();
    const std::string shelf = platform::dataPath("rooms");
    ::mkdir(shelf.c_str(), 0777);
    const Config::Room own = prefs(creatorAt_);
    if (!room.fromUser) {
        room.base = room.id, room.id.clear(), room.fromUser = true;
        for (int n = 1; room.id.empty() || isFolder(shelf + "/" + room.id) || catalog_.find(room.id) >= 0; n++) room.id = "my-world-" + std::to_string(n);
        room.titleEs += tr(" (mía)", " (mine)"), room.titleEn += " (mine)";
    }
    const std::string folder = shelf + "/" + room.id;
    ::mkdir(folder.c_str(), 0777);
    room.scene.clear();
    // What its owner has brought in goes with the room.
    for (const world::Thing& t : made.things)
        if (const world::Kind* k = world::find(WorldView::kinds(), t.kind); k && k->mine) {
            ::mkdir((folder + "/things3d").c_str(), 0777);
            copyFile(k->file, folder + "/things3d/" + k->file.substr(k->file.find_last_of('/') + 1));
        }
    if (!rooms::saveRoom(folder, room) || !world::saveChanges(folder, made)) return say(tr("No se ha podido guardar", "It could not be saved"));
    if (views_[size_t(creatorAt_)]->room().id != room.id) w->world() = creatorWas_, w->changed();  // the one that it leans on stays as it was
    endCreator();
    const int i = placeRoom(room.id);
    if (i < 0) return say(tr("No se ha podido guardar", "It could not be saved"));
    setPrefs(i, own);
    closeRoom();
    choose(i);
    wantOpen_ = i, wantAt_ = now_;
    say(tr("Habitación guardada", "Room saved"));
}

void App::creatorChange(int row, int step) {
    WorldView* w = creatorView();
    if (!w) return;
    world::World& q = w->world();
    if (creatorMode_ == 1) {  // the light
        creatorRemember();
        switch (row) {
            case 0: q.dayPower = std::clamp(q.dayPower + .1f * float(step), 0.f, 2.f); break;
            case 1: q.lampPower = std::clamp(q.lampPower + .1f * float(step), 0.f, 2.f); break;
            case 2: {
                const float all[][3] = {{1, 1, 1}, {1.25f, .85f, .60f}, {.70f, .95f, 1.35f}, {1.30f, .55f, .95f}, {.65f, 1.30f, .85f}, {.95f, .70f, 1.40f}};
                creatorLamp_ = (creatorLamp_ + step + 6) % 6;
                std::copy(all[creatorLamp_], all[creatorLamp_] + 3, q.lampTint);
                break;
            }
            case 3: q.lampsWhen = (q.lampsWhen + step + 3) % 3, w->setLamps(q.lampsWhen == 1 || (q.lampsWhen == 0 && (hourNow_ > 18.2 || hourNow_ < 7.6))); break;
            case 4: creatorHour_ = (creatorHour_ + step + 5) % 5, w->setTime(creatorHour_ == 0 ? -1 : creatorHour_ == 1 ? 8 : creatorHour_ == 2 ? 13 : creatorHour_ == 3 ? 19 : 23); break;
            case 5: views_[size_t(creatorAt_)]->nextWeather(); break;
        }
        return;
    }
    if (creatorMode_ == 2) {  // the camera
        creatorRemember();
        switch (row) {
            case 0: q.camera.at.x = std::clamp(q.camera.at.x + .1f * float(step), -2.5f, 2.5f); break;
            case 1: q.camera.at.y = std::clamp(q.camera.at.y + .05f * float(step), .4f, 2.5f); break;
            case 2: q.camera.at.z = std::clamp(q.camera.at.z - .15f * float(step), 2.6f, 7.5f); break;
            case 3: q.camera.look.x = std::clamp(q.camera.look.x + .1f * float(step), -2.f, 2.f); break;
            case 4: q.camera.look.y = std::clamp(q.camera.look.y + .05f * float(step), .2f, 2.f); break;
            case 5: q.camera.fov = std::clamp(q.camera.fov + .0175f * float(step), .26f, .87f); break;
        }
        return;
    }
    if (creatorThing_ < 0 || creatorThing_ >= int(q.things.size())) return;
    if (row == 10) return creatorArrange(step);
    creatorRemember();
    world::Thing& t = q.things[size_t(creatorThing_)];
    const world::Kind* k = world::find(WorldView::kinds(), t.kind);
    const auto all = creatorGroup(creatorThing_);
    switch (row) {
        case 0: for (size_t i : all) q.things[i].size = std::clamp(q.things[i].size * (step > 0 ? 1.08f : 1 / 1.08f), .3f, 3.f); break;
        case 1: case 2: case 3: t.turn[row - 1] = std::remainder(t.turn[row - 1] + 15.f * float(step), 360.f); break;
        case 4: for (size_t i : all) q.things[i].at.x = std::clamp(q.things[i].at.x + .05f * float(step), q.floor[0] - .3f, q.floor[2] + .3f); break;
        case 5: for (size_t i : all) q.things[i].at.y = std::clamp(q.things[i].at.y + .05f * float(step), 0.f, 2.5f); break;
        case 6: for (size_t i : all) q.things[i].at.z = std::clamp(q.things[i].at.z + .05f * float(step), q.floor[1] - .3f, q.floor[3] + .6f); break;
        case 7: {
            int at = 0;
            for (int i = 0; i < 7; i++)
                if (std::equal(kTints[i], kTints[i] + 3, t.tint)) at = i;
            std::copy(kTints[(at + step + 7) % 7], kTints[(at + step + 7) % 7] + 3, t.tint);
            break;
        }
        case 8:
            if (t.kind == "point") {
                int at = 0;
                for (int i = 0; i < 8; i++)
                    if (t.touch == kDoes[i]) at = i;
                t.touch = kDoes[(at + step + 8) % 8];
            } else {
                int at = 0;
                for (int i = 0; i < 6; i++)
                    if (t.touch == kTouches[i]) at = i;
                at = (at + step + 6) % 6;
                if (!std::strcmp(kTouches[at], "go") && (!k || k->spot.empty())) at = step > 0 ? 0 : at - 1;
                t.touch = kTouches[at];
            }
            break;
        case 9: t.group = (t.group + step + 10) % 10; break;
        case 11: t.on = !t.on; break;
    }
    w->changed();
}

std::vector<int> App::creatorRows() {
    if (creatorMode_ == 1) return {0, 1, 2, 3, 4, 5};
    if (creatorMode_ == 2) return {0, 1, 2, 3, 4, 5};
    WorldView* w = creatorView();
    if (!w || creatorThing_ < 0 || creatorThing_ >= int(w->world().things.size())) return {};
    const world::Kind* k = world::find(WorldView::kinds(), w->world().things[size_t(creatorThing_)].kind);
    std::vector<int> rows{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    if (k && k->lamp) rows.insert(rows.begin() + 1, 11);
    if (k && k->id == "point") rows = {8, 1, 4, 6, 5};
    return rows;
}

bool App::handleCreator(Button b) {
    if (!creating_) return false;
    const int side = b == Button::Right ? 1 : b == Button::Left ? -1 : 0, down = b == Button::Down ? 1 : b == Button::Up ? -1 : 0;
    if (creatorShelf_) {
        const int n = int(WorldView::kinds().size());
        if (side || down) creatorPick_ = std::clamp(creatorPick_ + side + down * kAcross, 0, std::max(0, n - 1));
        if (b == Button::A && creatorPick_ < n) creatorAdd(WorldView::kinds()[size_t(creatorPick_)].id);
        if (b == Button::B) creatorShelf_ = false;
        return true;
    }
    const auto rows = creatorRows();
    if (down && !rows.empty()) creatorRow_ = (creatorRow_ + down + int(rows.size())) % int(rows.size());
    if (side && !rows.empty()) creatorChange(rows[size_t(std::min(creatorRow_, int(rows.size()) - 1))], side);
    WorldView* w = creatorView();
    const int n = w ? int(w->world().things.size()) : 0;
    if (b == Button::A) creatorShelf_ = true;
    if (b == Button::Y && n) creatorThing_ = (creatorThing_ + 1) % n, creatorMode_ = 0;
    if (b == Button::Minus) creatorRemove();
    if (b == Button::Plus) creatorMode_ = (creatorMode_ + 1) % 3, creatorRow_ = 0;
    if (b == Button::L) creatorStep(false);
    if (b == Button::R) creatorStep(true);
    if (b == Button::X) creatorSave();
    if (b == Button::B) {
        if (creatorThing_ >= 0 && creatorMode_ == 0) creatorThing_ = -1;
        else if (!creatorUndo_.empty() && !creatorOut_) creatorOut_ = true, say(tr("Sin guardar. B otra vez para salir, X guarda", "Not saved. B again to leave, X saves"));
        else {
            if (w) w->world() = creatorWas_, w->changed(), w->setTime(-1);
            endCreator(), closeRoom();
        }
    } else creatorOut_ = false;
    return true;
}

bool App::actCreator(int id) {
    if (!creating_) return false;
    if (id >= kMakeThing && id < kMakeThing + 220) return creatorPick_ = id - kMakeThing, creatorAdd(WorldView::kinds()[size_t(std::min(creatorPick_, int(WorldView::kinds().size()) - 1))].id), true;
    if (id >= kMakeRow && id < kMakeRow + 60) {
        const auto rows = creatorRows();
        creatorRow_ = std::min((id - kMakeRow) / 3, std::max(0, int(rows.size()) - 1));
        if (const int side = (id - kMakeRow) % 3; side && !rows.empty()) creatorChange(rows[size_t(creatorRow_)], side == 1 ? -1 : 1);
        return true;
    }
    switch (id) {
        case kMakeAdd: creatorShelf_ = !creatorShelf_; return true;
        case kMakeCopy: creatorCopy(); return true;
        case kMakeErase: creatorRemove(); return true;
        case kMakeUndo: creatorStep(false); return true;
        case kMakeRedo: creatorStep(true); return true;
        case kMakeSave: creatorSave(); return true;
        case kMakeZip: exportFolder(views_[size_t(creatorAt_)]->room().path, views_[size_t(creatorAt_)]->room().id); return true;
        case kMakeOut: handleCreator(Button::B); return true;
        case kMakeMode: case kMakeMode + 1: case kMakeMode + 2: creatorMode_ = id - kMakeMode, creatorRow_ = 0, creatorShelf_ = false; return true;
        case kMakePanel: return true;
        default: return false;
    }
}

// A finger over the room. True: it was for the creator.
bool App::touchCreator(const Touch& t) {
    WorldView* w = creatorView();
    if (!w || fullAt_ < 1) return false;
    const float u = t.x / 1280, v = t.y / 720;
    if (t.kind == Touch::Kind::Down) {
        creatorDrag_ = creatorCarried_ = false;
        for (const Tap& tap : taps_)
            if (tap.area.has(t.x, t.y)) return false;  // a button
        const int hit = creatorPoint(t.x, t.y);
        creatorThing_ = hit >= 0 ? hit : w->hit(u, v);
        if (creatorThing_ >= 0) {
            creatorMode_ = 0, creatorShelf_ = false;
            world::Thing& k = w->world().things[size_t(creatorThing_)];
            if (model::Vec3 p; w->floorAt(u, v, k.at.y, p)) creatorGrab_[0] = k.at.x - p.x, creatorGrab_[1] = k.at.z - p.z;
            creatorDrag_ = true;
        }
        return false;
    }
    if (!creatorDrag_ || creatorThing_ < 0) return false;
    if (t.kind == Touch::Kind::Move && (creatorCarried_ || std::hypot(t.x - touchX_, t.y - touchY_) > 10)) {
        if (!creatorCarried_) creatorRemember(), creatorCarried_ = true;
        auto& things = w->world().things;
        world::Thing& k = things[size_t(creatorThing_)];
        const world::Kind* kind = world::find(WorldView::kinds(), k.kind);
        const model::Vec3 was = k.at;
        const float* f = w->world().floor;
        creatorGuide_[0] = creatorGuide_[1] = 1e9f;
        if (kind && kind->hangs) {  // what hangs goes along its wall: to the sides and up
            const model::Camera c = w->camera();
            model::Vec3 from, way;
            c.ray(u, v, WorldView::kAspect, from, way);
            if (std::fabs(way.z) > .01f) {
                const float far = (k.at.z - from.z) / way.z;
                k.at.x = std::clamp(from.x + way.x * far, f[0] - .3f, f[2] + .3f), k.at.y = std::clamp(from.y + way.y * far, .3f, 2.6f);
            }
        } else if (model::Vec3 p; w->floorAt(u, v, k.at.y, p)) {
            float x = near5(p.x + creatorGrab_[0]), z = near5(p.z + creatorGrab_[1]);
            // It catches on the line of another thing, and on the middle of the room.
            for (size_t i = 0; i < things.size(); i++) {
                if (int(i) == creatorThing_ || (k.group && things[i].group == k.group)) continue;
                if (std::fabs(things[i].at.x - x) < .055f) x = creatorGuide_[0] = things[i].at.x;
                if (std::fabs(things[i].at.z - z) < .055f) z = creatorGuide_[1] = things[i].at.z;
            }
            if (std::fabs(x - (f[0] + f[2]) / 2) < .055f) x = creatorGuide_[0] = (f[0] + f[2]) / 2;
            k.at.x = std::clamp(x, f[0] - .25f, f[2] + .25f), k.at.z = std::clamp(z, f[1] - .25f, f[3] + .6f);
        }
        const model::Vec3 by = k.at - was;
        for (size_t i : creatorGroup(creatorThing_))
            if (int(i) != creatorThing_) things[i].at = things[i].at + by;
        return true;
    }
    if (t.kind == Touch::Kind::Up) {
        const bool moved = creatorCarried_;
        creatorDrag_ = creatorCarried_ = false;
        creatorGuide_[0] = creatorGuide_[1] = 1e9f;
        if (moved) w->changed(), touching_ = false;
        return moved;
    }
    return creatorCarried_;
}

void App::creatorPinch(float grow, float twist) {
    WorldView* w = creatorView();
    if (!w) return;
    if (creatorThing_ < 0 || creatorThing_ >= int(w->world().things.size())) return w->orbit(-twist * .012f, 0, 1 / std::clamp(grow, .8f, 1.25f));
    if (!creatorPinched_) creatorRemember(), creatorPinched_ = true;
    for (size_t i : creatorGroup(creatorThing_)) {
        world::Thing& t = w->world().things[i];
        t.size = std::clamp(t.size * grow, .3f, 3.f), t.turn[0] = std::remainder(t.turn[0] - twist, 360.f);
    }
    creatorDrag_ = false;
}

// A point has nothing to be seen: it is a mark of the creator's.
int App::creatorPoint(float x, float y) {
    WorldView* w = creatorView();
    const auto& all = w->world().things;
    for (size_t i = 0; i < all.size(); i++) {
        float u, v, far;
        if (all[i].kind == "point" && w->camera().project(all[i].at, WorldView::kAspect, u, v, far) && std::hypot(u * 1280 - x, v * 720 - y) < 34) return int(i);
    }
    return -1;
}

void App::drawCreator() {
    WorldView* w = creatorView();
    if (!w) return;
    const model::Camera c = w->camera();
    if (!touching_) creatorPinched_ = false;
    w->choose(creatorMode_ == 0 ? creatorThing_ : -1);
    const Color mint = kMint;
    auto on = [&](model::Vec3 p, SDL_FPoint& out) {
        float u, v, far;
        if (!c.project(p, WorldView::kAspect, u, v, far)) return false;
        return out = {u * 1280, v * 720}, true;
    };
    auto line = [&](model::Vec3 a, model::Vec3 b, float wide, Color k) {
        SDL_FPoint p, q;
        if (on(a, p) && on(b, q)) canvas_.stroke({p, q}, wide, k, k);
    };
    const world::World& q = w->world();
    const float* f = q.floor;
    if (creatorCarried_) {  // the floor, in squares of half a metre, and what it has caught on
        for (float x = std::ceil(f[0] * 2) / 2; x <= f[2]; x += .5f) line({x, .01f, f[1]}, {x, .01f, f[3]}, 1.3f, kWhite.alpha(.20f));
        for (float z = std::ceil(f[1] * 2) / 2; z <= f[3]; z += .5f) line({f[0], .01f, z}, {f[2], .01f, z}, 1.3f, kWhite.alpha(.20f));
        if (creatorGuide_[0] < 1e8f) line({creatorGuide_[0], .012f, f[1]}, {creatorGuide_[0], .012f, f[3]}, 2.6f, mint);
        if (creatorGuide_[1] < 1e8f) line({f[0], .012f, creatorGuide_[1]}, {f[2], .012f, creatorGuide_[1]}, 2.6f, mint);
    }
    for (size_t i = 0; i < q.things.size(); i++) {
        SDL_FPoint p;
        if (q.things[i].kind != "point" || !on(q.things[i].at, p)) continue;
        const bool chosen = int(i) == creatorThing_;
        canvas_.ellipse(p.x, p.y, 26, 11, mint.alpha(chosen ? .8f : .45f), mint.alpha(.1f));
        canvas_.outline({p.x - 27, p.y - 12, 54, 24}, 12, 2, kWhite.alpha(chosen ? 1 : .6f));
        canvas_.text(p.x, p.y - 26, doesName(q.things[i].touch), Font::Bold, 14, kWhite, Align::Center);
    }
    // Above: what it is, back and forth, and to keep it.
    const rooms::Room& room = views_[size_t(creatorAt_)]->room();
    const Rect bar{32, 22, 1216, 54};
    canvas_.glass(bar, 27);
    taps_.push_back({bar, kMakePanel});
    canvas_.text(bar.x + 28, bar.cy(), "Aurora Creator", Font::Bold, 20, kWhite);
    canvas_.text(bar.x + 190, bar.cy(), tr(room.titleEs.c_str(), room.titleEn.c_str()), Font::Regular, 16, kMuted, Align::Left, 230);
    const char* const modes[] = {tr("Objetos", "Things"), tr("Luz", "Light"), tr("Cámara", "Camera")};
    for (int i = 0; i < 3; i++) button({bar.x + 440 + float(i) * 112, bar.y + 7, 106, 40}, modes[i], kMakeMode + i, creatorMode_ == i, 1);
    for (const int s : {-1, 1}) {  // back and forth
        const Rect b{s < 0 ? bar.x + 800 : bar.x + 852, bar.y + 7, 46, 40};
        const float a = (s < 0 ? creatorUndo_ : creatorRedo_).empty() ? .4f : 1, x = b.cx(), y = b.cy(), k = float(s);
        button(b, "", s < 0 ? kMakeUndo : kMakeRedo, false, a);
        canvas_.stroke({{x - 9 * k, y + 7}, {x - 9 * k, y}, {x - 6 * k, y - 4}, {x + 9 * k, y - 4}}, 2.5f, kWhite.alpha(a), kWhite.alpha(a));
        canvas_.stroke({{x + 4 * k, y - 9}, {x + 9 * k, y - 4}, {x + 4 * k, y + 1}}, 2.5f, kWhite.alpha(a), kWhite.alpha(a));
    }
    button({bar.x + 912, bar.y + 7, 150, 40}, tr("X  Guardar", "X  Save"), kMakeSave, true, 1), button({bar.x + 1070, bar.y + 7, 136, 40}, tr("B  Salir", "B  Leave"), kMakeOut, false, 1);

    if (creatorShelf_) {
        canvas_.glass(kShelfRect, 28);
        taps_.push_back({kShelfRect, kMakePanel});
        canvas_.text(kShelfRect.x + 24, kShelfRect.y + 30, tr("Biblioteca de mobiliario", "The library of furniture"), Font::Bold, 19, kWhite);
        const auto& all = WorldView::kinds();
        const int top = std::clamp(creatorPick_ / kAcross - 2, 0, std::max(0, (int(all.size()) + kAcross - 1) / kAcross - 4));
        for (int k = 0; k < kAcross * 4 && top * kAcross + k < int(all.size()); k++) {
            const int i = top * kAcross + k;
            const Rect r{kShelfRect.x + 16 + float(k % kAcross) * 100, kShelfRect.y + 56 + float(k / kAcross) * 118, 94, 110};
            canvas_.round(r, 18, Color{1, 1, 1, .12f}, Color{1, 1, 1, .07f});
            if (i == creatorPick_) focus(r, 18, 1);
            if (SDL_Texture* t = thingPicture(all[size_t(i)])) canvas_.image(t, {r.x + 9, r.y + 6, 76, 76}, 10, {0, 0, 1, 1});
            else canvas_.text(r.cx(), r.y + 44, all[size_t(i)].id == "point" ? "◎" : "3D", Font::Bold, 26, kMint, Align::Center);
            canvas_.text(r.cx(), r.y + 95, tr(all[size_t(i)].es.c_str(), all[size_t(i)].en.c_str()), Font::Regular, 12.5f, kWhite, Align::Center, 88);
            taps_.push_back({r, kMakeThing + i});
        }
    } else {
        const auto rows = creatorRows();
        if (!rows.empty()) {
            const int seen = std::min(9, int(rows.size())), top = std::clamp(creatorRow_ - seen + 2, 0, std::max(0, int(rows.size()) - seen));
            const Rect side{kSide.x, kSide.y, kSide.w, 62 + float(seen) * 51};
            canvas_.glass(side, 28);
            taps_.push_back({side, kMakePanel});
            std::string title = modes[creatorMode_];
            if (creatorMode_ == 0) {
                const world::Kind* k = world::find(WorldView::kinds(), q.things[size_t(creatorThing_)].kind);
                title = k ? tr(k->es.c_str(), k->en.c_str()) : q.things[size_t(creatorThing_)].kind;
            }
            canvas_.text(side.x + 22, side.y + 30, title, Font::Bold, 19, kWhite, Align::Left, 250);
            for (int k = 0; k < seen; k++) {
                const int i = top + k;
                std::string name, value;
                creatorSay(rows[size_t(i)], name, value);
                const Rect r{side.x + 12, side.y + 52 + float(k) * 51, side.w - 24, 46};
                canvas_.round(r, 16, Color{1, 1, 1, .09f}, Color{1, 1, 1, .055f});
                if (i == creatorRow_) focus(r, 16, 1);
                canvas_.text(r.x + 14, r.cy(), name, Font::Bold, 14.5f, kWhite, Align::Left, 110);
                taps_.push_back({r, kMakeRow + i * 3});
                canvas_.text(r.x + r.w - 68, r.cy(), value, Font::Regular, 14, kMuted, Align::Center, 84);
                for (const int s : {-1, 1}) {
                    const float x = s < 0 ? r.x + r.w - 126 : r.x + r.w - 14;
                    canvas_.stroke({{x + 3.f * float(-s), r.cy() - 6}, {x + 3.f * float(s), r.cy()}, {x + 3.f * float(-s), r.cy() + 6}}, 2.4f, accent_, accent_);
                    taps_.push_back({{s < 0 ? x - 22 : x - 26, r.y, 48, r.h}, kMakeRow + i * 3 + (s < 0 ? 1 : 2)});
                }
            }
        }
    }
    // Below: what may be done.
    const bool has = creatorThing_ >= 0 && creatorMode_ == 0;
    const bool own = !has && views_[size_t(creatorAt_)]->room().fromUser && creatorUndo_.empty();
    const Rect dock{32, 640, has ? 600.f : own ? 404.f : 210.f, 58};
    canvas_.glass(dock, 29);
    taps_.push_back({dock, kMakePanel});
    button({dock.x + 8, dock.y + 8, 194, 42}, tr("A  Añadir", "A  Add"), kMakeAdd, true, 1);
    if (own) button({dock.x + 210, dock.y + 8, 186, 42}, tr("Exportar ZIP", "Take out as ZIP"), kMakeZip, false, 1);
    if (has) button({dock.x + 210, dock.y + 8, 186, 42}, tr("Duplicar", "Double"), kMakeCopy, false, 1), button({dock.x + 404, dock.y + 8, 188, 42}, tr("−  Quitar", "−  Take away"), kMakeErase, false, 1);
    const std::string tip = creatorMode_ == 2 ? tr("Dos dedos o el stick derecho mueven la cámara para mirar", "Two fingers or the right stick move the camera to look round") :
                            has ? tr("Arrastra para moverlo. Con dos dedos, gira y cambia de tamaño", "Drag to move it. With two fingers, turn it and change its size") : tr("Toca un objeto, o añade uno. Y pasa al siguiente", "Touch a thing, or add one. Y goes to the next");
    canvas_.text(dock.x + dock.w + 22, dock.cy(), tip, Font::Regular, 15, kWhite.alpha(.85f), Align::Left, 560);
}

std::string App::doesName(const std::string& s) {
    static const struct { const char *id, *es, *en; } all[] = {{"stand", "Estar de pie", "Stand"}, {"look", "Mirar", "Look"}, {"sit", "Sentarse", "Sit"}, {"sleep", "Dormir", "Sleep"}, {"work", "Trabajar", "Work"}, {"play", "Jugar", "Play"}, {"read", "Leer", "Read"}, {"dance", "Bailar", "Dance"}, {"", "Lo suyo", "Its own"}, {"none", "Nada", "Nothing"}, {"switch", "Se enciende", "On and off"}, {"spin", "Gira", "It spins"}, {"jump", "Salta", "It jumps"}, {"go", "Lo usa", "It is used"}};
    for (const auto& a : all)
        if (s == a.id) return tr(a.es, a.en);
    return s;
}

void App::creatorSay(int row, std::string& name, std::string& value) {
    const world::World& q = creatorView()->world();
    if (creatorMode_ == 1) {
        const char* const es[] = {"Ventana", "Lámparas", "Color", "Encendidas", "Ver la hora", "Tiempo"};
        const char* const en[] = {"Window", "Lamps", "Colour", "They are lit", "See the hour", "Weather"};
        name = tr(es[row], en[row]);
        const char* const when[] = {tr("Al anochecer", "At nightfall"), tr("Siempre", "Always"), tr("Nunca", "Never")};
        const char* const hours[] = {tr("La real", "The real one"), "8:00", "13:00", "19:00", "23:00"};
        value = row == 0 ? format("%.0f %%", double(q.dayPower) * 100) : row == 1 ? format("%.0f %%", double(q.lampPower) * 100) : row == 2 ? std::to_string(creatorLamp_ + 1) + "/6" : row == 3 ? when[q.lampsWhen] : row == 4 ? hours[creatorHour_] : "";
        if (row == 5) {
            const char* const k[] = {tr("Despejado", "Clear"), tr("Nublado", "Cloudy"), tr("Niebla", "Fog"), tr("Lluvia", "Rain"), tr("Nieve", "Snow"), tr("Tormenta", "Storm")};
            value = k[std::clamp(int(views_[size_t(creatorAt_)]->sky().kind), 0, 5)];
        }
        return;
    }
    if (creatorMode_ == 2) {
        const char* const es[] = {"Lado", "Altura", "Cerca", "Mira al lado", "Mira arriba", "Ángulo"};
        const char* const en[] = {"Side", "Height", "Nearness", "Look aside", "Look up", "Angle"};
        name = tr(es[row], en[row]);
        const float v[] = {q.camera.at.x, q.camera.at.y, q.camera.at.z, q.camera.look.x, q.camera.look.y, q.camera.fov * 57.29578f};
        value = format(row == 5 ? "%.0f°" : "%.2f m", double(v[row]));
        return;
    }
    const world::Thing& t = q.things[size_t(creatorThing_)];
    const char* const es[] = {"Tamaño", "Giro", "Adelante", "De lado", "Izq. / der.", "Altura", "Fondo", "Color", t.kind == "point" ? "Qué hace" : "Al tocarlo", "Grupo", "Alinear", "Encendida"};
    const char* const en[] = {"Size", "Turn", "Tilt", "Roll", "Left / right", "Height", "Depth", "Colour", t.kind == "point" ? "What it does" : "When touched", "Group", "Arrange", "Lit"};
    name = tr(es[row], en[row]);
    int tint = 0;
    for (int i = 0; i < 7; i++)
        if (std::equal(kTints[i], kTints[i] + 3, t.tint)) tint = i;
    switch (row) {
        case 0: value = format("%.0f %%", double(t.size) * 100); break;
        case 1: case 2: case 3: value = format("%.0f°", double(t.turn[row - 1])); break;
        case 4: value = format("%.2f m", double(t.at.x)); break;
        case 5: value = format("%.2f m", double(t.at.y)); break;
        case 6: value = format("%.2f m", double(t.at.z)); break;
        case 7: value = tint ? std::to_string(tint) + "/6" : tr("El suyo", "Its own"); break;
        case 8: value = doesName(t.touch); break;
        case 9: value = t.group ? std::to_string(t.group) + " (" + std::to_string(creatorGroup(creatorThing_).size()) + ")" : tr("Va solo", "By itself"); break;
        case 11: value = t.on ? tr("Sí", "Yes") : "No"; break;
        default: value = ""; break;
    }
}

SDL_Texture* App::thingPicture(const world::Kind& k) {
    const auto i = thingPictures_.find(k.id);
    if (i != thingPictures_.end()) return i->second;
    SDL_Texture*& t = thingPictures_[k.id];
    t = nullptr;
    media::Picture p;
    std::string why;
    if (k.mine || k.file.size() < 5 || !media::loadPicture(k.file.substr(0, k.file.size() - 4) + ".png", p, why)) return nullptr;
    t = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.width, p.height);
    if (t) SDL_UpdateTexture(t, nullptr, p.rgba.data(), p.width * 4), SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND), SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    return t;
}
}  // namespace mnx::ui
