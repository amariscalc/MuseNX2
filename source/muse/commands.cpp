// MuseNX2 — SPDX-License-Identifier: MIT
#include "muse/commands.h"

namespace mnx::muse {
void Commands::add(const std::string& name, const std::string& description, const std::string& required, Run run, const std::string& optional) {
    list_[name] = {description, required, optional, std::move(run), {}};
}

void Commands::addLater(const std::string& name, const std::string& description, const std::string& required, RunLater run, const std::string& optional) {
    list_[name] = {description, required, optional, {}, std::move(run)};
}

std::string Commands::result(const std::string& id, Json payload, const std::string& error) {
    Json out = newObject();
    cJSON_AddStringToObject(out.get(), "method", "link.result");
    cJSON_AddStringToObject(out.get(), "id", id.c_str());
    cJSON_AddBoolToObject(out.get(), "ok", error.empty());
    if (error.empty()) cJSON_AddItemToObject(out.get(), "payload", payload ? payload.release() : cJSON_CreateObject());
    else cJSON_AddStringToObject(out.get(), "error", error.c_str());
    return text(out.get());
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
    auto one = [&](const std::string& name, const std::string& description, const std::string& required, const std::string& optional) {
        cJSON* c = cJSON_AddObjectToObject(commands, name.c_str());
        cJSON_AddStringToObject(c, "description", description.c_str());
        Json r = parseJson(required);
        cJSON_AddItemToObject(c, "required", r ? r.release() : cJSON_CreateObject());
        Json o = parseJson(optional);
        cJSON_AddItemToObject(c, "optional", o ? o.release() : cJSON_CreateObject());
    };
    for (const auto& [name, e] : list_) one(name, e.description, e.required, e.optional);
    if (!guide_.empty()) one("device.guide", "This device's usage guide (Markdown): what it is, its controls and limits.", "{}", "{}");
    return text(o);
}

std::string Commands::invoke(const std::string& json) const {
    Json in = parseJson(json);
    const std::string id = str(in.get(), "id"), name = str(in.get(), "command");
    if (id.empty()) return "";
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
        if (error.empty() && it->second.later) {
            error = it->second.later(params, id);
            if (error.empty()) return "";
        } else if (error.empty()) {
            error = it->second.run(params, payload.get());
        }
    }
    return result(id, std::move(payload), error);
}
}  // namespace mnx::muse
