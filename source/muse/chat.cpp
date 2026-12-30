// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/chat.h"

#include <algorithm>
#include <cstring>
#include <ctime>

#include "core/log.h"
#include "muse/noise_link.h"

namespace mnx::muse {
namespace {
// One message, whichever form names it: Muse's rows put this before.
std::string bare(const std::string& id) { return id.rfind("assistant-msg-", 0) == 0 ? id.substr(14) : id; }

// Without the control characters, but for tab and new line, and never cut in the middle of a letter.
std::string clean(const std::string& s, size_t most) {
    std::string out;
    out.reserve(std::min(s.size(), most));
    for (size_t i = 0; i < s.size() && out.size() < most; i++) {
        const uint8_t c = uint8_t(s[i]);
        if ((c < 0x20 && c != '\n' && c != '\t') || c == 0x7f) continue;
        if (c == 0xc2 && i + 1 < s.size() && uint8_t(s[i + 1]) < 0xa0) {
            i++;
            continue;
        }
        out += s[i];
    }
    if (out.size() >= most) {
        size_t n = out.size();
        while (n && (uint8_t(out[n - 1]) & 0xc0) == 0x80) n--;
        if (n) out.resize(n - 1);
    }
    return out;
}
std::string words(const std::string& s) {  // to compare: letters only, in small ones
    std::string out;
    for (char c : s)
        if (uint8_t(c) >= 0x80 || std::isalnum(uint8_t(c))) out += char(std::tolower(uint8_t(c)));
    return out;
}
const char* string(const cJSON* j, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(j, key);
    return cJSON_IsString(v) ? v->valuestring : nullptr;
}
// The text of a finished message: display_text; else its own row of the transcript; else its content. An empty one is
// meant, and nothing else is put in its place (reply-text-v1.json in the SDK).
bool finalText(const cJSON* p, const std::string& key, std::string& out) {
    if (const char* s = string(p, "display_text")) return out = s, true;
    const cJSON* transcript = cJSON_GetObjectItemCaseSensitive(p, "transcript");
    if (cJSON_IsString(transcript)) return out = transcript->valuestring, true;
    const cJSON* own = nullptr;
    const cJSON* m;
    cJSON_ArrayForEach(m, cJSON_GetObjectItemCaseSensitive(transcript, "messages")) {
        const char *role = string(m, "role"), *id = string(m, "id");
        if (role && id && !std::strcmp(role, "assistant") && bare(id) == key) own = m;
    }
    if (const cJSON* content = own ? cJSON_GetObjectItemCaseSensitive(own, "content") : nullptr; cJSON_IsArray(content)) {
        out.clear();
        const cJSON* b;
        cJSON_ArrayForEach(b, content) {
            const char *type = string(b, "type"), *t = string(b, "text"), *to = string(b, "recipient");
            if (type && t && *t && !std::strcmp(type, "text") && !(to && !strcasecmp(to, "commentary"))) out += (out.empty() ? "" : "\n") + std::string(t);
        }
        return true;
    }
    for (const char* k : {"content", "text"})
        if (const char* s = string(p, k); s && *s) return out = s, true;
    return false;
}
}  // namespace

uint64_t Chat::version() const { Lock lock(mutex_); return version_; }
bool Chat::busy() const { Lock lock(mutex_); return busy_; }
std::string Chat::doing() const { Lock lock(mutex_); return doing_; }
bool Chat::following() const { Lock lock(mutex_); return following_; }
int Chat::lastHttp() const { Lock lock(mutex_); return http_; }
std::string Chat::currentId() const { Lock lock(mutex_); return talks_[at_].id; }
Chat::Talk Chat::current() const { Lock lock(mutex_); return talks_[at_]; }

std::vector<Chat::Talk> Chat::talks() const {
    Lock lock(mutex_);
    std::vector<Talk> all;
    for (const Talk& t : talks_) {
        Talk one;
        one.id = t.id, one.title = t.title, one.at = t.at;
        if (!t.messages.empty()) one.messages.push_back(t.messages.back());  // the last one, for the list
        all.push_back(std::move(one));
    }
    std::sort(all.begin() + 1, all.end(), [](const Talk& a, const Talk& b) { return a.at > b.at; });
    return all;
}

Chat::Talk& Chat::now() { return talks_[at_]; }
Chat::Talk* Chat::find(const std::string& id) {
    for (Talk& t : talks_)
        if (t.id == id) return &t;
    return nullptr;
}
Chat::Message* Chat::message(Talk& t, const std::string& key) {
    if (!key.empty())
        for (auto m = t.messages.rbegin(); m != t.messages.rend(); ++m)
            if (m->key == key) return &*m;
    return nullptr;
}
void Chat::trim(Talk& t) {
    while (t.messages.size() > kMostMessages) t.messages.pop_front();
}

bool Chat::say(const std::string& raw) {
    std::string text = clean(raw, 8000);
    const size_t a = text.find_first_not_of(" \n\t"), b = text.find_last_not_of(" \n\t");
    if (a == std::string::npos) return false;
    text = text.substr(a, b - a + 1);
    Lock lock(mutex_);
    Talk& t = now();
    Message m;
    m.key = "local-" + std::to_string(std::time(nullptr)) + "-" + std::to_string(serialOut_++);
    m.text = text, m.mine = true, m.state = State::Sending, m.at = double(std::time(nullptr));
    t.at = m.at;
    if (t.title.empty() && !t.id.empty()) {
        t.title = clean(text, 48);
        std::replace(t.title.begin(), t.title.end(), '\n', ' ');
    }
    out_.push_back({m.key, t.id, text});
    t.messages.push_back(std::move(m));
    trim(t);
    touch();
    return true;
}
void Chat::retry(const std::string& key) {
    Lock lock(mutex_);
    Message* m = message(now(), key);
    if (!m || !m->mine || m->state != State::Failed) return;
    m->state = State::Sending;
    out_.push_back({m->key, now().id, m->text});
    touch();
}
void Chat::start() {
    Lock lock(mutex_);
    if (at_ && now().messages.empty()) return;  // it is new already
    if (talks_.size() >= kMostTalks) {
        size_t old = 1;
        for (size_t i = 2; i < talks_.size(); i++)
            if (talks_[i].at < talks_[old].at) old = i;
        talks_.erase(talks_.begin() + long(old));
    }
    Talk t;
    t.id = uuid(), t.at = double(std::time(nullptr));
    talks_.push_back(std::move(t));
    at_ = talks_.size() - 1;
    serial_++, busy_ = false;
    touch();
}
void Chat::choose(const std::string& id) {
    Lock lock(mutex_);
    for (size_t i = 0; i < talks_.size(); i++)
        if (talks_[i].id == id && i != at_) at_ = i, serial_++, busy_ = false, touch();
}
void Chat::forget(const std::string& id) {
    Lock lock(mutex_);
    out_.erase(std::remove_if(out_.begin(), out_.end(), [&](const Out& o) { return o.id == id; }), out_.end());
    for (size_t i = 0; i < talks_.size(); i++) {
        if (talks_[i].id != id) continue;
        if (!i) talks_[0].messages.clear();
        else talks_.erase(talks_.begin() + long(i));
        if (at_ == i || at_ >= talks_.size()) at_ = 0;
        else if (at_ > i) at_--;
        serial_++;
        break;
    }
    touch();
}
void Chat::clear() {
    Lock lock(mutex_);
    talks_.assign(1, Talk{});
    out_.clear(), held_.clear();
    at_ = 0, serial_++, busy_ = false;
    touch();
}

void Chat::heard(const std::string& raw, const std::string& thread) {
    const std::string text = clean(raw, kMostText);
    if (words(text).empty()) return;
    Lock lock(mutex_);
    Talk* t = find(thread);
    if (!t) t = &talks_[0];
    const std::string w = words(text);
    size_t n = 0;
    for (auto m = t->messages.rbegin(); m != t->messages.rend() && n < 12; ++m, n++)
        if (!m->mine && words(m->text) == w) return;  // Muse's row came before
    Message m;
    m.key = "local-" + std::to_string(std::time(nullptr)) + "-" + std::to_string(serialOut_++);
    m.text = text, m.voice = true, m.at = double(std::time(nullptr));
    t->at = m.at;
    t->messages.push_back(std::move(m));
    trim(*t);
    touch();
}

// ---- The link's side ------------------------------------------------------------------------------------------------

bool Chat::wantsFollow(std::string& id, int& serial) const {
    Lock lock(mutex_);
    id = talks_[at_].id, serial = serial_;
    // A side chat of nobody yet: there is nothing to follow until its first message has been taken.
    return id.empty() || std::any_of(talks_[at_].messages.begin(), talks_[at_].messages.end(), [](const Message& m) { return m.state == State::Sent; });
}
void Chat::followed(int status) {
    Lock lock(mutex_);
    http_ = status;
    following_ = status >= 200 && status < 300;
    followedAt_ = double(std::time(nullptr));
    last_.clear();
    touch();
}
void Chat::unfollowed() {
    Lock lock(mutex_);
    following_ = busy_ = false;
    doing_.clear();
    for (Message& m : now().messages) m.done = true;  // the rest of it will come with the history
    touch();
}

bool Chat::read(const cJSON* e, const cJSON* p, Row& r) {
    const char* name = string(e, "event");
    if (!name) name = string(p, "event_name");
    r.name = name ? name : "";
    const char* role = string(p, "role");
    r.role = role ? role : r.name == "message.user" ? "user" : "";
    for (const cJSON* from : {p, e}) {
        const char* id = string(from, "message_id");
        if (id && *id && r.key.empty()) r.key = bare(id);
    }
    if (r.key.empty())
        if (const char* id = string(p, "id")) r.key = bare(id);
    if (r.key.empty() || r.key.size() > 512) return false;
    for (const char* k : {"reply_to_message_id", "parent_message_id"})
        if (const char* id = string(p, k); id && *id) {
            r.own = bare(id) == r.key;  // it names itself: more of a message that is here, or nothing
            break;
        }
    r.ready = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(p, "display_text_ready"));
    if (r.name == "delta.text_append") {
        const char* t = string(p, "text");
        r.hasText = t != nullptr, r.text = t ? t : "";
    } else if (r.name != "delta.message_start") {
        r.hasText = finalText(p, r.key, r.text);
    }
    r.text = clean(r.text, kMostText);
    return true;
}

void Chat::apply(Talk& t, const Row& r, bool past) {
    const bool user = r.role == "user", start = r.name == "delta.message_start", append = r.name == "delta.text_append", live = r.name == "delta.message_done";
    const bool row = r.name == "message.assistant" || (past && r.role == "assistant");
    if (!user && !start && !append && !live && !row) return;
    if (user && !r.ready) return;
    Message* m = message(t, r.key);
    if (!m && !start && !append) {  // what was heard in a call, or said here when nobody told what became of it
        const std::string w = words(r.text);
        size_t n = 0;
        for (auto k = t.messages.rbegin(); k != t.messages.rend() && n < 12 && !w.empty(); ++k, n++)
            if (k->key.rfind("local-", 0) == 0 && k->mine == user && (k->voice || k->state == State::Failed) && words(k->text) == w) {
                k->key = r.key, k->state = State::Sent, m = &*k;
                break;
            }
    }
    if (!m) {
        if (r.own || (r.text.empty() && !start && !(r.hasText && !append && r.ready && !user))) return;  // an empty one is kept, empty: what comes late does not bring it back
        Message one;
        one.key = r.key, one.mine = user, one.done = user || past, one.at = past ? 0 : double(std::time(nullptr));
        auto where = t.messages.end();
        if (past) where = std::find_if(t.messages.begin(), t.messages.end(), [&](const Message& k) { return k.at >= followedAt_ || k.state != State::Sent; });
        m = &*t.messages.insert(where, std::move(one));
        if (!past) t.at = m->at;
    }
    if (user) {
        if (r.hasText && !r.text.empty()) m->text = r.text;
    } else if (append) {
        if (!m->done && m->text.size() + r.text.size() <= kMostText) m->text += r.text;
    } else if (row || (live && !m->done)) {
        // Once done, only its row changes it. One that is not ready shows a draft, and never empties what there is.
        if (r.hasText && (r.ready || (!r.text.empty() && !m->done))) m->text = r.text;
        if (r.ready) m->done = true;
    }
    trim(t);
    touch();
}

void Chat::event(const std::string& line) {
    Json j = parseJson(line);
    const cJSON* p = cJSON_GetObjectItemCaseSensitive(j.get(), "payload");
    const char *type = string(j.get(), "type"), *name = string(j.get(), "event");
    if (!cJSON_IsObject(p) || !type || !name || std::strcmp(type, "event")) return;
    Lock lock(mutex_);
    const char* session = string(p, "session_id");
    if (!session) session = string(j.get(), "session_id");
    if (!now().id.empty() && session && *session && now().id != session) return;
    if (const cJSON* seq = cJSON_GetObjectItemCaseSensitive(j.get(), "seq"); cJSON_IsNumber(seq)) {
        // Rows have an order of their own, apart from the live events'.
        double& last = last_.emplace(!std::strncmp(name, "message.", 8) ? name : "", -1).first->second;
        if (seq->valuedouble <= last) return;
        last = seq->valuedouble;
    }
    if (!std::strcmp(name, "agent.status") || !std::strcmp(name, "task.status")) {
        const char *activity = string(p, "activity_code"), *status = string(p, "status"), *said = string(p, "activity_text");
        auto in = [](const char* s, std::initializer_list<const char*> of) { return std::any_of(of.begin(), of.end(), [&](const char* o) { return !std::strcmp(o, s); }); };
        const bool was = busy_;
        if (activity) busy_ = !in(activity, {"", "online", "idle", "completed", "failed", "errored", "cancelled", "canceled"});
        else if (status) busy_ = !in(status, {"", "idle", "completed", "failed", "errored", "cancelled", "canceled"});
        const std::string text = busy_ && said ? clean(said, 160) : "";
        if (was != busy_ || text != doing_) doing_ = text, touch();
        return;
    }
    Row r;
    if (!read(j.get(), p, r)) return;
    if (r.role == "user" && std::any_of(now().messages.begin(), now().messages.end(), [](const Message& m) { return m.state == State::Sending; })) {
        if (held_.size() < 64) held_.push_back(std::move(r));
        return;
    }
    apply(now(), r, false);
}

void Chat::history(const std::string& json) {
    Json j = parseJson(json);
    const cJSON* list = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j.get(), "result"), "chat_events");
    Lock lock(mutex_);
    const cJSON* e;
    int n = 0;
    cJSON_ArrayForEach(e, list) {
        Row r;
        if (n++ < int(kMostMessages) && cJSON_IsObject(e) && read(e, e, r)) apply(now(), r, true);
    }
}

bool Chat::next(Out& out) {
    Lock lock(mutex_);
    if (out_.empty()) return false;
    out = std::move(out_.front());
    out_.pop_front();
    return true;
}

void Chat::answered(const Out& out, int status, const std::string& json) {
    Json j = parseJson(json);
    const cJSON* result = cJSON_GetObjectItemCaseSensitive(j.get(), "result");
    if (!cJSON_IsObject(result)) result = j.get();
    const bool good = status >= 200 && status < 300 && !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j.get(), "ok"));
    Lock lock(mutex_);
    Talk* t = find(out.id);
    if (Message* m = t ? message(*t, out.key) : nullptr) {
        m->state = good ? State::Sent : State::Failed;
        const char* id = string(result, "message_id");
        if (!id || !*id) id = string(result, "reply_to_message_id");
        if (good && id && *id && std::strlen(id) <= 512) m->key = bare(id);
    }
    http_ = status;
    if (good && t == &now()) busy_ = true;  // it has it: the first thing that it says of it changes this
    if (t == &now())
        for (Row& r : held_) apply(*t, r, false);
    held_.clear();
    touch();
}

// ---- Kept -----------------------------------------------------------------------------------------------------------

std::string Chat::save() const {
    Lock lock(mutex_);
    Json j = newObject();
    cJSON_AddNumberToObject(j.get(), "format", 1);
    cJSON_AddStringToObject(j.get(), "current", talks_[at_].id.c_str());
    cJSON* list = cJSON_AddArrayToObject(j.get(), "talks");
    for (const Talk& t : talks_) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddItemToArray(list, o);
        cJSON_AddStringToObject(o, "id", t.id.c_str());
        cJSON_AddStringToObject(o, "title", t.title.c_str());
        cJSON_AddNumberToObject(o, "at", t.at);
        cJSON* all = cJSON_AddArrayToObject(o, "messages");
        for (const Message& m : t.messages) {
            cJSON* k = cJSON_CreateObject();
            cJSON_AddItemToArray(all, k);
            cJSON_AddStringToObject(k, "key", m.key.c_str());
            cJSON_AddStringToObject(k, "text", m.text.c_str());
            cJSON_AddNumberToObject(k, "at", m.at);
            if (m.mine) cJSON_AddTrueToObject(k, "mine");
            if (m.voice) cJSON_AddTrueToObject(k, "voice");
            if (m.state != State::Sent) cJSON_AddTrueToObject(k, "failed");
        }
    }
    return text(j.get());
}

void Chat::load(const std::string& json) {
    Json j = parseJson(json);
    const cJSON* list = cJSON_GetObjectItemCaseSensitive(j.get(), "talks");
    std::vector<Talk> all;
    const cJSON* o;
    auto number = [](const cJSON* of, const char* k) { const cJSON* v = cJSON_GetObjectItemCaseSensitive(of, k); return cJSON_IsNumber(v) ? v->valuedouble : 0; };
    cJSON_ArrayForEach(o, list) {
        if (all.size() >= kMostTalks) break;
        Talk t;
        const char *id = string(o, "id"), *title = string(o, "title");
        t.id = id ? id : "", t.title = title ? clean(title, 60) : "", t.at = number(o, "at");
        if (t.id.size() > 128 || t.id.empty() != all.empty()) continue;  // the main one is the first
        const cJSON* k;
        cJSON_ArrayForEach(k, cJSON_GetObjectItemCaseSensitive(o, "messages")) {
            const char *key = string(k, "key"), *said = string(k, "text");
            if (!key || !said || t.messages.size() >= kMostMessages) continue;
            Message m;
            m.key = key, m.text = clean(said, kMostText), m.at = number(k, "at");
            m.mine = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(k, "mine")), m.voice = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(k, "voice"));
            if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(k, "failed"))) m.state = State::Failed;
            t.messages.push_back(std::move(m));
        }
        all.push_back(std::move(t));
    }
    if (all.empty()) return;
    Lock lock(mutex_);
    talks_ = std::move(all);
    at_ = 0;
    const char* now = string(j.get(), "current");
    for (size_t i = 0; now && i < talks_.size(); i++)
        if (talks_[i].id == now) at_ = i;
    serial_++;
    touch();
}
}  // namespace mnx::muse
