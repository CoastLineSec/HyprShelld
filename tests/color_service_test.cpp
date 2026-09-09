#include "colord/color_service.h"
#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonArray>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using namespace HyprShelld;

class ColorServiceTest final : public QObject {
    Q_OBJECT
    static QJsonObject read(const ColorService &service) { return QJsonDocument::fromJson(service.GetSnapshot().toUtf8()).object(); }
    static QString primary(const ColorService &service, const char *mode) {
        return read(service).value("palettes").toObject().value(mode).toObject().value("primary").toObject().value("rgb").toString();
    }
    static QString image(const QString &path, const QColor &color) {
        QImage value(80, 50, QImage::Format_ARGB32); value.fill(color);
        return value.save(path) ? path : QString{};
    }
    static ColorConfig images(const QString &light, const QString &dark) {
        ColorConfig config; config.source = "wallpaper"; config.wallpaper.source = "images";
        config.wallpaper.lightPath = light; config.wallpaper.darkPath = dark; return config;
    }
    static QJsonObject extractColors(const QString &path) {
        QProcess process;
        process.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {"--colors", path});
        if (!process.waitForFinished(10000)) {
            process.kill();
            process.waitForFinished(1000);
            return {{"message", "Color extraction did not finish"}};
        }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
            return {{"message", QString::fromUtf8(process.readAllStandardError())}};
        return QJsonDocument::fromJson(process.readAllStandardOutput()).object();
    }
private slots:
    void taggedWideGamutSamplesAreConvertedToSrgb_data() {
        QTest::addColumn<int>("profile");
        QTest::newRow("display-p3") << int(QColorSpace::DisplayP3);
        QTest::newRow("adobe-rgb") << int(QColorSpace::AdobeRgb);
    }

    void taggedWideGamutSamplesAreConvertedToSrgb() {
        QFETCH(int, profile);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("wide-gamut.png");
        QImage value(80, 50, QImage::Format_RGB32);
        value.fill(QColor(140, 100, 75));
        value.setColorSpace(QColorSpace(QColorSpace::NamedColorSpace(profile)));
        QVERIFY(value.save(path));
        const QImage decoded(path);
        QVERIFY(!decoded.isNull());
        QVERIFY(decoded.colorSpace().isValid());
        QCOMPARE(decoded.colorSpace(), value.colorSpace());
        const auto converted = decoded.convertedToColorSpace(QColorSpace::SRgb);
        QVERIFY(!converted.isNull());
        const auto expected = converted.pixelColor(0, 0).name(QColor::HexRgb);
        // These inputs deliberately change bytes under conversion, so merely
        // relabeling the source's RGB samples as sRGB cannot pass.
        QVERIFY(expected != decoded.pixelColor(0, 0).name(QColor::HexRgb));
        const auto result = extractColors(path);
        QVERIFY2(result.value("valid").toBool(), qPrintable(result.value("message").toString()));
        const auto swatches = result.value("swatches").toArray();
        QCOMPARE(swatches.size(), 1);
        QCOMPARE(swatches.first().toObject().value("color").toObject().value("rgb").toString(), expected);
        QCOMPARE(swatches.first().toObject().value("color").toObject().value("opacity").toDouble(), 1.0);
    }

    void untaggedSamplesUseSrgbWithoutChangingColorBytes() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage value(150, 75, QImage::Format_RGB32);
        for (int y = 0; y < value.height(); ++y)
            for (int x = 0; x < value.width(); ++x)
                value.setPixelColor(x, y, x < 50 ? QColor(140, 100, 75) : QColor(40, 140, 200));
        QVERIFY(!value.colorSpace().isValid());
        const auto untaggedPath = directory.filePath("untagged.png");
        QVERIFY(value.save(untaggedPath));
        QVERIFY(!QImage(untaggedPath).colorSpace().isValid());
        value.setColorSpace(QColorSpace::SRgb);
        const auto taggedPath = directory.filePath("srgb.png");
        QVERIFY(value.save(taggedPath));
        const auto untagged = extractColors(untaggedPath);
        const auto tagged = extractColors(taggedPath);
        QVERIFY2(untagged.value("valid").toBool(), qPrintable(untagged.value("message").toString()));
        QVERIFY2(tagged.value("valid").toBool(), qPrintable(tagged.value("message").toString()));
        QCOMPARE(untagged.value("swatches"), tagged.value("swatches"));
        QCOMPARE(untagged.value("swatches").toArray().size(), 2);
        const auto repeated = extractColors(untaggedPath);
        QCOMPARE(repeated, untagged);
    }

    void orientedJpegAndDecodedReferenceHaveTheSameSamples() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage value(300, 100, QImage::Format_RGB32);
        for (int y = 0; y < value.height(); ++y)
            for (int x = 0; x < value.width(); ++x)
                value.setPixelColor(x, y, x < 90 ? QColor(205, 70, 40) : y < 40 ? QColor(60, 120, 190) : QColor(65, 150, 100));
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(value.save(&buffer, "JPEG", 100));
        QVERIFY(jpeg.startsWith(QByteArray::fromHex("ffd8")));
        // APP1: Exif header, little-endian TIFF, one SHORT orientation entry
        // (orientation 6 = rotate 90 clockwise). No external fixture needed.
        const auto exif = QByteArray::fromHex("ffe1002245786966000049492a0008000000010012010300010000000600000000000000");
        jpeg.insert(2, exif);
        const auto jpegPath = directory.filePath("oriented.jpg");
        QFile file(jpegPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(jpeg), jpeg.size());
        file.close();
        QImageReader reader(jpegPath);
        QCOMPARE(reader.transformation(), QImageIOHandler::Transformations(QImageIOHandler::TransformationRotate90));
        reader.setAutoTransform(true);
        const auto reference = reader.read();
        QVERIFY(!reference.isNull());
        QCOMPARE(reference.size(), QSize(100, 300));
        const auto referencePath = directory.filePath("decoded-oriented.png");
        QVERIFY(reference.save(referencePath));
        const auto oriented = extractColors(jpegPath);
        const auto decoded = extractColors(referencePath);
        QVERIFY2(oriented.value("valid").toBool(), qPrintable(oriented.value("message").toString()));
        QVERIFY2(decoded.value("valid").toBool(), qPrintable(decoded.value("message").toString()));
        QCOMPARE(oriented.value("swatches"), decoded.value("swatches"));
    }

    void defaultAndExactCustomColors() {
        ColorService service(QDBusConnection("color-unit"), QStringLiteral(WALLPAPER_IMAGE_HELPER));
        service.setInputs({}, {}, "0", "light");
        QTRY_COMPARE(read(service).value("status").toString(), QStringLiteral("ready"));
        QCOMPARE(read(service).value("palettes").toObject(), Colors::pairToObject(Colors::defaults()));
        ColorConfig config; config.source = "custom"; config.custom = {"#123456", "#abcdef"};
        service.setInputs(config, {}, "1", "dark");
        QTRY_COMPARE(primary(service, "dark"), QStringLiteral("#abcdef"));
        QCOMPARE(primary(service, "light"), QStringLiteral("#123456"));
        config.darkOverrides.insert("companion", *Colors::parseHex("#123456"));
        service.setInputs(config, {}, "2", "dark");
        QTRY_COMPARE(read(service).value("palettes").toObject().value("dark").toObject().value("companion").toObject().value("rgb").toString(), QStringLiteral("#123456"));
    }

    void configuredConnectorAndDisabledWallpaper() {
        QTemporaryDir directory; QVERIFY(directory.isValid());
        const auto red = image(directory.filePath("red.png"), Qt::red);
        const auto blue = image(directory.filePath("blue.png"), Qt::blue);
        QVERIFY(!red.isEmpty() && !blue.isEmpty());
        WallpaperConfig wallpaper; wallpaper.defaultAssignment.path = blue;
        wallpaper.outputs.insert("DP-2", {.path = red});
        ColorConfig config; config.source = "wallpaper"; config.wallpaper.source = "connector"; config.wallpaper.connector = "DP-2";
        ColorService service(QDBusConnection("color-unit"), QStringLiteral(WALLPAPER_IMAGE_HELPER));
        service.setInputs(config, wallpaper, "1", "dark");
        QTRY_COMPARE_WITH_TIMEOUT(read(service).value("status").toString(), QStringLiteral("ready"), 10000);
        QCOMPARE(read(service).value("sources").toObject().value("light").toObject().value("path").toString(), red);
        QCOMPARE(read(service).value("sources").toObject().value("dark").toObject().value("path").toString(), red);
        const auto generation = read(service).value("generation");
        service.setInputs(config, wallpaper, "2", "light");
        QCOMPARE(read(service).value("generation"), generation);
        QCOMPARE(read(service).value("mode").toString(), QStringLiteral("light"));
    }

    void missingSourceKeepsLastPair() {
        ColorService service(QDBusConnection("color-unit"), QStringLiteral(WALLPAPER_IMAGE_HELPER));
        service.setInputs({}, {}, "0", "dark");
        QTRY_COMPARE(read(service).value("status").toString(), QStringLiteral("ready"));
        const auto pair = read(service).value("palettes");
        QTemporaryDir directory;
        service.setInputs(images(directory.filePath("missing-light.png"), directory.filePath("missing-dark.png")), {}, "1", "dark");
        QTRY_COMPARE(read(service).value("status").toString(), QStringLiteral("degraded"));
        QCOMPARE(read(service).value("palettes"), pair);
        QVERIFY(!read(service).value("error").toString().isEmpty());
        service.setUnavailable("Configuration unavailable");
        QCOMPARE(read(service).value("palettes"), pair);
        QCOMPARE(read(service).value("status").toString(), QStringLiteral("unavailable"));
    }

    void previewAndCancelNeverPublish() {
        ColorService service(QDBusConnection("color-unit"), QStringLiteral(WALLPAPER_IMAGE_HELPER));
        service.setInputs({}, {}, "0", "dark");
        QTRY_COMPARE(read(service).value("status").toString(), QStringLiteral("ready"));
        const auto saved = service.GetSnapshot();
        ColorConfig custom; custom.source = "custom"; custom.custom.dark = "#f01020";
        QSignalSpy previews(&service, &ColorService::previewFinished);
        const auto id = service.Preview(colorConfigToJson(custom));
        QVERIFY(!id.isEmpty());
        QTRY_COMPARE(previews.size(), 1);
        QCOMPARE(previews[0][1].toString(), id);
        QCOMPARE(service.GetSnapshot(), saved);
        previews.clear();
        const auto canceled = service.Preview(colorConfigToJson(custom));
        QVERIFY(service.Cancel(canceled));
        QTest::qWait(20);
        QVERIFY(previews.isEmpty());
        QCOMPARE(service.GetSnapshot(), saved);
    }

    void splitToSharedSourceDiscardsOldResults() {
        QTemporaryDir directory;
        const auto red = image(directory.filePath("slow-red.png"), Qt::red);
        const auto blue = image(directory.filePath("blue.png"), Qt::blue);
        ColorService service(QDBusConnection("color-unit"), QCoreApplication::applicationFilePath());
        service.setInputs(images(blue, red), {}, "1", "dark");
        QTest::qWait(80);
        service.setInputs(images(blue, blue), {}, "2", "dark");
        QTRY_COMPARE_WITH_TIMEOUT(read(service).value("status").toString(), QStringLiteral("ready"), 10000);
        QCOMPARE(read(service).value("sources").toObject().value("dark").toObject().value("path").toString(), blue);
        const auto result = read(service).value("palettes");
        QTest::qWait(450);
        QCOMPARE(read(service).value("palettes"), result);
        QCOMPARE(read(service).value("inputRevision").toString(), QStringLiteral("2"));
    }

    void samePathReplacementRefreshesColors() {
        QTemporaryDir directory;
        const auto path = image(directory.filePath("changing.png"), Qt::red);
        ColorService service(QDBusConnection("color-unit"), QStringLiteral(WALLPAPER_IMAGE_HELPER));
        service.setInputs(images(path, path), {}, "1", "dark");
        QTRY_COMPARE_WITH_TIMEOUT(read(service).value("status").toString(), QStringLiteral("ready"), 10000);
        const auto previous = primary(service, "dark");
        QVERIFY(!image(path, Qt::blue).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(read(service).value("status").toString() == "ready" && primary(service, "dark") != previous, 10000);
    }

    void changedPreviewSourceCannotPublishMixedPair() {
        QTemporaryDir directory;
        const auto first = image(directory.filePath("first.png"), Qt::blue);
        const auto second = image(directory.filePath("slow-second.png"), Qt::red);
        ColorService service(QDBusConnection("color-unit"), QCoreApplication::applicationFilePath());
        service.setInputs({}, {}, "0", "dark");
        QTRY_COMPARE(read(service).value("status").toString(), QStringLiteral("ready"));
        QSignalSpy previews(&service, &ColorService::previewFinished);
        service.Preview(colorConfigToJson(images(first, second)));
        QTest::qWait(180);
        QVERIFY(!image(first, Qt::green).isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(previews.size(), 1, 10000);
        const auto result = QJsonDocument::fromJson(previews[0][2].toString().toUtf8()).object();
        QCOMPARE(result.value("status").toString(), QStringLiteral("degraded"));
        QCOMPARE(read(service).value("status").toString(), QStringLiteral("ready"));
    }

    void newRequestDoesNotJoinObsoletePreviewJob() {
        QTemporaryDir directory;
        const auto path = image(directory.filePath("slow-shared.png"), Qt::red);
        ColorService service(QDBusConnection("color-unit"), QCoreApplication::applicationFilePath());
        service.setInputs({}, {}, "0", "dark");
        QTRY_COMPARE(read(service).value("status").toString(), QStringLiteral("ready"));
        service.Preview(colorConfigToJson(images(path, path)));
        QTest::qWait(80);
        QVERIFY(!image(path, Qt::blue).isEmpty());
        service.setInputs(images(path, path), {}, "1", "dark");
        QTRY_COMPARE_WITH_TIMEOUT(read(service).value("status").toString(), QStringLiteral("ready"), 10000);
        const auto pair = Colors::pairFromObject(read(service).value("palettes").toObject());
        QVERIFY(pair);
        const auto hue = Colors::toHsl(pair->dark.value("primary")).hue;
        QVERIFY(hue > 220 && hue < 260);
    }

    void alphaSamplesAndBrokenImages() {
        QTemporaryDir directory;
        QImage value(20,20,QImage::Format_ARGB32); value.fill(Qt::transparent);
        for (int y=0; y<20; ++y) for (int x=0; x<10; ++x) value.setPixelColor(x,y,QColor(255,0,0,128));
        const auto path=directory.filePath("alpha.png"); QVERIFY(value.save(path));
        QProcess process; process.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {"--colors",path});
        QVERIFY(process.waitForFinished(10000)); QCOMPARE(process.exitCode(),0);
        const auto data=QJsonDocument::fromJson(process.readAllStandardOutput()).object();
        QVERIFY(data.value("valid").toBool()); QVERIFY(!data.value("swatches").toArray().isEmpty());
        value.fill(Qt::transparent); QVERIFY(value.save(path));
        process.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {"--colors",path});
        QVERIFY(process.waitForFinished(10000)); QCOMPARE(process.exitCode(),1);
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args=app.arguments();
    if (args.size()==3 && args[1]=="--colors") {
        if (args[2].contains("slow-")) QThread::msleep(400);
        QProcess process; process.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), args.mid(1));
        if (!process.waitForFinished(10000)) return 1;
        QFile output; if (!output.open(stdout, QIODevice::WriteOnly)) return 1;
        output.write(process.readAllStandardOutput()); output.flush(); return process.exitCode();
    }
    ColorServiceTest test; return QTest::qExec(&test, argc, argv);
}
#include "color_service_test.moc"
