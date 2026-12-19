#pragma once

#include <linux/magic.h>
#include <sys/vfs.h>

namespace HyprShelld {

inline bool localFilesystem(int fd)
{
    struct statfs fs{};
    if (::fstatfs(fd, &fs))
        return false;
    switch (fs.f_type) {
    case BTRFS_SUPER_MAGIC:
    case EXT4_SUPER_MAGIC:
    case EXFAT_SUPER_MAGIC:
    case F2FS_SUPER_MAGIC:
    case MSDOS_SUPER_MAGIC:
    case OVERLAYFS_SUPER_MAGIC:
    case TMPFS_MAGIC:
    case XFS_SUPER_MAGIC:
    case 0x5346544e: // NTFS
    case 0x2fc12fc1: // ZFS
        return true;
    default:
        return false;
    }
}

} // namespace HyprShelld
