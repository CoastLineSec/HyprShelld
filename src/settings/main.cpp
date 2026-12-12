#include "settings_route_intent.h"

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

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &application,
        [] { QCoreApplication::exit(EXIT_FAILURE); },
        Qt::QueuedConnection
    );
    if (commandLine.route) {
        engine.setInitialProperties({
            {QStringLiteral("startupRouteRequested"), true},
            {QStringLiteral("powerInstanceId"), commandLine.route->powerWidgetId},
            {QStringLiteral("startupRouteDestination"),
             commandLine.route->destinationToken},
            {QStringLiteral("startupRouteAnchor"),
             commandLine.route->anchorToken},
        });
    }
    engine.loadFromModule("HyprShelld.Settings", "Main");

    return application.exec();
}
