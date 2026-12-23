#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "engine.h"
#include "notificationd/banner_protocol.h"
#include "protocol.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QJsonObject>
#include <QStandardPaths>
#include <sys/stat.h>

namespace HyprShelld::Weather
{
class Service final : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Weather1")
  public:
    explicit Service(QDBusConnection bus)
        : authority_(FirstPartyApplication::Weather, bus),
          engine_(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) +
                      "/hyprshelld/weather",
                  network_),
          conditions_(QDBusConnection::systemBus())
    {
        clients_.setConnection(bus);
        clients_.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
        idle_.setSingleShot(true);
        idle_.setInterval(60000);
        connect(&idle_, &QTimer::timeout, qApp, &QCoreApplication::quit);
        connect(&clients_, &QDBusServiceWatcher::serviceUnregistered, this, &Service::remove);
        changed_.setSingleShot(true);
        changed_.setInterval(25);
        connect(&changed_, &QTimer::timeout, this, &Service::Changed);
        connect(&engine_, &Engine::changed, this, [this] {
            if (!changed_.isActive())
                changed_.start();
        });
        retry_.setSingleShot(true);
        retry_.setInterval(15000);
        connect(&retry_, &QTimer::timeout, &authority_, &ApplicationAvailabilityObserver::refresh);
        connect(&conditions_, &SyncConditionsMonitor::changed, this,
                [this] { engine_.setConditions(conditions_.conditions()); });
        connect(&authority_, &ApplicationAvailabilityObserver::changed, this, [this] {
            reconcile();
            if (!changed_.isActive())
                changed_.start();
        });
        idle_.start();
        conditions_.start();
        authority_.start();
    }

  signals:
    void Changed();

  public slots:
    QByteArray Request(const QByteArray &request)
    {
        if (!calledFromDBus() || request.size() > 8192)
            return {};
        const QString sender = message().service();
        const auto bus = connection();
        const auto action = QJsonDocument::fromJson(request).object().toVariantMap();
        const auto name = action.value("action").toString();
        // Clock can only read an already running service. It must not extend
        // Weather's lifetime, change the selected place or request a refresh.
        if (name == "cached") {
            if (action.size() != 1 || !isSessionBusPeer(bus, sender, "hyprshelld-clock.service", WEATHER_CLOCK_PATH))
                return {};
            return encode(engine_.cached());
        }
        if (name == "leave") {
            remove(sender);
            return {};
        }
        const bool reader = name == "read" || name == "refresh";
        const bool bar = reader && isSessionBusPeer(bus, sender, "hyprshelld-bard.service", WEATHER_BAR_PATH);
        const bool settings =
            name == "read" && !bar && isSessionBusPeer(bus, sender, nullptr, WEATHER_SETTINGS_PATH);
        if (!bar && !settings &&
            !isSessionBusPeer(bus, sender, "hyprshelld-weather.service", WEATHER_APP_PATH))
            return {};
        if (bar && name == "read") {
            QSet<QString> ids;
            for (const auto &id : action.value("pins").toList())
                if (id.toString().size() == 22)
                    ids.insert(id.toString());
            pins_[sender] = ids;
            updatePins();
        }
        if (!clients_.watchedServices().contains(sender)) {
            clients_.addWatchedService(sender);
            if (!bus.interface()->isServiceRegistered(sender).value()) {
                remove(sender);
                return {};
            }
            reconcile();
        }
        if (!authority_.state().available)
            return encode({{"retry", true}});
        auto result = engine_.request(action);
        reconcile();
        return encode(result);
    }

  private:
    void remove(const QString &name)
    {
        if (clients_.removeWatchedService(name)) {
            if (pins_.remove(name))
                updatePins();
            reconcile();
        }
    }
    void updatePins()
    {
        QSet<QString> ids;
        for (const auto &group : std::as_const(pins_))
            ids.unite(group);
        engine_.setPins(ids);
    }
    void reconcile()
    {
        const auto active = !clients_.watchedServices().isEmpty();
        const bool running =
            (active || engine_.background()) && authority_.state().available && authority_.state().enabled;
        const bool notify = running && engine_.background() && engine_.notifications();
        if (notify && !notificationsRequested_)
            QDBusConnection::sessionBus().asyncCall(BannerProtocol::startShellService());
        notificationsRequested_ = notify;
        engine_.setAllowed(running, active);
        const bool waiting = !authority_.state().available && (active || engine_.background());
        if (waiting && !retry_.isActive())
            retry_.start();
        else if (!waiting)
            retry_.stop();
        if (active || running || waiting)
            idle_.stop();
        else if (!idle_.isActive())
            idle_.start();
    }
    bool notificationsRequested_ = false;
    QHash<QString, QSet<QString>> pins_;
    QDBusServiceWatcher clients_;
    ApplicationAvailabilityObserver authority_;
    QTimer idle_, changed_, retry_;
    QNetworkAccessManager network_;
    Engine engine_;
    SyncConditionsMonitor conditions_;
};
} // namespace HyprShelld::Weather

int main(int argc, char **argv)
{
    using namespace HyprShelld::Weather;
    umask(0077);
    QCoreApplication app(argc, argv);
    if (argc != 1)
        return 2;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return 1;
    Service service(bus);
    if (!bus.registerObject(busPath, &service,
                            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals) ||
        !bus.registerService(busName))
        return 1;
    return app.exec();
}
#include "main.moc"
