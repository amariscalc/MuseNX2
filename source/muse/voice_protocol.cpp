// MuseNX2 — SPDX-License-Identifier: MIT
// Adapted from Meta's Linux client (muse-gadget-sdk, linux/src/musegadget/voice_call.py and voice_gate.py, Apache-2.0).
#include "muse/voice_protocol.h"

#include <mbedtls/base64.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "network/tls.h"

namespace mnx::muse {
namespace {
constexpr size_t kMostTurns = 64, kMostSettled = 1024, kMostWords = 64 * 1024, kMostItems = 4096;
using Kind = VoiceEvent::Kind;

const cJSON* get(const cJSON* j, const char* key) { return cJSON_GetObjectItemCaseSensitive(j, key); }

// A name that the server gives to something: empty when it is not usable as one.
std::string name(const cJSON* j, const char* key) {
    std::string s = str(j, key);
    return s.size() <= 128 ? s : "";
}
std::string provider(const cJSON* e) { return str(e, "type") == "continuous_audio_video.delta" ? name(e, "response_id") : ""; }

VoiceEvent make(Kind kind, const std::string& id = "", const std::string& text = "", bool on = false) {
    VoiceEvent e;
    e.kind = kind;
    e.id = id;
    e.text = text;
    e.on = on;
    return e;
}

std::string iso(double at) {
    const std::time_t t = std::time_t(at);
    const std::tm* utc = std::gmtime(&t);
    char day[32] = "", all[48];
    if (utc) std::strftime(day, sizeof day, "%Y-%m-%dT%H:%M:%S", utc);
    std::snprintf(all, sizeof all, "%s.%03d+00:00", day, int((at - std::floor(at)) * 1000));
    return all;
}

template <class T>
auto find(T& turns, const std::string& key) {
    return std::find_if(turns.begin(), turns.end(), [&](const auto& t) { return t.first == key; });
}
template <class T>
bool hasItem(const T& turns, const std::string& item) {
    return std::any_of(turns.begin(), turns.end(), [&](const auto& t) { return t.second == item; });
}
}  // namespace

// ---- The gate ------------------------------------------------------------------------------------------------------

void ReplyGate::replace(State a, State b, State to) {
    for (auto& [id, state] : ids)
        if (state == a || state == b) state = to;
}
bool ReplyGate::has(State a, State b) const {
    for (const auto& [id, state] : ids)
        if (state == a || state == b) return true;
    return false;
}

void ReplyGate::interrupt(const std::string& by) {
    fenced = wordsFenced = true;
    for (auto& [id, state] : ids) state = Stale;
    item = by;
    confirmed = blocked = fresh = false;
    openResponse.clear();
    flushPlaying = flushWaiting = true;
}

std::pair<bool, bool> ReplyGate::takeFlush() {
    const std::pair<bool, bool> f{flushPlaying, flushWaiting};
    flushPlaying = flushWaiting = false;
    return f;
}

bool ReplyGate::event(const cJSON* e) {
    const std::string kind = str(e, "type");
    if (kind == "input_audio_buffer.speech_started") {
        const std::string by = name(e, "item_id");
        if (!by.empty()) {
            if (items.count(by)) return true;  // a late repetition cannot choose an older turn
            if (items.size() == kMost) return false;
            items.insert(by);
        }
        interrupt(by);
    } else if (kind == "hatch.voice.turn_started") {
        const std::string by = name(e, "item_id");
        if (item.empty() || by.empty() || name(e, "submission_message_id").empty()) return true;
        if (by != item) {
            flushWaiting |= has(Waiting, Waiting);
            flushPlaying |= has(Continuing, Continuing);
            replace(Waiting, Continuing, Stale);
            blocked = true;
            fresh = false;
            return true;
        }
        const bool had = has(Waiting, Waiting) || has(Playing, Continuing);
        replace(Waiting, Continuing, Playing);
        confirmed = true;
        blocked = false;
        fresh = !had;
    } else if (kind == "hatch.voice.input_suppressed") {
        if (!item.empty() && name(e, "item_id") == item) interrupt();
    } else if (kind == "response.created" || kind == "response.done" || kind == "response.completed") {
        const bool created = kind == "response.created";
        if (created) {
            wordsFenced = false;
            wordsIds = std::make_shared<std::vector<std::string>>();
        }
        const std::string id = name(get(e, "response"), "id");
        if (!id.empty()) {
            if (created) openResponse = id;
            else if (id == openResponse) openResponse.clear();
        }
    }
    return true;
}

ReplyGate::Verdict ReplyGate::words() const {
    if (wordsFenced) return Drop;
    if (!wordsIds->empty()) {
        bool waits = false;
        for (const std::string& id : *wordsIds) {
            const State s = ids.at(id);
            if (s == Playing || s == Continuing) return Play;
            waits |= s == Waiting;
        }
        return waits ? Hold : Drop;
    }
    if (fenced && (item.empty() || blocked)) return Drop;
    return holding() ? Hold : Play;
}

bool ReplyGate::audio(const cJSON* e, Verdict& verdict) {
    const std::string id = provider(e);
    auto say = [&](State s) {
        verdict = s == Waiting ? Hold : s == Stale ? Drop : Play;
        return true;
    };
    if (id.empty()) {
        verdict = fenced ? Drop : Play;
        return true;
    }
    auto known = ids.find(id);
    if (known != ids.end()) return say(known->second);
    if (ids.size() == kMost) return false;
    State s;
    if (!fenced) {
        s = Playing;
    } else if (item.empty() || blocked) {
        s = Stale;
    } else if (confirmed) {
        flushPlaying |= has(Playing, Continuing);
        replace(Playing, Continuing, Stale);
        s = fresh ? Playing : Continuing;
        fresh = false;
    } else {
        flushWaiting |= has(Waiting, Waiting);
        replace(Waiting, Waiting, Stale);
        s = Waiting;
    }
    ids[id] = s;
    wordsIds->push_back(id);
    return say(s);
}

// ---- The call ------------------------------------------------------------------------------------------------------

int voicePcm(const cJSON* e, std::vector<int16_t>& out) {
    const std::string kind = str(e, "type");
    const cJSON* data;
    if (kind == "continuous_audio_video.delta") {
        const cJSON* audio = get(e, "audio_delta");
        if (!audio || cJSON_IsNull(audio)) return 0;
        if (!cJSON_IsObject(audio)) return -1;
        const cJSON *format = get(audio, "format"), *channels = get(audio, "num_channels");
        if (format && !cJSON_IsNull(format)) {
            const cJSON* type = get(format, "type");
            const std::string named = str(format, "type");
            if (!cJSON_IsObject(format) || (type && !cJSON_IsString(type)) || !(named.empty() || named == "audio/pcm") ||
                num(format, "rate") != VoiceProtocol::kRate)
                return -1;
        }
        if (channels && !(cJSON_IsNumber(channels) && channels->valuedouble == 1)) return -1;
        data = get(audio, "audio_frames");
    } else if (kind == "response.output_audio.delta" || kind == "response.audio.delta") {
        data = get(e, "delta");
    } else {
        return 0;
    }
    if (!cJSON_IsString(data)) return -1;
    const std::string text = data->valuestring;
    if (text.size() > (VoiceProtocol::kMostAudio + 2) / 3 * 4) return -1;
    std::vector<uint8_t> raw(text.size() / 4 * 3 + 4);
    size_t n = 0;
    if (!text.empty() && mbedtls_base64_decode(raw.data(), raw.size(), &n, reinterpret_cast<const unsigned char*>(text.data()), text.size()) != 0) return -1;
    if (n % 2 || n > VoiceProtocol::kMostAudio) return -1;
    out.resize(n / 2);
    for (size_t i = 0; i < out.size(); i++) out[i] = int16_t(uint16_t(raw[2 * i]) | uint16_t(raw[2 * i + 1]) << 8);
    return 1;
}

VoiceProtocol::VoiceProtocol(std::string callId, std::string deviceId, std::string threadId)
    : callId_(std::move(callId)), deviceId_(std::move(deviceId)), threadId_(std::move(threadId)) {}

std::vector<std::string> VoiceProtocol::opening() const {
    Json j = newObject();
    cJSON_AddStringToObject(j.get(), "type", "hatch.voice.call.start");
    cJSON_AddStringToObject(j.get(), "call_id", callId_.c_str());
    cJSON_AddStringToObject(j.get(), "device_id", deviceId_.c_str());
    cJSON_AddStringToObject(j.get(), "call_media_type", "audio");
    cJSON_AddBoolToObject(j.get(), "proactive_greeting_enabled", false);
    if (!threadId_.empty()) cJSON_AddStringToObject(j.get(), "thread_id", threadId_.c_str());
    // A device with a screen says nothing about it: "screen": false is for those without one.
    return {text(j.get()) + "\n", "{\"type\":\"hatch.voice.capability.offer\",\"end_call_stop\":1}\n"};
}

std::string VoiceProtocol::append(const int16_t* samples, size_t count, int64_t ms) {
    std::vector<uint8_t> raw(count * 2);
    for (size_t i = 0; i < count; i++) {
        raw[2 * i] = uint8_t(uint16_t(samples[i]));
        raw[2 * i + 1] = uint8_t(uint16_t(samples[i]) >> 8);
    }
    return "{\"type\":\"input_audio_buffer.append\",\"audio\":\"" + net::base64(raw.data(), raw.size()) + "\",\"send_timestamp_ms\":" + std::to_string(ms) + "}\n";
}

std::string VoiceProtocol::ending(double started, double ended) const {
    Json j = newObject();
    cJSON_AddStringToObject(j.get(), "call_id", callId_.c_str());
    cJSON_AddStringToObject(j.get(), "call_started_at", iso(started).c_str());
    cJSON_AddStringToObject(j.get(), "call_ended_at", iso(std::max(ended, started + .002)).c_str());
    if (!threadId_.empty()) cJSON_AddStringToObject(j.get(), "thread_id", threadId_.c_str());
    return text(j.get());
}

bool VoiceProtocol::ended(const std::string& answer) {
    Json j = parseJson(answer);
    return cJSON_IsTrue(get(j.get(), "ok")) && cJSON_IsTrue(get(get(j.get(), "result"), "ok"));
}

bool VoiceProtocol::feed(const uint8_t* data, size_t size, std::vector<VoiceEvent>& out, std::string& error) {
    const uint8_t* end = data + size;
    while (data != end) {
        const uint8_t* stop = std::find(data, end, uint8_t('\n'));
        if (pending_.size() + size_t(stop - data) + 1 > kMostLine) return error = "a line is too long", false;
        pending_.append(data, stop);
        if (stop == end) break;
        data = stop + 1;
        std::string one;
        one.swap(pending_);
        if (!line(one, out, error)) return false;
    }
    return true;
}

bool VoiceProtocol::line(const std::string& s, std::vector<VoiceEvent>& out, std::string& error) {
    if (s.find_first_not_of(" \t\r\v\f") == std::string::npos) return true;
    Json j = parseJson(s);
    if (!cJSON_IsObject(j.get())) return error = "a line is not JSON", false;
    if (stopped_) return true;
    if (!cJSON_IsString(get(j.get(), "type"))) return error = "an event has no type", false;
    return handle(j.get(), out, error);
}

void VoiceProtocol::clearWaiting() {
    waiting_.clear();
    waitingBytes_ = waitingText_ = 0;
}

void VoiceProtocol::applyFlush(std::vector<VoiceEvent>& out) {
    const auto [playing, waiting] = gate_.takeFlush();
    if (playing) {
        clearWaiting();
        received_ = false;
        out.push_back(make(Kind::Flush));
    } else if (waiting) {
        if (!gate_.holding()) return clearWaiting();
        std::vector<Waiting> kept;
        waitingBytes_ = waitingText_ = 0;
        for (Waiting& w : waiting_) {
            if (w.audio) continue;
            const bool alive = w.providers->empty() || std::any_of(w.providers->begin(), w.providers->end(), [&](const std::string& id) {
                                   return gate_.ids.at(id) != ReplyGate::Stale;
                               });
            if (!alive) continue;
            waitingText_ += w.event.text.size();
            kept.push_back(std::move(w));
        }
        waiting_ = std::move(kept);
    }
}

std::string VoiceProtocol::responseOf(const cJSON* e) {
    const std::string source = provider(e);
    return source.empty() ? response_ : sources_.emplace(source, response_).first->second;
}

bool VoiceProtocol::hold(VoiceEvent event, bool audio, std::string& error) {
    const size_t size = audio ? event.pcm.size() * 2 : event.text.size();
    const bool joins = audio && !waiting_.empty() && waiting_.back().audio && waiting_.back().event.id == event.id;
    if ((!joins && waiting_.size() >= kMostItems) || (audio ? waitingBytes_ + size > kMostHeld : waitingText_ + size > kMostWords))
        return error = "too much waits for its turn", false;
    if (joins) {
        auto& pcm = waiting_.back().event.pcm;
        pcm.insert(pcm.end(), event.pcm.begin(), event.pcm.end());
    } else {
        waiting_.push_back({audio, std::move(event), gate_.wordsIds});  // shared: it sees the providers that come later
    }
    (audio ? waitingBytes_ : waitingText_) += size;
    return true;
}

bool VoiceProtocol::words(VoiceEvent event, std::vector<VoiceEvent>& out, std::string& error) {
    switch (gate_.words()) {
        case ReplyGate::Hold: return hold(std::move(event), false, error);
        case ReplyGate::Play: out.push_back(std::move(event)); break;
        case ReplyGate::Drop: break;
    }
    return true;
}

bool VoiceProtocol::track(const cJSON* e, bool started, bool& tracked, std::string& error) {
    tracked = false;
    if (started) {
        const std::string message = name(e, "submission_message_id"), item = name(e, "item_id");
        if (message.empty() || item.empty()) return error = "a turn has no name", false;
        auto a = find(active_, message);
        auto s = find(settled_, message);
        if (a != active_.end() || s != settled_.end()) {
            if ((a != active_.end() ? a->second : s->second) != item) return error = "a turn has two names", false;
            return tracked = true;
        }
        if (active_.size() >= kMostTurns) return error = "too many turns", false;
        active_.push_back({message, item});
        return tracked = true;
    }
    const std::string message = name(e, "response_message_id");
    auto a = find(active_, message);
    if (message.empty() || a == active_.end()) return true;
    const std::string item = a->second;
    Turns left;
    bool past = false;
    for (auto& t : active_) {
        const bool here = t.first == message;
        if (!past && t.second == item) {
            if (settled_.size() >= kMostSettled) return error = "too many turns", false;
            settled_.push_back(t);
        } else {
            left.push_back(t);
        }
        past |= here;
    }
    active_ = std::move(left);
    return tracked = true;
}

void VoiceProtocol::follow(const cJSON* e, bool started, bool newTurn, bool repeat, std::vector<VoiceEvent>& out) {
    if (started) {
        const std::string item = name(e, "item_id");
        if (newTurn) {
            awaitingCaller_ = false;
            const Turns older(active_.begin(), active_.end() - 1);
            if (item != replyItem_ && !hasItem(older, item) && !hasItem(settled_, item)) {
                awaitingReply_ = true;
                replyKept_ = false;
                replyItem_ = item;
                replyResponse_ = unmarked_ ? open_ : "";
            }
        }
    } else if (!repeat) {
        const cJSON* n = get(e, "async_handoffs_pending");
        if (cJSON_IsNumber(n) && n->valuedouble >= 0 && n->valuedouble == std::floor(n->valuedouble)) {
            const bool none = n->valuedouble == 0;
            awaitingCaller_ = !none;
            Turns open;
            for (const auto& t : active_)
                if (!retired_.count(t.first)) open.push_back(t);
            if (none && !open.empty()) {
                const bool keep = awaitingReply_ && !replyKept_;
                for (const auto& t : open)
                    if (!keep || t.second != replyItem_) retired_.insert(t.first);
                if (keep) replyKept_ = true;
                else awaitingReply_ = false;
            }
        }
    }
    for (auto i = retired_.begin(); i != retired_.end();) i = find(active_, *i) == active_.end() ? retired_.erase(i) : std::next(i);
    const bool now = !awaitingCaller_ && std::any_of(active_.begin(), active_.end(), [&](const auto& t) { return !retired_.count(t.first); });
    if (now != working_) out.push_back(make(Kind::Working, "", "", working_ = now));
}

void VoiceProtocol::response(const cJSON* e, bool created, std::vector<VoiceEvent>& out) {
    const cJSON* r = get(e, "response");
    const std::string id = name(r, "id");
    if (created) {
        response_ = id;
        const std::string submission = name(r, "submission_message_id");
        open_ = id;
        unmarked_ = submission.empty();
        auto t = find(active_, submission);
        if (awaitingReply_ && !id.empty() && (submission.empty() || (!retired_.count(submission) && t != active_.end() && t->second == replyItem_)))
            replyResponse_ = id;
        out.push_back(make(Kind::Started, id));
        return;
    }
    if (!id.empty()) {
        if (id == open_) open_.clear();
        if (awaitingReply_ && id == replyResponse_) awaitingReply_ = false;
    }
    out.push_back(make(Kind::Done, id, str(r, "status")));
}

bool VoiceProtocol::handle(const cJSON* e, std::vector<VoiceEvent>& out, std::string& error) {
    const std::string kind = str(e, "type");
    if (kind == "error") {
        const cJSON* what = get(e, "error");
        if (!cJSON_IsObject(what)) return error = "an error is not right", false;
        if (!ready_ || str(what, "code") == "session_dead") return error = ready_ ? "Muse ended the call" : "Muse did not take the call", false;
        out.push_back(make(Kind::Advisory));
        return true;
    }
    if (kind == "hatch.voice.session") {
        const std::string blank = " \t\r\n", session = str(e, "session_id"), thread = str(e, "thread_id");
        const cJSON* t = get(e, "thread_id");
        if (ready_ || str(e, "call_id") != callId_) return error = "the call is another", false;
        if (session.find_first_not_of(blank) == std::string::npos) return error = "the call has no session", false;
        if (!threadId_.empty() && threadId_ != thread) return error = "the thread is another", false;
        if (t && !cJSON_IsNull(t) && thread.find_first_not_of(blank) == std::string::npos) return error = "the thread is not right", false;
        threadId_ = thread;
        ready_ = true;
        out.push_back(make(Kind::Ready, session));
    } else if (kind == "hatch.voice.switch_input_hold") {
        const cJSON* on = get(e, "held");
        if (!cJSON_IsBool(on)) return error = "a hold is not right", false;
        if (held_ != bool(cJSON_IsTrue(on))) out.push_back(make(Kind::Held, "", "", held_ = cJSON_IsTrue(on)));
    } else if (kind == "input_audio_buffer.speech_started") {
        out.push_back(make(Kind::UserSpeaks, name(e, "item_id")));
    } else if (kind == "conversation.item.added") {
        const cJSON* item = get(e, "item");
        std::string what = str(item, "name");
        const size_t a = what.find_first_not_of(' '), b = what.find_last_not_of(' ');
        what = a == std::string::npos ? "" : what.substr(a, b - a + 1);
        std::transform(what.begin(), what.end(), what.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
        const std::string control = str(item, "call_id");
        if (str(item, "type") == "session_control" && !control.empty() && control.size() <= 128 && what == "stop") {
            if (!ready_) return error = "a stop before the start", false;
            stopped_ = true;
            out.push_back(make(Kind::Stop));
            return true;
        }
    } else if (kind == "hatch.voice.turn_started" || kind == "hatch.voice.turn_settled") {
        const bool started = kind == "hatch.voice.turn_started";
        const std::string message = name(e, "response_message_id");
        const bool repeat = !started && !message.empty() &&
                            (retired_.count(message) || (find(settled_, message) != settled_.end() && find(active_, message) == active_.end()));
        const size_t before = active_.size();
        bool tracked;
        if (!track(e, started, tracked, error)) return false;
        follow(e, started, active_.size() != before, repeat, out);
        if (!tracked) return true;
    } else if (kind == "response.created" || kind == "response.done" || kind == "response.completed") {
        response(e, kind == "response.created", out);
    } else if (kind == "response.output_audio_transcript.delta") {
        const std::string more = str(e, "delta");
        if (!more.empty() && !words(make(Kind::Words, response_, more), out, error)) return false;
    } else if (kind == "response.output_audio_transcript.done") {
        if (cJSON_IsString(get(e, "transcript")) && !words(make(Kind::AllWords, response_, str(e, "transcript")), out, error)) return false;
    }

    const bool was = gate_.holding();
    const std::string before = gate_.item;
    if (!gate_.event(e)) return error = "too many names", false;
    applyFlush(out);
    if (was && !gate_.holding()) {
        if (gate_.confirmed)
            for (Waiting& w : waiting_) {
                received_ |= w.audio;
                out.push_back(std::move(w.event));
            }
        clearWaiting();
    }
    if (kind == "hatch.voice.input_suppressed" && !before.empty() && gate_.item.empty()) out.push_back(make(Kind::Suppressed));

    VoiceEvent sound = make(Kind::Audio);
    const int has = voicePcm(e, sound.pcm);
    if (has < 0) return error = "audio that is not PCM of 24 kHz", false;
    if (sound.pcm.empty()) return true;
    const bool silent = std::all_of(sound.pcm.begin(), sound.pcm.end(), [](int16_t v) { return v == 0; });
    ReplyGate::Verdict verdict;
    if (silent && !received_ && !waitingBytes_) {  // the silence before a reply tells nothing but who will speak
        if (ready_) {
            if (!gate_.audio(e, verdict)) return error = "too many names", false;
            if (verdict != ReplyGate::Drop) responseOf(e);
            applyFlush(out);
        }
        return true;
    }
    if (!ready_) return error = "audio before the start", false;
    if (!gate_.audio(e, verdict)) return error = "too many names", false;
    if (verdict != ReplyGate::Drop) sound.id = responseOf(e);
    applyFlush(out);
    if (verdict == ReplyGate::Drop) return true;
    if (verdict == ReplyGate::Hold) return hold(std::move(sound), true, error);
    received_ = true;
    out.push_back(std::move(sound));
    return true;
}

std::string VoiceProtocol::interrupt(std::vector<VoiceEvent>& out) {
    const std::string id = gate_.openResponse;
    gate_.interrupt();
    applyFlush(out);
    if (id.empty()) return "";
    Json j = newObject();
    cJSON_AddStringToObject(j.get(), "type", "response.cancel");
    cJSON_AddStringToObject(j.get(), "response_id", id.c_str());
    return text(j.get()) + "\n";
}
}  // namespace mnx::muse
