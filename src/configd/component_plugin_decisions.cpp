#include "component_store.h"
#include "component/declarative_document.h"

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

std::optional<QJsonObject> readRecord(const ComponentPaths &paths, const QByteArray &name, QString &error)
{
    const auto dir = openDirectory(decisionDirectory(paths), false, error);
    if (dir < 0)
        return {};
    const auto closeDirectory = qScopeGuard([dir] { ::close(dir); });
    const int fd = ::openat(dir, name.constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) {
        if (errno != ENOENT)
            error = QStringLiteral("Cannot read the private widget record");
        return {};
    }
    const auto closeFile = qScopeGuard([fd] { ::close(fd); });
    struct stat st {};
    QFile file;
    if (::fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid()
        || (st.st_mode & 0777) != 0600 || st.st_nlink != 1 || st.st_size > maximumRecordBytes
        || !file.open(fd, QIODevice::ReadOnly, QFileDevice::DontCloseHandle)) {
        error = QStringLiteral("The private widget record is unreadable or has unsafe permissions");
        return {};
    }
    const auto bytes = file.read(maximumRecordBytes + 1);
    const auto doc = QJsonDocument::fromJson(bytes);
    if (file.error() != QFileDevice::NoError || bytes.size() != st.st_size || !doc.isObject()) {
        error = QStringLiteral("The private widget record is invalid");
        return {};
    }
    return doc.object();
}

bool eraseRecord(const ComponentPaths &paths, const QByteArray &name, QString &error)
{
    const auto dir = openDirectory(decisionDirectory(paths), false, error);
    if (dir < 0)
        return error.isEmpty();
    const auto closeDirectory = qScopeGuard([dir] { ::close(dir); });
    if ((::unlinkat(dir, name.constData(), 0) < 0 && errno != ENOENT) || ::fsync(dir) < 0) {
        error = QStringLiteral("Cannot clear the private widget record");
        return false;
    }
    return true;
}

bool writeRecord(const ComponentPaths &paths, const QByteArray &name, const QJsonObject &record, QString &error)
{
    const auto path = decisionDirectory(paths);
    const auto dir = openDirectory(path, true, error);
    if (dir < 0)
        return false;
    const auto closeDirectory = qScopeGuard([dir] { ::close(dir); });
    const auto bytes = QJsonDocument(record).toJson(QJsonDocument::Compact);
    QSaveFile file(QDir(path).filePath(QString::fromLatin1(name)));
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.flush() || ::fsync(file.handle()) < 0 || !file.commit()) {
        error = QStringLiteral("Cannot save the private widget record");
        return false;
    }
    if (::fsync(dir) < 0) {
        // A failed acknowledgement must not leave a newly allowed version usable.
        ::unlinkat(dir, name.constData(), 0);
        error = QStringLiteral("Cannot synchronize the private widget record");
        return false;
    }
    return true;
}

} // namespace

QString ComponentStore::pluginDecision(const QString &id, const QString &digest,
                                       const QString &operation, QString &error) const
{
    const auto record = readRecord(paths_, recordName(id), error);
    if (!record)
        return error.isEmpty() ? QStringLiteral("ask") : QString();
    const auto decision = record->value(QStringLiteral("decision")).toString();
    const auto savedDigest = record->value(QStringLiteral("digest")).toString();
    if (record->size() != 5 || record->value(QStringLiteral("format")) != 1 || record->value(QStringLiteral("id")) != id
        || record->value(QStringLiteral("operation")) != operation
        || !Components::isFullSha256Digest(savedDigest) || !storedDecision(decision)) {
        error = QStringLiteral("The plugin permission record is invalid");
        return {};
    }
    return savedDigest == digest ? decision : QStringLiteral("ask");
}

bool ComponentStore::savePluginDecision(const QString &id, const QString &digest, const QString &operation,
                                        const QString &decision, QString &error) const
{
    if (decision == QStringLiteral("ask"))
        return eraseRecord(paths_, recordName(id), error);
    if (!storedDecision(decision)) {
        error = QStringLiteral("Only foreground permission and denial can be saved");
        return false;
    }
    return writeRecord(paths_, recordName(id), {
        {QStringLiteral("format"), 1}, {QStringLiteral("id"), id}, {QStringLiteral("digest"), digest},
        {QStringLiteral("operation"), operation}, {QStringLiteral("decision"), decision},
    }, error);
}

QString ComponentStore::manualArea(const QString &id, const QString &digest, QString &error) const
{
    const auto record = readRecord(paths_, recordName(id) + ".city", error);
    if (!record)
        return {};
    const auto savedDigest = record->value(QStringLiteral("digest")).toString();
    const auto label = record->value(QStringLiteral("city")).toString();
    if (record->size() != 4 || record->value(QStringLiteral("format")) != 1 || record->value(QStringLiteral("id")) != id
        || !Components::isFullSha256Digest(savedDigest) || !Components::isValidDeclarativeResolvedText(label)) {
        error = QStringLiteral("The saved city is invalid");
        return {};
    }
    return savedDigest == digest ? label : QString();
}

bool ComponentStore::saveManualArea(const QString &id, const QString &digest, const QString &label, QString &error) const
{
    const auto name = recordName(id) + ".city";
    if (label.isEmpty())
        return eraseRecord(paths_, name, error);
    if (!Components::isValidDeclarativeResolvedText(label)) {
        error = QStringLiteral("Enter a city or region of up to 128 characters");
        return false;
    }
    return writeRecord(paths_, name, {
        {QStringLiteral("format"), 1}, {QStringLiteral("id"), id}, {QStringLiteral("digest"), digest},
        {QStringLiteral("city"), label},
    }, error);
}

bool ComponentStore::forgetPluginState(const QString &id, QString &error) const
{
    const auto name = recordName(id);
    return eraseRecord(paths_, name, error) && eraseRecord(paths_, name + ".city", error);
}

} // namespace HyprShelld
