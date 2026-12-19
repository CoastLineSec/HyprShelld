#include "contact_accounts_client.h"

#include "application/session_bus_peer.h"
#include "component/strict_json.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QJsonDocument>
#include <QtConcurrentRun>

namespace HyprShelld::Settings {
namespace {
using namespace Qt::StringLiterals;

const auto name = u"org.hyprshelld.Accounts1"_s;
const auto path = u"/org/hyprshelld/Accounts1/Contacts"_s;
const auto interface = u"org.hyprshelld.Accounts.Contacts1"_s;

QVariantMap failed(const QString &message)
{
    return {{u"ok"_s, false}, {u"error"_s, message}};
}

QVariantMap manage(const QDBusConnection &bus, const QByteArray &payload)
{
    auto *registry = bus.interface();
    if (!registry || payload.isEmpty() || payload.size() > 1024 * 1024)
        return failed(ContactAccountsClient::tr("Could not contact Online Accounts."));
    const auto owner = registry->serviceOwner(name).value();
    // Address the verified unique owner directly. A replacement service
    // must never receive the password meant for this discovery request.
    if (!isSessionBusPeer(bus, owner, "hyprshelld-accountsd.service", HYPRSHELLD_ACCOUNTSD_PATH))
        return failed(ContactAccountsClient::tr("Could not verify Online Accounts. Reload accounts and try again."));

    auto call = QDBusMessage::createMethodCall(owner, path, interface, u"Manage"_s);
    call.setAutoStartService(false);
    call << payload;
    const auto reply = bus.call(call, QDBus::Block, 55000);
    if (reply.type() == QDBusMessage::ReplyMessage && reply.service() == owner
        && reply.signature() == u"ay" && registry->serviceOwner(name).value() == owner) {
        const auto result = Components::parseStrictJsonObject(reply.arguments().first().toByteArray(),
                                                              {16 * 1024 * 1024, 12});
        if (result && result.value->value(u"ok").isBool())
            return result.value->toVariantMap();
    }
    return failed(ContactAccountsClient::tr("Online Accounts did not confirm the result. Reload before trying again."));
}

} // namespace

ContactAccountsClient::ContactAccountsClient(QDBusConnection bus) : bus_(std::move(bus))
{
    bus_.connect(name, path, interface, u"Changed"_s, this, SLOT(changed()));
    connect(&watcher_, &QFutureWatcher<QVariantMap>::finished, this, [this] {
        const auto result = watcher_.result();
        busy_ = false;
        emit busyChanged();
        emit finished(result);
    });
}

void ContactAccountsClient::changed()
{
    emit refreshNeeded();
}

bool ContactAccountsClient::request(const QVariantMap &operation)
{
    if (busy_)
        return false;
    const auto payload = QJsonDocument::fromVariant(operation).toJson(QJsonDocument::Compact);
    busy_ = true;
    emit busyChanged();
    watcher_.setFuture(QtConcurrent::run(manage, bus_, payload));
    return true;
}

} // namespace HyprShelld::Settings
