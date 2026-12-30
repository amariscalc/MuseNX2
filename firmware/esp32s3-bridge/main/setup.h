// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>

#define LETTERS "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"  // 32: five bits each
#define CODE 16

extern char g_wifi[33], g_password[65], g_code[CODE + 1];

void setup_load(void);    // the settings from the board, and its code, made the first time
void setup_button(void);  // BOOT: held two seconds opens the setup page, held eight erases everything
bool setup_wanted(void);  // there is no Wi-Fi, or somebody has asked for the setup page
void setup_page(void);    // the board's own Wi-Fi with a page to choose the network. It ends in a restart
