#include "store.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QSysInfo>
#include <QUuid>

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld::Clock {
namespace {

constexpr qint64 maxDuration = 359999000; // 99:59:59
constexpr qint64 maxTimestamp = 253402300799999; // End of year 9999 in milliseconds
constexpr int maxTimers = 64;
constexpr int maxBytes = 128 * 1024;
constexpr auto fileName = "timers.json";

bool validLabel(const QString &label)
{
    return label.size() <= 80 && label.isValidUtf16() &&
           std::none_of(label.cbegin(), label.cend(), [](QChar c) {
               return c.category() == QChar::Other_Control || c == QChar::LineSeparator ||
                      c == QChar::ParagraphSeparator;
           });
}

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool privateDirectory(const QString &directory)
{
    if (!QDir::isAbsolutePath(directory))
        return false;
    const auto path = QFile::encodeName(directory);
    struct stat status{};
    if (::lstat(path.constData(), &status) != 0) {
        if (errno != ENOENT || !QDir().mkpath(QFileInfo(directory).absolutePath()) ||
            ::mkdir(path.constData(), 0700) != 0 || ::lstat(path.constData(), &status) != 0)
            return false;
    }
    return S_ISDIR(status.st_mode) && status.st_uid == geteuid() && !(status.st_mode & 0077);
}

bool privateFile(const QString &name, bool &exists)
{
    struct stat status{};
    exists = ::lstat(QFile::encodeName(name).constData(), &status) == 0;
    if (!exists)
        return errno == ENOENT;
    return S_ISREG(status.st_mode) && status.st_nlink == 1 && status.st_uid == geteuid() &&
           !(status.st_mode & 0077) && status.st_size <= maxBytes;
}

} // namespace

Store::Time Store::systemTime()
{
    static const QString bootId = QString::fromLatin1(QSysInfo::bootUniqueId());
    timespec boot{};
    if (bootId.isEmpty() || clock_gettime(CLOCK_BOOTTIME, &boot) != 0)
        return {QDateTime::currentMSecsSinceEpoch(), 0, {}};
    return {QDateTime::currentMSecsSinceEpoch(), boot.tv_sec * 1000LL + boot.tv_nsec / 1000000, bootId};
}

Store::Store(const QString &directory, Now now)
    : directory_(QDir::cleanPath(directory)), now_(std::move(now)), checkpoint_(now_()), loaded_(load())
{
    if (!loaded_) {
        timers_.clear();
        error_ = QStringLiteral("Cannot read saved timers. Check the Clock data and permissions, then restart Clock.");
    }
}

QVariantMap Store::Timer::fields(qint64 elapsed) const
{
    const auto left = status == "running" ? std::max<qint64>(0, remainingMs - elapsed) : remainingMs;
    return {{"id", id}, {"label", label}, {"durationMs", durationMs}, {"remainingMs", left},
            {"status", status}, {"pending", pending}};
}

bool Store::load()
{
    QFile file(QDir(directory_).filePath(fileName));
    bool exists;
    if (!privateDirectory(directory_) || !privateFile(file.fileName(), exists))
        return false;
    if (!exists)
        return true;
    if (!file.open(QFile::ReadOnly))
        return false;
    const auto document = QJsonDocument::fromJson(file.read(maxBytes + 1)).object();
    const auto timers = document.value("timers");
    if (document.size() != 5 || document.value("version").toInteger() != 1 || !timers.isArray() ||
        timers.toArray().size() > maxTimers || !document.value("bootId").isString())
        return false;
    checkpoint_ = {document.value("utcMs").toInteger(-1), document.value("bootMs").toInteger(-1),
                   document.value("bootId").toString()};
    if (checkpoint_.utcMs < 0 || checkpoint_.utcMs > maxTimestamp || checkpoint_.bootMs < 0 ||
        checkpoint_.bootMs > maxTimestamp || checkpoint_.bootId.size() > 128)
        return false;

    QSet<QString> ids;
    for (const auto &entry : timers.toArray()) {
        const auto row = entry.toObject();
        Timer timer{row.value("id").toString(), row.value("label").toString(),
                    row.value("durationMs").toInteger(-1), row.value("remainingMs").toInteger(-1),
                    row.value("status").toString(), row.value("pending").toBool()};
        const auto uuid = QUuid::fromString(timer.id);
        const bool finished = timer.status == "finished";
        if (row.size() != 6 || !row.value("label").isString() || !row.value("pending").isBool() ||
            uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != timer.id || ids.contains(timer.id) ||
            !validLabel(timer.label) || timer.durationMs < 1000 || timer.durationMs > maxDuration ||
            timer.remainingMs < 0 || timer.remainingMs > timer.durationMs ||
            (!finished && timer.status != "running" && timer.status != "paused") ||
            finished != (timer.remainingMs == 0) || (!finished && timer.pending))
            return false;
        ids.insert(timer.id);
        timers_.append(timer);
    }
    return true;
}

bool Store::save(const QList<Timer> &timers, const Time &time) const
{
    QSaveFile file(QDir(directory_).filePath(fileName));
    bool exists;
    if (!privateDirectory(directory_) || !privateFile(file.fileName(), exists))
        return false;
    QJsonArray rows;
    for (const Timer &timer : timers)
        rows.append(QJsonObject::fromVariantMap(timer.fields(0)));
    const QJsonObject data{{"version", 1}, {"bootId", time.bootId}, {"bootMs", time.bootMs},
                           {"utcMs", time.utcMs}, {"timers", rows}};
    const auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
    return bytes.size() <= maxBytes && file.open(QFile::WriteOnly) &&
           file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
           file.write(bytes) == bytes.size() && file.commit();
}

bool Store::commit(QList<Timer> timers, const Time &time)
{
    if (!save(timers, time)) {
        error_ = QStringLiteral("Could not save timers. Check available space and Clock data permissions.");
        return false;
    }
    error_.clear();
    timers_ = std::move(timers);
    checkpoint_ = time;
    return true;
}

qint64 Store::elapsed(const Time &time) const
{
    // Boot time includes suspend and ignores wall-clock adjustments. UTC bridges a reboot.
    if (!time.bootId.isEmpty() && time.bootId == checkpoint_.bootId)
        return std::max<qint64>(0, time.bootMs - checkpoint_.bootMs);
    return std::max<qint64>(0, time.utcMs - checkpoint_.utcMs);
}

QList<Store::Timer> Store::advance(qint64 elapsed) const
{
    auto next = timers_;
    for (auto &timer : next) {
        if (timer.status != "running")
            continue;
        timer.remainingMs = std::max<qint64>(0, timer.remainingMs - elapsed);
        if (!timer.remainingMs) {
            timer.status = "finished";
            timer.pending = true;
        }
    }
    return next;
}

bool Store::tick()
{
    if (!loaded_ || timers_.isEmpty())
        return false;
    const auto time = now_();
    const auto delta = elapsed(time);
    // Re-anchor the UTC fallback after a clock adjustment, without writing on every tick.
    const bool rebase = time.bootId != checkpoint_.bootId ||
                        qAbs((time.utcMs - checkpoint_.utcMs) - delta) > 2000;
    for (const Timer &timer : std::as_const(timers_)) {
        if (timer.status == "running" && (rebase || timer.remainingMs <= delta)) {
            const auto priorError = error_;
            return commit(advance(delta), time) || error_ != priorError;
        }
    }
    return false;
}

QVariantMap Store::snapshot(const Time &time, const QString &error) const
{
    QVariantList list;
    const auto delta = elapsed(time);
    for (const Timer &timer : timers_)
        list.append(timer.fields(delta));
    QVariantMap result{{"timers", list}};
    if (!error.isEmpty() || !error_.isEmpty())
        result.insert("error", error.isEmpty() ? error_ : error);
    return result;
}

QVariantMap Store::request(const QVariantMap &action)
{
    const auto time = now_();
    const auto name = action.value("action").toString();
    if (!loaded_ || name == "read")
        return snapshot(time);
    auto next = advance(elapsed(time));
    if (name == "start") {
        const auto duration = QJsonValue::fromVariant(action.value("durationMs")).toInteger(-1);
        const auto label = action.value("label", QString());
        if (duration < 1000 || duration > maxDuration)
            return snapshot(time, "Choose a duration between one second and 99:59:59.");
        if (label.typeId() != QMetaType::QString || !validLabel(label.toString()))
            return snapshot(time, "Use a single-line timer label of at most 80 characters.");
        if (next.size() >= maxTimers)
            return snapshot(time, "Remove an existing timer before adding another.");
        next.append({newId(), label.toString().trimmed(), duration, duration, "running", false});
    } else {
        const auto id = action.value("id").toString();
        const auto row = std::find_if(next.begin(), next.end(), [&](const Timer &item) { return item.id == id; });
        if (row == next.end())
            return snapshot(time, "This timer no longer exists.");
        if (name == "pause" && row->status == "running")
            row->status = "paused";
        else if (name == "resume" && row->status == "paused")
            row->status = "running";
        else if (name == "restart")
            *row = {newId(), row->label, row->durationMs, row->durationMs, "running", false};
        else if (name == "remove" || (name == "dismiss" && row->status == "finished"))
            next.erase(row);
        else if (name == "delivered" && row->status == "finished")
            row->pending = false;
        else
            return snapshot(time, "That action is unavailable for this timer.");
    }
    commit(std::move(next), time);
    return snapshot(time);
}

} // namespace HyprShelld::Clock
