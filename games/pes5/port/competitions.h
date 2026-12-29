/*
 * The competitions under their real names. PES 5's disc has made-up ones: "England League", "WEFA Championships", the
 * Master League's "League A Division 2". Each becomes the real one as the game looks its text up, in headings, lists and
 * sentences alike: nothing of the game's memory or of a save changes, and a name the player gave in Edit stays, for the
 * game looks no text up then.
 *
 * The Master League's four leagues hold whatever clubs the career gave them (League A is Italy's in one career, Spain's
 * in another), so each goes by the country most of its clubs are from.
 */

#pragma once

#include "ps2host/host.h"
#include "ps2host/memory.h"
#include "ps2rt/lifted.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <string>
#include <utility>

void F_001C7508(lifted::Context& c);        // sprintf
void F_001EFB10(lifted::Context& c);        // a text's entry: $a0 the file it is in, $a1 its group << 16 | number

namespace competitions {

// The first division, the second and the cup: England's, France's, Germany's, Italy's, the Netherlands' and Spain's, the
// order the clubs are numbered in. Those from 0xB4 on are of other countries.
constexpr int kCountries = 6;
constexpr const char* kReal[kCountries][3] = {
    {"Premier League", "Championship", "FA Cup"},   {"Ligue 1", "Ligue 2", "Coupe de France"},
    {"Bundesliga", "2. Bundesliga", "DFB-Pokal"},   {"Serie A", "Serie B", "Coppa Italia"},
    {"Eredivisie", "Eerste Divisie", "KNVB Beker"}, {"LaLiga", "LaLiga 2", "Copa del Rey"},
};
constexpr u32 kFirstClub[kCountries + 1] = {0x40, 0x54, 0x68, 0x7A, 0x8E, 0xA0, 0xB4};

using Clubs = std::array<std::array<int, kCountries>, 4>;      // how many each league has of each country

// Which country's each of the four leagues is: no country twice, and -1 for a league with none left to be.
constexpr std::array<int, 4> Countries(Clubs clubs) {
    std::array<int, 4> country{-1, -1, -1, -1};
    for (int n = 0; n < 4; ++n) {
        int league = 0, most = 0;
        for (int l = 0; l < 4; ++l)
            for (int k = 0; k < kCountries; ++k)
                if (clubs[l][k] > clubs[league][most]) { league = l; most = k; }
        if (clubs[league][most] == 0) break;
        country[league] = most;
        for (int k = 0; k < kCountries; ++k) clubs[league][k] = 0;
        for (int l = 0; l < 4; ++l) clubs[l][most] = 0;
    }
    return country;
}

// A new career's: Spain's; nine German clubs and seven Dutch; five French among other countries'; England's.
constexpr Clubs kNewCareer{{{0, 0, 0, 0, 0, 16}, {0, 0, 9, 0, 7, 0}, {0, 5, 0, 0, 0, 0}, {16, 0, 0, 0, 0, 0}}};
static_assert(Countries(kNewCareer)[0] == 5 && Countries(kNewCareer)[1] == 2 && Countries(kNewCareer)[2] == 1 &&
              Countries(kNewCareer)[3] == 0);
// Italy's twice over: the league with more of its clubs has the name, the other its next. One with no club of the six: none.
constexpr Clubs kSwapped{{{0, 0, 0, 7, 0, 0}, {0, 2, 0, 12, 0, 0}, {0, 0, 0, 0, 0, 0}, {0, 0, 0, 3, 1, 0}}};
static_assert(Countries(kSwapped)[0] == -1 && Countries(kSwapped)[1] == 3 && Countries(kSwapped)[2] == -1 &&
              Countries(kSwapped)[3] == 4);

struct Leagues {
    std::array<int, 4> country{-1, -1, -1, -1};
    u32 ours = 0;                                   // the player's league
    int division = -1;                              // and division there, 0 or 1; -1 until the career starts
};

inline Leagues LeaguesNow() {
    using namespace generated;
    Leagues now;
    const u32 career = u32(ReadU32(0x003ADA48u)), setup = u32(ReadU32(0x003B0D14u));    // the screens that prepare one
    if (ReadU32(0x0055CE4Cu) != 4 || !(setup || career)) return now;                    // 4: the Master League
    now.ours = u32(ReadU8(setup ? setup + 0x5EB : career + 0x18ADA)) & 3;
    if (!setup) now.division = int(ReadU8(career + 0x18ADB)) & 1;
    Clubs clubs{};
    for (u32 team = 0; team < 72; ++team) {         // sixteen a league, then the eight of our second division
        const u32 club = u32(setup ? ReadU16(setup + 0x5FC + 2 * team) : ReadU16(career + 0x43A10 + 0x55C * team));
        for (int k = 0; k < kCountries; ++k)
            if (club >= kFirstClub[k] && club < kFirstClub[k + 1]) ++clubs[team < 64 ? team / 16 : now.ours][k];
    }
    now.country = Countries(clubs);
    return now;
}

constexpr u32 kLeagueA = 0x660065;                  // to League D

// "Division 1", "Division 2" and their cups, and those that end the season's news ("Final results: D1 Cup").
constexpr u32 kParts[4][8] = {
    {0x190065, 0x0C0046, 0x360005, 0x1E004C},
    {0x190067, 0x0C0047, 0x360006, 0x1E004D},
    {0x66008D, 0x190069, 0x19006A, 0x19007C, 0x0C0048, 0x360007, 0x1E0048, 0x1E0050},
    {0x66008E, 0x19006B, 0x19006C, 0x19007D, 0x0C0049, 0x360008, 0x1E0049, 0x1E0051},
};

inline int PartOf(u32 number) {
    for (int part = 0; part < 4; ++part)
        for (u32 text : kParts[part])
            if (text && text == number) return part;
    return -1;
}

inline std::string PartName(int country, int part) {
    const char* const(&real)[3] = kReal[country];
    return part < 3 ? real[part] : std::string(real[2]) + " (" + real[1] + ")";     // the second division has none
}

struct Name { const char* real; u32 texts[4]; const char* italian = nullptr; };         // where Italian says it its own way
constexpr Name kNames[] = {
    {"FA Cup", {0x660086}},                 {"Coupe de France", {0x660087}},
    {"DFB-Pokal", {0x660088}},              {"Coppa Italia", {0x660083}},
    {"KNVB Beker", {0x660085}},             {"Copa del Rey", {0x660084}},
    {"World Cup", {0x660001, 0x0C004C}, "Coppa del Mondo"},
    {"UEFA EURO", {0x660002, 0x0C004D}},
    {"Africa Cup of Nations", {0x660003, 0x0C004E}, "Coppa d'Africa"},
    {u8"Copa Am\u00E9rica", {0x660004, 0x0C004F}},
    {"Asian Cup", {0x660034, 0x660005, 0x0C0050}, "Coppa d'Asia"},
    {"Champions League", {0x660046, 0x190075, 0x0C004A, 0x360009}},
    {"Europa League", {0x660045, 0x190076, 0x0C004B, 0x36000A}},
};

// In the sentences: the Italian and the English ones by name, the longer first where one holds the other. The Italian
// names change gender, so with their articles. The other languages' keep their own words for the two European cups,
// which decline and take articles, under the association's real name.
constexpr std::pair<const char*, const char*> kPhrases[] = {
    {"l'International Cup", "la Coppa del Mondo"},
    {"Coppa Internazionale", "Coppa del Mondo"},
    {"della Coppa Europea", "di UEFA EURO"},
    {"Coppa Europea", "UEFA EURO"},
    {"Coppa Africana", "Coppa d'Africa"},
    {"Coppa d'America", u8"Copa Am\u00E9rica"},
    {"Coppa Americana", u8"Copa Am\u00E9rica"},
    {"Coppa Asia-Oceania", "Coppa d'Asia"},
    {"Coppa Asiatica", "Coppa d'Asia"},
    {"Coppa Master WEFA", "Coppa WEFA Masters"},                // the disc has both
    {"la Coppa WEFA Masters sono organizzati", "l'Europa League sono organizzate"},
    {"La Coppa WEFA Masters", "Europa League"},                 // a heading's
    {"la Coppa WEFA Masters", "l'Europa League"},               // and della, alla, nella, sulla
    {"Coppa WEFA Masters", "Europa League"},
    {"la Coppa WEFA Master", "l'Europa League"},
    {"Supercoppa WEFA", "Europa League"},
    {"il \"Campionato WEFA\"", "la \"Champions League\""},
    {"Il Campionato WEFA", "La Champions League"},
    {"il Campionato WEFA", "la Champions League"},
    {"ultimo Campionato WEFA", "ultima Champions League"},
    {"l Campionato WEFA", "lla Champions League"},              // al, del, nel, sul
    {"Campionato WEFA", "Champions League"},
    {"Competizione WEFA", "Champions League"},
    {"Competizione CM", "Champions League"},
    {"nel Camp. WEFA", "nella UCL"},
    {"Camp. WEFA", "UCL"},
    {"WEFA Championships", "Champions League"},
    {"WEFA championships", "Champions League"},
    {"WEFA Championship", "Champions League"},
    {"ML Championships", "Champions League"},
    {"<Championships>", "<Champions League>"},
    {"WEFA CS", "UCL"},
    {"WEFA Masters Cup", "Europa League"},
    {"Masters Cup", "Europa League"},
    {"International Cup", "World Cup"},
    {"European Cup", "UEFA EURO"},
    {"Africa Cup", "Africa Cup of Nations"},
    {"African Cup", "Africa Cup of Nations"},
    {"America Cup", u8"Copa Am\u00E9rica"},
    {"American Cup", u8"Copa Am\u00E9rica"},
    {"Asia Cup", "Asian Cup"},
    {"Asia-Oceanian Cup", "Asian Cup"},
    {"Winning Eleven Football Association", "Union of European Football Associations"},
    {"WEFA", "UEFA"},
};

constexpr u32 kTextLanguage = 0x004EAA5Cu;          // the game's own number of it, 3 for Italian

// What the disc's `text`, by its number, says under the real names. `asker` is the code that looks it up.
inline std::string Real(u32 number, std::string text, u32 asker) {
    const u32 league = number - kLeagueA;
    const int part = PartOf(number);
    if (league < 4 || part >= 0) {
        // memorycard.ovl lists the saved careers: others than this one, and it has not read their clubs.
        const Leagues now = asker >= 0x005D1000u && asker < 0x00611480u ? Leagues{} : LeaguesNow();
        if (league < 4) {
            // A match's title (F_002C7BD0, F_002C7C80) and a season's, before it (league_common.ovl's F_0092D7F0), are the
            // league alone, in the second division too.
            const bool title = (asker >= 0x002C7BD0u && asker < 0x002C7D80u) || (asker >= 0x0092D7F0u && asker < 0x0092D9D0u);
            const bool second = title && league == now.ours && now.division == 1;
            return now.country[league] < 0 ? text : kReal[now.country[league]][second];
        }
        if (now.division < 0 || now.country[now.ours] < 0) return text;
        const std::string name = PartName(now.country[now.ours], part);
        return number >> 16 == 0x1E ? text.substr(0, text.rfind(':') + 1) + " " + name : name;
    }
    if (number - 0x660069u < u32(kCountries)) return kReal[number - 0x660069u][0];      // League's, in the same order
    for (const Name& name : kNames)
        for (u32 its : name.texts)
            if (its && its == number) return name.italian && generated::ReadU32(kTextLanguage) == 3 ? name.italian : name.real;
    for (const auto& [made_up, real] : kPhrases)
        for (std::size_t at = 0; (at = text.find(made_up, at)) != std::string::npos; at += std::strlen(real))
            text.replace(at, std::strlen(made_up), real);
    return text;
}

// Our texts, each in an entry as the game's own: u16 number, u16 its short form's, u16 bytes, u16 letters, u32 text. They
// are below the executable, where the game has nothing, and stay for good: it keeps their addresses. Ahead of each entry
// are the text's whole number and where the disc's own is.
constexpr u32 kPool = 0x00090000u, kPoolEnd = 0x00100000u;

inline bool IsOurs(u32 text) { return text >= kPool && text < kPoolEnd; }
inline u32 NumberOf(u32 ours) { return u32(generated::ReadU32(ours - 20)); }
inline u32 DiscText(u32 ours) { return u32(generated::ReadU32(ours - 16)); }

inline std::string GuestText(u32 address) {
    const u8* text = ps2host::GuestMemory().Translate(address, 1);
    return text ? reinterpret_cast<const char*>(text) : "";
}

// The entry that says `text` for the disc's `disc_text`; `numbers` are its own number and its short form's. 0: no room.
inline u32 Entry(u32 number, const std::string& text, u32 numbers, u32 disc_text) {
    using namespace generated;
    static std::map<std::pair<u32, std::string>, u32> made;
    static u32 next = kPool;
    u32& entry = made[{number, text}];
    if (!entry) {
        const u32 bytes = u32(text.size()) + 1;
        if (kPoolEnd - next < 20 + bytes) return 0;
        entry = next + 8;
        next += (20 + bytes + 3) & ~3u;
        Write32(entry - 8, number);
        Write32(entry, numbers);
        Write16(entry + 4, bytes);
        Write16(entry + 6, u32(std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xC0) != 0x80; })));
        Write32(entry + 8, entry + 12);
        for (u32 i = 0; i < bytes; ++i) Write8(entry + 12 + i, u8(text.c_str()[i]));
    }
    Write32(entry - 4, disc_text);
    return entry;
}

// Every text the game shows is looked up here: GetText's (F_001F03D0), a menu's labels, the short form of one too wide.
inline void FindText(lifted::Context& c) {
    const u32 number = u32(c.r[5]), sp = u32(c.r[29]);
    u32 asker = 0;
    if (u32(c.r[31]) == 0x001F03F8u) {              // GetText, for its caller, or for the caller of what names a competition
        asker = u32(generated::ReadU32(sp + 0x10));
        if (asker >= 0x00222EB0u && asker < 0x00223300u) asker = u32(generated::ReadU32(sp + 0x50));
    }
    F_001EFB10(c);
    const u32 disc = u32(c.r[2]);
    if (!disc) return;
    const u32 disc_text = u32(generated::ReadU32(disc + 8));
    const std::string text = GuestText(disc_text), real = Real(number, text, asker);
    if (real == text) return;
    if (const u32 entry = Entry(number, real, u32(generated::ReadU32(disc)), disc_text)) c.r[2] = entry;
}

// "League A Division 2" is one name now, "Serie B". The game joins the two with "%s %s", or prints the league's text with
// the division as an argument it does not take. A league the player named keeps the disc's division after it.
inline void Print(lifted::Context& c) {
    const u32 format = u32(c.r[5]);
    const bool two = IsOurs(u32(c.r[7])) && GuestText(format) == "%s %s";
    const u32 league = two ? u32(c.r[6]) : format, part = two ? u32(c.r[7]) : u32(c.r[6]);
    if (IsOurs(part) && PartOf(NumberOf(part)) >= 0) {
        const u32 which = IsOurs(league) ? NumberOf(league) - kLeagueA : 4;
        const int country = which < 4 ? LeaguesNow().country[which] : -1;
        const u32 entry = country < 0 ? 0 : Entry(NumberOf(part), PartName(country, PartOf(NumberOf(part))),
                                                  u32(generated::ReadU32(part - 12)), DiscText(part));
        if (entry) c.r[5] = entry + 12;
        else if (two) c.r[7] = DiscText(part);
    }
    F_001C7508(c);
}

}  // namespace competitions
