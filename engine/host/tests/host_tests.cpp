/*
 * The host's own tests, independent of any game: built with every port and run
 * by engine/tools/port.py before the port itself.
 */

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "ps2host/disc.h"
#include "ps2host/dma.h"
#include "ps2host/gs.h"
#include "ps2host/bindings.h"
#include "ps2host/host.h"
#include "ps2host/hud.h"
#include "ps2host/launcher.h"
#include "ps2host/libnet.h"
#include "ps2host/settings.h"
#include "ps2host/run.h"
#include "ps2host/ipu.h"
#include "iop_vm_internal.h"
#include "spu2.h"
#include "ps2host/mc2.h"
#include "ps2host/memory.h"
#include "ps2host/vif.h"
#include "ps2host/path3.h"
#include "ps2host/texture_pack.h"
#include "ps2host/vu.h"
#include "ps2host/vu_core.h"
#include "ps2rt/generated.h"

#if PS2HOST_VULKAN
#include "ps2gpu/display.h"
#include "ps2gpu/gs_renderer.h"
#include "ps2gpu/vblank_fit.h"
#endif
#include "ps2host/audio_ring.h"
#include "ps2host/halfway.h"
#include "ps2host/refresh_lock.h"

/* vu_corpus.cpp (vurecomp.py --corpus, as the build goes): the random programs, compiled. */
const ps2host::VuCompiled* VuGeneratedPrograms(std::size_t* count);
namespace ps2host { std::vector<u8> Logged(u32, const std::vector<u8>&); }
namespace ps2host { std::vector<u8> Mtap(u32, const std::vector<u8>&); }
namespace ps2host { std::vector<u8> LoadFile(u32, const std::vector<u8>&); }
namespace ps2host { std::vector<u8> CdStream(const std::vector<u8>&); }

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    }
}

void MirrorsReachTheSameRam() {
    ps2host::Memory& m = ps2host::GuestMemory();
    m.Write(0x00100000u, 0x11223344u, 4);
    Check(m.Read(0x20100000u, 4) == 0x11223344u, "uncached mirror");
    Check(m.Read(0x30100000u, 4) == 0x11223344u, "uncached-accelerated mirror");
    Check(m.Read(0x80100000u, 4) == 0x11223344u, "kseg0");
    Check(m.Read(0xA0100000u, 4) == 0x11223344u, "kseg1");
}

void LoadsExtendAsTheEeDoes() {
    generated::Write32(0x00100010u, 0x80000001u);
    Check(generated::ReadS32(0x00100010u) == 0xFFFFFFFF80000001ull, "lw sign-extends");
    Check(generated::ReadU32(0x00100010u) == 0x80000001ull, "lwu zero-extends");
    generated::Write8(0x00100014u, 0xF0);
    Check(generated::ReadS8(0x00100014u) == 0xFFFFFFFFFFFFFFF0ull, "lb sign-extends");
}

void OutsideMemoryFaults() {
    bool faulted = false;
    try {
        ps2host::GuestMemory().Read(0x40000000u, 4);
    } catch (const ps2host::MemoryFault& fault) {
        faulted = fault.address == 0x40000000u && !fault.write;
    }
    Check(faulted, "an unmapped read faults");
}

void ScratchpadAndHooks() {
    ps2host::Memory& m = ps2host::GuestMemory();
    m.Write(ps2host::kScratchpadBase + 8, 0x55u, 1);
    Check(m.Read(ps2host::kScratchpadBase + 8, 1) == 0x55u, "scratchpad");
    int writes = 0;
    m.OnWrite(0x10003000u, [&](u32, u64 value) { writes += value == 7; });
    m.OnRead(0x10003000u, [](u32, u64 stored) { return stored + 1; });
    m.Write(0x10003000u, 7, 4);
    Check(writes == 1, "a write hook sees the value");
    Check(m.Read(0x10003000u, 4) == 8, "a read hook shapes the value");
}

void Kseg1ReachesDeviceRegisters() {
    ps2host::Memory& m = ps2host::GuestMemory();
    m.Write(0xB0001010u, 0x1234u, 4);                 // T1_MODE through kseg1
    Check(m.Read(0x10001010u, 4) == 0x1234u, "kseg1 reaches the EE registers");
    Check(m.Read(0x80100000u, 4) == m.Read(0x00100000u, 4), "kseg0 reaches RDRAM");
}

// A directory record: its length, extent, size, flags and name.
void Record(std::vector<u8>& image, u32 at, u32 lsn, u32 size, u8 flags, const std::string& name) {
    const u8 length = u8(33 + name.size() + (name.size() % 2 == 0 ? 1 : 0));
    image[at] = length;
    for (int i = 0; i < 4; ++i) {
        image[at + 2 + i] = u8(lsn >> (8 * i));
        image[at + 10 + i] = u8(size >> (8 * i));
    }
    image[at + 25] = flags;
    image[at + 32] = u8(name.size());
    std::memcpy(&image[at + 33], name.data(), name.size());
}

void DiscFindsFilesByPath() {
    using ps2host::kSectorSize;
    std::vector<u8> image(24 * kSectorSize, 0);
    u8* pvd = &image[16 * kSectorSize];
    pvd[0] = 1;
    std::memcpy(pvd + 1, "CD001", 5);
    u32 at = 20 * kSectorSize;
    Record(image, at, 20, kSectorSize, 2, std::string(1, '\0')); at += 34;
    Record(image, at, 20, kSectorSize, 2, std::string(1, '\1')); at += 34;
    Record(image, at, 21, 5, 0, "FILE.BIN;1"); at += image[at];
    Record(image, at, 22, kSectorSize, 2, "DIR"); at += image[at];
    Record(image, 16 * kSectorSize + 156, 20, at - 20 * kSectorSize, 2, std::string(1, '\0'));  // only the bytes in use
    Record(image, 22 * kSectorSize, 22, kSectorSize, 2, std::string(1, '\0'));
    Record(image, 22 * kSectorSize + 34, 20, kSectorSize, 2, std::string(1, '\1'));
    Record(image, 22 * kSectorSize + 68, 23, 3, 0, "INNER.DAT;1");
    std::memcpy(&image[21 * kSectorSize], "hello", 5);
    ps2host::Disc disc;
    disc.Use(image);
    ps2host::Disc::File file;
    Check(disc.Find("\\FILE.BIN;1", &file) && file.lsn == 21 && file.size == 5, "a file in the root");
    Check(disc.Find("/dir/inner.dat", &file) && file.lsn == 23 && file.size == 3,
          "a file in a directory, any case, no version");
    Check(!disc.Find("\\MISSING.BIN", &file), "a missing file");
    disc.AddFallback("\\MISSING.BIN", "\\FILE.BIN;1");
    Check(disc.Find("//missing.bin", &file) && file.lsn == 21 && file.size == 5,
          "a missing file can use its registered fallback");
    u8 sector[ps2host::kSectorSize];
    Check(disc.Read(21, 1, sector) && std::memcmp(sector, "hello", 5) == 0, "reading a sector");
    Check(!disc.Read(30, 1, sector), "reading past the end");
    Check(disc.IsCd(), "a small .iso counts as a CD");

    // The same disc as a raw CD image: Mode 2 sectors, data after the subheader.
    std::vector<u8> raw(image.size() / kSectorSize * ps2host::kRawSectorSize, 0);
    for (std::size_t i = 0; i < image.size() / kSectorSize; ++i) {
        u8* s = &raw[i * ps2host::kRawSectorSize];
        std::memset(s + 1, 0xFF, 10);
        s[15] = 2;
        s[16] = 0xAB;                                   // a subheader byte to see in 2340/2328 reads
        std::memcpy(s + 24, &image[i * kSectorSize], kSectorSize);
    }
    ps2host::Disc cd;
    cd.Use(raw);
    Check(cd.IsCd(), "a raw image is a CD");
    Check(cd.Find("/dir/inner.dat", &file) && file.lsn == 23 && file.size == 3, "a raw image's files");
    Check(cd.Read(21, 1, sector) && std::memcmp(sector, "hello", 5) == 0, "a raw sector's data");
    std::vector<u8> big(2340);
    Check(cd.ReadPattern(21, 1, 2, big.data()) && big[3] == 2 && big[4] == 0xAB &&
              std::memcmp(&big[12], "hello", 5) == 0,
          "a 2340-byte read: header, subheader, data");
    Check(cd.ReadPattern(21, 1, 1, big.data()) && std::memcmp(&big[0], "hello", 5) == 0,
          "a 2328-byte read starts at the data");
    Check(disc.ReadPattern(21, 1, 2, big.data()) && big[3] == 2 && std::memcmp(&big[12], "hello", 5) == 0,
          "an .iso's 2340-byte read has a made header");
    Check(!cd.Read(24, 1, sector), "reading past a raw image's end");

    // Files laid over the disc: one replaced, one added to a directory, one
    // in a directory of its own - the image untouched.
    std::vector<u8> long_one(kSectorSize + 7, 0x5A);
    disc.AddFile("FILE.BIN", long_one);
    disc.AddFile("dir/added.dat", {'n', 'e', 'w'});
    disc.AddFile("NEW/DEEP/MADE.BIN", {'m', 'a', 'd', 'e'});
    disc.AddFile("TOP.BIN", {'t', 'o', 'p'});
    std::vector<u8> got;
    Check(disc.ReadFile("/FILE.BIN;1", &got) && got == long_one, "a file replaced, past a sector");
    Check(disc.ReadFile("/DIR/ADDED.DAT", &got) && got == std::vector<u8>{'n', 'e', 'w'}, "a file added");
    Check(disc.ReadFile("/dir/inner.dat", &got) && got.size() == 3, "the directory's own file still there");
    Check(disc.ReadFile("/new/deep/made.bin", &got) && got == std::vector<u8>{'m', 'a', 'd', 'e'},
          "a file in directories made for it");
    Check(disc.ReadFile("/top.bin", &got) && got == std::vector<u8>{'t', 'o', 'p'}, "a file added to the root");
    Check(disc.Read(21, 1, sector) && std::memcmp(sector, "hello", 5) == 0, "the image's own sectors unchanged");
    // The same with a file of the PC's, and a file of the disc's copied there.
    const std::string from = (std::filesystem::temp_directory_path() / "ps2host_tests.from").string(), to = from + ".to";
    std::FILE* written = std::fopen(from.c_str(), "wb");
    std::fwrite(long_one.data(), 1, long_one.size(), written);
    std::fclose(written);
    Check(disc.AddFileFrom("DIR/FROM.BIN", from) && disc.ReadFile("/dir/from.bin", &got) && got == long_one,
          "a file of the PC's laid over the disc");
    Check(!disc.AddFileFrom("DIR/NONE.BIN", from + ".none") && !disc.Find("/dir/none.bin", &file), "one that is not there");
    Check(disc.SaveFile("/dir/from.bin", to) && std::filesystem::file_size(to) == long_one.size() &&
              !std::filesystem::exists(to + ".part") && !disc.SaveFile("/dir/none.bin", to + ".none"),
          "a file of the disc's copied to the PC");
    std::filesystem::remove(to);
    disc.Use(image);
    std::filesystem::remove(from);              // (no longer open)
    Check(!disc.Find("/dir/added.dat", &file), "a new image has no overlay");
    Check(!disc.Find("/missing.bin", &file), "a new image has no fallback");
}

// The launcher lets a game start only from the disc its port is made from.
void LauncherTakesOnlyTheGamesDisc() {
    using ps2host::kSectorSize;
    const ps2host::GameDisc game = {"Game", "Game (SLES-12345)", "SLES_123.45",
                                    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"};    // "abc"
    const auto problem = [&](const std::string& boot, const std::string& program) {
        std::vector<u8> image(23 * kSectorSize, 0);
        image[16 * kSectorSize] = 1;
        std::memcpy(&image[16 * kSectorSize + 1], "CD001", 5);
        Record(image, 16 * kSectorSize + 156, 20, kSectorSize, 2, std::string(1, '\0'));
        const std::string cnf = "BOOT2 = cdrom0:\\" + boot + ";1\r\nVER = 1.00\r\n";
        const u32 at = 20 * kSectorSize;
        Record(image, at, 21, u32(cnf.size()), 0, "SYSTEM.CNF;1");
        Record(image, at + image[at], 22, u32(program.size()), 0, boot + ";1");
        std::memcpy(&image[21 * kSectorSize], cnf.data(), cnf.size());
        std::memcpy(&image[22 * kSectorSize], program.data(), program.size());
        ps2host::Disc disc;
        disc.Use(image);
        return ps2host::DiscProblem(disc, game);
    };
    Check(problem("SLES_123.45", "abc").empty(), "the game's own disc");
    Check(problem("SLES_123.46", "abc") == "This is another disc, SLES-12346. The one needed is SLES-12345.",
          "another game's disc, named as on its box");
    Check(!problem("SLES_123.45", "abd").empty(), "the game's disc with another program on it");
    ps2host::Disc nothing;
    nothing.Use(std::vector<u8>(23 * kSectorSize, 0));
    Check(!ps2host::DiscProblem(nothing, game).empty(), "no PS2 disc at all");
    Check(!ps2host::DiscProblem("no such image.iso", game).empty(), "no file there");
}

void IopReferThreadStatusReportsTheSdkLayout() {
    namespace iop = ps2host::iop;
    std::vector<u8> ram(iop::kRamSize);
    iop::Vm vm;
    vm.ram = ram.data();
    iop::Thread running;
    running.id = 3;
    running.ready = true;
    running.wait = iop::Wait::None;
    vm.threads[running.id] = running;
    vm.current = running.id;
    iop::Thread waiting;
    waiting.id = 7;
    waiting.attr = 0x02000000u;
    waiting.option = 0x1234u;
    waiting.entry = 0x00023456u;
    waiting.stack = 0x00034560u;
    waiting.stack_size = 0x800u;
    waiting.gp = 0x00045670u;
    waiting.initial_priority = 39;
    waiting.priority = 48;
    waiting.ready = false;
    waiting.wait = iop::Wait::Sema;
    waiting.object = 11;
    waiting.wakeups = 2;
    vm.threads[waiting.id] = waiting;
    iop::Context c{};
    c.r[4] = waiting.id;
    c.r[5] = 0x1000u;
    const iop::Library refer = iop::FindLibrary("thbase", 22);
    const iop::Outcome result = refer ? refer(vm, c) : iop::Outcome::Block;
    Check(result == iop::Outcome::Return && c.r[2] == 0, "IOP thbase: ReferThreadStatus succeeds");
    Check(vm.Read(0x1000, 4) == waiting.attr && vm.Read(0x1004, 4) == waiting.option &&
              vm.Read(0x1008, 4) == 0x04u && vm.Read(0x1018, 4) == waiting.gp &&
              vm.Read(0x101C, 4) == 39u && vm.Read(0x1020, 4) == 48u &&
              vm.Read(0x1024, 4) == 3u && vm.Read(0x1028, 4) == 11u &&
              vm.Read(0x102C, 4) == 2u && vm.Read(0x1030, 4) == 0u,
          "IOP thbase: ReferThreadStatus fills the documented thread information");
}

void IopLookCtypeTableGivesTheClass() {
    namespace iop = ps2host::iop;
    iop::Vm vm;
    const iop::Library look = iop::FindLibrary("sysclib", 8);
    const auto class_of = [&](u32 character) {
        iop::Context c{};
        c.r[4] = character;
        return look && look(vm, c) == iop::Outcome::Return ? c.r[2] : ~0u;
    };
    Check(class_of('1') == 0x44u && class_of('G') == 0x01u && class_of('z') == 0x02u &&
              class_of(' ') == 0x88u && class_of(',') == 0x10u && class_of(0) == 0x20u &&
              class_of(0xFFFFFFE9u) == 0u,
          "IOP sysclib: look_ctype_table gives a character's class, not a table");
}

void IopBlockTransWritesFromAnAddress() {
    namespace iop = ps2host::iop;
    std::vector<u8> ram(iop::kRamSize);
    iop::Vm vm;
    vm.ram = ram.data();
    const iop::Library trans = iop::FindLibrary("libsd", 18), status = iop::FindLibrary("libsd", 20);
    constexpr u32 kBuffer = 0x26AD0u, kSize = 0x6000u;
    // Where the SPU2 plays after a transfer in `mode` from `start`: half << 24 | address.
    const auto playing = [&](u32 mode, u32 start) {
        iop::Context c{};
        c.r[5] = mode;
        c.r[6] = kBuffer;
        c.r[7] = kSize;
        c.r[29] = 0x2000u;
        vm.Write(c.r[29] + 16, start, 4);
        if (trans) trans(vm, c);
        iop::Context asked{};
        return status && status(vm, asked) == iop::Outcome::Return ? asked.r[2] : ~0u;
    };
    Check(playing(0x13, kBuffer) == kBuffer &&
              playing(0x13, kBuffer + kSize / 2) == (0x01000000u | (kBuffer + kSize / 2)) &&
              playing(0x10, kBuffer + kSize / 2) == kBuffer,
          "IOP libsd: BlockTrans' SD_TRANS_WRITE_FROM plays from the address given");
    playing(2, 0);                                  // SD_TRANS_STOP
}

void BiosIsReadOnly() {
    ps2host::Memory& m = ps2host::GuestMemory();
    m.Write(ps2host::kBiosBase, 0xFFu, 1);
    Check(m.Read(ps2host::kBiosBase, 1) == 0, "the BIOS window ignores writes");
}

void VSyncFlagFiresOnce() {
    // libgraph gives SetVSyncFlag temporary stack locations before waiting for
    // the next field.  The kernel must publish the event once and then forget
    // those locations, rather than writing to a later stack frame.
    constexpr u32 kFlag = 0x001F1000u;
    constexpr u32 kCsr = kFlag + 8;
    ps2host::Memory& m = ps2host::GuestMemory();
    m.Write(kFlag, 0u, 4);
    m.Write(kCsr, ~u64(0), 8);

    lifted::Context context{};
    context.r[3] = 0x73;                         // SetVSyncFlag
    context.r[4] = kFlag;
    context.r[5] = kCsr;
    ps2host::KernelSyscall(context);
    Check(context.r[2] == 0, "SetVSyncFlag returns zero");

    ps2host::VSyncOccurred();
    Check(m.Read(kFlag, 4) == 1, "VBlank sets the registered flag");
    Check(m.Read(kCsr, 8) != ~u64(0), "VBlank captures GS_CSR");

    m.Write(kFlag, 0xA5A5A5A5u, 4);
    m.Write(kCsr, 0x1122334455667788ull, 8);
    ps2host::VSyncOccurred();
    Check(m.Read(kFlag, 4) == 0xA5A5A5A5u &&
              m.Read(kCsr, 8) == 0x1122334455667788ull,
          "VBlank forgets a completed SetVSyncFlag request");

    // The two pointers are independently optional in the kernel ABI.
    m.Write(kCsr, ~u64(0), 8);
    context = {};
    context.r[3] = 0x73;
    context.r[5] = kCsr;
    ps2host::KernelSyscall(context);
    ps2host::VSyncOccurred();
    Check(m.Read(kCsr, 8) != ~u64(0), "VBlank captures GS_CSR without a flag");
}

void InterruptReferSemaStatusWorks() {
    // PES uses iReferSemaStatus from its interrupt-side worker.  It has the
    // same status layout as ReferSemaStatus, but a negative syscall number.
    constexpr u32 kParam = 0x001F1100u;
    constexpr u32 kStatus = kParam + 0x40;
    ps2host::Memory& m = ps2host::GuestMemory();
    m.Write(kParam + 4, 3u, 4);                      // max_count
    m.Write(kParam + 8, 2u, 4);                      // init_count
    m.Write(kParam + 16, 0x44u, 4);                  // attr
    m.Write(kParam + 20, 0x1234u, 4);                // option

    lifted::Context context{};
    context.r[3] = 0x40;                             // CreateSema
    context.r[4] = kParam;
    ps2host::KernelSyscall(context);
    const u32 semaphore = u32(context.r[2]);

    context = {};
    context.r[3] = u32(-0x48);                       // iReferSemaStatus
    context.r[4] = semaphore;
    context.r[5] = kStatus;
    ps2host::KernelSyscall(context);
    Check(context.r[2] == 0, "iReferSemaStatus returns success");
    Check(m.Read(kStatus, 4) == 2 && m.Read(kStatus + 4, 4) == 3 &&
              m.Read(kStatus + 8, 4) == 2 && m.Read(kStatus + 12, 4) == 0 &&
              m.Read(kStatus + 16, 4) == 0x44 && m.Read(kStatus + 20, 4) == 0x1234,
          "iReferSemaStatus fills the semaphore status");

    // PES releases the threads that wait for the vertical blank while its
    // handler's iPollSema (-0x46, not PollSema's number) takes one.
    const auto poll = [&] {
        context = {};
        context.r[3] = u32(-0x46);
        context.r[4] = semaphore;
        ps2host::KernelSyscall(context);
        return u32(context.r[2]);
    };
    Check(poll() == semaphore && poll() == semaphore && poll() == u32(-1), "iPollSema takes what is there");
}

// A terminated thread never runs again and a deleted one is gone. Both calls
// were ignored: PES 5's movie threads ran on over the memory of the next screen.
void ThreadsEndWhenTerminated() {
    constexpr u32 kParam = 0x001F1200u;
    ps2host::Memory& m = ps2host::GuestMemory();
    const u32 param[5] = {0x00100000u, 0x00180000u, 0x1000u, 0u, 41u};      // entry, stack, size, gp, priority
    for (u32 i = 0; i < 5; ++i) m.Write(kParam + 4 + 4 * i, param[i], 4);
    auto call = [](u32 number, u32 a0) {
        lifted::Context context{};
        context.r[3] = number;
        context.r[4] = a0;
        ps2host::KernelSyscall(context);
        return u32(context.r[2]);
    };
    constexpr u32 kError = 0xFFFFFFFFu, kDormant = 0x10, kReady = 0x02;
    const u32 id = call(0x20, kParam);
    Check(call(0x25, id) == kError, "TerminateThread: not a dormant thread");
    call(0x22, id);
    Check(call(0x30, id) == kReady && call(0x21, id) == kError, "DeleteThread: only a dormant thread");
    Check(call(0x25, id) == id && call(0x30, id) == kDormant, "TerminateThread: the thread is dormant");
    Check(call(0x21, id) == id && call(0x30, id) == kError, "DeleteThread: the thread is gone");
}

// As the kernel answers: _EnableIntc/_DisableIntc whether the cause's state
// changed, RemoveIntcHandler how many handlers the cause has left.
void IntcCallsAnswerAsTheKernel() {
    auto call = [](u32 number, u32 a0, u32 a1) {
        lifted::Context context{};
        context.r[3] = number;
        context.r[4] = a0;
        context.r[5] = a1;
        ps2host::KernelSyscall(context);
        return u32(context.r[2]);
    };
    constexpr u32 kCause = 30;                       // no device raises it
    const u32 first = call(0x10, kCause, 0x00100000u), second = call(0x10, kCause, 0x00100040u);
    Check(call(0x14, kCause, 0) == 1 && call(0x14, kCause, 0) == 0, "_EnableIntc: 1 if the cause was off");
    Check(call(0x15, kCause, 0) == 1 && call(0x15, kCause, 0) == 0, "_DisableIntc: 1 if the cause was on");
    Check(call(0x11, kCause, second) == 1 && call(0x11, kCause, first) == 0,
          "RemoveIntcHandler: the handlers the cause has left");
}

void WideWritesReachEveryWordsHook() {
    ps2host::Memory& m = ps2host::GuestMemory();
    u32 seen[2] = {0, 0};
    m.OnWrite(0x10006000u, [&seen](u32, u64 value) { seen[0] = u32(value); });
    m.OnWrite(0x10006004u, [&seen](u32, u64 value) { seen[1] = u32(value); });
    m.Write(0x10006000u, 0x2222222211111111ull, 8);
    Check(seen[0] == 0x11111111u && seen[1] == 0x22222222u, "a 64-bit write reaches both words");
    m.OnWrite(0x10006000u, nullptr);
    m.OnWrite(0x10006004u, nullptr);
}

void VifSkipsDataAndAppliesMaskPath3() {
    ps2host::VifStream vif;
    int masks = 0;
    bool masked = false;
    vif.on_mask_path3 = [&](bool on) { ++masks; masked = on; };
    // DIRECT of one quadword whose data looks like MSKPATH3: it must be skipped.
    vif.Word(0x50000001u);
    for (int i = 0; i < 4; ++i) vif.Word(0x06008000u);
    Check(masks == 0, "DIRECT data is not decoded");
    vif.Word(0x06008000u);
    Check(masks == 1 && masked, "MSKPATH3 masks");
    vif.Word(0x06000000u);
    Check(masks == 2 && !masked, "MSKPATH3 unmasks");
    u32 mark = 0;
    vif.on_mark = [&](u32 value) { mark = value; };
    vif.Word(0x07001234u);
    Check(mark == 0x1234u, "MARK shows its value");
    // UNPACK V4-32 of 2 elements: 8 words. V2-16 of 3: 3 words.
    vif.Word(0x6C020000u);
    for (int i = 0; i < 8; ++i) vif.Word(0x06008000u);
    vif.Word(0x65030000u);
    for (int i = 0; i < 3; ++i) vif.Word(0x06008000u);
    Check(masks == 2 && vif.data_words() == 4 + 8 + 3, "UNPACK lengths");
    // STCYCL CL=1 WL=2: an UNPACK V4-32 of 4 reads 2 elements (filling writes).
    vif.Word(0x01000201u);
    vif.Word(0x6C040000u);
    for (int i = 0; i < 8; ++i) vif.Word(0);
    vif.Word(0x06008000u);
    Check(masks == 3, "UNPACK with WL > CL reads CL of every WL");
    // MPG of 1 instruction pair: 2 words.
    vif.Word(0x4A010000u);
    vif.Word(0x06000000u);
    vif.Word(0x06000000u);
    Check(masks == 3, "MPG data is not decoded");
}

void PutTag(u32 at, u32 qwc, u32 id, u32 address, u32 upper0, u32 upper1) {
    ps2host::Memory& m = ps2host::GuestMemory();
    m.Write(at, qwc | (id << 28), 4);
    m.Write(at + 4, address, 4);
    m.Write(at + 8, upper0, 4);
    m.Write(at + 12, upper1, 4);
}

void DmaChainsAreWalked() {
    ps2host::Memory& m = ps2host::GuestMemory();
    const u32 chain = 0x00200000u, table = 0x00210000u, sub = 0x00220000u;
    // cnt (1 qword after it) -> ref (1 qword at table) -> call sub -> end
    PutTag(chain, 1, 1, 0, 0xA0000001u, 0xA0000002u);
    for (u32 i = 0; i < 4; ++i) m.Write(chain + 16 + 4 * i, 0xD0 + i, 4);
    PutTag(chain + 32, 1, 3, table, 0, 0);
    for (u32 i = 0; i < 4; ++i) m.Write(table + 4 * i, 0xE0 + i, 4);
    PutTag(chain + 48, 0, 5, sub, 0, 0);
    PutTag(sub, 0, 6, 0, 0, 0);                     // ret: back to chain + 64
    PutTag(chain + 64, 0, 7, 0, 0, 0);              // end
    ps2host::DmaChannelState ch{0x145u, 0, 0, chain, 0, 0};    // chain, TTE, STR
    std::vector<u32> words;
    const ps2host::DmaOutcome out = ps2host::SendDma(ch, [&words](u32 w) { words.push_back(w); });
    Check(out.ended && out.tags == 5 && out.quadwords == 2, "a chain is walked to its end tag");
    Check(words.size() == 2 * 5 + 8 && words[0] == 0xA0000001u && words[2] == 0xD0u &&
          words[8] == 0xE0u, "tags' upper halves, then each tag's data, in order");
    Check(((ch.chcr >> 28) & 7) == 7 && ((ch.chcr >> 4) & 3) == 0,
          "the TAG field and the call depth are left as at the end");
    // The GIF takes no tags: with TTE set, only the data reaches it (Resident
    // Evil Outbreak's PATH3 after a door, its register packet misaligned).
    PutTag(chain, 1, 7, 0, 0, 0);                   // end, its one qword after it
    for (u32 i = 0; i < 4; ++i) m.Write(chain + 16 + 4 * i, 0xF0 + i, 4);
    ps2host::DmaChannelState gif{0x145u, 0, 0, chain, 0, 0};
    std::vector<u32> gif_words;
    ps2host::SendDma(gif, [&gif_words](u32 w) { gif_words.push_back(w); }, 1u << 16, false);
    Check(gif_words.size() == 4 && gif_words[0] == 0xF0u, "a channel taking no tags ignores TTE");
    // A chain that never ends is stopped, not followed forever.
    PutTag(chain, 0, 2, chain, 0, 0);               // next -> itself
    ps2host::DmaChannelState loop{0x105u, 0, 0, chain, 0, 0};
    Check(!ps2host::SendDma(loop, [](u32) {}, 100).ended, "a looping chain is cut off");
}

// Every format's layout maps a page's pixels onto distinct bytes (nibbles).
void GsLayoutsArePermutations() {
    using namespace ps2host::gs;
    struct Case { u32 psm, w, h, bw; };
    const Case cases[] = {{PSMCT32, 64, 32, 1}, {PSMZ32, 64, 32, 1}, {PSMCT16, 64, 64, 1},
                          {PSMCT16S, 64, 64, 1}, {PSMZ16, 64, 64, 1}, {PSMZ16S, 64, 64, 1},
                          {PSMT8, 128, 64, 2}, {PSMT4, 128, 128, 2}};
    for (const Case& c : cases) {
        std::vector<int> seen(8192 * 2, 0);
        bool ok = true;
        const u32 bytes = c.psm == PSMT4 ? 0 : c.psm == PSMT8 ? 1 : (c.psm & 2) ? 2 : 4;
        for (u32 y = 0; y < c.h; ++y)
            for (u32 x = 0; x < c.w; ++x) {
                u32 nibble = 0;
                const u32 a = Memory::Address(0, c.bw, x, y, c.psm, &nibble);
                if (a >= 8192) { ok = false; continue; }
                const u32 slot = bytes ? a / bytes : a * 2 + nibble;
                if (seen[slot]++) ok = false;
            }
        char what[64];
        std::snprintf(what, sizeof what, "GS layout 0x%02X covers one page exactly", unsigned(c.psm));
        Check(ok, what);
    }
    // The precomputed pages give what the manual's tables give, anywhere.
    const u32 psms[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH,
                        PSMZ32, PSMZ24, PSMZ16, PSMZ16S};
    u32 seed = 99, wrong = 0;
    for (u32 psm : psms)
        for (int i = 0; i < 20000; ++i) {
            seed = seed * 1664525u + 1013904223u;
            const u32 bp = seed >> 18, bw = 1 + ((seed >> 8) & 15);
            seed = seed * 1664525u + 1013904223u;
            const u32 x = (seed >> 5) & 2047, y = (seed >> 17) & 2047;
            u32 n1 = 0, n2 = 0;
            if (Memory::Address(bp, bw, x, y, psm, &n1) != Memory::AddressReference(bp, bw, x, y, psm, &n2) ||
                n1 != n2)
                ++wrong;
        }
    Check(wrong == 0, "GS addresses from precomputed pages match the step-by-step layout");
    // Where a buffer's first rows end: past every one of their pixels, by less
    // than a page - low, wide ones (a line of text) as well as tall ones.
    bool ends = true;
    for (u32 psm : psms)
        for (u32 bw : {2u, 8u})
            for (u32 rows : {1u, 16u, 100u, 256u}) {
                u32 last = 0, nibble = 0;
                for (u32 y = 0; y < rows; ++y)
                    for (u32 x = 0; x < bw * 64; ++x)
                        last = std::max(last, Memory::Address(64, bw, x, y, psm, &nibble) / 256);
                const u32 end = Memory::EndBlock(64, bw, psm, rows);
                ends = ends && last < end && end - last <= 32;
            }
    Check(ends, "GS buffers end where their last page does");
    // A row's run (image transfers) stores what one pixel at a time stores.
    auto one = std::make_unique<Memory>(), run = std::make_unique<Memory>();
    for (u32 psm : psms)
        for (int i = 0; i < 300; ++i) {
            seed = seed * 1664525u + 1013904223u;
            const u32 bp = seed >> 18, bw = 1 + ((seed >> 8) & 15);
            seed = seed * 1664525u + 1013904223u;
            const u32 x = (seed >> 5) & 2047, y = (seed >> 17) & 2047, count = std::min(1 + (seed & 255), 2048 - x);
            std::vector<u32> values(count);
            for (u32& v : values) v = seed = seed * 1664525u + 1013904223u;
            for (u32 k = 0; k < count; ++k) one->Write(bp, bw, x + k, y, psm, values[k]);
            run->WriteRun(bp, bw, x, y, psm, values.data(), count);
        }
    Check(std::memcmp(one->data(), run->data(), 4u << 20) == 0, "GS row runs store as single pixels do");
}

void GsTakesRegisterPacketsInBlocks() {
    using namespace ps2host::gs;
    std::vector<u32> words;
    auto quad = [&](u64 low, u64 high) {
        words.insert(words.end(), {u32(low), u32(low >> 32), u32(high), u32(high >> 32)});
    };
    quad(3ull | 1ull << 60, 0xE); // PACKED A+D: configure a 64-pixel target.
    quad(1ull << 16, 0x4C);
    quad(63ull << 16 | 63ull << 48, 0x40);
    quad(6, 0x00);
    quad(1ull | 1ull << 58 | 3ull << 60, 0x551); // odd REGLIST, with padding.
    quad(0x80402010, 4ull << 4 | (4ull << 4) << 16);
    quad(8ull << 4 | (6ull << 4) << 16, ~0ull);
    quad(0, 0); // empty tag, then another PACKED sprite.
    quad(2ull | 2ull << 60, 0x51);
    quad(0x10ull | 0x20ull << 32, 0x40ull | 0x80ull << 32);
    quad(10ull << 4 | (10ull << 4) << 32, 0);
    quad(0x10ull | 0x20ull << 32, 0x40ull | 0x80ull << 32);
    quad(14ull << 4 | (12ull << 4) << 32, 0);
    auto reference = std::make_unique<Gs>();
    for (u32 word : words) reference->Word(3, word);
    reference->Finish();
    Check(reference->primitives() == 2, "mixed GIF fixture draws two sprites");
    for (u32 chunk = 1; chunk <= 19; ++chunk) {
        auto blocks = std::make_unique<Gs>();
        for (u32 i = 0; i < words.size();) {
            const u32 n = std::min(chunk, u32(words.size()) - i);
            blocks->Words(3, words.data() + i, n);
            i += n;
        }
        blocks->Finish();
        Check(blocks->Summary() == reference->Summary() &&
              blocks->primitives() == reference->primitives() &&
              std::memcmp(blocks->memory.data(), reference->memory.data(), 4u << 20) == 0,
              "batched and fragmented register packets match single words");
    }
}

void GsDrawsASprite() {
    using namespace ps2host::gs;
    Gs gs;
    gs.WriteRegister(0x4C, (u64(0) << 0) | (u64(1) << 16) | (u64(PSMCT32) << 24));   // FRAME: fbp 0, 64 wide
    gs.WriteRegister(0x40, u64(63) << 16 | u64(63) << 48);                          // SCISSOR 0..63
    gs.WriteRegister(0x00, 6);                                                      // PRIM: sprite
    gs.WriteRegister(0x01, 0x80402010ull);                                          // RGBAQ
    gs.WriteRegister(0x05, (u64(4) << 4) | (u64(4) << 4) << 16);                    // XYZ2 (4,4)
    gs.WriteRegister(0x05, (u64(8) << 4) | (u64(6) << 4) << 16);                    // XYZ2 (8,6)
    gs.Finish();                                                                    // the queued draws
    Check(gs.memory.Read(0, 1, 5, 5, PSMCT32) == 0x80402010u, "a sprite's pixels take its colour");
    Check(gs.memory.Read(0, 1, 8, 5, PSMCT32) == 0 && gs.memory.Read(0, 1, 5, 6, PSMCT32) == 0,
          "a sprite stops short of its far edges");
    Check(gs.primitives() == 1 && gs.pixels_drawn() == 8, "one sprite of 4x2 pixels");
}

// PATH3 held by MSKPATH3: an unmask lets one EOP-ended group of packets go,
// as Burnout 3's texture uploads need (one group per window, five a picture).
void GsLoadsACsm2Clut() {
    using namespace ps2host::gs;
    Gs gs;
    // CSM2: 16 CT16 entries in a row, at (32..47, 3) of a 64-wide buffer at
    // block 0x40 - TEXCLUT CBW 1, COU 2, COV 3 - loaded in order, CSA aside.
    for (u32 i = 0; i < 16; ++i) gs.memory.Write(0x40, 1, 32 + i, 3, PSMCT16, 0x8000u | (i * 0x0421u));
    gs.WriteRegister(0x1C, 1 | (2u << 6) | (3u << 12));
    gs.WriteRegister(0x06, (u64(PSMT4) << 20) | (u64(0x40) << 37) | (u64(PSMCT16) << 51) | (u64(1) << 55) |
                               (u64(5) << 56) | (u64(1) << 61));
    bool ok = true;
    for (u32 i = 0; i < 16; ++i) ok = ok && (gs.Clut()[i] & 0xFFFFFF) == (i << 3) * 0x010101u;
    Check(ok, "a CSM2 CLUT loads from TEXCLUT's row, in order");
}

// UNPACKs given at once (UnpackRun's runs: V4-32 a block at a time, the
// rest an element at a time) store what the same words a word at a time do
// (the byte buffer): wrapping past data memory's end, skipping (WL < CL),
// and the other formats of whole words.
void VifUnpacksInRunsAsWordByWord() {
    std::vector<u32> words;
    u32 seed = 7;
    auto unpack = [&](u32 cl, u32 wl, u32 format, u32 num, u32 address, u32 per) {
        words.push_back(0x01000000u | wl << 8 | cl);                    // STCYCL
        words.push_back((0x60u | format) << 24 | num << 16 | address);  // UNPACK
        for (u32 i = 0; i < num * per; ++i) words.push_back(seed = seed * 1664525u + 1013904223u);
    };
    unpack(4, 4, 0xC, 8, 0x3FC, 4);         // V4-32 over the end of data memory
    unpack(4, 4, 0xC, 37, 0x010, 4);
    unpack(4, 2, 0xC, 6, 0x100, 4);         // V4-32 skipping
    unpack(1, 1, 0x8, 5, 0x200, 3);         // V3-32
    unpack(1, 1, 0xD, 9, 0x240, 2);         // V4-16
    unpack(1, 1, 0xE, 4, 0x260, 1);         // V4-8
    ps2host::Vu bulk(1), single(1);
    ps2host::VifStream a, b;
    a.vu = &bulk;
    b.vu = &single;
    a.Words(words.data(), u32(words.size()), 0);
    for (u32 w : words) b.Words(&w, 1, 0);
    Check(std::memcmp(bulk.Quad(0), single.Quad(0), 1024 * 16) == 0,
          "UNPACKs in runs store what they do a word at a time");
}

void Path3GoesOneGroupPerWindow() {
    ps2host::Path3Queue queue;
    auto tag = [&](u32 nloop, bool eop, u32 flg, u32 nreg) {
        const u64 low = u64(nloop) | u64(eop) << 15 | u64(flg) << 58 | u64(nreg) << 60;
        queue.Push(u32(low));
        queue.Push(u32(low >> 32));
        queue.Push(0);
        queue.Push(0);
    };
    auto data = [&](u32 qwords) { for (u32 i = 0; i < 4 * qwords; ++i) queue.Push(0xD0D0D0D0u); };
    tag(1, false, 0, 4); data(4);                   // PACKED: A+D setup, no EOP
    tag(3, true, 2, 0); data(3);                    // IMAGE, EOP: the first group ends here
    tag(2, true, 1, 3); data(3);                    // REGLIST 2 x 3 registers: 3 quadwords
    std::vector<u32> sent;
    queue.Release(false, [&](u32 word) { sent.push_back(word); });
    Check(sent.size() == 4 * (1 + 4 + 1 + 3), "an unmask lets the packets up to the first EOP go");
    sent.clear();
    queue.Release(false, [&](u32 word) { sent.push_back(word); });
    Check(sent.size() == 4 * (1 + 3) && queue.empty(), "the next unmask the next group (REGLIST sized by halves)");
    tag(1, false, 2, 0); data(1);
    queue.Release(false, [&](u32 word) { sent.push_back(word); });
    Check(queue.empty(), "a group without its EOP yet goes whole");
    // Borrowed words (an owner keeps them), a tag split between two runs.
    auto words = std::make_shared<std::vector<u32>>();
    auto push_tag = [&](u32 nloop, bool eop) {
        const u64 low = u64(nloop) | u64(eop) << 15 | u64(2) << 58;
        for (u32 w : {u32(low), u32(low >> 32), 0u, 0u}) words->push_back(w);
        for (u32 i = 0; i < 4 * nloop; ++i) words->push_back(0x1000u + i);
    };
    push_tag(2, true);
    push_tag(1, true);
    queue.Push(words->data(), 10, words);       // the second tag's first two words in this run
    queue.Push(words->data() + 10, 2);
    queue.Push(words->data() + 12, words->size() - 12, words);
    sent.clear();
    queue.Release(false, [&](u32 word) { sent.push_back(word); });
    const bool first = sent.size() == 12 && std::equal(sent.begin(), sent.end(), words->begin());
    sent.clear();
    queue.Release(false, [&](u32 word) { sent.push_back(word); });
    Check(first && sent.size() == 8 && std::equal(sent.begin(), sent.end(), words->begin() + 12) && queue.empty(),
          "held runs, borrowed or copied, go a group at a time with a tag split between them");
}

// Fog (PRIM.FGE): C = (F * C + (255 - F) * FOGCOL) >> 8, F from XYZF2 or the
// FOG register for XYZ2.
void GsFogsTowardsFogcol() {
    using namespace ps2host::gs;
    Gs gs;
    gs.WriteRegister(0x4C, (u64(0) << 0) | (u64(1) << 16) | (u64(PSMCT32) << 24));   // FRAME: fbp 0, 64 wide
    gs.WriteRegister(0x40, u64(63) << 16 | u64(63) << 48);                          // SCISSOR 0..63
    gs.WriteRegister(0x3D, 0x0000FFull);                                            // FOGCOL: red
    gs.WriteRegister(0x00, 6 | 1 << 5);                                             // PRIM: sprite, FGE
    gs.WriteRegister(0x01, 0x80FFFFFFull);                                          // RGBAQ: white
    gs.WriteRegister(0x04, (u64(0) << 4) | (u64(0) << 4) << 16 | u64(0x80) << 56);  // XYZF2 (0,0) F 0x80
    gs.WriteRegister(0x04, (u64(4) << 4) | (u64(4) << 4) << 16 | u64(0x80) << 56);  // XYZF2 (4,4)
    gs.Finish();
    Check(gs.memory.Read(0, 1, 1, 1, PSMCT32) == 0x807F7FFEu, "fog halfway to red: (128 * 255 + 127 * FOGCOL) >> 8");
    gs.WriteRegister(0x0A, u64(0) << 56);                                           // FOG: F 0 for XYZ2
    gs.WriteRegister(0x05, (u64(8) << 4) | (u64(0) << 4) << 16);                    // XYZ2 (8,0)
    gs.WriteRegister(0x05, (u64(12) << 4) | (u64(4) << 4) << 16);                   // XYZ2 (12,4)
    gs.Finish();
    Check(gs.memory.Read(0, 1, 9, 1, PSMCT32) == 0x800000FEu, "F 0 from the FOG register: FOGCOL (* 255 / 256)");
}

// A flat depth stays exact across a triangle: Burnout 3's loading bar is drawn at
// z 0xFFFFFF with GEQUAL over a buffer cleared to 0xFFFFFF, and float
// interpolation once lost the last bit and carved it into stripes.
void GsKeepsAFlatDepthExact() {
    using namespace ps2host::gs;
    Gs gs;
    gs.WriteRegister(0x4C, (u64(0) << 0) | (u64(1) << 16) | (u64(PSMCT32) << 24));   // FRAME: fbp 0, 64 wide
    gs.WriteRegister(0x4E, u64(8) | (u64(PSMZ24 & 0xF) << 24));                      // ZBUF: zbp 8 (blocks 256)
    gs.WriteRegister(0x40, u64(63) << 16 | u64(63) << 48);                          // SCISSOR 0..63
    for (u32 y = 0; y < 64; ++y)
        for (u32 x = 0; x < 64; ++x) gs.memory.Write(256, 1, x, y, PSMZ24, 0xFFFFFF);
    gs.WriteRegister(0x47, 1ull << 16 | 2ull << 17);                                // TEST: Z GEQUAL
    gs.WriteRegister(0x00, 3);                                                      // PRIM: triangle
    gs.WriteRegister(0x01, 0x80FFFFFFull);
    const u64 z = u64(0xFFFFFF) << 32;
    gs.WriteRegister(0x05, (u64(3) << 4) | (u64(1) << 4) << 16 | z);
    gs.WriteRegister(0x05, (u64(61) << 4) | (u64(1) << 4) << 16 | z);
    gs.WriteRegister(0x05, (u64(3) << 4) | (u64(37) << 4) << 16 | z);
    gs.Finish();
    u32 missing = 0;
    for (u32 y = 2; y < 18; ++y)
        for (u32 x = 4; x < 20; ++x)
            if (gs.memory.Read(0, 1, x, y, PSMCT32) != 0x80FFFFFFu) ++missing;
    Check(missing == 0, "a flat depth passes GEQUAL against itself everywhere");
}

// Triangles fill top-left: a pixel on an edge is drawn only when the edge is a
// left or top one, so two triangles sharing an edge draw it once, and a right
// or bottom edge on a pixel leaves it alone. Burnout 3's text-entry keys are
// An IMAGE packet taken a run of words at a time (Gs::Words: its quadwords
// to the transfer together) stores what it stores a word at a time, for
// every format, 24-bit pixels across quadwords and a transfer that ends
// inside the packet included.

// A picture of 2 x 1, (1, 2, 3, 80h) and (9, 8, 7, 40h).
constexpr unsigned char kPng[] = {
    0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 2, 0, 0, 0, 1, 8, 6, 0, 0, 0,
    0xF4, 0x22, 0x7F, 0x8A, 0x00, 0x00, 0x00, 0x14, 0x49, 0x44, 0x41, 0x54, 0x78, 0x01, 0x01, 0x09, 0x00, 0xF6,
    0xFF, 0x00, 0x01, 0x02, 0x03, 0x80, 0x09, 0x08, 0x07, 0x40, 0x03, 0x3B, 0x00, 0xDF, 0xF6, 0x95, 0xFD, 0xD1,
    0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

/* PCSX2's names for a texture pack: a 64x64 PSMT4 texture's blocks hashed as
   PCSX2 hashes them (the reference from xxhash's own XXH3 over the same
   blocks, in PCSX2's order), its CLUT's 16 entries from CSA's; and file
   names of every form read back. */
void TexturePackNamesAsPcsx2() {
    namespace texture_pack = ps2host::texture_pack;
    ps2host::gs::Memory memory;
    for (std::size_t i = 0; i < (4u << 20); ++i) memory.data()[i] = std::uint8_t((i * 7) % 251);
    std::uint32_t clut[256];
    for (std::uint32_t i = 0; i < 256; ++i) clut[i] = i * 0x01020304u + 5;
    const std::uint64_t tex0 = 0x100 | 2ull << 14 | 0x14ull << 20 | 6ull << 26 | 6ull << 30 | 3ull << 56;
    const texture_pack::Name name = texture_pack::NameOf(memory, tex0, 0, 0, clut);
    Check(name.Text() == "c7671cbbc91ae787-c31b5682050eba5e-00001994", "a 4-bit texture's PCSX2 name");
    // An 8-bit one as games send it, in 32-bit pixels, half as wide and as high.
    for (std::uint32_t i = 0; i < 32 * 32; ++i)
        memory.Write(0, 1, i % 32, i / 32, ps2host::gs::PSMCT32, i * 0x9E3779B1u);
    const std::uint64_t sent = 2ull << 14 | 0x13ull << 20 | 6ull << 26 | 6ull << 30;
    Check(texture_pack::NameOf(memory, sent, 0, 0, clut).Text() == "766aa2c60ed376cf-62f45f03aa54a692-00001993",
          "an 8-bit texture's");
    // A pack's files by name, in a folder of their own: the forms PCSX2 reads.
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "ps2host_texture_pack_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "sub");
    for (const char* file : {"c7671cbbc91ae787-c31b5682050eba5e-00005994.dds", "sub/1a2b-00001980.png",
                             "3c4d-r64x32-00001980.png", "5e6f-7a8b-r0x16-00001993.dds", "not-a-texture.png",
                             "1234-5678.txt"}) {
        std::FILE* f = std::fopen((dir / file).string().c_str(), "wb");
        if (f) std::fclose(f);
    }
    Check(texture_pack::Open(dir.string()) == 4, "a pack's files of every form, in folders too");
    bool pending = false;
    texture_pack::Find(name, &pending);
    Check(pending, "a texture the pack has (TCC's bit ignored): its file read in the background");
    // The background read done before the folder goes: a file it still had
    // open could not be removed (Windows), and remove_all threw - the tests
    // ended there, now and then.
    for (int i = 0; i < 200 && pending; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        texture_pack::Find(name, &pending);
    }
    texture_pack::Open("");
    // A game's own file, with no pack.
    if (std::FILE* f = std::fopen((dir / "own.png").string().c_str(), "wb")) {
        std::fwrite(kPng, 1, sizeof kPng, f);
        std::fclose(f);
    }
    texture_pack::Name mine;
    mine.texture = 0x9A;
    mine.bits = 0x1993;
    Check(texture_pack::SetOverride(mine.Text(), dir / "own.png") && texture_pack::Wanted(mine.bits), "a file for a texture");
    std::shared_ptr<const texture_pack::Image> own = texture_pack::Find(mine, &pending);
    for (int i = 0; i < 200 && pending; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        own = texture_pack::Find(mine, &pending);
    }
    Check(own && own->width == 2 && own->height == 1 && own->levels == 2 && own->data[3] == 0x80 && own->data[4] == 9,
          "a game's own file is read in the background, whatever the pack");
    texture_pack::ClearOverrides();
    Check(!texture_pack::Active() && !texture_pack::Find(mine, &pending) && !pending, "and gone when cleared");
    std::error_code ignored;
    fs::remove_all(dir, ignored);
}

void GsTakesImagesInBlocks() {
    using namespace ps2host::gs;
    const u32 psms[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH,
                        PSMZ32, PSMZ24, PSMZ16, PSMZ16S};
    u32 seed = 7, wrong = 0;
    for (u32 psm : psms) {
        std::vector<u32> stream;
        auto qword = [&](u64 low, u64 high) {
            stream.insert(stream.end(), {u32(low), u32(low >> 32), u32(high), u32(high >> 32)});
        };
        const u32 w = 37, h = 9, qwords = 60;   // 60 quadwords: more than 37x9 pixels of most formats
        qword(4 | u64(1) << 60, 0xE);           // A+D, four registers
        qword(u64(0x40) << 32 | u64(2) << 48 | u64(psm) << 56, 0x50);  // BITBLTBUF: DBP 0x40, DBW 2
        qword(u64(5) << 32 | u64(3) << 48, 0x51);                      // TRXPOS: 5, 3
        qword(w | u64(h) << 32, 0x52);                                 // TRXREG
        qword(0, 0x53);                                                // TRXDIR: host to local
        qword(qwords | u64(2) << 58, 0);        // IMAGE
        for (u32 i = 0; i < 4 * qwords; ++i) stream.push_back(seed = seed * 1664525u + 1013904223u);
        auto one = std::make_unique<Gs>(), blocks = std::make_unique<Gs>();
        for (u32 word : stream) one->Word(3, word);
        for (std::size_t at = 0, step = 1; at < stream.size(); at += step, step = step * 3 % 23 + 1)
            blocks->Words(3, stream.data() + at, u32(std::min(step, stream.size() - at)));
        if (std::memcmp(one->memory.data(), blocks->memory.data(), 4u << 20) != 0 || !one->uploads() ||
            !blocks->uploads())
            ++wrong;
    }
    Check(wrong == 0, "GS image packets taken in blocks store as a word at a time");
}

// A local-to-host transfer (TRXDIR 1) sends out what an upload of the same
// rectangle took, packed the same way, for every format - PES 5 reads its
// picture back before the kick-off.
void GsSendsOutWhatItTook() {
    using namespace ps2host::gs;
    const u32 psms[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH,
                        PSMZ32, PSMZ24, PSMZ16, PSMZ16S};
    u32 seed = 11, wrong = 0;
    for (u32 psm : psms) {
        const u32 w = 38, h = 9;                // an even count: 4-bit pixels fill whole bytes
        const u32 bits = (psm == PSMCT32 || psm == PSMZ32) ? 32 : (psm == PSMCT24 || psm == PSMZ24) ? 24
                         : (psm == PSMT8 || psm == PSMT8H) ? 8
                         : (psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH) ? 4 : 16;
        const u32 bytes = w * h * bits / 8, qwords = (bytes + 15) / 16;
        std::vector<u32> stream;
        auto qword = [&](u64 low, u64 high) {
            stream.insert(stream.end(), {u32(low), u32(low >> 32), u32(high), u32(high >> 32)});
        };
        const u64 buffer = 0x40 | u64(2) << 16 | u64(psm) << 24;         // BP 0x40, BW 2, the format
        qword(4 | u64(1) << 60, 0xE);                                     // A+D, four registers
        qword(buffer | buffer << 32, 0x50);                               // BITBLTBUF: both ways the same
        qword(5 | u64(3) << 16 | u64(5) << 32 | u64(3) << 48, 0x51);      // TRXPOS: (5, 3) both ways
        qword(w | u64(h) << 32, 0x52);                                    // TRXREG
        qword(0, 0x53);                                                   // TRXDIR: host to local
        qword(qwords | u64(2) << 58, 0);                                  // IMAGE
        for (u32 i = 0; i < 4 * qwords; ++i) stream.push_back(seed = seed * 1664525u + 1013904223u);
        auto gs = std::make_unique<Gs>();
        gs->Words(3, stream.data(), u32(stream.size()));
        gs->WriteRegister(0x53, 1);                                       // TRXDIR: local to host
        std::vector<std::uint8_t> out(16 * qwords + 32, 0xEE);
        const std::size_t got = gs->TakeDownload(out.data(), out.size());
        const auto* sent = reinterpret_cast<const std::uint8_t*>(stream.data() + 4 * 6);
        if (got != 16 * qwords || std::memcmp(out.data(), sent, bytes) != 0 || gs->TakeDownload(out.data(), 16) != 0)
            ++wrong;
    }
    Check(wrong == 0, "a local-to-host transfer sends out what the upload took, for every format");
}

// cells whose right edge lies on a whole pixel, translucent: drawn on both
// sides they doubled a column.
void GsFillsTopLeft() {
    using namespace ps2host::gs;
    Gs gs;
    gs.WriteRegister(0x4C, (u64(0) << 0) | (u64(1) << 16) | (u64(PSMCT32) << 24));   // FRAME: fbp 0, 64 wide
    gs.WriteRegister(0x40, u64(63) << 16 | u64(63) << 48);                          // SCISSOR 0..63
    gs.WriteRegister(0x42, 0ull | 2ull << 2 | 2ull << 4 | 1ull << 6 | 0x80ull << 32); // ALPHA: Cs * FIX 1.0 + Cd
    gs.WriteRegister(0x00, 3 | 1 << 6);                                             // PRIM: triangle, ABE
    gs.WriteRegister(0x01, 0x80101010ull);
    const auto xy = [](u32 x, u32 y) { return (u64(x) << 4) | (u64(y) << 4) << 16; };
    gs.WriteRegister(0x05, xy(2, 2));                                               // the square (2,2)-(10,10)
    gs.WriteRegister(0x05, xy(10, 2));                                              // in two halves on its diagonal
    gs.WriteRegister(0x05, xy(10, 10));
    gs.WriteRegister(0x05, xy(2, 2));
    gs.WriteRegister(0x05, xy(10, 10));
    gs.WriteRegister(0x05, xy(2, 10));
    gs.Finish();
    u32 once = 0, twice = 0, outside = 0;
    for (u32 y = 0; y < 12; ++y)
        for (u32 x = 0; x < 12; ++x) {
            const u32 rgb = gs.memory.Read(0, 1, x, y, PSMCT32) & 0xFFFFFF;
            const bool inside = x >= 2 && x < 10 && y >= 2 && y < 10;
            if (inside && rgb == 0x101010) ++once;
            if (rgb == 0x202020) ++twice;
            if (!inside && rgb != 0) ++outside;
        }
    Check(once == 64, "every pixel of the square drawn once");
    Check(twice == 0, "the shared diagonal drawn once, not by both halves");
    Check(outside == 0, "the right and bottom edges, on whole pixels, not drawn");
}

#if PS2HOST_VULKAN
// GS local memory on the GPU (--gpu): targets and depth buffers swizzled into it
// and out of it by a compute shader must land where the GS model puts them,
// byte for byte, in every format a target or depth buffer takes.
void GpuMemorySwizzlesAsTheGs() {
    using namespace ps2host::gs;
    std::string error;
    auto gpu = ps2gpu::CreateGpu(&error);
    if (!gpu) {
        std::printf("  (no Vulkan device, GPU local memory unchecked: %s)\n", error.c_str());
        return;
    }
    auto renderer = ps2gpu::CreateGsRenderer(*gpu, &error);
    Check(renderer != nullptr, "the GPU renderer starts");
    if (!renderer) return;
    const u32 w = 128, h = 64, fbw = 2;
    u32 seed = 12345;
    auto next = [&] { seed = seed * 1664525u + 1013904223u; return seed; };
    auto to16 = [](u32 c) {
        return ((c >> 3) & 31) | (((c >> 11) & 31) << 5) | (((c >> 19) & 31) << 10) | ((c >> 31) << 15);
    };
    auto from16 = [](u32 c) {
        return ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19) | ((c & 0x8000) ? 0x80000000u : 0);
    };
    Memory reference;                               // what the GPU's copy must hold, all along
    std::vector<u8> gpu_bytes(4u << 20);
    auto same_memory = [&] {
        renderer->MemoryRead(0, 16384, gpu_bytes.data());
        return std::memcmp(gpu_bytes.data(), reference.data(), gpu_bytes.size()) == 0;
    };
    struct Format { u32 psm; bool depth; const char* name; };
    const Format formats[] = {{PSMCT32, false, "CT32"}, {PSMCT24, false, "CT24"}, {PSMCT16, false, "CT16"},
                              {PSMCT16S, false, "CT16S"}, {PSMZ32, true, "Z32"}, {PSMZ24, true, "Z24"},
                              {PSMZ16, true, "Z16"}, {PSMZ16S, true, "Z16S"}};
    u32 base = 0x40;                                // FBP, in 2048-word units; a new place each time
    for (const Format& f : formats) {
        const bool sixteen = f.psm == PSMCT16 || f.psm == PSMCT16S || f.psm == PSMZ16 || f.psm == PSMZ16S;
        // Image to memory.
        std::vector<u32> pixels(w * h);
        for (u32& p : pixels) p = f.depth ? next() & (sixteen ? 0xFFFFu : 0xFFFFFFu) : next();
        if (f.depth) {
            renderer->UploadDepth(base, w, h, pixels.data());
            Check(renderer->DepthToMemory(base, w, h, fbw, f.psm, w, h), "a depth buffer goes to GPU memory");
        } else {
            renderer->UploadTarget(base, fbw, f.psm, pixels.data(), w, h);
            Check(renderer->TargetToMemory(base, fbw, f.psm, w, h), "a target goes to GPU memory");
        }
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < w; ++x) {
                const u32 c = pixels[y * w + x];
                reference.Write(base * 32, fbw, x, y, f.psm, !f.depth && sixteen ? to16(c) : c);
            }
        std::string what = std::string(f.name) + ": an image swizzled on the GPU as the GS lays it out";
        Check(same_memory(), what.c_str());
        // Memory to image: other bytes there, from the CPU.
        const u32 blocks = fbw * (sixteen ? 1 : 2) * 32;   // the 64 rows' pages
        for (u32 i = base * 32 * 256; i < (base * 32 + blocks) * 256; ++i) reference.data()[i] = u8(next() >> 24);
        renderer->MemoryWrite(base * 32, base * 32 + blocks, reference.data() + base * 32 * 256);
        std::vector<u32> back;
        u32 bw_ = 0, bh = 0;
        if (f.depth) {
            renderer->DepthFromMemory(base, w, h, fbw, f.psm);
            Check(renderer->ReadDepth(base, w, h, &back), "a depth buffer reads back");
        } else {
            renderer->TargetFromMemory(base, fbw, f.psm, w, h);
            Check(renderer->ReadTarget(base, fbw, f.psm, &back, &bw_, &bh) && bw_ == w, "a target reads back");
        }
        u32 wrong = 0;
        for (u32 y = 0; y < h && back.size() == w * h; ++y)
            for (u32 x = 0; x < w; ++x) {
                const u32 raw = reference.Read(base * 32, fbw, x, y, f.psm);
                // Depth goes through a float (Z / 2^32): exact up to 24 bits.
                const u32 want = f.depth ? (raw >= 0xFFFFFF80u ? 0xFFFFFFFFu : u32(float(raw)))
                                         : sixteen ? from16(raw) : raw;
                if (back[y * w + x] != want) ++wrong;
            }
        what = std::string(f.name) + ": memory unswizzled on the GPU as the GS reads it";
        Check(back.size() == w * h && wrong == 0, what.c_str());
        base += 8;
    }
}

// A target drawn at 2x-4x taken to memory and back (swizzle.comp, its
// specialised pipelines): GS memory and every pixel as the scalar GS has them.
void GpuScaledColourTransfersAsTheGs() {
    using namespace ps2host::gs;
    std::string error;
    auto gpu = ps2gpu::CreateGpu(&error);
    if (!gpu) return;
    auto renderer = ps2gpu::CreateGsRenderer(*gpu, &error);
    Check(renderer != nullptr, "scaled transfer renderer starts");
    if (!renderer) return;
    Memory reference;
    renderer->MemoryWrite(0, 16384, reference.data());
    const u32 w = 384, h = 64, fbw = 6;
    u32 base = 0x20, seed = 52413;
    auto next = [&] { return seed = seed * 1664525u + 1013904223u; };
    for (u32 scale : {2u, 3u, 4u}) {
        renderer->SetScale(scale);
        for (u32 psm : {PSMCT32, PSMCT24, PSMCT16, PSMCT16S}) {
            const bool sixteen = psm == PSMCT16 || psm == PSMCT16S;
            renderer->TargetFromMemory(base, fbw, psm, w, h);
            ps2gpu::GsDrawState state;
            state.fbp = base; state.fbw = fbw; state.psm = psm;
            state.width = w; state.height = h;
            state.scissor_x1 = w - 1; state.scissor_y1 = h - 1;
            const ps2gpu::GsVertex vertices[] = {
                {0, 0, 0, 16, 32, 64, 128, 0, 0, 1},
                {float(w), 0, 0, 16, 32, 64, 128, 0, 0, 1},
                {0, float(h), 0, 16, 32, 64, 128, 0, 0, 1},
                {float(w), 0, 0, 16, 32, 64, 128, 0, 0, 1},
                {float(w), float(h), 0, 16, 32, 64, 128, 0, 0, 1},
                {0, float(h), 0, 16, 32, 64, 128, 0, 0, 1}};
            renderer->DrawTriangles(state, vertices, 6);
            Check(renderer->TargetToMemory(base, fbw, psm, w, h), "scaled target swizzles to memory");
            for (u32 y = 0; y < h; ++y)
                for (u32 x = 0; x < w; ++x) {
                    u32 c = 0x80402010u;
                    if (sixteen) c = ((c >> 3) & 31) | (((c >> 11) & 31) << 5) |
                        (((c >> 19) & 31) << 10) | ((c >> 31) << 15);
                    reference.Write(base * 32, fbw, x, y, psm, c);
                }
            std::vector<u8> bytes(4u << 20);
            renderer->MemoryRead(0, 16384, bytes.data());
            Check(std::memcmp(bytes.data(), reference.data(), bytes.size()) == 0,
                  "2x/3x/4x color transfer matches scalar GS memory");
            const u32 begin = base * 32, end = begin + fbw * (sixteen ? 1 : 2) * 32;
            for (u32 i = begin * 256; i < end * 256; ++i) reference.data()[i] = u8(next() >> 24);
            renderer->MemoryWrite(begin, end, reference.data() + begin * 256);
            renderer->TargetFromMemory(base, fbw, psm, w, h);
            std::vector<u32> back;
            u32 width = 0, height = 0;
            Check(renderer->ReadTarget(base, fbw, psm, &back, &width, &height) && width == w && height == h,
                  "scaled reloaded image reads at native dimensions");
            u32 wrong = 0;
            if (back.size() == w * h)
                for (u32 y = 0; y < h; ++y)
                    for (u32 x = 0; x < w; ++x) {
                        const u32 raw = reference.Read(begin, fbw, x, y, psm);
                        const u32 want = sixteen ? ((raw & 31) << 3) | (((raw >> 5) & 31) << 11) |
                            (((raw >> 10) & 31) << 19) | ((raw & 0x8000) ? 0x80000000u : 0) : raw;
                        if (back[y * w + x] != want) ++wrong;
                    }
            Check(back.size() == w * h && wrong == 0, "scaled reload preserves every native color pixel");
            base += 16;
        }
    }
}

// Textures decoded on the GPU from its copy of local memory (--gpu, when the
// GPU holds their blocks) must come out texel for texel as the GS model
// decodes them: every format, CLUTs (CSA for 4-bit ones), TEXA, region modes.
void GpuDecodesTexturesAsTheGs() {
    using namespace ps2host::gs;
    std::string error;
    auto gpu = ps2gpu::CreateGpu(&error);
    if (!gpu) return;                               // reported by GpuMemorySwizzlesAsTheGs
    auto renderer = ps2gpu::CreateGsRenderer(*gpu, &error);
    if (!renderer) return;
    Gs gs;
    gs.rasterize = false;
    u32 seed = 777;
    for (u32 i = 0; i < (4u << 20); ++i) {
        seed = seed * 1664525u + 1013904223u;
        gs.memory.data()[i] = u8(seed >> 24);
    }
    renderer->MemoryWrite(0, 16384, gs.memory.data());
    std::vector<u32> decoded;
    gs.on_draw = [&](const Gs::DrawCall&) {
        u32 w = 0, h = 0;
        gs.DecodeTexture(&decoded, &w, &h);
    };
    struct Case { u32 psm, cpsm, csa; u64 clamp; const char* name; };
    const u64 region_clamp = 2 | 2 << 2 | u64(5) << 4 | u64(40) << 14 | u64(3) << 24 | u64(20) << 34;
    const u64 region_repeat = 3 | 3 << 2 | u64(15) << 4 | u64(32) << 14 | u64(7) << 24 | u64(8) << 34;
    const Case cases[] = {
        {PSMCT32, 0, 0, 0, "CT32"}, {PSMCT24, 0, 0, 0, "CT24"}, {PSMCT16, 0, 0, 0, "CT16"},
        {PSMCT16S, 0, 0, region_clamp, "CT16S, region clamp"}, {PSMT8, 0, 0, 0, "T8, CT32 CLUT"},
        {PSMT8, PSMCT16, 0, region_repeat, "T8, CT16 CLUT, region repeat"}, {PSMT4, 0, 3, 0, "T4, CSA 3"},
        {PSMT8H, 0, 0, 0, "T8H"}, {PSMT4HL, 0, 5, 0, "T4HL"}, {PSMT4HH, 0, 1, 0, "T4HH"},
        {PSMZ32, 0, 0, 0, "Z32"}, {PSMZ24, 0, 0, 0, "Z24"}, {PSMZ16, 0, 0, 0, "Z16"}, {PSMZ16S, 0, 0, 0, "Z16S"}};
    u64 key = 1;
    for (const Case& k : cases) {
        const u32 tbp = 0x480, tbw = 2, lw = 6, lh = 6;             // 64 x 64
        const u64 texa = 0x40 | 1ull << 15 | 0x90ull << 32;           // TA0 0x40, AEM, TA1 0x90
        const u64 tex0 = u64(tbp) | u64(tbw) << 14 | u64(k.psm) << 20 | u64(lw) << 26 | u64(lh) << 30 |
                         u64(0x2400) << 37 | u64(k.cpsm) << 51 | u64(k.csa) << 56 | 1ull << 61;   // CLD 1
        gs.WriteRegister(0x3B, texa);
        gs.WriteRegister(0x08, k.clamp);
        gs.WriteRegister(0x06, tex0);
        gs.WriteRegister(0x00, 6 | 1 << 4);                           // a textured sprite
        gs.WriteRegister(0x05, 0);
        gs.WriteRegister(0x05, (u64(16) << 4) | (u64(16) << 4) << 16);
        ps2gpu::GsTextureDecode d;
        d.tbp = tbp;
        d.tbw = tbw;
        d.psm = k.psm;
        d.tw = 1u << lw;
        d.th = 1u << lh;
        d.wms = u32(k.clamp & 3);
        d.wmt = u32(k.clamp >> 2 & 3);
        d.minu = u32(k.clamp >> 4 & 1023);
        d.maxu = u32(k.clamp >> 14 & 1023);
        d.minv = u32(k.clamp >> 24 & 1023);
        d.maxv = u32(k.clamp >> 34 & 1023);
        d.texa_lo = u32(texa & 0x80FF);
        d.ta1 = u32(texa >> 32 & 0xFF);
        d.csa = k.csa;
        d.clut = gs.Clut().data();
        renderer->TextureFromMemory(key, d);
        std::vector<u32> back;
        u32 w = 0, h = 0;
        const bool read = renderer->ReadTexture(key, &back, &w, &h);
        u32 wrong = 0;
        for (std::size_t i = 0; i < back.size() && i < decoded.size(); ++i) wrong += back[i] != decoded[i];
        const std::string what = std::string(k.name) + ": decoded on the GPU as the GS model decodes it";
        Check(read && back.size() == decoded.size() && decoded.size() == 64 * 64 && wrong == 0, what.c_str());
        ++key;
        if (k.psm != PSMT8 && k.psm != PSMT4 && k.psm != PSMT8H && k.psm != PSMT4HL && k.psm != PSMT4HH) continue;
        // The same through a CLUT the GPU loads from its own copy of memory
        // (--gpu, a CLUT drawn on the GPU): its other rows garbage first, so
        // a texture reading any row the load did not set fails.
        std::vector<u32> garbage(256);
        for (u32 i = 0; i < 256; ++i) garbage[i] = i * 0x9E3779B9u;
        const bool eight = k.psm == PSMT8 || k.psm == PSMT8H;
        renderer->ClutRows(garbage.data(), 0xFFFF);
        if (!eight) renderer->ClutRows(gs.Clut().data(), ~(1u << (k.csa % 16)));
        ps2gpu::GsClutLoad load;
        load.cbp = 0x2400;
        load.cpsm = k.cpsm;
        load.csa = k.csa;
        load.eight = eight;
        load.texa_lo = d.texa_lo;
        load.ta1 = d.ta1;
        renderer->ClutFromMemory(load);
        d.clut = nullptr;
        renderer->TextureFromMemory(key, d);
        back.clear();
        const bool again = renderer->ReadTexture(key, &back, &w, &h);
        wrong = 0;
        for (std::size_t i = 0; i < back.size() && i < decoded.size(); ++i) wrong += back[i] != decoded[i];
        const std::string loaded = std::string(k.name) + ": through a CLUT loaded on the GPU";
        Check(again && back.size() == decoded.size() && wrong == 0, loaded.c_str());
        ++key;
    }
}

/* A texture a game sends again every frame, always the same, its palette beside
   what the GPU draws (PES 5's lists of crests): its file, read meanwhile, is
   drawn all the same. Through the one GS and its renderer, so after every
   other test. */
void TextureSentAgainGetsItsFile() {
    using namespace ps2host::gs;
    namespace fs = std::filesystem;
    namespace texture_pack = ps2host::texture_pack;
    std::string error;
    if (!ps2host::StartGpuRenderer(&error, ps2host::GpuMode::Primary, false)) return;   // GpuMemorySwizzlesAsTheGs said so
    Gs& gs = TheGs();
    // 16 x 16 at 8 bits, its palette in the last four blocks before the frame's.
    const u32 texture = 0x2000, page = 32, palette = page - 4;
    const u64 tex0 = texture | u64(2) << 14 | u64(PSMT8) << 20 | u64(4) << 26 | u64(4) << 30 | u64(1) << 34 |
                     u64(1) << 35 | u64(palette) << 37 | u64(1) << 61;
    const auto send = [&](u32 block, u32 width, u32 psm, u64 pixels, int count) {       // 16 x 16 of them
        gs.WriteRegister(0x50, u64(block) << 32 | u64(width) << 48 | u64(psm) << 56);   // BITBLTBUF
        gs.WriteRegister(0x51, 0);                                                      // TRXPOS
        gs.WriteRegister(0x52, 16 | u64(16) << 32);                                     // TRXREG
        gs.WriteRegister(0x53, 0);                                                      // TRXDIR: host to local
        for (int i = 0; i < count; ++i) gs.WriteRegister(0x54, pixels);                 // HWREG
    };
    // Two frames, the second's palette sent beside the first's drawing: blue
    // pixels as a sprite, and the first one read back.
    const auto frame = [&] {
        for (int i = 0; i < 2; ++i) {
            send(texture, 2, PSMT8, 0, 32);
            send(palette, 1, PSMCT32, 0x80FF000080FF0000ull, 128);
            gs.WriteRegister(0x4C, page / 32 | u64(1) << 16 | u64(PSMCT32) << 24);      // FRAME: 64 wide
            gs.WriteRegister(0x40, u64(63) << 16 | u64(63) << 48);                      // SCISSOR
            gs.WriteRegister(0x06, tex0);
            gs.WriteRegister(0x00, 6 | 1 << 4 | 1 << 8);                                // PRIM: a sprite, TME, FST
            gs.WriteRegister(0x03, 0);
            gs.WriteRegister(0x05, 0);
            gs.WriteRegister(0x03, 256 | 256 << 16);
            gs.WriteRegister(0x05, 256 | 256 << 16);
        }
        gs.WriteRegister(0x50, page | u64(1) << 16 | u64(PSMCT32) << 24);
        gs.WriteRegister(0x52, 4 | u64(1) << 32);
        gs.WriteRegister(0x53, 1);                                                      // local to host
        u32 out[4] = {};
        gs.TakeDownload(reinterpret_cast<std::uint8_t*>(out), sizeof out);
        return out[0] & 0xFFFFFF;
    };
    Check(frame() == 0xFF0000, "a texture is drawn as the game sent it");
    const fs::path file = fs::temp_directory_path() / "ps2host_sent_again.png";
    if (std::FILE* f = std::fopen(file.string().c_str(), "wb")) {
        std::fwrite(kPng, 1, sizeof kPng, f);
        std::fclose(f);
    }
    texture_pack::SetOverride(texture_pack::NameOf(gs.memory, tex0, 0, 0, gs.Clut().data()).Text(), file);
    u32 got = 0xFF0000;
    for (int i = 0; i < 200 && got == 0xFF0000; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        got = frame();
    }
    Check(got == 0x030201, "and as its file once that is read, though sent again every frame");
    texture_pack::ClearOverrides();
    std::error_code ignored;
    fs::remove(file, ignored);
}
/* The words of a picture a game has declared, the signs it puts together on a page and its fonts are drawn with sharp
   edges where they are drawn larger; as they were while that is off. Through the GS and the renderer of the test above. */
void DeclaredLettersAreSharp() {
    using namespace ps2host::gs;
    if (!ps2host::GpuPrimary()) return;
    Gs& gs = TheGs();
    // 16 x 16 at 8 bits: a light stroke of four texels on dark, half of one on either side.
    const u32 palette = 0x2500, page = 64;
    static const u8 stroke[16] = {0, 0, 0, 0, 0, 1, 2, 2, 2, 2, 1};
    static const u32 colours[256] = {0x80000000, 0x80808080, 0x80FFFFFF};
    const auto tex0 = [&](u32 block) {
        return block | u64(2) << 14 | u64(PSMT8) << 20 | u64(4) << 26 | u64(4) << 30 | u64(1) << 34 | u64(1) << 35 |
               u64(palette) << 37 | u64(1) << 61;
    };
    const auto send = [&](u32 block, u32 width, u32 psm, u32 w = 16, u32 h = 16) {
        gs.WriteRegister(0x50, u64(block) << 32 | u64(width) << 48 | u64(psm) << 56);   // BITBLTBUF
        gs.WriteRegister(0x51, 0);                                                      // TRXPOS
        gs.WriteRegister(0x52, w | u64(h) << 32);                                       // TRXREG
        gs.WriteRegister(0x53, 0);                                                      // TRXDIR: host to local
    };
    const auto upload = [&](u32 block) {
        send(palette, 1, PSMCT32);
        gs.Image(reinterpret_cast<const u8*>(colours), 64);
        send(block, 2, PSMT8);
        for (int y = 0; y < 16; ++y) gs.Image(stroke, 1);
        gs.WriteRegister(0x06, tex0(block));
        return ps2host::texture_pack::NameOf(gs.memory, tex0(block), 0, 0, gs.Clut().data());
    };
    // Four times as large: the pixels of a row in its upper half, and of one in its lower, neither dark nor light - or,
    // of their alpha (from bit 24), neither nothing nor 128.
    const auto soft = [&](u32 shift = 0) {
        gs.WriteRegister(0x4C, page / 32 | u64(1) << 16 | u64(PSMCT32) << 24);          // FRAME: 64 wide
        gs.WriteRegister(0x40, u64(63) << 16 | u64(63) << 48);                          // SCISSOR
        gs.WriteRegister(0x14, 1 << 5 | 1 << 6);                                        // TEX1: bilinear
        gs.WriteRegister(0x00, 6 | 1 << 4 | 1 << 8);                                    // PRIM: a sprite, TME, FST
        gs.WriteRegister(0x03, 0);
        gs.WriteRegister(0x05, 0);
        gs.WriteRegister(0x03, 256 | 256 << 16);
        gs.WriteRegister(0x05, 1024 | 1024 << 16);
        std::array<int, 2> n{};
        for (int half = 0; half < 2; ++half) {
            gs.WriteRegister(0x50, page | u64(1) << 16 | u64(PSMCT32) << 24);
            gs.WriteRegister(0x51, u64(half ? 48 : 16) << 16);
            gs.WriteRegister(0x52, 64 | u64(1) << 32);
            gs.WriteRegister(0x53, 1);                                                  // local to host
            u32 row[64] = {};
            gs.TakeDownload(reinterpret_cast<std::uint8_t*>(row), sizeof row);
            for (u32 pixel : row) n[half] += (pixel >> shift & 0xFF) > 4 && (pixel >> shift & 0xFF) < (shift ? 0x7Cu : 0xFBu);
        }
        return n;
    };
    ps2host::Lettering letters{};
    const ps2host::texture_pack::Name name = upload(0x2400);
    letters.pictures = {{{name.texture}, {{0, 0, 16, 16, 0}}}};
    ps2host::SetGpuLetters(letters);
    ps2host::ShowGpuLetters(true);
    std::array<int, 2> n = soft();
    Check(n[0] <= 6 && n[1] <= 6, "a declared picture's words have sharp edges");
    ps2host::ShowGpuLetters(false);
    n = soft();
    Check(n[0] >= 12 && n[1] >= 12, "and as they were with the letters off");
    // As a page of signs, elsewhere in memory: the one on it is its upper half.
    letters.pictures = {{{1}, {{0, 0, 16, 16, 0}}}};
    letters.sign_clut = name.clut;
    letters.sign_pitch = 16;
    letters.signs = {{0xb279b607a489783d, 16, 8, {0, 0, 16, 8, 0}}};
    ps2host::SetGpuLetters(letters);
    ps2host::ShowGpuLetters(true);
    upload(0x2440);
    n = soft();
    Check(n[0] <= 6 && n[1] >= 12, "a sign on a page is found by its texels, and is sharp alone");
    // A font's page, 16 x 16 at 4 bits, by its CLUT's alphas. The 16 entries, a quarter of a block, go into one the GPU
    // has drawn: what the game sends there is known all the same.
    letters.fonts = {{0, 19, 37, 55, 73, 91, 110, 128}};
    ps2host::SetGpuLetters(letters);
    static const u8 glyph[16] = {0, 0, 0x30, 0x77, 0x77, 0x03, 0, 0, 0, 0, 0x30, 0x77, 0x77, 0x03, 0, 0};
    send(0x2480, 2, PSMT4);
    for (int y = 0; y < 16; y += 2) gs.Image(glyph, 1);
    gs.WriteRegister(0x4C, palette / 32 | u64(1) << 16 | u64(PSMCT32) << 24);           // a sprite over the palette
    gs.WriteRegister(0x40, u64(63) << 16 | u64(31) << 48);
    gs.WriteRegister(0x00, 6);
    gs.WriteRegister(0x05, 0);
    gs.WriteRegister(0x05, 1024 | 512 << 16);
    u32 inks[16] = {};
    for (int i = 0; i < 8; ++i) inks[i] = u32(letters.fonts[0][std::size_t(i)]) << 24 | 0xFFFFFF;
    send(palette, 1, PSMCT32, 8, 2);
    gs.Image(reinterpret_cast<const u8*>(inks), 4);
    gs.WriteRegister(0x06, 0x2480 | u64(2) << 14 | u64(PSMT4) << 20 | u64(4) << 26 | u64(4) << 30 | u64(1) << 34 |
                               u64(1) << 35 | u64(palette) << 37 | u64(1) << 61);
    n = soft(24);
    Check(n[0] <= 6 && n[1] <= 6, "a font is found by its CLUT, though the GPU drew where the game sends it");
    ps2host::ShowGpuLetters(false);
    n = soft(24);
    Check(n[0] >= 12 && n[1] >= 12, "and is as it was with the letters off");
    ps2host::SetGpuLetters({});
}
#endif

// VIF1 into a VU: a microprogram loaded with MPG and run with MSCAL, UNPACK's
// formats, mask and skipping writes, and XGKICK.
void VifRunsMicroprogramsOnAVu() {
    ps2host::Vu vu(1);
    ps2host::VifStream vif;
    vif.vu = &vu;
    vif.double_buffered = true;
    std::vector<std::uint64_t> kicked;
    vu.on_kick = [&](std::uint64_t low, std::uint64_t) { kicked.push_back(low); };
    auto f = [](float x) { std::uint32_t u; std::memcpy(&u, &x, 4); return u; };
    const std::uint32_t kNopU = 0x000002FF, kNopL = 0x8000033C, kEnd = 0x40000000;
    const std::uint32_t program[] = {
        // 0: lq.xyzw vf1, 0(vi0)              1: add.xyzw vf2, vf1, vf1
        0x01E10000, kNopU, kNopL, 0x01E108A8,
        // 2: sq.xyzw vf2, 1(vi0) [E]          3: (the pair after the end)
        0x03E01001, kNopU | kEnd, kNopL, kNopU,
        // 4: iaddiu vi1, vi0, 2               5: xgkick vi1 [E]          6: -
        0x10010002, kNopU, 0x80000EFC, kNopU | kEnd, kNopL, kNopU};
    vif.Word(0x4A000000u | (7u << 16));                     // MPG 7 pairs at 0
    for (std::uint32_t w : program) vif.Word(w);
    vif.Word(0x01000101u);                                  // STCYCL CL 1 WL 1
    vif.Word(0x6C010000u);                                  // UNPACK V4-32, 1 at 0
    for (float x : {1.0f, 2.0f, 3.0f, 4.0f}) vif.Word(f(x));
    vif.Word(0x14000000u);                                  // MSCAL 0
    const std::uint32_t* q = vu.Quad(1);
    Check(q[0] == f(2) && q[1] == f(4) && q[2] == f(6) && q[3] == f(8), "VU: lq, add, sq");
    Check(vu.resume == 4 * 8, "VU: a program ends after the pair following its E bit");

    // V3-16 masked: w from the row register.
    vif.Word(0x20000000u);                                  // STMASK
    vif.Word(0x40u);                                        // cycle 0, w: row
    vif.Word(0x30000000u);                                  // STROW
    for (std::uint32_t w : {0u, 0u, 0u, f(1)}) vif.Word(w);
    vif.Word(0x79010003u);                                  // UNPACK V3-16 masked, 1 at 3
    vif.Word(0x0002FFFFu);
    vif.Word(0x00000003u);
    q = vu.Quad(3);
    Check(q[0] == 0xFFFFFFFFu && q[1] == 2 && q[2] == 3 && q[3] == f(1), "UNPACK V3-16, sign-extended, masked");

    // CL 2, WL 1: every other quadword.
    vif.Word(0x01000102u);                                  // STCYCL CL 2 WL 1
    vif.Word(0x6002000Au);                                  // UNPACK S-32, 2 at 10
    vif.Word(5);
    vif.Word(6);
    Check(vu.Quad(10)[3] == 5 && vu.Quad(11)[0] == 0 && vu.Quad(12)[1] == 6, "UNPACK skipping writes");

    // A GIF packet at quadword 2: one A+D register write, then EOP.
    std::uint32_t* tag = vu.Quad(2);
    tag[0] = 1u | 1u << 15;                                 // NLOOP 1, EOP
    tag[1] = 1u << 28;                                      // FLG PACKED, NREG 1
    tag[2] = 0xE;                                           // A+D
    tag[3] = 0;
    vif.Word(0x01000101u);
    vif.Word(0x14000004u);                                  // MSCAL 4 (byte 32)
    Check(kicked.size() == 2 && (kicked[0] & 0x7FFF) == 1, "XGKICK sends the tag and its data");
}

// The VU's visible timing: the flags reach FMAND four cycles after the FMAC
// operation, Q seven after DIV (WAITQ waits for it), and an upper beside a LOI
// reads the I from before - as Burnout 3's microcode depends on.
// The FMAC's four lanes at once (single precision, SSE) give what the
// arithmetic model gives a lane at a time in double: every operation, operand
// form, dest mask and destination, on bit patterns rich in zeros, denormals,
// infinities, NaNs and values near overflow and underflow.
void VuLanesAreTheModel() {
    auto context = std::make_unique<lifted::Context>(), scalar = std::make_unique<lifted::Context>();
    u32 seed = 2024, wrong = 0, runs = 0;
    auto next = [&] { return seed = seed * 1664525u + 1013904223u; };
    auto value = [&]() -> u32 {
        const u32 r = next(), sign = r & 0x80000000u;
        switch ((r >> 8) % 8) {
            case 0: return sign;                                            // zero
            case 1: return sign | (r & 0x007FFFFFu);                        // denormal
            case 2: return sign | 0x7F800000u | ((r >> 4) & 1);             // infinity, NaN
            case 3: return sign | 0x7F000000u | (next() & 0x007FFFFFu);     // near the top
            case 4: return sign | 0x00800000u | (next() & 0x00FFFFFFu);     // near the bottom
            case 5: return sign | 0x3F800000u | (next() & 0x007FFFFFu);     // about one
            default: return next();
        }
    };
    for (int i = 0; i < 200000; ++i) {
        for (auto& v : context->vf) for (u32& lane : v) lane = value();
        for (u32& lane : context->vacc) lane = value();
        context->vc[20 + 1] = value();                                       // I
        context->vc[20 + 2] = value();                                       // Q
        lifted::FmacOp f;
        f.op = int(next() % 7);
        f.operand = int(next() % 7);
        f.to_acc = (next() & 3) == 0;
        f.fd = next() % 32;
        f.fs = next() % 32;
        f.ft = next() % 32;
        f.dest = next() % 16;
        *scalar = *context;
        lifted::RunFmac(*context, f);
        lifted::RunFmacScalar(*scalar, f);
        ++runs;
        if (std::memcmp(context->vf, scalar->vf, sizeof context->vf) != 0 ||
            std::memcmp(context->vacc, scalar->vacc, sizeof context->vacc) != 0)
            ++wrong;
    }
    char what[96];
    std::snprintf(what, sizeof what, "VU FMAC lanes at once match the model (%u of %u differ)", wrong, runs);
    Check(wrong == 0, what);
}

// libmc2's handlers over a directory (mc2.h): a save made and read back, the
// listing the game's "open" reads sizes from, the answers it maps to errors.
void MemoryCardKeepsSaves() {
    namespace mc2 = ps2host::mc2;
    namespace fs = std::filesystem;
    const fs::path card = fs::temp_directory_path() / "ps2host_tests_memcard";
    std::error_code error;
    fs::remove_all(card, error);
    mc2::SetCardDirectory(card.u8string());
    auto context = std::make_unique<lifted::Context>();
    lifted::Context& c = *context;
    constexpr u32 kName = 0x00100100, kBuffer = 0x00100200, kEntries = 0x00100400, kCount = 0x00100300;
    auto name = [&](const char* text) {
        for (u32 i = 0;; ++i) {
            generated::Write8(kName + i, u8(text[i]));
            if (!text[i]) break;
        }
        c.r[5] = kName;
    };
    auto call = [&](void (*handler)(lifted::Context&)) { handler(c); return u32(c.r[2]); };
    c.r[4] = 0;
    name("SAVE");
    c.r[6] = 0x8427;
    Check(call(mc2::Create) == 0, "memory card: a directory made");
    Check(call(mc2::Create) == 0x81010011, "memory card: making it again is EEXIST");
    name("SAVE/data");
    c.r[6] = 0x8417;
    Check(call(mc2::Create) == 0, "memory card: a file made");
    for (u32 i = 0; i < 1500; ++i) generated::Write8(kBuffer + i, u8(i * 7));
    c.r[6] = kBuffer; c.r[7] = 0; c.r[8] = 1500;
    Check(call(mc2::WriteFile) == 1500, "memory card: written");
    for (u32 i = 0; i < 1500; ++i) generated::Write8(kBuffer + i, 0);
    c.r[6] = kBuffer; c.r[7] = 100; c.r[8] = 0;
    bool same = call(mc2::ReadFile) == 1400;
    for (u32 i = 0; i < 1400 && same; ++i) same = generated::ReadU8(kBuffer + i) == u8((i + 100) * 7);
    Check(same, "memory card: read back from an offset to the end");
    name("SAVE/data");
    c.r[6] = 0; c.r[7] = 1; c.r[8] = kEntries; c.r[9] = kCount;
    Check(call(mc2::GetDir) == 0 && generated::ReadU32(kCount) == 1 && generated::ReadU32(kEntries + 0x10) == 1500 &&
              (generated::ReadU32(kEntries + 0x14) & 0xFFFF) == 0x8497,
          "memory card: the listing gives the size and a written file's mode");
    name("SAVE/missing");
    Check(call(mc2::GetDir) == 0 && generated::ReadU32(kCount) == 0, "memory card: listing nothing is no error");
    name("NONE/data");
    Check(call(mc2::GetDir) == 0x81010002, "memory card: listing in no directory is ENOENT");
    name("SAVE/missing");
    c.r[6] = kBuffer; c.r[7] = 0; c.r[8] = 0;
    Check(call(mc2::ReadFile) == 0x81010002, "memory card: reading what is not there is ENOENT");
    name("../outside");
    c.r[6] = 0x8417;
    Check(call(mc2::Create) == 0x81010016 && !fs::exists(card.parent_path() / "outside"),
          "memory card: a path out of the card is refused");
    name("SAVE");
    c.r[6] = kEntries;
    Check(call(mc2::Lookup) == 0x81010011 && (generated::ReadU32(kEntries) & 0x20) != 0,
          "memory card: the lookup finds a directory");
    c.r[5] = kBuffer;
    Check(call(mc2::GetInfo) == 0 && generated::ReadU32(kBuffer) == 2 && generated::ReadU32(kBuffer + 4) == 1 &&
              generated::ReadU32(kBuffer + 8) < 8000,
          "memory card: a formatted PS2 card, its free space less the save");
    mc2::SetCardDirectory("");
    fs::remove_all(card, error);
}

// sceCdSt*: a ring of 4 sectors over a 16-sector disc whose every sector holds its number.
void CdStreamReadsFromTheRing() {
    using ps2host::kSectorSize;
    std::vector<u8> image(16 * kSectorSize);
    for (std::size_t i = 0; i < image.size(); ++i) image[i] = u8(i / kSectorSize);
    ps2host::GuestDisc().Use(image);
    auto stream = [](u32 command, u32 lsn, u32 size, u32 buffer) {
        std::vector<u8> data(0x14, 0);
        const u32 words[4] = {lsn, size, buffer, command};
        std::memcpy(data.data(), words, sizeof words);
        const auto answer = ps2host::CdStream(data);
        u32 result = 0;
        std::memcpy(&result, answer.data(), sizeof result);
        return result;
    };
    constexpr u32 buffer = 0x00180000;
    Check(stream(5, 4, 2, 0) == 1, "cd stream: init");
    Check(stream(2, 0, 1, buffer) == 0, "cd stream: nothing to read before the start");
    Check(stream(1, 2, 0, 0) == 1 && stream(6, 0, 0, 0) == 4, "cd stream: started, the ring full");
    Check(stream(2, 0, 3, buffer) == 3 && generated::ReadU8(buffer) == 2 &&
              generated::ReadU8(buffer + 2 * kSectorSize) == 4,
          "cd stream: reads on from the start");
    Check(stream(2, 0, 9, buffer) == 4 && generated::ReadU8(buffer) == 5 &&
              generated::ReadU8(buffer + 3 * kSectorSize) == 8,
          "cd stream: a read takes a ring's worth at most");
    Check(stream(4, 14, 0, 0) == 1 && stream(2, 0, 4, buffer) == 0x30u << 16,
          "cd stream: past the disc's end, a read error and no sectors");
    Check(stream(3, 0, 0, 0) == 1 && stream(2, 0, 1, buffer) == 0, "cd stream: nothing after the stop");
    ps2host::DelayRpcReply(0);                  // the reads' drive time, for no RPC end here
    ps2host::GuestDisc().Use({});
}

// A module's RPC answer comes after the console's round trip, and threads that
// all wait skip to it; a device's time (DelayRpcReply) is not such a trip.
void ModuleRpcAnswersAfterARoundTrip() {
    constexpr u32 kPacket = 0x00100000u, kTransfer = 0x00100100u, kReceive = 0x00100200u;
    ps2host::Memory& m = ps2host::GuestMemory();
    for (u32 i = 0; i < 0x20; i += 4) m.Write(kPacket + i, 0u, 4);
    m.Write(kPacket, 0x20u, 4);                         // the packet's size
    m.Write(kPacket + 8, 0x80000000u, 4);               // SIF command: the EE receives at...
    m.Write(kPacket + 16, kReceive, 4);
    const u32 transfer[4] = {kPacket, 0u, 0x20u, 0u};
    for (u32 i = 0; i < 4; ++i) m.Write(kTransfer + 4 * i, transfer[i], 4);
    ps2host::SifDma(kTransfer, 1);
    ps2host::SetVirtualClock(true);
    const std::vector<u8> request(0x40, 0);
    ps2host::QueueRpcEnd(request, 0x00180000u, 0x00180100u, 0x00180200u);
    Check(!ps2host::IopReplyPending() && ps2host::NanosToIopRoundTrip() == 50000,
          "IOP: a module's answer waits the round trip");
    ps2host::AdvanceClock(50000);
    Check(ps2host::IopReplyPending() && ps2host::NanosToIopRoundTrip() == 0 && ps2host::DeliverIopReply() &&
              m.Read(kReceive + 8, 4) == 0x80000008u,
          "IOP: then it is delivered, an RPC end");
    ps2host::DelayRpcReply(2000000);
    ps2host::QueueRpcEnd(request, 0x00180000u, 0x00180100u, 0x00180200u);
    Check(!ps2host::IopReplyPending() && ps2host::NanosToIopRoundTrip() < 0,
          "IOP: a device's time is not a round trip");
    ps2host::AdvanceClock(2000000);
    Check(ps2host::DeliverIopReply() && ps2host::IopRepliesQueued() == 0, "IOP: the device's answer, at its time");
    ps2host::SetVirtualClock(false);
}

// PES 5's "PSP Data Link" waits for the USB module's hello: without it the page
// stayed empty and could not be left.
void UsbPspLinkGivesTheWordBack() {
    constexpr u32 kPacket = 0x00100000u, kTransfer = 0x00100100u, kReceive = 0x00100200u;
    ps2host::Memory& m = ps2host::GuestMemory();
    const u32 packet[4] = {0x10u, 0u, 0x80000017u, 1u}, transfer[4] = {kPacket, 0u, 0x10u, 0u};
    for (u32 i = 0; i < 4; ++i) {
        m.Write(kPacket + 4 * i, packet[i], 4);
        m.Write(kTransfer + 4 * i, transfer[i], 4);
        m.Write(kReceive + 4 * i, 0u, 4);
    }
    ps2host::SifDma(kTransfer, 1);
    Check(ps2host::DeliverIopReply() && m.Read(kReceive + 8, 4) == 0x80000017u && m.Read(kReceive + 12, 4) == 1,
          "IOP: the USB link to a PSP starts");
}

// libmtap reads a port's result from the answer's second word. PES 5's memory
// card screens close the ports every frame until both answer 1: without an
// answer the screen after them stayed black.
void MultitapPortsOpenAndCloseAtOnce() {
    for (u32 procedure : {1u, 2u}) {
        const auto answer = ps2host::Mtap(procedure, std::vector<u8>(0x80, 0));
        u32 result = 0;
        if (answer.size() >= 8) std::memcpy(&result, answer.data() + 4, sizeof result);
        Check(result == 1, procedure == 1 ? "mtapman: a port opens" : "mtapman: a port closes");
    }
}

// PES 5 stops and unloads its USB and network modules as it leaves their pages,
// and asks again until the answer is not an error: the screen stayed black.
void LoadfileStopsAndUnloadsAModule() {
    std::vector<u8> path(0x200, 0), name(0x200, 0);
    std::strcpy(reinterpret_cast<char*>(&path[8]), "cdrom0:\\IOP\\USBPSPCM.IRX;1");
    std::strcpy(reinterpret_cast<char*>(&name[8]), "USBPSPCM");
    const auto ask = [](u32 procedure, const std::vector<u8>& data) {
        s32 result = 0;
        std::memcpy(&result, ps2host::LoadFile(procedure, data).data(), 4);
        return result;
    };
    const s32 id = ask(0, path);
    std::vector<u8> which(0x200, 0);
    std::memcpy(&which[0], &id, 4);
    Check(id > 0 && ask(9, name) == id && ask(7, which) == id && ask(9, name) == id, "loadfile: a module stops");
    Check(ask(8, which) == id && ask(9, name) < 0, "loadfile: a module is unloaded");
    Check(ask(7, which) < 0, "loadfile: a module that is not there does not stop");
}

// SetGsCrt says PAL or NTSC: the fields, the blanks and the lines go by it.
void TheVideoModeSetsTheFieldRate() {
    const auto ask = [](u32 mode) {
        lifted::Context context{};
        context.r[3] = 0x02;                         // SetGsCrt
        context.r[4] = context.r[6] = 1;             // interlaced, a field at a time
        context.r[5] = mode;
        ps2host::KernelSyscall(context);
    };
    ask(3);
    Check(ps2host::FieldNs() == 20'000'000 && ps2host::BlankPeriodNs() == 20'000'000 &&
              ps2host::LinesPerSecond() == 312.5 * 50, "video: PAL has 50 fields of 312.5 lines a second");
    ask(2);
    Check(ps2host::FieldNs() == 16'683'333 && ps2host::BlankPeriodNs() == 16'683'333 &&
              ps2host::LinesPerSecond() == 15734.25, "video: NTSC has 59.94 fields a second");
}

// Two players on one PC (SeatSecondController): who has the second pad.
void TheSecondControllerIsPlayer2s() {
    using ps2host::Player2Device;
    const ps2host::HostDevice keyboard, a{7, "A"}, b{8, "B"}, back{9, "A, plugged in again"};
    const ps2host::HostDevice one{ps2host::kScriptedDevice + 1, ""}, two{ps2host::kScriptedDevice + 2, ""};
    Check(Player2Device({keyboard}, 0) == 0 && Player2Device({keyboard, a}, 8) == 0,
          "players: with one controller everything is player 1's");
    Check(Player2Device({keyboard, a, b}, 0) == 8, "players: the second controller is player 2's");
    Check(Player2Device({keyboard, b, back}, 8) == 8, "players: the first unplugged and back swaps no one");
    Check(Player2Device({keyboard, a, back}, 8) == 9, "players: another second controller takes the seat");
    Check(Player2Device({keyboard, a, b, two}, 8) == two.id && Player2Device({keyboard, one}, 0) == 0,
          "players: a scripted run's pad2 is player 2's");
}

void McservReportsActualIo() {
    namespace fs = std::filesystem;
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path card = fs::temp_directory_path() / ("ps2host_mcserv_" + std::to_string(unique));
    std::error_code error;
    if (!fs::create_directory(card, error)) {
        Check(false, "mcserv: isolated test directory created");
        return;
    }
    ps2host::mc2::SetCardDirectory(card.u8string());
    auto req = [] { return std::vector<u8>(0x414, 0); };
    auto word = [](std::vector<u8>& data, size_t at, u32 v) { std::memcpy(data.data() + at, &v, 4); };
    auto name = [](std::vector<u8>& data, const char* text) { std::memcpy(data.data() + 0x14, text, std::strlen(text) + 1); };
    auto call = [](u32 op, const std::vector<u8>& data) {
        const auto answer = ps2host::Logged(op, data);
        s32 result = 0;
        std::memcpy(&result, answer.data(), sizeof result);
        return result;
    };
    auto open = [&](const char* path, u32 mode) {
        auto data = req(); word(data, 8, mode); name(data, path); return call(2, data);
    };
    constexpr u32 buffer = 0x00100200;
    auto space = req(); name(space, "/");
    Check(call(0x12, space) == 0, "mcserv: a fresh root has no free entry slot");
    s32 fd = open("SAVE", 0x203);
    Check(fd >= 0, "mcserv: creates save");
    Check(call(0x12, space) == 1, "mcserv: a third root entry leaves one slot in its cluster");
    auto missing = req(); name(missing, "/NONE");
    Check(call(0x12, missing) == -4, "mcserv: no entry space for a missing directory");
    auto write = req(); word(write, 0, u32(fd)); word(write, 0xC, 3); word(write, 0x18, buffer);
    generated::Write8(buffer, 'A'); generated::Write8(buffer + 1, 'B'); generated::Write8(buffer + 2, 'C');
    Check(call(6, write) == 3, "mcserv: writes save");
    auto close = req(); word(close, 0, u32(fd)); Check(call(3, close) == 0, "mcserv: closes save");
    fd = open("SAVE", 1);
    word(write, 0, u32(fd)); Check(call(6, write) < 0, "mcserv: read-only handle rejects write");
    auto read = req(); word(read, 0, u32(fd)); word(read, 0xC, 3); word(read, 0x18, buffer);
    Check(call(5, read) == 3 && generated::ReadU8(buffer) == 'A' && generated::ReadU8(buffer + 2) == 'C',
          "mcserv: save reads back");
    word(close, 0, u32(fd)); call(3, close);
    std::vector<s32> handles;
    for (int i = 0; i < 32; ++i) handles.push_back(open("SAVE", 1));
    Check(std::all_of(handles.begin(), handles.end(), [](s32 value) { return value >= 0; }),
          "mcserv: all descriptors available");
    Check(open("SAVE", 0x602) == -7 && fs::file_size(card / "SAVE", error) == 3,
          "mcserv: full descriptor table does not truncate save");
    for (s32 h : handles) { word(close, 0, u32(h)); call(3, close); }
    Check(open("SAVE/child", 0x202) < 0, "mcserv: failed creation returns error");
    auto second = req(); word(second, 0, 1); word(second, 8, 0x203); name(second, "SAVE");
    Check(call(2, second) == -10, "mcserv: no card in slot 2 unless one is given");
    ps2host::mc2::SetCardDirectory((card / "2").u8string(), 1);
    fd = call(2, second); word(write, 0, u32(fd)); word(write, 0xC, 1);
    Check(fd >= 0 && call(6, write) == 1 && fs::file_size(card / "2" / "SAVE", error) == 1 &&
              fs::file_size(card / "SAVE", error) == 3,
          "mcserv: slot 2's card keeps its own files");
    word(close, 0, u32(fd)); call(3, close);
    auto list = req(); word(list, 0xC, 8); word(list, 0x10, buffer + 0x100); name(list, "/*");
    Check(call(0x0D, list) == 1 && call(0x12, space) == 1, "mcserv: slot 2's folder in slot 1's is nothing on that card");
    auto info = req(); word(info, 0x1C, buffer);
    Check(call(1, info) == -1 && generated::ReadU32(buffer + 4) == 7999, "mcserv: a new card, and what its files leave free");
    fs::resize_file(card / "SAVE", 9u << 20, error);
    Check(call(1, info) == 0 && generated::ReadU32(buffer + 4) == 2000, "mcserv: past a card's 8 MB there is still room");
    ps2host::mc2::SetCardDirectory("", 1);
    fs::remove(card / "2" / "SAVE", error);
    fs::remove(card / "2", error);
    ps2host::mc2::SetCardDirectory((card / "SAVE").u8string());
    Check(call(1, req()) < 0, "mcserv: invalid card directory is not reported ready");
    ps2host::mc2::SetCardDirectory("");
    fs::remove(card / "SAVE", error);
    fs::remove(card, error);
}

// Random microprograms (vu_corpus.cpp, from engine/tools/vurecomp.py
// --corpus), compiled ahead of time, run as the interpreter runs them: from
// random registers and memory, every register, flag, pipeline, cycle and
// byte of data memory the same at the end - and the pairs counted.
/* A program of the test corpus in a VU's instruction memory (NOPs around
   it), and random registers, flags and data memory from `seed`, which goes
   on: two VUs given the same seed start the same. */
void PrepareVuRun(ps2host::Vu& vu, const ps2host::VuCompiled& program, u32& seed) {
    auto next = [&] { return seed = seed * 1664525u + 1013904223u; };
    auto number = [&]() -> u32 {
        const u32 r = next();
        switch (r % 6) {
            case 0: return 0;
            case 1: return 0x3F800000u ^ (r & 0x80000000u);                    // +-1
            case 2: return (r & 0x807FFFFFu) | 0x3F000000u;                     // about one
            case 3: return (r & 0x807FFFFFu) | 0x43000000u;                     // about 128-256
            default: return next();
        }
    };
    for (std::size_t at = 0; at < vu.micro.size(); at += 8) {
        const u32 nop[2] = {0x8000033Cu, 0x000002FFu};
        std::memcpy(vu.micro.data() + at, nop, 8);
    }
    const u32* code = program.code;
    const u32 runs_in = *code++;
    for (u32 r = 0; r < runs_in; ++r) {
        std::memcpy(vu.micro.data() + code[0], code + 2, 4 * code[1]);
        code += 2 + code[1];
    }
    for (int r = 1; r < 32; ++r)
        for (u32& lane : vu.regs.vf[r]) lane = number();
    for (u32& lane : vu.regs.vacc) lane = number();
    for (int r = 1; r < 16; ++r) vu.regs.vc[r] = next() % ((next() & 1) ? 16 : 0x10000);
    vu.regs.vc[20] = 0x3F800000u | (next() & 0x7FFFFF);
    vu.regs.vc[21] = number();
    vu.regs.vc[22] = number();
    for (std::size_t b = 0; b < vu.data.size(); b += 4) {
        const u32 value = number();
        std::memcpy(vu.data.data() + b, &value, 4);
    }
    vu.mac = next() & 0xFFFF;
    vu.status = next() & 0xFFF;
    vu.clip = next() & 0xFFFFFF;
    vu.p = number();
}

void VuCompiledIsTheInterpreter() {
    std::size_t count = 0;
    const ps2host::VuCompiled* programs = VuGeneratedPrograms(&count);
    u32 seed = 77;
    u32 wrong = 0, runs = 0, entered = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const ps2host::VuCompiled& program = programs[i];
        if (!program.block_count) continue;
        for (int trial = 0; trial < 6; ++trial) {
            auto interpreted = std::make_unique<ps2host::Vu>(program.unit);
            auto ahead = std::make_unique<ps2host::Vu>(program.unit);
            const u32 start = seed;
            for (ps2host::Vu* vu : {interpreted.get(), ahead.get()}) {
                seed = start;
                PrepareVuRun(*vu, program, seed);
            }
            interpreted->use_compiled = false;
            const u64 limit = 3000;
            const u64 a = interpreted->Run(program.entry, limit), b = ahead->Run(program.entry, limit);
            ++runs;
            if (ahead->compiled_pairs()) ++entered;
            if (a != b || !interpreted->SameState(*ahead)) {
                ++wrong;
                std::fprintf(stderr, "[compiled] program %zu entry %X trial %d: pairs %llu %llu (PS2HOST_VU_SAY_DIFF: what)\n",
                             i, program.entry, trial, (unsigned long long)a, (unsigned long long)b);
            }
        }
    }
    char what[128];
    std::snprintf(what, sizeof what, "VU programs compiled ahead run as interpreted (%u of %u runs differ)", wrong, runs);
    Check(wrong == 0 && runs > 0, what);
    // (A jump to a register's address mostly leaves for the NOPs around: the
    // interpreter goes on there.)
    std::snprintf(what, sizeof what, "VU compiled programs taken where they are (%u of %u runs)", entered, runs);
    Check(entered == runs, what);
}

// --vu-fast: the corpus's VU1 programs that never read MAC or STATUS
// (vurecomp's fast_eligible) run their flag-free blocks, and end as the
// exact blocks do in everything else - registers, memory, CLIP, Q and P,
// every pipeline and cycle - and in the pairs counted.
void VuFastIsTheExactButFlags() {
    std::size_t count = 0;
    const ps2host::VuCompiled* programs = VuGeneratedPrograms(&count);
    u32 seed = 991;
    u32 wrong = 0, runs = 0, flags_differ = 0, ended = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const ps2host::VuCompiled& program = programs[i];
        if (!program.block_count || !program.fast_blocks) continue;
        for (int trial = 0; trial < 20; ++trial) {
            auto exact = std::make_unique<ps2host::Vu>(program.unit);
            auto fast = std::make_unique<ps2host::Vu>(program.unit);
            const u32 start = seed;
            for (ps2host::Vu* vu : {exact.get(), fast.get()}) {
                seed = start;
                PrepareVuRun(*vu, program, seed);
            }
            fast->fast = true;
            const u64 limit = 3000;
            const u64 a = exact->Run(program.entry, limit), b = fast->Run(program.entry, limit);
            ++runs;
            if (a != b || !exact->SameState(*fast, false) || !fast->compiled_pairs()) {
                ++wrong;
                std::fprintf(stderr, "[fast] program %zu entry %X trial %d: pairs %llu %llu, compiled %llu\n", i,
                             program.entry, trial, (unsigned long long)a, (unsigned long long)b,
                             (unsigned long long)fast->compiled_pairs());
                for (int r = 0; r < 32; ++r)
                    for (int l = 0; l < 4; ++l)
                        if (exact->regs.vf[r][l] != fast->regs.vf[r][l]) std::fprintf(stderr, "  vf%d.%d\n", r, l);
                for (int r = 0; r < 32; ++r)
                    if (exact->regs.vc[r] != fast->regs.vc[r])
                        std::fprintf(stderr, "  vc%d %X %X\n", r, exact->regs.vc[r], fast->regs.vc[r]);
                if (exact->clip != fast->clip) std::fprintf(stderr, "  clip\n");
                if (std::memcmp(exact->data.data(), fast->data.data(), exact->data.size())) std::fprintf(stderr, "  data\n");
            }
            // A run stopped by the limit ends in the interpreter (the last
            // block does not fit), with the flags exact: only the others tell.
            if (b < limit) {
                ++ended;
                if (!exact->SameState(*fast)) ++flags_differ;
            }
        }
    }
    char what[160];
    std::snprintf(what, sizeof what, "VU fast blocks run as the exact ones but for MAC and STATUS (%u of %u runs differ)",
                  wrong, runs);
    Check(wrong == 0 && runs >= 100, what);
    // The fast blocks do leave the flags alone (else they were not taken).
    std::snprintf(what, sizeof what, "VU fast blocks taken: the flags differ in %u of the %u runs that end themselves",
                  flags_differ, ended);
    Check(ended >= 50 && flags_differ > ended / 2, what);
}

void VuTimingIsVisible() {
    ps2host::Vu vu(0);
    auto f = [](float x) { std::uint32_t u; std::memcpy(&u, &x, 4); return u; };
    const std::uint32_t kNopU = 0x000002FF, kNopL = 0x8000033C, kI = 0x80000000, kEnd = 0x40000000;
    const std::uint32_t program[] = {
        0x100200FF, 0x0100006C,         // iaddiu vi2, vi0, 0xFF    sub.x vf1, vf0, vf0 (zero: MAC Zx)
        0x34011000, kNopU,              // fmand vi1, vi2: the flags from before
        0x81E003BC, kNopU,              // div Q, vf0w, vf0w
        kNopL, 0x002000DC,              // mulq.w vf3, vf0, Q: the Q from before
        0x34031000, kNopU,              // fmand vi3, vi2: four cycles on, the sub's
        0x800003BF, kNopU,              // waitq
        kNopL, 0x0020011C,              // mulq.w vf4, vf0, Q
        f(3), kI | kNopU,               // loi 3
        f(5), kI | 0x0020015E,          // loi 5                    muli.w vf5, vf0, I
        kNopL, kEnd | 0x0020019E,       //                          muli.w vf6, vf0, I [E]
        kNopL, kNopU};
    std::memcpy(vu.micro.data(), program, sizeof program);
    vu.Run(0);
    Check(vu.regs.vc[1] == 0 && vu.regs.vc[3] == 8, "VU: FMAND sees the MAC flags four cycles late");
    Check(vu.regs.vf[3][3] == 0 && vu.regs.vf[4][3] == f(1), "VU: Q arrives after DIV's latency; WAITQ waits");
    Check(vu.regs.vf[5][3] == f(3) && vu.regs.vf[6][3] == f(5), "VU: an upper beside LOI reads the old I");
}

// An upper operation into VF0 writes nowhere, but its flags are its result's:
// Burnout 3 tests a box against planes with `msubz.xyzw vf00, ...` and FMAND,
// and with VF0's 0, 0, 0, 1 read back instead culled and clipped nothing.
void VuFlagsOfAResultIntoVf0() {
    ps2host::Vu vu(0);
    auto f = [](float x) { std::uint32_t u; std::memcpy(&u, &x, 4); return u; };
    const std::uint32_t kNopU = 0x000002FF, kNopL = 0x8000033C, kEnd = 0x40000000;
    const std::uint32_t program[] = {
        0x100200FF, 0x01E1002C,         // iaddiu vi2, vi0, 0xFF    sub.xyzw vf0, vf0, vf1
        kNopL, kNopU,
        kNopL, kNopU,
        kNopL, kNopU,
        0x34011000, kNopU,              // fmand vi1, vi2: the sub's flags
        kNopL, kEnd | kNopU,
        kNopL, kNopU};
    std::memcpy(vu.micro.data(), program, sizeof program);
    const std::uint32_t vf1[4] = {f(1), f(-2), f(0), f(3)};
    std::memcpy(vu.regs.vf[1], vf1, sizeof vf1);
    vu.Run(0);
    // 0 - (1, -2, 0, 3): x and w negative (MAC 0x80, 0x10), z zero (0x02).
    Check(vu.regs.vc[1] == 0x92, "VU: an upper into VF0 sets the flags of its result");
    Check(vu.regs.vf[0][0] == 0 && vu.regs.vf[0][2] == 0 && vu.regs.vf[0][3] == f(1), "VU: VF0 stays 0, 0, 0, 1");
}

// The IPU: FDEC and VDEC on known bits, and BDEC on two intra macroblocks of
// flat blocks (DC only), the second split over the input FIFO's quadwords
// so that it runs out of data after its first block's DC - retried, the
// DC predictor must not have moved (a retry once added the luma DC again
// each time, and a movie's slice went white from there).
void IpuDecodesAndRetriesCleanly() {
    ps2host::InstallIpu();
    ps2host::Memory& m = ps2host::GuestMemory();
    auto command = [&](u32 word) { m.Write(0x10002000u, word, 4); };
    auto busy = [&] { return (m.Read(0x10002000u, 8) >> 63) & 1; };
    std::vector<u8> bytes;
    auto pack = [&](const std::string& bits) {      // MSB first, as the stream is read
        bytes.assign((bits.size() + 7) / 8, 0);
        for (std::size_t i = 0; i < bits.size(); ++i)
            if (bits[i] == '1') bytes[i / 8] |= u8(0x80 >> (i % 8));
        bytes.resize((bytes.size() + 15) / 16 * 16, 0);
    };
    auto push = [&](std::size_t quadword) {
        for (u32 w = 0; w < 4; ++w) {
            u32 word = 0;
            std::memcpy(&word, &bytes[quadword * 16 + w * 4], 4);
            m.Write(0x10007010u + 4 * w, word, 4);
        }
    };
    auto first_luma = [&] {                         // the macroblock's Y[0][0], the rest drained
        const u64 q = m.Read(0x10007000u, 8);
        m.Read(0x10007008u, 8);
        for (int i = 1; i < 48; ++i) { m.Read(0x10007000u, 8); m.Read(0x10007008u, 8); }
        return s16(q & 0xFFFF);
    };
    m.Write(0x10002010u, 1u << 30, 4);              // reset; MPEG-2, IDP 0, zig-zag, B.14
    // FDEC and VDEC: 0x000001B3, then a 1-bit address increment of 1. At bit
    // 96 an increment of 4, and the quadword's last 28 bits.
    pack("00000000000000000000000110110011" "1" + std::string(63, '0') + "0011" "1111000011001100101010101111");
    command(0x00000000u);                           // BCLR, BP 0
    push(0);
    command(0x40000000u);                           // FDEC
    Check(!busy() && u32(m.Read(0x10002000u, 4)) == 0x000001B3u, "IPU: FDEC reads 32 bits");
    command(0x40000000u | 32);                      // FDEC past them
    command(0x30000000u);                           // VDEC, address increment
    Check(u32(m.Read(0x10002000u, 4)) == 0x00010001u, "IPU: VDEC gives the increment and its length");
    command(0x40000000u | 63);                      // FDEC past 63 zeros
    command(0x30000000u);                           // VDEC, address increment
    Check(!busy() && m.Read(0x10002030u, 8) == 0x80000000F0CCAAF0ull,
          "IPU: IPU_TOP short of 32 bits has those there are, and BUSY");
    // Two macroblocks: luma blocks "100" (DC size 0) "10" (end of block),
    // chroma "00" "10"; the second's first luma DC "00" "1" (+1).
    const std::string flat = std::string("10010") + "10010" + "10010" + "10010" + "0010" + "0010";
    const std::string plus = std::string("00110") + "10010" + "10010" + "10010" + "0010" + "0010";
    // The first at bit 210, the second at 238: its first DC in the second
    // quadword, the end-of-block code after it running into the third.
    // Then the slice's stuffing to the byte and a start code (SCD).
    pack(std::string(210, '0') + flat + plus + "000000" + "00000000" "00000000" "00000001" "10110011");
    command(0x0000007Fu);                           // BCLR, BP 127
    push(0);
    push(1);
    command(0x40000000u | 63);                      // FDEC past 63 more: bit 190
    command(0x2C000000u | 20);                      // BDEC past 20: intra, DC reset, QSC 0
    Check(!busy() && first_luma() == 128, "IPU: BDEC of a flat intra block");
    command(0x28000000u);                           // BDEC: intra
    for (int i = 0; i < 5; ++i) busy();             // tried, and tried again, short of data
    Check(busy(), "IPU: BDEC waits for data");
    push(2);
    Check(!busy() && first_luma() == 129, "IPU: a retried BDEC keeps its DC predictor");
    Check(((m.Read(0x10002010u, 4) >> 15) & 1) && u32(m.Read(0x10002030u, 4)) == 0x000001B3u,
          "IPU: BDEC goes over a slice's stuffing to the start code (SCD)");
}

// MAX and MINI hand back an operand as it is: Burnout 3's car microcode
// builds its GIF tag's REGS (0x412, a denormal as a float) with LOI and MAXI;
// cleaned to 0, every vertex went to PRIM and no car was drawn.
// The MMI lane operations and PEXTL* in SSE2 (lifted_support.cpp) give
// what the lane-by-lane model gives, over random values and lanes at their
// limits (0, 1, the signed extremes, all ones).
void MmiLanesAreScalar() {
    u64 seed = 0x9E3779B97F4A7C15ull;
    auto next = [&] {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    };
    static const u64 kEdges[] = {0, 1, 0x7F7F7F7F7F7F7F7Full, 0x8080808080808080ull, 0x7FFF7FFF7FFF7FFFull,
                                 0x8000800080008000ull, 0x7FFFFFFF7FFFFFFFull, 0x8000000080000000ull, ~0ull,
                                 0xFF00FF00FF00FF00ull};
    auto value = [&]() -> u64 {
        const u64 r = next();
        if (r % 3 == 0) return kEdges[(r >> 8) % (sizeof kEdges / sizeof kEdges[0])];
        if (r % 3 == 1) return next() & next();     // more zero lanes
        return next();
    };
    u32 wrong = 0, checked = 0;
    for (int op = lifted::kPmaxw; op <= lifted::kPminh; ++op)
        for (int trial = 0; trial < 4000; ++trial) {
            const u64 alo = value(), ahi = value(), blo = trial & 1 ? alo : value(), bhi = value();
            u64 lo1, hi1, lo2, hi2;
            lifted::Lanes(op, lo1, hi1, alo, ahi, blo, bhi);
            lifted::LanesScalar(op, lo2, hi2, alo, ahi, blo, bhi);
            ++checked;
            if (lo1 != lo2 || hi1 != hi2) ++wrong;
        }
    for (u32 width : {8u, 16u, 32u})
        for (int trial = 0; trial < 4000; ++trial) {
            const u64 a = value(), b = value();
            u64 lo1, hi1, lo2, hi2;
            lifted::Interleave(lo1, hi1, a, b, width);
            lifted::InterleaveScalar(lo2, hi2, a, b, width);
            ++checked;
            if (lo1 != lo2 || hi1 != hi2) ++wrong;
        }
    for (u32 width : {16u, 32u, 64u})
        for (u32 kind = 0; kind < 3; ++kind)
            for (int trial = 0; trial < 2000; ++trial) {
                const u64 blo = value(), bhi = value();
                const u32 amount = u32(value());
                u64 lo1, hi1, lo2, hi2;
                lifted::ShiftLanes(lo1, hi1, blo, bhi, width, kind, amount);
                lifted::ShiftLanesScalar(lo2, hi2, blo, bhi, width, kind, amount);
                ++checked;
                if (lo1 != lo2 || hi1 != hi2) ++wrong;
            }
    char what[128];
    std::snprintf(what, sizeof what, "MMI lanes in SSE2 are the model's (%u of %u differ)", wrong, checked);
    Check(wrong == 0, what);
}

void VuMaxKeepsADenormal() {
    ps2host::Vu vu(0);
    const std::uint32_t kNopU = 0x000002FF, kNopL = 0x8000033C, kI = 0x80000000, kEnd = 0x40000000;
    const std::uint32_t program[] = {
        0x00000412, kI | kNopU,         // loi 0x412
        kNopL, 0x0040005D,              //                          maxi.z vf1, vf0, I
        0x00000412, kI | kNopU,         // loi 0x412
        kNopL, 0x0040009F,              //                          minii.z vf2, vf0, I
        kNopL, kEnd | kNopU,
        kNopL, kNopU};
    std::memcpy(vu.micro.data(), program, sizeof program);
    vu.Run(0);
    Check(vu.regs.vf[1][2] == 0x412 && vu.regs.vf[2][2] == 0, "VU: MAXI and MINII compare and keep the bits");
}

// The IOP interpreter against emu.py, the verified R5900 interpreter: one MIPS I
// instruction per vector (engine/tools/iop_vectors.py).
struct CpuVector {
    const char* name;
    u32 word;
    u32 regs[32];
    u8 data[64];
    u32 out[32];
    u32 hi, lo;
    u8 data_out[64];
};

const CpuVector kCpuVectors[] = {
#include "iop_cpu_vectors.inc"
};

void IopInstructionsMatchTheR5900() {
    using namespace ps2host::iop;
    Vm& vm = TheVm();
    int failures = 0;
    for (const CpuVector& v : kCpuVectors) {
        vm.Write(0x00100000u, v.word, 4);
        for (u32 i = 0; i < 64; ++i) vm.Write(0x00100100u + i, v.data[i], 1);
        Context c;
        for (u32 i = 1; i < 32; ++i) c.r[i] = v.regs[i];
        c.hi = v.regs[0];
        c.lo = v.regs[0] ^ 0x5A5A5A5Au;
        c.pc = 0x00100000u;
        c.npc = 0x00100004u;
        vm.Step(c, 1);
        bool ok = c.hi == v.hi && c.lo == v.lo;
        for (u32 i = 1; i < 32; ++i) ok = ok && c.r[i] == v.out[i];
        for (u32 i = 0; i < 64; ++i) ok = ok && vm.Read(0x00100100u + i, 1) == v.data_out[i];
        if (!ok && failures++ < 5) {
            char what[96];
            std::snprintf(what, sizeof what, "IOP %s (0x%08X) matches the R5900", v.name, unsigned(v.word));
            Check(false, what);
        }
    }
    Check(failures == 0, "every IOP instruction vector matches");
}

}  // namespace

// A core's sound-data input (a block transfer's PCM): heard at its BVOL in the
// dry mix MMIX lets it into; silent at BVOL 0, and once stopped.
void SpuPlaysItsSoundDataInput() {
    using ps2host::iop::Spu2;
    std::vector<Spu2::u8> pcm(0x800);
    for (int block = 0; block < 2; ++block)
        for (int i = 0; i < 256; ++i) {
            const Spu2::s16 left = 8192, right = -8192;
            std::memcpy(&pcm[block * 0x400 + i * 2], &left, 2);
            std::memcpy(&pcm[block * 0x400 + 0x200 + i * 2], &right, 2);
        }
    auto play = [&](Spu2::u32 bvol, bool stop) {
        Spu2 spu;
        std::vector<Spu2::s16> heard;
        spu.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { heard.assign(frames, frames + 2 * count); });
        spu.SetParam(0x0801, 0x00C0);                   // MMIX, core 1: the input, dry
        spu.SetParam(0x0F01, bvol);                     // BVOLL
        spu.SetParam(0x1001, bvol);                     // BVOLR
        spu.SetInput(1, pcm.data(), Spu2::u32(pcm.size()));
        if (stop) spu.SetInput(1, nullptr, 0);
        spu.Advance(1000, [](Spu2::u32) {});
        spu.Advance(11000, [](Spu2::u32) {});           // 10 ms: 480 samples
        return heard;
    };
    const std::vector<Spu2::s16> loud = play(0x7FFF, false);
    Check(loud.size() >= 2 && loud[loud.size() - 2] > 1000 && loud.back() < -1000,
          "SPU2: the sound-data input, left and right");
    const std::vector<Spu2::s16> muted = play(0, false), stopped = play(0x7FFF, true);
    Check(!muted.empty() && muted[muted.size() - 2] == 0 && muted.back() == 0,
          "SPU2: the sound-data input at BVOL 0 is silent");
    Check(!stopped.empty() && stopped.back() == 0, "SPU2: a stopped input is silent");
}

// The cores' routing (PCSX2's mixer): core 0's output is core 1's external
// input, heard at core 1's AVOL (silent at 0); MMIX's external bits (0-3) do
// not let the sound-data input in - its own are 4-7.
void SpuRoutesCore0ThroughCore1() {
    using ps2host::iop::Spu2;
    auto play = [](Spu2::u32 avol) {
        Spu2 spu;
        Spu2::u8 loop[16] = {0x00, 0x07};
        for (int i = 2; i < 16; ++i) loop[i] = 0x11;
        spu.Write(0x5000, loop, 16);
        std::vector<Spu2::s16> heard;
        spu.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { heard.assign(frames, frames + 2 * count); });
        spu.SetAddr(0x2000, 0x5000);                // voice 0 of core 0
        spu.SetParam(0x0000, 0x3FFF);
        spu.SetParam(0x0100, 0x3FFF);
        spu.SetParam(0x0200, 0x1000);
        spu.SetParam(0x0300, 0x000F);
        spu.SetParam(0x0400, 0x1FC0);
        spu.SetParam(0x0D01, avol);                 // AVOLL, core 1
        spu.SetParam(0x0E01, avol);
        spu.SetSwitch(0x1800, 1);
        spu.SetSwitch(0x1A00, 1);
        spu.SetSwitch(0x1500, 1);
        spu.Advance(1000, [](Spu2::u32) {});
        spu.Advance(2000, [](Spu2::u32) {});
        return heard.size() == 96 ? int(heard[90]) : -1;
    };
    Check(play(0x7FFF) > 3500, "SPU2: core 0 heard through core 1");
    Check(play(0) == 0, "SPU2: core 0 silent at core 1's AVOL 0");
    std::vector<Spu2::u8> pcm(0x800, 0x40);
    Spu2 spu;
    std::vector<Spu2::s16> heard;
    spu.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { heard.assign(frames, frames + 2 * count); });
    spu.SetParam(0x0801, 0x000F);                   // MMIX, core 1: the external input only
    spu.SetInput(1, pcm.data(), Spu2::u32(pcm.size()));
    spu.Advance(1000, [](Spu2::u32) {});
    spu.Advance(2000, [](Spu2::u32) {});
    Check(!heard.empty() && heard.back() == 0, "SPU2: the external bits keep the sound-data input out");
}

// A voice's samples go through the hardware's Gaussian interpolation, whose
// four taps sum to 0x7F80, not 0x8000: a block of 4096s plays as ~4080 (4095
// through linear interpolation, as before).
void SpuInterpolatesAsTheHardware() {
    using ps2host::iop::Spu2;
    Spu2 spu;
    Spu2::u8 loop[16] = {0x00, 0x07};
    for (int i = 2; i < 16; ++i) loop[i] = 0x11;
    spu.Write(0x5000, loop, 16);
    std::vector<Spu2::s16> heard;
    spu.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { heard.assign(frames, frames + 2 * count); });
    spu.SetAddr(0x2000, 0x5000);
    spu.SetParam(0x0000, 0x3FFF);
    spu.SetParam(0x0100, 0x3FFF);
    spu.SetParam(0x0200, 0x1000);
    spu.SetParam(0x0300, 0x000F);
    spu.SetParam(0x0400, 0x1FC0);
    spu.SetSwitch(0x1800, 1);
    spu.SetSwitch(0x1A00, 1);
    spu.SetSwitch(0x1500, 1);
    spu.Advance(1000, [](Spu2::u32) {});
    spu.Advance(2000, [](Spu2::u32) {});
    Check(heard.size() == 96 && heard[90] >= 4070 && heard[90] <= 4088,
          "SPU2: a voice's samples through the Gaussian table");
}

// The reverb runs at 24 kHz, its input and output resampled by the hardware's
// half-band FIR: a 1.5 kHz tone through it, its 24 kHz image (22.5 kHz) below
// -40 dB of the tone. A step's output held for two samples left it at -20 dB.
void SpuReverbHasNoImage() {
    using ps2host::iop::Spu2;
    std::vector<Spu2::u8> pcm(0x1000);              // 1,024 samples: 32 periods of 1.5 kHz
    for (int block = 0; block < 4; ++block)
        for (int i = 0; i < 256; ++i) {
            const double t = double(block * 256 + i) / 48000.0;
            const Spu2::s16 s = Spu2::s16(8000.0 * std::sin(2.0 * 3.14159265358979 * 1500.0 * t));
            std::memcpy(&pcm[block * 0x400 + i * 2], &s, 2);
            std::memcpy(&pcm[block * 0x400 + 0x200 + i * 2], &s, 2);
        }
    Spu2 spu;
    std::vector<Spu2::s16> heard;
    spu.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { heard.insert(heard.end(), frames, frames + 2 * count); });
    spu.SetParam(0x0801, 0x0030);                   // MMIX, core 1: the input, wet only
    spu.SetParam(0x0F01, 0x7FFF);
    spu.SetParam(0x1001, 0x7FFF);
    Check(spu.SetEffectAttr(1, 0x101, 0x3FFF, 0x3FFF, 0, 0) == 0, "SPU2: the Room preset on core 1");
    spu.SetCoreAttr(0x3, 1);                        // SD_CORE_EFFECT_ENABLE, core 1
    spu.SetInput(1, pcm.data(), Spu2::u32(pcm.size()));
    spu.Advance(1000, [](Spu2::u32) {});
    spu.Advance(1000 + 300000, [](Spu2::u32) {});   // 300 ms
    auto bin = [&](double hz) {
        double re = 0, im = 0;
        const std::size_t from = heard.size() / 2 - 9600;
        for (std::size_t k = 0; k < 9600; ++k) {
            const double w = 2.0 * 3.14159265358979 * hz * double(k) / 48000.0;
            re += heard[2 * (from + k)] * std::cos(w);
            im += heard[2 * (from + k)] * std::sin(w);
        }
        return std::sqrt(re * re + im * im);
    };
    const double tone = bin(1500), image = bin(22500);
    Check(tone > 1e5, "SPU2: the reverb passes the tone");
    Check(image < tone * 0.01, "SPU2: the reverb's output has no 24 kHz image");
}

// The input's half-buffer interrupt comes from where the SPU2 plays: each half
// begun stops the Advance there (the IOP refills the half before it is read
// again), InputHalf says which half plays, and PlayedUs where it stopped.
void SpuInputInterruptsAtEachHalf() {
    using ps2host::iop::Spu2;
    std::vector<Spu2::u8> pcm(0x1000);              // two halves of 512 samples
    Spu2 spu;
    Spu2::u32 played = 0;
    spu.SetOutput([&](const Spu2::s16*, Spu2::u32 count) { played += count; });
    spu.SetInput(1, pcm.data(), Spu2::u32(pcm.size()));
    std::vector<Spu2::u32> halves;
    auto half = [&](Spu2::u32 core) { halves.push_back(spu.InputHalf(core)); };
    spu.Advance(1000, [](Spu2::u32) {}, half);
    spu.Advance(1000 + 30000, [](Spu2::u32) {}, half);  // 30 ms: 1,440 samples due
    Check(played == 512 && halves.size() == 1 && halves[0] == 1, "SPU2: the input stops at its second half");
    Check(spu.PlayedUs() < 1000 + 30000, "SPU2: an input's stop leaves the rest owed");
    spu.Advance(1000 + 30000, [](Spu2::u32) {}, half);
    spu.Advance(1000 + 30000, [](Spu2::u32) {}, half);
    Check(played == 1440 && halves.size() == 2 && halves[1] == 0, "SPU2: the rest played, a half at a time");
}

void SpuDecodesAdpcmAndPlaysAVoice() {
    using ps2host::iop::Spu2;
    // Shift 0, filter 0: a nibble is the sample's top four bits.
    Spu2::u8 block[16] = {0x00, 0x00, 0x81};
    Spu2::s32 out[28], older = 0, old = 0;
    Spu2::DecodeBlock(block, out, &older, &old);
    Check(out[0] == 4096 && out[1] == -32768 && out[2] == 0, "ADPCM: shift 0, filter 0");
    // Filter 1 predicts 60/64 of the previous sample.
    Spu2::u8 predicted[16] = {0x1C};
    older = 0;
    old = 64;
    Spu2::DecodeBlock(predicted, out, &older, &old);
    Check(out[0] == 60, "ADPCM: filter 1 predicts from the previous sample");

    // A voice looping one block of 4096s, at full volume once its attack is done.
    Spu2 spu;
    Spu2::u8 loop[16] = {0x00, 0x07};
    for (int i = 2; i < 16; ++i) loop[i] = 0x11;
    spu.Write(0x5000, loop, 16);
    std::vector<Spu2::s16> heard;
    spu.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { heard.assign(frames, frames + 2 * count); });
    spu.SetAddr(0x2000, 0x5000);                    // SSA, voice 0 of core 0
    spu.SetParam(0x0000, 0x3FFF);                   // VOLL
    spu.SetParam(0x0100, 0x3FFF);                   // VOLR
    spu.SetParam(0x0200, 0x1000);                   // pitch: 48 kHz
    spu.SetParam(0x0300, 0x000F);                   // ADSR1: fastest attack, full sustain
    spu.SetParam(0x0400, 0x1FC0);                   // ADSR2: sustain holds
    spu.SetSwitch(0x1800, 1);                       // VMIXL
    spu.SetSwitch(0x1A00, 1);                       // VMIXR
    spu.SetSwitch(0x1500, 1);                       // KON
    auto none = [](Spu2::u32) {};
    spu.Advance(1000, none);
    spu.Advance(2000, none);                        // 48 samples
    Check(heard.size() == 96, "SPU2: a millisecond is 48 stereo frames");
    Check(heard.size() == 96 && heard[90] > 3500 && heard[90] < 4200 && heard[91] == heard[90],
          "SPU2: a voice sounds at its volume");
    Check(spu.GetSwitch(0x1700) & 1, "SPU2: ENDX after the loop's end");
    Check(spu.GetParam(0x0500) == 0x7FFF, "SPU2: ENVX after the attack");
    // A sweep: VOLL 0xA020 (linear, decreasing, rate 0x20 - a step of 64 a
    // sample) fades the voice from where it was to nothing in about 512
    // samples; VOLR stays. Burnout 3 quiets the voices it leaves running so:
    // played at full volume instead, a race's twenty of them clipped.
    spu.SetParam(0x0000, 0xA020);
    spu.Advance(3000, none);                        // 48 samples on
    const int fading = heard[90];
    spu.Advance(15000, none);                       // 576 more
    Check(fading > 2500 && fading < heard[91], "SPU2: a decreasing sweep lowers the volume from where it was");
    Check(heard[2 * 575] == 0 && heard[2 * 575 + 1] > 3500, "SPU2: the sweep reaches silence, the other side plays on");
    Check(spu.GetParam(0x0600) == 0, "SPU2: VOLXL, the current volume, is the sweep's");

    // Wet-only voices need their capture buffers even with reverb disabled.
    // Burnout 3 DMA-reads this mix to process the player's engine sound.
    Spu2 captured;
    captured.Write(0x5000, loop, 16);
    std::vector<Spu2::s16> capture_output;
    captured.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { capture_output.assign(frames, frames + 2 * count); });
    captured.SetAddr(0x2000, 0x5000);
    captured.SetParam(0x0000, 0x3FFF);
    captured.SetParam(0x0100, 0x3FFF);
    captured.SetParam(0x0200, 0x1000);
    captured.SetParam(0x0300, 0x000F);
    captured.SetParam(0x0400, 0x1FC0);
    captured.SetSwitch(0x1900, 1);
    captured.SetSwitch(0x1B00, 1);
    captured.SetSwitch(0x1500, 1);
    captured.SetAddr(0x1F00, 0x2820);
    captured.SetAddr(0x1F01, 0x2820);
    captured.SetCoreAttr(0x04, 1);
    captured.SetCoreAttr(0x05, 1);
    unsigned capture_irqs = 0;
    auto capture_irq = [&](Spu2::u32 core) { capture_irqs |= 1u << core; };
    captured.Advance(1000, capture_irq);
    captured.Advance(2000, capture_irq);
    // The interrupt (IRQA 0x2820: the ring's 16th sample) ends the batch
    // there, for the IOP to answer it; the rest plays on the next Advance.
    Check(capture_output.size() == 2 * 17, "SPU2: a batch stops at the sample its interrupt came on");
    captured.Advance(2000, capture_irq);
    auto capture_sample = [&](unsigned address) {
        Spu2::u8 bytes[2]; captured.Read(address, bytes, 2);
        return int(Spu2::s16(unsigned(bytes[0]) | unsigned(bytes[1]) << 8));
    };
    Check(capture_sample(0x2800 + 94) > 3500 && capture_sample(0x2C00 + 94) > 3500,
          "SPU2: wet capture is written at 48 kHz without audible reverb");
    Check(capture_sample(0x2000 + 94) == 0 && capture_sample(0x2400 + 94) == 0 &&
          capture_output.back() == 0, "SPU2: a wet-only voice does not leak into the dry output");
    Check(capture_irqs == 3, "SPU2: both cores see a capture-buffer write at their IRQA");
    captured.Advance(12000, none);                  // Fill the complete ring before fading.
    captured.SetParam(0x0000, 0);
    captured.SetParam(0x0100, 0);
    captured.Advance(14000, none);                  // 624 samples total: wrapped at 512
    Check(capture_sample(0x2800 + 94) == 0 && capture_sample(0x2C00 + 94) == 0 &&
          capture_sample(0x2800 + 400) > 3500,
          "SPU2: 512-sample captures wrap and retain the unoverwritten part");
    // Voice 1 and 3 taps are before voice volume and mix routing.
    captured.SetAddr(0x2002, 0x5000);
    captured.SetParam(0x0202, 0x1000);
    captured.SetParam(0x0302, 0x000F);
    captured.SetParam(0x0402, 0x1FC0);
    captured.SetSwitch(0x1500, 2);
    captured.Advance(15000, none);
    Check(capture_sample(0x0800 + 300) > 3500,
          "SPU2: the raw voice-1 tap captures post-envelope audio at zero volume");

    // B3ROUTE returns planar, signed PCM to core 1's input RAM. BVOL is
    // signed 16-bit (unlike a voice volume's signed 15-bit fixed mode).
    Spu2 pcm;
    std::vector<Spu2::s16> pcm_output;
    pcm.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { pcm_output.assign(frames, frames + 2 * count); });
    std::vector<Spu2::u8> pcm_data(0x800);
    for (unsigned i = 0; i < 512; ++i) {
        pcm_data[i*2] = 0x10; pcm_data[i*2+1] = 0x27;     // left: +10000
        pcm_data[0x400+i*2] = 0xF0; pcm_data[0x401+i*2] = 0xD8; // right: -10000
    }
    pcm.Write(0x4800, pcm_data.data(), unsigned(pcm_data.size()));
    pcm.SetParam(0x0801, 0x0C0);                   // PCM directly to both speakers
    pcm.SetParam(0x0F81, 0x7FFF);
    pcm.SetParam(0x1081, 0x4000);
    pcm.Advance(1000, none); pcm.Advance(2000, none);
    Check(pcm_output[90] > 9900 && pcm_output[90] < 10000 &&
          pcm_output[91] >= -5000 && pcm_output[91] < -4900,
          "SPU2: planar PCM input plays at independent signed 16-bit volumes");
    Check(pcm.GetParam(0x0801) == 0x0C0 && pcm.GetParam(0x0F81) == 0x7FFF &&
          pcm.GetParam(0x1081) == 0x4000, "SPU2: input parameters read back");
    pcm.SetParam(0x0801, 0x040);                   // gate off only the left input
    pcm.Advance(3000, none);
    Check(pcm_output[90] == 0 && pcm_output[91] < -4900,
          "SPU2: MMIX gates PCM separately on each side");
    pcm.SetParam(0x0801, 0x0C0);
    pcm.SetParam(0x0F81, 0x8000);                  // negative unity, not a sweep
    pcm.SetParam(0x1081, 0);
    pcm.Advance(4000, none);
    Check(pcm_output[90] < -9900 && pcm_output[91] == 0,
          "SPU2: signed PCM volume can invert or silence the input");
    pcm.Advance(15000, none);                     // crosses the 512-sample ring
    Check(pcm_output[900] < -9900 && pcm_output[901] == 0,
          "SPU2: PCM input wraps at 512 samples");

    // Host engine gain changes only returned PCM, with a 5 ms ramp. The
    // guest's samples and volume registers remain untouched.
    pcm.SetParam(0x0F81, 0x7FFF);
    pcm.SetParam(0x1081, 0x7FFF);
    pcm.Advance(16000, none);
    const int unity_left = pcm_output[90], unity_right = pcm_output[91];
    pcm.SetInputVolume(1, 50);
    pcm.Advance(25000, none);
    Check(pcm_output[700] >= 4990 && pcm_output[700] <= 5000 &&
          pcm_output[701] >= -5000 && pcm_output[701] <= -4990,
          "SPU2: host PCM gain halves both channels after the ramp");
    pcm.SetInputVolume(1, 0);
    pcm.Advance(35000, none);
    Check(pcm_output[0] > 0 && pcm_output[700] == 0 && pcm_output[701] == 0,
          "SPU2: gain fades smoothly to silence");
    pcm.SetInputVolume(1, 200);
    pcm.Advance(45000, none);
    Check(pcm_output[700] >= 19980 && pcm_output[700] <= 20000,
          "SPU2: host PCM gain can boost to 200 percent");
    pcm.SetInputVolume(1, 100);
    pcm.Advance(55000, none);
    Check(pcm_output[700] == unity_left && pcm_output[701] == unity_right,
          "SPU2: 100 percent preserves the original PCM exactly");
    Spu2::u8 retained[2] = {};
    pcm.Read(0x4800, retained, 2);
    Check(retained[0] == 0x10 && retained[1] == 0x27 &&
          pcm.GetParam(0x0F81) == 0x7FFF,
          "SPU2: host gain preserves guest input RAM and BVOL");

    // Voices (traffic/effects/music) remain audible with player PCM muted.
    Spu2::u8 traffic[16] = {0x00, 0x07};
    for (int i = 2; i < 16; ++i) traffic[i] = 0x11;
    pcm.Write(0x5000, traffic, 16);
    pcm.SetAddr(0x2001, 0x5000);
    pcm.SetParam(0x0001, 0x3FFF);
    pcm.SetParam(0x0101, 0x3FFF);
    pcm.SetParam(0x0201, 0x1000);
    pcm.SetParam(0x0301, 0x000F);
    pcm.SetParam(0x0401, 0x1FC0);
    pcm.SetParam(0x0801, 0x0CC0);
    pcm.SetSwitch(0x1801, 1);
    pcm.SetSwitch(0x1A01, 1);
    pcm.SetSwitch(0x1501, 1);
    pcm.SetInputVolume(1, 0);
    pcm.Advance(70000, none);
    Check(pcm_output[1000] > 3500 && pcm_output[1001] > 3500,
          "SPU2: PCM mute does not mute the other ADPCM voices");

    // The reverb: one loud sample sent only to it (VMIXEL/VMIXER, not the dry
    // mix) comes out later, and keeps coming out after the voice has ended.
    Spu2 wet;
    Spu2::u8 burst[16] = {0x00, 0x01};              // loop end, no repeat: one block, then silence
    for (int i = 2; i < 16; ++i) burst[i] = 0x77;   // 28 loud samples (the envelope rises through them)
    wet.Write(0x5000, burst, 16);
    std::vector<Spu2::s16> tail;
    wet.SetOutput([&](const Spu2::s16* frames, Spu2::u32 count) { tail.assign(frames, frames + 2 * count); });
    wet.SetAddr(0x2000, 0x5000);
    wet.SetParam(0x0000, 0x3FFF);
    wet.SetParam(0x0100, 0x3FFF);
    wet.SetParam(0x0200, 0x1000);
    wet.SetParam(0x0300, 0x000F);
    wet.SetParam(0x0400, 0x1FC0);
    wet.SetSwitch(0x1900, 1);                       // VMIXEL
    wet.SetSwitch(0x1B00, 1);                       // VMIXER
    Check(wet.SetEffectAttr(0, 0x101, 0x3FFF, 0x3FFF, 0, 0) == 0, "SPU2: the Room preset, its work area cleared");
    wet.SetCoreAttr(0x2, 1);                        // SD_CORE_EFFECT_ENABLE
    wet.SetSwitch(0x1500, 1);
    wet.Advance(1000, none);
    wet.Advance(201000, none);                      // 200 ms
    int loud_late = 0;
    for (std::size_t i = 2 * 4800; i < tail.size(); ++i) loud_late += std::abs(int(tail[i])) > 8;
    Check(tail.size() == 2 * 9600 && tail[0] == 0, "SPU2: nothing dry");
    Check(loud_late > 100, "SPU2: the reverb's tail, long after the sound ended");
    Check(wet.SetEffectAttr(0, 10, 0, 0, 0, 0) == -1, "SPU2: no eleventh preset");
}

// Two overlays loaded at the same address: a call runs the function of the one
// whose code is in memory, and FlushCache makes a call look again.
int g_overlay_ran = 0;
void OverlayA(lifted::Context&) { g_overlay_ran = 1; }
void OverlayB(lifted::Context&) { g_overlay_ran = 2; }

void OverlaysRunWhatIsLoaded() {
    static const ps2host::FunctionEntry a[] = {{0x00500000u, OverlayA, "a", 16u}};
    static const ps2host::FunctionEntry b[] = {{0x00500000u, OverlayB, "b", 16u}};
    static const u32 a_checks[] = {0x11111111u, 0x22222222u, 0x33333333u, 0x44444444u};
    static const u32 b_checks[] = {0x55555555u, 0x66666666u, 0x77777777u, 0x88888888u};
    static const ps2host::OverlayEntry overlays[] = {
        {"a", 0x00500000u, 0x00500100u, a, 1, a_checks},
        {"b", 0x00500000u, 0x00500100u, b, 1, b_checks},
    };
    ps2host::RegisterOverlays(overlays, 2);
    ps2host::Memory& m = ps2host::GuestMemory();
    lifted::Context c{};
    for (int i = 0; i < 4; ++i) m.Write(0x00500000u + 4 * i, b_checks[i], 4);
    ps2host::CodeChanged();
    ps2host::Dispatch(c, 0x00500000u);
    Check(g_overlay_ran == 2, "overlays: the loaded one's function runs");
    for (int i = 0; i < 4; ++i) m.Write(0x00500000u + 4 * i, a_checks[i], 4);
    ps2host::CodeChanged();
    ps2host::Dispatch(c, 0x00500000u);
    Check(g_overlay_ran == 1, "overlays: another loaded over it, and flushed: its function runs");
    m.Write(0x00500000u, 0u, 4);
    ps2host::CodeChanged();
    bool refused = false;
    try {
        ps2host::Dispatch(c, 0x00500000u);
    } catch (const ps2host::Unimplemented&) {
        refused = true;
    }
    Check(refused, "overlays: code neither overlay's is not run as either");
    ps2host::RegisterOverlays(nullptr, 0);
}

// Two overlays whose functions at one address begin with the same 16 bytes:
// the rest of their bytes tell which one is loaded.
void OverlaysTellApartWhatBeginsAlike() {
    constexpr u32 at = 0x00500000u;
    static const ps2host::FunctionEntry a[] = {{at, OverlayA, "a", 24u}};
    static const ps2host::FunctionEntry b[] = {{at, OverlayB, "b", 24u}};
    static const u32 head[] = {0x27BDFFF0u, 0xFFBF0000u, 0x0C000000u, 0x00000000u};
    static const u32 a_words[] = {0x27BDFFF0u, 0xFFBF0000u, 0x0C000000u, 0x00000000u, 0x24020001u, 0x03E00008u};
    static const u32 b_words[] = {0x27BDFFF0u, 0xFFBF0000u, 0x0C000000u, 0x00000000u, 0x24020002u, 0x03E00008u};
    static const ps2host::CodeCheck a_whole[] = {{at, 24u, a_words}};
    static const ps2host::CodeCheck b_whole[] = {{at, 24u, b_words}};
    static const ps2host::OverlayEntry overlays[] = {
        {"a", at, at + 0x100u, a, 1, head, a_whole, 1},
        {"b", at, at + 0x100u, b, 1, head, b_whole, 1},
    };
    ps2host::RegisterOverlays(overlays, 2);
    ps2host::Memory& m = ps2host::GuestMemory();
    lifted::Context c{};
    for (int i = 0; i < 6; ++i) m.Write(at + 4 * i, b_words[i], 4);
    ps2host::CodeChanged();
    ps2host::Dispatch(c, at);
    Check(g_overlay_ran == 2, "overlays: the same first bytes, the rest picks the loaded one");
    for (int i = 0; i < 6; ++i) m.Write(at + 4 * i, a_words[i], 4);
    ps2host::CodeChanged();
    ps2host::Dispatch(c, at);
    Check(g_overlay_ran == 1, "overlays: the same first bytes, another loaded over it: its function runs");
    ps2host::RegisterOverlays(nullptr, 0);
}

// Code at an overlay's address that is no overlay's (PES 5's boot code) runs
// the game's own translation of it, made from a run's RAM.
void CodeNoOverlaysRunsTheGamesOwn() {
    constexpr u32 at = 0x00500000u;
    static const ps2host::FunctionEntry a[] = {{at, OverlayA, "a", 16u}};
    static const u32 a_checks[] = {0x11111111u, 0x22222222u, 0x33333333u, 0x44444444u};
    static const ps2host::OverlayEntry overlays[] = {{"a", at, at + 0x100u, a, 1, a_checks}};
    static const ps2host::FunctionEntry own[] = {{at, OverlayB, "boot code", 8u}};
    static const u32 words[] = {0x27BDFFF0u, 0x03E00008u};
    static const ps2host::CodeCheck checks[] = {{at, 8u, words}};
    ps2host::RegisterOverlays(overlays, 1);
    ps2host::RegisterFunctions(own, std::size(own));
    ps2host::RegisterCodeChecks(checks, std::size(checks));
    ps2host::Memory& m = ps2host::GuestMemory();
    lifted::Context c{};
    m.Write(at, words[0], 4);
    m.Write(at + 4, words[1], 4);
    ps2host::CodeChanged();
    g_overlay_ran = 0;
    ps2host::Dispatch(c, at);
    Check(g_overlay_ran == 2, "overlays: code no overlay's runs the game's own translation");
    for (int i = 0; i < 4; ++i) m.Write(at + 4 * i, a_checks[i], 4);
    ps2host::CodeChanged();
    ps2host::Dispatch(c, at);
    Check(g_overlay_ran == 1, "overlays: the overlay loaded over it runs its own function");
    ps2host::RegisterCodeChecks(nullptr, 0);
    ps2host::RegisterFunctions(nullptr, 0);
    ps2host::RegisterOverlays(nullptr, 0);
}

void CopiedCodeMustBeInstructionAligned() {
    constexpr u32 source = 0x00630000u, aligned = 0x00631000u, unaligned = 0x00632001u;
    static const ps2host::FunctionEntry functions[] = {{source, OverlayA, "copy source", 8u}};
    static const u8 code[] = {0x78, 0x56, 0x34, 0x12, 0xEF, 0xCD, 0xAB, 0x90};
    ps2host::Memory& m = ps2host::GuestMemory();
    for (u32 i = 0; i < sizeof(code); ++i) {
        m.Write(source + i, code[i], 1);
        m.Write(aligned + i, code[i], 1);
        m.Write(unaligned + i, code[i], 1);
    }
    ps2host::RegisterFunctions(functions, std::size(functions));
    lifted::Context c{};
    g_overlay_ran = 0;
    ps2host::Dispatch(c, aligned);
    Check(g_overlay_ran == 1, "copied code: an aligned byte-identical copy runs");
    bool refused = false;
    try { ps2host::Dispatch(c, unaligned); }
    catch (const ps2host::Unimplemented&) { refused = true; }
    Check(refused, "copied code: an unaligned address is not identified as code");
    ps2host::RegisterFunctions(nullptr, 0);
}

// Code translated from RAM runs only on the bytes it was made from: another
// overlay loaded at its address stops the call, the call cache's too.
void CodeFromRamRunsOnlyOnItsBytes() {
    constexpr u32 at = 0x00640000u;
    static const ps2host::FunctionEntry functions[] = {{at, OverlayA, "found at run time", 8u}};
    static const u32 words[] = {0x27BDFFF0u, 0x03E00008u};
    static const ps2host::CodeCheck checks[] = {{at, 8u, words}};
    ps2host::Memory& m = ps2host::GuestMemory();
    m.Write(at, words[0], 4);
    m.Write(at + 4, words[1], 4);
    ps2host::RegisterFunctions(functions, std::size(functions));
    ps2host::RegisterCodeChecks(checks, std::size(checks));
    lifted::Context c{};
    g_overlay_ran = 0;
    ps2host::Dispatch(c, at);
    Check(g_overlay_ran == 1, "code from RAM: its own bytes run its translation");
    m.Write(at + 4, 0u, 4);                         // another overlay's code
    g_overlay_ran = 0;
    bool refused = false;
    try { ps2host::Dispatch(c, at); }
    catch (const ps2host::Unimplemented&) { refused = true; }
    Check(refused && g_overlay_ran == 0, "code from RAM: other bytes there do not run its translation");
    m.Write(at + 4, words[1], 4);
    ps2host::Dispatch(c, at);
    Check(g_overlay_ran == 1, "code from RAM: loaded again, it runs again");
    ps2host::RegisterCodeChecks(nullptr, 0);
    ps2host::RegisterFunctions(nullptr, 0);
}

// A common PS2 compiler pattern is a shared epilogue entered with jal: it
// restores an older caller's $ra and stack rather than the function that
// entered it.  The native dispatcher must drop the intervening C++ calls and
// rejoin the bridge named by that restored return address.
constexpr u32 kReturnBridgeOuter = 0x00610000u;
constexpr u32 kReturnBridgeMiddle = 0x00610100u;
constexpr u32 kReturnBridgeEpilogue = 0x00610200u;
constexpr u32 kReturnBridgeOuterResume = 0x0061000Cu;
constexpr u32 kReturnBridgeMiddleResume = 0x0061010Cu;

void ReturnBridgeEpilogue(lifted::Context& c) {
    c.r[29] += 0x40;                         // an older caller's frame was popped
    c.r[31] = kReturnBridgeOuterResume;       // not Middle's continuation
}

void ReturnBridgeMiddle(lifted::Context& c) {
    c.r[31] = kReturnBridgeMiddleResume;
    lifted::Call(c, kReturnBridgeEpilogue);
    c.r[2] = 0xBADu;                         // skipped by the non-local return
}

void ReturnBridgeOuter(lifted::Context& c) {
    c.r[31] = kReturnBridgeOuterResume;
    lifted::Call(c, kReturnBridgeMiddle);
    c.r[2] = 0xACEu;                         // the restored $ra resumes here
}

void SharedEpiloguesRejoinTheirOlderCaller() {
    const ps2host::FunctionEntry functions[] = {
        {kReturnBridgeOuter, ReturnBridgeOuter, "return-bridge outer", 0},
        {kReturnBridgeMiddle, ReturnBridgeMiddle, "return-bridge middle", 0},
        {kReturnBridgeEpilogue, ReturnBridgeEpilogue, "return-bridge epilogue", 0},
    };
    ps2host::RegisterFunctions(functions, std::size(functions));
    lifted::Context c = ps2host::NewContext();
    c.r[29] = 0x00620000u;
    ps2host::Dispatch(c, kReturnBridgeOuter);
    Check(c.r[2] == 0xACEu && c.r[29] == 0x00620040u,
          "shared epilogue: resumes the older caller, not an intervening native call");
    ps2host::RegisterFunctions(nullptr, 0);
}

// The HUD's anchors: an element's key, its anchor from a setting or the
// port's defaults (a key ending in '.' for every cell), and its placing.
void HudAnchorsAndPlaces() {
    namespace hud = ps2host::hud;
    static const std::pair<const char*, hud::Anchor> defaults[] = {
        {"hud.000010.000020.TL", hud::Anchor::kLeft},
        {"hud.000010.000030.", hud::Anchor::kStretch},
    };
    hud::Game game;
    game.defaults = defaults;
    game.default_count = 2;
    game.width = 512.0f;
    hud::SetGame(game);
    hud::ElementId id;
    id.context = 0x10;
    id.object = 0x20;
    hud::CellOf(10.0f, 10.0f, id.cell);
    Check(id.Key() == "hud.000010.000020.TL", "hud: an element's key names its context, object and cell");
    Check(hud::AnchorOf(id) == hud::Anchor::kLeft && hud::AnchoringOf(id).given, "hud: a default anchor");
    hud::ElementId other = id;
    other.object = 0x30;
    hud::CellOf(400.0f, 400.0f, other.cell);
    Check(other.cell[0] == 'B' && other.cell[1] == 'R', "hud: a cell of the game's own picture (512 wide)");
    Check(hud::AnchorOf(other) == hud::Anchor::kStretch, "hud: a default for the object in every cell");
    hud::ElementId set = id;
    set.object = 0x40;
    ps2host::RunSetting(set.Key(), "right");
    Check(hud::AnchorOf(set) == hud::Anchor::kRight, "hud: a setting's anchor");
    set.object = 0x50;
    Check(hud::AnchorOf(set) == hud::Anchor::kCentre && !hud::AnchoringOf(set).given, "hud: none named: centred");
    Check(id < other && !(other < id), "hud: the editor's list goes top to bottom");
    Check(hud::Place(100.0f, 320.0f, 320.0f, 0.75f, hud::Anchor::kCentre) == 155.0f, "hud: centred, brought in");
    Check(hud::Place(100.0f, 320.0f, 320.0f, 0.75f, hud::Anchor::kLeft) == 75.0f, "hud: anchored left");
    Check(hud::Place(600.0f, 320.0f, 320.0f, 0.75f, hud::Anchor::kRight) == 610.0f, "hud: anchored right");
    Check(hud::Place(600.0f, 320.0f, 320.0f, 0.75f, hud::Anchor::kStretch) == 600.0f, "hud: stretched as drawn");
    Check(hud::PlaceGs(0x8000 - 1600, 0x8000, 4096, 0.75f, hud::Anchor::kCentre) == 0x8000 - 1200,
          "hud: GS units, rounded");
    hud::SetGame(hud::Game{});
}

// libnet answered with the PC's sockets: two datagram sockets on the
// loopback, one sending to the other, as a game's client wrappers call them
// (client, buffer, then the arguments in a2, a3, t0..t3, the stack).
void LibnetSendsDatagrams() {
    namespace libnet = ps2host::libnet;
    libnet::Client client;
    client.create = 0x00510000u;
    client.open = 0x00510100u;
    client.close = 0x00510200u;
    client.recv_from = 0x00510300u;
    client.send_to = 0x00510400u;
    libnet::Options options;
    options.address_env = "PS2HOST_TEST_LAN_IP";
    options.dump_env = nullptr;
    _putenv_s("PS2HOST_TEST_LAN_IP", "127.0.0.1");
    libnet::Register(client, options);
    ps2host::Memory& m = ps2host::GuestMemory();
    lifted::Context c{};
    const auto call = [&](u32 at, std::initializer_list<u32> args) {
        int i = 0;
        for (u32 a : args) {
            if (i < 6) c.r[6 + i] = a;
            else m.Write(0x00520000u + u32(i - 6) * 4, a, 4);
            ++i;
        }
        c.r[29] = 0x00520000u;
        ps2host::Dispatch(c, at);
        return s32(c.r[2]);
    };
    const u32 param = 0x00530000u, data = 0x00531000u, got = 0x00532000u, from = 0x00533000u;
    const u32 kPortA = 39457, kPortB = 39458;
    const auto create = [&](u32 port) {
        for (u32 i = 0; i < 0x40; i += 4) m.Write(param + i, 0u, 4);
        m.Write(param + 4, port, 4);                    // type 0 (datagram), the local port
        return call(client.create, {param});
    };
    const s32 a = create(kPortA), b = create(kPortB);
    Check(a > 0 && b > 0 && a != b, "libnet: sockets made");
    Check(call(client.open, {u32(a), 0}) == 0 && call(client.open, {u32(b), 0}) == 0, "libnet: sockets opened");
    const char hello[] = "hello";
    for (u32 i = 0; i < 5; ++i) m.Write(data + i, u8(hello[i]), 1);
    m.Write(from + 4, 0x7F000001u, 4);                  // 127.0.0.1, the EE's order
    Check(call(client.send_to, {u32(a), data, 5, 0, from, kPortB, 0}) == 5, "libnet: a datagram sent");
    s32 n = 0;
    for (int tries = 0; tries < 200 && n <= 0; ++tries) {
        n = call(client.recv_from, {u32(b), got, 64, 0, from, from + 0x20, 0});
        if (n <= 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    bool same = n == 5;
    for (u32 i = 0; same && i < 5; ++i) same = m.Read(got + i, 1) == u8(hello[i]);
    Check(same, "libnet: the datagram received");
    Check(m.Read(from + 4, 4) == 0x7F000001u && m.Read(from + 0x20, 4) == kPortA, "libnet: from whom, in the EE's order");
    Check(call(client.recv_from, {u32(b), got, 64, 0, 0, 0, 0}) == 0, "libnet: nothing more: no wait");
    Check(call(client.close, {u32(a), 0}) == 0 && call(client.close, {u32(b), 0}) == 0, "libnet: sockets closed");
}

/* The sound's ring (audio_ring.h): near its target as it plays, back there at
   once after a hitch, and at the player's volume. */
void SoundCatchesUpAfterAHitch() {
    ps2host::AudioRing ring;
    ring.log = true;
    const unsigned ms = ps2host::AudioRing::kRate / 1000;
    const std::vector<short> made(2 * 20 * ms, 16384);              // a field's worth, 0.5 all along
    std::vector<float> out(2 * 10 * ms);
    auto play = [&](int fields) {
        for (int k = 0; k < fields; ++k) {
            ring.Write(made.data(), 20 * ms);
            ring.Render(out.data(), 10 * ms);
            ring.Render(out.data(), 10 * ms);
        }
    };
    play(250);
    Check(ring.Filled() > 30 * ms && ring.Filled() < 90 * ms && ring.ran_dry == 0 && ring.skipped == 0,
          "sound: the ring near its target");
    for (int k = 0; k < 50; ++k) ring.Render(out.data(), 10 * ms);  // half a second without a sample
    Check(ring.ran_dry == 1 && out.back() == 0.0f, "sound: a hitch plays silence");
    for (int k = 0; k < 25; ++k) ring.Write(made.data(), 20 * ms);  // which the SPU2 then makes up
    play(5);
    Check(ring.Filled() < 90 * ms && ring.skipped > 400 * ms, "sound: no later after a hitch");
    Check(std::fabs(out.back() - 0.5f) < 1e-4f, "sound: and it plays on");
    ring.volume = 0.25f;
    play(5);
    Check(std::fabs(out.back() - 0.125f) < 1e-4f, "sound: the player's volume");
}

// A player's bindings: the settings over the defaults, a binding taking its
// key from the input that had it, and back to the settings as names.
/* The timer locked to a screen (refresh_lock.h): the multiples, pulling in
   to a 60 Hz screen from 59.94 and holding there, and giving up on a screen
   whose refresh follows the pictures (VRR). */
void BlanksLockToTheScreen() {
    namespace rl = ps2host::refresh_lock;
    Check(rl::Refreshes(16683000, 16666667) == 1 && rl::Refreshes(16683000, 8333333) == 2 &&
              rl::Refreshes(16683000, 4166667) == 4 && rl::Refreshes(6944444, 6944000) == 1,
          "refresh lock: whole multiples within half a percent");
    Check(rl::Refreshes(8341500, 6944444) == 0 && rl::Refreshes(16683000, 6944444) == 0 &&
              rl::Refreshes(16683000, 16000000) == 0,
          "refresh lock: none where the rates do not divide");
    Check(std::fabs(rl::Phase(16666667 + 1000, 16666667) - 1000) < 1 &&
              std::fabs(rl::Phase(-1000, 16666667) + 1000) < 1,
          "refresh lock: the phase, either side of a blank");
    Check(std::fabs(rl::ToMiddle(1000, 10000) - 4000) < 1 && std::fabs(rl::ToMiddle(6000, 10000) - 9000) < 1,
          "refresh lock: the next middle of a refresh");

    // A 60 Hz screen whose blanks are 5 ms off the timer's, the game's 59.94.
    const double screen = 1e9 / 60.0;
    const std::uint64_t anchor = 5'000'000;
    rl::Lock lock;
    double next = 1e9;
    double steps = 0;
    int counted = 0;
    for (int blank = 0; blank < 60 * 30; ++blank) {
        const double step = lock.Step(16683000, std::uint64_t(next), true, screen, anchor);
        next += step;
        if (blank >= 60 * 20) steps += step, ++counted;
    }
    Check(lock.state() == rl::Lock::State::kLocked, "refresh lock: locked to a 60 Hz screen");
    Check(std::fabs(rl::Phase(next - double(anchor), screen)) < 20'000,
          "refresh lock: the blanks on the screen's (within 20 us)");
    Check(std::fabs(steps / counted - screen) < 1.0, "refresh lock: a blank the screen's period");

    // Knocked off (a stall): in again.
    lock.Pull();
    next += 4'000'000;
    for (int blank = 0; blank < 60 * 10; ++blank) next += lock.Step(16683000, std::uint64_t(next), true, screen, anchor);
    Check(lock.state() == rl::Lock::State::kLocked && std::fabs(rl::Phase(next - double(anchor), screen)) < 20'000,
          "refresh lock: back on after a stall");

    // A screen that is not known, or a rate that does not divide: the game's own.
    Check(lock.Step(16683000, std::uint64_t(next), false, screen, anchor) == 16683000 &&
              lock.state() == rl::Lock::State::kOff,
          "refresh lock: off when the screen is not known");

    // A lead: each blank 3 ms before one of the screen's (a picture done
    // 2 ms after its blank, shown at once), then 9 ms at 144 (as the
    // refreshes go: 2.06 ms) - taken up at the slew's pace, locked all along.
    rl::Lock leading;
    next = 1e9;
    for (int blank = 0; blank < 60 * 20; ++blank)
        next += leading.Step(16683000, std::uint64_t(next), true, screen, anchor, 3'000'000);
    Check(leading.state() == rl::Lock::State::kLocked &&
              std::fabs(rl::Phase(next + 3'000'000 - double(anchor), screen)) < 20'000,
          "refresh lock: the blanks a lead before the screen's (within 20 us)");
    rl::Lock fast;
    const double screen144 = 1e9 / 144.0;
    next = 1e9;
    for (int blank = 0; blank < 144 * 10; ++blank)
        next += fast.Step(6944444, std::uint64_t(next), true, screen144, anchor);
    bool held = fast.state() == rl::Lock::State::kLocked;
    for (int blank = 0; blank < 144 * 10; ++blank) {
        next += fast.Step(6944444, std::uint64_t(next), true, screen144, anchor, 9'000'000);
        held = held && fast.state() == rl::Lock::State::kLocked;
    }
    Check(held && std::fabs(rl::Phase(next + 9'000'000 - double(anchor), screen144)) < 20'000,
          "refresh lock: a new lead taken up, locked throughout");

    // A VRR screen: its blank 7 ms after each of the timer's, whatever the timer does.
    rl::Lock follower;
    next = 1e9;
    for (int blank = 0; blank < 144 * 15; ++blank) {
        const double step = follower.Step(6944444, std::uint64_t(next), true, 6944444, std::uint64_t(next) + 7'000'000);
        next += step;
    }
    Check(follower.state() == rl::Lock::State::kGaveUp, "refresh lock: gives up on a screen that follows");
    Check(follower.Step(6944444, std::uint64_t(next), true, 6944444, std::uint64_t(next) + 7'000'000) == 6944444,
          "refresh lock: given up, the game's own blank");

#if PS2HOST_VULKAN
    // The blanks as a thread sees them: 144 Hz on a clock 40 ppm off, each
    // seen up to 0.1 ms late, every 37th missed, one 3 ms late.
    ps2gpu::VblankFit fit;
    const double period = 1e9 / 144.0 * (1.0 + 40e-6);
    const double start = 5e9 + 123456;
    unsigned seed = 12345;
    for (int n = 0; n < 600; ++n) {
        if (n % 37 == 36) continue;
        seed = seed * 1103515245u + 12345u;
        double late = double((seed >> 16) % 100000);
        if (n == 300) late = 3'000'000;
        fit.Add(std::uint64_t(start + period * n + late), 1e9 / 144.0);
    }
    Check(fit.Valid(), "vblank fit: valid");
    Check(std::fabs(fit.Period() - period) < 200.0, "vblank fit: the period (within 0.2 us)");
    Check(std::fabs(rl::Phase(double(fit.Anchor()) - start, period) - 50'000) < 40'000,
          "vblank fit: a blank's time (within its wake-ups' lateness)");
    // The screen's mode changed (60 Hz): again, and right.
    for (int n = 0; n < 200; ++n) fit.Add(std::uint64_t(start + 1e10 + n * (1e9 / 60.0)), 1e9 / 60.0);
    Check(fit.Valid() && std::fabs(fit.Period() - 1e9 / 60.0) < 50.0, "vblank fit: a new mode's period");
    // A VRR screen through that fit, each picture shown twice, from 3 ms after its blank: under the nudges it leaves
    // its line, and its timing is lost for a moment again and again. Given up all the same, and for good.
    ps2gpu::VblankFit following;
    rl::Lock chaser;
    double shown = 0;
    int chasing = 0;
    next = 1e9;
    for (int blank = 0; blank < 50 * 60; ++blank) {
        if (shown > 0) following.Add(std::uint64_t((shown + next + 3e6) / 2), 10e6);
        shown = next + 3e6;
        following.Add(std::uint64_t(shown), 10e6);
        next += chaser.Step(20e6, std::uint64_t(next), following.Valid(), following.Period(), following.Anchor());
        if (blank >= 50 * 40 && chaser.state() != rl::Lock::State::kGaveUp) ++chasing;
    }
    Check(chasing == 0, "refresh lock: gives up on a screen that follows, its timing lost on the way");
    using ps2gpu::EvenRefresh;
    Check(EvenRefresh(60, 59.94f) && EvenRefresh(120, 59.94f) && !EvenRefresh(100, 59.94f) && !EvenRefresh(144, 59.94f),
          "fullscreen's refresh: 60 and 120 Hz for NTSC's rate");
    Check(EvenRefresh(50, 50) && EvenRefresh(100, 50) && !EvenRefresh(60, 50) && !EvenRefresh(120, 50) && !EvenRefresh(165, 50),
          "fullscreen's refresh: 50 and 100 Hz for PAL's");
#endif
}

void BindingsKeepAndSwap() {
    namespace b = ps2host::bindings;
    b::Table defaults{};
    for (int i = 0; i < b::kInputs; ++i) defaults.physical[i] = 0;
    defaults.physical[b::kCross] = 'X';
    defaults.physical[b::kSquare] = 'Z';
    ps2host::RunSetting(b::SettingKey(b::Device::kKeyboard, "test", b::kCircle), "LEFT SHIFT");
    ps2host::RunSetting(b::SettingKey(b::Device::kKeyboard, "test", b::kSquare), "NONE");
    ps2host::RunSetting(b::SettingKey(b::Device::kKeyboard, "test", b::kL1), "NOT A KEY");
    b::Table t = b::Load(b::Device::kKeyboard, "test", defaults);
    Check(t.physical[b::kCross] == 'X', "bindings: a default kept");
    Check(t.physical[b::kCircle] == b::KeyByName("LEFT SHIFT") && t.physical[b::kCircle] != 0,
          "bindings: a setting's key");
    Check(t.physical[b::kSquare] == 0, "bindings: NONE");
    Check(t.physical[b::kL1] == 0, "bindings: a name not known keeps the default");
    b::Bind(t, b::kCircle, 'X');
    Check(t.physical[b::kCircle] == 'X' && t.physical[b::kCross] == b::KeyByName("LEFT SHIFT"),
          "bindings: the key's old input gets the bound one's");
    b::Save(b::Device::kKeyboard, "test", t);
    Check(ps2host::Setting(b::SettingKey(b::Device::kKeyboard, "test", b::kCross)) == "LEFT SHIFT" &&
              ps2host::Setting(b::SettingKey(b::Device::kKeyboard, "test", b::kSelect)) == "NONE",
          "bindings: saved as names");
    Check(b::Same(b::Load(b::Device::kKeyboard, "test", defaults), t), "bindings: what was saved loads");
    Check(std::string(b::ButtonName(b::kCross, b::Style::kXbox)) == "A" &&
              std::string(b::ButtonName(b::kCross, b::Style::kPlayStation)) == "CROSS" &&
              b::ButtonByName("TRIANGLE") == b::kTriangle && std::string(b::ButtonName(-1, b::Style::kXbox)) == "NONE",
          "bindings: the buttons' names");
}

void DetailsSupersampleUnlessAntialiasingIsSet() {
    Check(!ps2host::DetailsImproved() && ps2host::SupersamplingFactor() == 1, "details: the game's own unless set");
    ps2host::RunSetting("details", "improved");
    Check(ps2host::DetailsImproved() && ps2host::SupersamplingFactor() == 2, "details: improved draws twice as large");
    ps2host::RunSetting("antialiasing", "smaa");
    Check(ps2host::SupersamplingFactor() == 1, "details: an antialiasing setting stays the player's");
}

void HdTextIsAsDetailsUntilSet() {
    const auto row = [] {
        const std::vector<ps2host::PcSetting> rows = ps2host::PcSettings();
        const auto found = std::find_if(rows.begin(), rows.end(), [](const auto& s) { return s.label == "HD TEXT"; });
        return found == rows.end() ? -1 : int(found - rows.begin());
    };
    Check(row() < 0, "HD text: no row in a game that has declared no letters");
    ps2host::Lettering letters{};
    letters.fonts.resize(1);
    ps2host::SetGpuLetters(letters);
    ps2host::RunSetting("details", "original");
    Check(row() >= 0 && !ps2host::HdText(), "HD text: off with the original details");
    ps2host::RunSetting("details", "improved");
    Check(ps2host::HdText(), "HD text: on with improved ones");
    ps2host::StepPcSetting(row(), 1);
    Check(!ps2host::HdText() && ps2host::DetailsImproved(), "HD text: as the player sets it, the details left alone");
    ps2host::StepPcSetting(row(), 1);
    ps2host::RunSetting("details", "original");
    Check(ps2host::HdText(), "HD text: and so without the improved details");
    ps2host::SetGpuLetters({});
}

/* The picture half way between two steps, from their lists: the ground, players all of one model, and a sprite the
   game put on the screen itself. The camera moves along x. */
void StepsBlendHalfWay() {
    using namespace ps2host::halfway;
    Shape shape;
    shape.models = 0x00500000u;
    shape.halves = 0x200u;
    int mark = -1;
    const auto step = [&](float camera, const std::vector<float>& players, u32 sprite, bool later) {
        Step s;
        const auto add = [&](const std::shared_ptr<ps2host::Vif1Chain>& chain) {
            List list;
            mark = Read(*chain, shape, list);
            list.chain = chain;
            s.lists.push_back(std::move(list));
        };
        const auto piece = [&](ps2host::Vif1Chain& chain, u32 model, float x, bool turned = false) {
            const float c = turned ? 0.0f : 1.0f, s = 1 - c;
            const float matrix[16] = {c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 1, x - camera, 0, 500, 500};
            const u32 half = u32(chain.runs.size() / 2 % 2) << 9;                       // one half, then the other
            chain.words.insert(chain.words.end(), {0x03000000u | half, 0x6C048000u});   // BASE, UNPACK of four vectors
            for (float f : matrix) {
                u32 word;
                std::memcpy(&word, &f, 4);
                chain.words.push_back(word);
            }
            chain.words.insert(chain.words.end(), {0x68010000u, 1, 2, 3});              // the model's one vertex
            chain.runs.insert(chain.runs.end(), {{18u, 0x00400000u}, {4u, model}});
        };
        auto ground = std::make_shared<ps2host::Vif1Chain>();
        piece(*ground, 0x00600000u, 0);
        piece(*ground, 0x00600100u, 0);
        add(ground);
        for (float x : players) {
            auto player = std::make_shared<ps2host::Vif1Chain>();
            piece(*player, 0x00700000u, x);
            if (later) piece(*player, 0x00700200u, x + 2);
            piece(*player, 0x00700100u, x + 1);
            add(player);
        }
        auto ball = std::make_shared<ps2host::Vif1Chain>();
        piece(*ball, 0x00800000u, 2 * camera, later);
        add(ball);
        auto drawn = std::make_shared<ps2host::Vif1Chain>();
        drawn->words = {0x07000005u, 0x50000002u, 0x00008001u, 0x10000000u, 0xEu, 0, sprite | sprite << 16, 77, 5, 0};
        drawn->runs = {{10u, 0x00400000u}};
        add(drawn);
        FindCamera(s);
        return s;
    };
    const Step before = step(0, {100, 300}, 16000, false), now = step(10, {320, 110, 900}, 16064, true);
    Check(mark == 5 && now.lists.back().chain->words[0] == 0, "half way: a list's MARK taken out");
    std::vector<std::shared_ptr<const ps2host::Vif1Chain>> between;
    const Result result = Between(before, now, shape, between);
    Check(result.models == 12 && result.matched == 7 && between.size() == 6, "half way: the lists, each with the last step's");
    const auto across = [&](std::size_t list, u32 word) {
        float x = 0;
        if (list < between.size()) std::memcpy(&x, &between[list]->words[word], 4);
        return x;
    };
    Check(across(0, 14) == -5 && across(0, 36) == -5, "half way: the ground, seen from half way");
    Check(across(1, 14) == 305 && across(2, 14) == 100, "half way: each player with itself, whatever the order");
    Check(across(1, 58) == 306 && across(1, 36) == 307, "half way: a piece not drawn before goes along with the others");
    Check(across(3, 14) == 895, "half way: a player not there before stands still in the world");
    Check(across(4, 14) == 5 && across(4, 2) == 0 && across(4, 3) == 1, "half way: a ball that turned over keeps its turn");
    Check(between.size() == 6 && between[5]->words[6] == (16032u | 16032u << 16) && between[5]->words[7] == 77,
          "half way: vertices already on the screen");
    Check(Between(now, now, shape, between).changed == 0 && between.empty(), "half way: nothing moved, no picture");
    const Step elsewhere = step(1000, {100, 300}, 16000, false);
    Check(Between(before, elsewhere, shape, between).cut && between.empty(), "half way: a cut, no picture");
}

/* The panel's Quit game, its last row, asks first: No, where it starts, goes back, and only Yes ends the program.
   The last test: it leaves the keys scripted and the window closed. */
void ThePanelAsksBeforeItQuits() {
    constexpr u64 kFirst = 100000;              // a frame no test has come to
    const char* const keys[] = {"escape", "up", "enter", "enter", "enter", "right", "left", "enter", "enter", "up", "enter"};
    ps2host::ScriptKey("tab", kFirst, kFirst);
    u64 at = kFirst;
    for (const char* key : keys) at += 2, ps2host::ScriptKey(key, at, at);
    while (!ps2host::ScriptedKeyDown(0x09)) ps2host::DbcFrame();
    int quit_after = 0;
    for (int n = 1; n <= int(std::size(keys)); ++n) {
        for (int frame = 0; frame < 2; ++frame) ps2host::DbcFrame(), ps2host::UpdatePcMenu();
        if (!quit_after && ps2host::WindowClosed()) quit_after = n;
    }
    Check(quit_after == int(std::size(keys)), "panel: Quit game ends the program after a Yes alone");
}

int main() {
    SoundCatchesUpAfterAHitch();
    StepsBlendHalfWay();
    BlanksLockToTheScreen();
    BindingsKeepAndSwap();
    DetailsSupersampleUnlessAntialiasingIsSet();
    HdTextIsAsDetailsUntilSet();
    HudAnchorsAndPlaces();
    LibnetSendsDatagrams();
    OverlaysRunWhatIsLoaded();
    OverlaysTellApartWhatBeginsAlike();
    CodeNoOverlaysRunsTheGamesOwn();
    CopiedCodeMustBeInstructionAligned();
    CodeFromRamRunsOnlyOnItsBytes();
    SharedEpiloguesRejoinTheirOlderCaller();
    MirrorsReachTheSameRam();
    LoadsExtendAsTheEeDoes();
    OutsideMemoryFaults();
    ScratchpadAndHooks();
    BiosIsReadOnly();
    VSyncFlagFiresOnce();
    InterruptReferSemaStatusWorks();
    ThreadsEndWhenTerminated();
    IntcCallsAnswerAsTheKernel();
    Kseg1ReachesDeviceRegisters();
    DiscFindsFilesByPath();
    LauncherTakesOnlyTheGamesDisc();
    IopReferThreadStatusReportsTheSdkLayout();
    IopLookCtypeTableGivesTheClass();
    IopBlockTransWritesFromAnAddress();
    WideWritesReachEveryWordsHook();
    VifSkipsDataAndAppliesMaskPath3();
    DmaChainsAreWalked();
    GsLayoutsArePermutations();
    GsDrawsASprite();
    GsFogsTowardsFogcol();
    GsLoadsACsm2Clut();
    Path3GoesOneGroupPerWindow();
    VifUnpacksInRunsAsWordByWord();
    GsKeepsAFlatDepthExact();
    GsFillsTopLeft();
    GsTakesImagesInBlocks();
    GsSendsOutWhatItTook();
    GsTakesRegisterPacketsInBlocks();
    TexturePackNamesAsPcsx2();
#if PS2HOST_VULKAN
    GpuMemorySwizzlesAsTheGs();
    GpuScaledColourTransfersAsTheGs();
    GpuDecodesTexturesAsTheGs();
#endif
    VifRunsMicroprogramsOnAVu();
    MemoryCardKeepsSaves();
    LoadfileStopsAndUnloadsAModule();
    McservReportsActualIo();
    MultitapPortsOpenAndCloseAtOnce();
    CdStreamReadsFromTheRing();
    ModuleRpcAnswersAfterARoundTrip();
    UsbPspLinkGivesTheWordBack();
    TheSecondControllerIsPlayer2s();
    TheVideoModeSetsTheFieldRate();
    VuLanesAreTheModel();
    VuCompiledIsTheInterpreter();
    VuFastIsTheExactButFlags();
    VuTimingIsVisible();
    VuFlagsOfAResultIntoVf0();
    VuMaxKeepsADenormal();
    MmiLanesAreScalar();
    IpuDecodesAndRetriesCleanly();
    IopInstructionsMatchTheR5900();
    SpuDecodesAdpcmAndPlaysAVoice();
    SpuPlaysItsSoundDataInput();
    SpuInputInterruptsAtEachHalf();
    SpuReverbHasNoImage();
    SpuInterpolatesAsTheHardware();
    SpuRoutesCore0ThroughCore1();
    ThePanelAsksBeforeItQuits();
#if PS2HOST_VULKAN
    TextureSentAgainGetsItsFile();
    DeclaredLettersAreSharp();
#endif
    std::printf(g_failures ? "host tests: %d failed\n" : "host tests: all passed\n", g_failures);
    return g_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
