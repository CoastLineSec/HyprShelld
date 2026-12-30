#pragma once

#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

namespace HyprShelld {

// A byte-range lock beyond EOF leaves run.lock empty and is independent
// of the existing duplicate-request flock on Linux. Bind the admission
// to the Wayland peer that passed both checks. Neither operation waits.
inline bool markLockAdmission(int lease, pid_t compositor)
{
    struct flock marker{};
    marker.l_type = F_WRLCK;
    marker.l_whence = SEEK_SET;
    marker.l_start = compositor;
    marker.l_len = 1;
    return compositor > 0 && fcntl(lease, F_OFD_SETLK, &marker) == 0;
}

inline bool hasLockAdmission(int lease, pid_t compositor)
{
    struct flock marker{};
    marker.l_type = F_RDLCK;
    marker.l_whence = SEEK_SET;
    marker.l_start = compositor;
    marker.l_len = 1;
    return compositor > 0 && fcntl(lease, F_OFD_GETLK, &marker) == 0
        && marker.l_type == F_WRLCK && marker.l_pid == -1
        && marker.l_start == compositor && marker.l_len == 1;
}

} // namespace HyprShelld
