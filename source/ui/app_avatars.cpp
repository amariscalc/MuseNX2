// MuseNX2 — SPDX-License-Identifier: MIT
// The part of App that has to do with the characters: who is in each room, what a finger does to them, the Avatars
// screen, their personality, and bringing them in and out.
#include <sys/stat.h>

#include <algorithm>
#include <cmath>

#include "core/json.h"
#include "core/log.h"
#include "core/version.h"
#include "core/zip.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr int kColumns = 4, kShownRows = 2;
constexpr double kHold = .6;
constexpr int kPackage = 1;  // of docs/PACKAGES.md

struct Persona {
    const char *id, *es, *en, *aboutEs, *aboutEn, *text;
};
// What Muse reads in this device's guide. It is a wish of its owner, and Muse decides what to do with it.
const Persona kPersonas[] = {
    {"", "Muse original", "Original Muse", "Muse como es, sin cambios", "Muse as it is, with no changes", ""},
    {"assistant", "Asistente general", "General assistant", "Claro, breve y práctico", "Clear, brief and practical",
     "Be a clear and practical assistant. Answer first, in one or two short sentences, and give the details only when they are asked for."},
    {"companion", "Compañero virtual", "Virtual companion", "Cercano, tranquilo y atento", "Warm, calm and attentive",
     "Be a warm and calm companion. Talk naturally, take an interest in what your owner tells you, and keep your turns short. Say honestly that you are an AI if it is asked."},
    {"curious", "Amigo curioso", "Curious friend", "Amable, divertido, curioso y servicial", "Kind, funny, curious and helpful",
     "Be a kind, cheerful and curious friend who loves to help. Suggest inventive and practical ideas for everyday problems, enjoy small jokes, encourage your owner, "
     "and remind them gently of what they have to do. Keep it simple, so that a child can follow it."},
};
}  // namespace

// ---- Who is there --------------------------------------------------------------------------------------------------

void App::loadCast() {
    cast_ = avatar::Cast();
    cast_.scan(platform::assetPath("avatars"), false);
    if (!safe_) cast_.scan(platform::dataPath("avatars"), true);
    for (const std::string& p : cast_.problems) logf("avatar not loaded: %s", p.c_str());
    castViews_.clear();
    for (auto& [id, t] : previews_)
        if (t) SDL_DestroyTexture(t);
    previews_.clear();
    previewsComing_.clear();
    // In the order in which they are shown: Muse's own look first, whether it is here yet or not.
    castOrder_ = {"muse"};
    for (const char* id : {"candela-plush", "candela-3d", "candela", "lumi", "lumi-sol", "lumi-nube", "lumi-gota"})
        if (cast_.find(id) >= 0) castOrder_.push_back(id);
    for (const avatar::Pack& p : cast_.packs)
        if (std::find(castOrder_.begin(), castOrder_.end(), p.id) == castOrder_.end()) castOrder_.push_back(p.id);
    castOrder_.push_back("none");
}

// The character of a room: its own, or the usual one. A room whose video already has somebody gets nobody else, unless
// its owner says so. Whoever is missing leaves its place to Lumi.
std::string App::characterOf(int index) const {
    if (index < 0 || index >= int(views_.size())) return "";
    const rooms::Room& room = views_[size_t(index)]->room();
    const bool draft = editing_ && index == draftAt_;
    std::string id = draft ? draftAvatar_ : prefs(index).avatar;
    if (id == "none" || (id.empty() && !(draft ? draft_.drawnAvatar : room.drawnAvatar))) return "";
    if (id.empty()) id = config_.avatar;
    if (id == "none") return "";
    for (const std::string& one : {id, std::string("candela-plush"), std::string("lumi")})
        if (cast_.find(one) >= 0) return one;
    return "";
}

AvatarView* App::castView(const std::string& id) {
    const int i = cast_.find(id);
    if (i < 0) return nullptr;
    auto& v = castViews_[id];
    if (!v.view) {
        avatar::Pack pack = cast_.packs[size_t(i)];
        avatar::Lips lips;
        if (auto own = config_.characters.find(id); own != config_.characters.end()) {
            pack.bounce *= own->second.bounce;
            const std::string& s = own->second.shadow;
            lips = avatar::Lips::parse(own->second.mouth);
            if (!s.empty()) pack.shadow.kind = s == "none" ? avatar::Shadow::Kind::None : s == "oval" ? avatar::Shadow::Kind::Oval : avatar::Shadow::Kind::Shape;
        }
        if (id == "muse") {  // its pictures say nothing of how it moves: this is MuseNX2's part
            pack.trim = pack.presence = true;
            if (pack.emitters.empty()) {
                const float w = pack.width, h = pack.height;
                auto add = [&](const char* shape, const char* with, float rate, float size, float x, float y, float up, float r, float g, float b) {
                    avatar::Emitter e;
                    e.shape = shape, e.with = with, e.rate = rate, e.size = size * h, e.x = x * w, e.y = y * h, e.spread = .22f * w, e.speedY = -up * h, e.r = r, e.g = g, e.b = b;
                    pack.emitters.push_back(e);
                };
                add("heart", "happy", 3, .055f, .5f, .2f, .18f, 1, .54f, .60f);
                add("spark", "wave", 6, .045f, .5f, .25f, .20f, 1, .86f, .55f);
                add("z", "sleeping", .6f, .07f, .72f, .2f, .09f, .80f, .86f, 1);
            }
        }
        v.view = std::make_unique<AvatarView>(pack, clock_, hardware(), dressOf(id), std::vector<std::string>{platform::assetPath("wear"), platform::dataPath("wear")});
        v.view->setLips(lips);
    }
    v.used = now_;
    return v.view.get();
}

App::Place App::placeOf(int index, const Rect& r) const {
    const RoomView& v = *views_[size_t(index)];
    if (const WorldView* w = v.world()) {  // where it is in the room, as the camera sees it
        const WorldView::Actor a = w->actor();
        return {r.x + a.x * r.w, r.y + a.y * r.h, a.height * r.h};
    }
    const rooms::Room& room = editing_ && index == draftAt_ ? draft_ : v.room();
    const Config::Room p = editing_ && index == draftAt_ ? Config::Room() : prefs(index);
    const float part = room.avatarSize * p.size, y0 = v.place(r, 0, 0).y;
    const SDL_FPoint feet = v.place(r, room.avatarX + p.x, room.avatarY + p.y + room.avatarSize * .5f);
    float x = feet.x;
    if (index == fullRoom_ && std::max(chatAt_, deskAt_) > 0 && full_) x += (std::min(x, 360.f) - x) * ease(std::max(chatAt_, deskAt_));  // it makes room for what is written
    return {x, feet.y, v.place(r, 0, part).y - y0};
}

void App::updateCast(float dt) {
    // Nobody touches anything and nobody talks: it falls asleep. Late at night, sooner.
    const bool calm = !talking_ && !avatar_.previewing() && !intro_ && wizard_ < 0 && (avatar_.state() == avatar::State::Idle || avatar_.state() == avatar::State::Disconnected);
    if (!calm) awakeAt_ = now_;
    const bool sleeps = calm && now_ - awakeAt_ > (hour_ >= 23 || hour_ < 7 ? sleepAfter_ / 2 : sleepAfter_);
    if (sleeps != asleep_) logf("avatar: %s", (asleep_ = sleeps) ? "asleep" : "awake");
    for (auto i = castViews_.begin(); i != castViews_.end();) {
        AvatarView& v = *i->second.view;
        const bool used = now_ - i->second.used < std::max(.25, 3 / double(std::max(.5f, fps_))) && !suspended_;
        v.setPlaying(used);
        if (used) {
            v.setEnergy(hourNow_ >= 7 && hourNow_ < 21 ? 1.f : hourNow_ >= 21 && hourNow_ < 23 ? .7f : .5f);
            v.setState(avatar_.state(), avatar_.look(), asleep_);
            v.update(renderer_);
        }
        // One that is not seen for a while gives its memory back.
        i = now_ - i->second.used > 20 ? castViews_.erase(i) : std::next(i);
    }
    (void)dt;
    if (avatarSync_.update(link_, session_.state() == muse::SessionState::Open, vault_.has())) {
        // Your Muse has just come for the first time: it takes its place.
        const bool before = cast_.find("muse") >= 0;
        loadCast();
        if (!before && cast_.find("muse") >= 0 && !config_.museSeen) {
            config_.museSeen = true;
            config_.avatar = "muse";
            say(tr("Tu Muse ya está aquí", "Your Muse is here"));
        }
    }
    // A finger that stays on the character begins a conversation, or ends its rest.
    if (touching_ && !dragged_ && !held_ && now_ - touchAt_ > kHold && config_.touchTalk && full_ && fullAt_ >= 1 && !talking_ && !editing_) {
        AvatarView* v = castView(characterOf(fullRoom_));
        if (v && v->hit(touchX_, touchY_) != AvatarView::Part::None) {
            held_ = true;
            v->react("wave");
            toggleTalk();
        }
    }
}

void App::refreshMuse() {
    if (session_.state() != muse::SessionState::Open) return say(tr("Cuando haya conexión con Muse", "When there is a link to Muse"));
    if (avatarSync_.busy()) return say(tr("Ya se está mirando", "It is being looked at"));
    avatarSync_.again();
    say(tr("Mirando si tu Muse ha cambiado…", "Looking whether your Muse has changed…"));
}

std::string App::standIn() const {
    const std::string mine = prefs(selected_).avatar, wanted = mine.empty() ? config_.avatar : mine;
    if (wanted != "muse" || cast_.find("muse") >= 0) return "";
    const int i = cast_.find(characterOf(selected_));
    return i < 0 ? "" : tr(cast_.packs[size_t(i)].nameEs.c_str(), cast_.packs[size_t(i)].nameEn.c_str());
}

bool App::touchCharacter(AvatarView* v, float x, float y) {
    const AvatarView::Part part = v ? v->hit(x, y) : AvatarView::Part::None;
    if (part == AvatarView::Part::None) return false;
    const bool was = asleep_;
    awakeAt_ = now_;
    pats_ = now_ - patAt_ < 2.5 ? pats_ + 1 : 1;
    patAt_ = now_;
    if (was) return true;  // the touch wakes it, and that is its reaction
    if (part == AvatarView::Part::Head) v->react(pats_ >= 5 ? "surprised" : "happy", pats_ >= 3 ? 2.6 : 1.7);
    else if (pats_ >= 5) v->react("sad", 1.6);
    else v->react(pats_ % 2 ? "wave" : "surprised");
    if (config_.sound) output_.ring();
    return true;
}

void App::express(const std::string& what, double seconds) {
    awakeAt_ = now_;
    if (AvatarView* v = castView(characterOf(full_ ? fullRoom_ : selected_))) v->react(what, seconds);
}

void App::drawCharacter(int index, const Rect& r, float light, float alpha) {
    const std::string id = characterOf(index);
    AvatarView* v = id.empty() ? nullptr : castView(id);
    if (!v || !views_[size_t(index)]->visible()) return;
    const Place p = placeOf(index, r);
    // It is in the room's light: that of a drawn room, or, before a video, a little of the night.
    const LiveScene* live = views_[size_t(index)]->live();
    const LiveScene::Light there = live ? live->ambient() : LiveScene::Light{rooms::isNight(hour_) ? Color{.84f, .87f, 1, 1} : kWhite, 0};
    AvatarView::Stance stance;
    WorldView* world = views_[size_t(index)]->world();
    if (world) {
        const WorldView::Actor a = world->actor();
        const world::Life& l = world->life();
        // On a bed it lies; on the floor it sleeps on its feet, as always.
        stance = {l.doing() == "sleep" ? l.at().y > .2f ? "lie" : "" : l.doing(), l.steps(), a.yaw, a.pitch, .95f, true};
        v->setLight(there.tint, 0);
    } else v->setLight(mix(kWhite, there.tint, .62f), there.side);
    stance.tall = world ? world->tall() : 1;
    v->setStance(stance);
    if (world && world->hasWho()) return v->placed(canvas_, p.x, p.y, p.height, alpha);  // it is in the picture of the room already
    if (touching_ && index == (full_ ? fullRoom_ : selected_) && v->bounds().w > 0) v->lookAt((touchX_ - v->bounds().cx()) / 400, (touchY_ - v->bounds().cy()) / 300, 1.5);
    v->draw(canvas_, p.x, p.y, p.height, alpha, light);
    if (world) world->drawFront(canvas_, r, v->bounds(), light, alpha);  // the sofa that is before it
}

void App::chooseCharacter(const std::string& id) {
    if (id == "muse" && cast_.find("muse") < 0)
        say(vault_.has() ? tr("Tu Muse aún se está descargando; mientras, estará Candela", "Your Muse is still on its way; Candela is there meanwhile")
                         : tr("El Muse original llega al emparejar; mientras, estará Candela", "The original Muse comes when you pair; Candela is there meanwhile"));
    if (onlyHere_) {
        Config::Room p = prefs(selected_);
        p.avatar = id;
        setPrefs(selected_, p);
    } else {
        config_.avatar = id;
        // The room that is chosen follows at once, or it would seem that nothing has happened.
        Config::Room p = prefs(selected_);
        p.avatar.clear();
        setPrefs(selected_, p);
    }
    if (AvatarView* v = castView(id)) v->react("wave");
}

// ---- Personality ---------------------------------------------------------------------------------------------------

std::vector<App::Personality> App::personalities() const {
    std::vector<Personality> out;
    for (const Persona& p : kPersonas) out.push_back({p.id, tr(p.es, p.en), tr(p.aboutEs, p.aboutEn), p.text});
    const std::string folder = platform::dataPath("personalities");
    for (const std::string& f : listFolder(folder, false)) {
        std::vector<uint8_t> d;
        if (f.size() < 5 || f.compare(f.size() - 4, 4, ".txt") != 0 || !readFile(folder + "/" + f, d, 2000)) continue;
        const std::string name = f.substr(0, f.size() - 4), text(d.begin(), d.end());
        out.push_back({"file:" + name, name, text.substr(0, text.find('\n')), text});
    }
    return out;
}

void App::usePersonality() {
    std::string text;
    for (const Personality& p : personalities())
        if (p.id == config_.personality) text = p.text;
    commands_.setGuide(guide() + (text.empty() ? "" : "\n## How its owner would like you to talk here\n\n" + text + "\n"));
}

void App::tellPersonality() {
    if (!link_ || session_.state() != muse::SessionState::Open) return say(tr("Hace falta estar conectado a Muse", "It needs the link to Muse"));
    std::string text = "Go back to your usual way of talking on my MuseNX2 device.";
    for (const Personality& p : personalities())
        if (p.id == config_.personality && !p.text.empty()) text = "From now on, when we talk on my MuseNX2 device: " + p.text;
    say(link_->chat("chat:personality", text, platform::dataPath("chat.part")) ? tr("Enviado a tu chat con Muse…", "Sent to your chat with Muse…")
                                                                                : tr("Espera un momento y repite", "Wait a moment and try again"));
}

// ---- In and out ----------------------------------------------------------------------------------------------------

// import/*.zip: characters and rooms. In a thread, as a ZIP may be big.
namespace {
std::string endOf(const std::string& f) {
    const size_t dot = f.find_last_of('.');
    std::string e = dot == std::string::npos ? "" : f.substr(dot + 1);
    for (char& c : e) c = char(std::tolower(uint8_t(c)));
    return e;
}
// A model by itself becomes a character: its folder, with an avatar.json that names it. It is read whole before.
bool wrapModel(const std::string& from, const std::string& folder, const std::string& name, std::string& error) {
    std::vector<uint8_t> d;
    if (endOf(from) == "gltf" ? !model::packGltf(from, d, error) : !readFile(from, d, model::kMostFile)) return error = error.empty() ? "it cannot be read, or it is over 48 MB" : error, false;
    model::Model m;
    if (!model::parseGlb(d.data(), d.size(), m, error)) return false;
    size_t bytes = m.vertices * sizeof(model::Vertex) * 2;
    for (const media::Picture& p : m.pictures) bytes += p.rgba.size();
    if (bytes > size_t(128) << 20) return error = "its pictures take more than 128 MB of memory", false;
    FILE* f = std::fopen((folder + "/model.glb").c_str(), "wb");
    const bool wrote = f && std::fwrite(d.data(), 1, d.size(), f) == d.size();
    if (!f || std::fclose(f) || !wrote) return error = "the card is full", false;
    Json j = newObject();
    cJSON_AddNumberToObject(j.get(), "format", 1), cJSON_AddStringToObject(j.get(), "name", name.c_str()), cJSON_AddStringToObject(j.get(), "model", "model.glb"), cJSON_AddStringToObject(j.get(), "shadow", "oval");
    const std::string body = text(j.get());
    if (!(f = std::fopen((folder + "/avatar.json").c_str(), "wb"))) return false;
    std::fwrite(body.data(), 1, body.size(), f);
    return std::fclose(f) == 0;
}
}  // namespace

void App::startImport() {
    if (importer_) return;
    ::mkdir(platform::dataPath("import").c_str(), 0777);
    std::vector<std::string> zips;
    for (const std::string& f : listFolder(platform::dataPath("import"), false))
        if (const std::string e = endOf(f); e == "zip" || e == "glb" || e == "gltf" || e == "vrm" || e == "vrma") zips.push_back(f);
    if (zips.empty()) return say(std::string(tr("Pon los ZIP o los modelos GLB en ", "Put the ZIP files or the GLB models in ")) + platform::dataPath("import"));
    imports_ = {};
    imports_.zips = zips;
    imported_ = false;
    importer_ = SDL_CreateThread([](void* p) {
        App& me = *static_cast<App*>(p);
        platform::enterWorker();
        for (const std::string& f : me.imports_.zips) {
            std::string error;
            const std::string from = platform::dataPath("import/" + f), temp = platform::dataPath("import/unpacked");
            if (const std::string e = endOf(f); e == "vrma" || e == "glb") {  // movements, and nobody in them
                model::Model m;
                std::string why;
                if (model::loadGlb(from, m, why, true) && (e == "vrma" || !m.triangles)) {
                    const model::Humanoid h = model::humanoidOf(m);
                    ::mkdir(platform::dataPath("animations").c_str(), 0777);
                    const bool good = h.good() && std::rename(from.c_str(), platform::dataPath("animations/" + f).c_str()) == 0;
                    logf("import: %s: %s", f.c_str(), good ? "movements" : h.good() ? "the card did not take it" : ("it lacks " + h.missing).c_str());
                    if (good) me.imports_.moves++;
                    else me.imports_.problem = f;
                    continue;
                }
                if (e == "vrma") {
                    logf("import: %s: %s", f.c_str(), why.c_str()), me.imports_.problem = f;
                    continue;
                }
            }
            removeFolder(temp);
            ::mkdir(temp.c_str(), 0777);
            std::string base = f.substr(0, f.find_last_of('.'));
            const std::string called = base;
            for (char& c : base)
                if (!plainName(std::string("a") + c + "a")) c = '-';
            if (base.empty() || base[0] == '.') base = "import";
            avatar::Pack pack;
            rooms::Room room;
            const bool single = endOf(f) != "zip";
            bool isRoom = false, ok = single ? wrapModel(from, temp, called, error) : unzip(from, temp, {}, error);
            if (ok && !isFile(temp + "/avatar.json") && !isFile(temp + "/manifest.json") && (isFile(temp + "/room.ini") || isFile(temp + "/loop.mp4") || isFile(temp + "/world.json") || isFile(temp + "/background.mp4"))) {
                isRoom = true;
                ok = rooms::loadRoom(temp, room, error);
            } else if (ok) {
                ok = avatar::loadPack(temp, pack, error);
                model::Model m;
                std::string why;
                if (ok && !pack.model.empty() && model::loadGlb(temp + "/" + pack.model, m, why))
                    if (const model::Humanoid h = model::humanoidOf(m); !h.good()) me.imports_.stiff = f, logf("import: %s: it lacks %s: its joints cannot be moved", f.c_str(), h.missing.c_str());
            }
            // Who made it says for which MuseNX2: a later kind of package may have what this one does not know.
            std::vector<uint8_t> label;
            if (ok && readFile(temp + "/musenx2.json", label, 64 * 1024)) {
                Json j = parseJson(std::string(label.begin(), label.end()));
                if (num(j.get(), "package") > kPackage) ok = false, error = "it needs a later version of MuseNX2";
            }
            const std::string shelf = platform::dataPath(isRoom ? "rooms" : "avatars");
            ::mkdir(shelf.c_str(), 0777);
            std::string id = base;
            // Its own id is not taken from anybody, nor from what comes with the program.
            for (int n = 2; ok && (isFolder(shelf + "/" + id) || isFolder(platform::assetPath(std::string(isRoom ? "rooms/" : "avatars/") + id)) || id == "muse" || id == "none"); n++) id = base + "-" + std::to_string(n);
            if (ok && std::rename(temp.c_str(), (shelf + "/" + id).c_str()) != 0) ok = false, error = "the card did not take it";
            removeFolder(temp);
            if (ok) std::rename(from.c_str(), (from + ".done").c_str());
            else me.imports_.problem = f;
            (ok ? isRoom ? me.imports_.rooms : me.imports_.avatars : me.imports_.failed).push_back(id);
            logf("import: %s: %s", f.c_str(), ok ? isRoom ? "a room" : "a character" : error.c_str());
        }
        me.imported_ = true;
        return 0;
    }, "import", this);
    say(tr("Importando…", "Bringing in…"));
}

void App::updateImport() {
    if (!importer_ || !imported_) return;
    SDL_WaitThread(importer_, nullptr);
    importer_ = nullptr;
    for (auto& v : views_)
        if (WorldView* w = v->world()) w->setWho(nullptr, nullptr, {});  // nobody of those that go is drawn again
    if (!imports_.avatars.empty()) loadCast();
    if (imports_.moves) ModelView::again(), castViews_.clear(), motionWho_.clear();  // all of them can do it now
    for (const std::string& id : imports_.rooms) placeRoom(id);
    if (!imports_.problem.empty()) say(imports_.problem + tr(": no se ha podido importar; el motivo está en musenx2.log", ": it could not come in; musenx2.log says why"));
    else if (!imports_.stiff.empty()) say(imports_.stiff + tr(": no tiene un esqueleto que se entienda; se moverá entero. Avatares › Animación › Diagnóstico", ": it has no skeleton that is understood; it will move whole. Avatars › Animation › Diagnosis"));
    else if (imports_.moves) say(std::to_string(imports_.moves) + tr(" archivos de animación nuevos", " files of movements, new"));
    else say(std::to_string(imports_.avatars.size()) + tr(" personajes y ", " characters and ") + std::to_string(imports_.rooms.size()) + tr(" habitaciones nuevas", " rooms, new"));
}

void App::exportFolder(const std::string& folder, const std::string& id) {
    std::string error;
    ::mkdir(platform::dataPath("export").c_str(), 0777);
    const std::string to = platform::dataPath("export/" + id + ".zip");
    // What it is, for whoever gets it: docs/PACKAGES.md. Nothing of this console or of its owner goes in it.
    const bool character = isFile(folder + "/avatar.json") || isFile(folder + "/manifest.json");
    Json j = newObject();
    cJSON_AddNumberToObject(j.get(), "package", kPackage);
    cJSON_AddStringToObject(j.get(), "type", character ? "avatar" : "room");
    cJSON_AddStringToObject(j.get(), "id", id.c_str());
    cJSON_AddStringToObject(j.get(), "made_with", MUSENX2_NAME " " MUSENX2_VERSION);
    cJSON* needs = cJSON_AddArrayToObject(j.get(), "needs");
    if (const int i = catalog_.find(id); !character && i >= 0) {
        const rooms::Room& room = catalog_.rooms[size_t(i)];
        cJSON_AddStringToObject(j.get(), "title", room.titleEn.c_str());
        if (!room.base.empty()) cJSON_AddItemToArray(needs, cJSON_CreateString(("room:" + room.base).c_str()));
    }
    const std::string label = text(j.get());
    if (folder.rfind(platform::dataPath(""), 0) == 0)  // what comes with the program is read only, and goes as it is
        if (FILE* f = std::fopen((folder + "/musenx2.json").c_str(), "wb")) std::fwrite(label.data(), 1, label.size(), f), std::fclose(f);
    say(zipFolder(folder, to, error) ? to : error);
}

// ---- The screen ----------------------------------------------------------------------------------------------------

void App::handleAvatars(Button b) {
    const int side = b == Button::Right ? 1 : b == Button::Left ? -1 : 0, down = b == Button::Down ? 1 : b == Button::Up ? -1 : 0;
    if (b == Button::Y) return act(kPages + (castPage_ + 1) % castPages());
    switch (castPage_) {
        case 0: {
            const int n = int(castOrder_.size());
            if (side || down) castAt_ = std::clamp(castAt_ + side + down * kColumns, 0, n - 1);
            if (b == Button::A) act(kCast + castAt_);
            if (b == Button::X) act(kScope);
            if (b == Button::Minus) act(kImport);
            break;
        }
        case 1:
            if (side || down) preview_ = (preview_ + side + down * 2 + avatar::kStates) % avatar::kStates;
            if (side || down || b == Button::A) act(kStatesId + preview_);
            if (b == Button::X) avatar_.endPreview();
            if (b == Button::Minus) toggleMicrophone();
            break;
        case 2: {
            const int n = int(personalities().size());
            if (down) personaAt_ = std::clamp(personaAt_ + down, 0, n - 1);
            if (b == Button::A) act(kPersona + personaAt_);
            if (b == Button::X) act(kTell);
            break;
        }
        case 4: handleStudio(b); break;
        case 5: handleMotion(b); break;
        default:
            if (placing_) {  // the mouth, by the buttons
                AvatarView* v = castView(characterOf(selected_));
                if (b == Button::A || b == Button::X) placing_ = false, saveConfig();
                else if ((side || down) && v && v->moveLips(float(side) * .006f, float(down) * .006f, 0)) keepLips(*v);
                break;
            }
            if (down) placeRow_ = (placeRow_ + down + 8) % 8;
            if (side) movePlace(placeRow_, float(side));
            if (b == Button::A && (placeRow_ == 3 || placeRow_ == 6)) movePlace(placeRow_, 1);
            if (b == Button::X) act(kScope);
    }
}

// Its owner says where a character of one piece has its mouth. It is found again in each picture, and the voice opens it.
void App::keepLips(const AvatarView& v) { config_.characters[v.pack().id].mouth = v.lips().text(); }

void App::movePlace(int row, float step) {
    if (views_.empty()) return;
    if (row > 5) {
        AvatarView* v = castView(characterOf(selected_));
        if (!v || !v->speechless()) return say(tr("Este personaje ya mueve su propia boca", "This character already moves its own mouth"));
        if (row == 6) {
            placing_ = !placing_;
            if (!placing_) saveConfig();
            return;
        }
        if (!v->moveLips(0, 0, step * .015f)) return say(tr("Primero, dile dónde está", "First, say where it is"));
        keepLips(*v);
        return saveConfig();
    }
    Config::Room p = prefs(selected_);
    if (row == 0) p.size = std::clamp(p.size + step * .05f, .3f, 2.5f);
    if (row == 1) p.x = std::clamp(p.x + step * .02f, -.6f, .6f);
    if (row == 2) p.y = std::clamp(p.y - step * .02f, -.6f, .6f);
    if (row == 3) p.size = 1, p.x = p.y = 0;
    if (row > 3) {  // the character's own, in every room
        const std::string who = characterOf(selected_);
        if (who.empty()) return;
        Config::Character& c = config_.characters[who];
        static const char* const kinds[] = {"", "shape", "oval", "none"};
        int at = 0;
        for (int i = 0; i < 4; i++)
            if (c.shadow == kinds[i]) at = i;
        if (row == 4) c.bounce = std::clamp(c.bounce + step * .1f, 0.f, 2.f);
        if (row == 5) c.shadow = kinds[(at + int(step) + 4) % 4];
        castViews_.erase(who);
        return saveConfig();
    }
    setPrefs(selected_, p);
}

void App::drawPreview(const std::string& id, const Rect& r, float a) {
    const int i = cast_.find(id);
    if (i < 0) {  // nobody, or Muse before it comes
        const Color c = kMuted.alpha(.55f * a);
        if (id == "muse") {
            drawIndicator(canvas_, r.cx(), r.cy(), 10, {kViolet.r, kViolet.g, kViolet.b, .5f, 1, 0}, vault_.has() ? avatar::State::Connecting : avatar::State::Idle, now_, a);
        } else {
            canvas_.outline({r.cx() - 22, r.cy() - 22, 44, 44}, 22, 3, c);
            canvas_.stroke({{r.cx() - 15, r.cy() + 15}, {r.cx() + 15, r.cy() - 15}}, 3, c, c);
        }
        return;
    }
    const avatar::Pack& p = cast_.packs[size_t(i)];
    if (p.builtin >= 0) return drawLumi(canvas_, r.cx(), r.cy() + 6, r.h * .72f, {p.r, p.g, p.b, .2f, 1, 0}, avatar::State::Idle, now_ + i, a, p.builtin);
    auto [t, fresh] = previews_.try_emplace(id, nullptr);
    if (fresh && !p.preview.empty()) previewsComing_[id] = media::PictureLoader::want(p.path + "/" + p.preview, {media::Matte::Kind::Border, 255, 255, 255});
    if (auto job = previewsComing_.find(id); job != previewsComing_.end()) {
        if (!job->second->done) return drawIndicator(canvas_, r.cx(), r.cy(), 9, {p.r, p.g, p.b, .5f, 1, 0}, avatar::State::Connecting, now_, a);
        if (!job->second->pictures.empty()) {
            const media::Picture& pic = job->second->pictures[0];
            t->second = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, pic.width, pic.height);
            if (t->second) SDL_UpdateTexture(t->second, nullptr, pic.rgba.data(), pic.width * 4), SDL_SetTextureScaleMode(t->second, SDL_ScaleModeLinear), Canvas::count(pic.rgba.size());
        }
        previewsComing_.erase(job);
    }
    if (!t->second) return canvas_.text(r.cx(), r.cy(), p.nameEn.substr(0, 1), Font::Bold, 40, Color{p.r, p.g, p.b, a}, Align::Center);
    int w = 1, h = 1;
    SDL_QueryTexture(t->second, nullptr, nullptr, &w, &h);
    const float s = std::min(r.w / float(w), r.h / float(h));
    canvas_.sprite(t->second, {s, 0, 0, s, r.cx() - float(w) * s / 2, r.cy() - float(h) * s / 2}, {0, 0, w, h}, a);
}

void App::drawAvatars(float a) {
    const Rect stage{40, 104, 560, 540}, panel{616, 104, 624, 540};
    canvas_.glass(stage, 28, a);
    const std::string mine = characterOf(selected_), shown = mine.empty() && cast_.find(config_.avatar) >= 0 ? config_.avatar : mine;
    AvatarView* v = castView(shown);
    if (castPage_ != 3 || !v || mine.empty()) placing_ = false;
    if (v) v->placing(placing_);
    if (placing_) {  // near, to put its mouth
        v->draw(canvas_, stage.cx(), stage.y + 440, 390 / v->pack().scale, a);
        canvas_.text(stage.cx(), stage.y + 474, v->lips().set() && !v->lipsFound() ? tr("Aquí no la encuentro: tócala otra vez", "It is not found here: touch it again") : tr("Toca donde tiene la boca", "Touch where its mouth is"), Font::Bold, 21, kWhite.alpha(a), Align::Center, 520);
        canvas_.text(stage.cx(), stage.y + 506, tr("Con la cruceta la mueves poco a poco. A termina", "The D-pad moves it little by little. A ends"), Font::Regular, 16, kMuted.alpha(a), Align::Center, 520);
    } else if (castPage_ == 3 && !views_.empty()) {  // in its room, where it will be
        const Rect r{stage.x + 20, stage.y + 40, 520, 292.5f};
        if (views_[size_t(selected_)]->visible()) views_[size_t(selected_)]->draw(canvas_, r, 0, 1, a), drawCharacter(selected_, r, 1, a);
        canvas_.outline(r, 4, 2, accent_.alpha(a));
        const rooms::Room& room = views_[size_t(selected_)]->room();
        canvas_.text(stage.cx(), r.y + r.h + 34, tr(room.titleEs.c_str(), room.titleEn.c_str()), Font::Bold, 22, kWhite.alpha(a), Align::Center, 500);
        canvas_.text(stage.cx(), r.y + r.h + 64, tr("Se guarda solo para esta habitación", "It is kept for this room only"), Font::Regular, 16, kMuted.alpha(a), Align::Center);
    } else if (castPage_ == 4 && v && v->model()) {
        drawStudioStage(stage, *v, a);
    } else if (castPage_ == 5 && v && v->model()) {
        drawMotionStage(stage, *v, a);
    } else if (v) {
        canvas_.glow(stage.cx(), stage.y + 250, 250, 230, Color{v->pack().r, v->pack().g, v->pack().b, .22f * a});
        v->draw(canvas_, stage.cx(), stage.y + 404, 330 / v->pack().scale, a);
        canvas_.text(stage.cx(), stage.y + 446, tr(v->pack().nameEs.c_str(), v->pack().nameEn.c_str()), Font::Bold, 25, kWhite.alpha(a), Align::Center, 500);
        const bool mic = microphone_.state() == audio::Microphone::State::Recording && !talking_;
        canvas_.text(stage.cx(), stage.y + 476, stateName(avatar_.state()) + " · " + (mic ? tr("nivel real de tu micrófono", "the real level of your microphone") : avatar_.previewing() ? tr("vista previa local: Muse no interviene", "local preview: Muse takes no part") : asleep_ ? tr("dormido", "asleep") : tr("estado real", "real state")), Font::Regular, 16, kMuted.alpha(a), Align::Center, 520);
        canvas_.text(stage.cx(), stage.y + 508, tr("Tócalo: la cabeza y el cuerpo no son lo mismo", "Touch it: its head and its body are not the same"), Font::Regular, 15, kMuted.alpha(a * .75f), Align::Center);
    } else {
        canvas_.text(stage.cx(), stage.cy(), tr("Nadie en esta habitación", "Nobody in this room"), Font::Bold, 22, kMuted.alpha(a), Align::Center);
    }

    canvas_.glass(panel, 28, a);
    const char* const pages[] = {tr("Personajes", "Characters"), tr("Estados", "States"), tr("Personalidad", "Personality"), tr("Sitio", "Place"), tr("Estilo 3D", "3D style"), tr("Animación", "Animation")};
    float x = panel.x + 18;
    for (int i = 0; i < castPages(); i++) {
        const float w = canvas_.textWidth(pages[i], Font::Bold, 16) + 30;
        const Rect r{x, panel.y + 16, w, 34};
        if (i == castPage_) canvas_.round(r, 17, Color{1, 1, 1, .17f * a}, Color{1, 1, 1, .13f * a});
        canvas_.text(r.cx(), r.cy(), pages[i], Font::Bold, 16, (i == castPage_ ? kWhite : kMuted).alpha(a), Align::Center);
        taps_.push_back({{r.x, r.y - 8, r.w, 50}, kPages + i});
        x += w + 6;
    }
    if (castPage_ == 4) return drawStudio(panel, a);
    if (castPage_ == 5) return drawMotion(panel, a);
    if (castPage_ == 0) {
        const std::string own = views_.empty() ? "" : prefs(selected_).avatar, now = own.empty() ? config_.avatar : own;
        const int top = std::max(0, castAt_ / kColumns - kShownRows + 1);
        for (int k = 0; k < kColumns * kShownRows; k++) {
            const int i = top * kColumns + k;
            if (i >= int(castOrder_.size())) break;
            const std::string& id = castOrder_[size_t(i)];
            const Rect r{panel.x + 18 + float(k % kColumns) * 148, panel.y + 64 + float(k / kColumns) * 184, 140, 176};
            const bool on = id == now;
            canvas_.round(r, 20, Color{1, 1, 1, (on ? .17f : .06f) * a}, Color{1, 1, 1, (on ? .11f : .04f) * a});
            if (i == castAt_) focus(r, 20, a);
            drawPreview(id, {r.x + 14, r.y + 12, r.w - 28, 118}, a);
            const int at = cast_.find(id);
            canvas_.text(r.cx(), r.y + 150, at >= 0 ? tr(cast_.packs[size_t(at)].nameEs.c_str(), cast_.packs[size_t(at)].nameEn.c_str()) : id == "muse" ? tr("Muse original", "Original Muse") : tr("Nadie", "Nobody"), Font::Bold, 15, kWhite.alpha(a), Align::Center, r.w - 14);
            if (on) canvas_.ellipse(r.x + r.w - 17, r.y + 17, 6, 6, kMint.alpha(a), kMint.alpha(a));
            // Whose it is: the account's, MuseNX2's own, or somebody else's that its owner brought.
            if (id != "none") {
                const bool account = id == "muse", brought = at >= 0 && cast_.packs[size_t(at)].fromUser && !account;
                const char* whose = account ? tr("Tu cuenta", "Your account") : brought ? tr("Importado", "Brought in") : "MuseNX2";
                const Rect tag{r.x + 8, r.y + 8, canvas_.textWidth(whose, Font::Bold, 11) + 14, 18};
                const Color c = account ? kViolet : brought ? Color{1, .80f, .42f, 1} : Color{.55f, .62f, .72f, 1};
                canvas_.round(tag, 9, c.alpha(.55f * a), c.alpha(.42f * a));
                canvas_.text(tag.cx(), tag.cy(), whose, Font::Bold, 11, kWhite.alpha(.95f * a), Align::Center);
            }
            taps_.push_back({r, kCast + i});
        }
        const int at = cast_.find(castOrder_[size_t(castAt_)]);
        const std::string about = at >= 0 ? tr(cast_.packs[size_t(at)].textEs.c_str(), cast_.packs[size_t(at)].textEn.c_str()) : castOrder_[size_t(castAt_)] == "muse" ? vault_.has() ? tr("De tu cuenta: ", "From your account: ") + avatarSync_.state() : tr("Se descarga de tu cuenta al emparejar", "It comes from your account when you pair") : "";
        canvas_.text(panel.x + 24, panel.y + 448, about, Font::Regular, 16, kMuted.alpha(a), Align::Left, 576);
        button({panel.x + 18, panel.y + 472, 236, 46}, onlyHere_ ? tr("Solo esta habitación", "This room only") : tr("Todas las habitaciones", "Every room"), kScope, false, a);
        button({panel.x + 264, panel.y + 472, 164, 46}, tr("Importar", "Bring in"), kImport, false, a);
        const bool account = castOrder_[size_t(castAt_)] == "muse" && vault_.has();  // the account's look is not taken out: it is asked for again
        button({panel.x + 438, panel.y + 472, 168, 46}, account ? tr("Actualizar", "Update") : tr("Exportar", "Take out"), account ? kRefresh : kExport, false, a);
        return drawHints({{"A", tr("Elegir", "Choose")}, {"X", tr("Dónde", "Where")}, {"Y", tr("Página", "Page")}, {"−", tr("Importar", "Bring in")}, {"B", tr("Habitaciones", "Rooms")}}, a);
    }
    if (castPage_ == 1) return drawStates(panel, a);
    if (castPage_ == 2) {
        const auto list = personalities();
        const int rows = 5, top = std::max(0, personaAt_ - rows + 1);
        for (int k = 0; k < rows && top + k < int(list.size()); k++) {
            const Personality& p = list[size_t(top + k)];
            const Rect r{panel.x + 18, panel.y + 64 + float(k) * 66, panel.w - 36, 60};
            const bool on = p.id == config_.personality;
            canvas_.round(r, 18, Color{1, 1, 1, (on ? .16f : .05f) * a}, Color{1, 1, 1, (on ? .11f : .04f) * a});
            if (top + k == personaAt_) focus(r, 18, a);
            canvas_.text(r.x + 22, r.y + 21, p.name, Font::Bold, 19, kWhite.alpha(a), Align::Left, 420);
            canvas_.text(r.x + 22, r.y + 43, p.about, Font::Regular, 15, kMuted.alpha(a), Align::Left, 500);
            if (on) canvas_.ellipse(r.x + r.w - 26, r.cy(), 7, 7, kMint.alpha(a), kMint.alpha(a));
            taps_.push_back({r, kPersona + top + k});
        }
        canvas_.text(panel.x + 24, panel.y + 412, tr("No depende del personaje. Muse la lee en la guía de este dispositivo.", "It does not depend on the character. Muse reads it in this device's guide."), Font::Regular, 15, kMuted.alpha(a), Align::Left, 580);
        canvas_.text(panel.x + 24, panel.y + 436, std::string(tr("Las tuyas: un .txt en ", "Your own: a .txt in ")) + platform::dataPath("personalities"), Font::Regular, 15, kMuted.alpha(a), Align::Left, 580);
        canvas_.text(panel.x + 24, panel.y + 460, tr("La voz es la que tengas elegida en la app Muse: el SDK no deja cambiarla aquí.", "The voice is the one chosen in the Muse app: the SDK does not let a device change it."), Font::Regular, 15, kMuted.alpha(a), Align::Left, 580);
        button({panel.x + 18, panel.y + 478, 290, 44}, tr("Decírselo también en el chat", "Tell Muse in the chat too"), kTell, false, a);
        return drawHints({{"A", tr("Elegir", "Choose")}, {"X", tr("Enviar al chat", "Send to the chat")}, {"Y", tr("Página", "Page")}, {"B", tr("Habitaciones", "Rooms")}}, a);
    }
    const Config::Room p = prefs(selected_);
    Config::Character own;
    if (auto k = config_.characters.find(characterOf(selected_)); k != config_.characters.end()) own = k->second;
    const struct { const char* name; std::string value; float at; } rows[] = {{tr("Tamaño", "Size"), format("%.0f %%", double(p.size) * 100), (p.size - .3f) / 2.2f}, {tr("Izquierda y derecha", "Left and right"), format("%+.0f", double(p.x) * 100), (p.x + .6f) / 1.2f}, {tr("Abajo y arriba", "Down and up"), format("%+.0f", double(-p.y) * 100), (.6f - p.y) / 1.2f}, {tr("Como al principio", "As it was"), "", -1}, {tr("Movimiento", "Movement"), format("%.0f %%", double(own.bounce) * 100), own.bounce / 2}, {tr("Sombra", "Shadow"), own.shadow.empty() ? tr("La suya", "Its own") : own.shadow == "shape" ? tr("Su silueta", "Its shape") : own.shadow == "oval" ? tr("Óvalo", "Oval") : tr("Ninguna", "None"), -2},
        {tr("Boca al hablar", "Mouth when it speaks"), !v || !v->speechless() ? tr("La suya", "Its own") : placing_ ? tr("Terminar", "Done") : v->lips().set() ? tr("Puesta", "Set") : tr("Colocar", "Put it"), -2},
        {tr("Ancho de la boca", "Width of the mouth"), v && v->lips().set() ? format("%.0f %%", double(v->lips().w) * 100) : "-", v && v->lips().set() ? v->lips().w / .7f : 0}};
    for (int i = 0; i < 8; i++) {
        const Rect r{panel.x + 18, panel.y + 62 + float(i) * 58, panel.w - 36, 53};
        canvas_.round(r, 20, Color{1, 1, 1, .06f * a}, Color{1, 1, 1, .05f * a});
        if (i == placeRow_) focus(r, 20, a);
        canvas_.text(r.x + 24, r.cy(), rows[i].name, Font::Bold, 19, kWhite.alpha(a));
        canvas_.text(r.x + r.w - 24, r.cy(), rows[i].value, Font::Bold, 19, kMuted.alpha(a), Align::Right);
        if (rows[i].at >= 0) {
            const Rect bar{r.x + 250, r.cy() - 4, 220, 8};
            canvas_.round(bar, 4, Color{1, 1, 1, .14f * a}, Color{1, 1, 1, .14f * a});
            canvas_.ellipse(bar.x + bar.w * clamp01(rows[i].at), r.cy(), 11, 11, kWhite.alpha(a), accent_.alpha(a));
            taps_.push_back({{r.x, r.y, 360, r.h}, kPlace + i * 2}), taps_.push_back({{r.x + 360, r.y, r.w - 360, r.h}, kPlace + i * 2 + 1});
        } else {
            taps_.push_back({r, i == 3 ? kPlace + 6 : kPlace + i * 2 + 1});
        }
    }
    drawHints({{"‹ ›", tr("Cambiar", "Change")}, {"A", tr("Restaurar", "Restore")}, {"Y", tr("Página", "Page")}, {"B", tr("Habitaciones", "Rooms")}}, a);
}
}  // namespace mnx::ui
