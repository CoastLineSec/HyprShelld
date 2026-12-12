#include "coordinator/components/area_catalog.h"
#include "coordinator/components/portal_area_provider.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QProcess>
#include <QTest>
#include <optional>

namespace {

const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
const QString desktop = QStringLiteral("/org/freedesktop/portal/desktop");
const QString location = QStringLiteral("org.freedesktop.portal.Location");
const QString request = QStringLiteral("org.freedesktop.portal.Request");
const QString session = QStringLiteral("org.freedesktop.portal.Session");
const QString fixture = QStringLiteral("org.example.PortalFixture");

class FakePortal final : public QDBusVirtualObject {
public:
    explicit FakePortal(QString mode) : mode_(std::move(mode)) {}
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override
    {
        const auto args = msg.arguments();
        if (msg.interface() == fixture && msg.member() == u"Counts") {
            bus.send(msg.createReply(QVariantList{created_, started_, sessionClosed_, requestClosed_, accuracy_}));
        } else if (msg.interface() == fixture && msg.member() == u"FinishCreation" && delayed_) {
            bus.send(delayed_->createReply(QVariant::fromValue(QDBusObjectPath(sessionPath_))));
            delayed_.reset();
            bus.send(msg.createReply());
        } else if (msg.interface() == u"org.freedesktop.DBus.Properties" && msg.member() == u"Get"
                   && args == QVariantList{location, QStringLiteral("version")}) {
            bus.send(msg.createReply(QVariant::fromValue(QDBusVariant(1u))));
        } else if (msg.interface() == location && msg.member() == u"CreateSession") {
            const auto options = qdbus_cast<QVariantMap>(args.value(0));
            username_ = msg.service().sliced(1).replace(u'.', u'_');
            sessionPath_ = desktop + QStringLiteral("/session/") + username_ + u'/'
                + options.value(QStringLiteral("session_handle_token")).toString();
            accuracy_ = options.value(QStringLiteral("accuracy")).toUInt();
            ++created_;
            if (mode_ == u"delay-create") delayed_ = msg;
            else bus.send(msg.createReply(QVariant::fromValue(QDBusObjectPath(sessionPath_))));
        } else if (msg.interface() == location && msg.member() == u"Start"
                   && args.value(0).value<QDBusObjectPath>().path() == sessionPath_) {
            ++started_;
            const auto options = qdbus_cast<QVariantMap>(args.value(2));
            requestPath_ = desktop + QStringLiteral("/request/") + username_ + u'/'
                + options.value(QStringLiteral("handle_token")).toString();
            if (mode_ == u"lost") {
                bus.send(msg.createReply(QVariant::fromValue(QDBusObjectPath(requestPath_))));
                QTimer::singleShot(0, this, [connection = bus]() mutable { connection.unregisterService(portal); });
                return true;
            }
            if (mode_ != u"hold") {
                auto update = QDBusMessage::createTargetedSignal(msg.service(), desktop, location, QStringLiteral("LocationUpdated"));
                QVariantMap data{{"Latitude", 42.3314}, {"Longitude", -83.0458}, {"Accuracy", 2500.0},
                                 {"Description", QStringLiteral("Private provider description must not escape")}};
                if (mode_ == u"malformed") data["Latitude"] = QStringLiteral("42.3314");
                update << QVariant::fromValue(QDBusObjectPath(sessionPath_)) << data;
                bus.send(update); // An initial fix may arrive before Start's response or method reply.
                auto response = QDBusMessage::createTargetedSignal(msg.service(), requestPath_, request, QStringLiteral("Response"));
                response << (mode_ == u"deny" ? 1u : 0u) << QVariantMap{};
                bus.send(response);
            }
            bus.send(msg.createReply(QVariant::fromValue(QDBusObjectPath(requestPath_))));
        } else if (msg.interface() == session && msg.member() == u"Close" && msg.path() == sessionPath_) {
            ++sessionClosed_;
            bus.send(msg.createReply());
        } else if (msg.interface() == request && msg.member() == u"Close" && msg.path() == requestPath_) {
            ++requestClosed_;
            bus.send(msg.createReply());
        } else {
            return false;
        }
        return true;
    }
private:
    QString mode_, username_, sessionPath_, requestPath_;
    std::optional<QDBusMessage> delayed_;
    uint created_ = 0, started_ = 0, sessionClosed_ = 0, requestClosed_ = 0, accuracy_ = 0;
};

class PortalAreaTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QProcess child_;

    void start(const QString &mode)
    {
        child_.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--portal"), mode});
        QVERIFY(child_.waitForStarted());
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(portal).value());
    }

    QVariantList control(const QString &method)
    {
        auto call = QDBusMessage::createMethodCall(portal, desktop, fixture, method);
        const auto result = bus_.call(call, QDBus::Block, 1000);
        return result.arguments();
    }
private slots:
    void cleanup()
    {
        if (child_.state() != QProcess::NotRunning) {
            child_.terminate();
            QVERIFY(child_.waitForFinished());
        }
    }

    void readsOnlyOneArea_data()
    {
        QTest::addColumn<QString>("mode");
        for (const auto *mode : {"allow", "deny", "malformed", "lost"})
            QTest::newRow(mode) << QString::fromLatin1(mode);
    }
    void readsOnlyOneArea()
    {
        QFETCH(QString, mode);
        start(mode);
        HyprShelld::PortalAreaProvider provider(bus_);
        QCOMPARE(provider.available(), HyprShelld::hasOfflineAreaCatalog());
        QCOMPARE(control(QStringLiteral("Counts")).value(0).toUInt(), 0u);
        QStringList delivered;
        provider.locate([&](QString label) { delivered << label; });
        QTRY_COMPARE(delivered.size(), 1);
        const auto expected = mode == u"allow"
            ? HyprShelld::approximateAreaLabel(42.3314, -83.0458, 2500.0) : QString{};
        QCOMPARE(delivered.first(), expected);
        if (mode != u"lost") {
            QTRY_VERIFY(control(QStringLiteral("Counts")).value(2).toUInt() >= 1u);
            const auto counts = control(QStringLiteral("Counts"));
            QCOMPARE(counts.at(0).toUInt(), 1u);
            QCOMPARE(counts.at(1).toUInt(), 1u);
            QCOMPARE(counts.at(4).toUInt(), 2u);
        }
    }

    void withdrawingConsentStopsPlatformRequest()
    {
        start(QStringLiteral("hold"));
        HyprShelld::PortalAreaProvider provider(bus_);
        bool delivered = false;
        provider.locate([&](QString) { delivered = true; });
        QTRY_COMPARE(control(QStringLiteral("Counts")).value(1).toUInt(), 1u);
        provider.cancel();
        QTRY_VERIFY(control(QStringLiteral("Counts")).value(2).toUInt() >= 1u);
        QTRY_VERIFY(control(QStringLiteral("Counts")).value(3).toUInt() >= 1u);
        QVERIFY(!delivered);
    }

    void cancellingDuringCreationClosesLateSession()
    {
        start(QStringLiteral("delay-create"));
        HyprShelld::PortalAreaProvider provider(bus_);
        bool delivered = false;
        provider.locate([&](QString) { delivered = true; });
        QTRY_COMPARE(control(QStringLiteral("Counts")).value(0).toUInt(), 1u);
        provider.cancel();
        QTRY_COMPARE(control(QStringLiteral("Counts")).value(2).toUInt(), 1u);
        control(QStringLiteral("FinishCreation"));
        QTRY_COMPARE(control(QStringLiteral("Counts")).value(2).toUInt(), 2u);
        QCOMPARE(control(QStringLiteral("Counts")).value(1).toUInt(), 0u);
        QVERIFY(!delivered);
    }
};

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) == u"--portal") {
        auto bus = QDBusConnection::sessionBus();
        FakePortal fake(app.arguments().value(2));
        if (!bus.registerVirtualObject(desktop, &fake, QDBusConnection::SubPath)
            || !bus.registerService(portal)) return 1;
        return app.exec();
    }
    PortalAreaTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "portal_area_provider_test.moc"
