// MuseNX2 — SPDX-License-Identifier: MIT
#include "diagnostics/report.h"

namespace mnx::diag {
const char* statusId(Status status) {
    static const char* const ids[] = {"available", "unsupported", "pending", "error"};
    return ids[size_t(status)];
}

void Report::set(const std::string& id, Status status, const std::string& detail) {
    for (Item& item : items_)
        if (item.id == id) {
            item = {id, status, detail};
            return;
        }
    items_.push_back({id, status, detail});
}

const Item* Report::find(const std::string& id) const {
    for (const Item& item : items_)
        if (item.id == id) return &item;
    return nullptr;
}

int Report::count(Status status) const {
    int n = 0;
    for (const Item& item : items_) n += item.status == status;
    return n;
}

std::string Report::text() const {
    std::string s;
    for (const Item& item : items_) s += item.id + ": " + statusId(item.status) + (item.detail.empty() ? "" : " | " + item.detail) + "\n";
    return s;
}
}  // namespace mnx::diag
