// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>

namespace mnx::avatar {
// The face that goes with a sentence that Muse has said: "happy", "surprised", "sad", "wave", "thinking", or "" for none. It
// looks at the words and the marks, in Spanish and English; it does not understand them, and when in doubt it says none.
inline std::string moodOf(const std::string& sentence) {
    std::string s = " ";
    for (size_t i = 0; i < sentence.size(); i++) {
        const unsigned char c = static_cast<unsigned char>(sentence[i]);
        if (c == 0xC3 && i + 1 < sentence.size()) {  // á é í ó ú ñ, in either case, as their plain letter
            const unsigned char d = static_cast<unsigned char>(sentence[++i]) | 0x20;
            s += d == 0xA1 ? 'a' : d == 0xA9 ? 'e' : d == 0xAD ? 'i' : d == 0xB3 ? 'o' : d == 0xBA ? 'u' : d == 0xB1 ? 'n' : '_';
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) s += char(c);
        else if (c >= 'A' && c <= 'Z') s += char(c + 32);
        else if (c == '!' || c == '?') s += c, s += ' ';
        else if (c == '\'') continue;
        else if (s.back() != ' ') s += ' ';
    }
    s += ' ';
    auto any = [&](std::initializer_list<const char*> words) {
        for (const char* w : words)
            if (s.find(std::string(" ") + w) != std::string::npos) return true;
        return false;
    };
    // The ends of the words that change are left out: "lament" is lamento and lamentable.
    if (any({"lo siento", "lament", "que pena", "que lastima", "por desgracia", "triste ", "im sorry", "i am sorry", "sorry to", "unfortunately", "sad to", "condolenc"})) return "sad";
    if (any({"hola ", "buenos dias", "buenas tardes", "buenas noches", "hasta luego", "hasta pronto", "adios ", "hello ", "hi there", "good morning", "good evening", "goodbye ", "bye ", "see you"})) return "wave";
    if (any({"jaja", "jeje", "haha", "hehe", "felicidades", "enhorabuena", "genial ", "estupend", "me alegr", "que bien", "que bueno", "congratulat", "great ", "wonderful", "awesome", "glad to", "happy to", "love that", "love it"})) return "happy";
    if (any({"vaya ", "increible", "sorprend", "no me digas", "wow ", "incredibl", "surpris", "no way", "whoa"})) return "surprised";
    if (any({"dejame pensar", "a ver ", "veamos", "deja que mire", "let me think", "let me see", "let me check", "hmm"})) return "thinking";
    return s.find('!') != std::string::npos ? "happy" : "";
}
}  // namespace mnx::avatar
