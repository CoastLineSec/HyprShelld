#include "public_snapshot.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Login {
namespace {
struct Fd {
    int value = -1;
    explicit Fd(int n = -1) : value(n) {}
    ~Fd() { if (value >= 0) ::close(value); }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
};
bool trusted(int fd, uid_t owner, bool directory)
{
    struct stat st{};
    return ::fstat(fd, &st) == 0 && st.st_uid == owner && !(st.st_mode & 0022)
        && (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode) && st.st_nlink == 1);
}
QByteArray read(int directory, const QByteArray &name, uid_t owner, qsizetype maximum)
{
    Fd file(::openat(directory, name.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    struct stat before{}, after{};
    if (file.value < 0 || !trusted(file.value, owner, false) || ::fstat(file.value, &before) != 0
        || before.st_size <= 0 || before.st_size > maximum) return {};
    QByteArray bytes(qsizetype(before.st_size), Qt::Uninitialized);
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        auto count = ::read(file.value, bytes.data() + offset, size_t(bytes.size() - offset));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return {};
        offset += count;
    }
    if (::fstat(file.value, &after) != 0 || before.st_size != after.st_size
        || before.st_mtim.tv_sec != after.st_mtim.tv_sec || before.st_mtim.tv_nsec != after.st_mtim.tv_nsec
        || before.st_ctim.tv_sec != after.st_ctim.tv_sec || before.st_ctim.tv_nsec != after.st_ctim.tv_nsec) return {};
    return bytes;
}
}

std::optional<PublicSnapshot> readPublicSnapshot(const QString &path, uid_t owner)
{
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path) return std::nullopt;
    Fd directory(::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    for (const auto &part : path.split(u'/', Qt::SkipEmptyParts)) {
        const int next = ::openat(directory.value, QFile::encodeName(part).constData(),
            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (next < 0) return std::nullopt;
        ::close(directory.value); directory.value = next;
        // Temporary parents may be world-writable in tests; the production
        // publication root and generation themselves are always checked below.
        if (owner == 0 && !trusted(next, 0, true)) return std::nullopt;
    }
    if (!trusted(directory.value, owner, true)) return std::nullopt;
    std::array<char, 128> target{};
    const auto count = ::readlinkat(directory.value, "published", target.data(), target.size());
    if (count <= 0 || count >= ssize_t(target.size())) return std::nullopt;
    const QByteArray name(target.data(), qsizetype(count));
    static const QRegularExpression pattern(QStringLiteral("\\Aprofile-[1-9][0-9]{0,19}\\z"));
    if (!pattern.match(QString::fromLatin1(name)).hasMatch()) return std::nullopt;
    Fd generation(::openat(directory.value, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (generation.value < 0 || !trusted(generation.value, owner, true)) return std::nullopt;
    QString error;
    const auto profile = decodeProfile(read(generation.value, "profile.json", owner, maximumProfileBytes), error);
    if (!profile) return std::nullopt;
    PublicSnapshot snapshot{*profile, {}};
    qsizetype total = 0;
    for (const auto &digest : profile->assetDigests) {
        auto bytes = read(generation.value, digest.toLatin1() + ".png", owner, maximumAssetBytes);
        total += bytes.size();
        if (bytes.isEmpty() || total > maximumTotalAssetBytes) return std::nullopt;
        snapshot.assets.append(std::move(bytes));
    }
    if (!validateAssets(snapshot.profile, snapshot.assets, error)) return std::nullopt;
    return snapshot;
}
}
