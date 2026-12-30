// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/voice_client.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

#include "core/log.h"
#include "platform/platform.h"

namespace mnx::muse {
namespace {
using Kind = VoiceEvent::Kind;
constexpr double kSettle = .2, kFrame = .04, kTokenAge = 12 * 3600;
constexpr size_t kMostMic = VoiceProtocol::kRate / 2, kMostNews = 512;
constexpr double kHeard = 300;  // RMS

double unixTime() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }
double rms(const int16_t* s, size_t n) {
    double sum = 0;
    for (size_t i = 0; i < n; i++) sum += double(s[i]) * s[i];
    return n ? std::sqrt(sum / double(n)) : 0;
}
}  // namespace

VoiceClient::VoiceClient(Vault& vault, const net::Trust& trust, audio::Voice& voice) : vault_(vault), trust_(trust), voice_(voice) {}

VoiceClient::~VoiceClient() {
    hangUp();
    if (thread_) SDL_WaitThread(thread_, nullptr);
}

const char* VoiceClient::endName(End e) {
    static const char* const names[] = {"none", "user", "muse", "idle", "limit", "unpaired", "refused", "unreachable", "lost", "asleep"};
    return names[size_t(e)];
}

bool VoiceClient::start(const Options& options) {
    if (running_) return false;
    if (thread_) SDL_WaitThread(thread_, nullptr);
    thread_ = nullptr;
    options_ = options;
    hang_ = interrupt_ = false;
    {
        Lock lock(mutex_);
        info_ = Info();
        info_.state = State::Connecting;
        mic_.clear();
        said_.clear();
        news_.clear();
    }
    voice_.clear();
    running_ = true;
    thread_ = SDL_CreateThread([](void* self) {
        platform::enterWorker();
        static_cast<VoiceClient*>(self)->run();
        return 0;
    }, "voice", this);
    if (!thread_) {
        running_ = false;
        note([](Info& i) { i.state = State::Off; });
    }
    return thread_ != nullptr;
}

void VoiceClient::hangUp() { hang_ = true; }
void VoiceClient::interrupt() { interrupt_ = true; }
void VoiceClient::interrupt(const int16_t* said, size_t count) {
    {
        Lock lock(mutex_);
        said_.assign(said, said + std::min(count, kMostMic));
    }
    interrupt_ = true;
}

void VoiceClient::hear(const int16_t* samples, size_t count) {
    Lock lock(mutex_);
    if (info_.state != State::Live) return;
    mic_.insert(mic_.end(), samples, samples + count);
    if (mic_.size() > kMostMic) {  // the network does not take it: old speech is worth less than late speech
        info_.dropped += (mic_.size() - kMostMic) / VoiceProtocol::kFrame + 1;
        mic_.erase(mic_.begin(), mic_.end() - long(kMostMic));
    }
}

bool VoiceClient::next(VoiceEvent& event) {
    Lock lock(mutex_);
    if (news_.empty()) return false;
    event = std::move(news_.front());
    news_.pop_front();
    return true;
}

VoiceClient::Info VoiceClient::info() const {
    Lock lock(mutex_);
    return info_;
}

void VoiceClient::step(const std::string& what) {
    logf("voice: %s", what.c_str());
    note([&](Info& i) { i.step = what; });
}

VoiceClient::Outcome VoiceClient::over(End why, const std::string& what) {
    const std::string before = info().step;
    step(why == End::User && !before.empty() ? what + ", after: " + before : what);  // how far it had come
    note([&](Info& i) { i.end = why; });
    return Outcome::Over;
}

bool VoiceClient::wait(double seconds) {
    for (const double end = net::monotonic() + seconds; net::monotonic() < end; SDL_Delay(20))
        if (hang_) return false;
    return true;
}

void VoiceClient::run() {
    began_ = net::monotonic();
    std::string thread = options_.thread, next;
    double sleptAt = -1;
    woke_ = Waker::Answer::Asked;
    for (int failed = 0;;) {
        if (failed && !info().calls) thread.clear();  // Muse may not have that conversation any more: a new one
        const double at = net::monotonic();
        note([](Info& i) { i.state = State::Connecting; });
        const Outcome o = call(thread, next);
        link_.close();
        thread = next;
        if (o == Outcome::Over) break;
        if (hang_) {
            over(End::User, "hung up");
            break;
        }
        if (!online_) {  // the network went away: that is nobody's failure, and it comes back in the same thread
            step("waiting for the network");
            note([](Info& i) { i.state = State::Connecting; });
            voice_.clear();
            const double end = net::monotonic() + options_.offline;
            while (!online_ && !hang_ && net::monotonic() < end) SDL_Delay(50);
            if (online_ && !hang_ && wait(1)) {  // the address takes a moment more than the signal
                note([](Info& i) { i.again++; });
                failed = 0;
                continue;
            }
        }
        if (hang_) {
            over(End::User, "hung up");
            break;
        }
        if (o == Outcome::Asleep) {  // it is not a failure: a VM takes a while to resume
            if (sleptAt < 0) sleptAt = net::monotonic();
            const bool hopeless = woke_ == Waker::Answer::Refused || woke_ == Waker::Answer::Missing;
            if (net::monotonic() - sleptAt > (hopeless ? options_.asleep / 4 : options_.asleep)) {
                over(End::Asleep, "it did not wake");
                break;
            }
            if (!wait(3)) {
                over(End::User, "hung up");
                break;
            }
            continue;
        }
        sleptAt = -1;
        failed = net::monotonic() - at > options_.steady && info().state == State::Live ? 1 : failed + 1;
        if (failed > options_.tries) {
            over(info().calls ? End::Lost : End::Unreachable, "it could not be recovered");
            break;
        }
        voice_.clear();
        note([](Info& i) { i.again++; });
        step("calling again");
        if (!wait(double(1 << (failed - 1)))) {
            over(End::User, "hung up");
            break;
        }
    }
    voice_.finish();
    note([](Info& i) { i.state = State::Off; i.gated = i.held = i.working = false; });
    running_ = false;
}

// The VM of this account, with a token that works. False: `outcome` has what to do.
bool VoiceClient::admit(Vm& vm, Outcome& outcome) {
    Api api(trust_, &hang_);
    const std::string node = vault_.nodeId();
    auto no = [&](End why, const char* text) {
        outcome = over(why, text);
        return false;
    };
    if (!vault_.has()) return no(End::Unpaired, "not paired");
    std::string used = vault_.get().access;
    if (double(std::time(nullptr)) - vault_.get().savedAt > kTokenAge && api.refresh(vault_, node, used) == Api::Refresh::Refused)
        return no(End::Refused, "the credentials were refused: pair again");
    std::vector<Vm> vms;
    int status = 0;
    for (int again = 0; again < 2; again++) {
        const Secrets s = vault_.get();
        status = api.fetchVms(apiRoot(s.apiUrl), s.access, vms);
        if (status != 401 || again) break;
        if (api.refresh(vault_, node, s.access) == Api::Refresh::Refused) break;
    }
    if (status == 401 || status == 403) return no(End::Refused, "the credentials were refused: pair again");
    const Vm* chosen = chooseVm(vms, vault_.get().vmId);
    if (!chosen || chosen->session().empty()) {
        step(status ? "the account has no VM to connect to" : "the Muse API does not answer");
        outcome = Outcome::Again;
        return false;
    }
    vm = *chosen;
    return true;
}

void VoiceClient::goodbye(const VoiceProtocol& protocol, double started, int64_t stream) {
    note([](Info& i) { i.state = State::Ending; });
    const std::string body = protocol.ending(started, unixTime());
    const int64_t call = link_.request(Service::Daemon, {"POST", "/voice/end-call", {{"Content-Type", "application/json"}}, Bytes(body.begin(), body.end()), true});
    std::string answer;
    bool ok = call != 0, heard = false;
    int status = 0;
    for (const double end = net::monotonic() + options_.endCall; ok && !heard && net::monotonic() < end;) {
        Frame f;
        const auto got = link_.read(f, 50);
        if (got == NoiseLink::Read::Closed || got == NoiseLink::Read::Broken) ok = false;
        if (got != NoiseLink::Read::Frame || f.stream != call) continue;  // what is left of the call does not matter now
        if (f.kind == Frame::Kind::Reset) ok = false;
        if (f.kind == Frame::Kind::Response) status = f.status;
        if (answer.size() < 65536) answer.append(f.body.begin(), f.body.end());
        heard = f.end;
    }
    const bool taken = heard && status >= 200 && status < 300 && VoiceProtocol::ended(answer);
    note([&](Info& i) { i.acknowledged = taken; });
    logf("voice: the end of the call %s", taken ? "was acknowledged" : "was not acknowledged");
    if (ok && link_.body(Service::Daemon, stream, {}, true)) link_.reset(Service::Daemon, stream);
}

VoiceClient::Outcome VoiceClient::call(const std::string& thread, std::string& next) {
    next = thread;
    const double before = net::monotonic();
    Vm vm;
    Outcome outcome;
    step("asking for the VM");
    if (!admit(vm, outcome)) return hang_ ? over(End::User, "hung up") : outcome;
    net::Response answer;
    std::string error;
    const Secrets secrets = vault_.get();
    // Muse's voice has a connection of its own, for its web application (link_client.py).
    if (!link_.open(trust_, noiseHost(secrets.noiseHost), vm, "hatch-web", &hang_, [this](const std::string& s) { step(s); }, answer, error)) {
        if (hang_) return over(End::User, "hung up");
        if (answer.status == 401 || answer.status == 403) return over(End::Refused, "the VM refused the call");
        if (answer.status == 429) return over(End::Refused, "too many calls: wait a while");
        if (answer.status >= 502 && answer.status <= 504) {
            note([](Info& x) { x.waking = true; });
            step("your Muse is asleep (HTTP " + std::to_string(answer.status) + "): asking to wake it");
            const Waker::Answer said = waker_->unreachable(trust_, vault_, vm, &hang_);
            if (said != Waker::Answer::Held) woke_ = said;
            step(std::string("to wake it: ") + Waker::name(said));
            return Outcome::Asleep;
        }
        step("the VM's link did not open: " + error);
        return Outcome::Again;
    }

    waker_->reached();
    note([](Info& x) { x.waking = false; });
    VoiceProtocol protocol(uuid(), vault_.nodeId(), thread);
    const double started = unixTime();
    step("calling");
    const int64_t stream = link_.request(Service::Daemon, {"POST", protocol.path(), {{"Content-Type", "application/x-ndjson; charset=utf-8"}}, {}, false});
    if (!stream) return Outcome::Again;
    auto send = [&](const std::string& line) { return link_.body(Service::Daemon, stream, Bytes(line.begin(), line.end()), false); };
    for (const std::string& line : protocol.opening())
        if (!send(line)) return Outcome::Again;

    bool taken = false, draining = false, answered = true;
    double gateUntil = 0, nextQuiet = 0, lastMic = 0, lastWord = 0, drainEnd = 0, readyAt = 0;
    End drained = End::Muse;
    std::vector<int16_t> block;
    std::vector<VoiceEvent> events;
    const std::vector<int16_t> silence(size_t(VoiceProtocol::kFrame), 0);
    auto goodbyeAnd = [&](End why, const std::string& what) {
        goodbye(protocol, started, stream);
        return over(why, what);
    };
    for (;;) {
        double now = net::monotonic();
        if (hang_) {
            voice_.clear();
            return goodbyeAnd(End::User, "hung up");
        }
        if (now - began_ > options_.longest) return goodbyeAnd(End::Limit, "the longest that a conversation may be");
        if (!readyAt && now - before > options_.ready) return goodbye(protocol, started, stream), step("Muse does not take the call"), Outcome::Again;

        Frame frame;
        const auto got = link_.read(frame, 10);
        now = net::monotonic();
        if (got == NoiseLink::Read::Closed || got == NoiseLink::Read::Broken) {
            if (draining) return over(drained, "Muse hung up");
            step(got == NoiseLink::Read::Broken ? link_.why() : "the call was cut");
            return Outcome::Again;
        }
        events.clear();
        if (got == NoiseLink::Read::Frame && frame.stream == stream) {
            if (frame.kind == Frame::Kind::Reset && !draining) return step("Muse cut the call"), Outcome::Again;
            if (frame.kind == Frame::Kind::Response) {
                if (frame.status < 200 || frame.status > 299) {
                    step("Muse refused the call: HTTP " + std::to_string(frame.status));
                    if (frame.status >= 500) return Outcome::Again;
                    return over(End::Refused, "Muse refused the call: HTTP " + std::to_string(frame.status));
                }
                taken = true;
            }
            const bool fine = protocol.feed(frame.body.data(), frame.body.size(), events, error);
            if (!fine) {
                goodbye(protocol, started, stream);
                step(error);
                return Outcome::Again;
            }
            if (frame.end && !draining) {
                if (!protocol.ready()) return step("the call ended before it began"), Outcome::Again;
                draining = true;
                drainEnd = now + audio::Voice::kRoom;
                voice_.finish();
            }
        }
        for (VoiceEvent& e : events) {
            switch (e.kind) {
                case Kind::Ready:
                    next = protocol.thread();
                    readyAt = activity_ = nextQuiet = lastMic = now;
                    note([&](Info& i) {
                        i.state = State::Live;
                        i.calls++;
                        i.readySeconds = now - before;
                        i.threadId = protocol.thread();
                    });
                    step("on the call");
                    break;
                case Kind::Audio:
                    if (rms(e.pcm.data(), e.pcm.size()) >= kHeard) {
                        activity_ = now;
                        if (!answered && lastWord > 0) note([&](Info& i) { i.replyMs = (now - lastWord) * 1000; });
                        answered = true;
                    }
                    note([&](Info& i) { i.received += e.pcm.size(); });
                    // After a stop of the network a long reply comes all at once: it waits for its place.
                    for (const double most = now + audio::Voice::kRoom; !voice_.push(e.pcm.data(), e.pcm.size());) {
                        if (hang_ || interrupt_) break;
                        if (net::monotonic() > most) return goodbyeAnd(End::Lost, "more sound than it can keep");
                        SDL_Delay(20);
                    }
                    break;
                case Kind::Flush: voice_.clear(); break;
                case Kind::Done: voice_.finish(); [[fallthrough]];
                case Kind::Started:
                case Kind::UserSpeaks: activity_ = now; break;
                case Kind::Working: activity_ = now; note([&](Info& i) { i.working = e.on; }); break;
                case Kind::Held: note([&](Info& i) { i.held = e.on; }); break;
                case Kind::Advisory: note([](Info& i) { i.advisories++; }); break;
                case Kind::Stop:
                    draining = true;
                    drainEnd = now + audio::Voice::kRoom;
                    voice_.finish();
                    break;
                default: break;
            }
            if (e.kind == Kind::Audio) continue;
            Lock lock(mutex_);
            if (news_.size() < kMostNews) news_.push_back(std::move(e));
        }
        if (draining) {
            if ((!voice_.audible() && !voice_.speaking()) || now > drainEnd) return goodbyeAnd(drained, "Muse hung up");
            continue;
        }
        if (interrupt_.exchange(false) && protocol.ready()) {
            events.clear();
            const std::string cancel = protocol.interrupt(events);
            voice_.clear();
            gateUntil = 0;
            activity_ = now;
            {
                Lock lock(mutex_);
                info_.gated = false;
                mic_.insert(mic_.begin(), said_.begin(), said_.end());
                said_.clear();
            }
            if (!cancel.empty() && !send(cancel)) return step("the call was cut"), Outcome::Again;
        }
        if (!protocol.ready() || !taken) continue;
        if (voice_.audible()) {
            gateUntil = now + options_.outputLatency + options_.inputLatency + kSettle;
            activity_ = now;
        }
        if (!protocol.openTurns() && now - activity_ > options_.idle) return goodbyeAnd(End::Idle, "nobody speaks");

        const bool gated = protocol.held() || (options_.halfDuplex && now < gateUntil);
        block.clear();
        {
            Lock lock(mutex_);
            info_.gated = gated;
            info_.liveSeconds = now - readyAt;
            if (gated || silent_) {
                info_.dropped += silent_ ? 0 : mic_.size() / VoiceProtocol::kFrame;
                mic_.clear();
            } else {
                const size_t whole = mic_.size() / VoiceProtocol::kFrame * VoiceProtocol::kFrame;
                block.assign(mic_.begin(), mic_.begin() + long(whole));
                mic_.erase(mic_.begin(), mic_.begin() + long(whole));
            }
        }
        if (gated) {
            nextQuiet = now;
            continue;
        }
        const int64_t ms = int64_t(unixTime() * 1000);
        for (size_t at = 0; at < block.size(); at += VoiceProtocol::kFrame) {
            if (rms(&block[at], VoiceProtocol::kFrame) >= kHeard) {
                activity_ = lastWord = now;
                answered = false;
            }
            if (!send(VoiceProtocol::append(&block[at], VoiceProtocol::kFrame, ms))) return step("the call was cut"), Outcome::Again;
            lastMic = now;
            nextQuiet = now + kFrame;
            note([](Info& i) { i.sent++; });
        }
        // Muse's server tells by the silence that the user has finished: a microphone that is closed still sends it.
        if (now >= nextQuiet && (silent_ || now - lastMic > .25)) {
            if (!send(VoiceProtocol::append(silence.data(), silence.size(), ms))) return step("the call was cut"), Outcome::Again;
            nextQuiet = std::max(nextQuiet + kFrame, now - kFrame);
            note([](Info& i) { i.sent++, i.quiet++; });
        }
    }
}
}  // namespace mnx::muse
