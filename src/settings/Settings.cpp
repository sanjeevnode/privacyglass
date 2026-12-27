#include "settings/Settings.h"

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#else
#include <glib.h>
#endif

#include <filesystem>
#include <fstream>
#include <string>

namespace {

// Empty when the location cannot be determined.
std::filesystem::path SettingsDir() {
#ifdef _WIN32
    PWSTR roaming = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)))
        return {};
    std::filesystem::path dir(roaming);
    CoTaskMemFree(roaming);
    return dir / L"PrivacyGlass";
#else
    return std::filesystem::path(g_get_user_config_dir()) / "privacyglass";
#endif
}

// Finds "key": true|false. Absent key leaves the default untouched, so adding a
// field later does not invalidate an existing file.
void ReadBool(const std::string& json, const char* key, bool& out) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t p = json.find(needle);
    if (p == std::string::npos) return;
    p = json.find(':', p + needle.size());
    if (p == std::string::npos) return;

    // Skip whitespace, then look at the first meaningful character.
    while (++p < json.size() && (json[p] == ' ' || json[p] == '\t')) {}
    if (json.compare(p, 4, "true") == 0)  { out = true;  return; }
    if (json.compare(p, 5, "false") == 0) { out = false; return; }
}

// Finds "key": <number>. Absent key leaves the default untouched.
void ReadUInt(const std::string& json, const char* key, unsigned& out) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t p = json.find(needle);
    if (p == std::string::npos) return;
    p = json.find(':', p + needle.size());
    if (p == std::string::npos) return;

    while (++p < json.size() && (json[p] == ' ' || json[p] == '\t')) {}
    unsigned v = 0;
    bool any = false;
    while (p < json.size() && json[p] >= '0' && json[p] <= '9') {
        if (v < 100000000) v = v * 10 + static_cast<unsigned>(json[p] - '0');
        any = true;
        ++p;
    }
    if (any) out = v;
}

}  // namespace

PrivacyManager::State Settings::Load() {
    PrivacyManager::State s;   // defaults: everything on, hover reveal on

    const std::filesystem::path dir = SettingsDir();
    if (dir.empty()) return s;

    std::ifstream f(dir / "settings.json", std::ios::binary);
    if (!f) return s;   // first run

    // Cap the read: this file should be a few hundred bytes, and a corrupt or
    // hostile one must not make us allocate wildly.
    std::string buf(64 * 1024, '\0');
    f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    buf.resize(static_cast<size_t>(f.gcount()));

    ReadBool(buf, "privacyOn",   s.on);
    ReadBool(buf, "names",       s.names);
    ReadBool(buf, "messages",    s.messages);
    ReadBool(buf, "pictures",    s.pictures);
    ReadBool(buf, "previews",    s.previews);
    ReadBool(buf, "hoverReveal", s.hoverReveal);
    ReadUInt(buf, "hotkeyMods",  s.hotkeyMods);
    ReadUInt(buf, "hotkeyVk",    s.hotkeyVk);
    return s;
}

void Settings::Save(const PrivacyManager::State& s) {
    const std::filesystem::path dir = SettingsDir();
    if (dir.empty()) return;
    std::error_code ignored;   // fine if it already exists
    std::filesystem::create_directories(dir, ignored);

    auto b = [](bool v) { return v ? "true" : "false"; };
    std::string json;
    json += "{\n";
    json += "  \"privacyOn\":   "; json += b(s.on);          json += ",\n";
    json += "  \"names\":       "; json += b(s.names);       json += ",\n";
    json += "  \"messages\":    "; json += b(s.messages);    json += ",\n";
    json += "  \"pictures\":    "; json += b(s.pictures);    json += ",\n";
    json += "  \"previews\":    "; json += b(s.previews);    json += ",\n";
    json += "  \"hoverReveal\": "; json += b(s.hoverReveal); json += ",\n";
    json += "  \"hotkeyMods\":  "; json += std::to_string(s.hotkeyMods); json += ",\n";
    json += "  \"hotkeyVk\":    "; json += std::to_string(s.hotkeyVk);   json += "\n";
    json += "}\n";

    // Best-effort only: a failed open or write is deliberately ignored.
    std::ofstream(dir / "settings.json", std::ios::binary | std::ios::trunc) << json;
}
