// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <map>
#include <string>
#include <vector>

#include "core/clock.h"

namespace mnx::muse {
class WifiTransport;

// Muse's own look, which its owner chose, for this device: the Gadget API gives it to a paired one (GET
// /api/gadget/identity: a picture, and videos for idle, waking and working), as MuseRooms and the SDK's ESP32 firmware
// ask for it. It is kept only on this card, as the character "muse", and it goes when the pairing is forgotten.
// Nothing of it comes with MuseNX2: it belongs to Meta.
class AvatarSync {
public:
    AvatarSync(std::string folder, const Clock& clock) : folder_(std::move(folder)), clock_(clock) {}

    // `link` may be null. True when the character has changed (or gone) and has to be loaded again.
    bool update(WifiTransport* link, bool open, bool paired);
    bool took(const std::string& id) const { return id.rfind("avatar:", 0) == 0; }
    bool done(const std::string& id, const std::string& to, const std::string& error, const std::string& tag = "");  // the end of a copy; true: as above
    void again() { next_ = 0; }  // look now
    void forget();
    const std::string& state() const { return state_; }  // for the screen and the diagnostics
    bool busy() const { return busy_; }
    int kept() const { return kept_; }  // files that had not changed, and were not copied again

    struct Piece {
        std::string kind, path;
        std::string dark;  // the same on black, when it offers it
    };
    // What the identity offers. False when it is not right. `revision` tells one look from another.
    static bool parse(const std::string& json, std::string& revision, std::vector<Piece>& pieces);

private:
    bool commit();
    void choose();  // on white or on black: where the character is told better from what is behind it
    std::string saved() const;
    const std::string folder_;
    const Clock& clock_;
    std::string revision_, state_ = "waits";
    std::vector<Piece> left_, all_;
    std::map<std::string, std::string> tags_, had_;  // path -> ETag: those of this copy, and those of the one that is kept
    void tags(const std::string& folder, bool write);
    int kept_ = 0;
    double next_ = 0;
    bool busy_ = false, reading_ = false, wasPaired_ = false;
    int tries_ = 0;
};
}  // namespace mnx::muse
