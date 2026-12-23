#include "clock_client.h"
#include "application/session_bus_peer.h"
#include "application/first_party_application_gate.h"
#include "clockd/protocol.h"
#include <QDateTime>
#include <QDBusConnectionInterface>
#include <QJsonObject>
#include <QtConcurrentRun>

namespace HyprShelld {
namespace {
QVariantMap invoke(const QVariantMap &command)
{
    const auto bus = QDBusConnection::sessionBus();
    auto *registry = bus.interface();
    if (!registry)
        return {};
    QString owner = registry->serviceOwner(Clock::busName).value();
    if (owner.isEmpty()) {
        if (!registry->startService(Clock::busName).isValid())
            return {};
        owner = registry->serviceOwner(Clock::busName).value();
    }
    if (!isSessionBusPeer(bus, owner, "hyprshelld-clockd.service", CLOCK_INSTALL_DIR "/hyprshelld-clockd"))
        return {};
    auto call = QDBusMessage::createMethodCall(owner, Clock::busPath, Clock::busName, "Request");
    call << Clock::encode(command);
    const QDBusReply<QByteArray> reply = bus.call(call, QDBus::Block, 5000);
    if (!reply.isValid() || reply.value().size() > 1024 * 1024)
        return {};
    return QJsonDocument::fromJson(reply.value()).object().toVariantMap();
}
} // namespace

ClockClient::ClockClient(QObject *parent)
    : QObject(parent),
      owner_(Clock::busName, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange)
{
    ticker_.setInterval(250);
    connect(&ticker_, &QTimer::timeout, this, &ClockClient::tick);
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &ClockClient::read);
    connect(&task_, &QFutureWatcher<QVariantMap>::finished, this, &ClockClient::finished);
    connect(&launch_, &QFutureWatcher<QString>::finished, this, [this] {
        opening_ = false;
        if (subscriptions_)
            error_ = launch_.result();
        emit changed();
    });
    connect(&owner_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &before, const QString &after) {
                if (!subscriptions_)
                    return;
                if (!before.isEmpty())
                    invalidate();
                if (after.isEmpty())
                    retry_.start(2500);
                else
                    read();
            });
    QDBusConnection::sessionBus().connect(Clock::busName, Clock::busPath, Clock::busName, "Changed", this,
                                          SLOT(read()));
}

qint64 ClockClient::nowMs() const { return QDateTime::currentMSecsSinceEpoch(); }

qint64 ClockClient::remaining(const QVariantMap &timer, qint64) const
{
    const auto elapsed =
        timer.value("status") == "running" ? Clock::elapsedMs() - state_.value("sampleMs").toLongLong() : 0;
    return qMax<qint64>(0, timer.value("remainingMs").toLongLong() - qMax<qint64>(0, elapsed));
}

qint64 ClockClient::elapsed(const QVariantMap &watch, qint64) const
{
    const auto delta =
        watch.value("status") == "running" ? Clock::elapsedMs() - state_.value("sampleMs").toLongLong() : 0;
    return watch.value("elapsedMs").toLongLong() + qMax<qint64>(0, delta);
}

void ClockClient::smooth(bool active) { ticker_.setInterval(active ? 50 : 250); }

void ClockClient::subscribe()
{
    if (++appSubscriptions_ == 1)
        ticker_.start();
    subscribeBar();
}

void ClockClient::unsubscribe()
{
    if (!appSubscriptions_)
        return;
    if (--appSubscriptions_ == 0)
        ticker_.stop();
    unsubscribeBar();
}

// The bar already owns a clock tick. Multiple outputs share a single subscription.
void ClockClient::subscribeBar()
{
    if (++subscriptions_ == 1)
        read();
}

void ClockClient::unsubscribeBar()
{
    if (subscriptions_ && --subscriptions_ == 0)
        invalidate();
}

void ClockClient::openApp()
{
    if (!subscriptions_ || busy())
        return;
    opening_ = true;
    emit changed();
    launch_.setFuture(QtConcurrent::run([] {
        QString error;
        if (!launchFirstPartyApplication(FirstPartyApplication::Clock, QDBusConnection::sessionBus(),
                                         error) &&
            error.isEmpty())
            error = tr("Could not open Clock.");
        return error;
    }));
}

void ClockClient::invalidate()
{
    retry_.stop();
    reading_ = writing_ = available_ = false;
    invalidated_ = pending_;
    commands_.clear();
    state_.clear();
    error_.clear();
    emit changed();
}
void ClockClient::read()
{
    if (!subscriptions_)
        return;
    reading_ = true;
    dispatch();
}
void ClockClient::request(const QVariantMap &command)
{
    if (!available_ || commands_.size() >= 16)
        return;
    commands_.enqueue(command);
    dispatch();
    emit changed();
}
void ClockClient::dispatch()
{
    if (pending_ || (!reading_ && commands_.isEmpty()))
        return;
    pending_ = true;
    invalidated_ = false;
    writing_ = !commands_.isEmpty();
    if (!writing_)
        reading_ = false;
    const auto command = writing_ ? commands_.dequeue() : QVariantMap{{"action", "read"}};
    task_.setFuture(QtConcurrent::run(invoke, command));
}
void ClockClient::finished()
{
    const auto result = task_.result();
    pending_ = false;
    if (!invalidated_ && subscriptions_) {
        // Never replay an ambiguous write after a lost reply. Refresh the snapshot instead.
        if (result.isEmpty() || result.value("unavailable").toBool()) {
            commands_.clear();
            state_.clear();
            available_ = false;
            error_ = tr("Clock service unavailable. Reconnecting…");
            retry_.start(result.isEmpty() ? 10000 : 3000);
        } else {
            retry_.stop();
            state_ = result;
            if (writing_ || !available_ || result.contains("error"))
                error_ = result.value("error").toString();
            available_ = true;
        }
        writing_ = false;
        emit changed();
    }
    dispatch();
}
} // namespace HyprShelld
