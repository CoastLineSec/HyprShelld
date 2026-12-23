#include "application/first_party_application_lifecycle.h"
#include "application/session_bus_peer.h"
#include "qml/HyprShelld/Client/weather_client.h"

#include <QDBusConnectionInterface>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QRegularExpression>
#include <QTextStream>
#include <QThread>
#include <QTimer>

namespace HyprShelld
{
constexpr auto appId = FirstPartyApplication::Weather;

class WeatherWindow final : public FirstPartyApplicationLifecycle
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.WeatherApp1")
  public:
    explicit WeatherWindow(ApplicationAvailabilityObserver *gate)
        : FirstPartyApplicationLifecycle(appId, gate)
    {
        connect(this, &FirstPartyApplicationLifecycle::activationReady, this, [this](QObject *window) {
            if (!pending_)
                return;
            if (!place_.isEmpty()) {
                auto *client = window->property("weather").value<WeatherClient *>();
                if (client)
                    client->selectPlace(place_);
            }
            window->setProperty("page", 0);
            window->setProperty("settingsOpen", settings_);
            window->setProperty("requestedHour", hour_);
            pending_ = false;
        });
    }

  public slots:
    void Show(qint64 hour, bool settings, const QString &place)
    {
        if (hour < 0 || hour > 253402300799LL)
            return;
        if (!place.isEmpty() && (!calledFromDBus() || !isSessionBusPeer(connection(), message().service(),
                                                                        nullptr, WEATHER_LAUNCHER_PATH)))
            return;
        place_ = place;
        pending_ = true;
        hour_ = hour;
        settings_ = settings;
        Activate();
    }

  private:
    QString place_;
    bool settings_ = false;
    bool pending_ = false;
    qint64 hour_ = 0;
};

static int openWeather(int argc, char **argv)
{
    int count = 1;
    QCoreApplication application(count, argv);
    bool valid = false;
    const bool settings = argc == 2 && QByteArrayView(argv[1]) == "--settings";
    const bool pinned =
        argc == 4 && QByteArrayView(argv[1]) == "--place" &&
        QRegularExpression("^[cp]-[0-9a-f]{20}$").match(QString::fromLatin1(argv[2])).hasMatch();
    const auto hour = pinned || (argc == 3 && QByteArrayView(argv[1]) == "--hour")
                          ? QByteArray(argv[argc - 1]).toLongLong(&valid)
                          : 0;
    if (argc != 1 && !settings && (!valid || hour < 0 || hour > 253402300799LL)) {
        QTextStream(stdout) << "Usage: hyprshelld-weather [--settings | --hour SECONDS]\n";
        return argc == 2 && QByteArrayView(argv[1]) == "--help" ? 0 : 2;
    }
    const auto bus = QDBusConnection::sessionBus();
    QString error;
    if (!launchFirstPartyApplication(appId, bus, error)) {
        QTextStream(stderr) << error << Qt::endl;
        return 1;
    }
    if (argc == 1)
        return 0;
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < 7000) {
        const auto owner = bus.interface()->serviceOwner(weatherdBus).value();
        if (!owner.isEmpty()) {
            if (!isSessionBusPeer(bus, owner, "hyprshelld-weather.service", nullptr))
                return 1;
            auto call = QDBusMessage::createMethodCall(owner, weatherdPath, weatherdBus, "Show");
            call << hour << settings << (pinned ? QString::fromLatin1(argv[2]) : QString{});
            return bus.call(call, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage ? 0 : 1;
        }
        QThread::msleep(60);
    }
    return 1;
}
} // namespace HyprShelld

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    if (argc != 2 || QByteArrayView(argv[1]) != "--run-service")
        return openWeather(argc, argv);
    QGuiApplication application(argc, argv);
    application.setApplicationName("io.github.CoastLineSec.HyprShelld.Weather");
    application.setDesktopFileName(application.applicationName());
    application.setApplicationDisplayName("Weather");
    application.setOrganizationName("CoastLineSec");
    QQuickStyle::setStyle("Basic");

    auto bus = QDBusConnection::sessionBus();
    ApplicationAvailabilityObserver authority(appId, bus);
    WeatherWindow lifecycle(&authority);
    if (!bus.registerObject(weatherdPath, &lifecycle, QDBusConnection::ExportAllSlots) ||
        !bus.registerService(weatherdBus))
        return 1;

    WeatherClient weather;
    QQmlApplicationEngine engine;
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &application, [&] {
        if (!engine.rootObjects().isEmpty() || !authority.state().available)
            return;
        if (!authority.state().enabled) {
            application.exit(1);
            return;
        }
        engine.setInitialProperties({{"weather", QVariant::fromValue(&weather)}});
        engine.loadFromModule("HyprShelld.Weather", "Main");
        if (engine.rootObjects().isEmpty()) {
            application.exit(1);
            return;
        }
        lifecycle.setWindow(engine.rootObjects().first());
        weather.subscribe();
    });
    QTimer::singleShot(15000, &application, [&] {
        if (engine.rootObjects().isEmpty())
            application.exit(1);
    });
    authority.start();
    return application.exec();
}

#include "main.moc"
