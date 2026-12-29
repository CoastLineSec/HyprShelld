#pragma once

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <sys/syscall.h>
#include <unistd.h>

// The model, archive and Trash workers use a background thread.
namespace {
struct NoReplaceUnavailable {
    static inline std::atomic_bool active{false};
    NoReplaceUnavailable() { active = true; }
    ~NoReplaceUnavailable() { active = false; }
};
}

extern "C" int renameat2(int src, const char *from, int dst, const char *to, unsigned flags) noexcept
{
    if (flags == RENAME_NOREPLACE && NoReplaceUnavailable::active) {
        errno = EOPNOTSUPP;
        return -1;
    }
    return ::syscall(SYS_renameat2, src, from, dst, to, flags);
}
