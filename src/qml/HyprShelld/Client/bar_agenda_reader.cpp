#include "bar_agenda_reader.h"

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QSignalBlocker>
#include <QUuid>
#include <QtConcurrentRun>
#include <algorithm>
#include <tuple>
#include <utility>

namespace HyprShelld {
namespace {
constexpr qsizetype DayEventLimit = 128;
constexpr qsizetype SharedReadConcurrency = 2;

class AgendaChanges : public QObject {
    Q_OBJECT
signals:
    void committed();
};

Q_GLOBAL_STATIC(AgendaChanges, agendaChanges)

struct EditResult {
    bool ok;
    bool uncertain;
    QString error;
};

EditResult writeEvent(const QString &program, const QJsonObject &request)
{
    QProcess writer;
    writer.setStandardErrorFile(QProcess::nullDevice());
    writer.start(program, QStringList{});
    if (!writer.waitForStarted(3000))
        return {false, false, BarAgendaReader::tr("The calendar editor could not start.")};
    writer.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
    writer.closeWriteChannel();
    if (!writer.waitForFinished(20000)) {
        writer.kill();
        writer.waitForFinished(1000);
    }
    const auto result = QJsonDocument::fromJson(writer.readAllStandardOutput()).object();
    const auto ok = result.value(QStringLiteral("ok"));
    const auto error = result.value(QStringLiteral("error")).toString();
    if (writer.exitStatus() != QProcess::NormalExit || writer.exitCode() != 0
        || !ok.isBool() || (!ok.toBool() && error.isEmpty()))
        return {false, true, BarAgendaReader::tr("Could not confirm the change. Check the day agenda before trying again.")};
    return {ok.toBool(), false, error};
}
} // namespace

BarAgendaReader::BarAgendaReader(QObject *parent)
    : QObject(parent), program_(QStringLiteral(HYPRSHELLD_AGENDA_READER)),
      editProgram_(QStringLiteral(HYPRSHELLD_AGENDA_EDITOR))
{
    connect(agendaChanges, &AgendaChanges::committed, this, &BarAgendaReader::refresh);
    for (auto *timer : {&debounce_, &sharedDebounce_}) {
        timer->setSingleShot(true);
        timer->setInterval(45);
    }
    for (auto *timer : {&deadline_, &sharedDeadline_}) {
        timer->setSingleShot(true);
        timer->setInterval(10000);
    }
    connect(&debounce_, &QTimer::timeout, this, [this] { startRead(); });
    connect(&deadline_, &QTimer::timeout, this, [this] { complete(process_, {}, false); });
    connect(&choices_, &SharedCalendarChoices::changed, this, [this] { syncShared(); });
    connect(&sharedDebounce_, &QTimer::timeout, this, [this] {
        sharedDeadline_.start();
        readNextSources();
    });
    connect(&sharedDeadline_, &QTimer::timeout, this, [this] {
        cancelShared();
        shared_.merge(Result{.status = QStringLiteral("unavailable")});
        publish();
    });
}

BarAgendaReader::~BarAgendaReader()
{
    cancelLocal();
    cancelShared();
}

void BarAgendaReader::cancelLocal()
{
    debounce_.stop();
    deadline_.stop();
    if (process_)
        stopProcess(std::exchange(process_, nullptr));
}

void BarAgendaReader::cancelShared()
{
    sharedDebounce_.stop();
    sharedDeadline_.stop();
    for (auto *process : std::as_const(sharedProcesses_))
        stopProcess(process);
    sharedProcesses_.clear();
}

void BarAgendaReader::stopProcess(QProcess *process)
{
    process->disconnect(this);
    if (process->state() == QProcess::NotRunning) {
        process->deleteLater();
        return;
    }
    // A closing popout must not wait on EDS or on a previous child's shutdown.
    process->setParent(QCoreApplication::instance());
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            process->deleteLater();
    });
    process->kill();
}

void BarAgendaReader::resetLocal()
{
    cancelLocal();
    resetEditContext();
    local_ = {};
    if (localVisible_ && !query_.isEmpty()) {
        local_.status = QStringLiteral("loading");
        debounce_.start();
    }
}

void BarAgendaReader::syncShared(bool reset)
{
    {
        const QSignalBlocker blocker(&choices_);
        choices_.setActive(!query_.isEmpty() && !sharedCalendars_.isEmpty());
    }
    QList<QVariantMap> sources;
    for (const auto &source : choices_.sources())
        if (sharedCalendars_.contains(source.value("sourceId").toString()))
            sources.append(source);

    // An unrelated account update must not restart the clock's active reads.
    if (!reset && !sources.isEmpty() && sources == sources_)
        return;
    cancelShared();
    sources_ = std::move(sources);
    nextSource_ = 0;
    shared_ = {};
    if (choices_.active() && !choices_.loading() && sources_.size() < sharedCalendars_.size())
        shared_.status = QStringLiteral("unavailable");
    if (!sources_.isEmpty())
        sharedDebounce_.start();
    publish();
}

void BarAgendaReader::readNextSources()
{
    // The deadline covers the entire selection, including queued calendars.
    while (sharedProcesses_.size() < SharedReadConcurrency && nextSource_ < sources_.size())
        startRead(sources_.at(nextSource_++));
    if (sharedProcesses_.isEmpty())
        sharedDeadline_.stop();
}

void BarAgendaReader::setQuery(const QStringList &query)
{
    if (query == query_)
        return;
    query_ = query;
    resetLocal();
    syncShared(true);
    emit queryChanged();
}

void BarAgendaReader::setLocalVisible(bool visible)
{
    if (localVisible_ == visible)
        return;
    localVisible_ = visible;
    resetLocal();
    publish();
    emit localVisibleChanged();
}

void BarAgendaReader::setSharedCalendars(const QStringList &ids)
{
    QStringList selected;
    if (ids.size() <= 256) {
        for (const auto &id : ids) {
            const QUuid uuid(id);
            if (!uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id && !selected.contains(id))
                selected.append(id);
        }
    }
    if (sharedCalendars_ == selected)
        return;
    sharedCalendars_ = std::move(selected);
    syncShared(true);
    emit sharedCalendarsChanged();
}

void BarAgendaReader::setNativeDefault(bool enabled)
{
    if (nativeDefault_ == enabled)
        return;
    nativeDefault_ = enabled;
    if (query_.size() == 3 && localVisible_) {
        resetLocal();
        publish();
    }
    emit nativeDefaultChanged();
}

void BarAgendaReader::refresh()
{
    // Confirmed quick edits only change the local calendar.
    if (query_.isEmpty() || !localVisible_)
        return;
    cancelLocal();
    debounce_.start();
}

void BarAgendaReader::resetEditContext()
{
    ++generation_;
    pendingDraft_ = {};
    requestId_.clear();
    clearMutationError();
}

void BarAgendaReader::clearMutationError()
{
    if (mutationError_.isEmpty())
        return;
    mutationError_.clear();
    emit mutationChanged();
}

bool BarAgendaReader::canEditDay(const QString &day) const
{
    return nativeDefault_ && writable_ && !mutationBusy_ && query_.size() == 3 && query_.last() == day;
}

void BarAgendaReader::addEvent(const QString &day, const QString &title, bool allDay,
                              const QString &startTime, const QString &endTime)
{
    if (!canEditDay(day))
        return;
    QJsonObject draft{{"operation", "add"}, {"day", day}, {"title", title}, {"allDay", allDay},
                      {"startTime", startTime}, {"endTime", endTime}};
    if (pendingDraft_ != draft || requestId_.isEmpty()) {
        pendingDraft_ = draft;
        requestId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    draft.insert(QStringLiteral("requestId"), requestId_);
    submit(std::move(draft));
}

void BarAgendaReader::deleteEvent(const QString &day, const QVariantMap &event, const QString &scope)
{
    if (!canEditDay(day) || event.contains(QStringLiteral("sourceId")))
        return;
    const auto token = event.value(QStringLiteral("deleteToken")).toString();
    if (token.isEmpty() || (scope != QStringLiteral("occurrence") && scope != QStringLiteral("series")))
        return;
    // The writer re-reads the selected occurrence and validates its revision.
    // Send the original token even if the agenda refreshed while confirmation was open.
    submit({{"operation", "delete"}, {"day", day}, {"token", token}, {"scope", scope}});
}

void BarAgendaReader::submit(QJsonObject request)
{
    mutationBusy_ = true;
    mutationError_.clear();
    // An already confirmed action finishes even when its popout is closed. Only
    // the originating view may receive the success or error for its selected day.
    auto *watcher = new QFutureWatcher<EditResult>(QCoreApplication::instance());
    connect(watcher, &QFutureWatcher<EditResult>::finished, watcher,
        [watcher, view = QPointer<BarAgendaReader>(this), generation = generation_] {
            const auto result = watcher->result();
            watcher->deleteLater();
            if (view) {
                view->mutationBusy_ = false;
                const bool current = view->generation_ == generation;
                if (current) {
                    view->mutationError_ = result.error;
                    if (result.ok) {
                        view->pendingDraft_ = {};
                        view->requestId_.clear();
                    }
                }
                emit view->mutationChanged();
                if (current && view) {
                    if (result.ok)
                        emit view->mutationSucceeded();
                    else if (!result.uncertain)
                        view->refresh();
                }
            }
            if (result.ok || result.uncertain)
                emit agendaChanges->committed();
        });
    watcher->setFuture(QtConcurrent::run(writeEvent, editProgram_, std::move(request)));
    emit mutationChanged();
}

void BarAgendaReader::startRead(const QVariantMap &source)
{
    auto *process = new QProcess(this);
    auto arguments = query_;
    if (source.isEmpty()) {
        process_ = process;
        deadline_.start();
        if (nativeDefault_ && query_.size() == 3)
            arguments.append(QStringLiteral("--editable"));
    } else {
        sharedProcesses_.insert(process);
        arguments.append(QStringLiteral("--shared"));
    }
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this, process, source](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart || error == QProcess::WriteError)
            complete(process, source, false);
    });
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process, source] {
        if (process->bytesAvailable() > 1024 * 1024)
            complete(process, source, false);
    });
    connect(process, &QProcess::finished, this, [this, process, source](int code, QProcess::ExitStatus exit) {
        complete(process, source, exit == QProcess::NormalExit && code == 0);
    });
    process->start(program_, arguments, source.isEmpty() ? QIODevice::ReadOnly : QIODevice::ReadWrite);
    if (!source.isEmpty()) {
        const auto descriptor = QJsonDocument::fromVariant(source).toJson(QJsonDocument::Compact);
        if (descriptor.size() > 65536 || process->write(descriptor) != descriptor.size()) {
            complete(process, source, false);
            return;
        }
        process->closeWriteChannel();
    }
}

void BarAgendaReader::complete(QProcess *process, const QVariantMap &source, bool ok)
{
    const auto result = ok ? parseResult(process->readAllStandardOutput(), source)
                           : Result{.status = QStringLiteral("unavailable")};
    if (source.isEmpty()) {
        cancelLocal();
        local_ = result;
    } else {
        sharedProcesses_.remove(process);
        stopProcess(process);
        shared_.merge(result);
        readNextSources();
    }
    publish();
}

BarAgendaReader::Result BarAgendaReader::parseResult(const QByteArray &output, const QVariantMap &source) const
{
    const Result failed{.status = QStringLiteral("unavailable")};
    const auto object = QJsonDocument::fromJson(output).object();
    const auto status = object.value("status").toString();
    const auto days = object.value("occupiedDays");
    const auto events = object.value("events");
    if (!days.isArray() || !events.isArray() || days.toArray().size() > 42 || events.toArray().size() > DayEventLimit)
        return failed;
    Result result{.status = status};
    result.writable = source.isEmpty() && nativeDefault_ && query_.size() == 3 && object.value("writable").toBool();
    if (status == "no-source" && source.isEmpty())
        return result;
    if (status == "no-calendars")
        return Result{.status = status};
    if (status != "ready" && status != "partial")
        return failed;
    if (!source.isEmpty()) {
        if (!object.value("cached").isBool())
            return failed;
        result.cached = object.value("cached").toBool();
    }
    for (const auto &day : days.toArray())
        result.days.append(day.toString());
    if (query_.size() != 3)
        return result;
    for (const auto &entry : events.toArray()) {
        const auto event = entry.toObject();
        if (source.isEmpty()) {
            result.events.append(event.toVariantMap());
            continue;
        }
        if (event.value("sourceId").toString() != source.value("sourceId").toString()
            || event.value("sourceName").toString() != source.value("name").toString()
            || !event.value("cached").isBool() || event.value("cached").toBool() != result.cached)
            return failed;
        // Even a malformed shared result cannot supply a local mutation token.
        QVariantMap row;
        for (const auto &key : {"title", "start", "end", "allDay", "sourceId", "sourceName", "color", "cached"})
            row.insert(QString::fromLatin1(key), event.value(QLatin1String(key)).toVariant());
        result.events.append(row);
    }
    return result;
}

void BarAgendaReader::Result::merge(const Result &other)
{
    if (other.status.isEmpty())
        return;
    if (status.isEmpty()) {
        *this = other;
        return;
    }
    cached |= other.cached;
    days.append(other.days);
    days.removeDuplicates();
    days.sort();
    events.append(other.events);
    if (!other.events.isEmpty()) {
        std::stable_sort(events.begin(), events.end(), [](const QVariant &left, const QVariant &right) {
            const auto key = [](const QVariantMap &row) {
                return std::tuple{!row.value("allDay").toBool(), row.value("start").toString(),
                                  row.value("title").toString(), row.value("end").toString(),
                                  row.value("sourceId").toString()};
            };
            return key(left.toMap()) < key(right.toMap());
        });
    }
    const bool overflow = events.size() > DayEventLimit;
    if (overflow)
        events.resize(DayEventLimit);
    const bool pending = status == "loading" || other.status == "loading";
    const bool failed = status == "unavailable" || other.status == "unavailable";
    if (status == "partial" || other.status == "partial" || overflow)
        status = QStringLiteral("partial");
    else if (status == "ready" || other.status == "ready")
        status = pending || failed ? QStringLiteral("partial") : QStringLiteral("ready");
    else if (pending)
        status = QStringLiteral("loading");
    else if (failed)
        status = QStringLiteral("unavailable");
    else if (other.status == "no-source")
        status = other.status;
}

void BarAgendaReader::publish()
{
    Result current = local_;
    current.merge(shared_);
    if (choices_.loading() || sharedDebounce_.isActive() || !sharedProcesses_.isEmpty())
        current.merge(Result{.status = QStringLiteral("loading")});
    status_ = query_.isEmpty() ? QStringLiteral("idle")
        : current.status.isEmpty() ? QStringLiteral("no-calendars") : current.status;
    writable_ = local_.writable;
    cached_ = current.cached;
    occupiedDays_ = std::move(current.days);
    events_ = std::move(current.events);
    emit resultChanged();
}

} // namespace HyprShelld

#include "bar_agenda_reader.moc"
