#include "contacts_client.h"

#include "application/session_bus_peer.h"
#include "component/strict_json.h"
#include "contactsd/protocol.h"
#include <QDBusConnectionInterface>
#include <QtConcurrentRun>

namespace HyprShelld::Contacts {
namespace {
QVariantMap invoke(const QDBusConnection &bus, const QByteArray &operation)
{
    if (operation.size() > requestLimit)
        return failure(ContactsClient::tr("This contact is too large to save."));
    auto *registry = bus.interface();
    const auto unavailable = failure(ContactsClient::tr("Cannot connect to Contacts. Check Shell Applications and try again."));
    if (!registry || !registry->startService(engineName).isValid())
        return unavailable;
    const QString owner = registry->serviceOwner(engineName).value();
    if (!isSessionBusPeer(bus, owner, "hyprshelld-contactsd.service", HYPRSHELLD_CONTACTSD_PATH))
        return unavailable;

    auto message = QDBusMessage::createMethodCall(owner, enginePath, engineName, "Request");
    message.setAutoStartService(false);
    message << operation;
    const auto result = bus.call(message, QDBus::Block, 15000);
    if (result.type() == QDBusMessage::ReplyMessage && result.service() == owner
        && result.signature() == "ay" && registry->serviceOwner(engineName).value() == owner) {
        const auto reply = Components::parseStrictJsonObject(result.arguments().first().toByteArray(),
                                                             {responseLimit, 16});
        if (reply && reply.value->value("ok").isBool())
            return reply.value->toVariantMap();
    }
    return failure(ContactsClient::tr("Contacts did not confirm the result. Reload the address book before retrying."));
}
} // namespace

ContactsClient::ContactsClient(QDBusConnection connection) : bus_(std::move(connection))
{
    connect(&watcher_, &QFutureWatcher<QVariantMap>::finished, this, [this] {
        const auto result = watcher_.result();
        busy_ = false;
        emit busyChanged();
        emit finished(result);
    });
}

bool ContactsClient::request(const QVariantMap &operation)
{
    if (busy_)
        return false;
    busy_ = true;
    emit busyChanged();
    watcher_.setFuture(QtConcurrent::run(invoke, bus_, encode(operation)));
    return true;
}
} // namespace HyprShelld::Contacts
