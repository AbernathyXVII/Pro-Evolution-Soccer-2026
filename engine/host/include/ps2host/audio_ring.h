/*
 * The port's sound between the SPU2 and the device (audio.cpp): a ring of
 * interleaved stereo floats, one writer (the SPU2's bursts), one reader (the
 * audio thread, as the device asks), the reader keeping it near a target fill.
 */
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace ps2host {

template <typename T>
void AtomicMax(std::atomic<T>& a, T v) {
    T now = a.load();
    while (v > now && !a.compare_exchange_weak(now, v)) {
    }
}
template <typename T>
void AtomicMin(std::atomic<T>& a, T v) {
    T now = a.load();
    while (v < now && !a.compare_exchange_weak(now, v)) {
    }
}

struct AudioRing {
    static constexpr int kRate = 48000;
    static constexpr unsigned kRingFrames = 1u << 15;       // 683 ms
    static constexpr double kMaxStretch = 0.005;            // the rate control's reach: +-0.5%
    static constexpr unsigned kFadeFrames = 96;             // 2 ms: into and out of silence, and over a jump
    static constexpr unsigned kLateFrames = kRate * 30 / 1000;  // beyond the target: not a burst, a hitch's

    std::vector<float> data = std::vector<float>(kRingFrames * 2);
    std::atomic<unsigned long long> written{0}, read{0};    // frames; they only ever grow
    unsigned target_frames = kRate * 60 / 1000;
    std::atomic<bool> resync{false};    // AudioResync: the backlog dropped at the next Render
    std::atomic<unsigned> skipped{0};   // frames of it dropped, for the writer's side to tell
    std::atomic<float> volume{1.0f};    // the player's

    bool log = false;                   // PS2HOST_AUDIO_LOG: the figures below kept
    std::atomic<unsigned> ran_dry{0};
    std::atomic<int> fewest_ms{1 << 30}, most_ms{0};
    std::atomic<double> stretch_min{1}, stretch_max{1};

    // The reader's state (the audio thread's alone).
    double phase = 0;                   // between the frame `read` and the next, 0-1
    double smoothed_fill = 0;           // the ring's fill, averaged over ~100 ms
    bool buffering = true;              // filling to the target before playing on
    float last[2] = {0, 0};             // the last frame played: faded out from
    float from[2] = {0, 0};             // what a fade in starts from: silence, or the sound a jump left
    unsigned fade = 0;                  // frames left of a fade in
    float level = 1.0f;                 // the volume as far as reached

    unsigned long long Filled() const { return written.load(std::memory_order_acquire) - read.load(std::memory_order_acquire); }

    /* `count` 16-bit frames in; the ones a full ring had no room for. */
    unsigned Write(const short* frames, unsigned count) {
        const unsigned long long w = written.load(std::memory_order_relaxed);
        const unsigned long long room = kRingFrames - 4 - (w - read.load(std::memory_order_acquire));
        const unsigned kept = unsigned(std::min<unsigned long long>(count, room));
        for (unsigned k = 0; k < kept; ++k) {
            const unsigned long long at = (w + k) % kRingFrames;
            data[2 * at] = frames[2 * k] * (1.0f / 32768.0f);
            data[2 * at + 1] = frames[2 * k + 1] * (1.0f / 32768.0f);
        }
        written.store(w + kept, std::memory_order_release);
        return count - kept;
    }

    // Catmull-Rom through four frames, at t (0-1) between the middle two.
    static float Cubic(float a, float b, float c, float d, float t) {
        return b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
    }

    /* `frames` stereo frames for the device, taken at the controlled rate. */
    void Render(float* out, unsigned frames) {
        const unsigned long long available = Filled();
        // The fill the rate control steers by: the ring's, smoothed - it jumps by a
        // whole batch each time the SPU2 delivers one.
        smoothed_fill += (double(available) - smoothed_fill) * 0.05;
        if (buffering) {
            if (available < target_frames) {
                std::fill(out, out + 2 * frames, 0.0f);
                return;
            }
            buffering = false;
            fade = kFadeFrames;
            from[0] = from[1] = 0;
            smoothed_fill = double(available);
        }
        // Late: after a hitch the SPU2 makes up at once the time the device
        // has played as silence. Kept, it would hold the sound that far behind
        // the picture for minutes (half a percent wins back 5 ms a second).
        if ((resync.exchange(false) || smoothed_fill > double(target_frames + kLateFrames)) && available > target_frames) {
            skipped += unsigned(available - target_frames);
            read.fetch_add(available - target_frames, std::memory_order_release);
            smoothed_fill = double(target_frames);
            fade = kFadeFrames;
            from[0] = last[0];
            from[1] = last[1];
        }
        // Faster when fuller than the target, slower when emptier: the step, in
        // ring frames per device frame.
        const double error = (smoothed_fill - double(target_frames)) / double(target_frames);
        const double step = 1.0 + std::clamp(error * kMaxStretch * 2.0, -kMaxStretch, kMaxStretch);
        if (log) {
            AtomicMin(stretch_min, step);
            AtomicMax(stretch_max, step);
        }
        unsigned long long at = read.load(std::memory_order_relaxed);
        const unsigned long long end = written.load(std::memory_order_acquire);
        auto frame = [&](unsigned long long n, int ch) { return data[2 * (n % kRingFrames) + ch]; };
        unsigned k = 0;
        for (; k < frames; ++k) {
            // Four frames around the position: at-1, at, at+1, at+2.
            if (at + 2 >= end) break;
            const float t = float(phase);
            for (int ch = 0; ch < 2; ++ch) {
                const float before = at ? frame(at - 1, ch) : frame(at, ch);
                float v = Cubic(before, frame(at, ch), frame(at + 1, ch), frame(at + 2, ch), t);
                if (fade) v += (from[ch] - v) * float(fade) / float(kFadeFrames);
                out[2 * k + ch] = v;
            }
            if (fade) --fade;
            last[0] = out[2 * k];
            last[1] = out[2 * k + 1];
            phase += step;
            const double whole = std::floor(phase);
            at += (unsigned long long)whole;
            phase -= whole;
        }
        read.store(at, std::memory_order_release);
        if (k < frames) {
            // Ran dry: what was playing fades to silence, and the ring fills to
            // the target before it plays again.
            if (log) ++ran_dry;
            for (unsigned n = 0; k < frames; ++k, ++n) {
                const float g = n < kFadeFrames ? float(kFadeFrames - n) / float(kFadeFrames) : 0.0f;
                out[2 * k] = last[0] * g;
                out[2 * k + 1] = last[1] * g;
            }
            last[0] = last[1] = 0;
            buffering = true;
        }
        const float wanted = volume.load(std::memory_order_relaxed);
        for (unsigned n = 0; n < frames; ++n) {
            level += (wanted - level) * 0.005f;             // over some 10 ms: a change without a click
            out[2 * n] *= level;
            out[2 * n + 1] *= level;
        }
        if (log) {
            const int ms = int(available * 1000 / kRate);
            AtomicMin(fewest_ms, ms);
            AtomicMax(most_ms, ms);
        }
    }
};

}  // namespace ps2host
