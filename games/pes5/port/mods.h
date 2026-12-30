/*
 * Mods: the folders in "mods", in the folder that holds the memory card's. Each is a row of the settings panel's page
 * Mods, off until the player turns it on there; that starts the game again, so what a mod has is read once. It may have
 * the clubs' crests (clubs.h), the competitions' logos (logos.h) and, in "textures", a picture for any texture of the
 * game's, by the name PCSX2 gives that one (ps2host/texture_pack.h).
 */

#pragma once

#include "ps2host/mc2.h"
#include "ps2host/run.h"
#include "ps2host/settings.h"
#include "ps2host/texture_pack.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace mods {

// The folders of the mods that are on, by name: of what two of them have, the first one's is taken.
inline std::vector<std::filesystem::path> g_on;

// Before the game starts.
inline void Find() {
    namespace fs = std::filesystem;
    static bool found = false;
    const fs::path card = fs::u8path(ps2host::mc2::CardDirectory(0));
    if (found || card.empty()) return;                          // no card yet: it is the launcher looking at a disc
    found = true;
    std::vector<fs::path> folders;
    std::error_code none;
    for (const auto& entry : fs::directory_iterator(fs::absolute(card).parent_path() / "mods", none))
        if (entry.is_directory(none)) folders.push_back(entry.path());
    std::sort(folders.begin(), folders.end());
    std::vector<ps2host::PortOption> rows;
    for (const fs::path& folder : folders) {
        const std::string name = folder.filename().u8string();
        std::string key = "mod." + name;
        std::replace(key.begin(), key.end(), '=', '-');         // which ends a key in pc_settings.ini
        if (ps2host::SettingOn(key)) {
            g_on.push_back(folder);
            std::fprintf(stderr, "[mods] on: %s\n", name.c_str());
        }
        rows.push_back({"Mods", name, "The game restarts when a mod is turned on or off", {"OFF", "ON"},
                        [key] { return int(ps2host::SettingOn(key)); },
                        [key](int on) { ps2host::SetSettingOn(key, on != 0); }, false, true});
    }
    for (auto folder = g_on.rbegin(); folder != g_on.rend(); ++folder)      // the last one given is the one drawn
        for (const auto& file : fs::directory_iterator(*folder / "textures", none))
            ps2host::texture_pack::SetOverride(file.path().stem().u8string(), file.path());
    if (rows.empty())
        rows.push_back({"Mods", "Installed", "A mod is a folder inside 'mods', beside the game", {"NO MODS"},
                        [] { return 0; }, [](int) {}});
    ps2host::AddPortOptions(rows);
}

}  // namespace mods
