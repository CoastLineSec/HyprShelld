#include "hyprpaper_client.h"

#include <QFile>
#include <QHash>
#include <QSignalSpy>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <hyprwire/hyprwire.hpp>
#include <hyprpaper_core-server.hpp>

#include <sys/socket.h>
#include <cstring>
#include <sys/un.h>
#include <unistd.h>

using namespace Hyprutils::Memory;
using HyprShelld::HyprpaperClient;

namespace {
class VersionSpec final : public Hyprwire::IProtocolSpec {
public:
    explicit VersionSpec(uint32_t version) : m_version(version) {}
    std::string specName() override { return "hyprpaper_core"; }
    uint32_t specVer() override { return m_version; }
    std::vector<CSharedPointer<Hyprwire::IProtocolObjectSpec>> objects() override {
        return CHyprpaperCoreProtocolSpec{}.objects();
    }
private:
    uint32_t m_version;
};

class VersionImplementation final : public Hyprwire::IProtocolServerImplementation {
public:
    VersionImplementation(uint32_t version,
                          std::function<void(CSharedPointer<Hyprwire::IObject>)> bind)
        : m_version(version), m_delegate(version, std::move(bind)) {}
    CSharedPointer<Hyprwire::IProtocolSpec> protocol() override {
        return makeShared<VersionSpec>(m_version);
    }
    std::vector<CSharedPointer<Hyprwire::SServerObjectImplementation>> implementation() override {
        return m_delegate.implementation();
    }
private:
    uint32_t m_version;
    CHyprpaperCoreImpl m_delegate;
};

class FakeServer final : public QObject {
public:
    struct Assignment {
        QString monitor;
        QString path;
        hyprpaperCoreWallpaperFitMode fit = HYPRPAPER_CORE_WALLPAPER_FIT_MODE_COVER;
    };
    QTemporaryDir directory{QStringLiteral("/tmp/hsd-paper-XXXXXX")};
    CSharedPointer<Hyprwire::IServerSocket> socket;
    std::unique_ptr<QSocketNotifier> notifier;
    std::vector<std::unique_ptr<CHyprpaperCoreManagerObject>> managers;
    std::vector<std::unique_ptr<CHyprpaperStatusObject>> statuses;
    struct Wallpaper {
        Assignment assignment;
        std::unique_ptr<CHyprpaperWallpaperObject> object;
    };
    std::vector<std::unique_ptr<Wallpaper>> wallpapers;
    QList<Assignment> applied;
    QHash<QString, QString> active;
    int delay = 0;
    int failureCode = -1;
    bool stallApply = false;
    int binds = 0;

    explicit FakeServer(uint32_t version = 2) {
        socket = Hyprwire::IServerSocket::open(path().toStdString());
        if (!socket)
            return;
        socket->addImplementation(makeShared<VersionImplementation>(version,
            [this](CSharedPointer<Hyprwire::IObject> object) {
                ++binds;
                auto manager = std::make_unique<CHyprpaperCoreManagerObject>(std::move(object));
                auto *raw = manager.get();
                manager->setGetWallpaperObject([this, raw](uint32_t sequence) {
                    auto wallpaper = std::make_unique<Wallpaper>();
                    auto *row = wallpaper.get();
                    wallpaper->object = std::make_unique<CHyprpaperWallpaperObject>(socket->createObject(
                        raw->getObject()->client(), raw->getObject(), CHyprpaperWallpaperObject::name(), sequence));
                    wallpaper->object->setPath([row](const char *path) { row->assignment.path = QString::fromUtf8(path); });
                    wallpaper->object->setMonitorName([row](const char *name) { row->assignment.monitor = QString::fromUtf8(name); });
                    wallpaper->object->setFitMode([row](auto mode) { row->assignment.fit = mode; });
                    wallpaper->object->setApply([this, row] {
                        applied.append(row->assignment);
                        if (stallApply)
                            return;
                        QTimer::singleShot(delay, this, [this, row] {
                            if (failureCode >= 0)
                                row->object->sendFailed(uint32_t(failureCode));
                            else {
                                active.insert(row->assignment.monitor, row->assignment.path);
                                row->object->sendSuccess();
                            }
                        });
                    });
                    wallpapers.push_back(std::move(wallpaper));
                });
                manager->setGetStatusObject([this, raw](uint32_t sequence) {
                    auto status = std::make_unique<CHyprpaperStatusObject>(socket->createObject(
                        raw->getObject()->client(), raw->getObject(), CHyprpaperStatusObject::name(), sequence));
                    for (auto it = active.cbegin(); it != active.cend(); ++it)
                        status->sendActiveWallpaper(it.key().toUtf8().constData(), it.value().toUtf8().constData());
                    statuses.push_back(std::move(status));
                });
                managers.push_back(std::move(manager));
            }));
        notifier = std::make_unique<QSocketNotifier>(socket->extractLoopFD(), QSocketNotifier::Read);
        connect(notifier.get(), &QSocketNotifier::activated, this, [this] {
            socket->dispatchEvents(false);
        });
    }
    QString path() const { return directory.path() + QStringLiteral("/paper.sock"); }
};
} // namespace

class HyprpaperClientTest : public QObject {
    Q_OBJECT
private slots:
    void qualifiesStatusAndKeepsSocket() {
        FakeServer server;
        QVERIFY(server.socket);
        server.active.insert(QStringLiteral("DP-1"), QStringLiteral("/tmp/initial.png"));
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy active(&client, &HyprpaperClient::activeWallpaper);
        client.connectToServer(server.path(), ::getpid());
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        QCOMPARE(client.peerPid(), qint64(::getpid()));
        QTRY_COMPARE(active.size(), 1);
        QCOMPARE(active.front()[0].toString(), QStringLiteral("DP-1"));
        QCOMPARE(active.front()[1].toString(), QStringLiteral("/tmp/initial.png"));
        client.disconnectFromServer();
        QVERIFY(!client.isReady());
        QVERIFY(QFile::exists(server.path()));
    }

    void exactPathsAndFitModes_data() {
        QTest::addColumn<HyprpaperClient::FitMode>("fit");
        QTest::addColumn<int>("wireFit");
        QTest::newRow("cover") << HyprpaperClient::FitMode::Cover << 1;
        QTest::newRow("contain") << HyprpaperClient::FitMode::Contain << 2;
        QTest::newRow("tile") << HyprpaperClient::FitMode::Tile << 3;
    }

    void exactPathsAndFitModes() {
        QFETCH(HyprpaperClient::FitMode, fit);
        QFETCH(int, wireFit);
        FakeServer server;
        QVERIFY(server.socket);
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy done(&client, &HyprpaperClient::requestFinished);
        QSignalSpy active(&client, &HyprpaperClient::activeWallpaper);
        client.connectToServer(server.path(), ::getpid());
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        const QString image = QString::fromUtf8("/tmp/a, b/冬の空 😀.png");
        client.apply(123, QStringLiteral("DP-3"), image, fit);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 2000);
        QCOMPARE(done.front()[0].toULongLong(), 123ULL);
        QVERIFY(done.front()[1].toBool());
        QCOMPARE(server.applied.size(), 1);
        QCOMPARE(server.applied.front().monitor, QStringLiteral("DP-3"));
        QCOMPARE(server.applied.front().path, image);
        QCOMPARE(int(server.applied.front().fit), wireFit);
        QCOMPARE(active.size(), 1);
        QCOMPARE(active.front()[1].toString(), image);
    }

    void rejectsForeignPeerBeforeHandshake() {
        FakeServer server;
        QVERIFY(server.socket);
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy failed(&client, &HyprpaperClient::connectionFailed);
        client.connectToServer(server.path(), ::getpid() + 1);
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 2000);
        QCOMPARE(failed.front()[0].toString(), QStringLiteral("external-owner"));
        QVERIFY(!client.isReady());
        QCOMPARE(server.binds, 0);
        QVERIFY(QFile::exists(server.path()));
    }

    void rejectsVersionOne() {
        FakeServer server(1);
        QVERIFY(server.socket);
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy failed(&client, &HyprpaperClient::connectionFailed);
        client.connectToServer(server.path(), ::getpid());
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 2000);
        QCOMPARE(failed.front()[0].toString(), QStringLiteral("incompatible-protocol"));
        QCOMPARE(server.binds, 0);
    }

    void preservesReadyAfterApplyRejection() {
        FakeServer server;
        QVERIFY(server.socket);
        server.failureCode = HYPRPAPER_CORE_APPLYING_ERROR_INVALID_PATH;
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy done(&client, &HyprpaperClient::requestFinished);
        client.connectToServer(server.path(), ::getpid());
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        client.apply(3, QStringLiteral("DP-1"), QStringLiteral("/tmp/missing.png"), HyprpaperClient::FitMode::Cover);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 2000);
        QVERIFY(!done.front()[1].toBool());
        QCOMPARE(done.front()[2].toString(), QStringLiteral("invalid-path"));
        QVERIFY(client.isReady());
        QVERIFY(server.active.isEmpty());
    }

    void defaultAssignmentAndExplicitRefresh() {
        FakeServer server;
        QVERIFY(server.socket);
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy done(&client, &HyprpaperClient::requestFinished);
        QSignalSpy active(&client, &HyprpaperClient::activeWallpaper);
        client.connectToServer(server.path(), ::getpid());
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        client.apply(9, {}, QStringLiteral("/tmp/default.png"), HyprpaperClient::FitMode::Cover);
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(done.front()[1].toBool());
        QCOMPARE(server.applied.front().monitor, QString{});
        active.clear();
        server.active.insert(QStringLiteral("DP-2"), QStringLiteral("/tmp/changed.png"));
        client.refreshStatus();
        QTRY_COMPARE(active.size(), 2);
    }

    void closedPeerDoesNotHang() {
        QTemporaryDir directory(QStringLiteral("/tmp/hsd-paper-close-XXXXXX"));
        const QString path = directory.path() + QStringLiteral("/paper.sock");
        const auto bytes = QFile::encodeName(path);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, bytes.constData(), bytes.size());
        const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        QVERIFY(listener >= 0);
        QVERIFY(::bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
        QVERIFY(::listen(listener, 1) == 0);
        QSocketNotifier incoming(listener, QSocketNotifier::Read);
        connect(&incoming, &QSocketNotifier::activated, this, [listener] {
            const int connection = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
            if (connection >= 0)
                ::close(connection);
        });
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy failed(&client, &HyprpaperClient::connectionFailed);
        client.connectToServer(path, ::getpid());
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 2000);
        QVERIFY(!client.isReady());
        incoming.setEnabled(false);
        ::close(listener);
    }

    void unresponsiveHandshakeIsBounded() {
        QTemporaryDir directory(QStringLiteral("/tmp/hsd-paper-stall-XXXXXX"));
        const QString path = directory.path() + QStringLiteral("/paper.sock");
        const auto bytes = QFile::encodeName(path);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, bytes.constData(), bytes.size());
        const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        QVERIFY(listener >= 0);
        QVERIFY(::bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
        QVERIFY(::listen(listener, 1) == 0);
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy failed(&client, &HyprpaperClient::connectionFailed);
        client.connectToServer(path, ::getpid());
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 5500);
        QCOMPARE(failed.front()[0].toString(), QStringLiteral("timed-out"));
        QVERIFY(!client.isReady());
        ::close(listener);
    }

    void delayedRequestsStayResponsiveAndOrdered() {
        FakeServer server;
        QVERIFY(server.socket);
        server.delay = 150;
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy done(&client, &HyprpaperClient::requestFinished);
        client.connectToServer(server.path(), ::getpid());
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        int ticks = 0;
        QTimer pulse;
        connect(&pulse, &QTimer::timeout, this, [&] { ++ticks; });
        pulse.start(5);
        client.apply(1, QStringLiteral("DP-1"), QStringLiteral("/tmp/old.png"), HyprpaperClient::FitMode::Cover);
        client.apply(2, QStringLiteral("DP-1"), QStringLiteral("/tmp/new.png"), HyprpaperClient::FitMode::Contain);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 2000);
        QVERIFY(ticks >= 20);
        QCOMPARE(done[0][0].toULongLong(), 1ULL);
        QCOMPARE(done[1][0].toULongLong(), 2ULL);
        QCOMPARE(server.active.value(QStringLiteral("DP-1")), QStringLiteral("/tmp/new.png"));
    }

    void cancelledReplyCannotBecomeCurrent() {
        FakeServer oldServer;
        FakeServer newServer;
        QVERIFY(oldServer.socket && newServer.socket);
        oldServer.delay = 500;
        newServer.active.insert(QStringLiteral("DP-2"), QStringLiteral("/tmp/current.png"));
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy done(&client, &HyprpaperClient::requestFinished);
        QSignalSpy active(&client, &HyprpaperClient::activeWallpaper);
        client.connectToServer(oldServer.path(), ::getpid());
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        client.apply(1, QStringLiteral("DP-1"), QStringLiteral("/tmp/old.png"), HyprpaperClient::FitMode::Cover);
        QTRY_COMPARE(oldServer.applied.size(), 1);
        client.connectToServer(newServer.path(), ::getpid());
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        QTest::qWait(600);
        QCOMPARE(done.size(), 0);
        QCOMPARE(active.size(), 1);
        QCOMPARE(active[0][0].toString(), QStringLiteral("DP-2"));
    }

    void stalledApplyIsBoundedAndCanRetry() {
        FakeServer server;
        QVERIFY(server.socket);
        server.stallApply = true;
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy done(&client, &HyprpaperClient::requestFinished);
        client.connectToServer(server.path(), ::getpid());
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        int ticks = 0;
        QTimer pulse;
        connect(&pulse, &QTimer::timeout, this, [&] { ++ticks; });
        pulse.start(20);
        client.apply(1, QStringLiteral("DP-1"), QStringLiteral("/tmp/image.png"), HyprpaperClient::FitMode::Cover);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5500);
        QVERIFY(!done.front()[1].toBool());
        QCOMPARE(done.front()[2].toString(), QStringLiteral("timed-out"));
        QVERIFY(ticks > 100);
        QVERIFY(!client.isReady());
        server.stallApply = false;
        client.refreshStatus();
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
    }

    void connectsWhenOwnedRendererPublishesSocketLate() {
        FakeServer server;
        QVERIFY(server.socket);
        const auto delayed = server.directory.filePath(QStringLiteral("delayed.sock"));
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy failed(&client, &HyprpaperClient::connectionFailed);
        client.connectToServer(delayed, ::getpid());
        QTest::qWait(150);
        QVERIFY(!client.isReady());
        QVERIFY(QFile::rename(server.path(), delayed));
        QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 2000);
        QCOMPARE(client.peerPid(), qint64(::getpid()));
        QCOMPARE(failed.size(), 0);
        QCOMPARE(server.binds, 1);
        QVERIFY(server.applied.isEmpty());
    }

    void missingSocketAndInvalidPathNeverApply() {
        QTemporaryDir directory(QStringLiteral("/tmp/hsd-paper-none-XXXXXX"));
        HyprpaperClient client(nullptr, QStringLiteral(WALLPAPER_IPC_WORKER));
        QSignalSpy failed(&client, &HyprpaperClient::connectionFailed);
        QSignalSpy done(&client, &HyprpaperClient::requestFinished);
        client.connectToServer(directory.path() + QStringLiteral("/absent.sock"), ::getpid());
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 2000);
        QCOMPARE(failed.front()[0].toString(), QStringLiteral("connection-failed"));
        client.apply(1, {}, QStringLiteral("relative.png"), HyprpaperClient::FitMode::Cover);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.front()[2].toString(), QStringLiteral("not-ready"));
    }
};

QTEST_GUILESS_MAIN(HyprpaperClientTest)
#include "tst_hyprpaper_client.moc"
