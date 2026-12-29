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
#include "widescreen.h"

#include "ps2host/disc.h"
#include "ps2host/bindings.h"
#include "ps2host/host.h"
#include "ps2host/iop_vm.h"
#include "ps2host/mc2.h"
#include "ps2host/memory.h"
#include "ps2host/run.h"
#include "ps2host/settings.h"
#include "ps2rt/lifted.h"

#include <cstdio>
#include <cstdlib>
#include <iterator>

void F_001356B0(lifted::Context& c);
void F_0026C620(lifted::Context& c);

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

// This disc variant lacks the Italian archives that its executable requests.
// The fallback is used only when those names really are absent; a complete
// Italian image retains its original data.  English is the available text and
// speech set with the closest intended behaviour.
void Pes5DiscFallbacks() {
    ps2host::GuestDisc().AddFallback("\\I_SOUND.AFS;1", "\\E_SOUND.AFS;1");
    ps2host::GuestDisc().AddFallback("\\I_TEXT.AFS;1", "\\E_TEXT.AFS;1");
}

// Slot 2's memory card, player 2's for Memorial Match and the one Edit copies
// from: the folder beside slot 1's, "save2" beside "save".
void Pes5SecondCard() {
    namespace mc2 = ps2host::mc2;
    if (mc2::CardDirectory(1).empty() && !mc2::CardDirectory(0).empty())
        mc2::SetCardDirectory(mc2::CardDirectory(0) + "2", 1);
}

// The game pauses a match for the player whose controller is gone ($a0), and
// hears only that one until the match goes on.  With one controller left (a
// flat battery) no one could go on: the pause is player 1's then.
void ControllerGone(lifted::Context& c) {
    if (!ps2host::Player2Device(ps2host::HostDevices(), 0)) c.r[4] = 0;
    F_0026C620(c);
}

/* PES 5 asks two console-era questions before its title code: 50 or 60 Hz
 * (answered in frame_rate.h) and text/commentary language, which belongs in
 * the PC settings panel.  Answer the language menu through its own pad path so
 * its side effects stay the same.  Its screen is the first reliable input
 * state; it is detected in guest RAM rather than inferred from a frame
 * number. */
constexpr const char* kLanguages[] = {"english", "french", "german", "spanish"};
constexpr u32 kLanguageControl = 0x01E099F8u;
constexpr u32 kLanguageText = 0x01E09A60u;

int StartupLanguage() {
    const std::string value = ps2host::Setting("pes5.language", kLanguages[0]);
    for (int i = 0; i < int(std::size(kLanguages)); ++i)
        if (value == kLanguages[i]) return i;
    return 0;
}

void SetStartupLanguage(int index) {
    if (index >= 0 && index < int(std::size(kLanguages)))
        ps2host::SetSetting("pes5.language", kLanguages[index]);
}

int StartupPrompts() { return ps2host::SettingOn("pes5.auto_startup_prompts", true) ? 0 : 1; }

void SetStartupPrompts(int index) { ps2host::SetSettingOn("pes5.auto_startup_prompts", index == 0); }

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

std::uint16_t StartupPad() {
    ps2host::SeatSecondController();            // here because it is asked once a frame
    HurryBlackPicture();
    if (!ps2host::SettingOn("pes5.auto_startup_prompts", true)) return 0;
    const std::uint64_t frame = ps2host::FrameNumber();
    enum class Stage { WaitForLanguage, SelectLanguage, Done };
    static Stage stage = Stage::WaitForLanguage;
    static std::uint64_t stage_frame = 0;
    // Enabled only for a boot investigation.  The prompts are in guest code,
    // so seeing its control word is more reliable than guessing a frame
    // number when an archive or fade takes longer than usual.
    if (std::getenv("PS2HOST_PES_STARTUP_LOG")) {
        static std::uint64_t last_log_frame = ~std::uint64_t(0);
        if (last_log_frame == ~std::uint64_t(0) || frame - last_log_frame >= 120) {
            std::fprintf(stderr, "[pes5 startup] frame %llu stage %u language=%08X\n",
                         static_cast<unsigned long long>(frame), unsigned(stage),
                         unsigned(ps2host::GuestMemory().Read(kLanguageControl, 4)));
            last_log_frame = frame;
        }
    }
    if (stage == Stage::WaitForLanguage) {
        // This is the displayed "Language (In-game text / Commentary
        // Language)" title control.  The language archive loads after the
        // PAL menu animation, so it is the reliable transition marker.
        const u32 language_control = static_cast<u32>(ps2host::GuestMemory().Read(kLanguageControl, 4));
        if (language_control != kLanguageText) return 0;
        stage = Stage::SelectLanguage;
        stage_frame = frame;
    }
    if (stage == Stage::SelectLanguage) {
        const int language = StartupLanguage();
        const std::uint64_t elapsed = frame - stage_frame;
        // The archive's title object appears while its fade-in still owns pad
        // input.  Let the complete language menu settle before pressing it.
        constexpr std::uint64_t kLanguageReadyFrames = 300;
        for (int n = 0; n < language; ++n) {
            const std::uint64_t first = kLanguageReadyFrames + std::uint64_t(n) * 12;
            if (elapsed >= first && elapsed <= first + 5)
                return ps2host::bindings::Bit(ps2host::bindings::kDown);
        }
        const std::uint64_t confirm = kLanguageReadyFrames + 15 + std::uint64_t(language) * 12;
        if (elapsed >= confirm && elapsed <= confirm + 10)
            return ps2host::bindings::Bit(ps2host::bindings::kCross);
        // From here on the pad is the player's.
        if (elapsed > confirm + 10) stage = Stage::Done;
    }
    return 0;
}

}  // namespace

void RegisterGameOverrides() {
    ps2host::Disc::OnOpen([] {
        Pes5DiscFallbacks();
        Pes5SecondCard();               // the command line has given slot 1's by now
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
        {"PES 5", "Opening prompts", "Automatically select the startup language.",
         {"AUTO-SELECT", "SHOW"}, StartupPrompts, SetStartupPrompts},
        {"PES 5", "Language", "The language selected when PES 5 starts.",
         {"ENGLISH", "FRENCH", "GERMAN", "SPANISH"}, StartupLanguage, SetStartupLanguage, true},
    });
    ps2host::SetFastLoadingDefault(true);       // every scripted run has read the disc this fast
    // The GPU's whole shader with each blend PES 5 draws with (gpu_pipelines.txt after every mode): made from the
    // start, they stand in for a draw's own, so a new PC's first match waits for none of them.
    static constexpr u32 blends[] = {0x8089, 0x0089, 0x0055, 0x1089, 0x0091, 0x0E00, 0x80C9};
    ps2host::SetGpuPipelineHints(blends, std::size(blends));
    ps2host::SetPadHook(StartupPad);
    ps2host::Override(0x0010F460u, DIntr, "DIntr: interrupts enabled before the critical section");
    ps2host::Override(0x00105E70u, NotInterruptContext, "kernel: normal thread, not interrupt context");
    ps2host::Override(0x000000FEu, DeferredEventSentinel,
                      "PES 5 deferred-event sentinel: no guest callback");
    ps2host::Override(0x00603D40u, SaveFrontendResetFlag,
                      "PES 5 save frontend: reset state flag");
    ps2host::Override(0x0026C620u, ControllerGone, "PES 5: the pause for a controller gone is player 1's");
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
