#include "power_profiles.h"

#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString modern = QStringLiteral("org.freedesktop.UPower.PowerProfiles");
const QString legacy = QStringLiteral("net.hadess.PowerProfiles");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

QString pathFor(QString service)
{
    return u'/' + service.replace(u'.', u'/');
}

class ProfileProvider final : public QDBusVirtualObject {
public:
    QString service = modern;
    QStringList modes = {"power-saver", "balanced"};
    QString selected = "balanced";
    QString degraded, inhibited;
    QStringList writes;
    bool denied = false;
    bool signalOnWrite = true;
    bool retainSelection = false;
    bool interactive = false;
    bool delayRead = false;
    bool delayWrite = false;
    QDBusMessage heldReply;

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        const auto args = message.arguments();
        if (message.path() != pathFor(service) || message.interface() != properties
            || args.value(0) != service)
            return false;

        if (message.member() == "GetAll" && args.size() == 1) {
            QList<QVariantMap> profiles;
            for (const auto &id : modes)
                profiles.append(QVariantMap{{"Profile", id}, {"Driver", "platform_profile"}});
            QVariantMap snapshot{{"ActiveProfile", selected}, {"Profiles", QVariant::fromValue(profiles)},
                                 {"PerformanceDegraded", degraded}, {"PerformanceInhibited", inhibited}};
            const auto reply = message.createReply(QVariant::fromValue(snapshot));
            if (delayRead) {
                delayRead = false;
                heldReply = reply;
                return true;
            }
            return bus.send(reply);
        }
        if (message.member() != "Set" || message.signature() != "ssv" || args.value(1) != "ActiveProfile")
            return false;
        const QVariant value = args.at(2).value<QDBusVariant>().variant();
        if (value.metaType() != QMetaType::fromType<QString>() || !modes.contains(value.toString()))
            return bus.send(message.createErrorReply(QDBusError::InvalidArgs, "Unsupported profile"));
        writes.append(value.toString());
        interactive = message.isInteractiveAuthorizationAllowed();
        if (denied)
            return bus.send(message.createErrorReply(QDBusError::AccessDenied, "Permission denied"));
        if (delayWrite) {
            heldReply = message.createReply();
            return true;
        }
        if (!retainSelection)
            selected = value.toString();
        if (signalOnWrite)
            announce(bus, {{"ActiveProfile", selected}});
        return bus.send(message.createReply());
    }

    bool announce(const QDBusConnection &bus, const QVariantMap &changed = {}, const QStringList &invalidated = {})
    {
        auto signal = QDBusMessage::createSignal(pathFor(service), properties, "PropertiesChanged");
        signal << service << changed << invalidated;
        return bus.send(signal);
    }
};
}

class PowerProfilesTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        qDBusRegisterMetaType<QList<QVariantMap>>();
        QVERIFY(providerBus.registerVirtualObject(pathFor(modern), &provider));
        QVERIFY(providerBus.registerVirtualObject(pathFor(legacy), &provider));
        QVERIFY(replacementBus.registerVirtualObject(pathFor(modern), &replacement));
    }

    void init()
    {
        provider.service = modern;
        provider.modes = {"power-saver", "balanced"};
        provider.selected = "balanced";
        provider.degraded.clear();
        provider.inhibited.clear();
        provider.writes.clear();
        provider.denied = false;
        provider.signalOnWrite = true;
        provider.retainSelection = false;
        provider.interactive = false;
        provider.delayRead = false;
        provider.delayWrite = false;
        provider.heldReply = {};
    }

    void cleanup()
    {
        providerBus.unregisterService(modern);
        providerBus.unregisterService(legacy);
        replacementBus.unregisterService(modern);
    }

    void tracksMachineProfile_data()
    {
        QTest::addColumn<QString>("service");
        QTest::newRow("current") << modern;
        QTest::newRow("legacy") << legacy;
    }

    void tracksMachineProfile()
    {
        QFETCH(QString, service);
        provider.service = service;
        PowerProfiles settings(clientBus), widget(clientBus);
        settings.setActive(true);
        QVERIFY(!settings.available());
        QVERIFY(providerBus.registerService(service));
        QTRY_COMPARE(settings.profiles(), provider.modes);
        QCOMPARE(settings.activeProfile(), QStringLiteral("balanced"));
        QVERIFY(!widget.available());
        widget.setActive(true);
        QTRY_VERIFY(widget.available());

        settings.selectProfile("performance");
        settings.selectProfile("balanced");
        QCOMPARE(provider.writes.size(), 0);
        settings.selectProfile("power-saver");
        QTRY_COMPARE(widget.activeProfile(), QStringLiteral("power-saver"));
        QTRY_COMPARE(settings.activeProfile(), QStringLiteral("power-saver"));
        QTRY_VERIFY(!settings.busy());
        QCOMPARE(provider.writes, QStringList{"power-saver"});
        QVERIFY(provider.interactive);

        provider.selected = "balanced";
        QVERIFY(provider.announce(providerBus, {}, {"ActiveProfile"}));
        QTRY_COMPARE(widget.activeProfile(), QStringLiteral("balanced"));
        QTRY_COMPARE(settings.activeProfile(), QStringLiteral("balanced"));
        widget.setActive(false);
        QVERIFY(!widget.available());
        QVERIFY(providerBus.unregisterService(service));
        QTRY_VERIFY(!settings.available());
        QVERIFY(settings.profiles().isEmpty());
        QCOMPARE(provider.writes.size(), 1);
    }

    void errorAndConfirmedReadback()
    {
        QVERIFY(providerBus.registerService(modern));
        PowerProfiles reader(clientBus);
        reader.setActive(true);
        QTRY_VERIFY(reader.available());
        provider.denied = true;
        reader.selectProfile("power-saver");
        QTRY_VERIFY(!reader.errorText().isEmpty());
        QVERIFY(!reader.busy());
        QCOMPARE(reader.activeProfile(), QStringLiteral("balanced"));

        provider.denied = false;
        provider.signalOnWrite = false;
        provider.delayRead = true;
        reader.selectProfile("power-saver");
        QTRY_COMPARE(provider.heldReply.type(), QDBusMessage::ReplyMessage);
        QVERIFY(reader.busy());
        QCOMPARE(reader.activeProfile(), QStringLiteral("balanced"));
        QVERIFY(providerBus.send(provider.heldReply));
        QTRY_VERIFY(!reader.busy());
        QCOMPARE(reader.activeProfile(), QStringLiteral("power-saver"));
        QVERIFY(reader.errorText().isEmpty());
    }

    void serviceRetainsPreviousSelection()
    {
        provider.retainSelection = true;
        QVERIFY(providerBus.registerService(modern));
        PowerProfiles reader(clientBus);
        reader.setActive(true);
        QTRY_VERIFY(reader.available());
        reader.selectProfile("power-saver");
        QTRY_VERIFY(!reader.busy());
        QCOMPARE(provider.writes, QStringList{"power-saver"});
        QCOMPARE(reader.activeProfile(), QStringLiteral("balanced"));
        QVERIFY(!reader.errorText().isEmpty());
    }

    void performanceAvailability()
    {
        provider.modes.append("performance");
        provider.inhibited = "legacy restriction";
        QVERIFY(providerBus.registerService(modern));
        PowerProfiles reader(clientBus);
        reader.setActive(true);
        QTRY_VERIFY(reader.available());
        QCOMPARE(reader.performanceInhibited(), provider.inhibited);
        reader.selectProfile("performance");
        provider.inhibited.clear();
        provider.degraded = "high-operating-temperature";
        QVERIFY(provider.announce(providerBus, {{"PerformanceInhibited", provider.inhibited},
                                                {"PerformanceDegraded", provider.degraded}}));
        QTRY_COMPARE(reader.performanceDegraded(), provider.degraded);
        QVERIFY(reader.performanceInhibited().isEmpty());
        QVERIFY(provider.writes.isEmpty());
        reader.selectProfile("performance");
        QTRY_COMPARE(reader.activeProfile(), QStringLiteral("performance"));
    }

    void replacementDuringWrite()
    {
        QVERIFY(providerBus.registerService(modern));
        PowerProfiles reader(clientBus);
        reader.setActive(true);
        QTRY_VERIFY(reader.available());
        provider.delayWrite = true;
        reader.selectProfile("power-saver");
        QTRY_COMPARE(provider.heldReply.type(), QDBusMessage::ReplyMessage);
        reader.selectProfile("power-saver");
        QCOMPARE(provider.writes.size(), 1);
        QVERIFY(providerBus.unregisterService(modern));
        replacement.selected = "balanced";
        QVERIFY(replacementBus.registerService(modern));
        QTRY_VERIFY(!reader.busy() && reader.available());
        QVERIFY(providerBus.send(provider.heldReply));
        QTest::qWait(40);
        QCOMPARE(reader.activeProfile(), replacement.selected);
        QVERIFY(!reader.errorText().isEmpty());
        QVERIFY(replacement.writes.isEmpty());
    }

    void ignoresPreviousOwner()
    {
        provider.delayRead = true;
        QVERIFY(providerBus.registerService(modern));
        PowerProfiles reader(clientBus);
        reader.setActive(true);
        QTRY_COMPARE(provider.heldReply.type(), QDBusMessage::ReplyMessage);
        QVERIFY(providerBus.unregisterService(modern));
        replacement.selected = "power-saver";
        QVERIFY(replacementBus.registerService(modern));
        QTRY_COMPARE(reader.activeProfile(), replacement.selected);
        QVERIFY(providerBus.send(provider.heldReply));
        QVERIFY(provider.announce(providerBus, {{"ActiveProfile", provider.selected}}));
        QTest::qWait(40);
        QCOMPARE(reader.activeProfile(), replacement.selected);
    }

private:
    ProfileProvider provider, replacement;
    QDBusConnection providerBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "profiles-first");
    QDBusConnection replacementBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "profiles-second");
    QDBusConnection clientBus = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(PowerProfilesTest)
#include "power_profiles_test.moc"
