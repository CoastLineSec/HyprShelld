#include "application_lifecycle.h"
#include "application/session_bus_peer.h"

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
// launcher and window both verify their peer before exchanging a file path.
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
                const auto url = QUrl::fromLocalFile(path_);
                const bool invoked = QMetaObject::invokeMethod(window, "openMessage",
                    Qt::DirectConnection, Q_RETURN_ARG(bool, accepted), Q_ARG(QUrl, url));
                finish(invoked && accepted);
            });
    }

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        if (call.interface() != QLatin1String(openerInterface) || call.member() != u"OpenMessage"
            || call.signature() != u"s" || !call.isReplyRequired())
            return false;
        const auto path = call.arguments().first().toString();
        if (reply_ || !localMessagePath(path)
            || !isSessionBusPeer(bus, call.service(), nullptr, HYPRSHELLD_EMAIL_INSTALL_PATH))
            return bus.send(call.createReply(QVariant(false)));

        call.setDelayedReply(true);
        path_ = path;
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
        path_.clear();
        if (auto send = std::exchange(reply_, {}))
            send(accepted);
    }

    EmailApplicationLifecycle *lifecycle_;
    QString path_;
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

QString messageFileArgument(const QString &argument)
{
    if (argument.startsWith(u'-') || argument.startsWith(u"//") || !QUrl(argument).scheme().isEmpty())
        return {};
    const auto path = QDir::current().absoluteFilePath(argument);
    return localMessagePath(path) ? path : QString{};
}

bool launchEmailMessage(const QDBusConnection &bus, const QString &path, QString &error)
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
    auto call = QDBusMessage::createMethodCall(owner.value(), QString::fromLatin1(openerPath),
        QString::fromLatin1(openerInterface), u"OpenMessage"_s);
    call << path;
    const QDBusReply<bool> reply = bus.call(call, QDBus::Block, 12000);
    if (reply.isValid() && reply.value())
        return true;
    error = u"Emaild could not open the message. Close any open editor or preview and try again."_s;
    return false;
}

} // namespace HyprShelld
