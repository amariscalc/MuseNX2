// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/commands.h"

namespace mnx::muse {
void Commands::add(const std::string& name, const std::string& description, const std::string& required, Run run) {
    list_[name] = {description, required, std::move(run)};
}

std::string Commands::describe(const std::string& display, const std::string& version) const {
    Json j = newObject();
    cJSON* o = j.get();
    cJSON_AddStringToObject(o, "display_name", display.c_str());
    cJSON_AddStringToObject(o, "platform", "nintendo-switch-2");
    cJSON_AddStringToObject(o, "version", version.c_str());
    cJSON_AddStringToObject(o, "device_family", "gadget");
    cJSON_AddStringToObject(o, "model_id", "musenx2");
    cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "metadata"), "model_name", "MuseNX2");
    cJSON_AddBoolToObject(o, "is_wakeup_supported", false);
    cJSON* commands = cJSON_AddObjectToObject(o, "commands_v2");
    auto one = [&](const std::string& name, const std::string& description, const std::string& required) {
        cJSON* c = cJSON_AddObjectToObject(commands, name.c_str());
        cJSON_AddStringToObject(c, "description", description.c_str());
        Json r = parseJson(required);
        cJSON_AddItemToObject(c, "required", r ? r.release() : cJSON_CreateObject());
        cJSON_AddObjectToObject(c, "optional");
    };
    for (const auto& [name, e] : list_) one(name, e.description, e.required);
    if (!guide_.empty()) one("device.guide", "This device's usage guide (Markdown): what it is, its controls and limits.", "{}");
    return text(o);
}

std::string Commands::invoke(const std::string& json) const {
    Json in = parseJson(json), out = newObject();
    const std::string id = str(in.get(), "id"), name = str(in.get(), "command");
    if (id.empty()) return "";
    cJSON_AddStringToObject(out.get(), "method", "link.result");
    cJSON_AddStringToObject(out.get(), "id", id.c_str());
    Json payload = newObject();
    std::string error;
    auto it = list_.find(name);
    if (name == "device.guide" && !guide_.empty()) {
        cJSON_AddStringToObject(payload.get(), "format", "markdown");
        cJSON_AddStringToObject(payload.get(), "guide", guide_.c_str());
    } else if (it == list_.end()) {
        error = "unknown command";
    } else {
        const cJSON* params = cJSON_GetObjectItemCaseSensitive(in.get(), "params");
        Json required = parseJson(it->second.required);
        const cJSON* p;
        cJSON_ArrayForEach(p, required.get()) if (!cJSON_GetObjectItemCaseSensitive(params, p->string)) error = std::string(p->string) + " is required";
        if (error.empty()) error = it->second.run(params, payload.get());
    }
    cJSON_AddBoolToObject(out.get(), "ok", error.empty());
    if (error.empty()) cJSON_AddItemToObject(out.get(), "payload", payload.release());
    else cJSON_AddStringToObject(out.get(), "error", error.c_str());
    return text(out.get());
}
}  // namespace mnx::muse
