#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstring>
#include <QBuffer>
#include <QColorSpace>
#include <QFile>
#include <QImage>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>
#include "wallpaper/transition_images.h"
#include "wallpaper/media_probe.h"
#include <sys/stat.h>

class WallpaperImageTest final : public QObject {
    Q_OBJECT
    QJsonObject validate(const QString &path) {
        return run({QStringLiteral("--validate"), path});
    }
    QJsonObject run(const QStringList &arguments) {
        QProcess helper;
        helper.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), arguments);
        if (!helper.waitForFinished(6000)) { helper.kill(); helper.waitForFinished(1000); return {}; }
        return QJsonDocument::fromJson(helper.readAllStandardOutput()).object();
    }
    QJsonObject prepare(const QString &path, const QSize &size, const QString &fit, const QString &scale = "1") {
        return run({"--prepare", path, QString::number(size.width()), QString::number(size.height()), fit, scale});
    }
    static QImage raster(const QJsonObject &result) {
        return QImage::fromData(QByteArray::fromBase64(result.value("preview").toString().toLatin1()), "PNG");
    }
    static QString fakeHelper(QTemporaryDir &directory, const QByteArray &body) {
        const auto path = directory.filePath("image-helper");
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write("#!/bin/sh\n" + body + '\n') < 0) return {};
        file.close();
        if (!file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return {};
        return path;
    }
private slots:
    void thumbnailRetainsOriginalDimensionsUntilDiscarded() {
        QTemporaryDir directory;
        const auto path = directory.filePath("large.png");
        QImage source(1400, 1050, QImage::Format_RGB32);
        source.fill(Qt::darkCyan);
        QVERIFY(source.save(path));
        HyprShelld::WallpaperMediaProbe probe(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        QSignalSpy finished(&probe, &HyprShelld::WallpaperMediaProbe::finished);
        probe.validate(path);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 6000);
        QVERIFY(finished.constFirst().at(2).toBool());
        QVERIFY(!probe.previewUrl(path).isEmpty());
        QCOMPARE(probe.previewImageSize(path), source.size());
        QVERIFY(!probe.previewImageSize(directory.filePath("other.png")).isValid());
        probe.discardPreview();
        QVERIFY(probe.previewUrl(path).isEmpty());
        QVERIFY(!probe.previewImageSize(path).isValid());
    }

    void transitionEncodingIsFastLosslessAndMetadataFree() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage expected(96, 64, QImage::Format_RGB32);
        for (int y = 0; y < expected.height(); ++y) for (int x = 0; x < expected.width(); ++x)
            expected.setPixel(x, y, qRgb((x * 17 + y) % 256, (y * 29 + x) % 256, (x * y) % 256));
        QImage source = expected;
        source.setText("Private source", "Must not survive preparation");
        source.setColorSpace(QColorSpace::SRgb);
        QVERIFY(source.save(path));
        const auto result = prepare(path, expected.size(), "cover", "1.25");
        QVERIFY2(result.value("valid").toBool(), qPrintable(result.value("message").toString()));
        QCOMPARE(result.value("identity").toString(), HyprShelld::WallpaperTransitionImages::identityForPath(path));
        const auto png = QByteArray::fromBase64(result.value("preview").toString().toLatin1());
        const auto decoded = QImage::fromData(png, "PNG");
        QCOMPARE(decoded, expected);
        QVERIFY(!decoded.hasAlphaChannel());
        QVERIFY(decoded.textKeys().isEmpty());
        QVERIFY(!decoded.colorSpace().isValid());
        QCOMPARE(png.left(8), QByteArray::fromHex("89504e470d0a1a0a"));
        QVERIFY(png.size() > 26);
        QCOMPARE(static_cast<unsigned char>(png[24]), 8); // Eight-bit RGB, not a palette or alpha raster.
        QCOMPARE(static_cast<unsigned char>(png[25]), 2);
        // Assert the encoding policy, not a scheduler-dependent wall-clock deadline.
        // QTest and the QCoreApplication helper can have different default DPI.
        expected.setDotsPerMeterX(decoded.dotsPerMeterX());
        expected.setDotsPerMeterY(decoded.dotsPerMeterY());
        QByteArray expectedPng;
        QBuffer buffer(&expectedPng);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QImageWriter writer(&buffer, "PNG");
        writer.setCompression(11);
        QVERIFY(writer.write(expected));
        QCOMPARE(png, expectedPng);
    }
    void transitionFitUsesOpaqueRenderSize() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(20, 10, QImage::Format_ARGB32);
        image.fill(QColor(255, 0, 0, 128));
        QVERIFY(image.save(path));
        const auto cover = prepare(path, {20, 20}, "cover");
        QVERIFY2(cover.value("valid").toBool(), qPrintable(cover.value("message").toString()));
        QCOMPARE(cover.value("identity").toString(), HyprShelld::WallpaperTransitionImages::identityForPath(path));
        auto prepared = raster(cover);
        QCOMPARE(prepared.size(), QSize(20, 20));
        QVERIFY(!prepared.hasAlphaChannel());
        QCOMPARE(prepared.pixelColor(0, 0), QColor(128, 0, 0));
        QCOMPARE(prepared.pixelColor(19, 19), QColor(128, 0, 0));
        const auto contain = prepare(path, {20, 20}, "contain");
        QVERIFY(contain.value("valid").toBool());
        prepared = raster(contain);
        QCOMPARE(prepared.size(), QSize(20, 20));
        QCOMPARE(prepared.pixelColor(10, 4), QColor(Qt::black));
        QCOMPARE(prepared.pixelColor(10, 5), QColor(128, 0, 0));
        QCOMPARE(prepared.pixelColor(10, 14), QColor(128, 0, 0));
        QCOMPARE(prepared.pixelColor(10, 15), QColor(Qt::black));
    }
    void transitionContainRoundsPhysicalBounds() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(7, 5, QImage::Format_RGB32); image.fill(Qt::green); QVERIFY(image.save(path));
        const auto prepared = raster(prepare(path, {10, 10}, "contain", "1.25"));
        QCOMPARE(prepared.size(), QSize(10, 10));
        // The top 10/7 rounds to 1; the far edge 60/7 rounds to 9.
        QCOMPARE(prepared.pixelColor(5, 0), QColor(Qt::black));
        QCOMPARE(prepared.pixelColor(5, 1), QColor(Qt::green));
        QCOMPARE(prepared.pixelColor(5, 7), QColor(Qt::green));
        QCOMPARE(prepared.pixelColor(5, 8), QColor(Qt::green));
        QCOMPARE(prepared.pixelColor(5, 9), QColor(Qt::black));
    }
    void transitionContainRoundsBothEdgesAtWideOutput() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(640, 360, QImage::Format_RGB32); image.fill(Qt::green); QVERIFY(image.save(path));
        const auto prepared = raster(prepare(path, {3416, 1344}, "contain"));
        QCOMPARE(prepared.size(), QSize(3416, 1344));
        // Exact native rectangle: x=513, width=2390, right-exclusive=2903.
        QCOMPARE(prepared.pixelColor(512, 500), QColor(Qt::black));
        QCOMPARE(prepared.pixelColor(513, 500), QColor(Qt::green));
        QCOMPARE(prepared.pixelColor(2902, 500), QColor(Qt::green));
        QCOMPARE(prepared.pixelColor(2903, 500), QColor(Qt::black));
    }
    void displayDiscoveryRetainsNativeScaleWithoutChangingPublicRows() {
        const auto previous = qgetenv("HYPRLAND_INSTANCE_SIGNATURE");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
            else qputenv("HYPRLAND_INSTANCE_SIGNATURE", previous);
        });
        qputenv("HYPRLAND_INSTANCE_SIGNATURE", "wallpaper-geometry-test");
        QTemporaryDir directory;
        QJsonObject output{{"id", 1}, {"name", "DP-1"}, {"description", "Synthetic display"},
            {"make", "Test"}, {"model", "Test"}, {"serial", ""}, {"colorManagementPreset", "srgb"},
            {"currentFormat", "XRGB8888"}, {"width", 1920}, {"height", 1080}, {"physicalWidth", 500},
            {"physicalHeight", 300}, {"refreshRate", 60}, {"x", 0}, {"y", 0}, {"reserved", QJsonArray{0, 0, 0, 0}},
            {"scale", 1.25}, {"transform", 1}, {"sdrBrightness", 1}, {"sdrSaturation", 1},
            {"sdrMinLuminance", 0}, {"sdrMaxLuminance", 200}, {"focused", true}, {"dpmsStatus", true},
            {"vrr", false}, {"disabled", false}, {"mirrorOf", "none"}, {"availableModes", QJsonArray{"1920x1080@60.00Hz"}}};
        auto bytes = QJsonDocument(QJsonArray{output}).toJson(QJsonDocument::Compact);
        const auto helper = fakeHelper(directory, "printf '%s' '" + bytes + "'");
        QVERIFY(!helper.isEmpty());
        HyprShelld::WallpaperDisplayDiscovery discovery(nullptr, helper);
        QSignalSpy finished(&discovery, &HyprShelld::WallpaperDisplayDiscovery::finished);
        discovery.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
        QVERIFY2(finished.first()[1].toString().isEmpty(), qPrintable(finished.first()[1].toString()));
        const auto rows = finished.takeFirst()[0].toList();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toMap(), (QVariantMap{{"name", "DP-1"}, {"description", "Synthetic display"},
            {"width", 1080}, {"height", 1920}}));
        QCOMPARE(discovery.geometryForOutput("DP-1"), (QVariantMap{{"width", 1080}, {"height", 1920}, {"scale", 1.25}}));
        QVERIFY(discovery.geometryForOutput("missing").isEmpty());

        // A scale-only refresh leaves the public row contract byte-equivalent.
        output.insert("scale", 1.5);
        bytes = QJsonDocument(QJsonArray{output}).toJson(QJsonDocument::Compact);
        QVERIFY(!fakeHelper(directory, "printf '%s' '" + bytes + "'").isEmpty());
        discovery.refresh();
        QVERIFY(discovery.geometryForOutput("DP-1").isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
        QCOMPARE(finished.takeFirst()[0].toList(), rows);
        QCOMPARE(discovery.geometryForOutput("DP-1").value("scale").toDouble(), 1.5);

        QVERIFY(!fakeHelper(directory, "printf 'invalid'").isEmpty());
        discovery.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
        QVERIFY(!finished.takeFirst()[1].toString().isEmpty());
        QVERIFY(discovery.geometryForOutput("DP-1").isEmpty());
    }
    void transitionCoverCropsTheCenter() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(30, 10, QImage::Format_RGB32); image.fill(Qt::green);
        for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x)
            if (x < 10 || x >= 20) image.setPixelColor(x, y, Qt::red);
        QVERIFY(image.save(path));
        const auto prepared = raster(prepare(path, {10, 10}, "cover"));
        QCOMPARE(prepared.size(), QSize(10, 10));
        QCOMPARE(prepared.pixelColor(0, 0), QColor(Qt::green));
        QCOMPARE(prepared.pixelColor(9, 9), QColor(Qt::green));
    }
    void transitionTileKeepsLogicalSourceSize_data() {
        QTest::addColumn<double>("scale");
        QTest::addColumn<int>("period");
        QTest::newRow("ordinary") << 1.0 << 8;
        QTest::newRow("fractional") << 1.25 << 10;
        QTest::newRow("double") << 2.0 << 16;
    }
    void transitionTileKeepsLogicalSourceSize() {
        QFETCH(double, scale); QFETCH(int, period);
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(8, 8, QImage::Format_RGB32); image.fill(Qt::blue);
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 4; ++x) image.setPixelColor(x, y, Qt::red);
        QVERIFY(image.save(path));
        const auto prepared = raster(prepare(path, {64, 32}, "tile", QString::number(scale)));
        QCOMPARE(prepared.size(), QSize(64, 32));
        QCOMPARE(prepared.pixelColor(period / 4, 4), QColor(Qt::red));
        QCOMPARE(prepared.pixelColor(period * 3 / 4, 4), QColor(Qt::blue));
        QCOMPARE(prepared.pixelColor(period + period / 4, 4), QColor(Qt::red));
        for (int x = 0; x < period; ++x)
            QCOMPARE(prepared.pixelColor(x, 4), prepared.pixelColor(x + period, 4));
    }
    void transitionOutputBoundsAndInputs() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(4, 4, QImage::Format_RGB32); image.fill(Qt::blue); QVERIFY(image.save(path));
        for (const auto &size : {QSize(0, 1), QSize(-1, 10), QSize(4097, 1), QSize(1, 4097), QSize(4096, 2049)})
            QVERIFY(!prepare(path, size, "cover").value("valid").toBool());
        for (const auto &fit : {"stretch", "", "COVER"}) QVERIFY(!prepare(path, {10, 10}, fit).value("valid").toBool());
        for (const auto &scale : {"0", "-1", "nan", "inf", "11", "invalid"})
            QVERIFY(!prepare(path, {10, 10}, "tile", scale).value("valid").toBool());
        QVERIFY(!prepare("relative.png", {10, 10}, "cover").value("valid").toBool());
        QVERIFY(!prepare(directory.path() + "/./source.png", {10, 10}, "cover").value("valid").toBool());
        QVERIFY(!prepare(directory.filePath("missing.png"), {10, 10}, "cover").value("valid").toBool());
        const auto maximum = prepare(path, {4096, 2048}, "cover");
        QVERIFY2(maximum.value("valid").toBool(), qPrintable(maximum.value("message").toString()));
        QCOMPARE(raster(maximum).size(), QSize(4096, 2048));
        QVERIFY(QByteArray::fromBase64(maximum.value("preview").toString().toLatin1()).size() <= 32 * 1024 * 1024);
    }
    void transitionPairReadinessIdentityAndDiscard() {
        QTemporaryDir directory;
        const auto oldPath = directory.filePath("old.png"), newPath = directory.filePath("new.png");
        QImage image(30, 20, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(oldPath));
        image.fill(Qt::blue); QVERIFY(image.save(newPath));
        HyprShelld::WallpaperTransitionImages preparation(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        QSignalSpy finished(&preparation, &HyprShelld::WallpaperTransitionImages::finished);
        const auto token = preparation.prepare(oldPath, "cover", newPath, "contain", {200, 100}, 1.25);
        QVERIFY(token != 0);
        QVERIFY(finished.isEmpty());
        QVERIFY(preparation.oldImage().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 14000);
        QCOMPARE(finished.first()[0].toUInt(), token);
        QVERIFY2(finished.first()[1].toBool(), qPrintable(finished.first()[2].toString()));
        QVERIFY(preparation.oldImage().toString().startsWith("data:image/png;base64,"));
        QVERIFY(preparation.newImage().toString().startsWith("data:image/png;base64,"));
        QVERIFY(preparation.sourcesCurrent());
        QVERIFY(QFile::rename(newPath, directory.filePath("saved.png")));
        image.fill(Qt::green); QVERIFY(image.save(newPath));
        QVERIFY(!preparation.sourcesCurrent());
        preparation.discard();
        QVERIFY(preparation.oldImage().isEmpty()); QVERIFY(preparation.newImage().isEmpty());
        QVERIFY(!preparation.sourcesCurrent());
    }
    void transitionPairCancellationAndLatestRequest() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(20, 20, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(path));
        HyprShelld::WallpaperTransitionImages preparation(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        QSignalSpy finished(&preparation, &HyprShelld::WallpaperTransitionImages::finished);
        const auto cancelled = preparation.prepare(path, "cover", path, "cover", {4096, 2048});
        preparation.cancel();
        QTest::qWait(20);
        QVERIFY(finished.isEmpty());
        const auto replaced = preparation.prepare(path, "cover", path, "cover", {4096, 2048});
        QTest::qWait(10);
        const auto latest = preparation.prepare(path, "contain", path, "tile", {30, 40});
        QVERIFY(cancelled != replaced && replaced != latest);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 14000);
        QCOMPARE(finished.first()[0].toUInt(), latest);
        QVERIFY(finished.first()[1].toBool());
        QTest::qWait(30);
        QCOMPARE(finished.size(), 1);
    }
    void transitionPairRejectsMissingCorruptAndInvalidGeometry() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(20, 20, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(path));
        HyprShelld::WallpaperTransitionImages preparation(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        QSignalSpy finished(&preparation, &HyprShelld::WallpaperTransitionImages::finished);
        preparation.prepare(path, "cover", directory.filePath("missing.png"), "cover", {30, 40});
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.takeFirst()[1].toBool());
        preparation.prepare(path, "cover", path, "cover", {4096, 4096});
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.takeFirst()[1].toBool());
        QFile corrupt(directory.filePath("bad.png")); QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("corrupt"); corrupt.close();
        preparation.prepare(path, "cover", corrupt.fileName(), "cover", {30, 40});
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.takeFirst()[1].toBool());
        QVERIFY(preparation.oldImage().isEmpty()); QVERIFY(preparation.newImage().isEmpty());
    }
    void transitionPairBoundsBrokenHelperResponses_data() {
        QTest::addColumn<QByteArray>("body");
        QTest::newRow("malformed") << QByteArray("printf 'not JSON'");
        QTest::newRow("oversized") << QByteArray("exec /usr/bin/dd if=/dev/zero bs=1048576 count=49 2>/dev/null");
        QTest::newRow("crashed") << QByteArray("kill -KILL $$");
        QTest::newRow("timeout") << QByteArray("exec /usr/bin/sleep 30");
    }
    void transitionPairBoundsBrokenHelperResponses() {
        QFETCH(QByteArray, body);
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(20, 20, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(path));
        const auto helper = fakeHelper(directory, body); QVERIFY(!helper.isEmpty());
        HyprShelld::WallpaperTransitionImages preparation(nullptr, helper);
        QSignalSpy finished(&preparation, &HyprShelld::WallpaperTransitionImages::finished);
        preparation.prepare(path, "cover", path, "cover", {20, 20});
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 8000);
        QVERIFY(!finished.first()[1].toBool());
        QVERIFY(!finished.first()[2].toString().isEmpty());
        QVERIFY(preparation.oldImage().isEmpty()); QVERIFY(preparation.newImage().isEmpty());
        QTest::qWait(20);
        QCOMPARE(finished.size(), 1);
    }
    void folderInventoryIsImmediateVisibleRegularAndSorted() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QStringList names{"Z.jpeg", "a.PNG", QString::fromUtf8("photo #%, 日.jpg")};
        for (const auto &name : names) {
            QFile file(directory.filePath(name)); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("not decoded by listing");
        }
        for (const auto &name : {".hidden.png", "other.webp", "ignored.txt"}) {
            QFile file(directory.filePath(name)); QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QVERIFY(QDir(directory.path()).mkdir("nested.png"));
        QFile nested(directory.filePath("nested.png/nested.jpg")); QVERIFY(nested.open(QIODevice::WriteOnly)); nested.close();
        QVERIFY(QFile::link(directory.filePath("a.PNG"), directory.filePath("link.png")));
        QVERIFY(::mkfifo(QFile::encodeName(directory.filePath("pipe.png")).constData(), 0600) == 0);
        const auto result = run({"--list-folder", directory.path()});
        QVERIFY(result.value("error").toString().isEmpty());
        const auto entries = result.value("entries").toArray();
        QCOMPARE(entries.size(), names.size());
        for (auto i = 0; i < names.size(); ++i) {
            QCOMPARE(entries[i].toObject().value("fileName").toString(), names[i]);
            QCOMPARE(entries[i].toObject().value("path").toString(), directory.filePath(names[i]));
            QVERIFY(!entries[i].toObject().value("identity").toString().isEmpty());
        }
    }
    void folderErrorsAreNotEmptySuccess() {
        QTemporaryDir directory;
        for (const auto &path : {QStringLiteral("relative"), directory.filePath("missing"), directory.path() + "/../bad"}) {
            const auto result = run({"--list-folder", path});
            QVERIFY(result.value("entries").toArray().isEmpty());
            QVERIFY(!result.value("error").toString().isEmpty());
        }
        const auto symlink = directory.filePath("link");
        QVERIFY(QFile::link(directory.path(), symlink));
        QVERIFY(!run({"--list-folder", symlink}).value("error").toString().isEmpty());
        QVERIFY(QDir(directory.path()).mkdir("empty"));
        const auto empty = run({"--list-folder", directory.filePath("empty")});
        QVERIFY(empty.contains("entries"));
        QVERIFY(empty.value("entries").toArray().isEmpty());
        QVERIFY(empty.value("error").toString().isEmpty());
    }
    void folderInventoryCountBounds() {
        QTemporaryDir directory;
        for (int i = 0; i < 4096; ++i) {
            QFile file(directory.filePath(QString::number(i) + ".png")); QVERIFY(file.open(QIODevice::WriteOnly));
        }
        const auto full = run({"--list-folder", directory.path()});
        QCOMPARE(full.value("entries").toArray().size(), 4096);
        QVERIFY(full.value("error").toString().isEmpty());
        QFile excessive(directory.filePath("excess.png")); QVERIFY(excessive.open(QIODevice::WriteOnly)); excessive.close();
        const auto tooMany = run({"--list-folder", directory.path()});
        QVERIFY(tooMany.value("entries").toArray().isEmpty());
        QVERIFY(tooMany.value("error").toString().contains("4,096"));
        QTemporaryDir other;
        for (int i = 0; i < 20001; ++i) {
            QFile file(other.filePath(QString::number(i) + ".txt")); QVERIFY(file.open(QIODevice::WriteOnly));
        }
        const auto scanBound = run({"--list-folder", other.path()});
        QVERIFY(scanBound.value("entries").toArray().isEmpty());
        QVERIFY(scanBound.value("error").toString().contains("20,000"));
    }
    void folderInventoryByteBound() {
        QTemporaryDir directory;
        auto selected = directory.path();
        for (int i = 0; i < 20; ++i) selected += '/' + QString(100, 'x');
        QVERIFY(QDir().mkpath(selected));
        for (int i = 0; i < 1100; ++i) {
            QFile file(selected + '/' + QString::number(i) + ".png"); QVERIFY(file.open(QIODevice::WriteOnly));
        }
        const auto result = run({"--list-folder", selected});
        QVERIFY(result.value("entries").toArray().isEmpty());
        QVERIFY(result.value("error").toString().contains("2 MiB"));
    }
    void libraryValidationRejectsReplacementAndSymlinks() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(32, 20, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(path));
        const auto entries = run({"--list-folder", directory.path()}).value("entries").toArray();
        QCOMPARE(entries.size(), 1);
        const auto identity = entries.first().toObject().value("identity").toString();
        QVERIFY(run({"--validate-entry", path, identity}).value("valid").toBool());
        QVERIFY(!run({"--validate-entry", path, "wrong"}).value("valid").toBool());
        const auto original = directory.filePath("original");
        QVERIFY(QFile::rename(path, original));
        QVERIFY(QFile::link(original, path));
        QVERIFY(!run({"--validate-entry", path, identity}).value("valid").toBool());
        // The ordinary explicit-file chooser intentionally retains its existing policy.
        QVERIFY(validate(path).value("valid").toBool());
        QVERIFY(QFile::remove(path));
        image.fill(Qt::blue); QVERIFY(image.save(path));
        QVERIFY(!run({"--validate-entry", path, identity}).value("valid").toBool());
        const auto refreshed = run({"--list-folder", directory.path()}).value("entries").toArray().first().toObject();
        QVERIFY(run({"--validate-entry", path, refreshed.value("identity").toString()}).value("valid").toBool());
    }
    void libraryValidationRejectsReplacedContainingFolder() {
        QTemporaryDir directory;
        const auto folder = directory.filePath("images");
        QVERIFY(QDir().mkpath(folder));
        const auto path = folder + "/source.png";
        QImage image(32, 20, QImage::Format_RGB32); image.fill(Qt::green); QVERIFY(image.save(path));
        const auto identity = run({"--list-folder", folder}).value("entries").toArray().first()
            .toObject().value("identity").toString();
        const auto moved = directory.filePath("moved");
        QVERIFY(QDir().rename(folder, moved));
        QVERIFY(QFile::link(moved, folder));
        QVERIFY(!run({"--validate-entry", path, identity}).value("valid").toBool());
    }
    void realFormatsAndUnusualPaths() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage image(32, 20, QImage::Format_RGB32); image.fill(Qt::green);
        for (const auto &format : {QByteArray("PNG"), QByteArray("JPEG")}) {
            const auto path = directory.filePath(QString::fromUtf8("photo, 日 #%.not-an-extension"));
            QVERIFY(image.save(path, format));
            const auto result = validate(path);
            QVERIFY2(result.value("valid").toBool(), qPrintable(result.value("message").toString()));
            QCOMPARE(result.value("width").toInt(), 32);
            QCOMPARE(result.value("height").toInt(), 20);
        }
    }
    void rejectsCorruptMissingAndNonRegular() {
        QTemporaryDir directory;
        QVERIFY(!validate(directory.filePath("missing.png")).value("valid").toBool());
        QVERIFY(!validate(directory.path()).value("valid").toBool());
        QFile bad(directory.filePath("bad.png")); QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("not an image"); bad.close();
        QVERIFY(!validate(bad.fileName()).value("valid").toBool());
        const auto fifo = directory.filePath("pipe.png");
        QVERIFY(::mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0);
        QVERIFY(!validate(fifo).value("valid").toBool());
    }
    void rejectsBoundsAndUnsupportedFormats() {
        QTemporaryDir directory;
        QImage oversized(16385, 1, QImage::Format_RGB32); oversized.fill(Qt::red);
        const auto path = directory.filePath("wide.png"); QVERIFY(oversized.save(path));
        QVERIFY(!validate(path).value("valid").toBool());
        QImage bmp(20, 20, QImage::Format_RGB32); bmp.fill(Qt::blue);
        const auto other = directory.filePath("fake.png"); QVERIFY(bmp.save(other, "BMP"));
        QVERIFY(!validate(other).value("valid").toBool());
        QFile huge(directory.filePath("large.png")); QVERIFY(huge.open(QIODevice::WriteOnly));
        QVERIFY(huge.resize(32 * 1024 * 1024 + 1)); huge.close();
        QVERIFY(!validate(huge.fileName()).value("valid").toBool());
    }
    void truncatedRealImageRejected() {
        QTemporaryDir directory;
        QImage image(50, 50, QImage::Format_RGB32); image.fill(Qt::green);
        const auto path = directory.filePath("truncated.png"); QVERIFY(image.save(path));
        QFile file(path); QVERIFY(file.open(QIODevice::ReadWrite)); QVERIFY(file.resize(40)); file.close();
        QVERIFY(!validate(path).value("valid").toBool());
    }
    void releaseOnlyStoppedOwnedSocket() {
        QTemporaryDir directory(QStringLiteral("/tmp/hsd-paper-pin-XXXXXX"));
        QVERIFY(directory.isValid());
        QVERIFY(QDir(directory.path()).mkpath("hypr/test-instance"));
        const auto path = directory.filePath("hypr/test-instance/.hyprpaper.sock");
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        const auto encoded = QFile::encodeName(path);
        QVERIFY(encoded.size() < qsizetype(sizeof(address.sun_path)));
        std::memcpy(address.sun_path, encoded.constData(), encoded.size());
        const auto run = [&](const QString &op, int pid) {
            QProcess helper;
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("XDG_RUNTIME_DIR", directory.path());
            env.insert("HYPRLAND_INSTANCE_SIGNATURE", "test-instance");
            env.insert("MAINPID", QString::number(pid));
            env.insert("INVOCATION_ID", QString(32, QLatin1Char('b')));
            helper.setProcessEnvironment(env);
            helper.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {op});
            return helper.waitForFinished(3000) ? helper.exitCode() : -1;
        };
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        QVERIFY(fd >= 0);
        QCOMPARE(::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)), 0);
        QCOMPARE(::listen(fd, 8), 0);
        QCOMPARE(run("--pin-socket", ::getpid() + 1), 1);
        QCOMPARE(run("--release-socket", 0), 0);
        QVERIFY(QFile::exists(path));
        QCOMPARE(run("--pin-socket", ::getpid()), 0);
        QCOMPARE(run("--release-socket", 0), 0);
        QVERIFY(QFile::exists(path));
        QCOMPARE(run("--pin-socket", ::getpid()), 0);
        QVERIFY(QFile::rename(path, path + ".previous"));
        QFile replacement(path);
        QVERIFY(replacement.open(QIODevice::WriteOnly));
        replacement.close();
        QCOMPARE(run("--release-socket", 0), 0);
        QVERIFY(QFile::remove(path));
        QVERIFY(QFile::rename(path + ".previous", path));
        QCOMPARE(run("--pin-socket", ::getpid()), 0);
        ::close(fd);
        QCOMPARE(run("--release-socket", 0), 0);
        QVERIFY(!QFile::exists(path));
    }
    void startupGuardNeverReplacesExistingEntry() {
        QTemporaryDir directory; QVERIFY(directory.isValid());
        QVERIFY(QDir(directory.path()).mkpath("hypr/test-instance"));
        const auto path = directory.filePath("hypr/test-instance/.hyprpaper.sock");
        QProcess helper;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("XDG_RUNTIME_DIR", directory.path());
        environment.insert("HYPRLAND_INSTANCE_SIGNATURE", "test-instance");
        helper.setProcessEnvironment(environment);
        helper.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {"--check-start"});
        QVERIFY(helper.waitForFinished(3000)); QCOMPARE(helper.exitCode(), 0);
        QFile foreign(path); QVERIFY(foreign.open(QIODevice::WriteOnly)); foreign.write("foreign"); foreign.close();
        helper.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {"--check-start"});
        QVERIFY(helper.waitForFinished(3000)); QCOMPARE(helper.exitCode(), 1);
        QVERIFY(foreign.open(QIODevice::ReadOnly)); QCOMPARE(foreign.readAll(), QByteArray("foreign"));
    }
};
QTEST_GUILESS_MAIN(WallpaperImageTest)
#include "wallpaper_image_test.moc"
