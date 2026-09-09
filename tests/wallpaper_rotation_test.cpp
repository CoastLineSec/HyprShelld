#include "wallpaper/rotation.h"
#include "wallpaper/rotation_schedule.h"
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace HyprShelld;

namespace {
QDateTime utc(int hour = 8, int minute = 0) {
    return QDateTime(QDate(2026, 9, 9), QTime(hour, minute), QTimeZone::utc());
}
bool image(const QString &path) {
    QImage image(48, 32, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    return image.save(path, "PNG");
}
WallpaperAssignment assignment(const QString &folder, bool paused = false) {
    WallpaperAssignment value;
    value.mode = "rotation";
    value.rotation.folder = folder;
    value.rotation.paused = paused;
    return value;
}
}

class WallpaperRotationTest final : public QObject {
    Q_OBJECT
private slots:
    void intervalForwardJumpAndResumeCoalesce() {
        WallpaperRotationSchedule schedule;
        schedule.configure("interval", 5, QTime(9, 0), false, utc());
        QCOMPARE(schedule.nextChange(), utc(8, 5));
        QVERIFY(!schedule.evaluate(utc(8, 4)));
        QVERIFY(schedule.evaluate(utc(8, 5)));
        QCOMPARE(schedule.nextChange(), utc(8, 10));
        QVERIFY(schedule.evaluate(utc(16)));
        QVERIFY(!schedule.evaluate(utc(16)));
        QCOMPARE(schedule.nextChange(), utc(16, 5));
        schedule.configure("interval", 5, QTime(9, 0), true, utc(16));
        QVERIFY(!schedule.nextChange().isValid());
        QVERIFY(!schedule.evaluate(utc(20)));
        schedule.configure("interval", 5, QTime(9, 0), false, utc(20));
        QVERIFY(schedule.evaluate(utc(20)));
        QVERIFY(!schedule.evaluate(utc(20)));
        QCOMPARE(schedule.nextChange(), utc(20, 5));
    }
    void backwardsClockAndManualStepResetInterval() {
        WallpaperRotationSchedule schedule;
        schedule.configure("interval", 5, QTime(9, 0), false, utc());
        QVERIFY(!schedule.evaluate(utc(7)));
        QCOMPARE(schedule.nextChange(), utc(7, 5));
        schedule.manuallyAdvanced(utc(7, 4));
        QCOMPARE(schedule.nextChange(), utc(7, 9));
        QVERIFY(!schedule.evaluate(utc(7, 5)));
    }
    void dailyGapMovesForwardAndFoldRunsOnce() {
        const QTimeZone zone("America/New_York");
        QVERIFY(zone.isValid());
        WallpaperRotationSchedule gap;
        const QDateTime morning(QDate(2026, 3, 8), QTime(0, 0), zone);
        gap.configure("daily", 5, QTime(2, 30), false, morning);
        QCOMPARE(gap.nextChange().time(), QTime(3, 30));
        QVERIFY(gap.evaluate(gap.nextChange()));
        QCOMPARE(gap.nextChange(), QDateTime(QDate(2026, 3, 9), QTime(2, 30), zone));
        WallpaperRotationSchedule fold;
        fold.configure("daily", 5, QTime(1, 30), false, QDateTime(QDate(2026, 11, 1), QTime(0, 0), zone));
        const auto first = fold.nextChange();
        QCOMPARE(first.offsetFromUtc(), -4 * 3600);
        QVERIFY(fold.evaluate(first));
        QVERIFY(!fold.evaluate(first.addSecs(3600)));
        QCOMPARE(fold.nextChange().date(), QDate(2026, 11, 2));
    }
    void dailySleepBeforeTodaysBoundaryKeepsThatBoundary() {
        WallpaperRotationSchedule schedule;
        schedule.configure("daily", 5, QTime(9, 0), false, utc());
        const auto wake = utc().addDays(3);
        QVERIFY(schedule.evaluate(wake));
        QCOMPARE(schedule.nextChange(), utc(9).addDays(3));
        QVERIFY(!schedule.evaluate(wake));
        QVERIFY(schedule.evaluate(utc(9).addDays(3)));
    }
    void dailyClockRollbackDoesNotRepeatConsumedDate() {
        WallpaperRotationSchedule schedule;
        schedule.configure("daily", 5, QTime(9, 0), false, utc());
        QVERIFY(schedule.evaluate(utc(9)));
        QVERIFY(!schedule.evaluate(utc(8)));
        QVERIFY(!schedule.evaluate(utc(9)));
        QCOMPARE(schedule.nextChange(), utc(9).addDays(1));
    }
    void timezoneChangeUsesNextLocalOccurrence() {
        WallpaperRotationSchedule schedule;
        schedule.configure("daily", 5, QTime(9, 0), false, utc());
        const auto changed = utc().toTimeZone(QTimeZone("Asia/Tokyo"));
        QVERIFY(!schedule.evaluate(changed));
        QCOMPARE(schedule.nextChange(), QDateTime(changed.date().addDays(1), QTime(9, 0), changed.timeZone()));
        QVERIFY(!schedule.evaluate(changed));
    }
    void sortedSelectionWrapsAndSkipsDamagedHiddenAndSymlinkEntries() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto first = directory.filePath("a.png");
        const auto last = directory.filePath(QString::fromUtf8("雪, z.png"));
        QVERIFY(image(first)); QVERIFY(image(last));
        QVERIFY(image(directory.filePath(".hidden.png")));
        QVERIFY(QFile::link(last, directory.filePath("b-link.png")));
        QFile corrupt(directory.filePath("c-bad.png"));
        QVERIFY(corrupt.open(QIODevice::WriteOnly)); corrupt.write("not an image"); corrupt.close();
        auto now = utc();
        WallpaperRotationController controller(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER), [&] { return now; });
        controller.configure({{QString{}, assignment(directory.path())}}, {QString{}});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), first);
        QVERIFY(controller.snapshot().first().toObject().value("path").toString().isEmpty());
        controller.accepted({}, first);
        QCOMPARE(controller.snapshot().first().toObject().value("path").toString(), first);
        QVERIFY(controller.step({}, 1));
        QVERIFY(!controller.step({}, 1));
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), last);
        QCOMPARE(controller.snapshot().first().toObject().value("path").toString(), first);
        controller.accepted({}, last);
        QVERIFY(controller.step({}, 1));
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), first);
        QVERIFY(controller.step({}, -1));
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), last);
    }
    void pausedManualStepsAndDeletedSelectionPreserveState() {
        QTemporaryDir directory;
        const auto first = directory.filePath("a.png"), second = directory.filePath("b.png");
        QVERIFY(image(first)); QVERIFY(image(second));
        auto now = utc();
        auto configured = assignment(directory.path(), true);
        WallpaperRotationController controller(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER), [&] { return now; });
        controller.configure({{QString{}, configured}}, {QString{}});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), first);
        now = now.addSecs(3600); controller.checkSchedule();
        QVERIFY(!controller.busy()); QCOMPARE(controller.selectedPath({}), first);
        QVERIFY(controller.step({}, 1));
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), second);
        QVERIFY(controller.snapshot().first().toObject().value("paused").toBool());
        QVERIFY(QFile::remove(second));
        QVERIFY(controller.step({}, 1));
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), first);
        controller.accepted({}, first);
        QVERIFY(QFile::remove(first));
        QVERIFY(controller.step({}, 1));
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.snapshot().first().toObject().value("status").toString(), QStringLiteral("empty"));
        QCOMPARE(controller.snapshot().first().toObject().value("path").toString(), first);
    }
    void inactiveAssignmentsNeverEnumerateAndFolderChangesClearPublication() {
        QTemporaryDir first, second;
        QVERIFY(image(first.filePath("a.png"))); QVERIFY(image(second.filePath("b.png")));
        auto now = utc();
        WallpaperRotationController controller(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER), [&] { return now; });
        controller.configure({{QString{}, assignment(first.path())}, {"DP-2", assignment("/not-read")}}, {});
        QVERIFY(!controller.busy()); QVERIFY(!controller.step({}, 1));
        controller.configure({{QString{}, assignment(first.path())}, {"DP-2", assignment("/not-read")}}, {QString{}});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        controller.accepted({}, controller.selectedPath({}));
        QVERIFY(!controller.snapshot().first().toObject().value("path").toString().isEmpty());
        QVERIFY(!controller.step("DP-2", 1));
        controller.configure({{QString{}, assignment(second.path())}}, {QString{}});
        QVERIFY(controller.snapshot().first().toObject().value("path").toString().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), second.filePath("b.png"));
        controller.suspend(); now = now.addDays(2); controller.checkSchedule();
        QVERIFY(!controller.busy()); QVERIFY(!controller.step({}, 1));
    }
    void reportedSelectionAndScheduleOnlyChangesDoNotResetImage() {
        QTemporaryDir directory;
        const auto first = directory.filePath("a.png"), second = directory.filePath("b.png");
        QVERIFY(image(first)); QVERIFY(image(second));
        auto now = utc();
        auto configured = assignment(directory.path());
        WallpaperRotationController controller(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER), [&] { return now; });
        QSignalSpy selection(&controller, &WallpaperRotationController::selectionChanged);
        controller.configure({{QString{}, configured}}, {QString{}}, {{QString{}, second}});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), second);
        QCOMPARE(selection.size(), 1);
        configured.rotation.intervalMinutes = 20;
        configured.rotation.paused = true;
        controller.configure({{QString{}, configured}}, {QString{}});
        QVERIFY(!controller.busy()); QCOMPARE(selection.size(), 1);
        QCOMPARE(controller.selectedPath({}), second);
        configured.rotation.paused = false;
        controller.configure({{QString{}, configured}}, {QString{}});
        QVERIFY(!controller.busy()); QCOMPARE(selection.size(), 1);
        now = now.addSecs(1200); controller.checkSchedule();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), first);
        QCOMPARE(selection.size(), 2);
    }
    void pauseCancelsQueuedAutomaticAdvanceButManualStepRemainsAllowed() {
        QTemporaryDir directory;
        QVERIFY(image(directory.filePath("a.png"))); QVERIFY(image(directory.filePath("b.png")));
        auto now = utc(); auto configured = assignment(directory.path());
        WallpaperRotationController controller(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER), [&] { return now; });
        controller.configure({{QString{}, configured}}, {QString{}});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        controller.setApplying(true);
        now = now.addSecs(300); controller.checkSchedule();
        QVERIFY(controller.busy());
        configured.rotation.paused = true;
        controller.configure({{QString{}, configured}}, {QString{}});
        QVERIFY(!controller.busy());
        controller.setApplying(false); QTest::qWait(100);
        QCOMPARE(controller.selectedPath({}), directory.filePath("a.png"));
        QVERIFY(controller.step({}, 1));
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), directory.filePath("b.png"));
    }
    void unusableFolderStopsAtBoundedCandidateBudget() {
        QTemporaryDir directory;
        for (int index = 0; index < 33; ++index) {
            QFile corrupt(directory.filePath(QStringLiteral("%1.png").arg(index, 2, 10, QLatin1Char('0'))));
            QVERIFY(corrupt.open(QIODevice::WriteOnly)); corrupt.write("not an image");
        }
        QVERIFY(image(directory.filePath("z-valid.png")));
        WallpaperRotationController controller(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        controller.configure({{QString{}, assignment(directory.path())}}, {QString{}});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 15000);
        const auto row = controller.snapshot().first().toObject();
        QCOMPARE(row.value("status").toString(), QStringLiteral("failed"));
        QVERIFY(row.value("message").toString().contains("32"));
        QVERIFY(controller.selectedPath({}).isEmpty());
    }
    void pauseCancelsWorkingAutomaticPreparationButNotManualPreparation() {
        QTemporaryDir directory;
        const auto first = directory.filePath("a.png"), second = directory.filePath("b.png");
        QVERIFY(image(first)); QVERIFY(image(second));
        const auto marker = directory.filePath("delay"), started = directory.filePath("started");
        const auto helperPath = directory.filePath("image-helper");
        QFile helper(helperPath);
        QVERIFY(helper.open(QIODevice::WriteOnly));
        const auto parameters = QJsonDocument(QJsonArray{marker, started, QStringLiteral(WALLPAPER_IMAGE_HELPER)})
                                    .toJson(QJsonDocument::Compact);
        helper.write("#!/usr/bin/python3\nimport os,sys,time\nmarker,started,real=" + parameters
            + "\nif sys.argv[1]=='--list-folder' and os.path.exists(marker):\n"
              " open(started,'w').close()\n time.sleep(0.6)\n"
              "os.execv(real,[real]+sys.argv[1:])\n");
        helper.close();
        QVERIFY(helper.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        auto now = utc(); auto configured = assignment(directory.path());
        WallpaperRotationController controller(nullptr, helperPath, [&] { return now; });
        QSignalSpy selection(&controller, &WallpaperRotationController::selectionChanged);
        controller.configure({{QString{}, configured}}, {QString{}});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), first);
        controller.accepted({}, first);
        QFile delay(marker); QVERIFY(delay.open(QIODevice::WriteOnly)); delay.close();

        now = now.addSecs(300); controller.checkSchedule();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(started), 2000);
        configured.rotation.paused = true;
        controller.configure({{QString{}, configured}}, {QString{}});
        QVERIFY(!controller.busy());
        QTest::qWait(750);
        QCOMPARE(controller.selectedPath({}), first);
        QCOMPARE(selection.size(), 1);
        auto row = controller.snapshot().first().toObject();
        QCOMPARE(row.value("status").toString(), QStringLiteral("paused"));
        QCOMPARE(row.value("path").toString(), first);
        QVERIFY(row.value("nextChange").toString().isEmpty());

        QVERIFY(QFile::remove(started));
        configured.rotation.paused = false;
        controller.configure({{QString{}, configured}}, {QString{}});
        QVERIFY(controller.step({}, 1));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(started), 2000);
        configured.rotation.paused = true;
        controller.configure({{QString{}, configured}}, {QString{}});
        QVERIFY(controller.busy());
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(controller.selectedPath({}), second);
        QCOMPARE(selection.size(), 2);
        QCOMPARE(controller.snapshot().first().toObject().value("status").toString(), QStringLiteral("paused"));
    }
};
QTEST_GUILESS_MAIN(WallpaperRotationTest)
#include "wallpaper_rotation_test.moc"
