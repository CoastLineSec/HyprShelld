#include "transfer_queue.h"
#include "secret_paths.h"
#include "transfer_engine.h"

#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
using Job = QVariantMap;
constexpr qsizetype maxJobs = 64;
constexpr qsizetype historyLimit = 12;
constexpr qsizetype maxJournal = 4 * 1024 * 1024;
constexpr qsizetype maxPlan = 24 * 1024 * 1024;

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString storage()
{
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return QDir::isAbsolutePath(base) ? base + "/hyprshelld/files/transfers" : QString();
}

QString storageError()
{
    return TransferQueue::tr("The private transfer history is unavailable. Check permissions and free space, then reopen Files.");
}

QString workerError()
{
    return TransferQueue::tr("The transfer service did not start. Check Filesd and try again.");
}

bool complete(const QString &status)
{
    return status == "done" || status == "cancelled" || status == "retained";
}

bool runnable(const QString &status)
{
    return status == "queued" || status == "running";
}

bool actionRequired(const QString &status)
{
    return status == "error" || status == "conflict" || status == "interrupted" || status == "retained";
}

bool validDescription(const QVariantMap &entry)
{
    const auto path = entry.value("path").toString();
    return path.startsWith('/') && QDir::cleanPath(path) == path && !path.contains(QChar::Null)
        && !entry.value("identity").toString().isEmpty();
}

QByteArray encoded(const QVariant &value)
{
    return QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact);
}

QString digest(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool privateFile(const struct stat &info)
{
    return S_ISREG(info.st_mode) && info.st_uid == ::geteuid()
        && info.st_nlink == 1 && !(info.st_mode & 0077);
}

// The immutable list of inputs can be large. Only the small cursor, current
// item and receipt change while a job runs. Neither is shared over D-Bus.
class Journal {
public:
    const QString dir = storage();
    QLockFile lock{dir + "/queue.lock"};
    QVariantList rows;

    enum class Directory { Ready, Missing, Error };

    Directory openDirectory(bool create = false)
    {
        if (dir.isEmpty())
            return Directory::Error;
        if (create && !QDir().mkpath(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
            return Directory::Error;
        fd = ::open(QFile::encodeName(dir).constData(), O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
        if (fd < 0)
            return errno == ENOENT ? Directory::Missing : Directory::Error;
        struct stat info{};
        if (::fstat(fd, &info) != 0 || info.st_uid != ::geteuid() || (info.st_mode & 0077))
            return Directory::Error;
        return Directory::Ready;
    }

    bool open(bool create = false, int waitMs = 500)
    {
        if (fd < 0 && openDirectory(create) != Directory::Ready)
            return false;
        lock.setStaleLockTime(0);
        if (!lock.tryLock(waitMs))
            return false;
        bool absent = false;
        const auto data = read("queue.json", maxJournal, &absent);
        if (data.isEmpty())
            return absent;
        const auto root = QJsonDocument::fromJson(data).toVariant().toMap();
        if (root.value("version") != 1 || root.value("jobs").typeId() != QMetaType::QVariantList)
            return false;
        rows = root.value("jobs").toList();
        if (rows.size() > maxJobs)
            return false;
        QSet<QString> seen;
        for (const auto &row : std::as_const(rows)) {
            const auto job = row.toMap();
            const auto id = job.value("id").toString();
            const auto state = job.value("status").toString();
            const int total = job.value("total").toInt();
            const int completed = job.value("completed").toInt();
            if (QUuid(id).isNull() || QUuid(id).toString(QUuid::WithoutBraces) != id || seen.contains(id)
                || (!runnable(state) && !complete(state) && !actionRequired(state))
                || total < 1 || total > Transfers::MaxItems || completed < 0 || completed > total
                || (!complete(state) && completed == total))
                return false;
            seen.insert(id);
        }
        return true;
    }

    ~Journal()
    {
        if (fd >= 0)
            ::close(fd);
    }

    QByteArray read(const QString &name, qsizetype limit, bool *absent = nullptr) const
    {
        const int fileFd = ::openat(fd, QFile::encodeName(name).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        if (fileFd < 0) {
            if (absent)
                *absent = errno == ENOENT;
            return {};
        }
        QFile file;
        if (!file.open(fileFd, QFile::ReadOnly, QFileDevice::AutoCloseHandle)) {
            ::close(fileFd);
            return {};
        }
        struct stat info{};
        if (::fstat(fileFd, &info) != 0 || !privateFile(info) || info.st_size <= 0 || info.st_size > limit) {
            return {};
        }
        const auto bytes = file.read(limit + 1);
        if (bytes.size() != info.st_size || file.error() != QFile::NoError) {
            return {};
        }
        return bytes;
    }

    bool write(const QString &name, const QByteArray &bytes, qsizetype limit) const
    {
        if (bytes.isEmpty() || bytes.size() > limit)
            return false;
        struct stat info{};
        const int result = ::fstatat(fd, QFile::encodeName(name).constData(), &info, AT_SYMLINK_NOFOLLOW);
        if (result == 0 ? !privateFile(info) : errno != ENOENT)
            return false;
        QSaveFile file(QStringLiteral("/proc/self/fd/%1/%2").arg(fd).arg(name));
        file.setDirectWriteFallback(false);
        return file.open(QFile::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            && file.write(bytes) == bytes.size() && file.flush() && !::fsync(file.handle())
            && file.commit() && !::fsync(fd);
    }

    int find(const QString &id) const
    {
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i].toMap().value("id") == id)
                return i;
        return -1;
    }

    bool save()
    {
        int history = 0;
        QStringList completedPlans;
        for (int i = rows.size() - 1; i >= 0; --i) {
            const auto job = rows[i].toMap();
            const auto status = job.value("status").toString();
            if (complete(status))
                completedPlans.append(job.value("id").toString() + ".plan");
            if ((status == "done" || status == "cancelled") && ++history > historyLimit)
                rows.removeAt(i);
        }
        if (!write("queue.json", encoded(Job{{"version", 1}, {"jobs", rows}}), maxJournal))
            return false;
        // Plans have no value after the final receipt is durable.
        for (const auto &name : std::as_const(completedPlans))
            ::unlinkat(fd, QFile::encodeName(name).constData(), 0);
        return true;
    }
private:
    int fd = -1;
};

QString planName(const Job &job)
{
    return job.value("id").toString() + ".plan";
}

QVariantMap makeTask(const Job &job, const QVariantMap &item, const QVariantMap &destination)
{
    return {{"operation", job.value("operation")}, {"source", item.value("source")},
            {"name", item.value("name")}, {"destination", destination},
            {"token", job.value("token")}, {"decision", job.value("decision", "ask")},
            {"conflictIdentity", job.value("conflictIdentity")}};
}

void clearDecision(Job &job)
{
    for (const auto *key : {"decision", "conflictIdentity", "existing", "canReplace", "token", "checkpoint"})
        job.remove(key);
}

void advance(Job &job, const QVariantMap &result)
{
    auto status = result.value("status").toString();
    const bool cancelling = job.take("cancelling").toBool();
    job["message"] = result.value("message").toString();
    job["output"] = result.value("output").toString();
    const auto decision = job.value("decision").toString();
    // A short receipt allows a reversible group to be undone in the current session.
    // Never offer undo for replacement, partial success or a stale input.
    if (status == "done" && decision != "replace" && !job.value("irreversible").toBool()) {
        auto outputs = job.value("outputs").toList();
        const auto path = job.value("output").toString();
        const auto source = job.value("source").toString();
        const auto output = Transfers::describeForUndo(path);
        auto names = job.value("originalNames").toStringList();
        if (job.contains("originalFolder"))
            names.append(QFileInfo(source).fileName());
        outputs.append(output);
        if (output.isEmpty() || path == source || encoded(outputs).size() > 16384
            || encoded(names).size() > 4096) {
            job["irreversible"] = true;
            job.remove("outputs");
            job.remove("originalNames");
        } else {
            job["outputs"] = outputs;
            job["originalNames"] = names;
        }
    }
    clearDecision(job);
    if (status == "conflict") {
        job["existing"] = result.value("existing").toMap();
        job["conflictIdentity"] = result.value("conflictIdentity");
        job["canReplace"] = result.value("canReplace").toBool();
        const auto remaining = job.value("remaining").toString();
        if (!remaining.isEmpty() && decision.isEmpty() && (remaining != "replace" || job.value("canReplace").toBool())) {
            job["decision"] = remaining;
            status = "queued";
        } else {
            job.remove("remaining");
        }
    } else if (status == "done" || status == "retained" || status == "skipped") {
        const int completed = job.value("completed").toInt() + 1;
        const int total = job.value("total").toInt();
        if (status == "skipped")
            job["skipped"] = job.value("skipped").toInt() + 1;
        if (status == "retained" && !job.contains("warning"))
            job["warning"] = job.value("message");
        job["completed"] = completed;
        job["progress"] = double(completed) / total;
        status = completed == total ? "done" : "queued";
    }
    if (cancelling && status != "done")
        status = "cancelled";
    if (job.contains("warning") && complete(status)) {
        status = "retained";
        job["message"] = job.value("warning");
    }
    job["status"] = status;
}

// Filesd is the only writer of the running cursor. Files can request
// cancellation concurrently, so read the command back under the queue lock.
bool updateCurrent(const Job &current, const std::function<void(Job &)> &change)
{
    Journal journal;
    if (!journal.open())
        return false;
    const int index = journal.find(current.value("id").toString());
    if (index < 0)
        return false;
    auto job = journal.rows[index].toMap();
    if (job.value("status") != "running" || job.value("token") != current.value("token"))
        return false;
    change(job);
    journal.rows[index] = job;
    return journal.save();
}

struct Plan {
    QString id;
    QVariantList items;
    QVariantMap destination;
    QSet<QString> reservedNames;
    bool load(const Journal &journal, const Job &job)
    {
        const auto requested = job.value("id").toString();
        if (id == requested)
            return true;
        id.clear();
        const auto bytes = journal.read(planName(job), maxPlan);
        if (bytes.isEmpty() || digest(bytes) != job.value("digest").toString())
            return false;
        const auto plan = QJsonDocument::fromJson(bytes).toVariant().toMap();
        items = plan.value("items").toList();
        destination = plan.value("destination").toMap();
        if (items.size() != job.value("total").toInt() || !validDescription(destination)
            || plan.value("operation") != job.value("operation") || plan.value("id") != requested)
            return false;
        // A Keep both suffix must never claim a later item's planned name.
        // Otherwise Replace remaining could erase a result of this very move.
        reservedNames.clear();
        for (const auto &item : std::as_const(items))
            reservedNames.insert(item.toMap().value("name").toString().toCaseFolded());
        id = requested;
        return true;
    }
};
} // namespace

int runTransferWorker()
{
    QLockFile worker(storage() + "/worker.lock");
    worker.setStaleLockTime(0);
    Plan plan;
    for (;;) {
        Job current;
        QVariantMap task;
        {
            Journal journal;
            if (!worker.isLocked()) {
                // A drive-only activation may have no local queue yet. A
                // duplicate wake must not contend with the active writer.
                const auto dir = journal.openDirectory();
                if (dir != Journal::Directory::Ready)
                    return dir == Journal::Directory::Missing ? 0 : 1;
                if (!worker.tryLock())
                    return worker.error() == QLockFile::LockFailedError ? 0 : 1;
            }
            if (!journal.open())
                return 1;

            const auto next = std::find_if(journal.rows.cbegin(), journal.rows.cend(), [](const auto &row) {
                return runnable(row.toMap().value("status").toString());
            });
            if (next == journal.rows.cend()) {
                // Enqueue holds the same lock. After this point a new item
                // must arrange its own wake-up, even while Filesd is exiting.
                worker.unlock();
                return 0;
            }
            const int index = next - journal.rows.cbegin();
            current = next->toMap();
            const bool interrupted = current.value("status") == "running";
            if (!plan.load(journal, current)) {
                current["status"] = "error";
                current["message"] = TransferQueue::tr("The transfer record is missing or changed. Check the files and start a new transfer.");
                journal.rows[index] = current;
                if (!journal.save())
                    return 1;
                continue;
            }
            const auto item = plan.items.at(current.value("completed").toInt()).toMap();
            if (!interrupted) {
                current["status"] = "running";
                current["token"] = newId();
                current["incoming"] = item.value("source");
                current["source"] = item.value("source").toMap().value("path");
                current["name"] = item.value("name");
                current["message"] = QString();
                current["output"] = QString();
            }
            task = makeTask(current, item, plan.destination);
            task["reservedNames"] = QVariant::fromValue(plan.reservedNames);
            if (interrupted) {
                current["status"] = "interrupted";
                current["message"] = Transfers::recover(task, current.value("checkpoint").toMap());
                current["output"] = current.value("checkpoint").toMap().value("output");
                current.remove("remaining");
                current.remove("cancelling");
                clearDecision(current);
            }
            journal.rows[index] = current;
            if (!journal.save())
                return 1;
            if (interrupted)
                continue;
        }

        QElapsedTimer report;
        bool stopped = false;
        const auto progress = [&](qint64 done, qint64 total) {
            if (stopped)
                return false;
            if (report.isValid() && report.elapsed() < 100)
                return true;
            report.start();
            const bool saved = updateCurrent(current, [&](Job &job) {
                stopped = job.value("cancelling").toBool();
                const auto fraction = total > 0 ? std::clamp(double(done) / total, 0., 1.) : 0.;
                job["progress"] = (job.value("completed").toInt() + fraction) / job.value("total").toInt();
            });
            return saved && !stopped;
        };
        const auto checkpoint = [&](const QVariantMap &point) {
            const bool saved = updateCurrent(current, [&](Job &job) {
                stopped = job.value("cancelling").toBool();
                job["checkpoint"] = point;
            });
            return saved && !stopped;
        };
        const auto result = Transfers::perform(task, progress, checkpoint);
        if (!updateCurrent(current, [&](Job &job) { advance(job, result); }))
            return 1;
    }
}

TransferQueue::TransferQueue(QObject *parent) : QObject(parent)
{
    poll_.setInterval(180);
    connect(&poll_, &QTimer::timeout, this, &TransferQueue::refresh);
}

void TransferQueue::setLauncher(std::function<bool()> launcher)
{
    launcher_ = std::move(launcher);
}

void TransferQueue::setEnabled(bool enabled)
{
    if (enabled_ == enabled)
        return;
    enabled_ = enabled;
    if (enabled)
        refresh();
    else {
        poll_.stop();
        publish({});
        setPending(false);
        clearError();
    }
}

bool TransferQueue::enqueue(const QString &operation, const QVariantList &sources,
                            const QVariantMap &destination, const QStringList &names)
{
    if (!enabled_)
        return false;
    clearError();
    if ((operation != "copy" && operation != "move" && operation != "duplicate"
         && operation != "link" && operation != "rename")
        || !validDescription(destination) || !destination.value("folder").toBool()
        || sources.isEmpty() || sources.size() > Transfers::MaxItems
        || ((!names.isEmpty() || operation == "rename") && names.size() != sources.size())) {
        setError(tr("Select up to %1 local items and a destination folder.").arg(Transfers::MaxItems));
        return false;
    }

    QVariantList items;
    QSet<QString> paths;
    QSet<QString> targets;
    QHash<QString, QString> parents;
    const auto destinationPath = destination.value("path").toString();
    const SecretPaths::Snapshot privatePaths;
    if (privatePaths.protects(destinationPath)) {
        setError(tr("Use Secret Folder to import files."));
        return false;
    }
    const auto state = storage();
    for (int i = 0; i < sources.size(); ++i) {
        const auto source = sources[i].toMap();
        const auto path = source.value("path").toString();
        const QFileInfo item(path);
        const auto name = names.isEmpty() ? item.fileName() : names.at(i);
        const auto parent = item.absolutePath();
        if (!parents.contains(parent))
            parents.insert(parent, QFileInfo(parent).canonicalFilePath());
        const auto canonical = parents.value(parent);
        const auto input = QDir(canonical).filePath(item.fileName());
        if (!validDescription(source) || path == "/" || canonical.isEmpty() || paths.contains(input)
            || !name.isValidUtf16() || name.trimmed().isEmpty() || name == "." || name == ".."
            || name.contains('/') || name.contains(QChar::Null) || name.toUtf8().size() > 255) {
            setError(tr("Choose distinct local items with valid names."));
            return false;
        }
        if (operation == "rename" && canonical != destinationPath) {
            setError(tr("Choose the original folder for renaming."));
            return false;
        }
        const auto output = QDir(destinationPath).filePath(name);
        if (privatePaths.protects(path, true) || privatePaths.protects(output)) {
            setError(tr("Use Secret Folder to import or export files."));
            return false;
        }
        // Never offer Replace for another source in this batch or an earlier result.
        if (targets.contains(output) || targets.contains(input) || paths.contains(output)) {
            setError(tr("Choose distinct target names that leave the other selected items intact."));
            return false;
        }
        if (state.isEmpty() || input == state || input.startsWith(state + '/')
            || output == state || output.startsWith(state + '/')
            || ((operation == "rename" || operation == "move") && state.startsWith(input + '/'))) {
            setError(tr("Choose items outside the private transfer history."));
            return false;
        }
        paths.insert(input);
        targets.insert(output);
        items.append(Job{{"source", source}, {"name", name}});
    }
    const auto id = newId();
    const auto data = encoded(Job{{"id", id}, {"operation", operation}, {"destination", destination}, {"items", items}});
    Job job{{"id", id}, {"operation", operation}, {"status", "queued"},
                  {"total", items.size()}, {"completed", 0}, {"skipped", 0}, {"progress", 0.},
                  {"incoming", sources.first()}, {"source", sources.first().toMap().value("path")},
                  {"destination", destination.value("path")}, {"name", items.first().toMap().value("name")},
                  {"digest", digest(data)}};
    if (operation == "move" || operation == "rename") {
        if (parents.size() == 1)
            job["originalFolder"] = Transfers::describe(parents.constBegin().value());
        else
            job["irreversible"] = true;
    }
    {
        Journal journal;
        if (!journal.open(true)) {
            setError(storageError());
            return false;
        }
        if (journal.rows.size() >= maxJobs) {
            setError(tr("The transfer queue is full. Finish or dismiss an existing transfer first."));
            return false;
        }
        journal.rows.append(job);
        if (!journal.write(planName(job), data, maxPlan) || !journal.save()) {
            setError(storageError());
            return false;
        }
    }
    setPending(true);
    refresh();
    return true;
}

void TransferQueue::modify(const QString &id, const std::function<bool(Job &)> &change)
{
    if (!enabled_)
        return;
    clearError();
    bool queued = false;
    {
        Journal journal;
        if (!journal.open()) {
            setError(storageError());
            return;
        }
        const int index = journal.find(id);
        if (index >= 0) {
            auto job = journal.rows[index].toMap();
            if (change(job)) {
                queued = job.value("status") == "queued";
                if (job.isEmpty())
                    journal.rows.removeAt(index);
                else
                    journal.rows[index] = job;
                if (!journal.save()) {
                    setError(storageError());
                    return;
                }
            }
        }
    }
    if (queued)
        setPending(true);
    refresh();
}

void TransferQueue::cancel(const QString &id)
{
    modify(id, [](Job &job) {
        const auto status = job.value("status").toString();
        if (complete(status))
            return false;
        if (status == "running")
            job["cancelling"] = true;
        else
            job["status"] = "cancelled";
        return true;
    });
}

void TransferQueue::resolve(const QString &id, const QString &choice, bool remaining)
{
    // A click belongs to the item and conflicting revision on screen.
    const auto selected = std::find_if(jobs_.cbegin(), jobs_.cend(), [&](const auto &row) {
        return row.toMap().value("id") == id;
    });
    if (selected == jobs_.cend())
        return;
    const auto reviewed = selected->toMap();
    modify(id, [&](Job &job) {
        if (job.value("status") != "conflict" || reviewed.value("status") != "conflict"
            || job.value("completed") != reviewed.value("completed")
            || job.value("existing") != reviewed.value("existing")
            || (choice != "keep" && choice != "skip" && choice != "replace")
            || (choice == "replace" && !job.value("canReplace").toBool()))
            return false;
        job["decision"] = choice;
        job["remaining"] = remaining ? choice : QString();
        job["status"] = "queued";
        return true;
    });
}

void TransferQueue::retry(const QString &id)
{
    modify(id, [](Job &job) {
        const auto state = job.value("status").toString();
        if (state != "error" && state != "interrupted")
            return false;
        clearDecision(job);
        job.remove("remaining");
        job["status"] = "queued";
        return true;
    });
}

void TransferQueue::dismiss(const QString &id)
{
    modify(id, [](Job &job) {
        if (!complete(job.value("status").toString()))
            return false;
        job.clear();
        return true;
    });
}

void TransferQueue::setError(const QString &message)
{
    if (error_ != message) {
        error_ = message;
        emit errorChanged();
    }
}

void TransferQueue::clearError()
{
    setError({});
}

void TransferQueue::setPending(bool pending)
{
    if (launchPending_ == pending)
        return;
    launchPending_ = pending;
    if (!pending) {
        launchTime_.invalidate();
        attempts_ = 0;
    }
    emit launchPendingChanged();
}

void TransferQueue::publish(const QVariantList &rows)
{
    bool active = false;
    bool finished = false;
    bool attention = false;
    QVariantList visible;
    for (const auto &row : rows) {
        const auto job = row.toMap();
        const auto status = job.value("status").toString();
        active |= runnable(status) || status == "conflict";
        QVariantMap entry;
        for (const auto *key : {"id", "operation", "status", "total", "completed", "skipped",
                                "source", "destination", "incoming", "name", "progress"})
            entry.insert(key, job.value(key));
        entry["output"] = job.value("output").toString();
        entry["existing"] = job.value("existing").toMap();
        entry["message"] = job.value("message").toString();
        entry["canReplace"] = job.value("canReplace").toBool();
        entry["cancelling"] = job.value("cancelling").toBool();
        visible.prepend(entry);
        const auto old = std::find_if(jobs_.cbegin(), jobs_.cend(), [&](const auto &other) {
            return other.toMap().value("id") == job.value("id");
        });
        const auto previous = old == jobs_.cend() ? Job{} : old->toMap();
        if (previous.value("status") != status || previous.value("completed") != job.value("completed")) {
            attention |= actionRequired(status);
            finished |= complete(status);
            if (complete(status) && !previous.isEmpty()) {
                const auto outputs = job.value("outputs").toList();
                const bool reversible = status == "done" && outputs.size() == job.value("total").toInt();
                emit finishedOperation(reversible ? outputs : QVariantList{},
                                       job.value("originalNames").toStringList(), job.value("originalFolder").toMap());
            }
        }
    }
    if (busy_ != active) {
        busy_ = active;
        emit busyChanged();
    }
    if (visible != jobs_) {
        jobs_ = visible;
        emit jobsChanged();
    }
    if (finished)
        emit jobFinished();
    if (attention)
        emit attentionRequired();
}

void TransferQueue::refresh()
{
    if (!enabled_ || !QFileInfo::exists(storage())) {
        poll_.stop();
        publish({});
        setPending(false);
        return;
    }

    QVariantList rows;
    bool needsWorker = false;
    bool running = false;
    {
        Journal journal;
        if (!journal.open(false, 0)) {
            // A worker may be committing a receipt. Keep the last snapshot
            // and retry on the next tick without stalling the window.
            if (journal.lock.error() == QLockFile::LockFailedError) {
                if (!poll_.isActive())
                    poll_.start();
                return;
            }
            poll_.stop();
            publish({});
            setError(storageError());
            setPending(false);
            return;
        }
        rows = journal.rows;
        needsWorker = std::any_of(rows.cbegin(), rows.cend(), [](const auto &row) {
            return runnable(row.toMap().value("status").toString());
        });
        if (needsWorker) {
            QLockFile probe(journal.dir + "/worker.lock");
            probe.setStaleLockTime(0);
            running = !probe.tryLock() && probe.error() == QLockFile::LockFailedError;
        }
    }

    publish(rows);
    if (!needsWorker) {
        poll_.stop();
        setPending(false);
        return;
    }
    if (!poll_.isActive())
        poll_.start();
    if (running) {
        setPending(false);
        return;
    }
    setPending(true);
    if (launchTime_.isValid() && launchTime_.elapsed() < 2000)
        return;
    launchTime_.start();
    if (++attempts_ <= 3 && launcher_ && launcher_())
        return;

    // StartUnit can report success while a previous instance is shutting down.
    // Keep the caller alive until a worker owns the queue or retry is explicit.
    Journal journal;
    if (journal.open()) {
        QLockFile probe(journal.dir + "/worker.lock");
        probe.setStaleLockTime(0);
        if (!probe.tryLock() && probe.error() == QLockFile::LockFailedError) {
            setPending(false);
            return;
        }
        for (auto &row : journal.rows) {
            auto job = row.toMap();
            if (job.value("status") == "queued") {
                job["status"] = "error";
                job["message"] = workerError();
            } else if (job.value("status") == "running") {
                job["status"] = "interrupted";
                job["message"] = tr("The service stopped. Check the original, destination and any temporary folder before retrying.");
                job.remove("cancelling");
            }
            row = job;
        }
        if (journal.save()) {
            poll_.stop();
            setError(workerError());
            publish(journal.rows);
        } else {
            setError(storageError());
        }
    } else {
        setError(storageError());
    }
    setPending(false);
}

} // namespace HyprShelld
