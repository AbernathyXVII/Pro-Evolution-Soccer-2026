/*
 * The clubs PES 5 has no licence for, under their real names, three letters and crests, and the stadiums under their real
 * names. A name, a crest or a stadium's name the player gave in Edit stays, and nothing of a save changes: the game keeps
 * there only what the player gave.
 *
 * The crests are their clubs': they are not here but in "emblems.bin", in the folder that holds the memory card's, made
 * by games/pes5/tools/emblems.py from the player's own pictures. A club it does not have keeps the disc's emblem.
 */

#pragma once

#include "competitions.h"

#include "ps2host/mc2.h"

#include <filesystem>
#include <fstream>
#include <vector>

void F_0011FA10(lifted::Context& c);        // main
void F_00223420(lifted::Context& c);        // a stadium's name, $a0 which
void F_001D9170(lifted::Context& c);        // unpacks an emblem's, a flag's or an icon's picture, $a0 what is known of it
void F_00150900(lifted::Context& c);        // gives picture $a0 the pixels at $a1
void F_001507F0(lifted::Context& c);        // and its palette

namespace clubs {

struct Club { u32 team; const char* name; const char* letters; };
constexpr Club kClubs[] = {
    {0x41, "Aston Villa", "AVL"},
    {0x42, "Birmingham City", "BIR"},
    {0x43, "Blackburn Rovers", "BLB"},
    {0x44, "Bolton Wanderers", "BOL"},
    {0x45, "Charlton Athletic", "CHA"},
    {0x47, "Everton", "EVE"},
    {0x48, "Fulham", "FUL"},
    {0x49, "Liverpool", "LFC"},                             // LIV is Livorno
    {0x4A, "Manchester City", "MCI"},
    {0x4B, "Manchester United", "MUN"},
    {0x4C, "Middlesbrough", "MID"},
    {0x4D, "Newcastle United", "NEW"},
    {0x4E, "Portsmouth", "PFC"},                            // POR is FC Porto
    {0x4F, "Sunderland", "SUN"},
    {0x50, "Tottenham Hotspur", "TOT"},
    {0x51, "West Bromwich Albion", "WBA"},
    {0x52, "West Ham United", "WHU"},
    {0x53, "Wigan Athletic", "WIG"},
    {0x54, "AC Ajaccio", "ACA"},
    {0x55, "AS Monaco", "MON"},
    {0x56, "AJ Auxerre", "AUX"},
    {0x57, "Girondins de Bordeaux", "BOR"},
    {0x58, "Le Mans", "LEM"},
    {0x59, "RC Lens", "LEN"},
    {0x5A, "Olympique Lyonnais", "LYO"},
    {0x5B, "FC Metz", "MET"},
    {0x5C, "AS Nancy", "NCY"},
    {0x5D, "FC Nantes", "NTE"},
    {0x5E, "OGC Nice", "NIC"},
    {0x5F, "Olympique de Marseille", "MAR"},
    {0x60, "Paris Saint-Germain", "PSG"},
    {0x61, "Lille OSC", "LIL"},
    {0x62, "Stade Rennais", "REN"},
    {0x63, u8"AS Saint-\u00C9tienne", "STE"},
    {0x64, "FC Sochaux", "SOC"},
    {0x65, "RC Strasbourg", "STR"},
    {0x66, "Toulouse FC", "TOU"},
    {0x67, "ES Troyes AC", "TRO"},
    {0x68, u8"1. FC K\u00F6ln", "KOE"},
    {0x69, "Arminia Bielefeld", "DSC"},
    {0x6A, "Bayer Leverkusen", "B04"},
    {0x6B, u8"Bayern M\u00FCnchen", "FCB"},
    {0x6C, "Borussia Dortmund", "BVB"},
    {0x6D, u8"Borussia M\u00F6nchengladbach", "BMG"},
    {0x6E, "MSV Duisburg", "MSV"},
    {0x6F, "Eintracht Frankfurt", "SGE"},
    {0x70, "Hamburger SV", "HSV"},
    {0x71, "Hannover 96", "H96"},
    {0x72, "Hertha BSC", "BSC"},
    {0x73, "1. FC Kaiserslautern", "FCK"},
    {0x74, "Mainz 05", "M05"},
    {0x75, u8"1. FC N\u00FCrnberg", "FCN"},
    {0x76, "Schalke 04", "S04"},
    {0x77, "VfB Stuttgart", "VFB"},
    {0x78, "VfL Wolfsburg", "WOB"},
    {0x79, "Werder Bremen", "SVW"},
    {0x7D, "Cagliari", "CAG"},
    {0xB4, "Benfica", "BEN"},
    {0xB5, "Besiktas", "BJK"},
    {0xB9, "Club Brugge", "BRU"},
    {0xBC, u8"Fenerbah\u00E7e", "FEN"},
    {0xBE, "Lokomotiv Moscow", "LOK"},
    {0xBF, "Olympiacos", "OLY"},
    {0xC0, "Panathinaikos", "PAO"},
    {0xC3, "Anderlecht", "AND"},
    {0xC4, "Shakhtar Donetsk", "SHK"},
    {0xC5, "Sparta Praha", "SPP"},                          // SPA is Sparta Rotterdam
    {0xC6, "Sporting CP", "SCP"},
    {0xC7, u8"S\u00E3o Paulo", "SAO"},
};

// The letters of the licensed clubs.
constexpr const char* kTaken[] = {
    "ASN", "CLS", "ACM", "ASR", "ASC", "CHI", "EMP", "FIO", "INT", "JUV", "LAZ", "LEC", "LIV", "MES", "PAL", "PAR", "REG",
    "SAM", "SIE", "TRE", "UDI", "ADO", "AJA", "AZ", "GRO", "TWE", "UTR", "FEY", "HER", "NAC", "NEC", "PSV", "RBC", "RKC",
    "RJC", "HEE", "SPA", "VIT", "WIL", "AVS", "OSA", "ATH", "ATL", "CDZ", "CLT", "BAR", "GET", "MAG", "BET", "RMA", "RAC",
    "RSO", "ZAR", "DEP", "ESP", "MAL", "SEV", "VAL", "VIL", "CTC", "DJU", "KEV", "KNH", "POR", "GTS", "RAN", "RBG",
};

// Each club once and in the table's order, its letters three - the game copies four bytes - and no other club's. Its name
// in the letters the game's font has, up to U+00FF.
constexpr bool Sound() {
    const auto same = [](const char* a, const char* b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2]; };
    for (std::size_t i = 0; i < std::size(kClubs); ++i) {
        if (!kClubs[i].letters[0] || !kClubs[i].letters[1] || !kClubs[i].letters[2] || kClubs[i].letters[3]) return false;
        if (i && kClubs[i].team <= kClubs[i - 1].team) return false;
        for (const char* c = kClubs[i].name; *c; ++c)
            if (static_cast<unsigned char>(*c) > 0xC3) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (same(kClubs[i].letters, kClubs[j].letters)) return false;
        for (const char* letters : kTaken)
            if (same(kClubs[i].letters, letters)) return false;
    }
    return true;
}
static_assert(std::size(kClubs) == 69 && Sound());

// By the game's numbers. The others are the disc's own: real already (San Siro, Highbury), or nowhere in particular.
constexpr const char* kStadiums[35] = {
    nullptr, nullptr, "Camp Nou", nullptr, "Amsterdam ArenA", u8"Olympiastadion M\u00FCnchen", "Stade Louis II",
    "Old Trafford", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "Anfield", "Parc des Princes",
    u8"Stade V\u00E9lodrome", "Westfalenstadion", u8"R\u00E5sunda", "St James' Park", "De Kuip", nullptr, nullptr,
    "Olympiastadion Berlin", "Riazor", "Mestalla", "Sapporo Dome", "Kashima Soccer Stadium", "Nissan Stadium",
    "Nagai Stadium", "National Stadium", "Oita Stadium", "Saitama Stadium 2002",
};

// `text` where the game can read it, kept by `number` (no text of the disc has so high a one).
inline u32 Text(u32 number, const char* text) {
    const u32 entry = competitions::Entry(number, text, 0, 0);
    return entry ? entry + 12 : 0;
}

// The table of the teams, 16 bytes each, begins with its name and its letters: ours go in before the game starts.
inline void Main(lifted::Context& c) {
    for (const Club& club : kClubs) {
        const u32 row = 0x003A6D80u + 16 * club.team;
        const u32 name = Text(0x10000000u + club.team, club.name), letters = Text(0x20000000u + club.team, club.letters);
        if (!name || !letters) break;
        generated::Write32(row, name);
        generated::Write32(row + 4, letters);
    }
    F_0011FA10(c);
}

// The 35 names, 61 bytes each, and after them which of them the player gave. Edit's "default name" (its call returns to
// 0x00B2F924) writes the disc's back where this says the name is: that must be the game's own place for it.
inline void StadiumName(lifted::Context& c) {
    const u32 stadium = u32(c.r[4]), asker = u32(c.r[31]);
    F_00223420(c);
    const u32 name = u32(c.r[2]);
    if (stadium >= std::size(kStadiums) || asker == 0x00B2F924u || !kStadiums[stadium]) return;
    if (generated::ReadU8(name - 61 * stadium + 61 * 35 + stadium)) return;
    if (const u32 real = Text(0x30000000u + stadium, kStadiums[stadium])) c.r[2] = real;
}

// A club's crest in the game's two sizes, 8 bits a pixel, with the palettes as the GS keeps them.
struct Crest { u32 team; u8 large[64 * 64]; u32 large_palette[256]; u8 small[32 * 32]; u32 small_palette[256]; };
static_assert(sizeof(Crest) == 4 + 4096 + 1024 + 1024 + 1024);

inline const std::vector<Crest>& Crests() {
    static const std::vector<Crest> crests = [] {
        namespace fs = std::filesystem;
        std::vector<Crest> read;
        const fs::path card = fs::u8path(ps2host::mc2::CardDirectory(0));
        std::ifstream file(fs::absolute(card).parent_path() / "emblems.bin", std::ios::binary);
        for (Crest crest; file.read(reinterpret_cast<char*>(&crest), sizeof crest);) read.push_back(crest);
        return read;
    }();
    return crests;
}

// The emblem the game has just unpacked, of a club of ours: its crest over it, as the game itself gives a picture its own.
inline void Emblem(lifted::Context& c) {
    using namespace generated;
    constexpr u32 kPixels = 0x70000000u, kPalette = 0x70001000u;        // the scratchpad, where the game unpacks them
    const u32 emblem = u32(c.r[4]);
    F_001D9170(c);
    const u32 size = u32(ReadU32(emblem + 0x10));                       // 1: 32x32, 2: 64x64
    if (ReadU8(emblem + 0x28) != 1 || size - 1 > 1) return;             // not a club's
    const u32 team = 0x40 + u32(ReadU32(emblem + 0x14)), picture = u32(ReadU32(u32(ReadU32(emblem + 0x18)) + 0x10));
    for (const Crest& crest : Crests()) {
        if (crest.team != team) continue;
        const u8* pixels = size == 2 ? crest.large : crest.small;
        const u32* palette = size == 2 ? crest.large_palette : crest.small_palette;
        for (u32 i = 0; i < (size == 2 ? sizeof crest.large : sizeof crest.small); ++i) Write8(kPixels + i, pixels[i]);
        for (u32 i = 0; i < 256; ++i) Write32(kPalette + 4 * i, palette[i]);
        c.r[4] = picture;
        c.r[5] = kPixels;
        F_00150900(c);
        c.r[4] = picture;
        c.r[5] = kPalette;
        F_001507F0(c);
        return;
    }
}

}  // namespace clubs
