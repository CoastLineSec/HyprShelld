#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusVariant>
#include <QPoint>
#include <QProcess>
#include <QTest>

namespace {
const QString renderer = QStringLiteral("org.hyprshelld.TrayRenderer1");
const QString tray = QStringLiteral("org.hyprshelld.Tray1");
const QString trayPath = QStringLiteral("/org/hyprshelld/Tray1");
const QString watcher = QStringLiteral("org.kde.StatusNotifierWatcher");
const QString watcherPath = QStringLiteral("/StatusNotifierWatcher");
const QString itemPath = QStringLiteral("/StatusNotifierItem");
const QString appName = QStringLiteral("org.kde.StatusNotifierItem-111-1");

// Each application must have its own unique bus owner, even when Id is identical.
struct Peer {
    explicit Peer(const QString &name)
        : bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, name)) {}
    ~Peer() { QDBusConnection::disconnectFromBus(bus.name()); }
    QDBusConnection bus;
};

QDBusMessage call(const QDBusConnection &bus, const QString &name, const QString &path,
                  const QString &interface, const QString &method, const QVariantList &args = {})
{
    auto request = QDBusMessage::createMethodCall(name, path, interface, method);
    request.setAutoStartService(false);
    request.setArguments(args);
    // Dispatch any incoming GetAll calls to our test application during registration.
    return bus.call(request, QDBus::BlockWithGui, 2000);
}

QDBusMessage registerItem(const QDBusConnection &app, const QString &address)
{
    return call(app, watcher, watcherPath, watcher, "RegisterStatusNotifierItem", {address});
}

QDBusMessage activate(const QDBusConnection &client, const QString &token)
{
    return call(client, tray, trayPath, tray, "Activate", {token, 17, 42});
}
}

// Keep the wire signatures identical to StatusNotifierItem and DBusMenu.
struct IconPixmap {
    int width = 0;
    int height = 0;
    QByteArray bytes;
};
struct ItemToolTip {
    QString title;
    QString description;
};
struct MenuNode {
    int id = 0;
    QVariantMap properties;
    QVariantList children;
};
Q_DECLARE_METATYPE(IconPixmap)
Q_DECLARE_METATYPE(ItemToolTip)
Q_DECLARE_METATYPE(MenuNode)

QDBusArgument &operator<<(QDBusArgument &arg, const IconPixmap &icon)
{
    arg.beginStructure();
    arg << icon.width << icon.height << icon.bytes;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, IconPixmap &icon)
{
    arg.beginStructure();
    arg >> icon.width >> icon.height >> icon.bytes;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const ItemToolTip &tip)
{
    arg.beginStructure();
    arg << QString{} << QList<IconPixmap>{} << tip.title << tip.description;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, ItemToolTip &tip)
{
    QString icon;
    QList<IconPixmap> images;
    arg.beginStructure();
    arg >> icon >> images >> tip.title >> tip.description;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const MenuNode &node)
{
    arg.beginStructure();
    arg << node.id << node.properties << node.children;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, MenuNode &node)
{
    arg.beginStructure();
    arg >> node.id >> node.properties >> node.children;
    arg.endStructure();
    return arg;
}

class TestMenu final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.canonical.dbusmenu")
public:
    QList<int> about;
    QList<int> clicks;
    int depth = -1;
    bool duplicate = false;

public slots:
    bool AboutToShow(int parent)
    {
        about.append(parent);
        return true;
    }

    uint GetLayout(int parent, int requestedDepth, const QStringList &, MenuNode &root)
    {
        depth = requestedDepth;
        root.id = parent;
        const auto add = [&root](int id, const QVariantMap &properties) {
            root.children.append(QVariant::fromValue(MenuNode{id, properties, {}}));
        };
        if (parent == 0) {
            add(1, {{"label", "_A__B"}, {"toggle-type", "checkmark"}, {"toggle-state", 1}});
            add(2, {{"label", "Hidden"}, {"visible", false}});
            add(3, {{"type", "separator"}});
            add(4, {{"label", "Disabled"}, {"enabled", false}});
            add(5, {{"label", "More"}, {"children-display", "submenu"}});
            if (duplicate)
                add(1, {{"label", "Duplicate"}});
        } else if (parent == 5) {
            add(6, {{"label", QString(800, u'R')}, {"toggle-type", "radio"}, {"toggle-state", 0}});
        }
        return 7;
    }

    void Event(int id, const QString &event, const QDBusVariant &data, uint)
    {
        if (event == QStringLiteral("clicked") && data.variant() == QVariant(0))
            clicks.append(id);
    }
signals:
    void LayoutUpdated(uint revision, int parent);
};

class TrayApplication final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")
    Q_PROPERTY(QString Id MEMBER id)
    Q_PROPERTY(QString Title MEMBER title)
    Q_PROPERTY(QString Status MEMBER status)
    Q_PROPERTY(QString IconName MEMBER icon)
    Q_PROPERTY(bool ItemIsMenu MEMBER menuOnly)
    Q_PROPERTY(QDBusObjectPath Menu MEMBER menu)
    Q_PROPERTY(QString AttentionIconName MEMBER attention)
    Q_PROPERTY(QList<IconPixmap> IconPixmap READ images)
    Q_PROPERTY(ItemToolTip ToolTip READ toolTip)

public:
    QString id = QStringLiteral("shared-id");
    QString title = QStringLiteral("First");
    QString status = QStringLiteral("Active");
    QString icon = QStringLiteral("network-idle");
    bool menuOnly = false;
    QDBusObjectPath menu{QStringLiteral("/NO_DBUSMENU")};
    QString attention;
    QList<IconPixmap> icons;
    ItemToolTip tip;
    QList<IconPixmap> images() const { return icons; }
    ItemToolTip toolTip() const { return tip; }
    QList<QPoint> contexts;
    QList<QPoint> activations;

public slots:
    void ContextMenu(int x, int y) { contexts.append(QPoint(x, y)); }
    void Activate(int x, int y) { activations.append(QPoint(x, y)); }

signals:
    void NewTitle();
    void NewToolTip();
    void NewStatus(const QString &state);
};

class OtherWatcher final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems MEMBER entries)

public:
    QStringList entries;
    QString host;

public slots:
    void RegisterStatusNotifierHost(const QString &name) { host = name; }

signals:
    void StatusNotifierItemRegistered(const QString &address);
    void StatusNotifierItemUnregistered(const QString &address);
};

class TrayChanges final : public QObject {
    Q_OBJECT
public:
    int count = 0;
public slots:
    void changed() { ++count; }
};

class TrayDbusTest final : public QObject {
    Q_OBJECT

    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QProcess daemon_;

    QString owner(const QString &name) const
    {
        return bus_.interface()->serviceOwner(name).value();
    }

    bool startHost()
    {
        daemon_.start(QStringLiteral(HYPRSHELLD_TRAYD_EXECUTABLE), {});
        return daemon_.waitForStarted(2000) && QTest::qWaitFor([this] {
            return !owner(tray).isEmpty() && !owner(watcher).isEmpty();
        }, 3000);
    }

    QVariantMap items() const
    {
        const QDBusReply<QVariantMap> reply = call(bus_, tray, trayPath, tray, "GetItems");
        if (!reply.isValid())
            QTest::qFail(qPrintable(reply.error().message()), __FILE__, __LINE__);
        return reply.value();
    }

    QVariantMap item(const QString &token) const
    {
        return qdbus_cast<QVariantMap>(items().value(token));
    }

    QVariant watcherProperty(const QString &property) const
    {
        const QDBusReply<QDBusVariant> reply = call(bus_, watcher, watcherPath,
            "org.freedesktop.DBus.Properties", "Get", {watcher, property});
        if (!reply.isValid())
            QTest::qFail(qPrintable(reply.error().message()), __FILE__, __LINE__);
        return reply.value().variant();
    }

private slots:
    void initTestCase()
    {
        qDBusRegisterMetaType<IconPixmap>();
        qDBusRegisterMetaType<QList<IconPixmap>>();
        qDBusRegisterMetaType<ItemToolTip>();
        qDBusRegisterMetaType<MenuNode>();
        QVERIFY(bus_.isConnected());
        QCOMPARE(bus_.interface()->activatableServiceNames().value(),
                 QStringList{"org.freedesktop.DBus"});
        daemon_.setProcessChannelMode(QProcess::ForwardedChannels);
    }

    void cleanup()
    {
        if (owner(renderer) == bus_.baseService())
            bus_.unregisterService(renderer);
        if (daemon_.state() != QProcess::NotRunning && !daemon_.waitForFinished(2000)) {
            daemon_.kill();
            daemon_.waitForFinished(2000);
        }
        QTRY_VERIFY(owner(tray).isEmpty() && owner(watcher).isEmpty());
    }

    void requiresRendererAndWithdrawsOnRelease()
    {
        daemon_.start(QStringLiteral(HYPRSHELLD_TRAYD_EXECUTABLE), {});
        QVERIFY(daemon_.waitForStarted(2000));
        QTRY_COMPARE(daemon_.state(), QProcess::NotRunning);
        QCOMPARE(daemon_.exitStatus(), QProcess::NormalExit);
        QCOMPARE(daemon_.exitCode(), 0);
        QVERIFY(owner(tray).isEmpty() && owner(watcher).isEmpty());

        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        QCOMPARE(owner(watcher), owner(tray));
        QVERIFY(watcherProperty("IsStatusNotifierHostRegistered").toBool());
        QVERIFY(items().isEmpty());
        QVERIFY(bus_.unregisterService(renderer));
        QTRY_COMPARE(daemon_.state(), QProcess::NotRunning);
        QCOMPARE(daemon_.exitStatus(), QProcess::NormalExit);
        QCOMPARE(daemon_.exitCode(), 0);
        QTRY_VERIFY(owner(tray).isEmpty() && owner(watcher).isEmpty());
    }

    void rendererHandoffTransfersAuthorityWithoutRestart()
    {
        using Bus = QDBusConnectionInterface;
        QCOMPARE(bus_.interface()->registerService(renderer, Bus::DontQueueService,
                                                   Bus::AllowReplacement).value(),
                 Bus::ServiceRegistered);
        QVERIFY(startHost());
        const auto original = owner(tray);
        Peer appBus("handoff-app");
        TrayApplication app;
        QVERIFY(appBus.bus.registerObject(itemPath, &app, QDBusConnection::ExportAllContents));
        QCOMPARE(registerItem(appBus.bus, itemPath).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        const auto token = items().firstKey();

        Peer next("new-renderer");
        QCOMPARE(next.bus.interface()->registerService(renderer, Bus::ReplaceExistingService).value(),
                 Bus::ServiceRegistered);
        QCOMPARE(owner(renderer), next.bus.baseService());
        QCOMPARE(owner(tray), original);
        QCOMPARE(call(bus_, tray, trayPath, tray, "GetItems").type(), QDBusMessage::ErrorMessage);
        QCOMPARE(activate(bus_, token).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(activate(next.bus, token).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(app.activations.size(), 1);
        bus_.unregisterService(renderer);
        QVERIFY(next.bus.unregisterService(renderer));
        QTRY_VERIFY(owner(tray).isEmpty() && owner(watcher).isEmpty());
    }

    void registersByPathAndRefreshesMetadata()
    {
        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        TrayChanges changes;
        QVERIFY(bus_.connect(tray, trayPath, tray, "ItemsChanged", &changes, SLOT(changed())));
        Peer client("tray-app");
        QCOMPARE(registerItem(client.bus, "/path with spaces").type(), QDBusMessage::ErrorMessage);
        QCOMPARE(registerItem(client.bus, "not-a-bus-name").type(), QDBusMessage::ErrorMessage);
        QCOMPARE(call(client.bus, watcher, watcherPath, watcher, "RegisterStatusNotifierHost",
                      {renderer}).type(), QDBusMessage::ErrorMessage);
        QVERIFY(items().isEmpty());
        TrayApplication app;
        const QString path = QStringLiteral("/Application/Indicator");
        QVERIFY(client.bus.registerObject(path, &app, QDBusConnection::ExportAllContents));
        QCOMPARE(registerItem(client.bus, path).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        QTRY_VERIFY(changes.count > 0);
        const auto token = items().firstKey();
        QVERIFY(!token.isEmpty());
        QCOMPARE(item(token).value("Id").toString(), app.id);
        QCOMPARE(item(token).value("Title").toString(), app.title);
        QCOMPARE(item(token).value("IconName").toString(), app.icon);
        QCOMPARE(item(token).value("Status").toString(), app.status);
        QCOMPARE(item(token).value("ItemIsMenu"), QVariant(false));

        // Re-exporting the same path need not generate any property signals.
        app.menuOnly = true;
        app.title = QStringLiteral("Recreated");
        QCOMPARE(registerItem(client.bus, path).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(activate(bus_, token).type(), QDBusMessage::ErrorMessage);
        QTRY_COMPARE(item(token).value("Title").toString(), app.title);
        QCOMPARE(item(token).value("ItemIsMenu"), QVariant(true));
        QCOMPARE(items().keys(), QStringList{token});
        QCOMPARE(activate(bus_, token).type(), QDBusMessage::ErrorMessage);
        QVERIFY(app.activations.isEmpty());
        QCOMPARE(qdbus_cast<QStringList>(watcherProperty("RegisteredStatusNotifierItems")),
                 QStringList{client.bus.baseService() + path});
        const auto count = changes.count;
        app.title = QStringLiteral("Renamed");
        emit app.NewTitle();
        QTRY_COMPARE(item(token).value("Title").toString(), app.title);
        QTRY_VERIFY(changes.count > count);
        app.status = QStringLiteral("NeedsAttention");
        emit app.NewStatus(app.status);
        QTRY_COMPARE(item(token).value("Status").toString(), app.status);
        QCOMPARE(items().keys(), QStringList{token});
    }

    void preservesExactIdentifiersAndWithdrawsMalformedItems()
    {
        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        Peer client("tray-identity");
        TrayApplication app;
        QVERIFY(client.bus.registerObject(itemPath, &app, QDBusConnection::ExportAllContents));
        const QString full(256, u'x');
        const QStringList invalidIds{full + u'y', " Cloud Drive", "Cloud Drive ",
                                     "Cloud\tDrive", QStringLiteral("Cloud\u202eDrive"), ""};
        for (const auto &invalid : invalidIds) {
            app.id = QStringLiteral("Cloud  Drive");
            QCOMPARE(registerItem(client.bus, itemPath).type(), QDBusMessage::ReplyMessage);
            QTRY_COMPARE(items().size(), 1);
            const auto token = items().firstKey();
            QCOMPARE(item(token).value("Id").toString(), app.id);
            app.id = full;
            emit app.NewTitle();
            QTRY_COMPARE(item(token).value("Id").toString(), full);

            app.id = invalid;
            emit app.NewTitle();
            QTRY_VERIFY(items().isEmpty());
            QCOMPARE(activate(bus_, token).type(), QDBusMessage::ErrorMessage);
        }
    }

    void routesByRegistrationAndRejectsImpersonation()
    {
        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        Peer first("tray-first");
        TrayApplication one;
        QVERIFY(first.bus.registerObject(itemPath, &one, QDBusConnection::ExportAllContents));
        QVERIFY(first.bus.registerService(appName));
        QString firstToken;
        QString secondToken;
        {
            Peer second("tray-second");
            TrayApplication two;
            two.title = QStringLiteral("Second");
            QVERIFY(second.bus.registerObject(itemPath, &two, QDBusConnection::ExportAllContents));
            QCOMPARE(registerItem(second.bus, appName).type(), QDBusMessage::ErrorMessage);
            QCOMPARE(registerItem(first.bus, appName).type(), QDBusMessage::ReplyMessage);
            QTRY_COMPARE(items().size(), 1);
            firstToken = items().firstKey();
            QCOMPARE(registerItem(second.bus, itemPath).type(), QDBusMessage::ReplyMessage);
            QTRY_COMPARE(items().size(), 2);
            auto tokens = items().keys();
            QVERIFY(tokens.removeOne(firstToken));
            secondToken = tokens.first();
            QCOMPARE(item(secondToken).value("Title").toString(), two.title);
            QCOMPARE(item(firstToken).value("Id"), item(secondToken).value("Id"));
            QCOMPARE(call(second.bus, tray, trayPath, tray, "GetItems").type(), QDBusMessage::ErrorMessage);
            QCOMPARE(activate(second.bus, firstToken).type(), QDBusMessage::ErrorMessage);
            QCOMPARE(activate(bus_, "unknown-token").type(), QDBusMessage::ErrorMessage);
            QCOMPARE(activate(bus_, secondToken).type(), QDBusMessage::ReplyMessage);
            QTRY_COMPARE(two.activations, QList<QPoint>{QPoint(17, 42)});
            QVERIFY(one.activations.isEmpty());
        }
        QTRY_COMPARE(items().keys(), QStringList{firstToken});
        QCOMPARE(activate(bus_, secondToken).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(activate(bus_, firstToken).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(one.activations, QList<QPoint>{QPoint(17, 42)});
        QVERIFY(first.bus.unregisterService(appName));
        QTRY_VERIFY(items().isEmpty());
        Peer replacement("tray-replacement");
        TrayApplication next;
        QVERIFY(replacement.bus.registerObject(itemPath, &next, QDBusConnection::ExportAllContents));
        QVERIFY(replacement.bus.registerService(appName));
        QCOMPARE(registerItem(replacement.bus, appName).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        QVERIFY(items().firstKey() != firstToken);
        QCOMPARE(activate(bus_, firstToken).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(activate(bus_, items().firstKey()).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(next.activations.size(), 1);
    }

    void boundsUntrustedMetadataAndRefusesMenuOnlyActivation()
    {
        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        Peer client("tray-menu");
        TrayApplication app;
        app.menuOnly = true;
        app.title = QString(900, u'T');
        app.icon = QStringLiteral("file:///tmp/untrusted.svg");
        app.status = QStringLiteral("unsupported-status");
        QVERIFY(client.bus.registerObject(itemPath, &app, QDBusConnection::ExportAllContents));
        QCOMPARE(registerItem(client.bus, itemPath).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        const auto token = items().firstKey();
        const auto metadata = item(token);
        QCOMPARE(metadata.value("Title").toString(), app.title.left(512));
        QVERIFY(metadata.value("IconName").toString().isEmpty());
        QCOMPARE(metadata.value("Status").toString(), QStringLiteral("Active"));
        QVERIFY(metadata.value("ItemIsMenu").toBool());
        QCOMPARE(activate(bus_, token).type(), QDBusMessage::ErrorMessage);

        app.menuOnly = false;
        app.icon = QStringLiteral("network-transmit");
        auto update = QDBusMessage::createSignal(itemPath, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        update << QStringLiteral("org.kde.StatusNotifierItem") << QVariantMap{}
               << QStringList{"ItemIsMenu", "IconName"};
        QVERIFY(client.bus.send(update));
        QTRY_COMPARE(item(token).value("IconName").toString(), app.icon);
        QCOMPARE(activate(bus_, token).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(app.activations.size(), 1);
    }

    void pixmapsTooltipsAndNativeContextMenu()
    {
        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        Peer client("tray-pixels");
        TrayApplication app;
        app.icon.clear();
        app.icons = {{65536, 65536, {}}, {32, 32, "truncated"}, {1, 1, QByteArray::fromHex("ff00ff00")}};
        app.tip = {"<b>Example</b>", "<i>Ready</i> &amp; waiting"};
        app.attention = QStringLiteral("mail-unread");
        QVERIFY(client.bus.registerObject(itemPath, &app, QDBusConnection::ExportAllContents));
        QCOMPARE(registerItem(client.bus, itemPath).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        const auto token = items().firstKey();
        const auto metadata = item(token);
        QCOMPARE(metadata.value("ToolTip").toString(), QStringLiteral("Example\nReady & waiting"));
        const auto png = metadata.value("IconPng").toByteArray();
        QVERIFY(png.startsWith(QByteArray::fromHex("89504e470d0a1a0a")));
        QVERIFY(png.size() <= 65536);
        QCOMPARE(metadata.value("HasMenu"), QVariant(false));
        const QVariantList args{token, -20, 91};
        QCOMPARE(call(client.bus, tray, trayPath, tray, "ContextMenu", args).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(call(bus_, tray, trayPath, tray, "ContextMenu", args).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(app.contexts, QList<QPoint>{QPoint(-20, 91)});
        app.tip.description = QString(2000, u'A');
        emit app.NewToolTip();
        QTRY_COMPARE(item(token).value("ToolTip").toString().size(), 1024);
        app.status = QStringLiteral("NeedsAttention");
        emit app.NewStatus(app.status);
        QTRY_COMPARE(item(token).value("IconName").toString(), app.attention);
        QVERIFY(item(token).value("IconPng").toByteArray().isEmpty());
    }

    void routesOnlyCurrentVisibleMenuActions()
    {
        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        Peer client("tray-dbusmenu");
        TrayApplication app;
        TestMenu menu;
        app.menuOnly = true;
        app.menu = QDBusObjectPath(QStringLiteral("/App/Menu"));
        QVERIFY(client.bus.registerObject(itemPath, &app, QDBusConnection::ExportAllContents));
        QVERIFY(client.bus.registerObject(app.menu.path(), &menu, QDBusConnection::ExportAllContents));
        QCOMPARE(registerItem(client.bus, itemPath).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        const auto token = items().firstKey();
        QVERIFY(item(token).value("HasMenu").toBool());
        QVERIFY(!item(token).contains("Menu"));
        QCOMPARE(call(bus_, tray, trayPath, tray, "ContextMenu", {token, 1, 2}).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(call(client.bus, tray, trayPath, tray, "GetMenu", {token, 0}).type(), QDBusMessage::ErrorMessage);
        const auto fetch = [&](int parent) -> QDBusReply<QVariantMap> {
            return call(bus_, tray, trayPath, tray, "GetMenu", {token, parent});
        };
        const auto click = [&](const QString &revision, int id) {
            return call(bus_, tray, trayPath, tray, "ActivateMenuItem", {token, revision, id}).type();
        };
        const auto root = fetch(0);
        QVERIFY2(root.isValid(), qPrintable(root.error().message()));
        QCOMPARE(menu.about, QList<int>{0});
        QCOMPARE(menu.depth, 1);
        const auto revision = root.value().value("Revision").toString();
        QVERIFY(!revision.isEmpty());
        const auto rows = qdbus_cast<QVariantList>(root.value().value("Entries"));
        QCOMPARE(rows.size(), 4);
        const auto first = qdbus_cast<QVariantMap>(rows.first());
        QCOMPARE(first.value("Label").toString(), QStringLiteral("A_B"));
        QCOMPARE(first.value("ToggleType").toString(), QStringLiteral("checkmark"));
        QCOMPARE(first.value("ToggleState"), QVariant(1));
        QVERIFY(qdbus_cast<QVariantMap>(rows.at(1)).value("Separator").toBool());
        QVERIFY(!qdbus_cast<QVariantMap>(rows.at(2)).value("Enabled").toBool());
        QVERIFY(qdbus_cast<QVariantMap>(rows.at(3)).value("HasChildren").toBool());
        for (int id : {0, 2, 3, 4, 5, 6, 99})
            QCOMPARE(click(revision, id), QDBusMessage::ErrorMessage);
        QCOMPARE(call(client.bus, tray, trayPath, tray, "ActivateMenuItem", {token, revision, 1}).type(),
                 QDBusMessage::ErrorMessage);
        QVERIFY(menu.clicks.isEmpty());

        for (int id : {1, 2, 3, 4, 6, 99})
            QVERIFY(!fetch(id).isValid());
        const auto child = fetch(5);
        QVERIFY(child.isValid());
        QCOMPARE(menu.about, QList<int>({0, 5}));
        const auto subrows = qdbus_cast<QVariantList>(child.value().value("Entries"));
        QCOMPARE(subrows.size(), 1);
        QCOMPARE(qdbus_cast<QVariantMap>(subrows.first()).value("Label").toString().size(), 512);
        QCOMPARE(click(revision, 1), QDBusMessage::ErrorMessage);
        const auto childRevision = child.value().value("Revision").toString();
        QCOMPARE(click(childRevision, 6), QDBusMessage::ReplyMessage);
        QCOMPARE(click(childRevision, 6), QDBusMessage::ErrorMessage);
        QTRY_COMPARE(menu.clicks, QList<int>{6});

        TrayChanges changes;
        QVERIFY(bus_.connect(tray, trayPath, tray, "MenuChanged", &changes, SLOT(changed())));
        const auto reload = fetch(0);
        QVERIFY(reload.isValid());
        emit menu.LayoutUpdated(8, 0);
        QTRY_VERIFY(changes.count > 0);
        QCOMPARE(click(reload.value().value("Revision").toString(), 1), QDBusMessage::ErrorMessage);
        menu.duplicate = true;
        QVERIFY(!fetch(0).isValid());
        QCOMPARE(menu.clicks, QList<int>{6});
    }

    void restartInvalidatesOldActions()
    {
        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        Peer client("tray-persistent");
        TrayApplication app;
        QVERIFY(client.bus.registerObject(itemPath, &app, QDBusConnection::ExportAllContents));
        QCOMPARE(registerItem(client.bus, itemPath).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        const auto old = items().firstKey();
        daemon_.kill();
        QVERIFY(daemon_.waitForFinished(2000));
        QTRY_VERIFY(owner(tray).isEmpty() && owner(watcher).isEmpty());
        QCOMPARE(owner(renderer), bus_.baseService());
        QVERIFY(startHost());
        QVERIFY(items().isEmpty());
        QCOMPARE(registerItem(client.bus, itemPath).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        QVERIFY(items().firstKey() != old);
        QCOMPARE(activate(bus_, old).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(activate(bus_, items().firstKey()).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(app.activations.size(), 1);
    }

    void joinsExistingWatcherAndTakesOverOnLoss()
    {
        Peer other("existing-watcher");
        Peer client("external-client");
        TrayApplication app;
        QVERIFY(client.bus.registerObject(itemPath, &app, QDBusConnection::ExportAllContents));
        const auto address = client.bus.baseService() + itemPath;
        OtherWatcher existing;
        existing.entries = {address};
        QVERIFY(other.bus.registerObject(watcherPath, &existing, QDBusConnection::ExportAllContents));
        QVERIFY(other.bus.registerService(watcher));
        QVERIFY(bus_.registerService(renderer));
        QVERIFY(startHost());
        QTRY_VERIFY(!existing.host.isEmpty());
        QCOMPARE(owner(existing.host), owner(tray));
        QCOMPARE(owner(watcher), other.bus.baseService());
        QTRY_COMPARE(items().size(), 1);
        QCOMPARE(item(items().firstKey()).value("Title").toString(), app.title);
        existing.entries.clear();
        emit existing.StatusNotifierItemUnregistered(address);
        QTRY_VERIFY(items().isEmpty());
        existing.entries.append(address);
        emit existing.StatusNotifierItemRegistered(address);
        QTRY_COMPARE(items().size(), 1);
        const auto token = items().firstKey();
        QVERIFY(other.bus.unregisterService(watcher));
        QTRY_COMPARE(owner(watcher), owner(tray));
        QTRY_VERIFY(items().isEmpty());
        QCOMPARE(activate(bus_, token).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(registerItem(client.bus, itemPath).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(items().size(), 1);
        QVERIFY(items().firstKey() != token);
    }
};

QTEST_GUILESS_MAIN(TrayDbusTest)
#include "tray_dbus_test.moc"
