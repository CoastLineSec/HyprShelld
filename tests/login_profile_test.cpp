#include "login/profile.h"
#include "login/asset.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

using namespace HyprShelld;
using namespace HyprShelld::Login;

class LoginProfileTest final : public QObject {
    Q_OBJECT
    static QByteArray image() {
        QImage value(64, 32, QImage::Format_ARGB32); value.fill(QColor(100, 120, 220, 128));
        value.setText(QStringLiteral("private"), QStringLiteral("SECRET_HOME_METADATA"));
        QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); value.save(&buffer, "PNG"); return bytes;
    }
    static QByteArray run(const QString &program, const QStringList &args, const QByteArray &input, int expected = 0) {
        QProcess process; process.start(program, args);
        if (!process.waitForStarted(1000)) return "start-failed";
        process.write(input); process.closeWriteChannel();
        if (!process.waitForFinished(6000)) { process.kill(); process.waitForFinished(1000); return "timed-out"; }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != expected) return "unexpected-exit:" + process.readAllStandardError();
        return process.readAllStandardOutput();
    }
private slots:
    void roundTripCompletePairAndOutputs() {
        Profile p; p.configRevision = QStringLiteral("18446744073709551615");
        p.fontFamily = QStringLiteral("Manrope"); p.iconTheme = QStringLiteral("Adwaita");
        p.time = {QStringLiteral("12h"), QStringLiteral("ar-EG"), true, false, true};
        p.outputs.insert(QStringLiteral("DP-1"), {0, 1, QStringLiteral("contain")});
        QList<QByteArray> assets{QByteArray("one"), QByteArray("two")}; canonicalizeAssets(p, assets);
        QString error; const auto encoded = encodeProfile(p); const auto parsed = decodeProfile(encoded, error);
        QVERIFY2(parsed, qPrintable(error)); QCOMPARE(encodeProfile(*parsed), encoded);
        QVERIFY(validateAssets(*parsed, assets, error));
        const auto native = presentationFor(*parsed, QStringLiteral("light"), QStringLiteral("/public/profile-1"),
            {{QStringLiteral("DP-1"), QSizeF(800, 600), {}, {}}, {QStringLiteral("HDMI-A-1"), QSizeF(600, 800), {}, {}}});
        QCOMPARE(native.outputs.size(), 2); QVERIFY(native.outputs[0].wallpaperPath.startsWith("/public/profile-1/"));
        QVERIFY(native.outputs[1].wallpaperPath.isEmpty()); QCOMPARE(native.time, p.time);
    }
    void closedFieldsAndSourcePathsRejected_data() {
        QTest::addColumn<QByteArray>("bytes");
        auto p = QJsonDocument::fromJson(encodeProfile(Profile{})).object();
        for (const auto &name : {"command", "path", "latitude", "username", "fontDirectory", "nativeConfig"}) {
            auto o = p; o.insert(QString::fromLatin1(name), QStringLiteral("/home/private/secret"));
            QTest::newRow(name) << QJsonDocument(o).toJson(QJsonDocument::Compact);
        }
        auto o = p; o["fontFamily"] = "/home/private/font"; QTest::newRow("font-path") << QJsonDocument(o).toJson();
        o = p; o["iconTheme"] = "$(touch marker)"; QTest::newRow("command-in-name") << QJsonDocument(o).toJson();
        o = p; o["configRevision"] = "01"; QTest::newRow("revision-canonical") << QJsonDocument(o).toJson();
        o = p; o["modePolicy"] = "solar"; QTest::newRow("private-location-policy") << QJsonDocument(o).toJson();
        o = p; o["assets"] = QJsonArray{QStringLiteral("../private")}; QTest::newRow("asset-path") << QJsonDocument(o).toJson();
        o = p; auto time = o["time"].toObject(); time["format"] = "%S"; o["time"] = time; QTest::newRow("raw-time") << QJsonDocument(o).toJson();
        QTest::newRow("duplicate") << QByteArray("{\"version\":1,\"version\":1}");
    }
    void closedFieldsAndSourcePathsRejected() { QFETCH(QByteArray, bytes); QString error; QVERIFY(!decodeProfile(bytes, error)); QVERIFY(!error.isEmpty()); }
    void digestMismatchBoundsAndDedupe() {
        Profile p; p.outputs[QString{}] = {0, 1, QStringLiteral("cover")};
        QList<QByteArray> assets{QByteArray("same"), QByteArray("same")}; canonicalizeAssets(p, assets);
        QCOMPARE(assets.size(), 1); QCOMPARE(p.outputs[QString{}].lightAsset, 0); QCOMPARE(p.outputs[QString{}].darkAsset, 0);
        QString error; QVERIFY(decodeProfile(encodeProfile(p), error)); QVERIFY(validateAssets(p, assets, error));
        assets[0] = "changed"; QVERIFY(!validateAssets(p, assets, error));
        assets[0] = QByteArray(maximumAssetBytes + 1, 'x'); canonicalizeAssets(p, assets); QVERIFY(!validateAssets(p, assets, error));
        p.assetDigests.clear(); QVERIFY(!decodeProfile(encodeProfile(p), error));
    }
    void fixedScheduleAndLastPublishedPolicy() {
        Profile p; p.modePolicy = QStringLiteral("fixed"); p.lightStartMinute = 420; p.darkStartMinute = 1080;
        const auto utc = QTimeZone::UTC;
        QCOMPARE(modeFor(p, QDateTime(QDate(2026, 9, 14), QTime(6, 59), utc)), QStringLiteral("dark"));
        QCOMPARE(modeFor(p, QDateTime(QDate(2026, 9, 14), QTime(7, 0), utc)), QStringLiteral("light"));
        QCOMPARE(modeFor(p, QDateTime(QDate(2026, 9, 14), QTime(18, 0), utc)), QStringLiteral("dark"));
        // A published schedule keeps its local hours when the machine changes zones.
        const QDateTime instant(QDate(2026, 11, 1), QTime(6, 30), utc);
        const auto newYork = instant.toTimeZone(QTimeZone("America/New_York"));
        const auto kathmandu = instant.toTimeZone(QTimeZone("Asia/Kathmandu"));
        QCOMPARE(newYork.time(), QTime(1, 30));
        QCOMPARE(kathmandu.time(), QTime(12, 15));
        QCOMPARE(modeFor(p, newYork), QStringLiteral("dark"));
        QCOMPARE(modeFor(p, kathmandu), QStringLiteral("light"));
        p.modePolicy = QStringLiteral("last-published"); p.lastPublishedMode = QStringLiteral("light");
        QCOMPARE(modeFor(p, QDateTime(QDate(2026, 9, 14), QTime(23, 59), utc)), QStringLiteral("light"));
        QCOMPARE(modeFor(p, newYork), QStringLiteral("light"));
    }
    void sharedPropertiesReachBothNativeRenderers_data() {
        QTest::addColumn<QString>("mode"); QTest::addColumn<QString>("locale");
        for (const auto &mode : {QStringLiteral("light"), QStringLiteral("dark")})
            for (const auto &locale : {QStringLiteral("en-US"), QStringLiteral("ar-EG")})
                QTest::newRow((mode + u'-' + locale).toLatin1().constData()) << mode << locale;
    }
    void sharedPropertiesReachBothNativeRenderers() {
        QFETCH(QString, mode); QFETCH(QString, locale);
        Profile original;
        original.layout.clock.offsetX = 20;
        original.layout.backgroundDim = 0.35; original.layout.backgroundBlur = 3;
        original.time = {QStringLiteral("12h"), locale, true, false, true};
        original.fontFamily = QStringLiteral("Manrope"); original.iconTheme = QStringLiteral("Adwaita");
        original.borderWidth = 20; original.cornerRadius = 17;
        original.outputs[QString{}] = {0, 1, QStringLiteral("cover")};
        original.outputs[QStringLiteral("DP-1")] = {1, 0, QStringLiteral("contain")};
        QList<QByteArray> assets{QByteArray("day"), QByteArray("night")}; canonicalizeAssets(original, assets);
        QString error; const auto saved = decodeProfile(encodeProfile(original), error);
        QVERIFY2(saved, qPrintable(error)); QCOMPARE(*saved, original);
        const auto presentation = presentationFor(*saved, mode, QStringLiteral("/public/profile-3"),
            {{QStringLiteral("DP-1"), QSizeF(1536, 864), {}, {}, 1.25}, {QStringLiteral("NEW-1"), QSizeF(540, 960), {}, {}, 2}});
        QCOMPARE(presentation.layout, original.layout); QCOMPARE(presentation.time, original.time);
        QCOMPARE(presentation.palette, mode == "light" ? original.palettes.light : original.palettes.dark);
        QCOMPARE(presentation.fontFamily, original.fontFamily); QCOMPARE(saved->iconTheme, original.iconTheme);
        QCOMPARE(presentation.borderWidth, original.borderWidth); QCOMPARE(presentation.cornerRadius, original.cornerRadius);
        QVERIFY(presentation.nativeControls); QCOMPARE(presentation.outputs.size(), 2);
        QCOMPARE(presentation.outputs[0].scale, 1.25); QCOMPARE(presentation.outputs[1].scale, 2.0);
        QVERIFY(presentation.outputs[0].wallpaperPath != presentation.outputs[1].wallpaperPath);
        for (const auto target : {LockLogin::Target::Lock, LockLogin::Target::Login}) {
            const auto native = LockLogin::renderNative(presentation, target, QStringLiteral("/usr/bin/clock"), error);
            QVERIFY2(native, qPrintable(error));
            QVERIFY(native->contains(LockLogin::encodeTimeDisplay(original.time)));
            QVERIFY(native->contains("font_family = Manrope"));
            QVERIFY(native->contains("outline_thickness = 20"));
            QVERIFY(native->contains("outline_thickness = 25\n"));
            QVERIFY(native->contains("outline_thickness = 40\n"));
            QVERIFY(native->contains("rounding = 17"));
            QVERIFY(native->contains("blur_passes = 3"));
            for (const auto &output : presentation.outputs) QVERIFY(native->contains(output.wallpaperPath.toUtf8()));
        }
    }
    void originalWorkerAndIndependentSanitizerStripMetadata() {
        QTemporaryDir temporary; QVERIFY(temporary.isValid());
        const auto original = image(); QVERIFY(original.contains("SECRET_HOME_METADATA"));
        QFile file(temporary.filePath(QStringLiteral("private-source.png"))); QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(original), original.size()); file.close();
        const auto prepared = run(QStringLiteral(WALLPAPER_IMAGE_WORKER), {QStringLiteral("--login-export"), file.fileName()}, {});
        QVERIFY2(prepared.startsWith(QByteArray::fromHex("89504e47")), prepared.constData());
        QVERIFY(!prepared.contains("SECRET_HOME_METADATA"));
        const auto sanitized = run(QStringLiteral(LOGIN_IMAGE_WORKER), {QStringLiteral("--sanitize-stdin")}, prepared);
        QVERIFY2(sanitized.startsWith(QByteArray::fromHex("89504e47")), sanitized.constData());
        QVERIFY(!sanitized.contains("SECRET_HOME_METADATA"));
        const auto decoded = QImage::fromData(sanitized, "PNG"); QVERIFY(!decoded.isNull());
        QCOMPARE(decoded.size(), QSize(64, 32)); QVERIFY(!decoded.hasAlphaChannel()); QVERIFY(decoded.textKeys().isEmpty());
    }
    void sanitizerRejectsCorruptAndOversized() {
        QCOMPARE(run(QStringLiteral(LOGIN_IMAGE_WORKER), {QStringLiteral("--sanitize-stdin")}, QByteArray("broken"), 1), QByteArray{});
        QCOMPARE(run(QStringLiteral(LOGIN_IMAGE_WORKER), {QStringLiteral("--sanitize-stdin")}, QByteArray(maximumAssetBytes + 1, 'x'), 1), QByteArray{});
        QImage large(3000, 10, QImage::Format_RGB32); large.fill(Qt::blue); QByteArray png; QBuffer buffer(&png); QVERIFY(buffer.open(QIODevice::WriteOnly)); QVERIFY(large.save(&buffer, "PNG"));
        QCOMPARE(run(QStringLiteral(LOGIN_IMAGE_WORKER), {QStringLiteral("--sanitize-stdin")}, png, 1), QByteArray{});
    }
};
QTEST_GUILESS_MAIN(LoginProfileTest)
#include "login_profile_test.moc"
