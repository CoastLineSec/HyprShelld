#include "contact_store.h"
#include "protocol.h"
#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "component/strict_json.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QStandardPaths>
#include <QTimer>
#include <sys/stat.h>

namespace HyprShelld::Contacts {

class Engine final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Contacts1")

public:
    explicit Engine(ApplicationAvailabilityObserver &authority, const QString &directory)
        : authority_(authority), store_(directory)
    {
        disableTimeout_.setSingleShot(true);
        connect(&disableTimeout_, &QTimer::timeout, &authority_,
                &ApplicationAvailabilityObserver::refresh);
        idle_.setInterval(120000);
        connect(&idle_, &QTimer::timeout, qApp, &QCoreApplication::quit);
        idle_.start();
    }

public slots:
    QByteArray Request(const QByteArray &operation)
    {
        if (!calledFromDBus() || !connection().interface()
            || connection().interface()->serviceOwner(contactsdBus).value() != message().service()
            || !isSessionBusPeer(connection(), message().service(), "hyprshelld-contacts.service",
                                 HYPRSHELLD_CONTACTS_PATH))
            return {};
        if (disableTimeout_.isActive() || !authority_.state().available || !authority_.state().enabled)
            return encode(failure(tr("Contacts is unavailable. Check Shell Applications and try again.")));
        idle_.start();
        const auto parsed = Components::parseStrictJsonObject(operation, {requestLimit, 12});
        if (!parsed)
            return encode(failure(tr("Invalid contact request.")));
        auto reply = encode(store_.request(parsed.value->toVariantMap()));
        return reply.size() <= responseLimit ? reply : encode(failure(tr("Contact result is too large.")));
    }

    bool PrepareDisable()
    {
        if (!configCaller())
            return false;
        // A failed configuration transaction may never send CancelDisable.
        disableTimeout_.start(15000);
        return true;
    }

    void CancelDisable()
    {
        if (configCaller())
            disableTimeout_.stop();
    }

private:
    bool configCaller() const
    {
        return calledFromDBus() && connection().interface()
            && connection().interface()->serviceOwner("org.hyprshelld.Config1").value()
                == message().service();
    }
    ApplicationAvailabilityObserver &authority_;
    ContactStore store_;
    QTimer disableTimeout_;
    QTimer idle_;
};

} // namespace HyprShelld::Contacts

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    using namespace HyprShelld::Contacts;
    ::umask(0077);
    QCoreApplication app(argc, argv);
    auto bus = QDBusConnection::sessionBus();
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (!bus.isConnected() || base.isEmpty())
        return 1;
    ApplicationAvailabilityObserver authority(FirstPartyApplication::Contactsd, bus);
    Engine engine(authority, base + "/hyprshelld/contactsd");
    bool published = false;
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &app, [&] {
        if (!authority.state().available)
            return;
        if (!authority.state().enabled) {
            app.quit();
            return;
        }
        if (!published) {
            published = bus.registerObject(enginePath, &engine, QDBusConnection::ExportAllSlots)
                && bus.registerService(engineName);
            if (!published)
                app.exit(1);
        }
    });
    QTimer::singleShot(15000, &app, [&] {
        if (!published)
            app.exit(1);
    });
    authority.start();
    return app.exec();
}

#include "main.moc"
