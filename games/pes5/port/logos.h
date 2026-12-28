/*
 * The competitions' real logos, where PES 5's disc has made-up ones: in the menus, before a cup or a season, on the
 * Master League's walls, at the award ceremonies and, in relief, on a cup of the museum. Those of the Master League's
 * four leagues and of its divisions and cups are of the country whose name competitions.h gives them.
 *
 * The logos are their competitions': they are not here but in "logos.bin", in the folder that holds the memory card's,
 * made by games/pes5/tools/logos.py from the player's own pictures. One it does not have stays the disc's.
 */

#pragma once

#include "competitions.h"

#include "ps2host/mc2.h"

#include <filesystem>
#include <fstream>
#include <vector>

void F_001450F0(lifted::Context& c);        // puts picture $a0, just loaded, among those the game finds by number
void F_00140CC0(lifted::Context& c);        // the bytes one of the museum's cups needs beside its model, $a0, just loaded

namespace logos {

// As in the file, where its pixels and its palette follow, both as the disc's picture has them.
struct Head {
    u32 number;                             // the disc's picture it is for, or a model's first word
    u32 check;                              // the disc's pixels', where the number is not enough, or 0; a model's own
    u8 league, country, division, unused;   // the Master League's league, 4 the player's, 5 none; 0 or 1, 2 either
    u32 pixels, palette;                    // bytes
};
static_assert(sizeof(Head) == 20);

struct Logo { Head head; std::vector<u32> data; };

inline const std::vector<Logo>& Logos() {
    static const std::vector<Logo> logos = [] {
        namespace fs = std::filesystem;
        std::vector<Logo> read;
        const fs::path card = fs::u8path(ps2host::mc2::CardDirectory(0));
        std::ifstream file(fs::absolute(card).parent_path() / "logos.bin", std::ios::binary);
        for (Logo logo; file.read(reinterpret_cast<char*>(&logo.head), sizeof logo.head);) {
            if (logo.head.pixels > 512 * 512 || logo.head.palette > 1024) break;        // not one of ours
            logo.data.resize((logo.head.pixels + logo.head.palette) / 4);
            if (!file.read(reinterpret_cast<char*>(logo.data.data()), std::streamsize(logo.data.size() * 4))) break;
            read.push_back(logo);
        }
        return read;
    }();
    return logos;
}

// FNV-1a, 32 bits at a time.
inline u32 Check(u32 address, u32 bytes) {
    u32 check = 0x811C9DC5u;
    for (u32 i = 0; i < bytes; i += 4) check = (check ^ u32(generated::ReadU32(address + i))) * 0x01000193u;
    return check;
}

inline bool IsShown(const Head& logo, const competitions::Leagues& now) {
    if (logo.league > 4) return true;
    if (logo.league == 4 && now.division < 0) return false;                             // the career has not started
    const u32 league = logo.league == 4 ? now.ours : logo.league;
    const bool second = league == now.ours && now.division == 1;
    return now.country[league] == logo.country && (logo.division == 2 || logo.division == u8(second));
}

inline void Picture(lifted::Context& c) {
    using namespace generated;
    const u32 picture = u32(c.r[4]), number = u32(ReadU32(picture + 0x0C));
    const u32 pixels = picture + u32(ReadU16(picture + 0x10)), palette = picture + u32(ReadU16(picture + 0x12));
    const bool four_bits = ReadU8(picture + 0x19) == 0x14;
    const u32 size = u32(ReadU16(picture + 0x14)) * u32(ReadU16(picture + 0x16)) / (four_bits ? 2 : 1);
    for (const Logo& logo : Logos()) {
        if (logo.head.number != number || logo.head.pixels != size || logo.head.palette != (four_bits ? 64u : 1024u)) continue;
        if (logo.head.check && logo.head.check != Check(pixels, size)) continue;
        if (!IsShown(logo.head, competitions::LeaguesNow())) continue;
        for (u32 i = 0; i < size / 4; ++i) Write32(pixels + 4 * i, logo.data[i]);
        for (u32 i = size / 4; i < logo.data.size(); ++i) Write32(palette + 4 * i - size, logo.data[i]);
        break;
    }
    F_001450F0(c);
}

// The museum's cups are models, with their names in relief: one goes by its first word and its checksum, and takes no
// more room than the disc's.
inline void Cup(lifted::Context& c) {
    using namespace generated;
    const u32 model = u32(c.r[4]), size = u32(ReadU32(model + 0x2C));
    for (const Logo& logo : Logos()) {
        if (logo.head.number != u32(ReadU32(model)) || logo.head.pixels != size || logo.head.check != Check(model, size)) continue;
        for (u32 i = 0; i < logo.data.size(); ++i) Write32(model + 4 * i, logo.data[i]);
        break;
    }
    F_00140CC0(c);
}

} // namespace logos
