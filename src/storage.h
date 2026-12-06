#pragma once
#include <windows.h>
#include "timer.h"

enum class Theme : unsigned { system, light, dark };
struct Settings {
    unsigned minutes = 45;
    Millis remaining = 0; // Zero represents first launch.
    std::uint64_t available = 0;
    Theme theme = Theme::system;
    bool sound = true;
    POINT position{CW_USEDEFAULT, CW_USEDEFAULT};
};
Settings loadSettings();
bool saveSettings(const Settings& value);
