/*
 * The original multitap manager (MTAPMAN) for games which use the pre-split
 * RPC interface.  A PC has no PS2 multitap, but its EE library first asks the
 * server for its release before it can safely report that no adapter is
 * connected.
 */

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "ps2host/host.h"
#include "ps2host/run.h"

namespace ps2host {
namespace {

constexpr u32 kMtapServer = 0x80000900u;
constexpr u32 kPortOpenProcedure = 1u;
constexpr u32 kPortCloseProcedure = 2u;
constexpr u32 kGetConnectionProcedure = 3u;
constexpr u32 kVersionProcedure = 5u;
constexpr u32 kVersion310 = 0x00000310u;  // major 3, minor 16
constexpr u32 kSuccess = 1u;

}  // namespace

// PES 5's libmtap.a sends procedure 5 with an empty request and receives a
// 128-byte buffer.  It reads its first word, requires version >> 4 == 0x31,
// then prints the high and low bytes as 3.16.  The remaining bytes are unused.
std::vector<u8> Mtap(u32 procedure, const std::vector<u8>& data) {
    // mtapPortOpen(port): opening a port only enables its monitoring; it does
    // not mean a multitap is physically connected.  The legacy client reads
    // the result from the second word and retries its entire startup until it
    // receives one.  mtapPortClose(port) answers the same way, and PES 5's
    // memory card screens repeat it every frame until it succeeds.
    if (procedure == kPortOpenProcedure || procedure == kPortCloseProcedure) {
        std::vector<u8> answer(data.size() < 8 ? 8 : data.size(), 0);
        std::memcpy(answer.data() + 4, &kSuccess, sizeof kSuccess);
        return answer;
    }
    // mtapGetConnection(port): the same ABI uses the second word for the
    // result.  A zero says that the opened port has no multitap connected.
    if (procedure == kGetConnectionProcedure) return std::vector<u8>(data.size() < 8 ? 8 : data.size(), 0);
    if (procedure == kVersionProcedure) {
        std::vector<u8> answer(data.size() < 4 ? 4 : data.size(), 0);
        std::memcpy(answer.data(), &kVersion310, sizeof kVersion310);
        return answer;
    }
    char text[112];
    std::snprintf(text, sizeof text,
                  "IOP: mtapman procedure %u is not implemented (no multitap attached)",
                  unsigned(procedure));
    Note("mtap " + std::to_string(procedure), text);
    return {};
}

void InstallMtap() { RegisterRpcServer(kMtapServer, Mtap); }

}  // namespace ps2host
