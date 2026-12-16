#include "local_file.h"

#include <QCoreApplication>
#include <QFile>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {

LocalMailFile readLocalMailFile(const QUrl &url, qint64 limit, const QString &tooLarge)
{
    const auto path = url.toLocalFile();
    if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty()
        || url.hasFragment() || url.hasQuery() || !path.startsWith(u'/')
        || path.contains(QChar::Null))
        return {{}, QCoreApplication::translate("Emaild", "Choose a file on this device.")};

    // Don't follow a replaced link or block on a pipe. Validate and read the
    // same regular file, rejecting a replacement or edit during intake.
    const auto encoded = QFile::encodeName(path);
    struct stat entry{}, before{}, after{};
    if (::lstat(encoded.constData(), &entry) != 0 || !S_ISREG(entry.st_mode))
        return {{}, QCoreApplication::translate("Emaild", "Choose a regular file. Folders and links can’t be opened.")};
    QFile file;
    const int fd = ::open(encoded.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    if (fd < 0 || !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        if (fd >= 0)
            ::close(fd);
        return {{}, QCoreApplication::translate("Emaild", "The file couldn’t be opened. Check its permissions.")};
    }
    if (::fstat(fd, &before) != 0 || !S_ISREG(before.st_mode) || before.st_size < 0
        || before.st_dev != entry.st_dev || before.st_ino != entry.st_ino)
        return {{}, QCoreApplication::translate("Emaild", "The selected file is unavailable.")};
    if (before.st_size > limit)
        return {{}, tooLarge};

    const QByteArray bytes = file.read(before.st_size + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() != before.st_size
        || ::fstat(fd, &after) != 0 || after.st_size != before.st_size
        || after.st_ctim.tv_sec != before.st_ctim.tv_sec
        || after.st_ctim.tv_nsec != before.st_ctim.tv_nsec)
        return {{}, QCoreApplication::translate("Emaild", "The file changed or couldn’t be read. Try again.")};
    return {bytes, {}};
}

} // namespace HyprShelld
