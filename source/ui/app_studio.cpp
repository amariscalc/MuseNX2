// MuseNX2 — SPDX-License-Identifier: MIT
// The studio: a character of three dimensions as its owner wants it. It turns with a finger, and each thing that is changed
// is seen at once. What is chosen is kept apart from the character's own files (avatar/dress.h).
#include <sys/stat.h>

#include <algorithm>
#include <cmath>

#include "core/zip.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr int kTabsOf = 5, kSeen = 8;
const struct { const char *id, *es, *en; } kNames[] = {
    {"idle", "En reposo", "At rest"}, {"listening", "Escucha", "Listens"}, {"thinking", "Piensa", "Thinks"}, {"speaking", "Habla", "Speaks"}, {"happy", "Contento", "Happy"}, {"wave", "Saluda", "Waves"}, {"surprised", "Sorpresa", "Surprise"}, {"sad", "Triste", "Sad"}, {"sleeping", "Duerme", "Sleeps"},
    {"walk", "Camina", "Walks"}, {"sit", "Se sienta", "Sits"}, {"lie", "Se tumba", "Lies down"}, {"work", "Trabaja", "Works"}, {"play", "Juega", "Plays"}, {"look", "Mira", "Looks round"}, {"stretch", "Se estira", "Stretches"},
    {"open", "Boca: a", "Mouth: ah"}, {"round", "Boca: o", "Mouth: oh"}, {"mouth-wide", "Boca: e, i", "Mouth: ee"}, {"smile", "Sonrisa", "Smile"}, {"mouth-sad", "Boca triste", "Sad mouth"}, {"blink", "Parpadeo", "Blink"}, {"wide", "Ojos abiertos", "Wide eyes"}};
const float kTints[][3] = {{1, 1, 1}, {1.5f, .55f, .45f}, {1.4f, 1.0f, .40f}, {.60f, 1.35f, .60f}, {.45f, 1.15f, 1.30f}, {.65f, .75f, 1.6f}, {1.25f, .60f, 1.35f}, {.35f, .35f, .40f}, {1.7f, 1.7f, 1.7f}};
int tintOf(float r, float g, float b) {
    for (int i = 0; i < 9; i++)
        if (kTints[i][0] == r && kTints[i][1] == g && kTints[i][2] == b) return i;
    return 0;
}
}  // namespace

std::string App::dressPath(const std::string& id) const {
    const int i = cast_.find(id);
    if (i >= 0 && cast_.packs[size_t(i)].fromUser) return cast_.packs[size_t(i)].path + "/dress.json";  // it goes with it when it is taken out
    return platform::dataPath("dress/" + id + ".json");
}
avatar::Dress App::dressOf(const std::string& id) const {
    avatar::Dress d;
    const int i = cast_.find(id);
    if (i >= 0 && !cast_.packs[size_t(i)].model.empty()) avatar::Dress::load(dressPath(id), d);
    return d;
}
namespace {
// What MuseNX2 asked of a character is called otherwise in the library.
std::string clipOfActor(const std::string& n) { return n == "work" ? "type" : n == "lie" ? "sleep" : n; }
}  // namespace
float App::dressSize(const std::string& id) {
    if (id != sizeOf_) sizeOf_ = id, size_ = dressOf(id).size;
    return size_;
}
int App::castPages() {
    const AvatarView* v = castView(characterOf(selected_));
    if (!v || !v->model()) return castPage_ = std::min(castPage_, 3), 4;
    return 6;
}

// The rows of the tab that shows. `id` is what studioChange() looks at.
std::vector<App::Choice> App::studioRows() {
    std::vector<Choice> rows;
    const std::string who = characterOf(selected_);
    AvatarView* v = castView(who);
    if (!v || !v->model() || !v->model()->ready()) return rows;
    const avatar::Dress d = dressOf(who);
    const model::Model& m = v->model()->model();
    auto called = [&](const std::string& id) {
        for (const auto& n : kNames)
            if (id == n.id) return std::string(tr(n.es, n.en));
        return id;
    };
    auto given = [&](const std::map<std::string, std::string>& all, const std::string& id, const std::string& found) {
        const auto i = all.find(id);
        return i == all.end() ? found.empty() ? tr("No tiene", "It has none") : found : i->second == "-" ? std::string(tr("Ninguno", "None")) : i->second;
    };
    switch (studioTab_) {
        case 0:
            rows.push_back({tr("Tamaño", "Size"), format("%.0f %%", double(d.size) * 100), "size"});
            rows.push_back({tr("Altura", "Height"), format("%+.0f %%", double(d.up) * 100), "up"});
            rows.push_back({tr("Giro", "Turn"), format("%.0f°", double(d.turn)), "turn"});
            rows.push_back({tr("Triángulos", "Triangles"), std::to_string(m.triangles), "", false});
            rows.push_back({tr("Huesos y clips", "Joints and clips"), std::to_string(m.skins.empty() ? 0 : m.skins[0].joints.size()) + " · " + std::to_string(m.clips.size()), "", false});
            rows.push_back({tr("Memoria", "Memory"), format("%.1f MB", double(v->bytes()) / 1048576), "", false});
            rows.push_back({tr("Como venía", "As it came"), "", "reset"});
            break;
        case 1:
            for (const std::string& n : avatar::clipNames()) {
                const int c = v->model()->clipOf(n);
                if (const model::Actor* actor = v->model()->actor()) rows.push_back({called(n), given(d.clips, n, actor->animator().find(clipOfActor(n)) >= 0 ? tr("El de la biblioteca", "The library's") : ""), clipOfActor(n)});
                else rows.push_back({called(n), given(d.clips, n, c >= 0 ? m.clips[size_t(c)].name : ""), n});
            }
            break;
        case 2:
            for (const std::string& n : avatar::shapeNames()) rows.push_back({n == "happy" ? tr("Ojos contentos", "Happy eyes") : n == "sad" ? tr("Ojos tristes", "Sad eyes") : called(n), given(d.shapes, n, v->model()->shapeOf(n)), n});
            for (const std::string& n : avatar::shapeNames()) {  // and how strong each one is
                const auto k = d.strength.find(n);
                rows.push_back({std::string(tr("Fuerza · ", "Strength · ")) + (n == "happy" ? tr("ojos contentos", "happy eyes") : n == "sad" ? tr("ojos tristes", "sad eyes") : called(n)), format("%.0f %%", double(k == d.strength.end() ? 1 : k->second) * 100), "strength:" + n});
            }
            break;
        case 3:
            for (const model::Material& k : m.materials) {
                if (k.name.empty() || std::any_of(rows.begin(), rows.end(), [&](const Choice& c) { return c.id == k.name; })) continue;
                const auto p = d.paints.find(k.name);
                const avatar::Dress::Paint q = p == d.paints.end() ? avatar::Dress::Paint() : p->second;
                const int t = tintOf(q.r, q.g, q.b);
                rows.push_back({k.name, q.hidden ? tr("Oculto", "Hidden") : t ? std::string(tr("Tono ", "Tone ")) + std::to_string(t) : tr("El suyo", "Its own"), k.name});
            }
            break;
        default: {
            for (const world::Kind& k : world::loadLibrary(platform::assetPath("wear"), platform::dataPath("wear"))) {
                if (k.id == "point") continue;
                const std::string id = k.mine ? k.es : k.id;
                const bool on = std::any_of(d.wear.begin(), d.wear.end(), [&](const avatar::Dress::Wear& w) { return w.what == id; });
                rows.push_back({tr(k.es.c_str(), k.en.c_str()), on ? tr("Puesto", "On") : "—", "wear:" + id});
            }
            if (!d.wear.empty()) {
                const avatar::Dress::Wear& w = d.wear[size_t(std::clamp(studioWear_, 0, int(d.wear.size()) - 1))];
                rows.insert(rows.begin(), {{tr("Prenda", "Which one"), w.what, "which"}, {tr("Más alta", "Higher"), format("%+.0f %%", double(w.at[1]) * 100), "wear-y"}, {tr("Adelante", "Forward"), format("%+.0f %%", double(w.at[2]) * 100), "wear-z"}, {tr("Al lado", "Aside"), format("%+.0f %%", double(w.at[0]) * 100), "wear-x"}, {tr("Talla", "Its size"), format("%.0f %%", double(w.size) * 100), "wear-size"}, {tr("Inclinada", "Tilted"), format("%.0f°", double(w.turn[1])), "wear-tilt"}, {tr("Color", "Colour"), std::to_string(tintOf(w.tint[0], w.tint[1], w.tint[2])), "wear-tint"}});
            }
        }
    }
    return rows;
}

void App::studioChange(int row, int step) {
    const auto rows = studioRows();
    if (row < 0 || row >= int(rows.size()) || !rows[size_t(row)].can) return;
    const std::string who = characterOf(selected_), id = rows[size_t(row)].id;
    AvatarView* v = castView(who);
    if (!v || !v->model()) return;
    avatar::Dress d = dressOf(who);
    const model::Model& m = v->model()->model();
    bool again = false;  // it has to be read again: its colours or its clothes
    auto cycle = [&](std::map<std::string, std::string>& all, const std::vector<std::string>& names) {  // its own, none, and each one that the file has
        std::vector<std::string> list{"", "-"};
        for (const std::string& n : names)
            if (n.rfind("wear", 0) && std::find(list.begin(), list.end(), n) == list.end()) list.push_back(n);
        const auto now = all.find(id);
        const int at = now == all.end() ? 0 : int(std::find(list.begin(), list.end(), now->second) - list.begin()), n = int(list.size());
        const std::string to = list[size_t(((at >= n ? 0 : at) + step + n) % n)];
        if (to.empty()) all.erase(id);
        else all[id] = to;
    };
    if (studioTab_ == 0) {
        if (id == "size") d.size = std::clamp(d.size + .05f * float(step), .3f, 3.f);
        if (id == "up") d.up = std::clamp(d.up + .01f * float(step), -.5f, .5f);
        if (id == "turn") d.turn = std::remainder(d.turn + 15.f * float(step), 360.f);
        if (id == "reset") d = {}, again = true;
    } else if (studioTab_ == 1) {
        std::vector<std::string> names;
        if (const model::Actor* actor = v->model()->actor())
            for (const auto& k : actor->animator().moves()) names.push_back(k.name);
        else
            for (const model::Clip& c : m.clips) names.push_back(c.name);
        cycle(d.clips, names);
        studioShows_ = id, studioAt_ = now_;
    } else if (studioTab_ == 2 && id.rfind("strength:", 0) == 0) {
        const std::string what = id.substr(9);
        const float k = std::clamp((d.strength.count(what) ? d.strength[what] : 1.f) + .1f * float(step), 0.f, 2.f);
        if (std::fabs(k - 1) < .01f) d.strength.erase(what);
        else d.strength[what] = k;
        studioShows_ = "face:" + what, studioAt_ = now_;
    } else if (studioTab_ == 2) {
        std::vector<std::string> names;
        for (const model::Expression& k : m.expressions) names.push_back(k.name);
        for (const model::Mesh& k : m.meshes) names.insert(names.end(), k.shapeNames.begin(), k.shapeNames.end());
        cycle(d.shapes, names);
        studioShows_ = "face:" + id, studioAt_ = now_;
    } else if (studioTab_ == 3) {
        avatar::Dress::Paint& p = d.paints[id];
        const int at = p.hidden ? 9 : tintOf(p.r, p.g, p.b), to = (at + step + 10) % 10;
        p.hidden = to == 9;
        p.r = kTints[to % 9][0], p.g = kTints[to % 9][1], p.b = kTints[to % 9][2];
        again = true;
    } else {
        again = true;
        if (id.rfind("wear:", 0) == 0) {
            const std::string what = id.substr(5);
            const auto on = std::find_if(d.wear.begin(), d.wear.end(), [&](const avatar::Dress::Wear& w) { return w.what == what; });
            if (on != d.wear.end()) d.wear.erase(on), studioWear_ = 0;
            else if (d.wear.size() >= avatar::kMostWear) return say(tr("No puede llevar más de seis cosas", "It cannot wear more than six things"));
            else {
                avatar::Dress::Wear w;
                w.what = what;
                for (const world::Kind& k : world::loadLibrary(platform::assetPath("wear"), ""))
                    if (k.id == what) std::copy(k.place, k.place + 3, w.at);
                d.wear.push_back(w), studioWear_ = int(d.wear.size()) - 1;
                studioRow_ += d.wear.size() == 1 ? 7 : 0;  // the rows of what is worn come before
            }
        } else if (!d.wear.empty()) {
            studioWear_ = std::clamp(studioWear_, 0, int(d.wear.size()) - 1);
            avatar::Dress::Wear& w = d.wear[size_t(studioWear_)];
            const float s = float(step);
            if (id == "which") return studioWear_ = (studioWear_ + step + int(d.wear.size())) % int(d.wear.size()), void();
            if (id == "wear-y") w.at[1] = std::clamp(w.at[1] + .01f * s, -1.f, 2.f);
            if (id == "wear-z") w.at[2] = std::clamp(w.at[2] + .01f * s, -1.f, 1.f);
            if (id == "wear-x") w.at[0] = std::clamp(w.at[0] + .01f * s, -1.f, 1.f);
            if (id == "wear-size") w.size = std::clamp(w.size + .05f * s, .2f, 4.f);
            if (id == "wear-tilt") w.turn[1] = std::remainder(w.turn[1] + 5 * s, 360.f);
            if (id == "wear-tint") {
                const float* t = kTints[(tintOf(w.tint[0], w.tint[1], w.tint[2]) + step + 9) % 9];
                std::copy(t, t + 3, w.tint);
            }
        }
    }
    ::mkdir(platform::dataPath("dress").c_str(), 0777);
    sizeOf_.clear();
    if (!d.save(dressPath(who))) return say(tr("No se ha podido guardar", "It could not be saved"));
    if (const auto i = castViews_.find(who); i != castViews_.end()) {
        if (!again) return void(castViews_.erase(i));
        studioOld_ = std::move(i->second.view), studioWho_ = who;
        castViews_.erase(i);
    }
}

void App::handleStudio(Button b) {
    const int side = b == Button::Right ? 1 : b == Button::Left ? -1 : 0, down = b == Button::Down ? 1 : b == Button::Up ? -1 : 0, n = int(studioRows().size());
    if (down && n) studioRow_ = (studioRow_ + down + n) % n;
    if (side) studioChange(studioRow_, side);
    if (b == Button::A) studioChange(studioRow_, 1);
    if (b == Button::X) actStudio(kStyleTab + (studioTab_ + 1) % kTabsOf);
}

bool App::actStudio(int id) {
    if (id >= kStyleTab && id < kStyleTab + kTabsOf) return studioTab_ = id - kStyleTab, studioRow_ = 0, true;
    if (id < kStyleRow || id >= kStyleRow + 90) return false;
    studioRow_ = (id - kStyleRow) / 3;
    if (const int side = (id - kStyleRow) % 3) studioChange(studioRow_, side == 1 ? -1 : 1);
    else if (studioTab_ == 1 || studioTab_ == 2) {
        const auto rows = studioRows();
        if (studioRow_ < int(rows.size())) studioShows_ = (studioTab_ == 2 ? "face:" : "") + rows[size_t(studioRow_)].id, studioAt_ = now_;
    } else if (studioTab_ >= 3 || studioRow_ == 6) studioChange(studioRow_, 1);
    return true;
}

void App::drawStudioStage(const Rect& stage, AvatarView& fresh, float a) {
    AvatarView* v = &fresh;
    if (studioOld_ && studioWho_ == characterOf(selected_) && !fresh.model()->ready() && fresh.model()->error().empty()) v = studioOld_.get();
    else studioOld_.reset();
    if (!touching_ && std::fabs(studioYaw_) > 6.2832f) studioYaw_ = std::remainder(studioYaw_, 6.2832f);
    AvatarView::Stance s;
    const bool shows = now_ - studioAt_ < 4.5;
    if (shows && studioShows_.rfind("face:", 0)) {
        for (const char* w : {"walk", "sit", "lie", "work", "play"})
            if (studioShows_ == w) s.doing = w;
        if (s.doing.empty() && now_ - studioAt_ < .1) v->react(studioShows_, 4);
    }
    if (shows && studioShows_ == "face:blink") v->react("happy", .3);
    s.steps = float(std::fmod(now_, 3600.)) * .6f, s.yaw = -studioYaw_, s.pitch = studioPitch_ == 0 ? .001f : studioPitch_, s.inside = true;
    v->setStance(s), v->setLight(kWhite, 0);
    if (v != &fresh) v->setState(avatar_.state(), avatar_.look(), false), v->update(renderer_);
    canvas_.glow(stage.cx(), stage.y + 260, 270, 250, Color{v->pack().r, v->pack().g, v->pack().b, .20f * a});
    const float floor = stage.y + 430;
    for (int k = 3; k > 0; k--) canvas_.ellipse(stage.cx(), floor, 62.f * float(k) * studioZoom_, 62.f * float(k) * studioZoom_ * std::max(.06f, std::sin(std::fabs(studioPitch_) + .16f)), Color{1, 1, 1, .035f * a}, Color{1, 1, 1, .012f * a});
    const SDL_Rect clip{int((stage.x + 6) * canvas_.scale()), int((stage.y + 6) * canvas_.scale()), int((stage.w - 12) * canvas_.scale()), int((stage.h - 12) * canvas_.scale())};
    SDL_RenderFlush(renderer_), SDL_RenderSetClipRect(renderer_, &clip);
    v->draw(canvas_, stage.cx(), floor + (studioZoom_ - 1) * 130, 330 * studioZoom_ / v->pack().scale, a);
    SDL_RenderFlush(renderer_), SDL_RenderSetClipRect(renderer_, nullptr);
    canvas_.text(stage.cx(), stage.y + 474, tr(v->pack().nameEs.c_str(), v->pack().nameEn.c_str()), Font::Bold, 23, kWhite.alpha(a), Align::Center, 500);
    canvas_.text(stage.cx(), stage.y + 504, !fresh.error().empty() ? fresh.error() : tr("Gíralo con un dedo o el stick derecho; dos dedos acercan", "Turn it with a finger or the right stick; two bring it near"), Font::Regular, 14.5f, kMuted.alpha(a), Align::Center, 520);
}

void App::drawStudio(const Rect& panel, float a) {
    const char* const tabs[] = {tr("Medidas", "Measures"), tr("Gestos", "Movements"), tr("Cara", "Face"), tr("Colores", "Colours"), tr("Ropa", "Clothes")};
    for (int i = 0; i < kTabsOf; i++) {
        const Rect r{panel.x + 18 + float(i) * 118, panel.y + 60, 112, 38};
        if (i == studioTab_) canvas_.round(r, 19, mix(accent_, kWhite, .2f).alpha(a), accent_.alpha(a));
        else canvas_.round(r, 19, Color{1, 1, 1, .08f * a}, Color{1, 1, 1, .05f * a});
        canvas_.text(r.cx(), r.cy(), tabs[i], Font::Bold, 15.5f, (i == studioTab_ ? Color{.03f, .07f, .12f, 1} : kWhite).alpha(a), Align::Center);
        taps_.push_back({r, kStyleTab + i});
    }
    const auto rows = studioRows();
    if (rows.empty()) return canvas_.text(panel.cx(), panel.cy(), tr("Leyendo el modelo…", "Reading the model…"), Font::Regular, 18, kMuted.alpha(a), Align::Center);
    studioRow_ = std::clamp(studioRow_, 0, int(rows.size()) - 1);
    const int top = std::clamp(studioRow_ - kSeen + 2, 0, std::max(0, int(rows.size()) - kSeen));
    for (int k = 0; k < std::min(kSeen, int(rows.size())); k++) {
        const int i = top + k;
        const Choice& c = rows[size_t(i)];
        const Rect r{panel.x + 18, panel.y + 110 + float(k) * 52, panel.w - 36, 46};
        canvas_.round(r, 16, Color{1, 1, 1, .08f * a}, Color{1, 1, 1, .05f * a});
        if (i == studioRow_) focus(r, 16, a);
        canvas_.text(r.x + 20, r.cy(), c.name, Font::Bold, 16.5f, kWhite.alpha(a), Align::Left, 230);
        canvas_.text(r.x + r.w - (c.can ? 168 : 20), r.cy(), c.value, Font::Regular, 15.5f, kMuted.alpha(a), c.can ? Align::Center : Align::Right, 226);
        taps_.push_back({r, kStyleRow + i * 3});
        if (!c.can || c.id == "reset") continue;
        for (const int s : {-1, 1}) {
            const float x = s < 0 ? r.x + r.w - 304 : r.x + r.w - 26;
            canvas_.stroke({{x - 3.5f * float(s), r.cy() - 7}, {x + 3.5f * float(s), r.cy()}, {x - 3.5f * float(s), r.cy() + 7}}, 2.6f, accent_.alpha(a), accent_.alpha(a));
            taps_.push_back({{x - 26, r.y, 52, r.h}, kStyleRow + i * 3 + (s < 0 ? 1 : 2)});
        }
    }
    drawHints({{"‹ ›", tr("Cambiar", "Change")}, {"X", tr("Apartado", "Part")}, {"Y", tr("Página", "Page")}, {"B", tr("Habitaciones", "Rooms")}}, a);
}
}  // namespace mnx::ui
