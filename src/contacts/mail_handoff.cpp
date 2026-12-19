#include "mail_handoff.h"

#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "component/strict_json.h"
#include "contactsd/protocol.h"
#include "email_recipients.h"
#include <QDBusConnectionInterface>
#include <QUuid>
#include <QDeadlineTimer>
#include <QThread>

namespace HyprShelld::Contacts {
QVariantMap emailReview(const QByteArray &request)
{
    const auto object = Components::parseStrictJsonObject(request, {12 * 1024 * 1024, 2});
    if (!object)
        return {};
    const auto data = object.value->toVariantMap();
    const auto action = data.value("action").toString();
    const auto profile = data.value("profile").toString();
    const auto label = data.value("label").toString();
    const auto token = data.value("token").toString();
    static const QRegularExpression controls(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}])");
    if (QUuid(token).isNull() || !validEmailProfile(profile)
        || label.isEmpty() || label.size() > 256 || controls.match(label).hasMatch())
        return {};
    QVariantMap requestData{{"profile", profile}, {"label", label}, {"token", token}, {"action", action}};
    if (action == "import") {
        auto decoded = QByteArray::fromBase64Encoding(data.value("vcard").toByteArray(),
                                                      QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded || decoded.decoded.isEmpty() || decoded.decoded.size() > 8 * 1024 * 1024)
            return {};
        requestData["vcard"] = decoded.decoded;
    } else if (action == "view" || action == "create" || action == "add") {
        const auto box = EmailRecipients::mailbox(data.value("mailbox").toString());
        if (box.address.isEmpty() || box.text.size() > 512)
            return {};
        requestData["mailbox"] = box.text;
        requestData["address"] = box.address;
    } else if (action != "pick" && action != "access") {
        return {};
    }
    return requestData;
}

QVariantMap shareAttachment(const QByteArray &bytes)
{
    auto bus = QDBusConnection::sessionBus();
    QString error;
    if (bytes.isEmpty() || bytes.size() > 65536)
        return failure(QObject::tr("Choose a smaller card with a name or contact method."));
    if (!launchFirstPartyApplication(FirstPartyApplication::Emaild, bus, error))
        return failure(error);
    auto *registry = bus.interface();
    QString owner;
    QDeadlineTimer deadline(6000);
    while (registry && !deadline.hasExpired()) {
        owner = registry->serviceOwner(emaildBus).value();
        if (!owner.isEmpty())
            break;
        QThread::msleep(60);
    }
    const auto unavailable = failure(QObject::tr("Emaild could not review the card. Check your open draft and try again."));
    if (!registry || owner.isEmpty()
        || !isSessionBusPeer(bus, owner, "hyprshelld-email.service", HYPRSHELLD_EMAIL_INSTALL_PATH))
        return unavailable;
    auto message = QDBusMessage::createMethodCall(owner, "/org/hyprshelld/EmailApp1/Launcher",
                                                  "org.hyprshelld.Email.Launcher", "ShareContact");
    message.setAutoStartService(false);
    message << bytes;
    const auto reply = bus.call(message, QDBus::Block, 15000);
    if (reply.service() != owner || reply.type() != QDBusMessage::ReplyMessage || reply.signature() != "b"
        || !reply.arguments().first().toBool() || registry->serviceOwner(emaildBus).value() != owner)
        return unavailable;
    return {{"ok", true}};
}
} // namespace HyprShelld::Contacts
