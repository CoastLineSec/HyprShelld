#include "application_lifecycle.h"
#include "email_client.h"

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
        QCoreApplication application(argc, argv);
        if (argc == 2 && QByteArray(argv[1]) == "--help") {
            QTextStream(stdout) << "Emaild — HyprShelld email\nUsage: hyprshelld-email\n";
            return 0;
        }
        if (argc != 1) {
            QTextStream(stderr) << "Unknown Emaild argument.\n";
            return 2;
        }
        QString error;
        if (HyprShelld::launchFirstPartyApplication(
                HyprShelld::FirstPartyApplication::Emaild,
                QDBusConnection::sessionBus(), error))
            return 0;
        QTextStream(stderr) << error << Qt::endl;
        return 1;
    }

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
    HyprShelld::EmailClient email(connection, &application);
    HyprShelld::EmailApplicationLifecycle lifecycle(&availability);
    lifecycle.setBusyProbe([&email] { return email.busy(); });
    QObject::connect(&email, &HyprShelld::EmailClient::changed,
        &lifecycle, &HyprShelld::EmailApplicationLifecycle::reconcileWindow, Qt::QueuedConnection);
    if (!connection.registerObject(QString::fromLatin1(HyprShelld::emaildPath),
            &lifecycle, QDBusConnection::ExportAllSlots)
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
