// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

namespace mnx::diag {
enum class Status {
    Available,    // it ran here, now, and worked
    Unsupported,  // this machine or this version does not have it
    Pending,      // it may work, and nothing here has proved it
    Error,        // it was tried and failed
};
const char* statusId(Status status);

struct Item {
    std::string id;      // stable, for the log and the translations
    Status status;
    std::string detail;  // facts: numbers, names, result codes
};

class Report {
public:
    // The last one for an id stays.
    void set(const std::string& id, Status status, const std::string& detail = "");
    const Item* find(const std::string& id) const;
    const std::vector<Item>& items() const { return items_; }
    int count(Status status) const;
    std::string text() const;  // one line for each, for a file

private:
    std::vector<Item> items_;
};
}  // namespace mnx::diag
