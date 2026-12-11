#include "tray_client.h"

#include <QBuffer>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QImage>
#include <QTest>

using HyprShelld::TrayClient;

namespace {
const QString server = QStringLiteral("org.hyprshelld.Tray1");
const QString path = QStringLiteral("/org/hyprshelld/Tray1");
const QString renderer = QStringLiteral("org.hyprshelld.TrayRenderer1");

QByteArray icon()
{
    QByteArray bytes;
    QBuffer output(&bytes);
    output.open(QIODevice::WriteOnly);
    QImage image(16, 16, QImage::Format_ARGB32);
    image.fill(Qt::red);
    image.save(&output, "PNG");
    return bytes;
}

QVariantMap row(int position, const QString &title, bool menu)
{
    return {{"Position", position}, {"Id", "same-id"}, {"Title", title},
            {"Status", "NeedsAttention"}, {"ToolTip", "Status text"},
            {"IconName", "mail-unread"}, {"IconPng", icon()},
            {"HasMenu", menu}, {"ItemIsMenu", menu}};
}

QVariantMap entry(int id, const QString &label, bool children = false, bool enabled = true)
{
    return {{"Id", id}, {"Label", label}, {"HasChildren", children}, {"Enabled", enabled},
            {"Separator", label.isEmpty()}, {"ToggleType", "checkmark"}, {"ToggleState", 1}};
}
}

class TrayHost final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Tray1")

public:
    QVariantMap snapshot{{"b", row(0, "First", false)}, {"a", row(1, "Second", true)}};
    QList<int> requests;
    QVariantList action;
    QString revision = "initial";
    int reads = 0;
    bool delayItems = false;
    bool delayMenu = false;
    bool malformedMenu = false;
    QDBusMessage pending;

public slots:
    QVariantMap GetItems()
    {
        ++reads;
        if (delayItems) {
            delayItems = false;
            setDelayedReply(true);
            pending = message().createReply(QVariantList{snapshot});
        }
        return snapshot;
    }

    QVariantMap GetMenu(const QString &token, int parent)
    {
        requests << parent;
        QVariantList entries;
        if (!parent) {
            entries = {entry(1, token + " " + revision), entry(2, "Submenu", true),
                       entry(3, "Disabled", false, false), entry(4, "")};
        } else {
            entries = {entry(-5, "Submenu action")};
        }
        if (malformedMenu)
            entries.append(entries.first());
        const QVariantMap result{{"Entries", entries}, {"Revision", revision}};
        if (delayMenu) {
            delayMenu = false;
            setDelayedReply(true);
            pending = message().createReply(QVariantList{result});
        }
        return result;
    }

    void Activate(const QString &token, int x, int y) { action = {"activate", token, x, y}; }
    void ContextMenu(const QString &token, int x, int y) { action = {"context", token, x, y}; }
    void ActivateMenuItem(const QString &token, const QString &version, int id)
    {
        action = {"menu", token, version, id};
    }

signals:
    void ItemsChanged();
    void MenuChanged(const QString &token);
};

class TrayClientTest final : public QObject {
    Q_OBJECT

    QDBusConnection bus_ = QDBusConnection::sessionBus();

    QString holder() const { return bus_.interface()->serviceOwner(renderer).value(); }
    bool publish(TrayHost &host)
    {
        return bus_.registerObject(path, &host, QDBusConnection::ExportAllContents)
            && bus_.registerService(server);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(bus_.isConnected());
        QCOMPARE(bus_.interface()->activatableServiceNames().value(),
                 QStringList{"org.freedesktop.DBus"});
    }

    void cleanup()
    {
        bus_.unregisterObject(path);
        bus_.unregisterService(server);
        bus_.unregisterService(renderer);
        QTRY_VERIFY(holder().isEmpty());
    }

    void rendererLeaseFollowsDemandAndRespectsAnExistingHolder()
    {
        TrayHost host;
        QVERIFY(publish(host));
        TrayClient client;
        QVERIFY(!client.enabled());
        QVERIFY(holder().isEmpty());
        QVERIFY(bus_.registerService(renderer));
        client.setEnabled(true);
        QCOMPARE(holder(), bus_.baseService());
        QVERIFY(!client.available());
        QCOMPARE(host.reads, 0);
        QVERIFY(bus_.unregisterService(renderer));
        QTRY_VERIFY(client.available());
        QVERIFY(!holder().isEmpty());
        client.setEnabled(false);
        QTRY_VERIFY(holder().isEmpty());
        QVERIFY(client.items().isEmpty());
        QVERIFY(!client.available());
        client.setEnabled(true);
        QTRY_COMPARE(client.items().size(), 2);
        QVERIFY(client.openMenu("a"));
        client.setEnabled(false);
        QVERIFY(client.menuToken().isEmpty());
        QVERIFY(!client.menuBusy());
        QVERIFY(!client.activate("b", 0, 0));
    }

    void projectsOnlyValidatedItemsAndRoutesByRegistration()
    {
        TrayHost host;
        auto first = row(0, "First", false);
        first["IconName"] = "file:///tmp/unsafe.svg";
        host.snapshot["b"] = first;
        auto second = row(1, "Second", true);
        second["IconPng"] = QByteArray("not a PNG");
        host.snapshot["a"] = second;
        TrayClient client;
        client.setEnabled(true);
        QVERIFY(!client.available());
        QVERIFY(publish(host));
        QTRY_COMPARE(client.items().size(), 2);
        const auto one = client.items().first().toMap();
        const auto two = client.items().last().toMap();
        QCOMPARE(one.value("token"), "b");
        QCOMPARE(two.value("token"), "a");
        QCOMPARE(one.value("id"), two.value("id"));
        QCOMPARE(one.value("status"), "NeedsAttention");
        QCOMPARE(one.value("toolTip"), "Status text");
        QVERIFY(one.value("iconName").toString().isEmpty());
        QVERIFY(one.value("iconSource").toString().startsWith("data:image/png;base64,"));
        QCOMPARE(two.value("iconName"), "mail-unread");
        QVERIFY(two.value("iconSource").toString().isEmpty());
        QVERIFY(!client.activate("a", 1, 2));
        QVERIFY(!client.activate("missing", 1, 2));
        QVERIFY(!client.contextMenu("a", 1, 2));
        QVERIFY(!client.openMenu("b"));
        QVERIFY(client.activate("b", -12, 42));
        QTRY_COMPARE(host.action, QVariantList({"activate", "b", -12, 42}));
        QVERIFY(client.contextMenu("b", 29, 10));
        QTRY_COMPARE(host.action, QVariantList({"context", "b", 29, 10}));
        host.snapshot["b"] = row(1, "Duplicate position", false);
        emit host.ItemsChanged();
        QTRY_VERIFY(!client.available());
        QVERIFY(client.items().isEmpty());
        host.snapshot["b"] = row(0, "Restored", false);
        emit host.ItemsChanged();
        QTRY_VERIFY(client.available());
        QTRY_COMPARE(client.items().first().toMap().value("title"), "Restored");
    }

    void menuNavigationInvalidationAndActions()
    {
        TrayHost host;
        QVERIFY(publish(host));
        TrayClient client;
        client.setEnabled(true);
        QTRY_VERIFY(client.available());
        QVERIFY(client.openMenu("a"));
        QVERIFY(client.menuBusy());
        QVERIFY(!client.trigger(1));
        QTRY_COMPARE(client.menuEntries().size(), 4);
        QCOMPARE(client.menuToken(), "a");
        QCOMPARE(client.menuEntries().first().toMap().value("toggleState"), 1);
        QVERIFY(!client.menuCanGoBack());
        QVERIFY(!client.enterSubmenu(1));
        QVERIFY(!client.trigger(2));
        QVERIFY(!client.trigger(3));
        QVERIFY(!client.trigger(4));
        QVERIFY(!client.trigger(999));
        QVERIFY(client.enterSubmenu(2));
        QTRY_COMPARE(client.menuEntries().size(), 1);
        QCOMPARE(client.menuEntries().first().toMap().value("id"), -5);
        QVERIFY(client.menuCanGoBack());
        QVERIFY(client.back());
        QTRY_COMPARE(client.menuEntries().size(), 4);
        QCOMPARE(host.requests, QList<int>({0, 2, 0}));
        host.revision = "renewed";
        emit host.MenuChanged("a");
        QTRY_COMPARE(host.requests.size(), 4);
        QTRY_VERIFY(!client.menuBusy());
        QCOMPARE(client.menuEntries().first().toMap().value("label"), "a renewed");
        QVERIFY(client.trigger(1));
        QVERIFY(client.menuToken().isEmpty());
        QVERIFY(!client.trigger(1));
        QTRY_COMPARE(host.action, QVariantList({"menu", "a", "renewed", 1}));
    }

    void delayedPageCannotOverwriteANewMenuOrReopenARemovedItem()
    {
        TrayHost host;
        host.snapshot["b"] = row(0, "First", true);
        QVERIFY(publish(host));
        TrayClient client;
        client.setEnabled(true);
        QTRY_VERIFY(client.available());
        host.delayMenu = true;
        QVERIFY(client.openMenu("a"));
        QTRY_COMPARE(host.requests.size(), 1);
        QVERIFY(client.openMenu("b"));
        QTRY_VERIFY(!client.menuBusy());
        QVERIFY(bus_.send(host.pending));
        host.snapshot.remove("a");
        host.snapshot["b"] = row(0, "Renamed", true);
        emit host.ItemsChanged();
        QTRY_COMPARE(client.items().size(), 1);
        QCOMPARE(client.menuToken(), "b");
        QCOMPARE(client.menuEntries().first().toMap().value("label"), "b initial");
        host.malformedMenu = true;
        emit host.MenuChanged("b");
        QTRY_VERIFY(!client.menuError().isEmpty());
        QVERIFY(client.menuEntries().isEmpty());
        QVERIFY(!client.trigger(1));

        host.delayMenu = true;
        host.malformedMenu = false;
        QVERIFY(client.openMenu("b"));
        QTRY_COMPARE(host.requests.size(), 4);
        host.snapshot.clear();
        emit host.ItemsChanged();
        QTRY_VERIFY(client.menuToken().isEmpty());
        QVERIFY(bus_.send(host.pending));
        host.snapshot["c"] = row(0, "Third", true);
        emit host.ItemsChanged();
        QTRY_COMPARE(client.items().size(), 1);
        QVERIFY(client.menuToken().isEmpty());
        QVERIFY(client.menuEntries().isEmpty());
    }

    void ownerLossClearsAndDiscardsAnEarlierSession()
    {
        TrayHost host;
        QVERIFY(publish(host));
        TrayClient client;
        client.setEnabled(true);
        QTRY_VERIFY(client.available());
        QVERIFY(client.openMenu("a"));
        QTRY_COMPARE(client.menuEntries().size(), 4);
        host.delayItems = true;
        emit host.ItemsChanged();
        QTRY_VERIFY(!host.delayItems);
        QVERIFY(bus_.unregisterService(server));
        QTRY_VERIFY(!client.available());
        QVERIFY(client.items().isEmpty());
        QVERIFY(client.menuToken().isEmpty());
        QVERIFY(!holder().isEmpty());
        host.snapshot = {{"new", row(0, "Restarted", true)}};
        QVERIFY(bus_.registerService(server));
        QTRY_VERIFY(client.available());
        QVERIFY(bus_.send(host.pending));
        QVERIFY(client.openMenu("new"));
        QTRY_COMPARE(client.menuEntries().size(), 4);
        QCOMPARE(client.items().size(), 1);
        QCOMPARE(client.items().first().toMap().value("token"), "new");
    }

    void renewedNameOnSameConnectionNeedsAFreshSnapshot()
    {
        TrayHost host;
        QVERIFY(publish(host));
        TrayClient client;
        client.setEnabled(true);
        QTRY_VERIFY(client.available());
        QVERIFY(client.openMenu("a"));
        QTRY_COMPARE(client.menuEntries().size(), 4);
        // Both bus notifications may be queued before the client runs again.
        // The unique owner alone cannot distinguish these two registrations.
        QVERIFY(bus_.unregisterService(server));
        host.snapshot = {{"fresh", row(0, "Reacquired", true)}};
        QVERIFY(bus_.registerService(server));
        QTRY_COMPARE(client.items().size(), 1);
        QCOMPARE(client.items().first().toMap().value("token"), "fresh");
        QVERIFY(client.menuToken().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TrayClientTest)
#include "tray_client_test.moc"
