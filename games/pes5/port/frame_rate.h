#pragma once
/*
 * Pro Evolution Soccer 5 at 60 steps a second, without its question, and at 30, 60 or 120 pictures.
 *
 * The disc starts for a PAL television, 50 pictures a second, and asks at every start whether to go on so or change
 * to NTSC's 60. A PC has no such television: the game starts at 60, and "Start Game" is answered for the player.
 * PS2HOST_NTSC_FIELDS=1 (the scripted roads, whose keys were placed with the question there) leaves both as they were.
 *
 * At 60 a second the game draws a new picture at every step. 30 shows every other one (the engine's). At 120 there is
 * one more in the middle, half way between two steps (ps2host/halfway.h): a step's display lists are kept until the
 * draw is over, go out set half way back to the last step's, and then again as they are. What puts a finished picture
 * on the screen is the packet the flip sends - it copies the picture to the one buffer ever displayed, and clears for
 * the next - so the packet is sent once more between the two. The step's own picture is so shown at the blank its
 * flip comes after, one sooner than at 60, and the half way one half a blank before it. With none to make (nothing
 * moved, the camera cut, the PC is behind) the last picture is shown again: the pace stays 120.
 */

#include "ps2host/halfway.h"
#include "ps2host/high_fps.h"
#include "ps2host/run.h"
#include "ps2rt/generated.h"
#include "ps2rt/lifted.h"

#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

void F_001207E0(lifted::Context& c);
void F_0013DCD0(lifted::Context& c);
void F_001CD700(lifted::Context& c);
namespace overlay_bootset { void F_008B3310(lifted::Context& c); }

namespace frame_rate {

inline bool AsOnThePs2() {
    static const bool as_was = std::getenv("PS2HOST_NTSC_FIELDS") != nullptr;
    return as_was;
}

// The video mode from now on ($a0): 1 PAL, 0 NTSC.
inline void SetVideoMode(lifted::Context& c) {
    if (!AsOnThePs2()) c.r[4] = 0;
    F_001CD700(c);
}

// The question's own steps, one a frame: 0 opens its window, 14 is what "Start Game" leads to.
inline void VideoModeQuestion(lifted::Context& c) {
    if (!AsOnThePs2()) generated::Write32(0x008B5E68u, 14);
    overlay_bootset::F_008B3310(c);
}

namespace halfway = ps2host::halfway;

struct Pictures {
    std::shared_ptr<const ps2host::Vif1Chain> flip;     // the last flip's packet (none: not at 120)
    std::uint64_t shown = 0, shown_before = 0;          // the frames of the last two flips
    halfway::Step before, now;                          // the last step's lists, and this one's as they come
    bool keeping = false;                               // this step's are kept
    halfway::Result last;                               // what came of the last step's (a test's to read)
};

inline Pictures& State() {
    static Pictures pictures;
    return pictures;
}

inline const halfway::Shape& Shape() {
    static const halfway::Shape shape = [] {
        halfway::Shape s;                               // (its distances are centimetres, as the game's)
        s.models = 0x00500000u;                         // the heap; the lists' ring and buffers are below it
        s.halves = 0x200u;
        s.camera = 0x6C0401ECu;                         // the shadows'
        s.numbers = {0x6C0301FDu, 0x6C0303FDu, 0x6C0203EEu};
        return s;
    }();
    return shape;
}

inline void SendKept(Pictures& p) {
    for (const halfway::List& list : p.now.lists) ps2host::SendChain(list.chain);
    p.keeping = false;
}

// A list of the step's, on its way to VIF1 - or none, and something else for the GS: what is kept goes first.
inline void Keep(ps2host::Vif1Chain& chain) {
    Pictures& p = State();
    if (!p.keeping) return;
    if (chain.words.empty()) return SendKept(p);
    halfway::List list;
    const int mark = halfway::Read(chain, Shape(), list);
    auto kept = std::make_shared<ps2host::Vif1Chain>();
    kept->words.swap(chain.words);
    kept->runs.swap(chain.runs);
    list.chain = std::move(kept);
    p.now.lists.push_back(std::move(list));
    // Its MARK goes now: the list has been read, and the game may have its room in the ring back.
    if (mark >= 0) {
        chain.words = {0x07000000u | std::uint32_t(mark)};
        chain.runs = {{1u, 0u}};
    }
}

// Whether there is someone to see a picture between this step and the last, and the time for one.
inline bool Wanted(const Pictures& p) {
    if (ps2host::BlankPeriodNs() != ps2host::FieldNs()) return false;       // (a black picture, hurried)
    if (ps2host::VirtualClock()) return true;
    return !ps2host::WindowMinimized() && ps2host::PictureShown() >= p.shown_before;
}

// The flip: waits for the blank, and sends the packet that shows the picture drawn and clears for the next.
inline void Flip(lifted::Context& c) {
    F_0013DCD0(c);
    Pictures& p = State();
    p.flip = nullptr;
    if (ps2host::PictureRate() != 120 || !ps2host::GpuPrimary()) return;
    constexpr std::uint32_t kPacket = 0x003BE594u;
    p.flip = std::make_shared<const ps2host::Vif1Chain>(ps2host::ReadGifChain(std::uint32_t(generated::ReadU32(kPacket))));
    p.shown_before = std::exchange(p.shown, ps2host::FrameNumber());
    ps2host::ShowPicture(p.shown);
}

// A step's draw, its lists sent as they are made.
inline void Draw(lifted::Context& c) {
    Pictures& p = State();
    p.now = {};
    p.last = {};
    if (!p.flip) {
        p.before = {};
        return F_001207E0(c);
    }
    p.keeping = true;
    ps2host::SetVif1ChainFilter(Keep);
    F_001207E0(c);
    ps2host::SetVif1ChainFilter({});
    const std::uint64_t half = ps2host::FieldNs() / 2;
    if (!p.keeping) {
        ps2host::ShowPicture(p.shown, half);
        p.before = {};
        return;
    }
    halfway::FindCamera(p.now);
    std::vector<std::shared_ptr<const ps2host::Vif1Chain>> between;
    if (Wanted(p)) p.last = halfway::Between(p.before, p.now, Shape(), between);
    for (const auto& chain : between) ps2host::SendChain(chain);
    if (!between.empty()) ps2host::SendChain(p.flip, true);
    ps2host::ShowPicture(p.shown, half);
    SendKept(p);
    p.before = std::move(p.now);
}

}  // namespace frame_rate
