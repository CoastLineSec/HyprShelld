#include "component_store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

constexpr qint64 maximumRecordBytes = 2048;
const auto privateDirectoryMode = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;

QString decisionDirectory(const ComponentPaths &paths)
{
    // Permission decisions have no recovery copy. Restoring a settings backup
    // must never restore a revoked grant.
    return QFileInfo(paths.recoveryFile).dir().filePath(QStringLiteral("plugin-permissions"));
}

QByteArray recordName(const QString &id)
{
    return QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex();
}

int openDirectory(const QString &path, bool create, QString &error)
{
    error.clear();
    if (create && !QDir().mkpath(path, privateDirectoryMode)) {
        error = QStringLiteral("Cannot create the plugin permission directory");
        return -1;
    }
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (create || errno != ENOENT)
            error = QStringLiteral("Cannot open the plugin permission directory");
        return -1;
    }
    struct stat st {};
    if (::fstat(fd, &st) < 0 || st.st_uid != ::geteuid() || (st.st_mode & 0777) != 0700) {
        ::close(fd);
        error = QStringLiteral("The plugin permission directory must be private to its owner");
        return -1;
    }
    return fd;
}

bool storedDecision(const QString &decision)
{
    return decision == QStringLiteral("deny") || decision == QStringLiteral("allow-while-using");
}

} // namespace

QString ComponentStore::pluginDecision(const QString &id, const QString &digest,
                                       const QString &operation, QString &error) const
{
    const auto dir = openDirectory(decisionDirectory(paths_), false, error);
    if (dir < 0)
        return error.isEmpty() ? QStringLiteral("ask") : QString();
    const auto closeDirectory = qScopeGuard([dir] { ::close(dir); });
    const int fd = ::openat(dir, recordName(id).constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) {
        if (errno == ENOENT)
            return QStringLiteral("ask");
        error = QStringLiteral("Cannot read the plugin permission decision");
        return {};
    }
    const auto closeFile = qScopeGuard([fd] { ::close(fd); });
    struct stat st {};
    QFile file;
    if (::fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid()
        || (st.st_mode & 0777) != 0600 || st.st_nlink != 1 || st.st_size > maximumRecordBytes
        || !file.open(fd, QIODevice::ReadOnly, QFileDevice::DontCloseHandle)) {
        error = QStringLiteral("The plugin permission record is unreadable or has unsafe permissions");
        return {};
    }
    const auto bytes = file.read(maximumRecordBytes + 1);
    const auto record = QJsonDocument::fromJson(bytes).object();
    const auto decision = record.value(QStringLiteral("decision")).toString();
    const auto savedDigest = record.value(QStringLiteral("digest")).toString();
    if (file.error() != QFileDevice::NoError || bytes.size() != st.st_size || record.size() != 5
        || record.value(QStringLiteral("format")) != 1 || record.value(QStringLiteral("id")) != id
        || record.value(QStringLiteral("operation")) != operation
        || !Components::isFullSha256Digest(savedDigest) || !storedDecision(decision)) {
        error = QStringLiteral("The plugin permission record is invalid");
        return {};
    }
    return savedDigest == digest ? decision : QStringLiteral("ask");
}

bool ComponentStore::forgetPluginDecisions(const QString &id, QString &error) const
{
    const auto dir = openDirectory(decisionDirectory(paths_), false, error);
    if (dir < 0)
        return error.isEmpty();
    const auto closeDirectory = qScopeGuard([dir] { ::close(dir); });
    if ((::unlinkat(dir, recordName(id).constData(), 0) < 0 && errno != ENOENT) || ::fsync(dir) < 0) {
        error = QStringLiteral("Cannot clear the saved plugin permission decision");
        return false;
    }
    return true;
}

bool ComponentStore::savePluginDecision(const QString &id, const QString &digest, const QString &operation,
                                        const QString &decision, QString &error) const
{
    if (decision == QStringLiteral("ask"))
        return forgetPluginDecisions(id, error);
    if (!storedDecision(decision)) {
        error = QStringLiteral("Only foreground permission and denial can be saved");
        return false;
    }
    const auto path = decisionDirectory(paths_);
    const auto dir = openDirectory(path, true, error);
    if (dir < 0)
        return false;
    const auto closeDirectory = qScopeGuard([dir] { ::close(dir); });
    const auto name = recordName(id);
    const auto bytes = QJsonDocument(QJsonObject{
        {QStringLiteral("format"), 1}, {QStringLiteral("id"), id}, {QStringLiteral("digest"), digest},
        {QStringLiteral("operation"), operation}, {QStringLiteral("decision"), decision},
    }).toJson(QJsonDocument::Compact);
    QSaveFile file(QDir(path).filePath(QString::fromLatin1(name)));
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.flush() || ::fsync(file.handle()) < 0 || !file.commit()) {
        error = QStringLiteral("Cannot save the plugin permission decision");
        return false;
    }
    if (::fsync(dir) < 0) {
        // A failed acknowledgement must not leave a newly allowed version usable.
        if (decision == QStringLiteral("allow-while-using"))
            ::unlinkat(dir, name.constData(), 0);
        error = QStringLiteral("Cannot synchronize the saved plugin permission decision");
        return false;
    }
    return true;
}

} // namespace HyprShelld
