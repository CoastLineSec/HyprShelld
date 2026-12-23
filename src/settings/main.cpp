#include "settings_route_intent.h"
#include "settings_search.h"
#include "contact_accounts_client.h"
#include "network_credentials.h"
#include "files/file_preferences.h"
#include "files/share_pins.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTextStream>
#include <QVariantMap>

#include <cstdlib>

int main(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    QGuiApplication::setApplicationName(
        QStringLiteral(HYPRSHELLD_SETTINGS_DESKTOP_ID)
    );
    QGuiApplication::setApplicationDisplayName(QStringLiteral("HyprShelld Settings"));
    QGuiApplication::setDesktopFileName(
        QStringLiteral(HYPRSHELLD_SETTINGS_DESKTOP_ID)
    );
    QGuiApplication::setOrganizationName(QStringLiteral("CoastLineSec"));

    const auto commandLine =
        HyprShelld::Settings::parseSettingsCommandLine(application.arguments());
    if (commandLine.action ==
        HyprShelld::Settings::SettingsCommandLineAction::Error) {
        QTextStream(stderr) << "hyprshelld-settings: " << commandLine.message
                            << Qt::endl;
        return 2;
    }
    if (commandLine.action ==
        HyprShelld::Settings::SettingsCommandLineAction::ShowHelp) {
        QTextStream(stdout) << commandLine.message;
        return EXIT_SUCCESS;
    }

    QQuickStyle::setStyle(QStringLiteral("Basic"));

    HyprShelld::Settings::ContactAccountsClient contacts(QDBusConnection::sessionBus());
    HyprShelld::Settings::NetworkCredentials networkCredentials;
    HyprShelld::FilePreferences filePreferences;
    HyprShelld::SharePins sharePins;
    HyprShelld::Settings::SettingsSearch settingsSearch;
    QQmlApplicationEngine engine;
    QVariantMap initial{{QStringLiteral("contactAccounts"), QVariant::fromValue(&contacts)}};
    initial.insert(QStringLiteral("settingsSearch"), QVariant::fromValue(&settingsSearch));
    initial.insert(QStringLiteral("filePreferences"), QVariant::fromValue(&filePreferences));
    initial.insert(QStringLiteral("sharePins"), QVariant::fromValue(&sharePins));
    initial.insert(QStringLiteral("networkCredentials"), QVariant::fromValue(&networkCredentials));
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &application,
        [] { QCoreApplication::exit(EXIT_FAILURE); },
        Qt::QueuedConnection
    );
    if (commandLine.route) {
        initial.insert(QVariantMap{
            {QStringLiteral("startupRouteRequested"), true},
            {QStringLiteral("powerInstanceId"), commandLine.route->powerWidgetId},
            {QStringLiteral("startupRouteDestination"),
             commandLine.route->destinationToken},
            {QStringLiteral("startupRouteAnchor"),
             commandLine.route->anchorToken},
        });
    }
    engine.setInitialProperties(initial);
    engine.loadFromModule("HyprShelld.Settings", "Main");

    return application.exec();
}
