#include "file_library.h"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrentRun>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
QString directory()
{
    const auto root = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return root.startsWith('/') ? root + "/hyprshelld/files" : QString{};
}

bool validPath(const QString &path)
{
    return path.startsWith('/') && !path.contains(QChar::Null) && path == QDir::cleanPath(path);
}

QVariantMap record(const QString &kind, const QString &path, const QString &label)
{
    return {{"kind", kind}, {"path", path}, {"name", path == "/" ? "/" : QFileInfo(path).fileName()}, {"label", label}};
}

struct Results {
    QVariantList items;
    QString message;
};

Results scan(const QString &folder, const QString &needle, const std::shared_ptr<std::atomic_bool> &stop)
{
    Results out;
    if (!validPath(folder) || !QFileInfo(folder).isDir() || !QFileInfo(folder).isReadable()) {
        out.message = FileLibrary::tr("This folder is unavailable.");
        return out;
    }
    QStringList pending{folder};
    int visited = 0;
    while (!pending.empty() && !*stop) {
        const auto dir = pending.takeLast();
        QDirIterator entries(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        while (!*stop && entries.hasNext()) {
            const auto path = entries.next();
            const auto info = entries.fileInfo();
            if (info.isDir() && info.isReadable())
                pending.append(path);
            if ((info.isFile() || info.isDir()) && info.fileName().contains(needle, Qt::CaseInsensitive))
                out.items.append(record("result", path, {}));
            if (++visited >= 100000 || out.items.size() >= 500) {
                out.message = FileLibrary::tr("Showing partial results. Search a smaller folder or refine your query.");
                return out;
            }
        }
    }
    return out;
}
}

FileLibrary::FileLibrary(QObject *parent) : QObject(parent) {}
FileLibrary::~FileLibrary() { if (stop_) *stop_ = true; }

void FileLibrary::setEnabled(bool enabled)
{
    if (enabled == enabled_)
        return;
    enabled_ = enabled;
    cancel();
    state_.clear();
    if (enabled) {
        QFile file(directory() + "/library.json");
        valid_ = !directory().isEmpty() && !file.exists();
        if (!directory().isEmpty() && !QFileInfo(file).isSymLink() && file.open(QIODevice::ReadOnly)
            && file.size() <= 2097152) {
            state_ = QJsonDocument::fromJson(file.readAll()).toVariant().toMap();
            valid_ = state_.value("version").toInt() == 1;
        }
        if (!valid_)
            message_ = tr("The saved library is unavailable. Its contents were preserved.");
    }
    emit changed();
}

bool FileLibrary::store(const QVariantMap &updated)
{
    auto next = updated;
    next["version"] = 1;
    const auto bytes = QJsonDocument::fromVariant(next).toJson(QJsonDocument::Compact);
    const auto dir = directory();
    QSaveFile file(dir + "/library.json");
    if (!enabled_ || !valid_ || bytes.size() > 2097152 || dir.isEmpty()
        || !QDir().mkpath(dir) || QFileInfo(dir).isSymLink() || QFileInfo(dir).ownerId() != ::geteuid()
        || !file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.commit()) {
        message_ = tr("Could not save the library. Check permissions and available space.");
        emit changed();
        return false;
    }
    state_ = next;
    message_.clear();
    emit changed();
    return true;
}

bool FileLibrary::save(const QString &kind, const QString &path, const QString &label)
{
    const auto text = label.trimmed();
    if (!enabled_ || !validPath(path) || text.size() > 160
        || ((kind == "tag" || kind == "saved") && text.isEmpty())
        || (kind != "favorite" && kind != "tag" && kind != "saved" && !(kind == "recent" && remember())))
        return false;
    auto list = state_.value(kind).toList();
    const auto entry = record(kind, path, text);
    list.removeAll(entry);
    list.prepend(entry);
    if (kind == "recent")
        list.resize(qMin<qsizetype>(64, list.size()));
    if (list.size() > 1024) {
        message_ = tr("Remove a saved item to make space.");
        emit changed();
        return false;
    }
    auto next = state_;
    next[kind] = list;
    return store(next);
}

void FileLibrary::remove(const QVariantMap &entry)
{
    const auto kind = entry.value("kind").toString();
    auto list = state_.value(kind).toList();
    if (!list.removeAll(entry))
        return;
    auto next = state_;
    next[kind] = list;
    if (store(next)) {
        results_.removeAll(entry);
        emit changed();
    }
}

void FileLibrary::opened(const QString &path)
{
    if (enabled_ && remember() && validPath(path) && !path.contains("/.") && path.startsWith(QDir::homePath() + '/'))
        save("recent", path);
}

void FileLibrary::history(bool remember, bool clear)
{
    auto next = state_;
    next["remember"] = remember;
    if (clear)
        next.remove("recent");
    if (store(next) && clear)
        cancel();
}

void FileLibrary::cancel()
{
    if (stop_)
        *stop_ = true;
    stop_.reset();
    results_.clear();
    message_.clear();
    emit changed();
}

void FileLibrary::find(const QString &kind, const QString &folder, const QString &text)
{
    cancel();
    const auto needle = text.trimmed().left(160);
    if (!enabled_)
        return;
    if (kind != "search") {
        const auto list = state_.value(kind).toList();
        for (const auto &entry : list) {
            const auto data = entry.toMap();
            if (validPath(data.value("path").toString()) && (data.value("label").toString().contains(needle, Qt::CaseInsensitive)
                || data.value("name").toString().contains(needle, Qt::CaseInsensitive)))
                results_.append(entry);
        }
        emit changed();
        return;
    }
    if (needle.isEmpty())
        return;
    auto *job = new QFutureWatcher<Results>(this);
    stop_ = std::make_shared<std::atomic_bool>(false);
    connect(job, &QFutureWatcher<Results>::finished, this, [this, job, ticket = stop_] {
        job->deleteLater();
        if (ticket != stop_)
            return;
        results_ = job->result().items;
        message_ = job->result().message;
        stop_.reset();
        emit changed();
    });
    job->setFuture(QtConcurrent::run(scan, folder, needle, stop_));
    emit changed();
}
} // namespace HyprShelld
