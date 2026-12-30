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
    static inline std::atomic_bool loseRenameReply{false};
    NoReplaceUnavailable() { active = true; }
    static inline std::atomic_bool denyRename{false};
    ~NoReplaceUnavailable() { active = loseRenameReply = denyRename = false; }
};
}

extern "C" int renameat2(int src, const char *from, int dst, const char *to, unsigned flags) noexcept
{
    if (flags == RENAME_NOREPLACE && NoReplaceUnavailable::denyRename.exchange(false)) {
        errno = EACCES;
        return -1;
    }
    if (flags == RENAME_NOREPLACE && NoReplaceUnavailable::active) {
        errno = EOPNOTSUPP;
        return -1;
    }
    const int result = ::syscall(SYS_renameat2, src, from, dst, to, flags);
    if (!result && NoReplaceUnavailable::loseRenameReply.exchange(false)) {
        errno = EIO;
        return -1;
    }
    return result;
}
