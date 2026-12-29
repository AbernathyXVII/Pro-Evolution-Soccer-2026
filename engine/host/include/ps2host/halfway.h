#pragma once
/*
 * The picture half way between two of a game's steps, made from the display lists each sent (Vif1Chain): for a game
 * that draws at every blank, 60 times a second, and builds its lists anew each time, to be shown at 120.
 *
 * What moves is in the lists as matrices - one UNPACK of four vectors to the double buffer (FLG) for each, a model's
 * own space to the camera's or to the world - beside the address the model's vertices are read from. A little is
 * in vertices the game has put on the screen itself (a player's shadow on the grass, the radar).
 *
 * A list is cut into pieces, one from each BASE to the next, and a piece of this step's is matched with the last
 * step's that has the same codes and the same model, in the list that drew the same thing: players share their
 * models, so of the lists with one in common it is the nearest in the world. The matched pieces' matrices are set half
 * way between the two. A piece with no match - a player drawn in more detail than before - goes along with the nearest
 * matched one of its list; a list with none - a player come into the picture - stays where this step has it, seen from
 * half way along the camera's move. All else is this step's.
 *
 * There is no such picture where the camera cut, nor where nothing moved.
 */

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include "ps2host/display_list.h"

namespace ps2host::halfway {

struct Shape {
    u32 models = 0;                 // read from this address up: a model (below it, the lists' own memory)
    u32 halves = 0;                 // the bit of a VU address that tells the halves of the game's own double buffer apart
    u32 camera = 0;                 // the UNPACK of the camera's own matrix, not to the double buffer
    std::vector<u32> numbers;       // UNPACKs of plain numbers that change with the camera (the view's scale, its fog)
    float far = 100.0f;             // moved further than this in a step: another thing's (the game's units)
    float cut = 250.0f;             // the camera, further than this: cut to another place
    float turn = 12.0f;             // or turned by more degrees than this
};

struct Item {
    enum Kind : u32 { kMatrix, kNumbers, kPackets } kind;
    u32 at, words;
};

struct Piece {
    u64 key = 1469598103934665603ull;       // its codes', and its model's address
    bool model = false;
    u32 first = 0, end = 0;                 // its items
};

struct List {
    std::shared_ptr<const Vif1Chain> chain;
    std::vector<Piece> pieces;
    std::vector<Item> items;
    u64 key = 0;
    bool model = false;
};

struct Step {
    std::vector<List> lists;
    bool seen = false;              // it has a camera
    float camera[16] = {};
};

/* What came of it, for a trace. */
struct Result {
    u32 models = 0, matched = 0;    // pieces with matrices, and those matched
    u32 changed = 0;                // words set half way
    float moved = 0, turned = 0;    // the camera, in the step
    bool cut = false;
};

inline u64 Mix(u64 key, u32 word) { return (key ^ word) * 1099511628211ull; }

/* Whether a DIRECT's data is GIF packets with registers written one by one (A+D): the game's own vertices are
   there. `image`: quadwords of an image still to come, from one DIRECT to the next. */
inline bool Registers(const u32* w, u32 words, u32& image) {
    bool any = false, whole = image == 0;
    for (u32 i = 0; i < words;) {
        if (image) {
            const u32 n = std::min(image, (words - i) / 4);
            image -= n;
            i += 4 * n;
            if (!n) break;
            continue;
        }
        const u64 tag = w[i] | u64(w[i + 1]) << 32;
        const u32 loops = u32(tag & 0x7FFF), format = u32(tag >> 58) & 3, each = u32(tag >> 60) ? u32(tag >> 60) : 16;
        const u32 data = format == 0 ? loops * each : format == 1 ? (loops * each + 1) / 2 : loops;
        i += 4;
        if (format >= 2 || data > (words - i) / 4) {
            image = data;
            continue;
        }
        any |= format == 0 && data;
        i += 4 * data;
    }
    return any && whole;
}

/* Cuts a chain into `list` (its `chain` left to the caller). A MARK is taken out: returned, or -1 (the last). */
inline int Read(Vif1Chain& chain, const Shape& shape, List& list) {
    list.pieces.clear();
    list.items.clear();
    list.key = Piece{}.key;
    list.model = false;
    std::vector<u32>& w = chain.words;
    int mark = -1;
    u32 image = 0, run = 0, run_at = 0;
    Piece piece;
    bool empty = true;
    const auto close = [&] {
        piece.end = u32(list.items.size());
        list.key = Mix(Mix(list.key, u32(piece.key)), u32(piece.key >> 32));
        list.model |= piece.model;
        list.pieces.push_back(piece);
        piece = Piece{};
        piece.first = u32(list.items.size());
        empty = true;
    };
    for (u32 i = 0; i < w.size();) {
        const u32 code = w[i], cmd = (code >> 24) & 0x7F, words = VifDataWords(code), at = i + 1;
        if (words > w.size() - at) break;
        while (run < chain.runs.size() && i - run_at >= chain.runs[run].first) run_at += chain.runs[run++].first;
        if (cmd == 0x03 && !empty) close();                     // BASE
        if (cmd == 0x07) {                                      // MARK
            mark = int(code & 0xFFFF);
            w[i] = 0;
        } else {
            const u32 from = run < chain.runs.size() ? chain.runs[run].second + 4 * (i - run_at) : 0;
            if (cmd && !piece.model && from >= shape.models) {
                piece.model = true;
                piece.key = Mix(piece.key, from);
            }
            // (Which half a piece goes to depends on how many came before it.)
            const bool placed = cmd == 0x03 || cmd == 0x04 || ((cmd & 0x60) == 0x60 && !(code & 0x8000));   // BASE, ITOP
            if (cmd) piece.key = Mix(piece.key, placed ? code & ~shape.halves : code);
            empty = false;
            if (code == shape.camera || (code & 0x7FFF8000u) == 0x6C048000u) list.items.push_back({Item::kMatrix, at, 16});
            else if (std::find(shape.numbers.begin(), shape.numbers.end(), code) != shape.numbers.end())
                list.items.push_back({Item::kNumbers, at, words});
            else if ((cmd == 0x50 || cmd == 0x51) && Registers(&w[at], words, image))
                list.items.push_back({Item::kPackets, at, words});
        }
        i = at + words;
    }
    if (!empty) close();
    return mark;
}

/* A matrix from a model's space to the camera's (its depth twice, z and w); the others are to the world. */
inline bool Viewed(const float* m) { return m[3] == m[2] && m[7] == m[6] && m[11] == m[10] && m[15] == m[14]; }

inline void Floats(const List& list, const Item& item, float* m) { std::memcpy(m, &list.chain->words[item.at], 64); }

/* The step's camera: the matrix most of its models have, all that stands still in the world. */
inline void FindCamera(Step& step) {
    static thread_local std::unordered_map<u64, u32> times;
    times.clear();
    u32 most = 1;
    step.seen = false;
    for (const List& list : step.lists)
        for (const Item& item : list.items) {
            if (item.kind != Item::kMatrix) continue;
            u64 key = 0;
            for (u32 k = 0; k < 16; ++k) key = Mix(key, list.chain->words[item.at + k]);
            const u32 n = ++times[key];
            if (n <= most) continue;
            float m[16];
            Floats(list, item, m);
            if (!Viewed(m)) continue;
            most = n;
            step.seen = true;
            std::memcpy(step.camera, m, sizeof m);
        }
}

/* The way back out of a matrix (the camera's: to the world): its axes' inverse. */
struct Eye {
    bool seen = false;
    float back[9] = {}, at[3] = {};
    Eye(const float* m, bool there) {
        const float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
        const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
        seen = there && std::fabs(det) > 1e-7f;
        if (!seen) return;
        const float to[9] = {e * i - f * h, c * h - b * i, b * f - c * e, f * g - d * i, a * i - c * g,
                             c * d - a * f, d * h - e * g, b * g - a * h, a * e - b * d};
        for (int k = 0; k < 9; ++k) back[k] = to[k] / det;
        for (int k = 0; k < 3; ++k) at[k] = m[12 + k];
    }
    /* Where in the world a matrix puts its model. */
    void Place(const float* m, float* out) const {
        if (!seen || !Viewed(m)) {
            std::copy_n(m + 12, 3, out);
            return;
        }
        const float v[3] = {m[12] - at[0], m[13] - at[1], m[14] - at[2]};
        for (int k = 0; k < 3; ++k) out[k] = v[0] * back[k] + v[1] * back[3 + k] + v[2] * back[6 + k];
    }
};

inline float Apart(const float* a, const float* b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

/* `out`: half way from `x` to `y`, each axis as long as it was. */
inline void Half(const float* x, const float* y, float* out) {
    for (int r = 0; r < 16; r += 4) {
        float xx = 0, yy = 0, zz = 0;
        for (int k = r; k < r + 4; ++k) {
            out[k] = 0.5f * (x[k] + y[k]);
            if (k < r + 3) xx += x[k] * x[k], yy += y[k] * y[k], zz += out[k] * out[k];
        }
        if (r < 12 && zz > 0)
            for (int k = r; k < r + 4; ++k) out[k] *= 0.5f * (std::sqrt(xx) + std::sqrt(yy)) / std::sqrt(zz);
    }
}

/* What moves with a matrix: from where it was in this step to half way back. */
struct Along {
    Eye from;
    float turn[9] = {}, to[3] = {};
    Along(const float* now, const float* half, bool there) : from(now, there) {
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                turn[3 * r + c] = from.back[3 * r] * half[c] + from.back[3 * r + 1] * half[4 + c] + from.back[3 * r + 2] * half[8 + c];
        for (int c = 0; c < 3; ++c) to[c] = half[12 + c];
    }
    void Move(float* m) const {
        const bool viewed = Viewed(m);
        for (int k = 0; k < 3; ++k) m[12 + k] -= from.at[k];
        for (int r = 0; r < 16; r += 4) {
            const float v[3] = {m[r], m[r + 1], m[r + 2]};
            for (int c = 0; c < 3; ++c) m[r + c] = v[0] * turn[c] + v[1] * turn[3 + c] + v[2] * turn[6 + c] + (r == 12 ? to[c] : 0.0f);
            if (viewed) m[r + 3] = m[r + 2];
        }
    }
};

/* The degrees between column `k` of two matrices' axes. */
inline float Turned(const float* a, const float* b, int k) {
    float ab = 0, aa = 0, bb = 0;
    for (int i = k; i < 12; i += 4) ab += a[i] * b[i], aa += a[i] * a[i], bb += b[i] * b[i];
    return aa > 0 && bb > 0 ? std::acos(std::clamp(ab / std::sqrt(aa * bb), -1.0f, 1.0f)) * 57.29578f : 0.0f;
}

class Blend {
public:
    Blend(const Step& before, const Step& now, const Shape& shape)
        : before_(before), now_(now), shape_(shape), from_(before.camera, before.seen), to_(now.camera, now.seen) {
        Half(before.camera, now.camera, half_);
    }

    Result Between(std::vector<std::shared_ptr<const Vif1Chain>>& between) {
        between.clear();
        if (before_.seen != now_.seen) result_.cut = true;
        if (from_.seen && to_.seen) Camera();
        if (!result_.cut) {
            Match();
            for (u32 i = 0; i < now_.lists.size(); ++i) Halve(i);
        }
        result_.changed = u32(changes_.size());
        if (changes_.empty()) return result_;
        for (const List& list : now_.lists) between.push_back(list.chain);
        std::shared_ptr<Vif1Chain> copy;
        for (std::size_t c = 0; c < changes_.size(); ++c) {
            const Change& change = changes_[c];
            if (!c || change.list != changes_[c - 1].list) {
                copy = std::make_shared<Vif1Chain>(*now_.lists[change.list].chain);
                between[change.list] = copy;
            }
            copy->words[change.at] = change.value;
        }
        return result_;
    }

private:
    struct Change { u32 list, at, value; };
    struct Bone { float was[16], now[16]; };

    void Camera() {
        const float *a = before_.camera, *b = now_.camera;
        const float none[16] = {};
        float ca[3], cb[3];
        from_.Place(none, ca);
        to_.Place(none, cb);
        result_.moved = Apart(ca, cb);
        result_.turned = std::max(Turned(a, b, 1), Turned(a, b, 2));
        result_.cut = !(result_.moved <= shape_.cut && result_.turned <= shape_.turn);
    }

    /* For each of this step's lists the last step's of the same thing: match_. */
    void Match() {
        struct Model { u64 key; u32 list, piece; };
        std::vector<Model> models;
        for (u32 x = 0; x < before_.lists.size(); ++x)
            for (u32 q = 0; q < before_.lists[x].pieces.size(); ++q)
                if (before_.lists[x].pieces[q].model) models.push_back({before_.lists[x].pieces[q].key, x, q});
        const auto less = [](const Model& a, const Model& b) { return a.key < b.key; };
        std::sort(models.begin(), models.end(), less);

        struct Pair { float apart; u32 now, before; };
        std::vector<Pair> pairs;
        std::vector<float> sum(before_.lists.size());
        std::vector<u32> count(before_.lists.size());
        std::vector<bool> used(before_.lists.size());
        match_.assign(now_.lists.size(), -1);
        for (u32 i = 0; i < now_.lists.size(); ++i) {
            const List& list = now_.lists[i];
            if (!list.model) continue;
            std::fill(count.begin(), count.end(), 0);
            std::fill(sum.begin(), sum.end(), 0.0f);
            for (const Piece& p : list.pieces) {
                if (!p.model) continue;
                float here[3], there[3];
                const bool placed = Place(list, p, to_, here);
                const auto same = std::equal_range(models.begin(), models.end(), Model{p.key, 0, 0}, less);
                for (auto m = same.first; m != same.second; ++m) {
                    const List& last = before_.lists[m->list];
                    ++count[m->list];
                    if (placed && Place(last, last.pieces[m->piece], from_, there)) sum[m->list] += Apart(here, there);
                }
            }
            for (u32 x = 0; x < count.size(); ++x)
                if (count[x] && sum[x] <= shape_.far * float(count[x])) pairs.push_back({sum[x] / float(count[x]), i, x});
        }
        // The nearest two first: a thing come into the picture takes no other's place.
        std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) {
            return a.apart != b.apart ? a.apart < b.apart : a.now != b.now ? a.now < b.now : a.before < b.before;
        });
        for (const Pair& p : pairs)
            if (match_[p.now] < 0 && !used[p.before]) {
                match_[p.now] = int(p.before);
                used[p.before] = true;
            }
        // With no model of its own, the first that looks the same.
        for (u32 i = 0; i < now_.lists.size(); ++i)
            for (u32 x = 0; !now_.lists[i].model && match_[i] < 0 && x < before_.lists.size(); ++x)
                if (!used[x] && !before_.lists[x].model && before_.lists[x].key == now_.lists[i].key) {
                    match_[i] = int(x);
                    used[x] = true;
                }
    }

    static bool Place(const List& list, const Piece& p, const Eye& eye, float* out) {
        for (u32 k = p.first; k < p.end; ++k) {
            if (list.items[k].kind != Item::kMatrix) continue;
            float m[16];
            Floats(list, list.items[k], m);
            eye.Place(m, out);
            return true;
        }
        return false;
    }

    void Halve(u32 i) {
        const List& list = now_.lists[i];
        const List* last = match_[i] < 0 ? nullptr : &before_.lists[u32(match_[i])];
        std::vector<const Piece*> alone;
        bones_.clear();
        u32 next = 0;
        for (const Piece& p : list.pieces) {
            const Piece* q = nullptr;
            const u32 pieces = last ? u32(last->pieces.size()) : 0;
            for (u32 k = 0; k < pieces && !q; ++k)
                if (last->pieces[(next + k) % pieces].key == p.key) {
                    next = (next + k) % pieces;
                    q = &last->pieces[next++];
                }
            const std::size_t start = changes_.size(), bones = bones_.size();
            bool matrices = false, fits = q && q->end - q->first == p.end - p.first;
            for (u32 k = p.first; k < p.end; ++k) matrices |= list.items[k].kind == Item::kMatrix;
            for (u32 k = p.first; k < p.end && fits; ++k) fits = Item_(i, list, list.items[k], *last, last->items[q->first + (k - p.first)]);
            if (p.model && matrices) {
                ++result_.models;
                result_.matched += fits;
            }
            if (fits) continue;
            changes_.resize(start);
            bones_.resize(bones);
            alone.push_back(&p);
        }
        for (const Piece* p : alone)
            for (u32 k = p->first; k < p->end; ++k)
                if (list.items[k].kind == Item::kMatrix) GoesAlong(i, list, list.items[k]);
    }

    void Set(u32 list, u32 at, float v) {
        u32 word;
        std::memcpy(&word, &v, 4);
        if (word != now_.lists[list].chain->words[at]) changes_.push_back({list, at, word});
    }

    /* `item` half way from `was`; false where it is not the same thing. */
    bool Item_(u32 i, const List& list, const Item& item, const List& last, const Item& was) {
        if (was.kind != item.kind || was.words != item.words) return false;
        const u32 *a = &last.chain->words[was.at], *b = &list.chain->words[item.at];
        if (!std::memcmp(a, b, std::size_t(item.words) * 4) && item.kind != Item::kMatrix) return true;
        if (item.kind == Item::kPackets) {
            Packets(i, a, b, item);
            return true;
        }
        float x[16], y[16];
        std::memcpy(x, a, std::size_t(item.words) * 4);
        std::memcpy(y, b, std::size_t(item.words) * 4);
        if (item.kind == Item::kMatrix) {
            float was_at[3], is_at[3];
            from_.Place(x, was_at);
            to_.Place(y, is_at);
            if (!(Apart(was_at, is_at) <= shape_.far)) return false;
            bones_.emplace_back();
            std::memcpy(bones_.back().was, x, sizeof x);
            std::memcpy(bones_.back().now, y, sizeof y);
            Way(x, y, x);
            for (u32 k = 0; k < 16; ++k) Set(i, item.at + k, x[k]);
            return true;
        }
        for (u32 k = 0; k < item.words; ++k)
            if (std::fabs(x[k] - y[k]) > 0.1f * std::max(std::fabs(x[k]), std::fabs(y[k]))) return false;       // another's
        for (u32 k = 0; k < item.words; ++k) Set(i, item.at + k, 0.5f * (x[k] + y[k]));
        return true;
    }

    /* `out`: the matrix half way from `x` to `y` - turned by more than 60 degrees in the step (a ball), as it is in
       this one but for its place. */
    void Way(const float* x, const float* y, float* out) const {
        bool over = false;
        for (int r = 0; r < 12; r += 4) {
            const float xy = x[r] * y[r] + x[r + 1] * y[r + 1] + x[r + 2] * y[r + 2];
            const float xx = x[r] * x[r] + x[r + 1] * x[r + 1] + x[r + 2] * x[r + 2];
            const float yy = y[r] * y[r] + y[r + 1] * y[r + 1] + y[r + 2] * y[r + 2];
            over |= !(xy >= 0.5f * std::max(xx, yy));
        }
        float half[16];
        Half(x, y, half);
        if (over) {
            float turned[16];
            std::memcpy(turned, y, sizeof turned);
            if (from_.seen && to_.seen && Viewed(y)) Along(now_.camera, half_, true).Move(turned);
            std::memcpy(half, turned, 48);
        }
        std::memcpy(out, half, sizeof half);
    }

    /* A matrix with no match: as the same one, or the nearest, of its list's matched goes; with none, as the world
       does, seen from half way. */
    void GoesAlong(u32 i, const List& list, const Item& item) {
        float m[16], half[16];
        Floats(list, item, m);
        const Bone* nearest = nullptr;
        for (const Bone& bone : bones_) {
            if (Viewed(bone.now) != Viewed(m)) continue;
            if (!std::memcmp(bone.now, m, sizeof m)) {
                Way(bone.was, bone.now, half);
                for (u32 k = 0; k < 16; ++k) Set(i, item.at + k, half[k]);
                return;
            }
            if (!nearest || Apart(bone.now + 12, m + 12) < Apart(nearest->now + 12, m + 12)) nearest = &bone;
        }
        if (nearest) Way(nearest->was, nearest->now, half);
        else if (from_.seen && to_.seen && Viewed(m)) std::memcpy(half, half_, sizeof half);
        else return;
        const Along along(nearest ? nearest->now : now_.camera, half, true);
        if (!along.from.seen) return;
        along.Move(m);
        for (u32 k = 0; k < 16; ++k) Set(i, item.at + k, m[k]);
    }

    /* Vertices on the screen already, all of a DIRECT's or none: half way where each moved a little (1/16ths of a
       pixel) and has the same place of its texture (S/Q, T/Q). */
    void Packets(u32 i, const u32* a, const u32* b, const Item& item) {
        constexpr int kFar = 24 * 16;
        const std::size_t start = changes_.size();
        const auto number = [](u32 word) { float v; std::memcpy(&v, &word, 4); return v; };
        const auto stop = [&] { changes_.resize(start); };
        const auto put = [&](u32 at, u32 value) { if (value != b[at]) changes_.push_back({i, item.at + at, value}); };
        for (u32 w = 0; w + 4 <= item.words;) {
            if (std::memcmp(a + w, b + w, 16)) return stop();
            const u64 tag = b[w] | u64(b[w + 1]) << 32, regs = b[w + 2] | u64(b[w + 3]) << 32;
            const u32 loops = u32(tag & 0x7FFF), format = u32(tag >> 58) & 3, each = u32(tag >> 60) ? u32(tag >> 60) : 16;
            w += 4;
            if (format) {
                w += 4 * (format == 1 ? (loops * each + 1) / 2 : loops);
                continue;
            }
            u32 st = 0, q = 0;          // where the vertex's own were written (0: not)
            for (u32 n = 0; n < loops * each && w + 4 <= item.words; ++n, w += 4) {
                if (((regs >> (4 * (n % each))) & 15) != 14) continue;
                const u32 reg = b[w + 2] & 0xFF;
                if ((a[w + 2] & 0xFF) != reg) return stop();
                if (reg == 0x02) st = w;
                if (reg == 0x01) q = w + 1;
                if (reg != 0x04 && reg != 0x05 && reg != 0x0C && reg != 0x0D) continue;
                const int ax = int(a[w] & 0xFFFF), ay = int(a[w] >> 16), bx = int(b[w] & 0xFFFF), by = int(b[w] >> 16);
                if (std::abs(ax - bx) > kFar || std::abs(ay - by) > kFar) return stop();
                put(w, u32((ax + bx) / 2) | u32((ay + by) / 2) << 16);
                const u32 depth = reg == 0x04 || reg == 0x0C ? 0xFFFFFFu : ~0u;
                put(w + 1, (b[w + 1] & ~depth) | u32((u64(a[w + 1] & depth) + (b[w + 1] & depth)) / 2));
                if (st && q) {
                    const float qa = number(a[q]), qb = number(b[q]);
                    for (u32 k = st; k < st + 2; ++k) {
                        const float va = number(a[k]), vb = number(b[k]);
                        if (!(std::fabs(va / qa - vb / qb) < 0.1f)) return stop();
                        Set(i, item.at + k, 0.5f * (va + vb));
                    }
                    Set(i, item.at + q, 0.5f * (qa + qb));
                }
                st = q = 0;
            }
        }
    }

    const Step &before_, &now_;
    const Shape& shape_;
    const Eye from_, to_;
    float half_[16] = {};           // the camera, half way
    std::vector<int> match_;
    std::vector<Bone> bones_;       // the list's matched matrices
    std::vector<Change> changes_;
    Result result_;
};

/* `between`: this step's lists set half way back to the last's - none where the camera cut or nothing moved. */
inline Result Between(const Step& before, const Step& now, const Shape& shape,
                      std::vector<std::shared_ptr<const Vif1Chain>>& between) {
    return Blend(before, now, shape).Between(between);
}

}  // namespace ps2host::halfway
