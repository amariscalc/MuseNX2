// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <memory>
#include <string>

#include "cJSON.h"

namespace mnx {
struct JsonDelete {
    void operator()(cJSON* j) const { cJSON_Delete(j); }
};
using Json = std::unique_ptr<cJSON, JsonDelete>;

inline Json parseJson(const std::string& s) { return Json(cJSON_ParseWithLength(s.data(), s.size())); }
inline Json newObject() { return Json(cJSON_CreateObject()); }
inline std::string text(const cJSON* j) {
    char* s = cJSON_PrintUnformatted(j);
    std::string out = s ? s : "";
    cJSON_free(s);
    return out;
}
inline std::string str(const cJSON* j, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(j, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}
inline double num(const cJSON* j, const char* key, double fallback = 0) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(j, key);
    return cJSON_IsNumber(v) ? v->valuedouble : fallback;
}
}  // namespace mnx
