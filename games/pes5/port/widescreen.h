/*
 * A wider picture (the "aspect" setting): the view takes in more of the pitch at the sides, and what is flat - words,
 * panels, the radar - keeps its shape instead of being stretched with the picture.
 */

#pragma once

#include "frame_rate.h"
#include "ps2host/hud.h"
#include "ps2rt/lifted.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

void F_00129AC0(lifted::Context& c);        // the view's matrices, from what the camera gave
void F_00134430(lifted::Context& c);        // the packet at $a0 that shows a picture of the opening film
void F_00152E90(lifted::Context& c);        // cuts what follows, in three dimensions, at the sides at $a0+0x58
void F_001EBBF0(lifted::Context& c);        // draws the flat layer $a0

namespace widescreen {

inline float Float(u32 address) {
    const u32 bits = u32(generated::ReadU32(address));
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}
inline void Write(u32 address, float value) {
    u32 bits;
    std::memcpy(&bits, &value, 4);
    generated::Write32(address, bits);
}

/* The picture has the scale of the world's axes at 0x003BE790 divided out of it: a wider one shows more in as many
   pixels. What is left out for being off the screen is told with the projection at 0x003BE9E0, without that scale. */
inline void View(lifted::Context& c) {
    constexpr u32 kScaleX = 0x003BE790u, kProjectionX = 0x003BE9E0u;
    const float scale = Float(kScaleX), wider = ps2host::hud::Wider();
    Write(kScaleX, scale * wider);
    F_00129AC0(c);
    Write(kScaleX, scale);
    Write(kProjectionX, Float(kProjectionX) / wider);
}

// The 4:3 picture in the GS's sixteenths of a pixel, across as well as down: 512 of them about 2048.
constexpr int kCentre = 2048 * 16, kHalf = 256 * 16;

/* The opening film is a wide picture with black above and below, 288 of the screen's 448 lines (at 50 Hz 352 of 512): as
   large as it goes. The packet, that ends at $v0, ends with thirteen register writes. */
inline void Film(lifted::Context& c) {
    F_00134430(c);
    const float most = frame_rate::AsOnThePs2() ? 512.0f / 352.0f : 448.0f / 288.0f;
    const float wider = ps2host::hud::Wider(), high = std::clamp(wider, 1.0f, most);
    const float wide = std::min(1.0f, high / wider);
    const u32 end = u32(c.r[2]) & 0x1FFFFFFF;
    for (u32 at = end - 13 * 16; at != end; at += 16) {
        if (generated::ReadU32(at + 8) != 0x5) continue;
        generated::Write16(at, u32(kCentre + int(float(int(generated::ReadU16(at)) - kCentre) * wide)));
        generated::Write16(at + 2, u32(kCentre + int(float(int(generated::ReadU16(at + 2)) - kCentre) * high)));
    }
}

// A scissor's left and right, the last inside, brought in with the panel they are the sides of.
inline void Cut(u32 at, float k) {
    using ps2host::hud::Anchor;
    const int left = int(generated::ReadU16(at)), right = int(generated::ReadU16(at + 2)) + 1;
    if (left > 0) generated::Write16(at, u32(ps2host::hud::PlaceGs(left, 256, 256, k, Anchor::kCentre)));
    if (right < 512) generated::Write16(at + 2, u32(ps2host::hud::PlaceGs(right, 256, 256, k, Anchor::kCentre) - 1));
}

// A player shown in a panel, as in EDIT.
inline void Panel(lifted::Context& c) {
    const u32 at = u32(c.r[4]) + 0x58, sides = u32(generated::ReadU32(at));
    Cut(at, ps2host::hud::Squeeze());
    F_00152E90(c);
    generated::Write32(at, sides);
}

struct Box {
    int left, top, right, bottom;
};
enum class Goes { kStays, kFills, kTitle, kMiddle, kLeft, kRight };

// The side of the match's picture that what is at `box` is on, or the middle. What starts beyond the radar is on the
// right however short it is: the power of a shot.
constexpr Goes Side(Box box) {
    const int middle = (box.left + box.right) / 2, third = kHalf / 3;
    if (middle <= kCentre - third) return Goes::kLeft;
    return middle >= kCentre + third || box.left >= kCentre + 64 * 16 ? Goes::kRight : Goes::kMiddle;
}

/* Where a strip goes in a wider picture, `box` in the 4:3 one: to its `side`. A `picture` behind the rest goes on
   filling the screen, cut at the top and at the bottom, and so does what covers it all. The one in `front`, with
   nothing over it, is the title: it fills it too, with no word cut. What comes in from beyond a side stays there. */
constexpr Goes Where(Box box, bool picture, bool front, Goes side) {
    const int pixel = 16, start = kCentre - kHalf, end = kCentre + kHalf;
    if (box.right <= start || box.left >= end) return Goes::kStays;
    const bool tall = box.top < start + pixel && box.bottom > end - pixel;
    const bool across = box.left < start + pixel && box.right > end - pixel;
    const bool large = tall ? box.right - box.left > 450 * pixel : across && box.bottom - box.top > 300 * pixel;
    if (large) return picture && front ? Goes::kTitle : Goes::kFills;
    const bool beyond = tall && !picture && (box.left < start - pixel || box.right > end + pixel);
    return !beyond ? side : (box.left + box.right) / 2 < kCentre ? Goes::kLeft : Goes::kRight;
}
constexpr Box Pixels(float left, float top, float right, float bottom) {
    const auto at = [](float pixels) { return kCentre - kHalf + int(pixels * 16); };
    return {at(left), at(top), at(right), at(bottom)};
}
constexpr Box kScreen = Pixels(-0.5f, -0.5f, 511.5f, 511.4f), kCredits = Pixels(-0.5f, 48.0f, 511.5f, 633.3f);
static_assert(Where(kScreen, true, true, Goes::kMiddle) == Goes::kTitle);
static_assert(Where(kScreen, true, false, Goes::kMiddle) == Goes::kFills);          // a menu's background
static_assert(Where(kCredits, false, false, Goes::kMiddle) == Goes::kFills);        // the player behind the credits
static_assert(Side(Pixels(11.5f, 24.6f, 158.5f, 42.9f)) == Goes::kLeft);            // the time
static_assert(Side(Pixels(352.5f, 23.5f, 499.5f, 44.1f)) == Goes::kRight);          // the score
static_assert(Side(Pixels(24.5f, 420.1f, 218.5f, 487.4f)) == Goes::kLeft);          // who comes on and who goes off
static_assert(Side(Pixels(324.5f, 440.0f, 326.5f, 446.0f)) == Goes::kRight);        // the power of a shot
static_assert(Side(Pixels(193.5f, 377.8f, 316.5f, 430.3f)) == Goes::kMiddle);       // the radar
static_assert(Side(Pixels(311.5f, 420.0f, 321.5f, 431.0f)) == Goes::kMiddle);       // a player at its edge

struct Strip {
    std::vector<u32> at;                // where its vertices are: x and y, 16 bits each
    int texels[2] = {1 << 16, 0};       // the part of its texture it shows, across, in sixteenths
    bool flat = false;                  // one colour, its texture in texels: words, crests, pictures
    bool black = false;
};

/* Whether a strip of the match is a mark over a player, that stands where the view has him. There are eight, and their
   numbers: sprites from 0x00CAA924, their first vertex at +0x60, half a pixel after where it is drawn. */
inline bool OverPlayer(const Strip& strip) {
    const u32 x = u32(generated::ReadU16(strip.at[0])) + 8, y = u32(generated::ReadU16(strip.at[0] + 2)) + 8;
    for (u32 i = 0; i < 16; ++i) {
        const u32 sprite = u32(generated::ReadU32(0x00CAA924u + 4 * i));
        if (sprite < 0x00100000u || sprite >= 0x01FFFF00u) continue;
        if (u32(generated::ReadU32(sprite + 0x60)) == x && u32(generated::ReadU32(sprite + 0x64)) == y) return true;
    }
    return false;
}

inline Box Around(const Strip& strip, Box box = {1 << 16, 1 << 16, 0, 0}) {
    for (u32 at : strip.at) {
        const int x = int(generated::ReadU16(at)), y = int(generated::ReadU16(at + 2));
        box = {std::min(box.left, x), std::min(box.top, y), std::max(box.right, x), std::max(box.bottom, y)};
    }
    return box;
}
inline bool Picture(const Strip& strip) {
    return strip.flat && !strip.black && strip.texels[1] - strip.texels[0] >= 64 * 16;
}

/* The strips in GIF packets of register writes, vertices with XYZ3 (0xD) for those that only begin one. What cuts them,
   a scissor, is brought in here. */
inline std::vector<Strip> Strips(u32 at, u32 end, float k) {
    std::vector<Strip> strips;
    Strip strip;
    for (; at < end; at += 16) {
        const u32 tag = u32(generated::ReadU32(at + 4));
        if (generated::ReadU64(at + 8) != 0xE || tag >> 28 != 1) continue;
        u32 prim = tag >> 15 & 0x7FF;
        bool drawn = false;
        for (u32 n = generated::ReadU32(at) & 0x7FFF; n; --n) {
            at += 16;
            const u32 low = u32(generated::ReadU32(at)), reg = u32(generated::ReadU32(at + 8));
            if (drawn && (reg == 0x0 || reg == 0x6 || reg == 0xD)) strips.push_back(strip), strip = {}, drawn = false;
            if (reg == 0x0) prim = low;
            if (reg == 0x1) strip.black = (low & 0xFFFFFF) == 0;
            if (reg == 0x3) {
                strip.texels[0] = std::min(strip.texels[0], int(low & 0x3FFF));
                strip.texels[1] = std::max(strip.texels[1], int(low & 0x3FFF));
            }
            if (reg == 0x40) Cut(at, k);
            if (reg != 0x5 && reg != 0xD) continue;
            drawn |= reg == 0x5;
            strip.flat = (prim & 0x118) == 0x110;
            strip.at.push_back(at);
        }
        if (!strip.at.empty()) strips.push_back(strip), strip = {};
    }
    return strips;
}

// Moves a strip: about `about`, the middle of the screen or, for what stays over a player, its own.
inline void Place(const Strip& strip, Goes goes, int about, float k) {
    using ps2host::hud::Anchor;
    if (goes == Goes::kStays) return;
    const Box box = Around(strip);
    if (goes == Goes::kFills || goes == Goes::kTitle) {
        int still = box.top < kCentre - kHalf + 16 ? kCentre - kHalf : (box.top + box.bottom) / 2;  // the top, if there
        if (goes == Goes::kTitle) {     // cut to the lines its words are in, 56 to 434 of 448, and stretched
            still = box.top + (box.bottom - box.top) * 4 / 5;
            k = std::max(k, 27.0f / 32);
        }
        for (u32 at : strip.at)
            generated::Write16(at + 2, u32(still + int(float(int(generated::ReadU16(at + 2)) - still) / k)));
        return;
    }
    const Anchor anchor = goes == Goes::kLeft ? Anchor::kLeft : goes == Goes::kRight ? Anchor::kRight : Anchor::kCentre;
    const bool bar = goes == Goes::kMiddle && !Picture(strip) && box.right - box.left >= 100 * 16;
    for (u32 at : strip.at) {
        const int x = int(generated::ReadU16(at));
        if (bar && std::abs(x - kCentre) >= kHalf - 16) continue;       // goes on reaching the screen's sides
        generated::Write16(at, u32(ps2host::hud::PlaceGs(x, about, kHalf, k, anchor)));
    }
}

/* What is flat is drawn in layers, lists of elements from 0x004EC0F4, 36 bytes each: 0 has the menus, 3 the match. An
   element has its distance at +0, the function that draws it at +8, the next one at +0x10, its layer at +0x14 and,
   while it is drawn, where the packet's end is kept at +0x1C. The match's own - the time, the score, the players'
   names, the radar - are at 4175 to 4251, with the buttons under a replay at 4248, the menus nearer and the bar with
   who takes a penalty at 12175. The z of the vertices would not tell: it also depends on the camera there was when they
   were made, and the replay's is another. */
constexpr u32 kElement = 0xF0;          // no function of the game's: Element, for the length of Layer
constexpr u32 kSprites = 0x001EC550;    // draws a group of sprites, that have nothing to do with each other
inline std::map<u32, u32> g_draws;      // an element's own function

inline void Layer(lifted::Context& c) {
    if (ps2host::hud::Squeeze() < 1.0f) {
        u32 at = u32(generated::ReadU32(0x004EC0F4u + 36 * u32(c.r[4] & 0xFF)));
        for (; at; at = u32(generated::ReadU32(at + 0x10))) {
            const u32 draw = u32(generated::ReadU32(at + 8));
            if (draw != kElement) g_draws[at] = draw;
            generated::Write32(at + 8, kElement);
        }
    }
    F_001EBBF0(c);
}

// An element, at $s0. If it is on a side of the match's picture as a whole, all of it goes there.
inline void Element(lifted::Context& c) {
    const u32 element = u32(c.r[16]), draw = g_draws[element], layer = u32(generated::ReadU8(element + 0x14));
    const auto packet = [=] { return u32(generated::ReadU32(u32(generated::ReadU32(element + 0x1C)))) & 0x1FFFFFFF; };
    generated::Write32(element + 8, draw);
    const u32 from = packet();
    lifted::Call(c, draw);
    const float k = ps2host::hud::Squeeze(), distance = Float(element);
    const bool match = layer == 3 && distance > 4100 && distance < 4300 && std::abs(distance - 4248) >= 1;
    const std::vector<Strip> strips = Strips(from, packet(), k);
    Box all{1 << 16, 1 << 16, 0, 0};
    for (const Strip& strip : strips) all = Around(strip, all);
    const Goes whole = match && draw != kSprites ? Side(all) : Goes::kMiddle;
    for (const Strip& strip : strips) {
        const Box box = Around(strip);
        const bool mark = match && OverPlayer(strip);
        const Goes side = match && !mark && whole == Goes::kMiddle ? Side(box) : whole;
        Place(strip, Where(box, Picture(strip), distance <= 0, side), mark ? (box.left + box.right) / 2 : kCentre, k);
    }
}

}  // namespace widescreen
