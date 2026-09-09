#include "screen_color_picker.h"

#include "color/color_core.h"

#include <algorithm>

#ifndef HYPRSHELLD_HYPRPICKER_EXECUTABLE
#define HYPRSHELLD_HYPRPICKER_EXECUTABLE "/usr/bin/hyprpicker"
#endif

namespace HyprShelld {

ScreenColorPicker::ScreenColorPicker(QObject *parent)
    : ScreenColorPicker(parent, QStringLiteral(HYPRSHELLD_HYPRPICKER_EXECUTABLE), 120000)
{}

ScreenColorPicker::ScreenColorPicker(QObject *parent, const QString &executable,
                                   int timeoutMilliseconds)
    : QObject(parent), executable_(executable)
{
    deadline_.setSingleShot(true);
    deadline_.setInterval(std::max(1, timeoutMilliseconds));
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    connect(&process_, &QProcess::readyReadStandardOutput, this, &ScreenColorPicker::drain);
    connect(&process_, &QProcess::readyReadStandardError, this, &ScreenColorPicker::drain);
    connect(&process_, &QProcess::stateChanged, this, &ScreenColorPicker::changed);
    connect(&process_, &QProcess::finished, this, &ScreenColorPicker::finish);
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && !completed_) {
            completed_ = true;
            deadline_.stop();
            if (stopReason_ == StopReason::Cancelled)
                emit cancelled();
            else
                fail(tr("Could not start hyprpicker. Check that it is installed and available in this Wayland session."));
        }
    });
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (!completed_) {
            stopReason_ = StopReason::Timeout;
            process_.kill();
        }
    });
}

ScreenColorPicker::~ScreenColorPicker()
{
    disconnect(&process_, nullptr, this, nullptr);
    deadline_.stop();
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished(1000);
    }
}

bool ScreenColorPicker::start()
{
    if (busy() || !completed_)
        return false;
    output_.clear();
    errorBytes_ = 0;
    errorMessage_.clear();
    stopReason_ = StopReason::None;
    completed_ = false;
    // Never use --autocopy: a sample belongs to the editor draft until the
    // user explicitly accepts or copies it.
    process_.start(executable_, {QStringLiteral("--format=hex"), QStringLiteral("--no-fancy")}, QIODevice::ReadOnly);
    deadline_.start();
    emit changed();
    return true;
}

void ScreenColorPicker::cancel()
{
    if (completed_)
        return;
    stopReason_ = StopReason::Cancelled;
    deadline_.stop();
    process_.kill();
}

void ScreenColorPicker::drain()
{
    process_.setReadChannel(QProcess::StandardOutput);
    const auto available = process_.bytesAvailable();
    if (available + output_.size() > 256) {
        if (stopReason_ == StopReason::None)
            stopReason_ = StopReason::ExcessOutput;
        process_.kill();
    }
    output_ += process_.read(std::max<qsizetype>(0, 257 - output_.size()));
    process_.setReadChannel(QProcess::StandardError);
    errorBytes_ += process_.bytesAvailable();
    // Native diagnostics may contain output metadata; do not expose or retain
    // them. Bound even discarded output to stop a misbehaving child.
    process_.read(4096);
    if (errorBytes_ > 4096 && stopReason_ == StopReason::None) {
        stopReason_ = StopReason::ExcessOutput;
        process_.kill();
    }
}

void ScreenColorPicker::fail(const QString &message)
{
    errorMessage_ = message;
    emit changed();
    emit failed(message);
}

void ScreenColorPicker::finish(int exitCode, QProcess::ExitStatus status)
{
    if (completed_)
        return;
    deadline_.stop();
    drain();
    completed_ = true;
    emit changed();
    if (stopReason_ == StopReason::Cancelled) {
        emit cancelled();
        return;
    }
    if (stopReason_ == StopReason::Timeout) {
        fail(tr("Screen sampling timed out. You can try again."));
        return;
    }
    if (stopReason_ == StopReason::ExcessOutput) {
        fail(tr("Screen sampling returned too much data."));
        return;
    }
    if (status == QProcess::NormalExit && exitCode == 2 && output_.trimmed().isEmpty()) {
        emit cancelled();
        return;
    }
    if (status != QProcess::NormalExit || exitCode != 0) {
        fail(tr("Screen sampling failed. No color was changed."));
        return;
    }
    const auto text = QString::fromLatin1(output_).trimmed();
    if (text.isEmpty()) {
        emit cancelled();
        return;
    }
    const auto color = Colors::parseHex(text);
    if (!color) {
        fail(tr("Screen sampling returned an invalid color."));
        return;
    }
    emit picked(QColor::fromRgbF(color->red, color->green, color->blue, 1));
}

} // namespace HyprShelld
