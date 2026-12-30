// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <functional>
#include <map>
#include <string>

#include "core/json.h"

namespace mnx::muse {
// What Muse may ask of this device. The names are MuseNX2's own; how they are declared and answered is the SDK's
// (protocols/DEVICE.md and link_client.py). Each one runs in the main thread.
class Commands {
public:
    // Fills the payload, or gives back why not.
    using Run = std::function<std::string(const cJSON* params, cJSON* payload)>;
    void add(const std::string& name, const std::string& description, const std::string& requiredJson, Run run, const std::string& optionalJson = "{}");
    // One that takes a while. It gives back why not, or nothing and later calls result() with the same id.
    using RunLater = std::function<std::string(const cJSON* params, const std::string& id)>;
    void addLater(const std::string& name, const std::string& description, const std::string& requiredJson, RunLater run, const std::string& optionalJson = "{}");
    // The link.result of a command: its payload, or an error.
    static std::string result(const std::string& id, Json payload, const std::string& error);
    void setGuide(const std::string& markdown) { guide_ = markdown; }
    // link.register's parameters, as JSON, without node_id.
    std::string describe(const std::string& displayName, const std::string& version) const;
    // From a link.invoke to its link.result. Empty when it has no id, or when the answer
    // comes later.
    std::string invoke(const std::string& json) const;

private:
    struct Entry {
        std::string description, required, optional;
        Run run;
        RunLater later;
    };
    std::map<std::string, Entry> list_;
    std::string guide_;
};
}  // namespace mnx::muse
