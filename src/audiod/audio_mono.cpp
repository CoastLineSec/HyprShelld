#include "audio_mono.h"

#include "audio_preferences.h"

#include <QDBusError>
#include <QProcess>
#include <QStandardPaths>

namespace HyprShelld {
namespace {
constexpr auto monoMessage = "pipewire-pulse:force-mono-output";
constexpr auto monoSetting = "node.features.audio.mono";
}

AudioMono::AudioMono(const QDBusConnection &bus, AudioPreferences &preferences)
    : bus_(bus), preferences_(preferences)
{
    deadline_.setSingleShot(true);
    deadline_.setInterval(2500);
    discoveryRetry_.setSingleShot(true);
    connect(&discoveryRetry_, &QTimer::timeout, this, &AudioMono::refresh);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        cancelOperation();
        finish(tr("The audio server did not confirm the mono setting."));
    });
}

AudioMono::~AudioMono()
{
    setContext(nullptr);
}

void AudioMono::cancelOperation()
{
    if (operation_) {
        pa_operation_cancel(operation_);
        pa_operation_unref(operation_);
        operation_ = nullptr;
    }
    if (wpctl_) {
        auto *process = wpctl_;
        wpctl_ = nullptr;
        process->disconnect(this);
        connect(process, &QProcess::finished, process, &QObject::deleteLater);
        process->kill();
        if (process->state() == QProcess::NotRunning)
            process->deleteLater();
    }
}

void AudioMono::setContext(pa_context *context)
{
    if (context == context_)
        return;
    cancelOperation();
    discoveryRetry_.stop();
    discoveryRetry_.setInterval(0);
    finish(tr("The audio server changed."));
    context_ = context;
    backend_ = Backend::Discover;
    restore_ = context && preferences_.mono();
    publish(false, false);
    refresh();
}

void AudioMono::publish(bool supported, bool enabled)
{
    if (supported_ == supported && enabled_ == enabled)
        return;
    supported_ = supported;
    enabled_ = enabled;
    emit changed();
}

void AudioMono::refresh()
{
    if (!context_ || deadline_.isActive() || discoveryRetry_.isActive() || backend_ == Backend::Unavailable)
        return;
    deadline_.start();
    send(false);
}

void AudioMono::setEnabled(const QDBusMessage &request, bool enabled)
{
    if (!supported_ || !context_ || confirming_) {
        bus_.send(request.createErrorReply(QDBusError::Failed, tr("The mono control is unavailable or busy.")));
        return;
    }
    // A display refresh can be superseded by an explicit choice.
    cancelOperation();
    deadline_.start();
    restore_ = false;
    request_ = request;
    target_ = enabled;
    confirming_ = true;
    send(true);
}

void AudioMono::send(bool write)
{
    writing_ = write;
    if (backend_ == Backend::WirePlumber) {
        startWpctl(write);
        return;
    }
    operation_ = pa_context_send_message_to_object(context_, "/core", monoMessage,
            write ? (target_ ? "true" : "false") : "", pulseReply, this);
    if (!operation_)
        finish(tr("Could not contact the audio server."));
}

void AudioMono::pulseReply(pa_context *context, int success, char *response, void *data)
{
    auto &self = *static_cast<AudioMono *>(data);
    if (context != self.context_)
        return;
    pa_operation_unref(self.operation_);
    self.operation_ = nullptr;
    QByteArray value = success && response ? QByteArray(response).trimmed() : QByteArray{};
    if (self.backend_ == Backend::Discover && value != "true" && value != "false") {
        self.operation_ = pa_context_get_server_info(context, serverInfo, data);
        if (!self.operation_)
            self.finish(tr("Could not identify the audio server."));
        return;
    }
    if (self.backend_ == Backend::Discover)
        self.backend_ = Backend::Pulse;
    if (success)
        self.received(self.writing_, value);
    else
        self.finish(tr("The audio server rejected the mono setting."));
}

void AudioMono::serverInfo(pa_context *context, const pa_server_info *info, void *data)
{
    auto &self = *static_cast<AudioMono *>(data);
    if (context != self.context_)
        return;
    pa_operation_unref(self.operation_);
    self.operation_ = nullptr;
    // wpctl addresses the local PipeWire graph. A custom Pulse socket can
    // belong to another graph, even when it is on this machine.
    QByteArray socket(pa_context_get_server(context));
    if (socket.startsWith("unix:"))
        socket.remove(0, 5);
    const auto runtime = qgetenv("XDG_RUNTIME_DIR");
    const auto remote = qgetenv("PIPEWIRE_REMOTE");
    const auto graphRuntime = qgetenv("PIPEWIRE_RUNTIME_DIR");
    if (info && QByteArray(info->server_name).startsWith("PulseAudio (on PipeWire")
            && !runtime.isEmpty() && socket == runtime + "/pulse/native" && pa_context_is_local(context) > 0
            && (remote.isEmpty() || remote == "pipewire-0") && (graphRuntime.isEmpty() || graphRuntime == runtime)
            && !QStandardPaths::findExecutable(QStringLiteral("wpctl")).isEmpty()) {
        self.backend_ = Backend::WirePlumber;
        self.startWpctl(false);
    } else {
        self.backend_ = Backend::Unavailable;
        self.finish();
    }
}

void AudioMono::startWpctl(bool write)
{
    auto *process = new QProcess(this);
    wpctl_ = process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process->setProcessEnvironment(env);
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        wpctl_ = nullptr;
        process->deleteLater();
        finish(tr("Could not start WirePlumber's audio control."));
    });
    connect(process, &QProcess::finished, this, [this, process, write](int code, QProcess::ExitStatus status) {
        wpctl_ = nullptr;
        process->deleteLater();
        if (status != QProcess::NormalExit || code != 0) {
            // The local Pulse socket may accept connections before WirePlumber
            // publishes its settings. A later visit can retry discovery too.
            if (!supported_) {
                backend_ = Backend::Discover;
                if (discoveryRetry_.interval() < 2000)
                    discoveryRetry_.start(discoveryRetry_.interval() == 0 ? 350 : 2000);
            }
            finish(tr("WirePlumber could not read or change mono audio."));
            return;
        }
        QByteArray value;
        for (const auto &line : process->readAllStandardOutput().split('\n')) {
            if (line.startsWith("Value: "))
                value = line.mid(7).trimmed();
        }
        received(write, value);
    });
    QStringList args{QStringLiteral("settings"), QLatin1String(monoSetting)};
    if (write)
        args.append(target_ ? QStringLiteral("true") : QStringLiteral("false"));
    process->start(QStringLiteral("wpctl"), args);
    process->closeWriteChannel();
}

void AudioMono::received(bool write, const QByteArray &value)
{
    if (write) {
        send(false);
        return;
    }
    if (value != "true" && value != "false") {
        finish(tr("The audio server returned an unknown mono setting."));
        return;
    }
    const bool enabled = value == "true";
    publish(true, enabled);
    if (confirming_) {
        if (target_ != enabled)
            finish(tr("The audio server did not apply the mono setting."));
        else if (request_.type() == QDBusMessage::MethodCallMessage && !preferences_.setMono(enabled))
            finish(tr("The mono setting changed but its preference could not be saved."));
        else
            finish();
        return;
    }
    if (restore_ && !enabled) {
        restore_ = false;
        target_ = true;
        confirming_ = true;
        send(true);
        return;
    }
    restore_ = false;
    finish();
}

void AudioMono::finish(const QString &error)
{
    deadline_.stop();
    if (request_.type() == QDBusMessage::MethodCallMessage) {
        bus_.send(error.isEmpty() ? request_.createReply() : request_.createErrorReply(QDBusError::Failed, error));
        request_ = {};
    }
    confirming_ = false;
    writing_ = false;
}
} // namespace HyprShelld
