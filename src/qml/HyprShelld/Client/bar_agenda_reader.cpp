#include "bar_agenda_reader.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <utility>

namespace HyprShelld {

BarAgendaReader::BarAgendaReader(QObject *parent)
    : QObject(parent), program_(QStringLiteral(HYPRSHELLD_AGENDA_READER))
{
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

void BarAgendaReader::finish(const QString &status, QStringList days, QVariantList events)
{
    cancel();
    status_ = status;
    occupiedDays_ = std::move(days);
    events_ = std::move(events);
    emit resultChanged();
}

void BarAgendaReader::setQuery(const QStringList &query)
{
    if (query == query_)
        return;
    query_ = query;
    finish(query.isEmpty() ? QStringLiteral("idle") : QStringLiteral("loading"));
    if (!query.isEmpty())
        debounce_.start();
    emit queryChanged();
}

void BarAgendaReader::start()
{
    process_ = new QProcess(this);
    process_->setProgram(program_);
    process_->setArguments(query_);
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
        if (status != QStringLiteral("ready") && status != QStringLiteral("partial")) {
            finish(status == QStringLiteral("no-source") || status == QStringLiteral("no-calendars")
                ? status : QStringLiteral("unavailable"));
            return;
        }
        QStringList occupied;
        for (const auto &day : days.toArray())
            occupied.append(day.toString());
        finish(status, std::move(occupied), query_.size() == 3 ? events.toArray().toVariantList() : QVariantList{});
    });
    deadline_.start();
    process_->start(QIODevice::ReadOnly);
}

} // namespace HyprShelld
