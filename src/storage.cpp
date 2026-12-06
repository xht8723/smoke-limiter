#include "storage.h"
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
static fs::path statePath() {
    wchar_t base[32768];
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", base, ARRAYSIZE(base));
    if (!length || length >= ARRAYSIZE(base)) return {};
    return fs::path(base) / L"SmokeLimiter" / L"state.txt";
}

Settings loadSettings() {
    Settings s;
    std::ifstream in(statePath());
    std::string version;
    unsigned theme, sound;
    if (!(in >> version >> s.minutes >> s.remaining >> s.available >> theme >> sound
             >> s.position.x >> s.position.y) || version != "v1" || s.minutes < 1 ||
        s.minutes > 1440 || s.remaining > minute * s.minutes || theme > 2 || sound > 1)
        return {};
    s.theme = static_cast<Theme>(theme);
    s.sound = sound != 0;
    return s;
}

bool saveSettings(const Settings& s) {
    const auto file = statePath();
    if (file.empty()) return false;
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (error) return false;
    auto temp = file;
    temp += L".tmp";
    std::ofstream out(temp, std::ios::trunc);
    out << "v1 " << s.minutes << ' ' << s.remaining << ' ' << s.available << ' '
        << static_cast<unsigned>(s.theme) << ' ' << s.sound << ' '
        << s.position.x << ' ' << s.position.y << '\n';
    out.close();
    return out && MoveFileExW(temp.c_str(), file.c_str(),
                              MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
