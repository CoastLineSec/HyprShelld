#include "contact_photo.h"
#include "contact_exchange_client.h"
#include "contactsd/protocol.h"
#include "contacts_client.h"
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
        : FirstPartyApplicationLifecycle(FirstPartyApplication::Contactsd, observer) {}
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
    Contacts::ContactsPhoto photos;
    Contacts::ContactExchangeClient exchange([bus](const QVariantMap &op) {
        return Contacts::invokeContacts(bus, Contacts::encode(op));
    });
    ContactsLifecycle lifecycle(&authority);
    lifecycle.setBusyProbe([&] { return contacts.busy() || exchange.busy(); });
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
        engine.setInitialProperties({{"contactExchange", QVariant::fromValue(&exchange)},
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
