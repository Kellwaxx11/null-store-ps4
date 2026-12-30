#include "worker_privileges.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#ifndef PORTAL_HOST
// Same GoldHEN syscall gate as service_start_ps4.cpp, under its own symbol so the two
// translation units never collide.
extern "C" long workerSdkCall(long, ...);
__asm__(".text\n.globl workerSdkCall\nworkerSdkCall:\nxor %rax,%rax\nmov %rcx,%r10\nsyscall\njc 1f\nret\n1: neg %rax\nret\n");

namespace {
struct SdkBackup {uint32_t uid, ruid, rgid, groups; uint64_t paid, caps[2]; void *prison, *cdir, *jdir, *rdir;};
static_assert(sizeof(SdkBackup) == 72, "GoldHEN backup ABI");
}

bool workerGrantPrivileges(std::string& error) {
    error.clear();
    const long version = workerSdkCall(500, 0, 0);
    if (static_cast<uint32_t>(version) != 0x100) {
        char message[80];
        snprintf(message, sizeof message, "GoldHEN SDK not present (probe 0x%08X).", static_cast<unsigned>(version));
        error = message;
        return false;
    }
    SdkBackup backup;
    std::memset(&backup, 0, sizeof backup);
    const long code = workerSdkCall(500, 2, &backup);
    if (code != 0) {
        char message[80];
        snprintf(message, sizeof message, "GoldHEN permission request failed (%ld).", code);
        error = message;
        return false;
    }
    return true;
}
#else
bool workerGrantPrivileges(std::string& error) {
    error = "Worker permission grant is not available in the host build.";
    return false;
}
#endif
