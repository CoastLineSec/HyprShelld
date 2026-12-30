#include "application_lifecycle.h"
#include "email_client.h"
#include "email_contacts.h"
#include "qml/HyprShelld/Client/accounts_client.h"
#ifdef HYPRSHELLD_MAIL_WEBENGINE
#include "mail_profile.h"
#endif

#include "application/first_party_application_gate.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTextStream>
#include <QTimer>

int main(int argc, char **argv)
{
    const bool runService = argc == 2 && QByteArray(argv[1]) == "--run-service";
    if (!runService) {
        // Desktop-provided arguments are data, including anything resembling
        // an option. Only the program name belongs in the Qt argument parser.
        int count = 1;
        char *program[] = {argv[0], nullptr};
        QCoreApplication application(count, program);
        if (argc == 2 && QByteArrayView(argv[1]) == "--help") {
            QTextStream(stdout) << "Emaild — HyprShelld email\nUsage: hyprshelld-email [FILE.eml | mailto:URI]\n";
            return 0;
        }
        const int first = argc > 1 && QByteArrayView(argv[1]) == "--" ? 2 : 1;
        QString item;
        if (argc > first) {
            const QByteArrayView argument(argv[first]);
            if (argc == first + 1 && argument.isValidUtf8())
                item = HyprShelld::emailLaunchArgument(QString::fromUtf8(argument));
            if (item.isEmpty()) {
                QTextStream(stderr) << "Expected one local .eml file or a supported mailto: link.\n";
                return 2;
            }
        }
        QString error;
        const auto bus = QDBusConnection::sessionBus();
        if (item.isEmpty()
                ? HyprShelld::launchFirstPartyApplication(HyprShelld::FirstPartyApplication::Emaild, bus, error)
                : HyprShelld::launchEmailItem(bus, item, error))
            return 0;
        QTextStream(stderr) << error << Qt::endl;
        return 1;
    }

#ifdef HYPRSHELLD_MAIL_WEBENGINE
    const bool htmlAvailable = HyprShelld::MailProfile::initialize();
#else
    constexpr bool htmlAvailable = false;
#endif
    QGuiApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("io.github.CoastLineSec.HyprShelld.Email"));
    application.setApplicationDisplayName(QStringLiteral("Emaild"));
    application.setDesktopFileName(QStringLiteral("io.github.CoastLineSec.HyprShelld.Email"));
    application.setOrganizationName(QStringLiteral("CoastLineSec"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    auto connection = QDBusConnection::sessionBus();
    if (!connection.isConnected())
        return 1;
    HyprShelld::ApplicationAvailabilityObserver availability(
        HyprShelld::FirstPartyApplication::Emaild, connection);
    HyprShelld::EmailContacts contactBook(connection);
    HyprShelld::EmailClient email(connection, &application);
    HyprShelld::AccountsClient accounts;
    QObject::connect(&email, &HyprShelld::EmailClient::calendarChoicesActive,
        &accounts, &HyprShelld::AccountsClient::setActive);
    QObject::connect(&accounts, &HyprShelld::AccountsClient::changed, &email, [&] {
        email.setCalendarDestinations(accounts.active() && accounts.available() && accounts.storeReady()
            ? accounts.calendarSources() : QVariantList{});
    });
    HyprShelld::EmailApplicationLifecycle lifecycle(&availability);
    lifecycle.setBusyProbe([&email] { return email.busy() || email.submitting(); });
    QObject::connect(&email, &HyprShelld::EmailClient::changed,
        &lifecycle, &HyprShelld::EmailApplicationLifecycle::reconcileWindow, Qt::QueuedConnection);
    if (!connection.registerObject(QString::fromLatin1(HyprShelld::emaildPath),
            &lifecycle, QDBusConnection::ExportAllSlots)
        || !lifecycle.registerMessageOpener(connection)
        || !connection.registerService(QString::fromLatin1(HyprShelld::emaildBus))) {
        QString error;
        return HyprShelld::launchFirstPartyApplication(
            HyprShelld::FirstPartyApplication::Emaild, connection, error) ? 0 : 1;
    }

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
        &application, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    bool loaded = false;
    QObject::connect(&availability, &HyprShelld::ApplicationAvailabilityObserver::changed,
        &application, [&] {
            if (loaded || !availability.state().available)
                return;
            if (!availability.state().enabled) {
                QTextStream(stderr) << availability.state().error << Qt::endl;
                application.exit(1);
                return;
            }
            loaded = true;
            engine.setInitialProperties({
                {QStringLiteral("htmlAvailable"), htmlAvailable},
                {QStringLiteral("contactBook"), QVariant::fromValue(&contactBook)},
                {QStringLiteral("mail"), QVariant::fromValue(&email)},
                {QStringLiteral("preferences"), QVariant::fromValue(&email)}});
            engine.loadFromModule("HyprShelld.Email", "Main");
            if (engine.rootObjects().isEmpty()) {
                application.exit(1);
                return;
            }
            lifecycle.setWindow(engine.rootObjects().first());
            email.start();
        });
    QTimer::singleShot(15000, &application, [&] {
        if (!loaded) {
            QTextStream(stderr) << availability.state().error << Qt::endl;
            application.exit(1);
        }
    });
    availability.start();
    return application.exec();
}
