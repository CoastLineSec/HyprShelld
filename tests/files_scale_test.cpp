#include "files/file_model.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>

#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

using HyprShelld::FileModel;

class FilesScaleTest final : public QObject {
    Q_OBJECT
    static constexpr int visible = 100000;
    static constexpr int timeout = 60000;
    QTemporaryDir home;
    const QString large = home.filePath("Photos");
    const QString small = home.filePath("Current");
    const QString unicode = QStringLiteral("Marée · 東京 🏔️.jpg");

    static bool add(int at, const QByteArray &name)
    {
        const int file = ::openat(at, name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        return file >= 0 && ::close(file) == 0;
    }

    static bool drained()
    {
        const auto done = QThreadPool::globalInstance()->waitForDone(timeout);
        QCoreApplication::processEvents();
        return done;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid());
        qputenv("HOME", QFile::encodeName(home.path()));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(home.filePath(".config")));
        QVERIFY(QDir().mkpath(large));
        QVERIFY(QDir().mkpath(small));
        QVERIFY(QDir(small).mkdir("Final"));
        const int fd = ::open(QFile::encodeName(large).constData(), O_DIRECTORY | O_RDONLY | O_CLOEXEC);
        QVERIFY(fd >= 0);
        const auto close = qScopeGuard([fd] { ::close(fd); });
        for (int i = 1; i < visible; ++i)
            QVERIFY2(add(fd, "Frame " + QByteArray::number(i) + ".jpg"), "The fixture needs 100,000 free inodes");
        QVERIFY(add(fd, QFile::encodeName(unicode)));
        QVERIFY(add(fd, ".hidden"));
        QVERIFY(add(fd, ".hidden-2"));
    }

    void enumerateAndReselect()
    {
        FileModel model;
        model.setEnabled(true);
        QSignalSpy ready(&model, &FileModel::selectRow);
        QElapsedTimer timer;
        timer.start();
        model.navigate(large);
        QVERIFY(ready.wait(timeout));
        const auto first = timer.elapsed();
        QVERIFY2(model.valid(), qPrintable(model.error()));
        QCOMPARE(model.count(), visible);
        const auto rows = model.rowsNamed({unicode, ".hidden"});
        QCOMPARE(rows.size(), 1);
        const int selected = rows.first().toInt();
        QCOMPARE(model.entry(selected).value("fileName"), unicode);
        const auto selection = model.snapshot(rows);
        model.rememberSelection(selected);
        timer.restart();
        model.setShowHidden(true);
        QVERIFY(ready.wait(timeout));
        const auto withHidden = timer.elapsed();
        QCOMPARE(model.count(), visible + 2);
        QCOMPARE(model.rowsNamed({".hidden", ".hidden-2"}).size(), 2);
        const auto restored = model.reselect(selection);
        QCOMPARE(restored.size(), 1);
        QCOMPARE(ready.last().first().toInt(), restored.first().toInt());
        QCOMPARE(model.entry(restored.first().toInt()).value("fileName"), unicode);
        qInfo() << "Rows" << visible << "first load ms" << first << "hidden refresh ms" << withHidden;
    }

    void filteringUnderLoad()
    {
        FileModel model;
        model.setEnabled(true);
        QSignalSpy ready(&model, &FileModel::selectRow);
        model.navigate(large);
        QVERIFY(ready.wait(timeout));
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 8; ++i) {
            model.setFilter("東京");
            QCOMPARE(model.count(), 1);
            QCOMPARE(model.entry(0).value("fileName"), unicode);
            model.setFilter("missing");
            QCOMPARE(model.count(), 0);
            model.setFilter("frame 1234");
            QCOMPARE(model.count(), 11);
            model.setFilter({});
            QCOMPARE(model.count(), visible);
            QVERIFY(!model.busy());
        }
        qInfo() << "32 filter changes ms" << timer.elapsed();
        model.setFilter("東京");
        model.refresh();
        QVERIFY(ready.wait(timeout));
        QCOMPARE(model.count(), 1);
        QCOMPARE(model.entry(0).value("fileName"), unicode);
    }

    void supersedeAndRecover()
    {
        FileModel model;
        model.setEnabled(true);
        QSignalSpy changed(&model, &FileModel::pathChanged);
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 64; ++i)
            model.navigate(i % 2 ? large : small);
        model.navigate(small);
        QVERIFY(changed.wait(timeout));
        const auto latest = timer.elapsed();
        QVERIFY(drained());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(model.path(), small);
        QCOMPARE(model.count(), 1);
        QVERIFY(!model.canBack());
        model.navigate(large);
        QVERIFY(model.busy());
        timer.restart();
        model.setEnabled(false);
        QVERIFY(drained());
        const auto cancelled = timer.elapsed();
        QVERIFY(!model.busy());
        QVERIFY(!model.valid());
        QCOMPARE(model.count(), 0);
        QVERIFY(model.path().isEmpty());
        model.setEnabled(true);
        model.navigate(small);
        QVERIFY(changed.wait(timeout));
        QVERIFY(model.valid());
        QCOMPARE(model.path(), small);
        QCOMPARE(model.entry(0).value("fileName"), "Final");
        model.navigate(home.filePath("Missing"));
        QTRY_VERIFY_WITH_TIMEOUT(!model.busy(), timeout);
        QVERIFY(!model.error().isEmpty());
        QCOMPARE(model.path(), small);
        model.activate(0);
        QVERIFY(changed.wait(timeout));
        QVERIFY(model.error().isEmpty());
        QCOMPARE(model.path(), small + "/Final");
        qInfo() << "65 navigations to final result ms" << latest << "disable and drain ms" << cancelled;
    }

    void cleanupTestCase()
    {
        struct rusage usage{};
        QVERIFY(!::getrusage(RUSAGE_SELF, &usage));
        qInfo() << "Process peak RSS KiB" << usage.ru_maxrss;
    }
};

QTEST_GUILESS_MAIN(FilesScaleTest)
#include "files_scale_test.moc"
