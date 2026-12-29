/*
 * libmc's memory card server (mcserv, RPC 0x80000400) over a directory: the
 * same card mc2.h keeps for libmc2's games (--memcard DIR, and --memcard2 DIR
 * in slot 2; none given, no card is in the slot).
 *
 * The protocol, as Mister Mosquito's libmc 2.3 speaks it (EE 0x0010DA80-
 * 0x0010F000). Each call is NOWAIT with a 0x30-byte request (0x414 when it
 * carries a path, at +0x14) and a one-word answer, the result; libmc's
 * sceMcSync finishes the call, and for some an end function copies what the
 * module DMA'd into an EE buffer of the library's:
 *
 *   0xFE  init: answer three words - result, mcserv's and mcman's versions
 *         (libmc wants at least 0x20A and 0x20E)
 *   0x01  getinfo: +4 port, +8 slot, +0xC/+0x10/+0x14 whether format, free
 *         and type are wanted, +0x1C the EE buffer they go to (+0 type,
 *         +4 free KB, +0x90 format); result 0 (the same card), -1 (a new,
 *         formatted card), -10 (no card)
 *   0x02  open: +0 port, +4 slot, +8 mode (1 read, 2 write, 3 both, 0x200
 *         create, 0x400 truncate; 0x40 makes a directory), +0x14 path;
 *         result a descriptor
 *   0x03  close: +0 fd           0x0A  flush: +0 fd
 *   0x04  seek: +0 fd, +0x10 offset, +0x14 origin (0 set, 1 current, 2 end)
 *   0x05  read: +0 fd, +0xC size, +0x18 EE buffer, +0x1C a record for the
 *         buffer's unaligned ends { size1, size2, dest1, dest2, bytes... }
 *         that the end function copies out - here every byte goes straight
 *         to the buffer and the record says none
 *   0x06  write: +0 fd, +0x14 the bytes before the buffer's 16-byte
 *         alignment, sent at +0x20, then +0xC bytes from EE address +0x18
 *   0x0C  chdir: +0 port, +4 slot, +0x10 an EE buffer for the directory left,
 *         +0x14 path
 *   0x0D  getdir: +0 port, +4 slot, +8 0 to start (1 to go on), +0xC entries
 *         at most, +0x10 the EE table (64 bytes an entry: created, modified,
 *         size, attributes, name at +0x20), +0x14 a path with * and ?
 *   0x0E  setfileinfo (accepted)  0x0F  delete: +0x14 path
 *   0x10  format (the directory is always formatted)
 *   0x12  getentspace: +0 port, +4 slot, +0x14 a directory; its free entries,
 *         which mcman counts as the unused slots of the clusters the
 *         directory already has, two entries a cluster ("." and ".." count)
 *   0x14  accepted              0x15  slots on a port: 1
 *
 * Errors: -4 no such entry, -5 refused, -7 too many open.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

#include "ps2host/host.h"
#include "ps2host/mc2.h"
#include "ps2host/memory.h"
#include "ps2host/run.h"
#include "ps2host/settings.h"

namespace ps2host {

namespace {

namespace fs = std::filesystem;

constexpr s32 kNoCard = -10, kNoEntry = -4, kRefused = -5, kTooMany = -7;
constexpr u32 kCardKb = 8000;
constexpr u32 kRoomKb = 2000;       // never less: a folder does not fill up, and this holds any one save

struct Open {
    fs::path path;
    u32 position = 0;
    bool read = false;
    bool write = false;
};

// A descriptor is the server's, whichever slot its file is in.
std::map<s32, Open>& Files() {
    static std::map<s32, Open> files;
    return files;
}

struct Card {
    std::string current = "/";
    std::vector<fs::path> listing;          // getdir's matches, for "go on"
    std::size_t listed = 0;
    bool seen = false;
};

Card& C(u32 port) {
    static Card card[2];
    return card[port & 1];
}

u32 At(const std::vector<u8>& data, std::size_t offset) {
    u32 value = 0;
    if (offset + 4 <= data.size()) std::memcpy(&value, &data[offset], 4);
    return value;
}

std::vector<u8> Result(s32 value) {
    std::vector<u8> out(4);
    std::memcpy(out.data(), &value, 4);
    return out;
}

std::string PathAt(const std::vector<u8>& data, std::size_t offset) {
    std::string path;
    for (std::size_t i = offset; i < data.size() && data[i]; ++i) path += char(data[i]);
    return path;
}

bool Present(u32 port, u32 slot) { return port < 2 && slot == 0 && !mc2::CardDirectory(port).empty(); }

// A card path (absolute, or from the current directory) as a host path under
// the card's directory; false for one that would leave it.
bool HostPath(u32 port, const std::string& card_path, fs::path* out) {
    std::string full = !card_path.empty() && card_path[0] == '/' ? card_path : C(port).current + "/" + card_path;
    std::vector<std::string> parts;
    std::size_t at = 0;
    while (at <= full.size()) {
        std::size_t end = full.find('/', at);
        if (end == std::string::npos) end = full.size();
        const std::string part = full.substr(at, end - at);
        at = end + 1;
        if (part.empty() || part == ".") continue;
        // Guest names use '/', never Windows roots or path separators.
        if (part.find_first_of("\\:") != std::string::npos) return false;
        if (part == "..") {
            if (parts.empty()) return false;
            parts.pop_back();
            continue;
        }
        parts.push_back(part);
    }
    fs::path path = fs::u8path(mc2::CardDirectory(port));
    for (const std::string& p : parts) path /= fs::u8path(p);
    *out = path;
    return true;
}

bool Matches(const char* pattern, const char* name) {
    if (!*pattern) return !*name;
    if (*pattern == '*') return Matches(pattern + 1, name) || (*name && Matches(pattern, name + 1));
    if (!*name) return false;
    return (*pattern == '?' || *pattern == *name) && Matches(pattern + 1, name + 1);
}

void PutDate(u8* out, const fs::path& path) {
    std::error_code error;
    std::time_t when = std::time(nullptr);
    const auto stamp = fs::last_write_time(path, error);
    if (!error)
        when = std::chrono::system_clock::to_time_t(
            std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                stamp - fs::file_time_type::clock::now() + std::chrono::system_clock::now()));
    std::tm t{};
    localtime_s(&t, &when);
    out[0] = 0;
    out[1] = u8(t.tm_sec);
    out[2] = u8(t.tm_min);
    out[3] = u8(t.tm_hour);
    out[4] = u8(t.tm_mday);
    out[5] = u8(t.tm_mon + 1);
    const u16 year = u16(t.tm_year + 1900);
    std::memcpy(out + 6, &year, 2);
}

// A getdir entry: created, modified, size, attributes, name.
void PutEntry(u32 address, const fs::path& path, const std::string& name) {
    std::error_code error;
    u8 entry[64] = {};
    PutDate(entry, path);
    PutDate(entry + 8, path);
    const bool directory = fs::is_directory(path, error);
    const u32 size = directory ? 0 : u32(fs::file_size(path, error));
    const u16 attributes = directory ? 0x8427 : 0x8417;
    std::memcpy(entry + 0x10, &size, 4);
    std::memcpy(entry + 0x14, &attributes, 2);
    std::memcpy(entry + 0x20, name.c_str(), std::min<std::size_t>(name.size(), 31));
    Memory& m = GuestMemory();
    for (u32 i = 0; i < 64; ++i) m.Write(address + i, entry[i], 1);
}

// Slot 2's folder may be in slot 1's: it is nothing of that card's.
bool OnCard(u32 port, const fs::path& path) { return path != fs::u8path(mc2::CardDirectory(port ^ 1)); }

u32 FreeKb(u32 port) {
    std::error_code error;
    u64 used = 0;
    for (fs::recursive_directory_iterator e(fs::u8path(mc2::CardDirectory(port)), error), end; e != end; e.increment(error)) {
        if (!OnCard(port, e->path())) e.disable_recursion_pending();
        else if (e->is_regular_file(error)) used += (e->file_size(error) + 1023) / 1024;
    }
    return used + kRoomKb < kCardKb ? kCardKb - u32(used) : kRoomKb;
}

std::vector<u8> Server(u32 procedure, const std::vector<u8>& data) {
    // The calls on a descriptor have it where the others have the port.
    const u32 port = At(data, procedure == 0x01 ? 4 : 0);
    Card& card = C(port);
    Memory& m = GuestMemory();
    std::error_code error;
    switch (procedure) {
        case 0xFE: {
            std::vector<u8> out = Result(0);
            const std::vector<u8> serv = Result(0x20A), man = Result(0x20E);
            out.insert(out.end(), serv.begin(), serv.end());
            out.insert(out.end(), man.begin(), man.end());
            return out;
        }
        case 0x01: {
            const u32 slot = At(data, 8), info = At(data, 0x1C);
            const bool present = Present(port, slot);
            if (present) fs::create_directories(fs::u8path(mc2::CardDirectory(port)), error);
            if (present && !error && !fs::is_directory(fs::u8path(mc2::CardDirectory(port)), error))
                return Result(kRefused);
            if (error) return Result(kRefused);
            if (info) {
                m.Write(info + 0, present ? 2 : 0, 4);                     // a PS2 card
                m.Write(info + 4, present ? FreeKb(port) : 0, 4);
                m.Write(info + 0x90, present ? 1 : 0, 4);                  // formatted
            }
            if (!present) return Result(kNoCard);
            // A console reports a newly inserted, formatted card once (-1).
            // A PC port can opt into treating its pre-mounted save directory
            // as already connected, avoiding a legacy card-insertion screen.
            // Keep the console behaviour as the engine default for other
            // games; PES 5 enables the PC policy in pc_settings.ini.
            const s32 result = (card.seen || SettingOn("mcserv.present_as_existing", false)) ? 0 : -1;
            card.seen = true;
            return Result(result);
        }
        case 0x02: {
            if (!Present(port, At(data, 4))) return Result(kNoCard);
            const u32 mode = At(data, 8);
            const std::string name = PathAt(data, 0x14);
            fs::path path;
            if (!HostPath(port, name, &path)) return Result(kRefused);
            if (mode & 0x40) {                                  // a directory
                if (fs::exists(path, error)) return Result(kNoEntry);    // it is there already
                if (error) return Result(kRefused);
                fs::create_directories(path, error);
                if (error) return Result(kRefused);
                Note("mc mkdir " + name, "MC: made the directory " + name);
                return Result(0);
            }
            const bool can_read = (mode & 1) != 0, can_write = (mode & 2) != 0;
            if (!can_read && !can_write) return Result(kRefused);
            if ((mode & 0x400) && !can_write) return Result(kRefused);
            s32 fd = 0;
            while (Files().count(fd)) ++fd;
            if (fd >= 32) return Result(kTooMany); // before any create or truncate
            const bool exists = fs::is_regular_file(path, error);
            if (error && error != std::errc::no_such_file_or_directory) return Result(kRefused);
            error.clear();
            if (!exists && !(mode & 0x200)) return Result(kNoEntry);
            if (!exists || (mode & 0x400)) {
                fs::create_directories(path.parent_path(), error);
                if (error) return Result(kRefused);
                std::ofstream created(path, std::ios::binary | std::ios::trunc);
                if (!created) return Result(kRefused);
                created.close();
                if (!created) return Result(kRefused);
            }
            if (can_write) {
                std::fstream check(path, std::ios::binary | std::ios::in | std::ios::out);
                if (!check) return Result(kRefused);
            } else {
                std::ifstream check(path, std::ios::binary);
                if (!check) return Result(kRefused);
            }
            Files()[fd] = {path, 0, can_read, can_write};
            Note("mc open " + name, "MC: opened " + name);
            return Result(fd);
        }
        case 0x03:
            return Result(Files().erase(s32(At(data, 0))) ? 0 : kNoEntry);
        case 0x04: {
            auto f = Files().find(s32(At(data, 0)));
            if (f == Files().end()) return Result(kNoEntry);
            const s32 offset = s32(At(data, 0x10));
            const u32 origin = At(data, 0x14);
            if (origin > 2) return Result(kRefused);
            const auto file_size = fs::file_size(f->second.path, error);
            if (error || file_size > u64(std::numeric_limits<s32>::max())) return Result(kRefused);
            const s64 size = s64(file_size);
            s64 to = origin == 0 ? offset : origin == 1 ? s64(f->second.position) + offset : size + offset;
            if (to < 0 || to > std::numeric_limits<s32>::max()) return Result(kRefused);
            f->second.position = u32(to);
            return Result(s32(to));
        }
        case 0x05: {
            auto f = Files().find(s32(At(data, 0)));
            if (f == Files().end()) return Result(kNoEntry);
            if (!f->second.read) return Result(kRefused);
            const u32 size = At(data, 0xC), buffer = At(data, 0x18), ends = At(data, 0x1C);
            std::ifstream in(f->second.path, std::ios::binary);
            if (!in) return Result(kRefused);
            in.seekg(f->second.position);
            if (!in) return Result(kRefused);
            std::vector<char> bytes(size);
            in.read(bytes.data(), size);
            const u32 got = u32(in.gcount());
            if (in.bad() || (in.fail() && !in.eof())) return Result(kRefused);
            for (u32 i = 0; i < got; ++i) m.Write(buffer + i, u8(bytes[i]), 1);
            if (ends)
                for (u32 k = 0; k < 16; ++k) m.Write(ends + k, 0, 1);
            f->second.position += got;
            return Result(s32(got));
        }
        case 0x06: {
            auto f = Files().find(s32(At(data, 0)));
            if (f == Files().end()) return Result(kNoEntry);
            if (!f->second.write) return Result(kRefused);
            const u32 head = At(data, 0x14), size = At(data, 0xC), from = At(data, 0x18);
            if (head > data.size() - std::min<std::size_t>(data.size(), 0x20)) return Result(kRefused);
            std::vector<char> bytes;
            for (u32 i = 0; i < head && 0x20 + i < data.size(); ++i) bytes.push_back(char(data[0x20 + i]));
            for (u32 i = 0; i < size; ++i) bytes.push_back(char(m.Read(from + i, 1)));
            std::fstream out(f->second.path, std::ios::binary | std::ios::in | std::ios::out);
            if (!out) return Result(kRefused);
            out.seekp(f->second.position);
            if (!out) return Result(kRefused);
            out.write(bytes.data(), std::streamsize(bytes.size()));
            out.flush();
            if (!out) return Result(kRefused);
            out.close();
            if (!out) return Result(kRefused);
            f->second.position += u32(bytes.size());
            Note("mc write " + f->second.path.filename().string(),
                 "MC: wrote " + f->second.path.filename().u8string());
            return Result(s32(bytes.size()));
        }
        case 0x0A:
            // Writes are flushed and closed before their RPC completes.
            return Result(Files().count(s32(At(data, 0))) ? 0 : kNoEntry);
        case 0x0E: case 0x10: case 0x14:
            return Result(0);
        case 0x15:
            return Result(1);
        case 0x0C: {
            if (!Present(port, At(data, 4))) return Result(kNoCard);
            const u32 left = At(data, 0x10);
            if (left)
                for (u32 i = 0; i <= card.current.size(); ++i)
                    m.Write(left + i, i < card.current.size() ? u8(card.current[i]) : 0, 1);
            const std::string name = PathAt(data, 0x14);
            fs::path path;
            if (!HostPath(port, name, &path) || !fs::is_directory(path, error)) return Result(kNoEntry);
            std::string next = !name.empty() && name[0] == '/' ? name : card.current + "/" + name;
            card.current = next.empty() ? "/" : next;
            return Result(0);
        }
        case 0x0D: {
            if (!Present(port, At(data, 4))) return Result(kNoCard);
            const u32 go_on = At(data, 8), table = At(data, 0x10);
            const s32 most = s32(At(data, 0xC));
            const std::string name = PathAt(data, 0x14);
            if (!go_on) {
                card.listing.clear();
                card.listed = 0;
                const std::size_t slash = name.rfind('/');
                const std::string directory = slash == std::string::npos ? "" : name.substr(0, slash + 1);
                const std::string pattern = slash == std::string::npos ? name : name.substr(slash + 1);
                fs::path path;
                if (!HostPath(port, directory.empty() ? "." : directory, &path) || !fs::is_directory(path, error))
                    return Result(kNoEntry);
                if (directory != "/" && !directory.empty()) {
                    if (Matches(pattern.c_str(), ".")) card.listing.push_back(path / ".");
                    if (Matches(pattern.c_str(), "..")) card.listing.push_back(path / "..");
                }
                for (const auto& e : fs::directory_iterator(path, error))
                    if (OnCard(port, e.path()) && Matches(pattern.c_str(), e.path().filename().u8string().c_str()))
                        card.listing.push_back(e.path());
            }
            s32 count = 0;
            while (card.listed < card.listing.size() && count < most) {
                const fs::path& p = card.listing[card.listed++];
                const std::string entry_name = p.filename().u8string();
                PutEntry(table + 64 * u32(count), entry_name == "." || entry_name == ".." ? p.parent_path() : p,
                         entry_name);
                ++count;
            }
            return Result(count);
        }
        case 0x0F: {
            if (!Present(port, At(data, 4))) return Result(kNoCard);
            fs::path path;
            if (!HostPath(port, PathAt(data, 0x14), &path) || !fs::exists(path, error)) return Result(kNoEntry);
            fs::remove(path, error);
            return Result(error ? kRefused : 0);
        }
        case 0x12: {
            // A host directory never keeps deleted entries, so only an odd
            // count leaves a slot (PES 5 asks for "/" before its first save).
            if (!Present(port, At(data, 4))) return Result(kNoCard);
            fs::path path;
            if (!HostPath(port, PathAt(data, 0x14), &path) || !fs::is_directory(path, error)) return Result(kNoEntry);
            u32 entries = 2;                                    // "." and ".."
            for (const auto& e : fs::directory_iterator(path, error)) entries += OnCard(port, e.path());
            return Result(error ? kRefused : s32(entries & 1));
        }
        default: {
            char text[96];
            std::snprintf(text, sizeof text, "MC: mcserv procedure 0x%X is not implemented (failed)",
                          unsigned(procedure));
            Note("mcserv " + std::to_string(procedure), text);
            return Result(kRefused);
        }
    }
}

}  // namespace

// PS2HOST_MC_LOG=1: every call and its result.
std::vector<u8> Logged(u32 procedure, const std::vector<u8>& data) {
    std::vector<u8> answer = Server(procedure, data);
    if (std::getenv("PS2HOST_MC_LOG")) {
        s32 result = 0;
        if (answer.size() >= 4) std::memcpy(&result, answer.data(), 4);
        std::fprintf(stderr, "[mc] procedure 0x%X: %08X %08X %08X %08X \"%s\" -> %d\n", unsigned(procedure),
                     unsigned(At(data, 0)), unsigned(At(data, 4)), unsigned(At(data, 8)), unsigned(At(data, 0xC)),
                     PathAt(data, 0x14).c_str(), int(result));
    }
    return answer;
}

void InstallMcserv() { RegisterRpcServer(0x80000400u, Logged); }

}  // namespace ps2host
