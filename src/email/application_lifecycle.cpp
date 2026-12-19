#include "application_lifecycle.h"
#include "mailto_link.h"
#include "email_attachment.h"
#include "application/session_bus_peer.h"
#include "application/mail_event_history.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVirtualObject>
#include <QDir>
#include <QEventLoop>
#include <QTimer>
#include <QUrl>

#include <utility>

namespace HyprShelld {
namespace {

using namespace Qt::StringLiterals;

constexpr auto openerPath = "/org/hyprshelld/EmailApp1/Launcher";
constexpr auto openerInterface = "org.hyprshelld.Email.Launcher";

bool localMessagePath(const QString &path)
{
    return path.startsWith(u'/') && !path.startsWith(u"//") && !path.contains(QChar::Null)
        && path.size() < 4096 && path.endsWith(u".eml", Qt::CaseInsensitive);
}

// This private handoff is separate from the public lifecycle interface. The
// launcher and window verify each other before exchanging paths or mail links.
class MessageOpener final : public QDBusVirtualObject {
public:
    explicit MessageOpener(EmailApplicationLifecycle *lifecycle)
        : QDBusVirtualObject(lifecycle), lifecycle_(lifecycle)
    {
        deadline_.setSingleShot(true);
        connect(&deadline_, &QTimer::timeout, this, [this] { finish(false); });
        connect(lifecycle_, &FirstPartyApplicationLifecycle::activationReady, this,
            [this](QObject *window) {
                if (!reply_)
                    return;
                bool accepted = false;
                const bool invoked = !calendarKey_.isEmpty()
                    ? QMetaObject::invokeMethod(window, "openCalendarMail", Qt::DirectConnection,
                        Q_RETURN_ARG(bool, accepted), Q_ARG(QString, calendarKey_))
                    : contact_.isValid()
                    ? QMetaObject::invokeMethod(window, "shareContact", Qt::DirectConnection,
                        Q_RETURN_ARG(bool, accepted), Q_ARG(QVariant, contact_))
                    : fields_.isValid()
                    ? QMetaObject::invokeMethod(window, "openMailto", Qt::DirectConnection,
                        Q_RETURN_ARG(bool, accepted), Q_ARG(QVariant, fields_))
                    : QMetaObject::invokeMethod(window, "openMessage", Qt::DirectConnection,
                        Q_RETURN_ARG(bool, accepted), Q_ARG(QUrl, file_));
                finish(invoked && accepted);
            });
    }

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        const bool mailto = call.member() == u"OpenMailto";
        const bool contact = call.member() == u"ShareContact";
        const bool calendar = call.member() == u"OpenCalendarMail";
        if (call.interface() != QLatin1String(openerInterface)
            || (!calendar && !contact && !mailto && call.member() != u"OpenMessage")
            || call.signature() != (contact ? u"ay" : u"s") || !call.isReplyRequired())
            return false;
        const auto *unit = calendar ? firstPartyApplicationDescriptor(FirstPartyApplication::Calendard).systemdUnit
            : contact ? firstPartyApplicationDescriptor(FirstPartyApplication::Contactsd).systemdUnit : nullptr;
        const auto *path = calendar ? HYPRSHELLD_CALENDARD_INSTALL_PATH
            : contact ? HYPRSHELLD_CONTACTS_INSTALL_PATH : HYPRSHELLD_EMAIL_INSTALL_PATH;
        if (reply_ || !isSessionBusPeer(bus, call.service(), unit, path))
            return bus.send(call.createReply(QVariant(false)));

        const auto item = call.arguments().first();
        if (calendar) {
            if (!validMailKey(item.toString()))
                return bus.send(call.createReply(QVariant(false)));
            calendarKey_ = item.toString();
        } else if (contact) {
            const auto bytes = item.toByteArray();
            if (bytes.size() > 64 * 1024 || !EmailAttachment::contactEnvelope(bytes))
                return bus.send(call.createReply(QVariant(false)));
            contact_ = bytes;
        } else if (mailto) {
            const auto fields = MailtoLink::parse(item.toString());
            if (!fields)
                return bus.send(call.createReply(QVariant(false)));
            fields_ = *fields;
        } else {
            if (!localMessagePath(item.toString()))
                return bus.send(call.createReply(QVariant(false)));
            file_ = QUrl::fromLocalFile(item.toString());
        }
        call.setDelayedReply(true);
        reply_ = [bus, call](bool accepted) { bus.send(call.createReply(QVariant(accepted))); };
        deadline_.start(10000);
        // Recheck availability even if another instance already owned the name.
        lifecycle_->Activate();
        return true;
    }

private:
    void finish(bool accepted)
    {
        deadline_.stop();
        file_.clear();
        fields_.clear();
        contact_.clear();
        calendarKey_.clear();
        if (auto send = std::exchange(reply_, {}))
            send(accepted);
    }

    EmailApplicationLifecycle *lifecycle_;
    QUrl file_;
    QVariant fields_;
    QVariant contact_;
    QString calendarKey_;
    QTimer deadline_;
    std::function<void(bool)> reply_;
};

} // namespace

EmailApplicationLifecycle::EmailApplicationLifecycle(
    ApplicationAvailabilityObserver *availability, QObject *parent)
    : FirstPartyApplicationLifecycle(FirstPartyApplication::Emaild,
          availability, parent)
{
}

bool EmailApplicationLifecycle::registerMessageOpener(QDBusConnection &bus)
{
    return bus.registerVirtualObject(QString::fromLatin1(openerPath), new MessageOpener(this));
}

QString emailLaunchArgument(const QString &argument)
{
    // Keep the original escaping through the handoff. A tolerant URL parser
    // could silently repair a malformed escape before the receiver sees it.
    if (argument.startsWith(u"mailto:", Qt::CaseInsensitive))
        return MailtoLink::parse(argument) ? argument : QString{};
    if (argument.startsWith(u'-') || argument.startsWith(u"//"))
        return {};
    if (argument.startsWith(u"file:/", Qt::CaseInsensitive)) {
        const QUrl url(argument, QUrl::StrictMode);
        if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty()
            || url.hasQuery() || url.hasFragment())
            return {};
        const auto path = url.toLocalFile();
        return localMessagePath(path) && !path.contains(QChar::ReplacementCharacter) ? path : QString{};
    }
    // A malformed URI can have an empty QUrl scheme. Never reinterpret it
    // as a relative filename. A literal colon in a filename can use "./".
    const auto colon = argument.indexOf(u':');
    const auto slash = argument.indexOf(u'/');
    if (colon >= 0 && (slash < 0 || colon < slash))
        return {};
    const auto path = QDir::current().absoluteFilePath(argument);
    return localMessagePath(path) ? path : QString{};
}

bool launchEmailItem(const QDBusConnection &bus, const QString &item, QString &error)
{
    const auto service = QString::fromLatin1(emaildBus);
    QDBusServiceWatcher watcher(service, bus, QDBusServiceWatcher::WatchForRegistration);
    QEventLoop waiting;
    QObject::connect(&watcher, &QDBusServiceWatcher::serviceRegistered, &waiting, &QEventLoop::quit);
    if (!launchFirstPartyApplication(FirstPartyApplication::Emaild, bus, error))
        return false;
    auto owner = bus.interface()->serviceOwner(service);
    if (!owner.isValid()) {
        QTimer::singleShot(10000, &waiting, &QEventLoop::quit);
        waiting.exec();
        owner = bus.interface()->serviceOwner(service);
    }
    const auto &descriptor = firstPartyApplicationDescriptor(FirstPartyApplication::Emaild);
    if (!owner.isValid()
        || !isSessionBusPeer(bus, owner.value(), descriptor.systemdUnit, HYPRSHELLD_EMAIL_INSTALL_PATH)) {
        error = u"Could not verify the Emaild window."_s;
        return false;
    }
    const bool mailto = item.startsWith(u"mailto:", Qt::CaseInsensitive);
    auto call = QDBusMessage::createMethodCall(owner.value(), QString::fromLatin1(openerPath),
        QString::fromLatin1(openerInterface), mailto ? u"OpenMailto"_s : u"OpenMessage"_s);
    call << item;
    const QDBusReply<bool> reply = bus.call(call, QDBus::Block, 12000);
    if (reply.isValid() && reply.value())
        return true;
    error = mailto
        ? u"Emaild could not open the link. Finish the current task and try again."_s
        : u"Emaild could not open the message. Close any open editor or preview and try again."_s;
    return false;
}

} // namespace HyprShelld
