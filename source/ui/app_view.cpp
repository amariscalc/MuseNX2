// MuseNX2 — SPDX-License-Identifier: MIT
// What all the screens share: how fast the pictures go and at how many pixels, the figures over them, the light that
// marks where one is, and the weather.
#include <algorithm>
#include <cmath>
#include <ctime>

#include "core/log.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
// ---- The pace ------------------------------------------------------------------------------------------------------

float App::quality() const {
    if (config_.pace == Config::Pace::Quality) return 1;
    return config_.pace == Config::Pace::Saver ? .72f : pace_.scale();
}
float App::effects() const { return config_.pace == Config::Pace::Quality ? 1 : config_.pace == Config::Pace::Saver ? .4f : pace_.scale() > .9f ? 1 : .6f; }

double App::rest() const {
    if (touching_) return 0;
    if (config_.pace == Config::Pace::Saver) return 1. / 30;
    return config_.sleepFps && !talking_ && !demo_ && (suspended_ || asleep_) ? 1. / config_.sleepFps : 0;
}

void App::drawStats() {
    const Pace::Figures f = pace_.figures();
    char line[8][140];
    std::snprintf(line[0], sizeof line[0], tr("%.0f fps   %.1f ms   1 %% peor: %.0f", "%.0f fps   %.1f ms   1 %% low: %.0f"), f.fps, f.fps > 0 ? 1000 / f.fps : 0, f.low);
    if (config_.monitor == 1 || !full_) {
        const float w = canvas_.textWidth(line[0], Font::Bold, 14) + 28;
        const Rect r{full_ ? 30.f : 1240 - w, full_ ? 88.f : 640.f, w, 28};
        canvas_.round(r, 14, kPanel, kPanel);
        return canvas_.text(r.cx(), r.cy(), line[0], Font::Bold, 14, f.fps > 57 ? kMint : f.fps > 40 ? kWhite : Color{1, .72f, .42f, 1}, Align::Center);
    }
    const Canvas::Counts& c = canvas_.counts();
    int n = 1;
    auto add = [&](const char* format, auto... v) { std::snprintf(line[n], sizeof line[n], format, v...), n++; };
    add(tr("Pensar %.1f ms   dibujar %.1f ms   peor %.0f ms", "Think %.1f ms   draw %.1f ms   worst %.0f ms"), double(updateMs_), double(drawMs_), f.worst);
    add(tr("Habitación al %.0f %%   %d dibujos   %d triángulos   %.1f MB a la GPU", "Room at %.0f %%   %d draws   %d triangles   %.1f MB to the GPU"), double(quality()) * 100, c.draws, c.triangles, double(c.uploaded) / 1048576);
    if (const media::Player* p = views_[size_t(fullRoom_)]->player()) {
        const auto s = p->stats();
        const auto i = p->info();
        add("%s   %dx%d @ %.0f", i.decoder, i.width, i.height, i.fps);
        add(tr("Decodificar %.1f ms (peor %.0f)   cola %d   saltadas %llu", "Decode %.1f ms (worst %.0f)   queue %d   dropped %llu"), s.decodeMs, s.worstMs, int(s.queued), (unsigned long long)s.dropped);
    }
    uint64_t used = 0, total = 0;
    size_t kept = 0;
    for (const auto& v : views_) kept += v->bytes();
    for (const auto& [id, v] : castViews_) kept += v.view->bytes();
    const bool knows = platform::memory(used, total);
    add(tr("Memoria %.0f MB   imágenes %.0f MB", "Memory %.0f MB   pictures %.0f MB"), knows ? double(used) / 1048576 : 0, double(kept) / 1048576);
    add(tr("Altavoz %.0f ms   micrófono %.0f ms   Muse %s", "Speaker %.0f ms   microphone %.0f ms   Muse %s"), output_.latency() * 1000, microphone_.blockSeconds() * 1000, voice_.info().replyMs > 0 ? format("%.0f ms", voice_.info().replyMs).c_str() : "-");
    const Rect r{30, 88, 470, 26 + float(n) * 22 + 58};
    canvas_.round(r, 18, kPanel, kPanel);
    for (int k = 0; k < n; k++) canvas_.text(r.x + 20, r.y + 22 + float(k) * 22, line[k], k ? Font::Regular : Font::Bold, 15, k ? kMuted : kWhite, Align::Left, r.w - 36);
    // The last two seconds: each bar is a picture, and the line is where 60 a second would be.
    const Rect g{r.x + 20, r.y + r.h - 56, r.w - 40, 42};
    for (int k = 0; k < 120; k++) {
        const float ms = pace_.back(size_t(119 - k)), h = std::min(1.f, ms / 50) * g.h, w = g.w / 120;
        const Color tone = ms < 18 ? kMint : ms < 34 ? Color{1, .80f, .42f, 1} : Color{1, .47f, .50f, 1};
        if (h > .5f) canvas_.fill({g.x + float(k) * w, g.y + g.h - h, w * .7f, h}, tone.alpha(.9f), tone.alpha(.5f));
    }
    canvas_.fill({g.x, g.y + g.h * (1 - 16.7f / 50), g.w, 1}, kWhite.alpha(.45f), kWhite.alpha(.45f));
}

// ---- Where one is --------------------------------------------------------------------------------------------------

// The mark of what is chosen glides from one place to the next, in the same way in every screen.
void App::focus(const Rect& r, float radius, float alpha) {
    const bool jump = now_ - focusAt_ > .1 || focusScreen_ != int(screen_) * 8 + (editing_ ? 4 : 0) + (screen_ == Screen::Avatar ? castPage_ : 0) % 4;
    const float v = jump ? 1 : 1 - std::exp(-float(now_ - focusAt_) * 26);
    focus_ = ui::mix(focus_, r, v);
    focusScreen_ = int(screen_) * 8 + (editing_ ? 4 : 0) + (screen_ == Screen::Avatar ? castPage_ : 0) % 4;
    focusAt_ = now_;
    const float beat = .85f + .15f * float(std::sin(now_ * 3.4));
    canvas_.glow(focus_.cx(), focus_.cy(), focus_.w * .62f, focus_.h * .95f, accent_.alpha(.16f * alpha));
    canvas_.outline({focus_.x - 1.5f, focus_.y - 1.5f, focus_.w + 3, focus_.h + 3}, radius + 1.5f, 2.4f, ui::mix(accent_, kWhite, .25f).alpha(beat * alpha));
}

// ---- The weather ---------------------------------------------------------------------------------------------------

rooms::Sky App::outside() const {
    if (config_.weather && weather_.has()) return weather_.sky();
    const std::time_t t = std::time(nullptr);
    const std::tm* local = std::localtime(&t);
    return rooms::madeUp(local ? local->tm_yday + local->tm_year * 366ll : 0, hourNow_, local ? local->tm_mon + 1 : 6);
}

void App::updateWeather() {
    net::Weather::Place place;
    bool ok = false;
    if (weather_.found(place, ok)) {
        if (!ok) say(tr("No se ha encontrado ese sitio, o no hay red", "That place was not found, or there is no network"));
        else {
            config_.place = place.name, config_.latitude = place.latitude, config_.longitude = place.longitude, config_.weather = true;
            saveConfig();
            say(std::string(tr("El cielo será el de ", "The sky will be that of ")) + place.name + tr(". Datos de Open-Meteo.com", ". Data from Open-Meteo.com"));
        }
    }
    weather_.update(config_.weather && network_.up && !suspended_ && !safe_, {config_.place, config_.latitude, config_.longitude}, now_);
}

void App::askPlace() {
    if (safe_) return say(tr("En modo seguro no", "Not in safe mode"));
    std::string town;
    if (!platform::askText(tr("Tu ciudad (se envía a open-meteo.com)", "Your town (it goes to open-meteo.com)"), 40, town) || town.empty()) return say(tr("No se ha cambiado", "Nothing changed"));
    weather_.find(town, config_.language == Language::English ? "en" : "es");
    say(tr("Buscando…", "Looking for it…"));
}
}  // namespace mnx::ui
