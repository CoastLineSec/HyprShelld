#include "share_pins.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

constexpr int maxPins = 256;
constexpr int maxBytes = 2 * 1024 * 1024;

bool clean(const QString &value)
{
    return value.isValidUtf16() && !value.contains(QChar::ReplacementCharacter)
        && std::none_of(value.cbegin(), value.cend(), [](QChar c) {
               return c.category() == QChar::Other_Control || c.category() == QChar::Other_Format
                   || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph;
           });
}

bool validLabel(const QString &label)
{
    return !label.isEmpty() && label.size() <= 160 && label.trimmed() == label && clean(label);
}

QString shareAddress(const QString &text)
{
    const auto url = Shares::smbAddress(text);
    return url.path().isEmpty() ? QString() : url.toString(QUrl::FullyEncoded);
}

QString readError()
{
    return SharePins::tr("Could not read the saved network shortcuts. Check share-pins.json and its permissions.");
}

bool load(const QString &path, QVariantList &items)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return errno == ENOENT;
    QFile file;
    if (!file.open(fd, QFile::ReadOnly, QFile::AutoCloseHandle)) {
        ::close(fd);
        return false;
    }
    struct stat info{};
    if (::fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_uid != ::geteuid()
        || info.st_nlink != 1 || (info.st_mode & 0077) || info.st_size <= 0 || info.st_size > maxBytes)
        return false;
    const auto bytes = file.read(maxBytes + 1);
    if (bytes.size() != info.st_size || file.error() != QFile::NoError)
        return false;
    const auto root = QJsonDocument::fromJson(bytes).object();
    if (root.size() != 2 || root.value("version") != 1 || !root.value("shares").isArray())
        return false;
    const auto shares = root.value("shares").toArray();
    if (shares.size() > maxPins)
        return false;
    QSet<QString> known;
    for (const auto &value : shares) {
        const auto row = value.toObject();
        const auto address = row.value("address").toString();
        const auto label = row.value("label").toString();
        if (row.size() != 2 || !validLabel(label) || address.isEmpty()
            || address != shareAddress(address) || known.contains(address))
            return false;
        items.append(row.toVariantMap());
        known.insert(address);
    }
    return true;
}

} // namespace

// Discovery, manual entry and sidebar shortcuts must refer to the same
// credential-free SMB endpoint, including the exact share name and port.
QUrl Shares::smbAddress(QString text)
{
    text = text.trimmed();
    if (text.isEmpty() || text.size() > 4096 || text.contains('\\') || !clean(text))
        return {};
    if (!text.contains("://"))
        text.prepend("smb://");
    QUrl url(text);
    if (!url.isValid() || url.scheme() != "smb" || url.host().isEmpty()
        || url.authority().contains('@') || url.hasFragment() || url.hasQuery() || url.port() == 0
        || url.path(QUrl::FullyEncoded).contains("%2F", Qt::CaseInsensitive))
        return {};
    auto path = url.path(QUrl::FullyDecoded);
    if (path.endsWith('/'))
        path.chop(1);
    if (!clean(path) || path.contains('\\') || path.indexOf('/', 1) >= 0
        || path == "/." || path == "/.." || path == "/")
        return {};
    url.setPath(path);
    return url.toEncoded().size() <= 4096 ? url : QUrl{};
}

SharePins::SharePins(QObject *parent, bool enabled) : QObject(parent)
{
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    if (QDir::isAbsolutePath(base))
        directory_ = base + "/hyprshelld/files";
    // Watch the directory so atomic replacement keeps subsequent edits visible.
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this] { reload(false); });
    setEnabled(enabled);
}

void SharePins::setEnabled(bool enabled)
{
    if (enabled_ == enabled)
        return;
    enabled_ = enabled;
    if (enabled) {
        refresh();
    } else {
        if (!watcher_.directories().isEmpty())
            watcher_.removePaths(watcher_.directories());
        publish({});
    }
}

bool SharePins::prepare()
{
    if (!enabled_)
        return false;
    const QFileInfo dir(directory_);
    if (directory_.isEmpty() || !QDir().mkpath(directory_, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)
        || dir.isSymLink() || !dir.isDir() || dir.ownerId() != ::geteuid()
        || (dir.permissions() & (QFile::WriteGroup | QFile::WriteOther)))
        return fail(readError());
    if (!watcher_.directories().contains(directory_))
        watcher_.addPath(directory_);
    return true;
}

void SharePins::publish(const QVariantList &items, const QString &error)
{
    const bool itemsDiffer = items_ != items;
    const bool errorDiffers = error_ != error;
    items_ = items;
    error_ = error;
    if (itemsDiffer)
        emit itemsChanged();
    if (errorDiffers)
        emit errorChanged();
}

bool SharePins::fail(const QString &message)
{
    publish(items_, message);
    return false;
}

void SharePins::refresh() { reload(true); }

void SharePins::reload(bool explicitRefresh)
{
    if (!prepare())
        return;
    QVariantList rows;
    if (!load(directory_ + "/share-pins.json", rows))
        publish({}, readError());
    else if (explicitRefresh || rows != items_ || error_ == readError())
        publish(rows);
}

QVariantMap SharePins::candidate(const QString &address) const
{
    const auto canonical = shareAddress(address);
    if (canonical.isEmpty())
        return {};
    const QUrl url(canonical);
    auto label = tr("%1 on %2").arg(url.fileName(QUrl::FullyDecoded), url.authority()).left(160);
    if (label.back().isHighSurrogate())
        label.chop(1);
    return {{"address", canonical}, {"label", label.trimmed()}};
}

bool SharePins::pin(const QString &address, const QString &label)
{
    return update(Action::Add, address, label);
}

bool SharePins::rename(const QString &address, const QString &label)
{
    return update(Action::Rename, address, label);
}

bool SharePins::remove(const QString &address)
{
    return update(Action::Remove, address);
}

bool SharePins::update(Action action, const QString &address, const QString &label)
{
    if (!prepare())
        return false;
    const auto key = shareAddress(address);
    const auto name = label.trimmed();
    if (key.isEmpty())
        return fail(tr("Enter an SMB share address without credentials."));
    if (action != Action::Remove && !validLabel(name))
        return fail(tr("Enter a shortcut name of up to 160 characters."));

    const auto path = directory_ + "/share-pins.json";
    QLockFile lock(path + ".lock");
    if (!lock.tryLock(200))
        return fail(tr("Could not lock network shortcuts. Try again."));
    // Merge against the latest state even if the other window's notification
    // has not reached our event loop yet.
    QVariantList rows;
    if (!load(path, rows))
        return fail(readError());
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const QVariant &row) {
        return row.toMap().value("address") == key;
    });
    if (action == Action::Add) {
        if (it != rows.end())
            return fail(tr("This share is already pinned."));
        if (rows.size() >= maxPins)
            return fail(tr("Remove a network shortcut to make space."));
        rows.append(QVariantMap{{"address", key}, {"label", name}});
    } else if (it == rows.end()) {
        return fail(tr("This shortcut was removed. Refresh and select another."));
    } else if (action == Action::Remove) {
        rows.erase(it);
    } else {
        *it = QVariantMap{{"address", key}, {"label", name}};
    }

    const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"shares", QJsonArray::fromVariantList(rows)}})
                           .toJson(QJsonDocument::Compact);
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (bytes.size() > maxBytes || !file.open(QFile::WriteOnly)
        || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.commit())
        return fail(tr("Could not save network shortcuts. Check permissions and available space."));
    lock.unlock();
    publish(rows);
    return true;
}

} // namespace HyprShelld
