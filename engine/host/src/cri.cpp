/*
 * The CRI middleware modules in PES 5 communicate with their IOP half through
 * a DTX RPC server. The first service reached at startup is SJX_Init's
 * DTX_Create (server 0x90000200, procedure 2). It creates an opaque remote
 * endpoint; the EE only requires a non-zero handle at this stage.
 */

#include <ps2host/run.h>

#include <string>
#include <vector>

namespace ps2host {
namespace {

std::vector<u8> CriDtx(u32 procedure, const std::vector<u8>& request) {
    if (procedure == 2) {
        Note("cri dtx create", "CRI: DTX_Create remote endpoint (" +
             std::to_string(request.size()) + " bytes)");
        // A handle is an IOP-private token. Keep it stable and non-zero; EE
        // code stores it but does not dereference it.
        return {1, 0, 0, 0};
    }
    // CRI creates several further remote objects while bringing up SJUNI and
    // PS2RNA. They have the same EE-side contract here: an opaque, non-zero
    // IOP token. Their streaming/audio work is not claimed implemented yet.
    Note("cri dtx " + std::to_string(procedure),
         "CRI: remote endpoint for DTX procedure " + std::to_string(procedure));
    return {u8(procedure), u8(procedure >> 8), 0, 0};
}

}  // namespace

void InstallCri() {
    RegisterRpcServer(0x90000200u, CriDtx);
}

}  // namespace ps2host
