/*
 * The port's sound (--audio): the SPU2's mixed output (spu2.cpp) played through
 * the system's audio engine (WASAPI, shared mode), or its wave device (waveOut)
 * where that cannot open.
 *
 * The SPU2 produces samples as the IOP runs, in bursts (a frame's worth, or a
 * half-buffer's), by the emulated clock; the device takes them at its own,
 * steadily. Between the two is a ring: AudioFrames puts the samples in, an
 * audio thread takes them out as the device asks. The ring is kept near a
 * target fill (target_frames: enough to ride out a burst and a late frame) by
 * playing it a little faster or slower than it came - at most half a percent,
 * a pitch no one hears - so a clock's drift never builds into lag. An empty
 * ring plays silence, faded out over a few samples rather than cut off, and
 * fills to the target again before it plays on. What the SPU2 then makes up
 * for a hitch is dropped, not played late (audio_ring.h).
 *
 * --audio-wav records the SPU2's output itself to a WAV file, instead of (or as
 * well as) playing it: how sound is checked without anyone listening
 * (tools/audiocheck.py).
 *
 * PS2HOST_AUDIO_LOG=1: every two seconds, how the sound came and went.
 * PS2HOST_AUDIO_MUTE=1: played (the device measured) but silent.
 * PS2HOST_AUDIO_LATENCY_MS=n: the ring's target, 20 to 250 ms.
 * PS2HOST_AUDIO_WAVEOUT=1: the wave device even where WASAPI would open.
 */

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#undef small            // rpcndr.h's, through the COM headers; run.h names a parameter so

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ps2host/audio_ring.h"
#include "ps2host/music.h"
#include "ps2host/run.h"
#include "ps2host/settings.h"
#include "ps2host/timeline.h"

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ole32.lib")

namespace ps2host {

namespace {

constexpr int kRate = AudioRing::kRate;

struct Device {
    AudioRing ring;
    bool mute = false;
    // PS2HOST_AUDIO_LOG's, from the writer's side.
    unsigned batches = 0;
    unsigned long long dropped = 0;
    double longest_ms = 0;
    std::atomic<bool> open{false}, stop{false};
    std::atomic<int> opened{0};         // the audio thread's answer: 1 a device, -1 none
    std::thread thread;
    std::FILE* wav = nullptr;
    unsigned long long wav_frames = 0;
    std::chrono::steady_clock::time_point last_batch{};

    ~Device() { Close(); }
    void Close() {
        stop = true;
        if (thread.joinable()) thread.join();
        open = false;
        if (!wav) return;
        WriteHeader(unsigned(wav_frames * 4));
        std::fclose(wav);
        wav = nullptr;
    }
    void WriteHeader(unsigned data) {
        unsigned char h[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
                               16, 0, 0, 0, 1, 0, 2, 0, 0x80, 0xBB, 0, 0, 0, 0xEE, 2, 0,
                               4, 0, 16, 0, 'd', 'a', 't', 'a', 0, 0, 0, 0};
        const unsigned riff = 36 + data;
        std::memcpy(h + 4, &riff, 4);
        std::memcpy(h + 40, &data, 4);
        std::fseek(wav, 0, SEEK_SET);
        std::fwrite(h, 1, 44, wav);
        std::fseek(wav, 0, SEEK_END);
    }
    void Render(float* out, unsigned frames) {
        ring.Render(out, frames);
        if (mute) std::fill(out, out + 2 * frames, 0.0f);
    }
};

Device& D() {
    static Device device;
    return device;
}

// PS2HOST_AUDIO_LOG: every two seconds, from the writer's side.
void LogStats(Device& d) {
    static auto since = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    if (now - since < std::chrono::seconds(2)) return;
    since = now;
    AudioRing& r = d.ring;
    const int fewest = r.fewest_ms.exchange(1 << 30);
    std::fprintf(stderr, "[audio] %u batches, longest wait %.1f ms; ring %d-%d ms (target %u), ran dry %u times, "
                         "%llu frames dropped, rate %.4f-%.4f\n",
                 std::exchange(d.batches, 0u), std::exchange(d.longest_ms, 0.0), fewest == (1 << 30) ? 0 : fewest,
                 r.most_ms.exchange(0), r.target_frames * 1000 / kRate, r.ran_dry.exchange(0),
                 std::exchange(d.dropped, 0ull), r.stretch_min.exchange(1), r.stretch_max.exchange(1));
}

// ---------------------------------------------------------------- WASAPI

// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, without ksuser.lib.
const GUID kFloatFormat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

template <typename T>
void Release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// Plays until stopped; false if the device could not be opened at all (the
// caller falls back to waveOut). A device that goes away (headphones pulled)
// is opened again - the default one, whatever it now is.
bool RunWasapi(Device& d) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return false;
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool ever = false;
    while (!d.stop) {
        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device = nullptr;
        IAudioClient* client = nullptr;
        IAudioRenderClient* render = nullptr;
        ISimpleAudioVolume* volume = nullptr;
        bool ok = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                             __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) &&
                  SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
                  SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                             reinterpret_cast<void**>(&client)));
        UINT32 buffer_frames = 0;
        if (ok) {
            // 48 kHz float stereo, the system converting to its mix format
            // (another rate, more channels) where that differs.
            WAVEFORMATEXTENSIBLE f = {};
            f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
            f.Format.nChannels = 2;
            f.Format.nSamplesPerSec = kRate;
            f.Format.wBitsPerSample = 32;
            f.Format.nBlockAlign = 8;
            f.Format.nAvgBytesPerSec = kRate * 8;
            f.Format.cbSize = sizeof f - sizeof f.Format;
            f.Samples.wValidBitsPerSample = 32;
            f.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
            f.SubFormat = kFloatFormat;
            const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            ok = SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 200000 /* 20 ms */, 0,
                                              &f.Format, nullptr)) &&
                 SUCCEEDED(client->SetEventHandle(event)) && SUCCEEDED(client->GetBufferSize(&buffer_frames)) &&
                 SUCCEEDED(client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render)));
        }
        if (ok) {
            if (SUCCEEDED(client->GetService(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&volume)))) {
                // PS2HOST_AUDIO_RESET_VOLUME=1: this program's volume in the
                // mixer back to full (an earlier build's mute set it to
                // nothing, and the mixer keeps it).
                if (std::getenv("PS2HOST_AUDIO_RESET_VOLUME")) volume->SetMasterVolume(1.0f, nullptr);
                float level = 1;
                volume->GetMasterVolume(&level);
                if (!ever)
                    std::fprintf(stderr, "[audio] playing (WASAPI, %.0f ms buffer, %u ms target); this program's "
                                         "volume in the system's mixer %.0f%%\n",
                                 1000.0 * buffer_frames / kRate, d.ring.target_frames * 1000 / kRate, 100.0 * level);
            }
            ever = true;
            d.opened.store(1);
            BYTE* out = nullptr;
            if (SUCCEEDED(render->GetBuffer(buffer_frames, &out)))
                render->ReleaseBuffer(buffer_frames, AUDCLNT_BUFFERFLAGS_SILENT);
            ok = SUCCEEDED(client->Start());
        }
        while (ok && !d.stop) {
            WaitForSingleObject(event, 100);
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding))) break;      // the device went away
            const UINT32 room = buffer_frames - padding;
            if (!room) continue;
            BYTE* out = nullptr;
            if (FAILED(render->GetBuffer(room, &out))) break;
            d.Render(reinterpret_cast<float*>(out), room);
            render->ReleaseBuffer(room, 0);
        }
        if (client) client->Stop();
        Release(volume);
        Release(render);
        Release(client);
        Release(device);
        Release(enumerator);
        if (!ever) break;                   // never opened: waveOut instead
        if (!d.stop) std::this_thread::sleep_for(std::chrono::milliseconds(500));   // a new default device
    }
    CloseHandle(event);
    CoUninitialize();
    return ever;
}

// ---------------------------------------------------------------- waveOut

void RunWaveOut(Device& d) {
    constexpr int kBuffers = 4;
    constexpr unsigned kFrames = 480;           // 10 ms each
    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = kRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 4;
    format.nAvgBytesPerSec = kRate * 4;
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HWAVEOUT out = nullptr;
    if (waveOutOpen(&out, WAVE_MAPPER, &format, DWORD_PTR(event), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        CloseHandle(event);
        d.opened.store(-1);
        return;
    }
    std::fprintf(stderr, "[audio] playing (waveOut, %u ms target)\n", d.ring.target_frames * 1000 / kRate);
    d.opened.store(1);
    WAVEHDR headers[kBuffers] = {};
    std::vector<short> data[kBuffers];
    std::vector<float> scratch(kFrames * 2);
    for (int i = 0; i < kBuffers; ++i) {
        data[i].assign(kFrames * 2, 0);
        headers[i].lpData = reinterpret_cast<LPSTR>(data[i].data());
        headers[i].dwBufferLength = kFrames * 4;
        headers[i].dwFlags = WHDR_DONE;
    }
    while (!d.stop) {
        for (int i = 0; i < kBuffers; ++i) {
            WAVEHDR& h = headers[i];
            if (!(h.dwFlags & WHDR_DONE)) continue;
            if (h.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(out, &h, sizeof h);
            d.Render(scratch.data(), kFrames);
            for (unsigned k = 0; k < kFrames * 2; ++k)
                data[i][k] = short(std::lrint(std::clamp(scratch[k], -1.0f, 1.0f) * 32767.0f));
            h.dwFlags = 0;
            waveOutPrepareHeader(out, &h, sizeof h);
            waveOutWrite(out, &h, sizeof h);
        }
        WaitForSingleObject(event, 20);
    }
    waveOutReset(out);
    for (WAVEHDR& h : headers)
        if (h.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(out, &h, sizeof h);
    waveOutClose(out);
    CloseHandle(event);
}

}  // namespace

void CloseAudio() { D().Close(); }

bool OpenAudio() {
    Device& d = D();
    d.mute = std::getenv("PS2HOST_AUDIO_MUTE") != nullptr;
    d.ring.log = std::getenv("PS2HOST_AUDIO_LOG") != nullptr;
    SetAudioVolume(AudioVolume());
    d.ring.level = d.ring.volume;
    if (const char* ms = std::getenv("PS2HOST_AUDIO_LATENCY_MS"))
        d.ring.target_frames = unsigned(kRate * std::clamp(std::atoi(ms), 20, 250) / 1000);
    const bool wave_only = std::getenv("PS2HOST_AUDIO_WAVEOUT") != nullptr;
    d.thread = std::thread([&d, wave_only] {
        timeline::NameThread("audio");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        if (wave_only || !RunWasapi(d)) RunWaveOut(d);
    });
    // Until the thread says whether a device opened.
    while (d.opened.load() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (d.opened.load() < 0) {
        d.stop = true;
        d.thread.join();
        return false;
    }
    d.open = true;
    return true;
}

bool OpenWavDump(const std::string& path) {
    Device& d = D();
    d.wav = std::fopen(path.c_str(), "wb");
    if (!d.wav) return false;
    d.WriteHeader(0);
    return true;
}

void AudioResync() { D().ring.resync = true; }

int AudioVolume() { return std::clamp((std::atoi(Setting("volume", "100").c_str()) + 5) / 10 * 10, 0, 100); }

void SetAudioVolume(int percent) {
    if (percent != AudioVolume()) SetSetting("volume", std::to_string(percent));
    // Squared: half way sounds about half as loud.
    D().ring.volume = float(percent * percent) / 10000.0f;
}

bool AudioActive() {
    Device& d = D();
    return d.open || d.wav;
}

void AudioFrames(const short* frames, unsigned count) {
    Device& d = D();
    // PS2HOST_MUSIC_TEST=file.mp3: that MP3 played over the game from its
    // first sound (music.h's check).
    static const bool music_test = [] {
        if (const char* path = std::getenv("PS2HOST_MUSIC_TEST")) MusicPlay(path);
        return true;
    }();
    (void)music_test;
    // The host's music mixed in (music.h): into a copy, the SPU2's own as it is.
    static thread_local std::vector<short> mixed;
    if (MusicMixing()) {
        mixed.assign(frames, frames + 2 * std::size_t(count));
        MusicMix(mixed.data(), count);
        frames = mixed.data();
    }
    if (d.wav) {
        std::fwrite(frames, 4, count, d.wav);
        d.wav_frames += count;
    }
    if (!d.open) return;
    if (d.ring.log) {
        const auto now = std::chrono::steady_clock::now();
        if (d.last_batch.time_since_epoch().count())
            d.longest_ms = std::max(d.longest_ms, std::chrono::duration<double, std::milli>(now - d.last_batch).count());
        d.last_batch = now;
        ++d.batches;
        LogStats(d);
    }
    if (const unsigned late = d.ring.skipped.exchange(0))
        std::fprintf(stderr, "[audio] %u ms of sound skipped after a hitch\n", late * 1000 / kRate);
    // What the ring cannot hold (the emulation far ahead of the device: virtual
    // time) is dropped.
    d.dropped += d.ring.Write(frames, count);
}

}  // namespace ps2host
