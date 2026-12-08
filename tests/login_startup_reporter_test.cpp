#include "login_startup_reporter.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QQuickPaintedItem>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSemaphore>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <QTimer>

#include <array>
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using HyprShelld::LoginStartupReporter;

namespace {

const QByteArray signature = "012345abcdef_123456789_42";
const QByteArray token(64, 'a');
const QByteArray channel(24, 'b');
const QByteArray context = "HSD_FRAME_V1\n" + token + '\n' + channel + '\n';
const QByteArray expectedMessage = "HSD_FRAME_V1\n" + token + "\nFRAME_QUEUED\n";

bool writeFile(const QByteArray &path, const QByteArray &contents, mode_t mode = 0600) {
    QFile file(QString::fromLocal8Bit(path));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    if (::fchmod(file.handle(), mode) != 0) return false;
    return file.write(contents) == contents.size();
}

class Fixture {
public:
    Fixture() : directory("/tmp/hsd-frame-XXXXXX"), runtime(directory.path().toLocal8Bit()),
        shell(runtime + "/hyprshelld"), contexts(shell + "/login-startup"),
        file(contexts + '/' + signature + ".ctx"),
        socketDirectory(runtime + "/hsd-login." + channel),
        socketPath(socketDirectory + "/frame.sock") {}
    ~Fixture() {
        if (queueFiller >= 0) ::close(queueFiller);
        if (socket >= 0) ::close(socket);
    }
    bool prepare() {
        if (!directory.isValid() || ::chmod(runtime.constData(), 0700) != 0
            || ::mkdir(shell.constData(), 0755) != 0 || ::mkdir(contexts.constData(), 0700) != 0
            || ::mkdir(socketDirectory.constData(), 0700) != 0
            || !writeFile(file, context)) return false;
        socket = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (socket < 0) return false;
        const int enabled = 1;
        if (::setsockopt(socket, SOL_SOCKET, SO_PASSCRED, &enabled, sizeof(enabled)) != 0) return false;
        sockaddr_un address {};
        address.sun_family = AF_UNIX;
        if (socketPath.size() >= qsizetype(sizeof(address.sun_path))) return false;
        std::memcpy(address.sun_path, socketPath.constData(), size_t(socketPath.size()));
        return ::bind(socket, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) == 0
            && ::chmod(socketPath.constData(), 0600) == 0;
    }
    QByteArray receive(uid_t *uid = nullptr) const {
        std::array<char, 256> buffer {};
        std::array<char, CMSG_SPACE(sizeof(ucred))> control {};
        iovec data {buffer.data(), buffer.size()};
        msghdr message {};
        message.msg_iov = &data;
        message.msg_iovlen = 1;
        message.msg_control = control.data();
        message.msg_controllen = control.size();
        const auto count = ::recvmsg(socket, &message, MSG_DONTWAIT);
        if (count < 0) return {};
        if (uid) {
            *uid = uid_t(-1);
            for (auto *entry = CMSG_FIRSTHDR(&message); entry; entry = CMSG_NXTHDR(&message, entry)) {
                if (entry->cmsg_level == SOL_SOCKET && entry->cmsg_type == SCM_CREDENTIALS
                    && entry->cmsg_len == CMSG_LEN(sizeof(ucred))) {
                    ucred credentials {};
                    std::memcpy(&credentials, CMSG_DATA(entry), sizeof(credentials));
                    *uid = credentials.uid;
                }
            }
        }
        return QByteArray(buffer.data(), count);
    }
    bool fillQueue() {
        queueFiller = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (queueFiller < 0) return false;
        // Saturate the receiver, not just this sender's smaller accounting budget.
        const int sendBuffer = 1024 * 1024;
        if (::setsockopt(queueFiller, SOL_SOCKET, SO_SNDBUF, &sendBuffer, sizeof(sendBuffer)) != 0) return false;
        sockaddr_un address {};
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, socketPath.constData(), size_t(socketPath.size()));
        if (::connect(queueFiller, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) return false;
        bool full = false;
        for (int index = 0; index < 1024; ++index) {
            if (::send(queueFiller, "x", 1, 0) == 1) continue;
            full = errno == EAGAIN || errno == EWOULDBLOCK;
            break;
        }
        return full;
    }

    QTemporaryDir directory;
    QByteArray runtime, shell, contexts, file, socketDirectory, socketPath;
    int socket = -1;
    int queueFiller = -1;
};

class PaintedBar : public QQuickPaintedItem {
public:
    explicit PaintedBar(QQuickItem *parent) : QQuickPaintedItem(parent) { setSize({160, 30}); }
    void paint(QPainter *painter) override { painter->fillRect(boundingRect(), QColor("#124b55")); }
};

void syntheticFrame(QQuickWindow &window) {
    QMetaObject::invokeMethod(&window, "frameSwapped", Qt::DirectConnection);
}

} // namespace

class LoginStartupReporterTest : public QObject {
    Q_OBJECT
private slots:
    void cleanup() { QVERIFY(QThreadPool::globalInstance()->waitForDone(2000)); }

    void noContextDoesNotObserveFrames() {
        QTemporaryDir runtime("/tmp/hsd-no-frame-XXXXXX");
        QQuickWindow window;
        PaintedBar bar(window.contentItem());
        LoginStartupReporter reporter(nullptr, runtime.path().toLocal8Bit(), signature);
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        reporter.setSurface(&bar);
        reporter.setOutputName("fixture-output");
        QTRY_COMPARE(checked.count(), 1);
        QCOMPARE(checked.first().first().toBool(), false);
        QVERIFY(!reporter.waitingForFrame());
        window.resize(160, 30);
        window.show();
        QTest::qWait(40);
        QCOMPARE(finished.count(), 0);
    }

    void invalidContexts_data() {
        QTest::addColumn<QString>("fault");
        for (const auto *fault : {"runtime-mode", "shell-writable", "contexts-mode", "file-mode", "truncated",
                 "oversized", "bad-token", "bad-channel", "signature", "file-symlink", "file-hardlink",
                 "directory-symlink", "socket-mode", "socket-symlink", "channel-mode", "absent-socket",
                 "missing-current-instance", "runtime-symlink"})
            QTest::newRow(fault) << QString::fromLatin1(fault);
    }
    void invalidContexts() {
        QFETCH(QString, fault);
        Fixture fixture;
        QVERIFY(fixture.prepare());
        auto runtime = fixture.runtime;
        auto instance = signature;
        if (fault == "runtime-mode") QVERIFY(::chmod(runtime.constData(), 0755) == 0);
        else if (fault == "shell-writable") QVERIFY(::chmod(fixture.shell.constData(), 0775) == 0);
        else if (fault == "contexts-mode") QVERIFY(::chmod(fixture.contexts.constData(), 0755) == 0);
        else if (fault == "file-mode") QVERIFY(::chmod(fixture.file.constData(), 0644) == 0);
        else if (fault == "truncated") QVERIFY(writeFile(fixture.file, context.left(20)));
        else if (fault == "oversized") QVERIFY(writeFile(fixture.file, context + "x"));
        else if (fault == "bad-token") QVERIFY(writeFile(fixture.file, QByteArray(context).replace('a', 'A')));
        else if (fault == "bad-channel") QVERIFY(writeFile(fixture.file, QByteArray(context).replace('b', '/')));
        else if (fault == "signature") instance = "../" + signature;
        else if (fault == "file-symlink") {
            QVERIFY(QFile::rename(QString::fromLocal8Bit(fixture.file), QString::fromLocal8Bit(fixture.file + ".target")));
            QVERIFY(::symlink((fixture.file + ".target").constData(), fixture.file.constData()) == 0);
        } else if (fault == "file-hardlink") QVERIFY(::link(fixture.file.constData(), (fixture.file + ".link").constData()) == 0);
        else if (fault == "directory-symlink") {
            QVERIFY(QDir().rename(QString::fromLocal8Bit(fixture.contexts), QString::fromLocal8Bit(fixture.contexts + ".target")));
            QVERIFY(::symlink((fixture.contexts + ".target").constData(), fixture.contexts.constData()) == 0);
        } else if (fault == "socket-mode") QVERIFY(::chmod(fixture.socketPath.constData(), 0666) == 0);
        else if (fault == "socket-symlink") {
            QVERIFY(QFile::rename(QString::fromLocal8Bit(fixture.socketPath), QString::fromLocal8Bit(fixture.socketPath + ".target")));
            QVERIFY(::symlink((fixture.socketPath + ".target").constData(), fixture.socketPath.constData()) == 0);
        } else if (fault == "channel-mode") QVERIFY(::chmod(fixture.socketDirectory.constData(), 0755) == 0);
        else if (fault == "absent-socket") QVERIFY(QFile::remove(QString::fromLocal8Bit(fixture.socketPath)));
        else if (fault == "missing-current-instance") instance += "_other";
        else if (fault == "runtime-symlink") {
            const auto link = fixture.runtime + "/runtime-link";
            QVERIFY(::symlink(fixture.runtime.constData(), link.constData()) == 0);
            runtime = link;
        }
        LoginStartupReporter reporter(nullptr, runtime, instance);
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QTRY_COMPARE(checked.count(), 1);
        QVERIFY(!checked.first().first().toBool());
        QVERIFY(!reporter.waitingForFrame());
        QVERIFY(fixture.receive().isEmpty());
    }

    void requiresVisibleSurfaceAndActualQueuedFrame() {
        Fixture fixture;
        QVERIFY(fixture.prepare());
        QQuickWindow window;
        window.resize(160, 30);
        PaintedBar bar(window.contentItem());
        LoginStartupReporter reporter(nullptr, fixture.runtime, signature);
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        QSignalSpy frames(&window, &QQuickWindow::frameSwapped);
        reporter.setSurface(&bar);
        reporter.setOutputName("fixture-output");
        QTRY_COMPARE(checked.count(), 1);
        QVERIFY(checked.first().first().toBool());
        QVERIFY(reporter.waitingForFrame());
        syntheticFrame(window);
        QTest::qWait(20);
        QVERIFY(fixture.receive().isEmpty());
        bar.setVisible(false);
        window.show();
        QTRY_VERIFY(window.isExposed());
        window.update();
        QTest::qWait(30);
        QCOMPARE(finished.count(), 0);
        const auto frameCount = frames.count();
        bar.setVisible(true);
        bar.update();
        QTRY_VERIFY(frames.count() > frameCount);
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(finished.first().first().toBool());
        QVERIFY(!reporter.waitingForFrame());
        uid_t uid = uid_t(-1);
        QCOMPARE(fixture.receive(&uid), expectedMessage);
        QCOMPARE(uid, ::geteuid());
        for (int index = 0; index < 5; ++index) window.update();
        QTest::qWait(30);
        QCOMPARE(finished.count(), 1);
        QVERIFY(fixture.receive().isEmpty());
    }

    void delayedDiscoveryKeepsSavedAutoHideVisibleUntilReport() {
        Fixture fixture;
        QVERIFY(fixture.prepare());

        // Block the sole pool worker before reporter creation. This makes its
        // real asynchronous context discovery finish after the old grace period.
        auto *pool = QThreadPool::globalInstance();
        const int previousMaximum = pool->maxThreadCount();
        QSemaphore workerStarted;
        QSemaphore releaseWorker;
        bool workerBlocked = true;
        pool->setMaxThreadCount(1);
        pool->start([&workerStarted, &releaseWorker] {
            workerStarted.release();
            releaseWorker.acquire();
        });
        const auto restorePool = qScopeGuard([&] {
            if (workerBlocked) releaseWorker.release();
            pool->setMaxThreadCount(previousMaximum);
            pool->waitForDone(2000);
        });
        QVERIFY(workerStarted.tryAcquire(1, 2000));

        const auto source = QFINDTESTDATA("../src/bard/BarStartupReveal.qml");
        QVERIFY(!source.isEmpty());
        QQmlEngine engine;
        QQmlComponent component(&engine);
        const auto base = QUrl::fromLocalFile(QFileInfo(source).dir().absoluteFilePath("StartupFixture.qml"));
        const QByteArray qml =
            "import QtQuick\n"
            "import \".\" as Bard\n"
            "Rectangle {\n"
            "  property var reporter: null\n"
            "  property bool savedAutoHide: true\n"
            "  property alias firstFramePresented: startup.firstFramePresented\n"
            "  visible: !savedAutoHide || startup.active\n"
            "  width: 160; height: 30; color: \"#203040\"\n"
            "  Bard.BarStartupReveal { id: startup; reporter: parent.reporter }\n"
            "}\n";
        component.setData(qml, base);
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object != nullptr, qPrintable(component.errorString()));
        auto *bar = qobject_cast<QQuickItem *>(object.get());
        QVERIFY(bar != nullptr);
        QQuickWindow window;
        window.resize(160, 30);
        bar->setParentItem(window.contentItem());

        LoginStartupReporter reporter(nullptr, fixture.runtime, signature);
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        QSignalSpy frames(&window, &QQuickWindow::frameSwapped);
        QVERIFY(bar->setProperty("reporter", QVariant::fromValue(&reporter)));
        reporter.setSurface(bar);
        reporter.setOutputName("fixture-output");
        window.show();
        QTRY_VERIFY(window.isExposed());
        QTRY_VERIFY(frames.count() > 0);
        QVERIFY(bar->setProperty("firstFramePresented", true));
        QTest::qWait(350);
        QCOMPARE(checked.count(), 0);
        QVERIFY(bar->isVisible());

        releaseWorker.release();
        workerBlocked = false;
        QTRY_COMPARE_WITH_TIMEOUT(checked.count(), 1, 2000);
        QVERIFY(checked.first().first().toBool());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 2000);
        QVERIFY(finished.first().first().toBool());
        QCOMPARE(fixture.receive(), expectedMessage);
        QTRY_VERIFY(!bar->isVisible());
    }

    void noFrameNoReport() {
        Fixture fixture;
        QVERIFY(fixture.prepare());
        LoginStartupReporter reporter(nullptr, fixture.runtime, signature);
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        QTRY_COMPARE(checked.count(), 1);
        QVERIFY(checked.first().first().toBool());
        QTest::qWait(40);
        QCOMPARE(finished.count(), 0);
        QVERIFY(fixture.receive().isEmpty());
    }

    void missingOutputAndZeroSizeDoNotReport() {
        Fixture fixture;
        QVERIFY(fixture.prepare());
        QQuickWindow window;
        window.resize(160, 30);
        PaintedBar bar(window.contentItem());
        LoginStartupReporter reporter(nullptr, fixture.runtime, signature);
        reporter.setSurface(&bar);
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        QTRY_COMPARE(checked.count(), 1);
        window.show();
        QTRY_VERIFY(window.isExposed());
        QTest::qWait(30);
        QCOMPARE(finished.count(), 0);
        bar.setWidth(0);
        reporter.setOutputName("fixture-output");
        syntheticFrame(window);
        QTest::qWait(30);
        QCOMPARE(finished.count(), 0);
        bar.setWidth(160);
        bar.update();
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(finished.first().first().toBool());
    }

    void transparentAncestorIsNotVisible() {
        Fixture fixture;
        QVERIFY(fixture.prepare());
        QQuickWindow window;
        window.resize(160, 30);
        QQuickItem container(window.contentItem());
        container.setSize({160, 30});
        container.setOpacity(0);
        PaintedBar bar(&container);
        LoginStartupReporter reporter(nullptr, fixture.runtime, signature);
        reporter.setSurface(&bar);
        reporter.setOutputName("fixture-output");
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        QTRY_COMPARE(checked.count(), 1);
        window.show();
        QTRY_VERIFY(window.isExposed());
        QTest::qWait(30);
        QCOMPARE(finished.count(), 0);
        container.setOpacity(1);
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(finished.first().first().toBool());
    }

    void replacedOrRetiredContextIsNotReported_data() {
        QTest::addColumn<bool>("replace");
        QTest::newRow("retired") << false;
        QTest::newRow("replacement-attempt") << true;
    }
    void replacedOrRetiredContextIsNotReported() {
        QFETCH(bool, replace);
        Fixture fixture;
        QVERIFY(fixture.prepare());
        QQuickWindow window;
        window.resize(160, 30);
        PaintedBar bar(window.contentItem());
        LoginStartupReporter reporter(nullptr, fixture.runtime, signature);
        reporter.setSurface(&bar);
        reporter.setOutputName("fixture-output");
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        QTRY_COMPARE(checked.count(), 1);
        QVERIFY(checked.first().first().toBool());
        if (replace) QVERIFY(writeFile(fixture.file, QByteArray(context).replace('a', 'c')));
        else QVERIFY(QFile::remove(QString::fromLocal8Bit(fixture.file)));
        window.show();
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(!finished.first().first().toBool());
        QVERIFY(fixture.receive().isEmpty());
        QVERIFY(!reporter.waitingForFrame());
    }

    void changingAndDestroyingWindowsDiscardStaleCallbacks() {
        Fixture fixture;
        QVERIFY(fixture.prepare());
        auto first = std::make_unique<QQuickWindow>();
        QQuickWindow second;
        first->resize(160, 30);
        second.resize(160, 30);
        PaintedBar bar(first->contentItem());
        LoginStartupReporter reporter(nullptr, fixture.runtime, signature);
        reporter.setSurface(&bar);
        reporter.setOutputName("fixture-output");
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        QTRY_COMPARE(checked.count(), 1);
        syntheticFrame(*first);
        bar.setParentItem(second.contentItem());
        bar.setParent(second.contentItem());
        first.reset();
        QTest::qWait(30);
        QCOMPARE(finished.count(), 0);
        second.show();
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(finished.first().first().toBool());
        QCOMPARE(fixture.receive(), expectedMessage);
    }

    void destroyedSurfaceAndReporterAreSafe() {
        Fixture fixture;
        QVERIFY(fixture.prepare());
        QQuickWindow window;
        auto bar = std::make_unique<PaintedBar>(window.contentItem());
        auto reporter = std::make_unique<LoginStartupReporter>(nullptr, fixture.runtime, signature);
        reporter->setSurface(bar.get());
        reporter->setOutputName("fixture-output");
        QSignalSpy checked(reporter.get(), &LoginStartupReporter::contextChecked);
        QTRY_COMPARE(checked.count(), 1);
        syntheticFrame(window);
        bar.reset();
        QVERIFY(!reporter->waitingForFrame());
        reporter.reset();
        QTest::qWait(20);
        QVERIFY(fixture.receive().isEmpty());
        // Destruction while asynchronous discovery is outstanding never waits on IO.
        for (int index = 0; index < 20; ++index)
            std::make_unique<LoginStartupReporter>(nullptr, fixture.runtime, signature);
    }

    void blockedSocketDeliveryIsBoundedAndDoesNotBlockUi() {
        Fixture fixture;
        QVERIFY(fixture.prepare());
        QVERIFY(fixture.fillQueue());
        QQuickWindow window;
        window.resize(160, 30);
        PaintedBar bar(window.contentItem());
        LoginStartupReporter reporter(nullptr, fixture.runtime, signature);
        reporter.setSurface(&bar);
        reporter.setOutputName("fixture-output");
        QSignalSpy checked(&reporter, &LoginStartupReporter::contextChecked);
        QSignalSpy finished(&reporter, &LoginStartupReporter::finished);
        QTRY_COMPARE(checked.count(), 1);
        int ticks = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&ticks] { ++ticks; });
        timer.start(5);
        QElapsedTimer elapsed;
        elapsed.start();
        window.show();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1000);
        QVERIFY(!finished.first().first().toBool());
        QVERIFY(elapsed.elapsed() < 800);
        QVERIFY(ticks > 10);
        QVERIFY(!reporter.waitingForFrame());
    }
};

QTEST_MAIN(LoginStartupReporterTest)
#include "login_startup_reporter_test.moc"
