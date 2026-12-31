// MuseNX2 — SPDX-License-Identifier: MIT
// Aurora Animation Studio: the skeleton of a character as it moves, any movement at any moment, two of them mixed, which node
// is each bone, and what is wrong with it. What is seen here is what the engine does: nothing is recorded.
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>

#include "core/zip.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
constexpr int kMarks = 64;
__attribute__((format(printf, 1, 2))) std::string told(const char* f, ...) {
    char t[200];
    va_list all;
    va_start(all, f), std::vsnprintf(t, sizeof t, f, all), va_end(all);
    return t;
}
const float kSpeeds[] = {.1f, .25f, .5f, 1, 1.5f, 2};
const Color kLeft{1, .66f, .33f, 1}, kRight{.36f, .80f, 1, 1}, kMiddle{.94f, .95f, 1, 1};
const int kMain[] = {model::kHips, model::kSpine, model::kChest, model::kUpperChest, model::kNeck, model::kHead, model::kShoulder, model::kUpperArm, model::kLowerArm, model::kHand, model::kUpperLeg, model::kLowerLeg, model::kFoot, model::kToes};
}  // namespace

ModelView* App::motionBody() {
    AvatarView* v = castView(characterOf(selected_));
    ModelView* m = v ? v->model() : nullptr;
    return m && m->ready() ? m : nullptr;
}

std::string App::motionName() {
    ModelView* m = motionBody();
    return m && m->actor() && motionA_ < int(m->actor()->animator().moves().size()) ? m->actor()->animator().moves()[size_t(motionA_)].name : "";
}

// Each picture, before the characters move: this page says what plays.
void App::updateMotion(float dt) {
    const bool here = screen_ == Screen::Avatar && castPage_ == 5 && !full_;
    for (auto& [id, c] : castViews_)
        if (c.view && c.view->model() && c.view->model()->actor() && (!here || id != characterOf(selected_))) c.view->model()->actor()->unshow();
    ModelView* m = here ? motionBody() : nullptr;
    model::Actor* actor = m ? m->actor() : nullptr;
    if (!actor) return;
    const auto& moves = actor->animator().moves();
    const int n = int(moves.size());
    if (motionWho_ != characterOf(selected_) || motionA_ >= n || motionB_ >= n) motionWho_ = characterOf(selected_), motionA_ = std::max(0, actor->animator().find("walk")), motionB_ = std::max(0, actor->animator().find("run")), motionAt_ = 0, motionMarks_.clear();
    const model::Animator::Move& a = moves[size_t(motionA_)];
    model::Actor::Show s;
    if (motionMarks_.empty()) {  // when each foot is on the floor, all along it: worked out once
        model::Pose p(m->model());
        for (int i = 0; i < kMarks; i++) {
            s.first = motionA_, s.at = double(a.seconds) * i / kMarks;
            actor->show(s), actor->update(0, {}, p);
            uint8_t on = 0;
            for (size_t k = 0; k < actor->contacts().size() && k < 2; k++) on = uint8_t(on | (actor->contacts()[k].weight > .5f ? 1 << k : 0));
            motionMarks_.push_back(on);
        }
    }
    if (motionPlays_) motionAt_ += double(dt) * double(kSpeeds[motionSpeed_]);
    if (motionAt_ >= double(a.seconds)) motionAt_ = std::fmod(motionAt_, double(a.seconds));  // here all of them begin again
    s.first = motionA_, s.second = motionB_, s.mix = motionMix_, s.at = motionAt_, s.fixes = motionFixes_;
    actor->show(s);
}

std::vector<App::Choice> App::motionRows() {
    std::vector<Choice> rows;
    ModelView* m = motionBody();
    if (!m) return rows;
    const model::Actor* actor = m->actor();
    const model::Model& model = m->model();
    if (motionTab_ == 0) {
        if (!actor) return rows;
        const auto& moves = actor->animator().moves();
        auto called = [&](int i) { return i < int(moves.size()) ? moves[size_t(i)].name + (moves[size_t(i)].from.empty() ? "" : moves[size_t(i)].from == "model" ? tr("  · suyo", "  · its own") : tr("  · tuyo", "  · yours")) : ""; };
        rows.push_back({tr("Movimiento", "Movement"), called(motionA_), "a"});
        rows.push_back({tr("Mezclar con", "Mix with"), called(motionB_), "b"});
        rows.push_back({tr("Cuánto", "How much"), told("%.0f %%", double(motionMix_) * 100), "mix"});
        rows.push_back({tr("Velocidad", "Speed"), told("%g×", double(kSpeeds[motionSpeed_])), "speed"});
        rows.push_back({tr("Respiración encima", "Breath over it"), motionFixes_ ? tr("Sí", "Yes") : "No", "fixes"});
        rows.push_back({tr("Ver", "Show"), motionShows_ == 0 ? tr("Huesos y contactos", "Bones and contacts") : motionShows_ == 1 ? tr("Solo huesos", "Bones only") : tr("Solo el personaje", "The character only"), "shows"});
        return rows;
    }
    const model::Humanoid h = actor ? actor->human() : model::humanoidOf(model, dressOf(characterOf(selected_)).bones);
    if (motionTab_ == 1) {
        for (int b : kMain)
            for (int side = 0; side < (b >= model::kShoulder ? 2 : 1); side++) {
                const int k = model::sided(b, side), node = h.node[size_t(k)];
                rows.push_back({model::boneName(k), node < 0 ? "—" : model.nodes[size_t(node)].name, model::boneName(k)});
            }
        return rows;
    }
    // What there is to know of it.
    size_t none = 0, many = 0, all = 0;
    for (const auto& mesh : model.meshes)
        for (const auto& p : mesh.parts) {
            all += p.vertices.size();
            if (p.joints.empty()) none += p.vertices.size();
            else
                for (size_t i = 0; i + 3 < p.weights.size(); i += 4) many += (p.weights[i] > .02f) + (p.weights[i + 1] > .02f) + (p.weights[i + 2] > .02f) + (p.weights[i + 3] > .02f) > 1;
        }
    const size_t joints = model.skins.empty() ? 0 : model.skins[0].joints.size();
    rows.push_back({tr("Esqueleto", "Skeleton"), h.missing == "skeleton" ? tr("No tiene: solo se desplaza entero", "None: it can only be moved whole") : !h.missing.empty() ? std::string(tr("Le falta: ", "It lacks: ")) + h.missing : told(tr("%d huesos humanos (%s)", "%d human bones (%s)"), h.found, h.from.c_str()), "", false});
    rows.push_back({tr("Articulaciones", "Joints"), std::to_string(joints) + " · " + std::to_string(model.nodes.size()) + tr(" nodos", " nodes"), "", false});
    rows.push_back({tr("Piel", "Skin"), told(tr("%.0f %% entre varios huesos · %.0f %% sin hueso", "%.0f %% between bones · %.0f %% with none"), all ? double(many) * 100 / double(all) : 0, all ? double(none) * 100 / double(all) : 0), "", false});
    rows.push_back({tr("Movimientos", "Movements"), actor ? std::to_string(actor->animator().moves().size()) + told(" · %.0f KB", double(actor->animator().bytes()) / 1024.) : "0", "", false});
    rows.push_back({tr("Coste del movimiento", "Cost of moving it"), told("%.2f ms", m->moveMs()) + (actor ? told(tr(" · %d a la vez", " · %d at once"), actor->animator().playing()) : ""), "", false});
    rows.push_back({tr("Coste de dibujarlo", "Cost of drawing it"), told("%.2f ms · ", m->ms()) + m->stage(), "", false});
    rows.push_back({tr("Imágenes por segundo", "Pictures a second"), told("%.0f", double(fps_)), "", false});
    const auto motions = ModelView::motions();
    rows.push_back({tr("Animaciones tuyas", "Movements of yours"), told(tr("%d archivos", "%d files"), int(std::max<size_t>(1, motions->all.size()) - 1)) + (motions->refused.empty() ? "" : " · " + motions->refused.back()), "", false});
    return rows;
}

void App::motionChange(int row, int step) {
    const auto rows = motionRows();
    if (row < 0 || row >= int(rows.size()) || !rows[size_t(row)].can) return;
    ModelView* m = motionBody();
    if (!m) return;
    const std::string& id = rows[size_t(row)].id;
    if (motionTab_ == 0) {
        const int n = int(m->actor()->animator().moves().size());
        if (id == "a") motionA_ = (motionA_ + step + n) % n, motionAt_ = 0, motionMarks_.clear();
        if (id == "b") motionB_ = (motionB_ + step + n) % n;
        if (id == "mix") motionMix_ = std::clamp(motionMix_ + .1f * float(step), 0.f, 1.f);
        if (id == "speed") motionSpeed_ = std::clamp(motionSpeed_ + step, 0, int(std::size(kSpeeds)) - 1);
        if (id == "fixes") motionFixes_ = !motionFixes_;
        if (id == "shows") motionShows_ = (motionShows_ + step + 3) % 3;
    } else if (motionTab_ == 1) {  // its owner says which node it is: what the file says, none, or any other
        const std::string who = characterOf(selected_);
        avatar::Dress d = dressOf(who);
        const model::Model& model = m->model();
        std::vector<std::string> all{"", "-"};
        for (const model::Node& k : model.nodes)
            if (k.mesh < 0 && !k.name.empty() && k.name.rfind("wear", 0) != 0) all.push_back(k.name);
        const std::string now = d.bones.count(id) ? d.bones[id] : "";
        size_t at = size_t(std::find(all.begin(), all.end(), now) - all.begin());
        if (now.empty() && rows[size_t(row)].value != "—") at = size_t(std::find(all.begin(), all.end(), rows[size_t(row)].value) - all.begin());
        const std::string to = all[(at + all.size() + size_t(step + int(all.size()))) % all.size()];
        if (to.empty()) d.bones.erase(id);
        else d.bones[id] = to;
        ::mkdir(platform::dataPath("dress").c_str(), 0777);
        if (!d.save(dressPath(who))) return say(tr("No se ha podido guardar", "It could not be saved"));
        castViews_.erase(who), motionWho_.clear();
    }
}

void App::handleMotion(Button b) {
    const int side = b == Button::Right ? 1 : b == Button::Left ? -1 : 0, down = b == Button::Down ? 1 : b == Button::Up ? -1 : 0, n = int(motionRows().size());
    if (down && n) motionRow_ = (motionRow_ + down + n) % n;
    if (side) motionChange(motionRow_, side);
    if (b == Button::A) motionPlays_ = !motionPlays_;
    if (b == Button::X) motionTab_ = (motionTab_ + 1) % 3, motionRow_ = 0;
}

bool App::actMotion(int id) {
    if (id >= kMotionTab && id < kMotionTab + 3) return motionTab_ = id - kMotionTab, motionRow_ = 0, true;
    if (id == kMotionPlay) return motionPlays_ = !motionPlays_, true;
    if (id == kMotionLine) {
        if (ModelView* m = motionBody(); m && m->actor()) motionPlays_ = false, motionAt_ = double(std::clamp((touchX_ - motionLine_.x) / motionLine_.w, 0.f, .999f)) * double(m->actor()->animator().moves()[size_t(motionA_)].seconds);
        return true;
    }
    if (id < kMotionRow || id >= kMotionRow + 200) return false;
    motionRow_ = (id - kMotionRow) / 3;
    const int side = (id - kMotionRow) % 3;
    return motionChange(motionRow_, side == 1 ? -1 : 1), true;
}

// Its bones over it, where each joint is at this moment.
void App::drawBones(const ModelView& m, float a, bool contacts) {
    const model::Actor* actor = m.actor();
    if (!actor) return;
    const model::Humanoid& h = actor->human();
    float x[model::kBones], y[model::kBones];
    bool there[model::kBones] = {};
    for (int b = 0; b < model::kBones; b++) there[b] = h.has(b) && m.project(model::place(*m.pose(), h, b), x[b], y[b]);
    for (int b = 1; b < model::kBones; b++) {
        int up = model::boneParent(b);
        while (up >= 0 && !h.has(up)) up = model::boneParent(up);
        if (!there[b] || up < 0 || !there[up]) continue;
        const bool finger = b >= model::kFingers && (b < model::right(model::kShoulder) || b >= model::right(model::kFingers));
        const Color c = b < model::kShoulder ? kMiddle : b < model::right(model::kShoulder) ? kLeft : kRight;
        const float w = finger ? 1.4f : 4.2f;
        canvas_.stroke({{x[up], y[up]}, {x[b], y[b]}}, w + 2.6f, Color{0, 0, 0, .55f * a}, Color{0, 0, 0, .55f * a});
        canvas_.stroke({{x[up], y[up]}, {x[b], y[b]}}, w, c.alpha(a), c.alpha(a));
    }
    for (int b = 0; b < model::kBones; b++) {
        if (!there[b] || (b >= model::kFingers && b < model::right(model::kShoulder)) || b >= model::right(model::kFingers)) continue;
        canvas_.ellipse(x[b], y[b], 6.4f, 6.4f, Color{0, 0, 0, .6f * a}, Color{0, 0, 0, .6f * a}), canvas_.ellipse(x[b], y[b], 4.6f, 4.6f, kWhite.alpha(a), kWhite.alpha(a));
    }
    if (contacts)
        for (const auto& c : actor->contacts()) {
            float u, v;
            if (!m.project(c.at, u, v)) continue;
            const Color k = c.weight > .5f ? Color{.30f, .95f, .55f, 1} : Color{1, .45f, .45f, 1};
            canvas_.outline({u - 11, v - 11, 22, 22}, 11, 2.6f, k.alpha(a * (c.weight > .5f ? 1 : .55f)));
        }
}

void App::drawMotionStage(const Rect& stage, AvatarView& v, float a) {
    ModelView* m = v.model();
    AvatarView::Stance s;
    s.yaw = -studioYaw_, s.pitch = studioPitch_ == 0 ? .001f : studioPitch_, s.inside = true;
    v.setStance(s), v.setLight(kWhite, 0);
    const float floor = stage.y + 430;
    canvas_.glow(stage.cx(), stage.y + 260, 270, 250, Color{v.pack().r, v.pack().g, v.pack().b, .16f * a});
    // The floor in squares: a foot that slides is seen at once.
    for (int k = 3; k > 0; k--) canvas_.ellipse(stage.cx(), floor, 62.f * float(k) * studioZoom_, 62.f * float(k) * studioZoom_ * std::max(.06f, std::sin(std::fabs(studioPitch_) + .16f)), Color{1, 1, 1, .035f * a}, Color{1, 1, 1, .012f * a});
    const SDL_Rect clip{int((stage.x + 6) * canvas_.scale()), int((stage.y + 6) * canvas_.scale()), int((stage.w - 12) * canvas_.scale()), int((stage.h - 12) * canvas_.scale())};
    SDL_RenderFlush(renderer_), SDL_RenderSetClipRect(renderer_, &clip);
    const bool bones = m->actor() && motionShows_ < 2;
    if (!bones || motionShows_ == 0) v.draw(canvas_, stage.cx(), floor + (studioZoom_ - 1) * 130, 330 * studioZoom_ / v.pack().scale, a * (bones ? .42f : 1));
    else v.draw(canvas_, stage.cx(), floor + (studioZoom_ - 1) * 130, 330 * studioZoom_ / v.pack().scale, a * .02f);
    if (bones) drawBones(*m, a, motionShows_ == 0);
    SDL_RenderFlush(renderer_), SDL_RenderSetClipRect(renderer_, nullptr);
    canvas_.text(stage.cx(), stage.y + 474, tr(v.pack().nameEs.c_str(), v.pack().nameEn.c_str()), Font::Bold, 23, kWhite.alpha(a), Align::Center, 500);
    std::string under = tr("Naranja, su izquierda. Azul, su derecha. Verde, un pie que pisa", "Orange, its left. Blue, its right. Green, a foot on the floor");
    if (m->ready() && !m->actor()) under = m->why().find("skeleton") != std::string::npos ? tr("Este modelo no tiene esqueleto: no puede andar ni sentarse, solo moverse entero", "This model has no skeleton: it cannot walk nor sit, only be moved whole") : std::string(tr("Su esqueleto no se entiende: ", "Its skeleton is not understood: ")) + m->why();
    canvas_.text(stage.cx(), stage.y + 504, under, Font::Regular, 14.5f, kMuted.alpha(a), Align::Center, 520);
}

void App::drawMotion(const Rect& panel, float a) {
    const char* const tabs[] = {tr("Movimiento", "Movement"), tr("Huesos", "Bones"), tr("Diagnóstico", "Diagnosis")};
    for (int i = 0; i < 3; i++) {
        const Rect r{panel.x + 18 + float(i) * 150, panel.y + 60, 142, 38};
        if (i == motionTab_) canvas_.round(r, 19, mix(accent_, kWhite, .2f).alpha(a), accent_.alpha(a));
        else canvas_.round(r, 19, Color{1, 1, 1, .08f * a}, Color{1, 1, 1, .05f * a});
        canvas_.text(r.cx(), r.cy(), tabs[i], Font::Bold, 15.5f, (i == motionTab_ ? Color{.03f, .07f, .12f, 1} : kWhite).alpha(a), Align::Center);
        taps_.push_back({r, kMotionTab + i});
    }
    ModelView* m = motionBody();
    if (!m) return canvas_.text(panel.cx(), panel.cy(), tr("Leyendo el modelo…", "Reading the model…"), Font::Regular, 18, kMuted.alpha(a), Align::Center);
    const auto rows = motionRows();
    float y = panel.y + 110;
    if (motionTab_ == 0 && m->actor() && !motionMarks_.empty()) {
        // The line of time: where it is, and under it when each foot is on the floor.
        const auto& move = m->actor()->animator().moves()[size_t(motionA_)];
        const Rect box{panel.x + 18, y, panel.w - 36, 92}, play{box.x + 14, box.y + 20, 52, 52};
        canvas_.round(box, 18, Color{1, 1, 1, .08f * a}, Color{1, 1, 1, .05f * a});
        canvas_.ellipse(play.cx(), play.cy(), 26, 26, accent_.alpha(a), accent_.alpha(a));
        const Color ink{.03f, .07f, .12f, a};
        if (motionPlays_) canvas_.round({play.cx() - 9, play.cy() - 10, 6, 20}, 2, ink, ink), canvas_.round({play.cx() + 3, play.cy() - 10, 6, 20}, 2, ink, ink);
        else for (int k = 0; k < 20; k++) canvas_.fill({play.cx() - 6 + float(k) * .9f, play.cy() - 11 + float(k) * .55f, 1, 22 - float(k) * 1.1f}, ink, ink);
        taps_.push_back({play, kMotionPlay});
        motionLine_ = {box.x + 86, box.y + 34, box.w - 110, 12};
        const float at = float(motionAt_ / double(std::max(.01f, move.seconds)));
        canvas_.text(motionLine_.x, box.y + 18, told("%.2f / %.2f s", motionAt_, double(move.seconds)), Font::Bold, 14, kWhite.alpha(a), Align::Left);
        canvas_.text(motionLine_.x + motionLine_.w, box.y + 18, move.stride > 0 ? told(tr("%.2f piernas por ciclo", "%.2f legs each turn"), double(move.stride)) : move.loop ? tr("se repite", "it repeats") : tr("una vez", "once"), Font::Regular, 13.5f, kMuted.alpha(a), Align::Right);
        canvas_.round(motionLine_, 6, Color{1, 1, 1, .16f * a}, Color{1, 1, 1, .16f * a});
        canvas_.round({motionLine_.x, motionLine_.y, std::max(12.f, motionLine_.w * at), 12}, 6, accent_.alpha(a), accent_.alpha(a));
        canvas_.ellipse(motionLine_.x + motionLine_.w * at, motionLine_.cy(), 10, 10, kWhite.alpha(a), kWhite.alpha(a));
        for (int foot = 0; foot < 2; foot++)
            for (int k = 0; k < int(motionMarks_.size()); k++)
                if (motionMarks_[size_t(k)] & (1 << foot)) canvas_.fill({motionLine_.x + motionLine_.w * float(k) / float(motionMarks_.size()), motionLine_.y + 22 + float(foot) * 10, motionLine_.w / float(motionMarks_.size()) + .6f, 6}, (foot ? kRight : kLeft).alpha(a), (foot ? kRight : kLeft).alpha(a));
        taps_.push_back({{motionLine_.x - 10, motionLine_.y - 14, motionLine_.w + 20, 52}, kMotionLine});
        y += 102;
    } else if (motionTab_ == 0) canvas_.text(panel.cx(), y + 60, tr("Sin esqueleto no hay animación articulada", "With no skeleton there is no movement of joints"), Font::Bold, 18, kWhite.alpha(a), Align::Center, panel.w - 60);
    motionRow_ = std::clamp(motionRow_, 0, std::max(0, int(rows.size()) - 1));
    const int seen = std::min(int((panel.y + panel.h - 12 - y) / 52), int(rows.size())), top = std::clamp(motionRow_ - seen + 2, 0, std::max(0, int(rows.size()) - seen));
    for (int k = 0; k < seen; k++) {
        const int i = top + k;
        const Choice& c = rows[size_t(i)];
        const Rect r{panel.x + 18, y + float(k) * 52, panel.w - 36, 46};
        canvas_.round(r, 16, Color{1, 1, 1, .08f * a}, Color{1, 1, 1, .05f * a});
        if (i == motionRow_) focus(r, 16, a);
        canvas_.text(r.x + 20, r.cy(), c.name, Font::Bold, 16, kWhite.alpha(a), Align::Left, 210);
        canvas_.text(r.x + r.w - (c.can ? 168 : 20), r.cy(), c.value, Font::Regular, 15, kMuted.alpha(a), c.can ? Align::Center : Align::Right, c.can ? 226 : 350);
        if (!c.can) continue;
        taps_.push_back({r, kMotionRow + i * 3});
        for (const int s : {-1, 1}) {
            const float x = s < 0 ? r.x + r.w - 304 : r.x + r.w - 26;
            canvas_.stroke({{x - 3.5f * float(s), r.cy() - 7}, {x + 3.5f * float(s), r.cy()}, {x - 3.5f * float(s), r.cy() + 7}}, 2.6f, accent_.alpha(a), accent_.alpha(a));
            taps_.push_back({{x - 26, r.y, 52, r.h}, kMotionRow + i * 3 + (s < 0 ? 1 : 2)});
        }
    }
    drawHints({{"A", motionPlays_ ? tr("Parar", "Stop") : tr("Reproducir", "Play")}, {"‹ ›", tr("Cambiar", "Change")}, {"X", tr("Apartado", "Part")}, {"Y", tr("Página", "Page")}, {"B", tr("Habitaciones", "Rooms")}}, a);
}
}  // namespace mnx::ui
