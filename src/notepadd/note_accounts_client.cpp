#include "note_accounts_client.h"

#include "application/session_bus_peer.h"
#include "note_sync.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace HyprShelld {
namespace {
constexpr auto service = "org.hyprshelld.Accounts1";
constexpr auto path = "/org/hyprshelld/Accounts1/Notes";
constexpr auto interface = "org.hyprshelld.Accounts.Notes1";
}

NoteAccountsClient::NoteAccountsClient(NoteSync &sync, const QDBusConnection &bus)
    : sync_(sync), bus_(bus), watcher_(service, bus_, QDBusServiceWatcher::WatchForOwnerChange)
{
    connect(&sync_, &NoteSync::requested, this, &NoteAccountsClient::send, Qt::QueuedConnection);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        // A crashing account service must not be reactivated in a tight loop.
        activationPending_ = owner.isEmpty();
        invalidate();
    });
    bus_.connect(service, path, interface, "Changed", this, SLOT(invalidate()));
}

void NoteAccountsClient::invalidate()
{
    owner_.clear();
    sync_.invalidate();
}

void NoteAccountsClient::send(quint64 token, const QString &account, const QString &generation, const QByteArray &request)
{
    if (!bus_.interface())
        return sync_.complete(token, {});
    if (account.isEmpty()) {
        const auto owner = bus_.interface()->serviceOwner(service).value();
        if (owner.isEmpty()) {
            if (activationPending_) {
                activationPending_ = false;
                return sync_.complete(token, {});
            }
            activationPending_ = true;
            // Let D-Bus activate the owner without blocking the editor. Its
            // registration signal schedules a fresh, authenticated listing.
            auto call = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                       "org.freedesktop.DBus", "StartServiceByName");
            call << QString(service) << uint(0);
            bus_.asyncCall(call);
            return sync_.complete(token, {});
        }
        owner_ = isSessionBusPeer(bus_, owner, "hyprshelld-accountsd.service", HYPRSHELLD_ACCOUNTSD_PATH)
            ? owner : QString{};
    }
    if (owner_.isEmpty())
        return sync_.complete(token, {});
    auto call = QDBusMessage::createMethodCall(owner_, path, interface, account.isEmpty() ? "List" : "Request");
    if (!account.isEmpty())
        call << account << generation << request;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call, 45000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, token, watcher] {
        QDBusPendingReply<QByteArray> reply = *watcher;
        watcher->deleteLater();
        sync_.complete(token, reply.isValid() ? reply.value() : QByteArray{});
    });
}

} // namespace HyprShelld
