#include "audio_client.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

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
    publish(false, 0, false, false);
    if (!owner.isEmpty())
        fetchState();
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

} // namespace HyprShelld
