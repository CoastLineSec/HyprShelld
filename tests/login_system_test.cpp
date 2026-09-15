#include "login/system_store.h"
#include "login/profile.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>

using namespace HyprShelld::Login;
namespace {
bool write(const QString &path, const QByteArray &bytes) {
    QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
struct Fixture {
    QTemporaryDir directory;
    SystemPaths paths;
    Fixture() {
        paths.stateDirectory = directory.path() + QStringLiteral("/state");
        paths.displayManagerAlias = directory.path() + QStringLiteral("/units/display-manager.service");
        paths.loginUnit = directory.path() + QStringLiteral("/units/hyprshelld-login.service");
        QDir().mkpath(paths.stateDirectory);
        QDir().mkpath(directory.path() + QStringLiteral("/units"));
        write(paths.loginUnit, "[Service]\nExecStart=/bin/false\n");
    }
    SystemStore store() { return SystemStore(paths, uint(getuid())); }
    void link(const QString &target) {
        QFile::remove(paths.displayManagerAlias);
        ::symlink(QFile::encodeName(target).constData(), QFile::encodeName(paths.displayManagerAlias).constData());
    }
    void editState(const std::function<void(QJsonObject &)> &change) {
        QFile file(paths.stateDirectory + QStringLiteral("/state.json"));
        if (!file.open(QIODevice::ReadOnly)) return;
        auto value = QJsonDocument::fromJson(file.readAll()).object();
        file.close(); change(value);
        write(file.fileName(), QJsonDocument(value).toJson(QJsonDocument::Compact));
    }
};
const auto sanitize = [](const QByteArray &input, QByteArray &output) { output = input; return true; };
}

class LoginSystemTest : public QObject {
    Q_OBJECT
private slots:
    void emptyInspectionIsPassive() {
        Fixture f; auto store = f.store(); QVERIFY(store.load());
        const auto snapshot = store.snapshot(1000);
        QCOMPARE(snapshot.size(), 12);
        QCOMPARE(store.snapshot().size(), 11);
        QCOMPARE(snapshot[QStringLiteral("mode")], QStringLiteral("off"));
        QVERIFY(!snapshot[QStringLiteral("enabled")].toBool());
        QVERIFY(!snapshot[QStringLiteral("published")].toBool());
        QVERIFY(!QFileInfo::exists(f.paths.stateDirectory + QStringLiteral("/state.json")));
        QVERIFY(!QFileInfo(f.paths.displayManagerAlias).isSymLink());
    }
    void enrollmentUsesCallerAndCas() {
        Fixture f; auto store = f.store(); QVERIFY(store.load());
        QVERIFY(!store.enroll(1000, QStringLiteral("arbitrary"), store.revision()));
        QVERIFY(store.enroll(1000, QStringLiteral("automatic"), QStringLiteral("0")));
        QVERIFY(store.snapshot(1000)[QStringLiteral("callerEnrolled")].toBool());
        QVERIFY(!store.snapshot(1001)[QStringLiteral("callerEnrolled")].toBool());
        QCOMPARE(store.revision(), QStringLiteral("1"));
        QCOMPARE(store.revoke(QStringLiteral("0")).error, QStringLiteral("Conflict"));
        QVERIFY(store.enroll(1000, QStringLiteral("automatic"), store.revision()));
        QCOMPARE(store.revision(), QStringLiteral("1"));
        QVERIFY(store.enroll(1001, QStringLiteral("manual"), store.revision()));
        QVERIFY(!store.snapshot(1000)[QStringLiteral("callerEnrolled")].toBool());
        auto reopened = f.store(); QVERIFY(reopened.load());
        QVERIFY(reopened.snapshot(1001)[QStringLiteral("callerEnrolled")].toBool());
        QVERIFY(reopened.revoke(reopened.revision()));
        QCOMPARE(reopened.snapshot()[QStringLiteral("mode")], QStringLiteral("off"));
    }
    void publicationPermissionAndFrozenMode() {
        Fixture f; auto store = f.store(); QVERIFY(store.load());
        const auto bytes = encodeProfile(Profile{});
        QCOMPARE(store.publish(1000, bytes, {}, false, store.revision(), sanitize).error, QStringLiteral("Denied"));
        QVERIFY(store.enroll(1000, QStringLiteral("manual"), store.revision()));
        QCOMPARE(store.publish(1001, bytes, {}, false, store.revision(), sanitize).error, QStringLiteral("Denied"));
        QCOMPARE(store.publish(1000, bytes, {}, true, store.revision(), sanitize).error, QStringLiteral("Denied"));
        QVERIFY(store.publish(1000, bytes, {}, false, store.revision(), sanitize));
        QCOMPARE(store.snapshot()[QStringLiteral("publicationSerial")], QStringLiteral("1"));
        const auto revision = store.revision();
        QVERIFY(store.publish(1000, bytes, {}, false, store.revision(), sanitize));
        QCOMPARE(store.revision(), revision);
        QVERIFY(store.revoke(store.revision()));
        QVERIFY(store.snapshot()[QStringLiteral("published")].toBool());
        QCOMPARE(store.publish(1000, bytes, {}, false, store.revision(), sanitize).error, QStringLiteral("Denied"));
    }
    void sanitizedContentAndLastGood() {
        Fixture f; auto store = f.store(); QVERIFY(store.load());
        QVERIFY(store.enroll(1000, QStringLiteral("automatic"), store.revision()));
        Profile profile;
        const QByteArray input("untrusted image bytes");
        profile.assetDigests = {QString::fromLatin1(QCryptographicHash::hash(input, QCryptographicHash::Sha256).toHex())};
        profile.outputs[QString()].lightAsset = profile.outputs[QString()].darkAsset = 0;
        int calls = 0;
        const QByteArray clean("sanitized image bytes");
        const auto worker = [&](const auto &, auto &output) { ++calls; output = clean; return true; };
        QVERIFY(store.publish(1000, encodeProfile(profile), {input}, true, store.revision(), worker));
        QCOMPARE(calls, 1);
        const auto prior = store.snapshot();
        QVERIFY(!prior[QStringLiteral("profileJson")].toString().contains(QString::fromUtf8(input)));
        const auto digest = QCryptographicHash::hash(clean, QCryptographicHash::Sha256).toHex();
        QFile asset(f.paths.stateDirectory + QStringLiteral("/published/") + QString::fromLatin1(digest) + QStringLiteral(".png"));
        QVERIFY(asset.open(QIODevice::ReadOnly)); QCOMPARE(asset.readAll(), clean);
        QVERIFY(!(QFileInfo(f.paths.stateDirectory + QStringLiteral("/state.json")).permissions() & QFile::ReadOther));
        profile.configRevision = QStringLiteral("2");
        const auto unavailable = [](const auto &, auto &) { return false; };
        QCOMPARE(store.publish(1000, encodeProfile(profile), {input}, true, store.revision(), unavailable).error, QStringLiteral("Unavailable"));
        QCOMPARE(store.snapshot(), prior);
        QCOMPARE(store.publish(1000, encodeProfile(profile), {QByteArray("wrong digest")}, true, store.revision(), worker).error, QStringLiteral("InvalidArgument"));
        QCOMPARE(calls, 1);
        auto reopened = f.store(); QVERIFY(reopened.load()); QCOMPARE(reopened.snapshot(), prior);
    }
    void closedProfileAndStaleWork() {
        Fixture f; auto store = f.store(); QVERIFY(store.load());
        QVERIFY(store.enroll(1000, QStringLiteral("automatic"), store.revision()));
        auto profile = QJsonDocument::fromJson(encodeProfile(Profile{})).object();
        profile.insert(QStringLiteral("command"), QStringLiteral("/bin/false"));
        QCOMPARE(store.publish(1000, QJsonDocument(profile).toJson(), {}, true, store.revision(), sanitize).error, QStringLiteral("InvalidArgument"));
        QCOMPARE(store.publish(1000, encodeProfile(Profile{}), {}, true, QStringLiteral("0"), sanitize).error, QStringLiteral("Conflict"));
        QVERIFY(!store.snapshot()[QStringLiteral("published")].toBool());
    }
    void exactAliasRestoration_data() {
        QTest::addColumn<QString>("prior");
        QTest::newRow("absent") << QString();
        QTest::newRow("absolute") << QStringLiteral("/usr/lib/systemd/system/other.service");
        QTest::newRow("relative") << QStringLiteral("../../../usr/lib/systemd/system/other.service");
        QTest::newRow("masked") << QStringLiteral("/dev/null");
    }
    void exactAliasRestoration() {
        QFETCH(QString, prior);
        Fixture f; if (!prior.isEmpty()) f.link(prior);
        auto store = f.store(); QVERIFY(store.load());
        QVERIFY(store.enable(store.revision()));
        QVERIFY(store.snapshot()[QStringLiteral("enabled")].toBool());
        QVERIFY(store.snapshot()[QStringLiteral("restoreAvailable")].toBool());
        const auto revision = store.revision();
        QVERIFY(store.enable(revision)); QCOMPARE(store.revision(), revision);
        auto reopened = f.store(); QVERIFY(reopened.load());
        QVERIFY(reopened.restore(reopened.revision()));
        if (prior.isEmpty()) QVERIFY(!QFileInfo(f.paths.displayManagerAlias).isSymLink());
        else {
            QByteArray target(4096, '\0');
            const auto n = ::readlink(QFile::encodeName(f.paths.displayManagerAlias).constData(), target.data(), target.size());
            QVERIFY(n > 0); target.resize(n); QCOMPARE(target, prior.toUtf8());
        }
        QVERIFY(!reopened.snapshot()[QStringLiteral("restoreAvailable")].toBool());
    }
    void restoreRejectsAdministratorDrift() {
        Fixture f; f.link(QStringLiteral("prior.service"));
        auto store = f.store(); QVERIFY(store.load()); QVERIFY(store.enable(store.revision()));
        f.link(QStringLiteral("unrelated.service"));
        QCOMPARE(store.restore(store.revision()).error, QStringLiteral("Conflict"));
        QCOMPARE(store.snapshot()[QStringLiteral("activationState")], QStringLiteral("conflict"));
        QCOMPARE(QFileInfo(f.paths.displayManagerAlias).symLinkTarget(), QFileInfo(f.paths.displayManagerAlias).absolutePath() + QStringLiteral("/unrelated.service"));
        QFile::remove(f.paths.displayManagerAlias);
        QCOMPARE(store.restore(store.revision()).error, QStringLiteral("Conflict"));
    }
    void regularAliasAndMissingDependencyRefused() {
        Fixture f; QVERIFY(write(f.paths.displayManagerAlias, "administrator regular file"));
        auto store = f.store(); QVERIFY(store.load());
        QCOMPARE(store.enable(store.revision()).error, QStringLiteral("Conflict"));
        QFile file(f.paths.displayManagerAlias); QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), QByteArray("administrator regular file")); file.close();
        QFile::remove(f.paths.displayManagerAlias); QFile::remove(f.paths.loginUnit);
        QCOMPARE(store.enable(store.revision()).error, QStringLiteral("Unavailable"));
    }
    void nonExecutableDependencyRefused() {
        Fixture f;
        const auto program = f.directory.path() + QStringLiteral("/program");
        QVERIFY(write(program, "fixture"));
        f.paths.requiredExecutables = {program};
        auto store = f.store(); QVERIFY(store.load());
        QCOMPARE(store.enable(store.revision()).error, QStringLiteral("Unavailable"));
        QVERIFY(QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(store.enable(store.revision()));
    }
    void interruptedActivationCompletesExactIntent() {
        Fixture f; f.link(QStringLiteral("prior.service"));
        auto store = f.store(); QVERIFY(store.load()); QVERIFY(store.enable(store.revision()));
        f.editState([](auto &state) { state.insert(QStringLiteral("activation"), QStringLiteral("enabling")); });
        f.link(QStringLiteral("prior.service"));
        auto reopened = f.store(); QVERIFY(reopened.load());
        QVERIFY(reopened.snapshot()[QStringLiteral("enabled")].toBool());
        f.editState([](auto &state) { state.insert(QStringLiteral("activation"), QStringLiteral("restoring")); });
        auto restored = f.store(); QVERIFY(restored.load());
        QVERIFY(!restored.snapshot()[QStringLiteral("enabled")].toBool());
        QVERIFY(!restored.snapshot()[QStringLiteral("restoreAvailable")].toBool());
    }
    void interruptedProfilePointerRepaired() {
        Fixture f; auto store = f.store(); QVERIFY(store.load());
        QVERIFY(store.enroll(1000, QStringLiteral("manual"), store.revision()));
        QVERIFY(store.publish(1000, encodeProfile(Profile{}), {}, false, store.revision(), sanitize));
        QFile::remove(f.paths.stateDirectory + QStringLiteral("/published"));
        auto reopened = f.store(); QVERIFY(reopened.load());
        QVERIFY(QFileInfo(f.paths.stateDirectory + QStringLiteral("/published/profile.json")).isFile());
    }
    void symlinkStateAndMutableDirectoryRejected() {
        Fixture f;
        const auto external = f.directory.path() + QStringLiteral("/external");
        QVERIFY(write(external, "preserve"));
        QVERIFY(::symlink(QFile::encodeName(external).constData(), QFile::encodeName(f.paths.stateDirectory + QStringLiteral("/state.json")).constData()) == 0);
        auto store = f.store(); QCOMPARE(store.load().error, QStringLiteral("Storage"));
        QFile::remove(f.paths.stateDirectory + QStringLiteral("/state.json"));
        QFile::setPermissions(f.paths.stateDirectory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::WriteOther);
        auto bad = f.store(); QCOMPARE(bad.load().error, QStringLiteral("Storage"));
    }
};
QTEST_GUILESS_MAIN(LoginSystemTest)
#include "login_system_test.moc"
