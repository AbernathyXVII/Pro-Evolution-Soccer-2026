/*
 * Pro Evolution Soccer 5's host implementations of guest functions.
 *
 * An override replaces the translated function at its address: the way a port
 * redirects code that drives hardware the host provides differently, and the
 * way the PC features hook in (a settings menu in the game's own menus,
 * widescreen, the mouse's targets). Register them here with
 * ps2host::Override(address, function, "why"); the original stays callable as
 * F_<ADDRESS>(c). See the engine's docs/PORTING.md and the ps2-port skill.
 *
 * Override as little as possible: the game's own code is the point.
 */

#include "clubs.h"
#include "competitions.h"
#include "frame_rate.h"
#include "logos.h"
#include "mods.h"
#include "panel_words.h"
#include "widescreen.h"
#include "words.h"

#include "ps2host/disc.h"
#include "ps2host/bindings.h"
#include "ps2host/host.h"
#include "ps2host/iop_vm.h"
#include "ps2host/launcher.h"
#include "ps2host/mc2.h"
#include "ps2host/memory.h"
#include "ps2host/run.h"
#include "ps2host/settings.h"
#include "ps2rt/lifted.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>

void F_001356B0(lifted::Context& c);
void F_001CD6C0(lifted::Context& c);        // sets a language: $a0 0 the commentary's, 1 the texts', $a1 its number
void F_00212A90(lifted::Context& c);        // a menu's rows: $a1 their texts, $a3 how many
void F_0026C620(lifted::Context& c);
namespace overlay_bootset { void F_008B1870(lifted::Context& c); }      // the start's question of the language

namespace {

// The EE's DIntr returns whether EIE was set before it disabled interrupts.
// The native scheduler has no CP0 status register, so the lifted routine saw
// it permanently clear.  The normal game thread begins with interrupts
// enabled; the host schedules their delivery separately.
void DIntr(lifted::Context& c) { c.r[2] = 1; }

// This kernel helper tests whether it was called from an interrupt context.
// Its CP0 Status-bit test is likewise read as zero by the native host, which
// inverted it to "in an interrupt" and prevented StartThreadArgs.  The
// observed startup callers are normal guest threads, for which the answer is
// false; this deliberately does not attempt to emulate interrupt-handler CP0
// state yet.
void NotInterruptContext(lifted::Context& c) { c.r[2] = 0; }

// The PS2 kernel's tiny interrupt-handler installer.  Its ERET returns to the
// caller through ErrorEPC after placing a handler address in an EE register.
// At native level that exceptional return is simply this function returning.
void InstallInterruptHandler(lifted::Context& c) {
    c.r[3] = 0;                    // Status & 0x10000 on the host
    c.r[2] = 4;                    // the Status value written by the original
    generated::Write32(u32(c.r[4]), u32(c.r[5]));
}

// PES 5 places 0xFE in its deferred-event queue after the title/card setup.
// The queue normally stores callback addresses, but this value is a sentinel:
// it has no executable target and the PS2-side event dispatcher otherwise
// reaches a jalr through it on the native host.  Treat only that marker as an
// event with no callback; ordinary queued guest functions still run unchanged.
void DeferredEventSentinel(lifted::Context&) {}

// The save frontend loads this leaf routine directly at 0x00603D40.  The
// captured instructions are `jr $ra; sw $zero,-0x546c($gp)`; the store is in
// the return's delay slot and must happen before returning.  This address is
// reused by overlays, so refuse any other code instead of silently running a
// translation from a different scene.
void SaveFrontendResetFlag(lifted::Context& c) {
    if (generated::ReadU32(0x00603D40u) != 0x03E00008u ||
        generated::ReadU32(0x00603D44u) != 0xAF80AB94u)
        throw ps2host::Unimplemented{"unrecognized overlay code at 0x00603D40"};
    generated::Write32(u32(c.r[28]) + 0xFFFFAB94u, 0);
}

// The game knows five languages, and this disc has the texts and the commentary of four: the Italian ones are on the
// Italian release's own.  The launcher copies them from the player's image of it into the folder of their saves, and
// here they are laid over the disc.  Without them its executable, which opens all five at its start, gets the English.
constexpr const char* kItalianFiles[] = {"I_TEXT.AFS", "I_SOUND.AFS"};
const ps2host::GameDisc kItalianDisc = {
    "Pro Evolution Soccer 5", "the Italian Pro Evolution Soccer 5 (SLES-53545)", "SLES_535.45",
    "e7ec4619c229ece6db933fce8d8b7c6fe33fdd6b4511e347b63e37f2db39c3b8"};

std::filesystem::path SavesFolder() { return std::filesystem::path(ps2host::SettingsPath()).parent_path(); }

bool HasItalian() {
    for (const char* file : kItalianFiles)
        if (!std::filesystem::exists(SavesFolder() / file)) return false;
    return true;
}

void ItalianFiles() {
    ps2host::Disc& disc = ps2host::GuestDisc();
    disc.AddFallback("\\I_SOUND.AFS;1", "\\E_SOUND.AFS;1");
    disc.AddFallback("\\I_TEXT.AFS;1", "\\E_TEXT.AFS;1");
    if (HasItalian())
        for (const char* file : kItalianFiles) disc.AddFileFrom(file, (SavesFolder() / file).string());
}

// Slot 2's memory card, player 2's for Memorial Match and the one Edit copies
// from: "slot2" in slot 1's folder, so that "save" has every save.  Until
// 2026-12-29 it was "save2", beside it: one still there moves.
void Pes5SecondCard() {
    namespace mc2 = ps2host::mc2;
    if (!mc2::CardDirectory(1).empty() || mc2::CardDirectory(0).empty()) return;
    const std::string first = mc2::CardDirectory(0), second = first + "/slot2";
    std::error_code none;                       // no "save2", or a "slot2" already: both stay as they are
    std::filesystem::rename(std::filesystem::u8path(first + "2"), std::filesystem::u8path(second), none);
    mc2::SetCardDirectory(second, 1);
}

// The game pauses a match for the player whose controller is gone ($a0), and
// hears only that one until the match goes on.  With one controller left (a
// flat battery) no one could go on: the pause is player 1's then.
void ControllerGone(lifted::Context& c) {
    if (!ps2host::Player2Device(ps2host::HostDevices(), 0)) c.r[4] = 0;
    F_0026C620(c);
}

/* PES 5 asks two questions at its start: 50 or 60 Hz (answered in frame_rate.h) and the language, which it has in
 * OPTIONS too.  It offers the four of its disc, never Italian.  The language is chosen in the launcher or in the PC
 * settings panel, so the game does not ask: that one is the game's. */
constexpr const char* kLanguages[] = {"english", "french", "german", "italian", "spanish"};      // the game's numbers
constexpr int kItalian = 3;

int StartupLanguage() {
    const std::string value = ps2host::Setting("pes5.language", kLanguages[0]);
    for (int i = 0; i < int(std::size(kLanguages)); ++i)
        if (value == kLanguages[i] && (i != kItalian || HasItalian())) return i;
    return 0;
}

void SetStartupLanguage(int index) {
    if (index < 0 || index >= int(std::size(kLanguages))) return;
    if (index == kItalian && !HasItalian()) {
        if (ps2host::GuestDisc().IsOpen())          // in the game's panel, no place to ask for a disc: the one after it
            index = StartupLanguage() < kItalian ? kItalian + 1 : kItalian - 1;
        else if (!ps2host::TakeFromDisc(kItalianDisc, {std::begin(kItalianFiles), std::end(kItalianFiles)},
                                        SavesFolder().string()))
            return;
    }
    ps2host::SetSetting("pes5.language", kLanguages[index]);
}

// The question's steps, one a frame: 0 opens its window, 4 is what an answer leads to (the window away, then the
// texts and the commentary of the row chosen).  The scripted roads answer it, its first row being the language set.
void LanguageQuestion(lifted::Context& c) {
    constexpr u32 kStep = 0x008B5500u, kRow = 0x008B5520u, kRowLanguages = 0x008B4EE0u;
    if (generated::ReadU32(kStep) == 0) {
        generated::Write32(kRowLanguages, StartupLanguage());
        if (!frame_rate::AsOnThePs2()) {
            generated::Write32(kRow, 0);
            generated::Write32(kStep, 4);
        }
    }
    overlay_bootset::F_008B1870(c);
}

// OPTIONS shows eight rows, of the ten the cursor counts (it steps over two): the last, the language's, is no more.
void MenuRows(lifted::Context& c) {
    constexpr u32 kLanguageText = 0x00090000u, kCursorRows = 0x0090AA06u;
    if (!frame_rate::AsOnThePs2() && u32(c.r[7]) == 8 && generated::ReadU32(u32(c.r[5]) + 7 * 4) == kLanguageText) {
        c.r[7] = 7;
        generated::Write8(kCursorRows, 9);
    }
    F_00212A90(c);
}

// An option file has the commentary's language it was saved with, and loading it (memorycard.ovl) sets that one: not
// here, where no row of the game's could set it back.
void SetLanguage(lifted::Context& c) {
    if (u32(c.r[31]) != 0x005FA180u) F_001CD6C0(c);
}

// Plays a film to its end. It is shown over a picture that stays black.
bool g_film = false;
void PlayFilm(lifted::Context& c) {
    g_film = true;
    F_001356B0(c);
    g_film = false;
}

// While the whole picture is black the game only waits: for loads it moves on once a frame, for music it fades a step
// a frame.  Eight frames then take the time of one (as it is played; a scripted run's virtual time stays as it was).
void HurryBlackPicture() {
    constexpr u32 kPicture = 0x004C07D4u;       // 0 black, 4 on its way, 2 shown, 1 and 3 one fading into another
    ps2host::SetFastForward(!g_film && ps2host::GuestMemory().Read(kPicture, 4) == 0 ? 8 : 1);
}

// The pad's hook, for what goes on once a frame: it presses nothing.
std::uint16_t EveryFrame() {
    ps2host::SeatSecondController();
    HurryBlackPicture();
    return 0;
}

}  // namespace

void RegisterGameOverrides() {
    ps2host::Disc::OnOpen([] {
        ItalianFiles();
        Pes5SecondCard();               // the command line has given slot 1's by now
        mods::Find();
    });
    // PES puts these original IRXs in IOP memory and loads them through
    // loadfile.  The first exports libsd; the SDR layer uses that library and
    // is the audio-control module that can own the EE client's RPC endpoint.
    // Run them in the same dependency order as the game, not as a replacement
    // protocol.
    ps2host::iop::RunModule("Sound_Device_Library");
    ps2host::iop::RunModule("sdr_driver");
    ps2host::iop::RunModule("CRI_ADX_Driver");
    // The unnamed final MODULE.AFS member is AUDIO.IRX.  Running the original
    // server supplies the complete 0x770 RPC contract instead of fabricating
    // replies for its data-bearing audio requests.
    ps2host::iop::RunModule("unnamed-66303");
    ps2host::AddPortOptions({
        {"PES 5", "Language", "The game's texts and commentary, from the next start",
         {"ENGLISH", "FRENCH", "GERMAN", "ITALIAN", "SPANISH"}, StartupLanguage, SetStartupLanguage, true},
    });
    ps2host::SetPanelLanguage(StartupLanguage, {std::begin(kPanelWords), std::end(kPanelWords)});
    ps2host::SetFastLoadingDefault(true);       // every scripted run has read the disc this fast
    // The GPU's whole shader with each blend PES 5 draws with (gpu_pipelines.txt after every mode): made from the
    // start, they stand in for a draw's own, so a new PC's first match waits for none of them.
    static constexpr u32 blends[] = {0x8089, 0x0089, 0x0055, 0x1089, 0x0091, 0x0E00, 0x80C9};
    ps2host::SetGpuPipelineHints(blends, std::size(blends));
    words::Declare();
    ps2host::SetPadHook(EveryFrame);
    ps2host::Override(0x0010F460u, DIntr, "DIntr: interrupts enabled before the critical section");
    ps2host::Override(0x00105E70u, NotInterruptContext, "kernel: normal thread, not interrupt context");
    ps2host::Override(0x0010FCD0u, InstallInterruptHandler, "kernel: an interrupt handler's address, without its ERET");
    ps2host::Override(0x000000FEu, DeferredEventSentinel,
                      "PES 5 deferred-event sentinel: no guest callback");
    ps2host::Override(0x00603D40u, SaveFrontendResetFlag,
                      "PES 5 save frontend: reset state flag");
    ps2host::Override(0x0026C620u, ControllerGone, "PES 5: the pause for a controller gone is player 1's");
    ps2host::OverrideInOverlay("bootset", 0x008B1870u, LanguageQuestion, "PES 5: the language, not asked");
    ps2host::Override(0x00212A90u, MenuRows, "PES 5: no language in OPTIONS");
    ps2host::Override(0x001CD6C0u, SetLanguage, "PES 5: an option file has no say in the language");
    ps2host::Override(0x001CD700u, frame_rate::SetVideoMode, "PES 5: 60 steps a second from the start");
    ps2host::OverrideInOverlay("bootset", 0x008B3310u, frame_rate::VideoModeQuestion, "PES 5: 50 or 60 Hz, not asked");
    ps2host::Override(0x001207E0u, frame_rate::Draw, "PES 5: at 120, a picture between two steps");
    ps2host::Override(0x0013DCD0u, frame_rate::Flip, "PES 5: at 120, a step's picture shown at its flip");
    ps2host::OfferPictureRates();
    ps2host::Override(0x001EFB10u, competitions::FindText, "PES 5: the competitions under their real names");
    ps2host::Override(0x001C7508u, competitions::Print, "PES 5: a Master League division's name without its league's");
    ps2host::Override(0x0011FA10u, clubs::Main, "PES 5: the clubs' real names and letters, before the game starts");
    ps2host::Override(0x00223420u, clubs::StadiumName, "PES 5: the stadiums under their real names");
    ps2host::Override(0x001D9170u, clubs::Emblem, "PES 5: the clubs' own crests, from emblems.bin");
    ps2host::Override(0x001450F0u, logos::Picture, "PES 5: the competitions' own logos, from logos.bin");
    ps2host::Override(0x00140CC0u, logos::Cup, "PES 5: the museum's cups with their own names, from logos.bin");
    ps2host::Override(0x00129AC0u, widescreen::View, "PES 5: a wider picture shows more of the pitch");
    ps2host::Override(0x001356B0u, PlayFilm, "PES 5: a film is not a black picture to hurry");
    ps2host::Override(0x00134430u, widescreen::Film, "PES 5: the opening film fills a wider picture");
    ps2host::Override(0x00152E90u, widescreen::Panel, "PES 5: a player in a panel is cut at its sides in a wider picture");
    ps2host::Override(0x001EBBF0u, widescreen::Layer, "PES 5: words, panels and the radar in shape in a wider picture");
    ps2host::Override(widescreen::kElement, widescreen::Element, "PES 5: one of those, for the length of the above");
    // F_0013DCD0 polls F_0014A320 until the vblank handler increments its
    // counter.  It is a frame wait, not game work, so let the scheduler sleep
    // until the next interrupt instead of busy-spinning a CPU core.
    ps2host::AddIdleLoop(0x0013DFC8u);
    // ps2host::Override(0x00123456u, SomeHook, "what it does and why");
}
