// MuseNX2 — SPDX-License-Identifier: MIT
// The demonstration, for who has no Muse account: a conversation that is played here, with its sign always in sight.
// It uses no network and no microphone, it is not Muse, and nothing of it goes to the real conversation's code.
#include <cmath>

#include "audio/babble.h"
#include "ui/app.h"
#include "ui/app_ids.h"
#include "ui/figures.h"

namespace mnx::ui {
namespace {
const char* const kLines[][2] = {
    {"Esto es una demostración. Todo lo que oyes está hecho aquí, en la consola.", "This is a demonstration. All that you hear is made here, in the console."},
    {"No soy Muse, y no te estoy escuchando: el micrófono está cerrado.", "I am not Muse, and I am not listening: the microphone is closed."},
    {"Así se movería tu personaje en una conversación de verdad.", "This is how your character would move in a real conversation."},
    {"Para hablar con Muse, empareja la consola en la sección Muse.", "To talk to Muse, pair the console in the Muse section."}};
constexpr double kListens = 1.8, kThinks = 1.4;
}  // namespace

void App::toggleDemo() {
    demo_ = !demo_;
    demoLine_ = 0, demoStep_ = 0, demoAt_ = now_;
    output_.voice().clear();
    caption_.clear();
    avatar_.apply(avatar::Trigger::Reset);
    if (demo_) avatar_.converse(avatar::State::Listening);
    if (!companion_) hudAt_ = now_;
}

void App::updateDemo() {
    if (!demo_) return;
    if (!full_ || suspended_ || talking_) return toggleDemo();
    const double passed = now_ - demoAt_;
    if (demoStep_ == 0 && passed > kListens) demoStep_ = 1, demoAt_ = now_, avatar_.converse(avatar::State::Thinking);
    else if (demoStep_ == 1 && passed > kThinks) {
        const std::string line = tr(kLines[demoLine_][0], kLines[demoLine_][1]);
        const std::vector<int16_t> s = audio::babble(line);
        output_.voice().push(s.data(), s.size());
        output_.voice().finish();
        newCaption(line);
        demoStep_ = 2, demoAt_ = now_, demoLong_ = double(s.size()) / audio::Voice::kRate;
        avatar_.converse(avatar::State::Speaking);
    } else if (demoStep_ == 2 && passed > demoLong_ + .5) {
        if (++demoLine_ >= int(std::size(kLines))) return toggleDemo();
        demoStep_ = 0, demoAt_ = now_, avatar_.converse(avatar::State::Listening);
    }
}

void App::drawDemo(float) {
    if (!demo_) return;
    const Rect r{640 - 250, 22, 500, 46};
    const Color amber{1, .78f, .30f, 1};
    canvas_.round(r, 23, amber, mix(amber, Color{1, .55f, .2f, 1}, .3f));
    canvas_.text(r.cx(), r.cy(), tr("DEMOSTRACIÓN  ·  sin conexión con Muse  ·  X para salir", "DEMONSTRATION  ·  no link to Muse  ·  X to leave"), Font::Bold, 16, Color{.10f, .06f, .02f, 1}, Align::Center);
    drawCaption(690);
}
}  // namespace mnx::ui
