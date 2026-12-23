#include "application/first_party_application_lifecycle.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTextStream>
#include <QTimer>

namespace HyprShelld {

constexpr auto clockApp = FirstPartyApplication::Clock;

class ClockWindow final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.ClockApp1")
public:
    explicit ClockWindow(ApplicationAvailabilityObserver *gate)
        : FirstPartyApplicationLifecycle(clockApp, gate) {}
};

static int openClock(int argc, char **argv)
{
    if (argc != 1) {
        QTextStream(stdout) << "Usage: hyprshelld-clock\n";
        return argc == 2 && QByteArrayView(argv[1]) == "--help" ? 0 : 2;
    }
    QCoreApplication application(argc, argv);
    QString error;
    if (!launchFirstPartyApplication(clockApp, QDBusConnection::sessionBus(), error)) {
        QTextStream(stderr) << error << Qt::endl;
        return 1;
    }
    return 0;
}

} // namespace HyprShelld

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    if (argc != 2 || QByteArrayView(argv[1]) != "--run-service")
        return openClock(argc, argv);

    QGuiApplication application(argc, argv);
    application.setApplicationName("io.github.CoastLineSec.HyprShelld.Clock");
    application.setDesktopFileName(application.applicationName());
    application.setApplicationDisplayName("Clock");
    application.setOrganizationName("CoastLineSec");
    QQuickStyle::setStyle("Basic");

    auto bus = QDBusConnection::sessionBus();
    ApplicationAvailabilityObserver authority(clockApp, bus);
    ClockWindow lifecycle(&authority);
    if (!bus.registerObject(clockdPath, &lifecycle, QDBusConnection::ExportAllSlots)
        || !bus.registerService(clockdBus))
        return 1;

    QQmlApplicationEngine engine;
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &application, [&] {
        if (!engine.rootObjects().isEmpty() || !authority.state().available)
            return;
        if (!authority.state().enabled) {
            application.exit(1);
            return;
        }
        engine.loadFromModule("HyprShelld.Clock", "Main");
        if (engine.rootObjects().isEmpty()) {
            application.exit(1);
            return;
        }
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
