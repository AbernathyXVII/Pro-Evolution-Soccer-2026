/*
 * The CD/DVD services the IOP's file system module (cdvdfsv) provides to the EE,
 * as host RPC servers reading the user's disc image (disc.cpp).
 *
 * Each server's protocol is read from the game's own EE-side library, which
 * builds the request and reads the answer: Burnout 3's copy of the SDK's
 * libcdvd is at 0x0011E9A8-0x0011FD00. The servers are added one at a time, as
 * a game is seen to reach them.
 */

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <string>
#include <vector>

#include "ps2host/disc.h"
#include "ps2host/host.h"
#include "ps2host/memory.h"
#include "ps2host/run.h"

namespace ps2host {

std::vector<u8> CdStream(const std::vector<u8>& data);

namespace {

std::vector<u8> Word(u32 value) {
    return {u8(value), u8(value >> 8), u8(value >> 16), u8(value >> 24)};
}

u32 At(const std::vector<u8>& data, std::size_t offset) {
    u32 value = 0;
    if (offset + 4 <= data.size()) std::memcpy(&value, &data[offset], 4);
    return value;
}

// sceCdDiskReady (server 0x8000059C, procedure 0): sent the wait mode, answers
// the drive's state in one word - 2, SCECdComplete, when a disc is ready, and 6,
// SCECdNotReady, when there is none.
std::vector<u8> DiskReady(u32 /*procedure*/, const std::vector<u8>& /*data*/) {
    return Word(GuestDisc().IsOpen() ? 2 : 6);
}

// sceCdSearchFile (server 0x80000597, procedure 0). The request (0x12C bytes):
//   0x000  sceCdlFILE { u32 lsn; u32 size; char name[16]; u8 date[8]; }
//   0x024  the path, 256 bytes, NUL-terminated: "\\DATA\\CARS.BIN;1"
//   0x124  the EE address of this buffer, where the answer's file record goes
// The answer word is 1 when the file was found, 0 when not; the library then
// copies the record from the buffer to its caller.
std::vector<u8> SearchFile(u32 /*procedure*/, const std::vector<u8>& data) {
    if (data.size() < 0x128) return Word(0);
    const char* begin = reinterpret_cast<const char*>(&data[0x24]);
    const std::string path(begin, strnlen(begin, 256));
    Disc::File file;
    const bool found = GuestDisc().IsOpen() && GuestDisc().Find(path, &file);
    Note("cd search " + path, "CD: search " + path + (found ? "" : " (not found)"));
    if (!found) return Word(0);
    const u32 record = At(data, 0x124);
    Memory& m = GuestMemory();
    m.Write(record, file.lsn, 4);
    m.Write(record + 4, file.size, 4);
    // The name, as the directory has it: the path's last part.
    const std::size_t slash = path.find_last_of("\\/");
    const std::string name = path.substr(slash == std::string::npos ? 0 : slash + 1);
    for (u32 i = 0; i < 16; ++i)
        m.Write(record + 8 + i, i < name.size() ? u8(name[i]) : 0, 1);
    for (u32 i = 0; i < 8; ++i) m.Write(record + 24 + i, 0, 1);
    return Word(1);
}

u8 Bcd(int value) { return u8(((value / 10) << 4) | (value % 10)); }

// S-commands (server 0x80000593): the procedure is the command; each answers a
// result word, 1 for success, and the command's data after it. Read from the
// game's wrappers, each of which names its command and reply size.
std::vector<u8> SCommand(u32 procedure, const std::vector<u8>& /*data*/) {
    switch (procedure) {
        case 0x01: {                                    // sceCdReadClock: result, sceCdCLOCK
            // With --virtual-time the clock starts at a fixed date and follows
            // the virtual clock: games seed their random choices from it
            // (Burnout 3 its EA Trax playlist), and a scripted run must repeat.
            std::tm local{};
            if (VirtualClock()) {
                const std::time_t start = 1094558400;   // 2004-09-07 12:00:00 UTC, Burnout 3's release
                const std::time_t now = start + std::time_t(ClockNs() / 1000000000ull);
                gmtime_s(&local, &now);
            } else {
                const std::time_t now = std::time(nullptr);
                localtime_s(&local, &now);
            }
            std::vector<u8> reply = Word(1);
            // sceCdCLOCK { stat, second, minute, hour, pad, day, month, year }, BCD
            const u8 clock[8] = {0, Bcd(local.tm_sec), Bcd(local.tm_min), Bcd(local.tm_hour), 0,
                                 Bcd(local.tm_mday), Bcd(local.tm_mon + 1),
                                 Bcd(local.tm_year % 100)};
            reply.insert(reply.end(), clock, clock + 8);
            return reply;
        }
        case 0x03:                                      // sceCdGetDiskType
            return Word(!GuestDisc().IsOpen() ? 0x00 : GuestDisc().IsCd() ? 0x12 : 0x14);  // none, SCECdPS2CD, SCECdPS2DVD
        case 0x05: {                                    // sceCdTrayReq: result, tray state
            std::vector<u8> reply = Word(1);
            const std::vector<u8> closed = Word(0);
            reply.insert(reply.end(), closed.begin(), closed.end());
            return reply;
        }
        case 0x22:                                      // sceCdMmode: the media mode is set
            return Word(1);
        case 0x04:                                      // sceCdGetError: SCECdErNO
            // SDK 2.3's library reads one word, the error (Mister Mosquito,
            // 0x0010D9E0); every read here succeeds.
            return Word(0);
        default:
            Note("cd scmd " + std::to_string(procedure),
                 "CD: S-command " + std::to_string(procedure) + " (answered with zeros)");
            return {};
    }
}

// sceCdInit (server 0x80000592, procedure 0): sent the init mode; the drive is
// ready at once.
std::vector<u8> CdInit(u32 /*procedure*/, const std::vector<u8>& /*data*/) { return Word(1); }

// PES 5's dynamically loaded client binds IOP service 0x770.  Its module is
// the unnamed final member of MODULE.AFS: it is byte-for-byte AUDIO.IRX except
// for the archive's 32-byte loader prefix and its trailing padding.  The
// client-side contract is observable: its wrapper adds the SIF RPC prefix, so
// it sends 0x22200037 for the request carrying 0x22000037, then
// 0x22200027, which must answer 7.  It repeats this pair forever otherwise.
// The later 0x2220001B ready poll is reached after the language/start-game
// transition.  Its request has no arguments and the client retries it when it
// sees zero, exactly like the initial pair.  It must therefore report the same
// ready state; the data-bearing commands below it remain unimplemented until
// their request and reply buffers are decoded.
std::vector<u8> PesIop770(u32 procedure, const std::vector<u8>& data) {
    if (std::getenv("PS2HOST_PES770_LOG")) {
        std::fprintf(stderr, "[sif] PES 0x770 procedure 0x%08X, %u bytes:", unsigned(procedure),
                     unsigned(data.size()));
        for (std::size_t at = 0; at + 4 <= data.size() && at < 32; at += 4)
            std::fprintf(stderr, " %08X", unsigned(At(data, at)));
        std::fprintf(stderr, "\n");
    }
    switch (procedure) {
        case 0x22200037u:
            Note("pes iop 770 start", "IOP service 0x770: initial handshake accepted");
            return Word(7);
        case 0x22200027u:
            return Word(7);
        case 0x2220001Bu:
            return Word(7);
        default:
            Note("pes iop 770 " + std::to_string(procedure),
                 "IOP service 0x770: procedure " + std::to_string(procedure) +
                 " is not implemented yet (answered with zeros)");
            return {};
    }
}

// N-commands (server 0x80000595): the procedure is the command. Reads finish at
// once - the sectors are in EE memory when the call's end arrives.
//   1  sceCdRead: { u32 lsn, sectors, EE buffer, mode (trycount, spindlctrl,
//      datapattern, -), u32 EE address of the library's unaligned-ends record,
//      - }. cdvdfsv sends a buffer's 64-byte-aligned middle by DMA and its
//      ragged ends through that record { u32 length1, length2, dest1, dest2,
//      u8 bytes1[64], bytes2[64] }, which the library's completion copies out:
//      here every byte goes straight to the buffer and the record says none.
//  14  sceCdDiskReady (N): 2, SCECdComplete.
// How long a read takes the drive: a 24x CD's 3.6 MB/s, after a seek. Games
// time things by it - Mister Mosquito's stage loader moves a sound bank a
// jingle still plays from, which the seconds its reads take let end first.
// PS2HOST_DISC_SPEED=n: the drive n times as fast, for measuring what the
// drive's time costs a loading screen.
u64 DriveTimeNs(std::size_t bytes) {
    constexpr u64 kSeekNs = 2000000, kBytesPerSecond = 3686400;
    static const double speed = [] {
        const char* text = std::getenv("PS2HOST_DISC_SPEED");
        return text ? std::max(1.0, std::atof(text)) : 1.0;
    }();
    return u64(double(kSeekNs + u64(bytes) * 1000000000ull / kBytesPerSecond) / speed);
}

// Fast (FastDisc): an SSD's - the image is read in the time the RPC takes.
u64 ReadTimeNs(std::size_t bytes) {
    if (FastDisc()) return 50000 + u64(bytes) * 1000000000ull / (400ull << 20);
    return DriveTimeNs(bytes);
}



std::vector<u8> NCommand(u32 procedure, const std::vector<u8>& data) {
    Memory& m = GuestMemory();
    switch (procedure) {
        case 1: {
            if (data.size() < 20) return Word(0);
            const u32 lsn = At(data, 0), sectors = At(data, 4), buffer = At(data, 8);
            const u32 pattern = (At(data, 12) >> 16) & 0xFF, ends = At(data, 16);
            std::vector<u8> bytes(std::size_t(sectors) * Disc::PatternSize(pattern));
            const bool ok = GuestDisc().IsOpen() &&
                            GuestDisc().ReadPattern(lsn, sectors, pattern, bytes.data());
            char text[160];
            std::snprintf(text, sizeof text, "CD: read %u sectors at %u to 0x%08X (pattern %u, ends 0x%08X)%s",
                          sectors, lsn, buffer, pattern, ends, ok ? "" : " - past the disc's end");
            Note("cd read " + std::to_string(lsn) + " " + std::to_string(buffer), text);
            if (!ok) return Word(0);
            m.WriteBytes(buffer, bytes.data(), bytes.size());
            if (ends)
                for (u32 k = 0; k < 16; ++k) m.Write(ends + k, 0, 1);
            DelayRpcReply(ReadTimeNs(bytes.size()));
            return Word(1);
        }
        case 13: {
            // sceCdReadIOPMem: { lsn, sectors, IOP buffer, mode }: the sectors
            // into IOP memory, for a module there.
            if (data.size() < 12) return Word(0);
            const u32 lsn = At(data, 0), sectors = At(data, 4), buffer = At(data, 8) & 0x1FFFFF;
            const u32 pattern = data.size() >= 16 ? (At(data, 12) >> 16) & 0xFF : 0;
            const u32 size = sectors * Disc::PatternSize(pattern);
            std::vector<u8> bytes(size);
            const bool ok = buffer + size <= kIopRamSize && GuestDisc().IsOpen() &&
                            GuestDisc().ReadPattern(lsn, sectors, pattern, bytes.data());
            char text[160];
            std::snprintf(text, sizeof text, "CD: read %u sectors at %u into IOP memory at 0x%06X%s",
                          sectors, lsn, buffer, ok ? "" : " - failed");
            Note("cd read iop " + std::to_string(lsn), text);
            if (!ok) return Word(0);
            m.WriteBytes(kIopRamBase + buffer, bytes.data(), size);
            DelayRpcReply(ReadTimeNs(size));
            return Word(1);
        }
        case 9:
            return CdStream(data);
        case 14:
            return Word(2);
        default:
            Note("cd ncmd " + std::to_string(procedure),
                 "CD: N-command " + std::to_string(procedure) + " (answered with zeros)");
            return {};
    }
}

}  // namespace

// Streaming, sceCdSt* (N-command 9), as PES 5's library sends it (its
// _CdStream, 0x00115298): { u32 lsn, size, EE buffer, command, u8 mode[3]:
// trycount, spindlctrl, datapattern }, answered with one word:
//   5 init   lsn = the ring buffer's sectors (size its banks, buffer its
//            IOP address)                                            -> 1
//   1 start  from sector lsn, in the mode given                      -> 1
//   2 read   size sectors into the EE buffer -> (error << 16) | sectors read
//   3 stop, 4 seek to lsn, 9 seek (the same here), 7 pause, 8 resume -> 1
//   6 stat   the sectors the ring holds
// The drive fills the ring ahead of the reads, so a read is served a ring's
// worth at most (sceCdStRead's blocking mode asks again for the rest), its
// answer after the drive's time: the thread that waits for it is what lets
// lower ones run - PES 5's movie decoder, 20 below its reader.
std::vector<u8> CdStream(const std::vector<u8>& data) {
    static u32 ring = 0, next = 0, pattern = 0;
    static bool started = false;
    if (data.size() < 0x13) return Word(0);
    const u32 lsn = At(data, 0), size = At(data, 4), buffer = At(data, 8), command = At(data, 12);
    char text[96];
    std::snprintf(text, sizeof text, "CD: stream command %u (sector %u, %u, 0x%08X)", unsigned(command),
                  unsigned(lsn), unsigned(size), unsigned(buffer));
    Note("cd stream " + std::to_string(command), text);
    switch (command) {
        case 5:
            ring = lsn;
            started = false;
            return Word(1);
        case 1:
            next = lsn;
            pattern = data[0x12];
            started = true;
            return Word(1);
        case 2: {
            if (!started) return Word(0);
            const u32 count = ring ? std::min(size, ring) : size;
            std::vector<u8> bytes(std::size_t(count) * Disc::PatternSize(pattern));
            if (!GuestDisc().IsOpen() || !GuestDisc().ReadPattern(next, count, pattern, bytes.data()))
                return Word(0x30u << 16);                   // SCECdErREAD: past the disc's end
            GuestMemory().WriteBytes(buffer, bytes.data(), bytes.size());
            next += count;
            // The drive's time even with a fast disc: a stream is used as it plays,
            // and the wait is when the decoder runs. Fast, it starved after two
            // pictures, and the player's stall check ended the movie.
            DelayRpcReply(DriveTimeNs(bytes.size()));
            return Word(count);
        }
        case 3:
            started = false;
            return Word(1);
        case 4: case 9:
            next = lsn;
            return Word(1);
        case 6:
            return Word(started ? ring : 0);
        default:
            return Word(1);
    }
}

void InstallIopServers() {
    InstallFileIo();
    InstallLoadFile();
    InstallDbc();
    InstallIopHeap();
    InstallMcserv();
    InstallMtap();
    InstallCri();
    RegisterRpcServer(0x8000059Cu, DiskReady);
    RegisterRpcServer(0x8000059Au, DiskReady);      // the same, as SDK 2.3's libcdvd binds it
    RegisterRpcServer(0x80000592u, CdInit);
    RegisterRpcServer(0x80000595u, NCommand);
    RegisterRpcServer(0x80000597u, SearchFile);
    RegisterRpcServer(0x80000593u, SCommand);
    RegisterRpcServer(0x00000770u, PesIop770);
}

}  // namespace ps2host
