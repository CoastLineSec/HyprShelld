#include "inspection_streams.h"

#include "component/package_inspection_report.h"

#include <array>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Components {

bool validInspectionStreams(int package, int materialized, int result)
{
    const std::array descriptors{package, materialized, result};
    std::array<struct stat, 3> status{};
    for (size_t i = 0; i < descriptors.size(); ++i) {
        const auto fd = descriptors[i];
        const int flags = ::fcntl(fd, F_GETFL);
        if (flags < 0 || (flags & (O_PATH | O_APPEND)) != 0 || ::fstat(fd, &status[i]) != 0
            || !S_ISREG(status[i].st_mode) || status[i].st_nlink != 1) {
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (status[i].st_dev == status[j].st_dev && status[i].st_ino == status[j].st_ino) {
                return false;
            }
        }
        const int access = flags & O_ACCMODE;
        if (i == 0) {
            if (access != O_RDONLY || status[i].st_size <= 0
                || status[i].st_size > maximumComponentArchiveBytes) {
                return false;
            }
        } else if ((access != O_RDWR && access != O_WRONLY)
                   || status[i].st_size != 0 || ::lseek(fd, 0, SEEK_CUR) != 0) {
            return false;
        }
    }
    return true;
}

} // namespace HyprShelld::Components
