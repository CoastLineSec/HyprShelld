#include "system_time_locale.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QFile>
#include <QLocale>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <utility>

using namespace HyprShelld;

namespace {
const QString service = QStringLiteral("org.freedesktop.locale1");
const QString path = QStringLiteral("/org/freedesktop/locale1");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString english = QStringLiteral("en_US.UTF-8");
const QString german = QStringLiteral("de_DE.UTF-8");
const QByteArray installed = "C\nPOSIX\nC.utf8\nen_US.utf8\nde_DE.utf8\n";

class Localed final : public QDBusVirtualObject {
public:
    enum Outcome { Apply, Denied, Ignored, LostReply, InvalidReadback, UnrelatedChange };
    Outcome outcome = Apply;
    QStringList state{"LANG=en_US.UTF-8", "LANGUAGE=en_US:en", "LC_NUMERIC=C.UTF-8"};
    QStringList unexpected;
    QList<QStringList> writes;
    int reads = 0;
    bool wrongType = false;
    bool holdRead = false;
    bool notifyDuringReadback = false;
    QDBusMessage held;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.interface() == properties && message.member() == "Get"
            && message.arguments() == QVariantList{service, QStringLiteral("Locale")}) {
            ++reads;
            if (!writes.isEmpty() && std::exchange(notifyDuringReadback, false)) {
                auto signal = QDBusMessage::createSignal(path, properties, "PropertiesChanged");
                signal << service << QVariantMap{} << QStringList{"Locale"};
                bus.send(signal);
            }
            const QVariant value = wrongType ? QVariant(state.join(' ')) : QVariant(state);
            const auto reply = message.createReply(QVariant::fromValue(QDBusVariant(value)));
            if (std::exchange(holdRead, false)) {
                message.setDelayedReply(true);
                held = reply;
            } else {
                bus.send(reply);
            }
            return true;
        }
        if (message.interface() != service || message.member() != "SetLocale" || message.signature() != "asb") {
            unexpected.append(message.member());
            return false;
        }
        const auto assignments = message.arguments().first().toStringList();
        writes.append(assignments);
        if (assignments.size() != 1 || !assignments.first().startsWith("LC_TIME=")
            || !message.arguments().last().toBool() || !message.isInteractiveAuthorizationAllowed()) {
            unexpected.append("Expected one interactive LC_TIME assignment");
            return bus.send(message.createErrorReply(QDBusError::InvalidArgs, "Unexpected request"));
        }
        if (outcome == Denied)
            return bus.send(message.createErrorReply(QDBusError::AccessDenied, "PRIVATE_SENTINEL"));
        if (outcome != Ignored) {
            state.removeIf([](const QString &entry) { return entry.startsWith("LC_TIME="); });
            // localed can discard a redundant override when it matches LANG.
            if (!state.contains("LANG=" + assignments.first().sliced(QStringLiteral("LC_TIME=").size())))
                state.append(assignments.first());
        }
        if (outcome == InvalidReadback) wrongType = true;
        if (outcome == UnrelatedChange) state.replace(2, "LC_NUMERIC=de_DE.UTF-8");
        return bus.send(outcome == LostReply ? message.createErrorReply(QDBusError::NoReply, "PRIVATE_SENTINEL")
                                             : message.createReply());
    }
};

class SystemTimeLocaleTest final : public QObject {
    Q_OBJECT
    QDBusConnection server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "system-locale-fixture");
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    std::unique_ptr<Localed> localed_;
    QTemporaryDir dir_;
    std::unique_ptr<SystemTimeLocale> client_;

    void inventory(const QByteArray &entries, bool fail = false)
    {
        QFile file(dir_.filePath("locale"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray script = "#!/bin/sh\n[ \"$#\" = 1 ] && [ \"$1\" = -a ] || exit 64\n"
                                  "/usr/bin/cat <<'END'\n" + entries + "END\n"
                                  + (fail ? "echo PRIVATE_SENTINEL >&2\nexit 1\n" : "");
        QCOMPARE(file.write(script), script.size());
        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }

    void activate()
    {
        client_->setActive(true);
        QTRY_VERIFY(client_->ready() && !client_->busy());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(dir_.isValid());
        QVERIFY(server_.isConnected());
        const auto names = server_.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{"org.freedesktop.DBus"});
    }

    void init()
    {
        inventory(installed);
        localed_ = std::make_unique<Localed>();
        QVERIFY(server_.registerVirtualObject(path, localed_.get()));
        QVERIFY(server_.registerService(service));
        client_ = std::make_unique<SystemTimeLocale>(bus_, dir_.filePath("locale"));
    }

    void cleanup()
    {
        client_.reset();
        server_.unregisterObject(path);
        server_.unregisterService(service);
        QVERIFY2(localed_->unexpected.isEmpty(), qPrintable(localed_->unexpected.join(", ")));
        QVERIFY(localed_->writes.size() <= 1);
    }

    void onlyInstalledChoicesAndNoImplicitWrites()
    {
        inventory(installed + "de_DE.UTF-8\n../de_DE.utf8\nLC_TIME=en_US.utf8\nfr_FR.ISO-8859-1\n");
        localed_->state.append("LC_TIME=de_DE.utf8");
        client_->refresh();
        client_->apply(english);
        QCOMPARE(localed_->reads, 0);
        activate();
        QCOMPARE(client_->currentLocale(), "de_DE.utf8");
        QVERIFY(!client_->inherited());
        QVERIFY(client_->isCurrent(german));
        QVERIFY(!client_->isCurrent(english));
        QStringList values;
        for (const auto &row : client_->choices()) {
            const auto choice = row.toMap();
            const auto value = choice.value("value").toString();
            values.append(value);
            QVERIFY(!choice.value("label").toString().isEmpty());
            QVERIFY(!choice.value("example").toString().isEmpty());
            if (value == german) QCOMPARE(choice.value("region").toString(), QLocale("de_DE").bcp47Name());
        }
        values.sort();
        QCOMPARE(values, (QStringList{"C.UTF-8", german, english}));
        for (const auto &value : {german, QString(), QString("fr_FR.UTF-8"), QString("LANG=C.UTF-8"),
                                  QString("en_US.UTF-8\nLC_NUMERIC=C"), QString("../../en_US.UTF-8")})
            client_->apply(value);
        client_->refresh();
        QTRY_VERIFY(!client_->busy());
        QVERIFY(localed_->writes.isEmpty());
    }

    void emptyConfigurationDoesNotInventALanguage()
    {
        localed_->state.clear();
        activate();
        QVERIFY(client_->currentLocale().isEmpty());
        QVERIFY(!client_->isCurrent(english));
        QVERIFY(localed_->writes.isEmpty());
        QSignalSpy applied(client_.get(), &SystemTimeLocale::applied);
        client_->apply(german);
        QTRY_COMPARE(applied.count(), 1);
        QCOMPARE(localed_->state, QStringList{"LC_TIME=" + german});
        QVERIFY(!client_->inherited());
    }

    void explicitApplyPreservesOtherSettings_data()
    {
        QTest::addColumn<bool>("restore");
        QTest::newRow("new-override") << false;
        QTest::newRow("back-to-language-default") << true;
    }

    void explicitApplyPreservesOtherSettings()
    {
        QFETCH(bool, restore);
        const QStringList base = localed_->state;
        if (restore) localed_->state.append("LC_TIME=de_DE.UTF-8");
        activate();
        QCOMPARE(client_->inherited(), !restore);
        QCOMPARE(client_->currentLocale(), restore ? german : english);
        QSignalSpy applied(client_.get(), &SystemTimeLocale::applied);
        const auto target = restore ? english : german;
        const int reads = localed_->reads;
        client_->apply(target);
        client_->apply(target);
        QTRY_COMPARE(applied.count(), 1);
        QTRY_VERIFY(!client_->busy());
        QCOMPARE(localed_->writes, (QList<QStringList>{{"LC_TIME=" + target}}));
        QVERIFY(localed_->reads >= reads + 2);
        QCOMPARE(localed_->state, restore ? base : base + QStringList{"LC_TIME=" + german});
        QCOMPARE(client_->inherited(), restore);
        QVERIFY(client_->isCurrent(target));
        QVERIFY(client_->errorText().isEmpty());
    }

    void restoreMatchesLanguageSpellingAndRechecksLateNotification()
    {
        localed_->state[0] = "LANG=en_US.utf8";
        localed_->state.append("LC_TIME=de_DE.UTF-8");
        activate();
        localed_->notifyDuringReadback = true;
        const int reads = localed_->reads;
        QSignalSpy applied(client_.get(), &SystemTimeLocale::applied);
        client_->apply(english);
        QTRY_COMPARE(applied.count(), 1);
        QCOMPARE(localed_->writes, (QList<QStringList>{{"LC_TIME=en_US.utf8"}}));
        QVERIFY(localed_->reads >= reads + 3);
        QVERIFY(client_->inherited() && client_->isCurrent(english));
    }

    void incompleteStateBlocksWrites_data()
    {
        QTest::addColumn<QString>("problem");
        for (const auto *problem : {"wrong-type", "bad-assignment", "duplicate", "inventory-error", "empty-inventory"})
            QTest::newRow(problem) << QString::fromLatin1(problem);
    }

    void incompleteStateBlocksWrites()
    {
        QFETCH(QString, problem);
        if (problem == "wrong-type") localed_->wrongType = true;
        if (problem == "bad-assignment") localed_->state.append("LC_TIME");
        if (problem == "duplicate") localed_->state << "LC_TIME=C.UTF-8" << "LC_TIME=en_US.UTF-8";
        if (problem == "inventory-error") inventory(installed, true);
        if (problem == "empty-inventory") inventory({});
        client_->setActive(true);
        QTRY_VERIFY(!client_->busy() && !client_->errorText().isEmpty());
        QVERIFY(!client_->ready());
        QVERIFY(!client_->errorText().contains("PRIVATE_SENTINEL"));
        client_->apply(german);
        QVERIFY(!client_->busy());
        QVERIFY(localed_->writes.isEmpty());
    }

    void staleSelectionCannotWrite_data()
    {
        QTest::addColumn<QString>("change");
        for (const auto *change : {"removed", "inventory-error", "new-override", "page-closed"})
            QTest::newRow(change) << QString::fromLatin1(change);
    }

    void staleSelectionCannotWrite()
    {
        QFETCH(QString, change);
        activate();
        if (change == "removed") inventory("en_US.utf8\n");
        if (change == "inventory-error") inventory(installed, true);
        if (change == "new-override") localed_->state.append("LC_TIME=C.UTF-8");
        if (change == "page-closed") localed_->holdRead = true;
        client_->apply(german);
        if (change == "page-closed") {
            QTRY_COMPARE(localed_->held.type(), QDBusMessage::ReplyMessage);
            client_->setActive(false);
            QVERIFY(server_.send(localed_->held));
            activate();
        } else {
            QTRY_VERIFY(!client_->busy() && !client_->errorText().isEmpty());
        }
        QVERIFY(localed_->writes.isEmpty());
    }

    void failedWritesAreCheckedOnce_data()
    {
        QTest::addColumn<int>("outcome");
        QTest::newRow("denied") << int(Localed::Denied);
        QTest::newRow("ignored") << int(Localed::Ignored);
        QTest::newRow("lost-reply-after-change") << int(Localed::LostReply);
        QTest::newRow("bad-readback") << int(Localed::InvalidReadback);
        QTest::newRow("other-category-changed") << int(Localed::UnrelatedChange);
    }

    void failedWritesAreCheckedOnce()
    {
        QFETCH(int, outcome);
        activate();
        localed_->outcome = Localed::Outcome(outcome);
        QSignalSpy applied(client_.get(), &SystemTimeLocale::applied);
        const int reads = localed_->reads;
        client_->apply(german);
        QTRY_COMPARE(localed_->writes.size(), 1);
        QTRY_VERIFY(!client_->busy());
        QVERIFY(localed_->reads >= reads + 2);
        QCOMPARE(applied.count(), 0);
        QVERIFY(!client_->errorText().isEmpty());
        QVERIFY(!client_->errorText().contains("PRIVATE_SENTINEL"));
        localed_->wrongType = false;
        client_->setActive(false);
        activate();
        QCOMPARE(client_->isCurrent(german), outcome != Localed::Denied && outcome != Localed::Ignored);
        QCOMPARE(localed_->writes.size(), 1);
    }

    void followsExternalChanges()
    {
        activate();
        localed_->state.append("LC_TIME=de_DE.UTF-8");
        auto signal = QDBusMessage::createSignal(path, properties, "PropertiesChanged");
        signal << service << QVariantMap{{"Locale", localed_->state}} << QStringList{};
        QVERIFY(server_.send(signal));
        QTRY_VERIFY(!client_->busy() && client_->isCurrent(german));
        localed_->state.removeLast();
        signal.setArguments({service, QVariantMap{}, QStringList{"Locale"}});
        QVERIFY(server_.send(signal));
        QTRY_VERIFY(!client_->busy() && client_->isCurrent(english));
        QVERIFY(client_->inherited());
        QVERIFY(localed_->writes.isEmpty());
    }
};
} // namespace

QTEST_GUILESS_MAIN(SystemTimeLocaleTest)
#include "system_time_locale_test.moc"
