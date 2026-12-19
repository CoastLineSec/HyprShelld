#include "contact_photo.h"
#include "contact_exchange_client.h"
#include "contactsd/protocol.h"
#include "contacts_client.h"
#include "application/session_bus_peer.h"
#include "mail_handoff.h"
#include "email_recipients.h"
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include "application/first_party_application_lifecycle.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTextStream>
#include <QTimer>

namespace HyprShelld {
class ContactsLifecycle final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.ContactsApp1")
public:
    explicit ContactsLifecycle(ApplicationAvailabilityObserver *observer)
        : FirstPartyApplicationLifecycle(FirstPartyApplication::Contactsd, observer),
          owner_(emaildBus, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange)
    {
        deadline_.setSingleShot(true);
        connect(&deadline_, &QTimer::timeout, this, [this] { finishEmail(false, {}); });
        connect(&owner_, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &old, const QString &) {
            if (old == sender_ && !old.isEmpty())
                finishEmail(false, {});
        });
        connect(this, &FirstPartyApplicationLifecycle::activationReady, this, [this](QObject *window) {
            if (sender_.isEmpty() || shown_)
                return;
            shown_ = true;
            bool accepted = false;
            QVariant payload = request_;
            request_.remove("vcard");
            deadline_.start(120000);
            if (!QMetaObject::invokeMethod(window, "reviewEmail", Qt::DirectConnection,
                                          Q_RETURN_ARG(bool, accepted), Q_ARG(QVariant, payload)) || !accepted)
                finishEmail(false, {});
        });
    }

    Q_INVOKABLE void finishEmail(bool ok, const QString &mailbox)
    {
        if (sender_.isEmpty())
            return;
        auto bus = QDBusConnection::sessionBus();
        const QString target = std::exchange(sender_, {});
        const auto request = std::exchange(request_, {});
        deadline_.stop();
        shown_ = false;
        emit reviewEnded();
        if (!bus.interface() || bus.interface()->serviceOwner(emaildBus).value() != target)
            return;
        QVariantMap reply{{"profile", request.value("profile")}, {"token", request.value("token")}, {"ok", ok}};
        if (ok && request.value("action") == "pick") {
            const auto address = EmailRecipients::mailbox(mailbox);
            if (address.address.isEmpty() || address.text.size() > 512)
                reply["ok"] = false;
            else
                reply["mailbox"] = address.text;
        }
        auto result = QDBusMessage::createTargetedSignal(target, contactsdPath, contactsdBus, "EmailResult");
        result << Contacts::encode(reply);
        bus.send(result);
    }

signals:
    void reviewEnded();

public slots:
    bool ReviewEmail(const QByteArray &data)
    {
        if (!sender_.isEmpty() || !calledFromDBus() || !connection().interface()
            || connection().interface()->serviceOwner(emaildBus).value() != message().service()
            || !isSessionBusPeer(connection(), message().service(), "hyprshelld-email.service",
                                 HYPRSHELLD_EMAIL_INSTALL_PATH))
            return false;
        request_ = Contacts::emailReview(data);
        if (request_.isEmpty())
            return false;
        sender_ = message().service();
        deadline_.start(15000);
        QTimer::singleShot(0, this, &ContactsLifecycle::Activate);
        return true;
    }

private:
    QDBusServiceWatcher owner_;
    QTimer deadline_;
    QVariantMap request_;
    QString sender_;
    bool shown_ = false;
};
}

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    constexpr auto app = FirstPartyApplication::Contactsd;
    if (argc != 2 || QByteArrayView(argv[1]) != "--run-service") {
        int count = 1;
        QCoreApplication application(count, argv);
        if (argc != 1) {
            QTextStream(stdout) << "Usage: hyprshelld-contacts\n";
            return argc == 2 && QByteArrayView(argv[1]) == "--help" ? 0 : 2;
        }
        QString error;
        if (launchFirstPartyApplication(app, QDBusConnection::sessionBus(), error))
            return 0;
        QTextStream(stderr) << error << Qt::endl;
        return 1;
    }

    QGuiApplication application(argc, argv);
    application.setApplicationName("io.github.CoastLineSec.HyprShelld.Contacts");
    application.setDesktopFileName(application.applicationName());
    application.setApplicationDisplayName("Contactsd");
    application.setOrganizationName("CoastLineSec");
    QQuickStyle::setStyle("Basic");
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return 1;
    ApplicationAvailabilityObserver authority(app, bus);
    Contacts::ContactsClient contacts(bus);
    Contacts::ContactsClient mailStore(bus);
    Contacts::ContactsClient online(bus);
    bus.connect(Contacts::engineName, Contacts::enginePath, Contacts::engineName, "BooksChanged",
                &online, SLOT(notifyBooksChanged()));
    Contacts::ContactsPhoto photos;
    Contacts::ContactExchangeClient exchange([bus](const QVariantMap &op) {
        return Contacts::invokeContacts(bus, Contacts::encode(op));
    });
    ContactsLifecycle lifecycle(&authority);
    lifecycle.setBusyProbe([&] { return contacts.busy() || mailStore.busy() || online.busy() || exchange.busy(); });
    QObject::connect(&online, &Contacts::ContactsClient::busyChanged, &lifecycle,
                     &ContactsLifecycle::reconcileWindow, Qt::QueuedConnection);
    QObject::connect(&mailStore, &Contacts::ContactsClient::busyChanged, &lifecycle,
                     &ContactsLifecycle::reconcileWindow, Qt::QueuedConnection);
    QObject::connect(&exchange, &Contacts::ContactExchangeClient::busyChanged, &lifecycle,
                     &ContactsLifecycle::reconcileWindow, Qt::QueuedConnection);
    QObject::connect(&contacts, &Contacts::ContactsClient::busyChanged, &lifecycle,
                     &ContactsLifecycle::reconcileWindow, Qt::QueuedConnection);
    if (!bus.registerObject(contactsdPath, &lifecycle, QDBusConnection::ExportAllSlots)
        || !bus.registerService(contactsdBus)) {
        QString error;
        return launchFirstPartyApplication(app, bus, error) ? 0 : 1;
    }

    QQmlApplicationEngine engine;
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &application, [&] {
        if (!engine.rootObjects().isEmpty() || !authority.state().available)
            return;
        if (!authority.state().enabled) {
            application.exit(1);
            return;
        }
        engine.setInitialProperties({{"mailReview", QVariant::fromValue(&lifecycle)},
                                     {"mailStore", QVariant::fromValue(&mailStore)},
                                     {"online", QVariant::fromValue(&online)},
                                     {"contactExchange", QVariant::fromValue(&exchange)},
                                     {"contacts", QVariant::fromValue(&contacts)}, {"contactPhoto", QVariant::fromValue(&photos)}});
        engine.loadFromModule("HyprShelld.Contacts", "Main");
        if (engine.rootObjects().isEmpty())
            application.exit(1);
        else
            lifecycle.setWindow(engine.rootObjects().first());
    });
    QTimer::singleShot(15000, &application, [&] {
        if (engine.rootObjects().isEmpty())
            application.exit(1);
    });
    authority.start();
    return application.exec();
}

#include "main.moc"
