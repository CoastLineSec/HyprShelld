#include "audio_client.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <utility>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Audio1");
const QString path = QStringLiteral("/org/hyprshelld/Audio1");

QDBusMessage request(const QString &owner, const QString &method, const QVariantList &arguments = {})
{
    auto call = QDBusMessage::createMethodCall(owner, path, service, method);
    call.setAutoStartService(false);
    call.setArguments(arguments);
    return call;
}

bool decodeOutputs(const QStringList &tokens, const QStringList &labels, const QString &selected,
                   QVariantList &outputs)
{
    if (tokens.size() > 128 || labels.size() != tokens.size() || selected.size() > 128)
        return false;
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
    QSet<QString> seen;
    for (qsizetype index = 0; index < tokens.size(); ++index) {
        const auto &token = tokens.at(index);
        const auto &label = labels.at(index);
        if (token.size() > 128 || token.trimmed().isEmpty() || token.contains(unsafe) || seen.contains(token)
            || label.size() > 96 || label.trimmed().isEmpty() || label.contains(unsafe))
            return false;
        seen.insert(token);
        outputs.append(QVariantMap{{"token", token}, {"label", label}});
    }
    return selected.isEmpty() || seen.contains(selected);
}

bool hasToken(const QVariantList &outputs, const QString &token)
{
    return std::any_of(outputs.cbegin(), outputs.cend(), [&token](const QVariant &output) {
        return output.toMap().value("token").toString() == token;
    });
}
} // namespace

AudioClient::AudioClient(QObject *parent)
    : QObject(parent), watcher_(service, bus_, QDBusServiceWatcher::WatchForOwnerChange)
{
    retry_.setSingleShot(true);
    retry_.setInterval(1500);
    connect(&retry_, &QTimer::timeout, this, &AudioClient::fetchState);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { changeOwner(owner); });
    if (!bus_.connect({}, path, service, QStringLiteral("StateChanged"),
                      this, SLOT(receiveState(QDBusMessage))))
        return;

    bus_.connect({}, path, service, QStringLiteral("OutputsChanged"),
                 this, SLOT(receiveOutputsChanged(QDBusMessage)));
    selectionTimeout_.setSingleShot(true);
    selectionTimeout_.setInterval(3000);
    connect(&selectionTimeout_, &QTimer::timeout, this,
            [this] { finishSelection(OutputFailure::Selection); });

    auto query = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("GetNameOwner"));
    query << service;
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(query, 2000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read] {
        read->deleteLater();
        const QDBusPendingReply<QString> reply = *read;
        if (observation_ == 0 && !reply.isError())
            changeOwner(reply.value());
    });
}

void AudioClient::changeOwner(const QString &owner)
{
    ++observation_;
    retry_.stop();
    owner_ = owner;
    outputRead_ = nullptr;
    outputDirty_ = false;
    publishOutputs({}, {});
    finishSelection(outputPending() ? OutputFailure::Selection : OutputFailure::None);
    publish(false, 0, false, false);
    if (!owner.isEmpty()) {
        fetchState();
        fetchOutputs();
    }
}

void AudioClient::fetchState()
{
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(request(owner_, "GetState"), 2000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read, serial = ++observation_] {
        read->deleteLater();
        // A complete event or a replacement owner supersedes an in-flight snapshot.
        if (serial != observation_)
            return;
        const QDBusPendingReply<bool, uint, bool> reply = *read;
        if (reply.isError() || read->reply().signature() != "bub") {
            publish(false, 0, false, false);
            retry_.start();
            return;
        }
        publish(reply.argumentAt<0>(), reply.argumentAt<1>(), reply.argumentAt<2>(), false);
    });
}

void AudioClient::receiveState(const QDBusMessage &message)
{
    if (owner_.isEmpty() || message.service() != owner_ || message.signature() != "bubb")
        return;
    ++observation_;
    retry_.stop();
    const auto fields = message.arguments();
    publish(fields.at(0).toBool(), fields.at(1).toUInt(), fields.at(2).toBool(), fields.at(3).toBool());
}

void AudioClient::publish(bool available, uint volume, bool muted, bool feedback)
{
    const bool wasAvailable = available_;
    volume = available ? volume : 0;
    muted = available && muted;
    const bool changed = available_ != available || volume_ != volume || muted_ != muted;
    available_ = available;
    volume_ = volume;
    muted_ = muted;
    if (changed)
        emit stateChanged();

    // A silent update can mean the default output changed to another device
    // with identical settings. Never transfer the old indicator to it.
    if (!feedback || !available || !wasAvailable)
        emit feedbackCancelled();
    else if (changed)
        emit feedbackRequested();
}

bool AudioClient::send(const QString &method, const QVariantList &arguments)
{
    if (!available_ || owner_.isEmpty())
        return false;
    // Only the service's observed state drives the meter. A rejected operation
    // cannot move it or cause a retry against a different default output.
    auto *write = new QDBusPendingCallWatcher(bus_.asyncCall(request(owner_, method, arguments), 2000), this);
    connect(write, &QDBusPendingCallWatcher::finished, this, [this, write, serial = observation_] {
        write->deleteLater();
        if (serial == observation_ && write->isError())
            fetchState();
    });
    return true;
}

bool AudioClient::setVolume(int percent)
{
    return percent >= 0 && percent <= 100 && send("SetVolume", {uint(percent)});
}

bool AudioClient::adjustVolume(int delta)
{
    return delta != 0 && delta >= -100 && delta <= 100 && send("AdjustVolume", {delta});
}

bool AudioClient::setMuted(bool muted)
{
    return send("SetMuted", {muted});
}

bool AudioClient::toggleMute()
{
    return send("ToggleMute", {});
}

QString AudioClient::outputError() const
{
    if (outputFailure_ == OutputFailure::Refresh)
        return tr("Could not load audio outputs.");
    if (outputFailure_ == OutputFailure::Selection)
        return tr("Could not switch the audio output.");
    return {};
}

void AudioClient::receiveOutputsChanged(const QDBusMessage &message)
{
    if (!owner_.isEmpty() && message.service() == owner_ && message.signature().isEmpty())
        fetchOutputs();
}

void AudioClient::refreshOutputs()
{
    if (owner_.isEmpty()) {
        finishSelection(OutputFailure::Refresh);
        return;
    }
    if (!outputPending())
        finishSelection(OutputFailure::None);
    fetchOutputs();
}

void AudioClient::fetchOutputs()
{
    // Keep one read in flight. An invalidated snapshot must never revive
    // a device that was unplugged while the request was outstanding.
    if (outputRead_) {
        outputDirty_ = true;
        return;
    }
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(request(owner_, "GetOutputs"), 2000), this);
    outputRead_ = read;
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read] {
        read->deleteLater();
        if (read != outputRead_)
            return;
        outputRead_ = nullptr;
        if (outputDirty_) {
            outputDirty_ = false;
            fetchOutputs();
            return;
        }
        const QDBusPendingReply<QStringList, QStringList, QString> reply = *read;
        QVariantList outputs;
        if (reply.isError() || read->reply().signature() != "asass"
            || !decodeOutputs(reply.argumentAt<0>(), reply.argumentAt<1>(), reply.argumentAt<2>(), outputs)) {
            publishOutputs({}, {});
            finishSelection(OutputFailure::Refresh);
            return;
        }
        publishOutputs(std::move(outputs), reply.argumentAt<2>());
        if (outputPending() && !hasToken(outputs_, requestedOutput_))
            finishSelection(OutputFailure::Selection);
        else if (outputFailure_ == OutputFailure::Refresh
                 || (outputPending() && selectedOutput_ == requestedOutput_))
            finishSelection(OutputFailure::None);
    });
}

void AudioClient::publishOutputs(QVariantList outputs, const QString &selected)
{
    const bool listChanged = outputs_ != outputs;
    const bool selectionChanged = selectedOutput_ != selected;
    outputs_ = std::move(outputs);
    selectedOutput_ = selected;
    if (listChanged)
        emit outputsChanged();
    if (selectionChanged)
        emit selectedOutputChanged();
}

bool AudioClient::selectOutput(const QString &token)
{
    if (outputPending())
        return false;
    if (owner_.isEmpty() || outputRead_ || !hasToken(outputs_, token)) {
        finishSelection(OutputFailure::Selection);
        return false;
    }
    if (selectedOutput_ == token) {
        finishSelection(OutputFailure::None);
        return true;
    }
    requestedOutput_ = token;
    outputFailure_ = OutputFailure::None;
    auto *write = new QDBusPendingCallWatcher(
        bus_.asyncCall(request(owner_, "SetDefaultOutput", {token}), 3000), this);
    outputWrite_ = write;
    connect(write, &QDBusPendingCallWatcher::finished, this, [this, write] {
        write->deleteLater();
        if (write != outputWrite_)
            return;
        outputWrite_ = nullptr;
        if (write->isError() || !write->reply().signature().isEmpty()) {
            finishSelection(OutputFailure::Selection);
            return;
        }
        // Acceptance precedes the server's route change. Only a snapshot
        // can confirm it, even if the signal arrived before the reply.
        selectionTimeout_.start();
        fetchOutputs();
    });
    emit outputStatusChanged();
    return true;
}

void AudioClient::finishSelection(OutputFailure failure)
{
    selectionTimeout_.stop();
    outputWrite_ = nullptr;
    if (!outputPending() && failure == outputFailure_)
        return;
    requestedOutput_.clear();
    outputFailure_ = failure;
    emit outputStatusChanged();
}

} // namespace HyprShelld
