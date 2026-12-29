// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
// Thread-safe log to a file on the card (and stderr on a computer). Never log tokens or keys.
namespace mnx {
bool logOpen(const char* path);
void logClose();
void logf(const char* format, ...) __attribute__((format(printf, 1, 2)));
}  // namespace mnx
