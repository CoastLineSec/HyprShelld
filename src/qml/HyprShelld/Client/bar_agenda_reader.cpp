#include "bar_agenda_reader.h"

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QUuid>
#include <QtConcurrentRun>
#include <utility>

namespace HyprShelld {
namespace {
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
    debounce_.setSingleShot(true);
    debounce_.setInterval(45);
    connect(&debounce_, &QTimer::timeout, this, &BarAgendaReader::start);
    deadline_.setSingleShot(true);
    deadline_.setInterval(10000);
    connect(&deadline_, &QTimer::timeout, this, [this] { finish(QStringLiteral("unavailable")); });
}

BarAgendaReader::~BarAgendaReader()
{
    cancel();
}

void BarAgendaReader::cancel()
{
    debounce_.stop();
    deadline_.stop();
    output_.clear();
    auto *process = std::exchange(process_, nullptr);
    if (!process)
        return;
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

void BarAgendaReader::finish(const QString &status, QStringList days, QVariantList events, bool writable)
{
    cancel();
    writable_ = writable && nativeDefault_ && query_.size() == 3;
    status_ = status;
    occupiedDays_ = std::move(days);
    events_ = std::move(events);
    emit resultChanged();
}

void BarAgendaReader::setQuery(const QStringList &query)
{
    if (query == query_)
        return;
    resetEditContext();
    query_ = query;
    finish(query.isEmpty() ? QStringLiteral("idle") : QStringLiteral("loading"));
    if (!query.isEmpty())
        debounce_.start();
    emit queryChanged();
}

void BarAgendaReader::setNativeDefault(bool enabled)
{
    if (nativeDefault_ == enabled)
        return;
    nativeDefault_ = enabled;
    resetEditContext();
    if (query_.size() == 3) {
        finish(QStringLiteral("loading"));
        debounce_.start();
    }
    emit nativeDefaultChanged();
}

void BarAgendaReader::refresh()
{
    if (query_.isEmpty())
        return;
    cancel();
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
    if (!canEditDay(day))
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

void BarAgendaReader::start()
{
    process_ = new QProcess(this);
    process_->setProgram(program_);
    auto arguments = query_;
    if (nativeDefault_ && query_.size() == 3)
        arguments.append(QStringLiteral("--editable"));
    process_->setArguments(arguments);
    process_->setStandardErrorFile(QProcess::nullDevice());
    connect(process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(QStringLiteral("unavailable"));
    });
    connect(process_, &QProcess::readyReadStandardOutput, this, [this] {
        output_.append(process_->readAllStandardOutput());
        if (output_.size() > 1024 * 1024)
            finish(QStringLiteral("unavailable"));
    });
    connect(process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        const auto result = QJsonDocument::fromJson(output_).object();
        const QString status = result.value(QStringLiteral("status")).toString();
        const auto days = result.value(QStringLiteral("occupiedDays"));
        const auto events = result.value(QStringLiteral("events"));
        if (exit != QProcess::NormalExit || code != 0 || !days.isArray() || !events.isArray()) {
            finish(QStringLiteral("unavailable"));
            return;
        }
        const bool writable = result.value(QStringLiteral("writable")).toBool();
        if (status != QStringLiteral("ready") && status != QStringLiteral("partial")) {
            finish(status == QStringLiteral("no-source") || status == QStringLiteral("no-calendars")
                ? status : QStringLiteral("unavailable"), {}, {}, status == QStringLiteral("no-source") && writable);
            return;
        }
        QStringList occupied;
        for (const auto &day : days.toArray())
            occupied.append(day.toString());
        finish(status, std::move(occupied), query_.size() == 3 ? events.toArray().toVariantList() : QVariantList{}, writable);
    });
    deadline_.start();
    process_->start(QIODevice::ReadOnly);
}

} // namespace HyprShelld

#include "bar_agenda_reader.moc"
