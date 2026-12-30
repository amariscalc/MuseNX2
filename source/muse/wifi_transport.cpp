// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/wifi_transport.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>

#include "core/json.h"
#include "core/log.h"
#include "platform/platform.h"

namespace mnx::muse {
namespace {
constexpr double kTokenAge = 3 * 3600, kHandshake = 20, kCopySilence = 30;
constexpr size_t kCopyPart = 64 * 1024;
constexpr size_t kMostRegister = 256 * 1024, kMostWaiting = 64;

}  // namespace

WifiTransport::WifiTransport(Vault& vault, const net::Trust& trust, std::function<std::string()> describe)
    : vault_(vault), trust_(trust), describe_(std::move(describe)) {}

bool WifiTransport::start(std::string& error) {
    stop();
    if (!vault_.has()) {
        error = "not paired";
        return false;
    }
    if (trust_.roots.empty()) {
        error = "no trusted roots";
        return false;
    }
    stop_ = false;
    status_ = Status::Connecting;
    why_ = LinkError::None;
    retry_ = 0;
    in_.clear();
    out_.clear();
    thread_ = SDL_CreateThread([](void* self) {
        platform::enterWorker();
        static_cast<WifiTransport*>(self)->run();
        return 0;
    }, "muse link", this);
    if (!thread_) error = "thread";
    return thread_ != nullptr;
}

void WifiTransport::stop() {
    stop_ = true;
    if (thread_) SDL_WaitThread(thread_, nullptr);
    thread_ = nullptr;
    Lock lock(mutex_);
    status_ = Status::Down;
}

Transport::Status WifiTransport::poll() {
    Lock lock(mutex_);
    return status_;
}
LinkError WifiTransport::lastError() const {
    Lock lock(mutex_);
    return why_;
}
double WifiTransport::retryAfter() const {
    Lock lock(mutex_);
    return retry_;
}
LinkInfo WifiTransport::info() const {
    Lock lock(mutex_);
    return info_;
}
bool WifiTransport::send(const std::vector<uint8_t>& m) {
    Lock lock(mutex_);
    if (status_ != Status::Open || out_.size() >= kMostWaiting) return false;
    out_.push_back(m);
    return true;
}
bool WifiTransport::receive(std::vector<uint8_t>& m) {
    Lock lock(mutex_);
    if (in_.empty()) return false;
    m = std::move(in_.front());
    in_.pop_front();
    return true;
}

void WifiTransport::step(const std::string& what) {
    logf("muse: %s", what.c_str());
    Lock lock(mutex_);
    info_.step = what;
    info_.journal.emplace_back(net::monotonic(), what);
    if (info_.journal.size() > 40) info_.journal.pop_front();
}
void WifiTransport::phase(LinkPhase p) {
    Lock lock(mutex_);
    info_.phase = p;
    if (p == LinkPhase::Open) info_.links++;
}
const char* WifiTransport::phaseName(LinkPhase p) {
    static const char* const names[] = {"at rest", "the token", "the account", "the way to Muse", "the secure link", "registering", "open"};
    return names[size_t(p)];
}

void WifiTransport::finish(LinkError why, double retry) {
    Lock lock(mutex_);
    why_ = why;
    retry_ = retry;
    status_ = Status::Down;
}

// ---- Files from the VM ----------------------------------------------------------------------------------------------

bool WifiTransport::cleanPath(const std::string& raw, std::string& out) {
    size_t from = raw.find_first_not_of(" /");
    if (from == std::string::npos || raw.size() > 512) return false;
    out.clear();
    std::string part;
    for (size_t i = from; i <= raw.size(); i++) {
        if (i < raw.size() && raw[i] != '/') {
            if (uint8_t(raw[i]) < 0x20 || raw[i] == '\\') return false;
            part += raw[i];
            continue;
        }
        if (part == ".." || part.empty()) return false;
        out += (out.empty() ? "" : "/") + percent(part);
        part.clear();
    }
    return true;
}

bool WifiTransport::fetch(const std::string& id, const std::string& path, const std::string& to, size_t most) {
    auto c = std::make_unique<Copy>();
    if (!cleanPath(path, c->path)) return false;
    c->path = "/fs/raw/" + c->path;
    c->file.id = id;
    c->file.to = to;
    c->most = most;
    return begin(std::move(c));
}

bool WifiTransport::fetchGadget(const std::string& id, const std::string& path, const std::string& to, size_t most, bool whole, const std::string& have) {
    if (path.rfind("/api/gadget/", 0) != 0 || path.size() > 1100) return false;
    for (char c : path)
        if (c < '!' || c > '~' || c == '#' || c == '\\') return false;
    auto c = std::make_unique<Copy>();
    c->path = path;
    c->service = Service::Gadget;
    c->whole = whole;
    c->have = have;
    c->file.id = id;
    c->file.to = to;
    c->most = most;
    return begin(std::move(c));
}

bool WifiTransport::chat(const std::string& id, const std::string& message, const std::string& to) {
    Json j = newObject();
    cJSON_AddStringToObject(j.get(), "message", message.c_str());
    cJSON_AddStringToObject(j.get(), "output_modality", "text");
    cJSON_AddStringToObject(j.get(), "device_id", vault_.nodeId().c_str());
    const std::string body = text(j.get());
    auto c = std::make_unique<Copy>();
    c->path = "/chat/stream";
    c->verb = "POST";
    c->body.assign(body.begin(), body.end());
    c->whole = true;
    c->file.id = id;
    c->file.to = to;
    c->most = 2u << 20;
    return begin(std::move(c));
}

bool WifiTransport::begin(std::unique_ptr<Copy> c) {
    Lock lock(mutex_);
    if (status_ != Status::Open || copying_) return false;
    copying_ = true;
    copy_ = std::move(c);
    return true;
}

bool WifiTransport::fetched(Fetched& out) {
    Lock lock(mutex_);
    if (copied_.empty()) return false;
    out = copied_.front();
    copied_.pop_front();
    return true;
}

// ---- The chat -------------------------------------------------------------------------------------------------------

namespace {
constexpr double kChatAnswer = 90, kFollowAnswer = 20;  // seconds, as the SDK's clients wait
std::vector<std::pair<std::string, std::string>> chatHeaders(bool stream) {
    std::vector<std::pair<std::string, std::string>> h{{"x-request-id", uuid()}, {"x-app-id", "musegadget"}, {"Content-Type", "application/json"}};
    if (stream) h.push_back({"Accept", "application/x-ndjson"});
    return h;
}
Bytes bytesOf(const std::string& s) { return Bytes(s.begin(), s.end()); }
}  // namespace

void WifiTransport::askPast(int limit) {
    past_ = {};
    past_.at = net::monotonic();
    past_.stream = link_.request(Service::Daemon, {"GET", "/chat/history?limit=" + std::to_string(limit), {{"x-request-id", uuid()}, {"x-app-id", "musegadget"}}, {}, true});
}

void WifiTransport::chatStep() {
    const double now = net::monotonic();
    std::string id;
    int serial = 0;
    const bool wanted = chat_->wantsFollow(id, serial);
    if (follow_.stream && serial != followSerial_) {  // another chat: this subscription is let go
        link_.reset(Service::Daemon, follow_.stream);
        follow_ = {}, past_ = {}, followNext_ = 0, followWait_ = 2;
        chat_->unfollowed();
    }
    if (!follow_.stream && wanted && now >= followNext_) {
        Json j = newObject();
        if (!id.empty()) cJSON_AddStringToObject(j.get(), "session_id", id.c_str());
        followId_ = id, followSerial_ = serial;
        follow_ = {}, follow_.at = now;
        follow_.stream = link_.request(Service::Daemon, {"POST", "/chat/subscribe", chatHeaders(true), bytesOf(text(j.get())), true});
    }
    if (follow_.stream && !follow_.status && now - follow_.at > kFollowAnswer) {
        link_.reset(Service::Daemon, follow_.stream);
        follow_ = {}, followNext_ = now + (followWait_ = std::min(60., followWait_ * 2));
    }
    if (past_.stream && now - past_.at > kFollowAnswer) link_.reset(Service::Daemon, past_.stream), past_ = {};
    if (said_.stream && now - said_.at > kChatAnswer) {
        link_.reset(Service::Daemon, said_.stream);
        said_ = {};
        chat_->answered(saying_, 0, "");
    }
    // Its answers come by the subscription: when there is to be one, it goes first, for a while.
    const bool soon = wanted && !(follow_.status >= 200 && follow_.status < 300) && followNext_ <= now && follow_.stream && now - follow_.at < 5;
    if (!said_.stream && !soon && chat_->next(saying_)) {
        Json j = newObject();
        cJSON_AddStringToObject(j.get(), "message", saying_.text.c_str());
        cJSON_AddStringToObject(j.get(), "output_modality", "text");
        cJSON_AddStringToObject(j.get(), "device_id", vault_.nodeId().c_str());
        if (!saying_.id.empty()) cJSON_AddStringToObject(j.get(), "session_id", saying_.id.c_str());
        said_ = {}, said_.at = now;
        said_.stream = link_.request(Service::Daemon, {"POST", "/chat/stream", chatHeaders(false), bytesOf(text(j.get())), true});
        if (!said_.stream) chat_->answered(saying_, 0, "");
    }
}

bool WifiTransport::chatFrame(const Frame& f) {
    Line* line = !f.stream ? nullptr : f.stream == follow_.stream ? &follow_ : f.stream == past_.stream ? &past_ : f.stream == said_.stream ? &said_ : nullptr;
    if (!line) return false;
    const bool cut = f.kind == Frame::Kind::Reset;
    if (f.kind == Frame::Kind::Response) line->status = f.status;
    line->body.insert(line->body.end(), f.body.begin(), f.body.end());
    if (line == &follow_) {
        const bool good = line->status >= 200 && line->status < 300;
        if (f.kind == Frame::Kind::Response) {
            chat_->followed(line->status);
            if (good) followWait_ = 2;
            if (good && followId_.empty()) askPast(20);  // of a side chat, the SDK does not say how: what is kept here
        }
        size_t from = 0;
        for (size_t i = 0; good && i < line->body.size(); i++) {
            if (line->body[i] != '\n') continue;
            if (i > from && i - from <= Chat::kMostLine) chat_->event(std::string(line->body.begin() + long(from), line->body.begin() + long(i)));
            from = i + 1;
        }
        line->body.erase(line->body.begin(), line->body.begin() + long(from));
        if (cut || f.end || line->body.size() > Chat::kMostLine) {
            if (!cut && !f.end) link_.reset(Service::Daemon, line->stream);
            // Refused for this device, or not there: it is asked for again much later. Otherwise soon.
            followNext_ = net::monotonic() + (line->status == 401 || line->status == 403 || line->status == 404 ? 300 : followWait_);
            followWait_ = std::min(60., followWait_ * 2);
            step("the chat's events ended (HTTP " + std::to_string(line->status) + ")");
            follow_ = {};
            chat_->unfollowed();
        }
        return true;
    }
    const size_t most = line == &past_ ? 4u << 20 : 1u << 20;
    if (line->body.size() > most) link_.reset(Service::Daemon, line->stream);
    else if (!cut && !f.end) return true;
    const std::string body(line->body.begin(), line->body.end());
    const int status = cut || line->body.size() > most ? 0 : line->status;
    if (line == &past_) {
        past_ = {};
        if (status >= 200 && status < 300) chat_->history(body);
        else if (!pastAgain_) pastAgain_ = true, askPast(1);  // the only one that the SDK's firmware asks for
    } else {
        said_ = {};
        chat_->answered(saying_, status, body);
    }
    return true;
}

void WifiTransport::chatEnd() {
    if (said_.stream) chat_->answered(saying_, 0, "");
    if (follow_.stream) chat_->unfollowed();
    follow_ = {}, past_ = {}, said_ = {}, followSerial_ = -1, followNext_ = 0, followWait_ = 2, pastAgain_ = false;
}

void WifiTransport::askPart() {
    Copy& c = *taken_;
    if (!c.out && !(c.out = std::fopen(c.file.to.c_str(), "wb"))) return copyEnd("the file cannot be written");
    c.asked = true;
    c.part = 0;
    c.heard = net::monotonic();
    RequestOut r{c.verb, c.path, {{"x-request-id", uuid()}, {"x-app-id", "musegadget"}}, c.body, true};
    if (!c.whole) r.headers.push_back({"Range", "bytes=" + std::to_string(c.file.size) + "-" + std::to_string(c.file.size + kCopyPart - 1)});
    if (!c.have.empty() && !c.file.size) r.headers.push_back({"If-None-Match", c.have});  // only for the first part
    if (!c.body.empty()) r.headers.push_back({"Content-Type", "application/json"});
    c.stream = link_.request(c.service, r);
}

void WifiTransport::copyFrame(const Frame& f) {
    Copy& c = *taken_;
    c.heard = net::monotonic();
    if (f.kind == Frame::Kind::Reset) return copyEnd("the VM cut the file");
    if (f.kind == Frame::Kind::Response) {
        if (f.status == 404) return copyEnd("no such file");
        if (f.status == 304 && !c.have.empty()) return copyEnd("the same");
        if (f.status == 202) return copyEnd("pending");  // Muse is still making it
        if (c.file.size && f.header("etag") != c.tag) return copyEnd("the file changed while it was copied");
        c.tag = c.file.tag = f.header("etag");
        if (f.status != 206 && !(f.status >= 200 && f.status < 300 && !c.file.size)) return copyEnd("HTTP " + std::to_string(f.status));
        if (f.status == 206) {
            unsigned long long from = 0, to = 0, total = 0;
            if (std::sscanf(f.header("content-range").c_str(), "bytes %llu-%llu/%llu", &from, &to, &total) != 3 || from != c.file.size ||
                (c.known && total != c.total))
                return copyEnd("the file changed while it was copied");  // never old and new bytes together
            c.total = size_t(total);
            c.known = true;
            if (c.total > c.most) return copyEnd("the file is too big");
        }
    }
    if (c.file.size + f.body.size() > c.most) return copyEnd("the file is too big");
    if (!f.body.empty() && std::fwrite(f.body.data(), 1, f.body.size(), c.out) != f.body.size()) return copyEnd("the card is full");
    c.file.size += f.body.size();
    c.part += f.body.size();
    if (!f.end) return;
    if (!c.known || c.file.size == c.total) return copyEnd("");
    if (!c.part) return copyEnd("the file came cut");
    c.asked = false;
    c.stream = 0;
}

void WifiTransport::copyEnd(const std::string& error) {
    std::unique_ptr<Copy> c = std::move(taken_);
    Lock lock(mutex_);
    if (!c) c = std::move(copy_);
    if (!c) return;
    c->file.error = error;
    if (c->out && std::fclose(c->out) != 0 && error.empty()) c->file.error = "the card is full";
    if (!c->file.error.empty()) std::remove(c->file.to.c_str());
    copied_.push_back(c->file);
    copying_ = false;
}

void WifiTransport::run() {
    Api api(trust_, &stop_);
    const std::string node = vault_.nodeId();
    auto refused = [&] {
        step("the credentials were refused: pair again");
        Lock lock(mutex_);
        info_.pairAgain = true;
    };
    phase(LinkPhase::Token);
    if (double(std::time(nullptr)) - vault_.get().savedAt > kTokenAge) {
        step("refreshing the token");
        if (api.refresh(vault_, node) == Api::Refresh::Refused) return refused(), finish(LinkError::Refused);
    }
    std::vector<Vm> vms;
    phase(LinkPhase::Account);
    step("asking for the VM");
    int status = api.fetchVms(apiRoot(vault_.get().apiUrl), vault_.get().access, vms);
    if (status == 401 && !stop_) {
        const auto r = api.refresh(vault_, node);
        if (r == Api::Refresh::Refused) return refused(), finish(LinkError::Refused);
        if (r == Api::Refresh::Ok) status = api.fetchVms(apiRoot(vault_.get().apiUrl), vault_.get().access, vms);
    }
    {
        Lock lock(mutex_);
        info_.lastHttp = status;
        info_.pairAgain = false;
    }
    if (status == 401 || status == 403) return step("the account refused the token, HTTP " + std::to_string(status)), finish(LinkError::Refused);
    const Secrets secrets = vault_.get();
    const Vm* vm = chooseVm(vms, secrets.vmId);
    if (!vm || vm->session().empty()) {
        step(status ? "the account has no VM to connect to" : "the Muse API does not answer");
        return finish(LinkError::Unreachable);
    }
    phase(LinkPhase::Edge);
    Unreached far;
    if (!talk(*vm, far) && far.status) {
        // The edge does not reach it: it is suspended. It is asked for here, with the link still "connecting": whoever sees
        // it down stops this thread, and the request with it. Until 0.8.0 that is what happened, and only the phone woke it.
        step("your Muse is asleep (HTTP " + std::to_string(far.status) + "): asking to wake it");
        const Waker::Answer said = waker_->unreachable(trust_, vault_, *vm, &stop_);
        step(std::string("to wake it: ") + Waker::name(said));
        if (far.retryAfter >= 0) finish(LinkError::Limited, far.retryAfter);
        else finish(said == Waker::Answer::Asked || said == Waker::Answer::Held ? LinkError::Asleep : LinkError::Unreachable);
    }
    link_.close();
    if (chat_) chatEnd();
    copyEnd("the link closed");
    Lock lock(mutex_);
    status_ = Status::Down;
}

WifiTransport::Heard WifiTransport::hear(const std::string& json) {
    Json j = parseJson(json);
    if (!cJSON_IsObject(j.get())) return Heard::Go;  // malformed: left out, as the SDK does
    const std::string id = str(j.get(), "id"), method = str(j.get(), "method"), event = str(j.get(), "event");
    if (id == registerId_ && method.empty()) {
        const cJSON* error = cJSON_GetObjectItemCaseSensitive(j.get(), "error");
        if ((error && !cJSON_IsNull(error)) || cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j.get(), "ok"))) return Heard::Refused;
        step("registered with Muse");
        phase(LinkPhase::Open);
        {
            Lock lock(mutex_);
            status_ = Status::Open;
        }
        // Only Muse's name for the screen: a write that fails shows in the next read.
        me_ = link_.request(Service::Gadget, {"GET", "/api/gadget/me", {{"x-request-id", uuid()}, {"x-app-id", "musegadget"}}, {}, true});
        return Heard::Go;
    }
    if (event == "link.unpaired" || event == "node.unpaired") return Heard::Removed;
    if (method == "link.invoke") {
        Lock lock(mutex_);
        info_.messagesIn++;
        if (in_.size() < kMostWaiting) in_.emplace_back(json.begin(), json.end());
    }
    return Heard::Go;
}

bool WifiTransport::talk(const Vm& vm, Unreached& far) {
    const Secrets secrets = vault_.get();
    net::Response answer;
    std::string error;
    if (!link_.open(trust_, noiseHost(secrets.noiseHost), vm, "", &stop_, [this](const std::string& s) {
            if (s.rfind("Noise", 0) == 0) phase(LinkPhase::Secure);
            step(s);
        }, answer, error)) {
        step("the VM's link did not open: " + error);
        {
            Lock lock(mutex_);
            info_.lastHttp = answer.status;
        }
        if (answer.status == 401 || answer.status == 403) finish(LinkError::Refused);
        else if (answer.status >= 502 && answer.status <= 504) far.status = answer.status, far.retryAfter = answer.retryAfter();
        else if (answer.status == 429) finish(LinkError::Limited, answer.retryAfter());
        else finish(answer.status == 101 ? LinkError::Closed : LinkError::Unreachable);
        return false;
    }
    {
        Lock lock(mutex_);
        info_.lastHttp = 101;
        info_.phase = LinkPhase::Register;
        info_.tls = link_.tls();
        info_.museName.clear();
    }
    auto closed = [&](const char* why, LinkError kind = LinkError::Closed) {
        step(why);
        finish(kind);
        return false;
    };
    waker_->reached();
    const double end = net::monotonic() + kHandshake;
    me_ = 0;
    registerId_ = uuid();
    Json reg = newObject(), params = parseJson(describe_());
    cJSON_AddStringToObject(reg.get(), "type", "req");
    cJSON_AddStringToObject(reg.get(), "id", registerId_.c_str());
    cJSON_AddStringToObject(reg.get(), "method", "link.register");
    if (!params) return closed("the description of the device is not right");
    cJSON_AddStringToObject(params.get(), "node_id", vault_.nodeId().c_str());
    cJSON_AddItemToObject(reg.get(), "params", params.release());
    const Bytes hello = JsonSplitter::pack(text(reg.get()));
    if (hello.size() > kMostRegister) return closed("link.register is too big");
    control_ = link_.request(Service::Gadget, {"POST", "/api/gadget/control", {}, {}, false});
    if (!control_ || !link_.body(Service::Gadget, control_, hello, false))
        return closed("the link closed");
    step("registering");

    JsonSplitter splitter;
    Bytes me;
    while (!stop_) {
        for (;;) {
            Bytes one;
            {
                Lock lock(mutex_);
                if (out_.empty()) break;
                one = std::move(out_.front());
                out_.pop_front();
                info_.messagesOut++;
            }
            if (!link_.body(Service::Gadget, control_, JsonSplitter::pack(std::string(one.begin(), one.end())), false)) return closed("the link closed");
        }
        if (!taken_) {
            Lock lock(mutex_);
            taken_ = std::move(copy_);
        }
        if (chat_ && poll() == Status::Open) chatStep();
        if (taken_ && !taken_->asked) askPart();
        if (taken_ && net::monotonic() - taken_->heard > kCopySilence) copyEnd("the VM stopped answering");
        Frame frame;
        const NoiseLink::Read got = link_.read(frame, 50);
        if (got == NoiseLink::Read::Closed) return closed("the link closed");
        if (got == NoiseLink::Read::Broken) return closed(link_.why());
        if (got == NoiseLink::Read::Nothing) {
            if (poll() == Status::Connecting && net::monotonic() > end) return closed("no answer to link.register");
            continue;
        }
        if (taken_ && taken_->stream && frame.stream == taken_->stream) {
            copyFrame(frame);
            continue;
        }
        if (chat_ && chatFrame(frame)) continue;
        if (frame.stream == me_ && me_) {
            me.insert(me.end(), frame.body.begin(), frame.body.end());
            if (frame.end && frame.kind != Frame::Kind::Reset) {
                Json j = parseJson(std::string(me.begin(), me.end()));
                const std::string name = str(cJSON_GetObjectItemCaseSensitive(j.get(), "result"), "muse_name");
                Lock lock(mutex_);
                info_.museName = name.substr(0, 80);
            }
            if (me.size() > 65536 || frame.end) me_ = 0;
            continue;
        }
        if (frame.stream != control_ || frame.kind == Frame::Kind::None) continue;
        if (frame.kind == Frame::Kind::Reset) return closed("Muse reset the control stream");
        if (frame.kind == Frame::Kind::Response && (frame.status < 200 || frame.status > 299))
            return closed("Muse refused the control stream", frame.status == 403 ? LinkError::Refused : LinkError::Closed);
        std::vector<std::string> list;
        const bool sound = splitter.add(frame.body, list);
        for (const std::string& one : list) switch (hear(one)) {
                case Heard::Go: break;
                case Heard::Refused: return closed("Muse refused link.register", LinkError::Refused);
                case Heard::Removed:
                    vault_.erase();
                    return closed("Muse removed this device", LinkError::Refused);
            }
        if (!sound) return closed("a control message is too big");
        if (frame.end) return closed("Muse ended the control stream");
    }
    finish(LinkError::Closed);
    return true;
}
}  // namespace mnx::muse
