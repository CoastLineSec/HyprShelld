#include "file_library.h"
#include "secret_paths.h"
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QLockFile>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrentRun>
#include <optional>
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

bool validLibrary(const QJsonObject &root)
{
    if (root.value("version").toInt() != 1 || (root.contains("remember") && !root.value("remember").isBool()))
        return false;
    for (const auto *kind : {"saved", "tag", "favorite", "recent"}) {
        if (!root.contains(kind))
            continue;
        const auto list = root.value(kind);
        if (!list.isArray() || list.toArray().size() > (QLatin1String(kind) == "recent" ? 64 : 1024))
            return false;
        for (const auto &entry : list.toArray()) {
            const auto item = entry.toObject();
            if (item.value("kind").toString() != kind || !validPath(item.value("path").toString())
                || !item.value("name").isString() || !item.value("label").isString())
                return false;
        }
    }
    return true;
}

constexpr qsizetype maxLibraryBytes = 2 * 1024 * 1024;

std::optional<QVariantMap> readLibrary(const QString &dir)
{
    QFile file(dir + "/library.json");
    const QFileInfo info(file);
    if (dir.isEmpty() || QFileInfo(dir).isSymLink() || info.isSymLink())
        return std::nullopt;
    if (!info.exists())
        return QVariantMap{};
    if (!info.isFile() || info.ownerId() != ::geteuid() || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const auto bytes = file.read(maxLibraryBytes + 1);
    if (!file.atEnd() || file.error() != QFile::NoError || bytes.size() > maxLibraryBytes)
        return std::nullopt;
    const auto object = QJsonDocument::fromJson(bytes).object();
    if (!validLibrary(object))
        return std::nullopt;
    return object.toVariantMap();
}

struct SearchFilter {
    QString type;
    QDate from;
    QDate through;

    bool active() const { return type != "any" || from.isValid() || through.isValid(); }

    bool matches(const QFileInfo &info, const QMimeDatabase &database) const
    {
        if (from.isValid() || through.isValid()) {
            const auto modified = info.lastModified().date();
            if (!modified.isValid() || (from.isValid() && modified < from)
                || (through.isValid() && modified > through))
                return false;
        }
        if (type == "any")
            return true;
        if (info.isDir() || type == "folder")
            return info.isDir() && type == "folder";
        const auto mime = database.mimeTypeForFile(info.fileName(), QMimeDatabase::MatchExtension).name();
        if (type == "document")
            return mime.startsWith("text/") || mime == "application/pdf" || mime == "application/rtf"
                || mime == "application/msword" || mime == "application/vnd.ms-excel"
                || mime == "application/vnd.ms-powerpoint" || mime.startsWith("application/vnd.oasis.opendocument.")
                || mime.startsWith("application/vnd.openxmlformats-officedocument.");
        if (type == "archive")
            return mime.endsWith("-tar") || mime.endsWith("zip") || mime.endsWith("archive")
                || mime == "application/x-xz" || mime == "application/zstd" || mime == "application/vnd.rar"
                || mime == "application/x-7z-compressed";
        return mime.startsWith(type + '/');
    }
};

std::optional<SearchFilter> parseFilter(const QVariantMap &filters)
{
    for (auto it = filters.cbegin(); it != filters.cend(); ++it) {
        if ((it.key() != "type" && it.key() != "date" && it.key() != "from" && it.key() != "through")
            || it.value().typeId() != QMetaType::QString)
            return {};
    }
    SearchFilter filter;
    filter.type = filters.value("type", "any").toString();
    static const QStringList types{"any", "folder", "image", "video", "audio", "document", "archive"};
    if (!types.contains(filter.type))
        return {};
    const auto date = filters.value("date", "any").toString();
    if (date == "custom") {
        const auto from = filters.value("from").toString();
        const auto through = filters.value("through").toString();
        filter.from = QDate::fromString(from, Qt::ISODate);
        filter.through = QDate::fromString(through, Qt::ISODate);
        if ((from.isEmpty() && through.isEmpty()) || filter.from.toString(Qt::ISODate) != from
            || filter.through.toString(Qt::ISODate) != through
            || (filter.from.isValid() && filter.through.isValid() && filter.from > filter.through))
            return {};
    } else {
        if (filters.contains("from") || filters.contains("through"))
            return {};
        if (date != "any") {
            static const QMap<QString, int> days{{"today", 1}, {"week", 7}, {"month", 30}, {"year", 365}};
            if (!days.contains(date))
                return {};
            filter.through = QDate::currentDate();
            filter.from = filter.through.addDays(1 - days.value(date));
        }
    }
    return filter;
}

struct Results {
    QVariantList items;
    QString message;
};

Results scan(const QString &folder, const QString &needle, const SearchFilter &filter,
             const std::shared_ptr<std::atomic_bool> &stop)
{
    Results out;
    const SecretPaths::Snapshot privatePaths;
    if (!validPath(folder) || privatePaths.protects(folder) || !QFileInfo(folder).isDir() || !QFileInfo(folder).isReadable()) {
        out.message = FileLibrary::tr("This folder is unavailable.");
        return out;
    }
    const QMimeDatabase database;
    QStringList pending{folder};
    int visited = 0;
    while (!pending.empty() && !*stop) {
        const auto dir = pending.takeLast();
        const auto resolved = QDir(dir).canonicalPath();
        if (resolved.isEmpty() || privatePaths.excludes(resolved))
            continue;
        QDirIterator entries(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        while (!*stop && entries.hasNext()) {
            const auto path = entries.next();
            const auto info = entries.fileInfo();
            if (info.isDir() && privatePaths.excludes(QDir(resolved).filePath(info.fileName())))
                continue;
            if (info.isDir() && info.isReadable())
                pending.append(path);
            if ((info.isFile() || info.isDir()) && info.fileName().contains(needle, Qt::CaseInsensitive)
                && filter.matches(info, database))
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
    valid_ = false;
    if (enabled) {
        const auto data = readLibrary(directory());
        valid_ = data.has_value();
        if (data)
            state_ = *data;
        if (!valid_)
            message_ = tr("The saved library is unavailable. Its contents were preserved.");
    }
    emit libraryChanged();
    emit changed();
}

QObject *FileLibrary::createPane(QObject *owner)
{
    // Searches have independent cancellation and results. Only the saved
    // library is shared, so one window cannot replace another's selection.
    auto *pane = new FileLibrary(owner);
    pane->synchronize(*this);
    connect(this, &FileLibrary::libraryChanged, pane, [this, pane] { pane->synchronize(*this); });
    connect(pane, &FileLibrary::libraryChanged, this, [this, pane] {
        synchronize(*pane);
        emit libraryChanged();
    });
    return pane;
}

void FileLibrary::synchronize(const FileLibrary &source)
{
    const bool listChanged = state_.value(scope_) != source.state_.value(scope_) || valid_ != source.valid_;
    enabled_ = source.enabled_;
    valid_ = source.valid_;
    state_ = source.state_;
    if (!enabled_)
        cancel();
    else if (listChanged && !scope_.isEmpty() && scope_ != "search")
        find(scope_, {}, needle_);
    else
        emit changed();
}

bool FileLibrary::store(const QVariantMap &updated)
{
    auto next = updated;
    next["version"] = 1;
    const auto bytes = QJsonDocument::fromVariant(next).toJson(QJsonDocument::Compact);
    const auto dir = directory();
    QLockFile lock(dir + "/library.lock");
    const auto failed = [this] {
        message_ = tr("Could not save the library. Check permissions and available space.");
        emit changed();
        return false;
    };
    if (!enabled_ || !valid_ || bytes.size() > maxLibraryBytes || dir.isEmpty()
        || !QDir().mkpath(dir) || QFileInfo(dir).isSymLink() || QFileInfo(dir).ownerId() != ::geteuid()
        || !lock.tryLock())
        return failed();
    // A second session may have stopped recording history since our last read.
    const auto current = readLibrary(dir);
    if (!current || *current != state_) {
        valid_ = current.has_value();
        state_ = current.value_or(QVariantMap{});
        if (!scope_.isEmpty() && scope_ != "search")
            find(scope_, {}, needle_);
        message_ = valid_ ? tr("The library changed elsewhere. Review it and try again.")
                          : tr("The saved library is unavailable. Its contents were preserved.");
        emit libraryChanged();
        emit changed();
        return false;
    }
    QSaveFile file(dir + "/library.json");
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.commit())
        return failed();
    lock.unlock();
    state_ = next;
    message_.clear();
    emit libraryChanged();
    emit changed();
    return true;
}

bool FileLibrary::save(const QString &kind, const QString &path, const QString &label, const QVariantMap &filters)
{
    const auto text = label.trimmed();
    if (!enabled_ || !validPath(path) || SecretPaths::protectedPath(path) || text.size() > 160
        || (kind == "tag" && text.isEmpty()) || (kind != "saved" && !filters.isEmpty())
        || (kind != "favorite" && kind != "tag" && kind != "saved" && !(kind == "recent" && remember())))
        return false;
    auto entry = record(kind, path, text);
    if (kind == "saved") {
        const auto filter = parseFilter(filters);
        if (!filter) {
            message_ = tr("Check the file type and enter valid dates in YYYY-MM-DD order, earliest first.");
            emit changed();
            return false;
        }
        if (filter->active())
            entry["filters"] = filters;
        else if (text.isEmpty())
            return false;
    }
    auto list = state_.value(kind).toList();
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
    scope_.clear();
    needle_.clear();
    results_.clear();
    message_.clear();
    emit changed();
}

void FileLibrary::find(const QString &kind, const QString &folder, const QString &text, const QVariantMap &filters)
{
    const auto requested = kind;
    const auto needle = text.trimmed().left(160);
    cancel();
    if (!enabled_)
        return;
    scope_ = requested;
    needle_ = needle;
    if (requested != "search") {
        if (!valid_) {
            message_ = tr("The saved library is unavailable. Its contents were preserved.");
            emit changed();
            return;
        }
        if (!filters.isEmpty())
            return;
        const auto list = state_.value(requested).toList();
        const SecretPaths::Snapshot privatePaths;
        for (const auto &entry : list) {
            const auto data = entry.toMap();
            if (requested == "saved" && data.contains("filters")) {
                const auto saved = data.value("filters");
                if (saved.typeId() != QMetaType::QVariantMap || !parseFilter(saved.toMap())) {
                    message_ = tr("Some saved searches have invalid filters and were skipped.");
                    continue;
                }
            }
            const auto path = data.value("path").toString();
            if (validPath(path) && !privatePaths.protects(path) && (data.value("label").toString().contains(needle, Qt::CaseInsensitive)
                || data.value("name").toString().contains(needle, Qt::CaseInsensitive)))
                results_.append(entry);
        }
        emit changed();
        return;
    }
    const auto filter = parseFilter(filters);
    if (!filter) {
        message_ = tr("Check the file type and enter valid dates in YYYY-MM-DD order, earliest first.");
        emit changed();
        return;
    }
    if (needle.isEmpty() && !filter->active())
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
    job->setFuture(QtConcurrent::run(scan, folder, needle, *filter, stop_));
    emit changed();
}
} // namespace HyprShelld
