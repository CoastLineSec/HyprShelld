#include "audio_service.h"

#include <QCoreApplication>

int main(int argc, char **argv)
{
    // libpulse dispatches on the same GLib context as Qt.
    qunsetenv("QT_NO_GLIB");
    QCoreApplication app(argc, argv);
    if (argc != 1 || qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS")) {
        qCritical("hyprshelld-audiod requires a session bus and takes no arguments.");
        return 2;
    }

    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.connect({}, QStringLiteral("/org/freedesktop/DBus/Local"),
            QStringLiteral("org.freedesktop.DBus.Local"), QStringLiteral("Disconnected"), &app, SLOT(quit()))) {
        qCritical("Cannot monitor the session bus.");
        return 1;
    }
    HyprShelld::AudioPreferences preferences;
    HyprShelld::AudioService service(bus, preferences);
    HyprShelld::MicrophoneService microphone(bus, preferences);
    if (!service.start(QStringLiteral("/org/hyprshelld/Audio1"))
            || !microphone.start(QStringLiteral("/org/hyprshelld/Microphone1"))
            || !bus.registerService(QStringLiteral("org.hyprshelld.Audio1"))) {
        qCritical("Cannot start the audio service.");
        return 1;
    }
    return app.exec();
}
