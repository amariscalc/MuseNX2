// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/envelope.h"

#include <algorithm>
#include <cctype>

namespace mnx::muse {
namespace {
void varint(Bytes& out, uint64_t v) {
    for (; v > 127; v >>= 7) out.push_back(uint8_t(v | 128));
    out.push_back(uint8_t(v));
}
void number(Bytes& out, int field, uint64_t v) {
    varint(out, uint64_t(field) << 3);
    varint(out, v);
}
template <class T>
void block(Bytes& out, int field, const T& data) {
    varint(out, uint64_t(field) << 3 | 2);
    varint(out, data.size());
    out.insert(out.end(), data.begin(), data.end());
}

struct Reader {
    const uint8_t *p, *end;
    bool ok = true;
    uint64_t varint() {
        uint64_t v = 0;
        for (int i = 0; i < 10; i++) {
            if (p == end || (i == 9 && *p & 0xfe)) break;
            const uint8_t b = *p++;
            v |= uint64_t(b & 127) << (7 * i);
            if (!(b & 128)) return v;
        }
        ok = false;
        return 0;
    }
    struct Field {
        int number, wire;
        uint64_t value;
        const uint8_t* data;
        size_t size;
        Bytes bytes() const { return Bytes(data, data + size); }
    };
    bool next(Field& f) {
        if (!ok || p == end) return false;
        const uint64_t key = varint();
        f = {int(key >> 3), int(key & 7), 0, p, 0};
        if (!f.number || key >> 3 > (1u << 29) - 1) ok = false;
        size_t skip = 0;
        if (f.wire == 0) f.value = varint();
        else if (f.wire == 2) f.size = skip = size_t(std::min<uint64_t>(varint(), SIZE_MAX / 2));
        else if (f.wire == 1) skip = 8;
        else if (f.wire == 5) skip = 4;
        else ok = false;
        if (!ok || skip > size_t(end - p)) return ok = false;
        f.data = p;
        p += skip;
        return true;
    }
};
Reader over(const uint8_t* data, size_t size) { return {data, data + size}; }

Bytes wrap(Service service, int64_t stream, int field, const Bytes& inner) {
    Bytes frame, out;
    if (stream) number(frame, 1, uint64_t(stream));
    block(frame, field, inner);
    if (service != Service::Daemon) number(out, 1, uint64_t(service));
    block(out, 2, frame);
    return out;
}
}  // namespace

Bytes encodeRequest(Service service, int64_t stream, const RequestOut& r) {
    Bytes b;
    block(b, 1, r.verb);
    block(b, 2, r.path);
    for (const auto& h : r.headers) {
        Bytes one;
        block(one, 1, h.first);
        if (!h.second.empty()) block(one, 2, h.second);
        block(b, 3, one);
    }
    if (!r.body.empty()) block(b, 4, r.body);
    if (r.end) number(b, 5, 1);
    return wrap(service, stream, 2, b);
}

Bytes encodeBody(Service service, int64_t stream, const Bytes& data, bool end) {
    Bytes b;
    if (!data.empty()) block(b, 1, data);
    if (end) number(b, 2, 1);
    return wrap(service, stream, 4, b);
}

Bytes encodeReset(Service service, int64_t stream) {
    Bytes b;
    number(b, 1, 1);  // cancelled
    return wrap(service, stream, 5, b);
}

bool decodeResponse(const Bytes& data, Frame& out) {
    out = {};
    Reader outer = over(data.data(), data.size());
    Reader::Field f, g;
    const uint8_t* inner = nullptr;
    size_t size = 0;
    while (outer.next(f))
        if (f.number == 1) {
            if (f.wire != 2) return false;
            inner = f.data;
            size = f.size;
        }
    if (!outer.ok || !size) return false;
    Reader frame = over(inner, size);
    while (frame.next(f)) {
        if (f.number == 1) {
            if (f.wire) return false;
            out.stream = int64_t(f.value);
        } else if (f.number >= 2 && f.number <= 5) {
            if (f.wire != 2 || f.number == 2) return false;  // a server sends no requests
            const int64_t stream = out.stream;
            out = {};
            out.stream = stream;
            out.kind = f.number == 3 ? Frame::Kind::Response : f.number == 4 ? Frame::Kind::Body : Frame::Kind::Reset;
            const int body = f.number == 3 ? 3 : 1, end = f.number == 3 ? 4 : 2;
            Reader value = over(f.data, f.size);
            while (value.next(g)) {
                if (out.kind == Frame::Kind::Reset) {
                    if (g.number == 1 && !g.wire) out.status = int(g.value);
                    if (g.number == 2 && g.wire == 2) out.reason.assign(g.data, g.data + g.size);
                } else if (out.kind == Frame::Kind::Response && g.number == 2) {
                    if (g.wire != 2) return false;
                    std::pair<std::string, std::string> one;
                    Reader pair = over(g.data, g.size);
                    Reader::Field h;
                    while (pair.next(h))
                        if (h.wire == 2 && (h.number == 1 || h.number == 2)) (h.number == 1 ? one.first : one.second).assign(h.data, h.data + h.size);
                    if (!pair.ok || out.headers.size() >= 64) return false;
                    out.headers.push_back(std::move(one));
                } else if (g.number == body) {
                    if (g.wire != 2) return false;
                    out.body = g.bytes();
                } else if (g.number == end) {
                    if (g.wire) return false;
                    out.end = g.value != 0;
                } else if (g.number == 1 && !g.wire) {
                    out.status = int(g.value);
                }
            }
            if (!value.ok) return false;
        }
    }
    return frame.ok;
}

std::string Frame::header(const std::string& name) const {
    for (const auto& h : headers) {
        bool same = h.first.size() == name.size();
        for (size_t i = 0; same && i < name.size(); i++) same = std::tolower(uint8_t(h.first[i])) == std::tolower(uint8_t(name[i]));
        if (same) return h.second;
    }
    return "";
}

std::vector<Bytes> split(const Bytes& message, int64_t id) {
    std::vector<Bytes> out;
    const size_t total = std::max<size_t>(1, (message.size() + kPiece - 1) / kPiece);
    if (total > kMostPieces) return out;
    for (size_t i = 0; i < total; i++) {
        Bytes one;
        if (id) number(one, 1, uint64_t(id));
        if (i) number(one, 2, i);
        number(one, 3, total);
        const auto from = message.begin() + long(i * kPiece), to = message.begin() + long(std::min(message.size(), (i + 1) * kPiece));
        if (from != to) block(one, 4, Bytes(from, to));
        out.push_back(std::move(one));
    }
    return out;
}

Assembler::Result Assembler::add(const Bytes& data, double now, Bytes& out) {
    if (bad_) return Result::Bad;
    bad_ = true;  // until it proves otherwise
    int64_t id = 0;
    uint64_t index = 0, total = 1;
    Bytes piece;
    Reader r = over(data.data(), data.size());
    Reader::Field f;
    while (r.next(f)) {
        if (f.number > 4) continue;
        if (f.wire != (f.number == 4 ? 2 : 0)) return Result::Bad;
        if (f.number == 1) id = int64_t(f.value);
        if (f.number == 2) index = f.value;
        if (f.number == 3) total = f.value;
        if (f.number == 4) piece = f.bytes();
    }
    if (!r.ok || !total || total > kMostPieces || index >= total || piece.size() > kPiece) return Result::Bad;
    for (auto i = pending_.begin(); i != pending_.end();) i = now - i->second.since > 60 ? pending_.erase(i) : std::next(i);
    auto it = pending_.find(id);
    if (it == pending_.end()) {
        if (pending_.size() >= kMostAssemblies) return Result::Bad;
        it = pending_.insert({id, {{}, uint32_t(total), 0, now}}).first;
    }
    Pending& p = it->second;
    p.bytes += piece.size();
    if (p.total != total || p.pieces.count(uint32_t(index)) || p.bytes > kMostMessage) return Result::Bad;
    p.pieces[uint32_t(index)] = std::move(piece);
    bad_ = false;
    if (p.pieces.size() < p.total) return Result::More;
    out.clear();
    for (auto& [n, b] : p.pieces) out.insert(out.end(), b.begin(), b.end());
    pending_.erase(it);
    return Result::Done;
}

Bytes JsonSplitter::pack(const std::string& json) {
    Bytes out;
    for (int i = 0; i < 4; i++) out.push_back(uint8_t(json.size() >> (8 * i)));
    out.insert(out.end(), json.begin(), json.end());
    return out;
}

bool JsonSplitter::add(const Bytes& data, std::vector<std::string>& out) {
    buffer_.insert(buffer_.end(), data.begin(), data.end());
    size_t at = 0;
    while (buffer_.size() - at >= 4) {
        const size_t size = size_t(buffer_[at]) | size_t(buffer_[at + 1]) << 8 | size_t(buffer_[at + 2]) << 16 | size_t(buffer_[at + 3]) << 24;
        if (size > kMost) return false;
        if (buffer_.size() - at - 4 < size) break;
        if (size) out.emplace_back(buffer_.begin() + long(at + 4), buffer_.begin() + long(at + 4 + size));  // 0: a keepalive
        at += 4 + size;
    }
    buffer_.erase(buffer_.begin(), buffer_.begin() + long(at));
    return true;
}
}  // namespace mnx::muse
