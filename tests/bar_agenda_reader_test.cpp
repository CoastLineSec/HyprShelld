#include "bar_agenda_reader.h"
#include "shared_calendar_fixture.h"

#include <QDBusConnectionInterface>

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include <cstdio>
#include <memory>

namespace HyprShelld {
using namespace SharedCalendarFixture;

class AgendaAccountsFixture : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Accounts1")
public:
    QJsonObject current;
    int calls = 0;
    QString json() const { return QString::fromUtf8(QJsonDocument(current).toJson(QJsonDocument::Compact)); }
    void publish() { emit SnapshotChanged(json()); }
    void publishSources(const QJsonArray &sources)
    {
        current.insert("calendarSources", sources);
        publish();
    }

public slots:
    QString GetSnapshot() { ++calls; return json(); }

signals:
    void SnapshotChanged(const QString &json);
};

class BarAgendaReaderTest : public QObject {
    Q_OBJECT

    QDBusConnection server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "agenda-accounts-fixture");
    AgendaAccountsFixture accounts_;
    const QString serviceName_ = "org.hyprshelld.Accounts1";
    const QString sourceId_ = sharedSource().value("sourceUid").toString();

private slots:
    void initTestCase()
    {
        QVERIFY(server_.isConnected());
        const auto services = server_.interface()->activatableServiceNames();
        QVERIFY(services.isValid());
        QCOMPARE(services.value(), QStringList{"org.freedesktop.DBus"});
        QVERIFY(server_.registerObject("/org/hyprshelld/Accounts1", &accounts_,
                                        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(server_.registerService(serviceName_));
    }

    void init()
    {
        accounts_.calls = 0;
        accounts_.current = sharedSnapshot();
    }

    void pickerIsScopedAndNeverExposesTransport()
    {
        SharedCalendarChoices picker;
        QVERIFY(!picker.available());
        QVERIFY(picker.choices().isEmpty());
        QCOMPARE(accounts_.calls, 0);
        picker.setActive(true);
        QTRY_VERIFY(picker.available());
        QCOMPARE(picker.choices().size(), 1);
        const auto row = picker.choices().first().toMap();
        QCOMPARE(row.keys(), QStringList({"accountName", "cached", "color", "name", "sourceId"}));
        QCOMPARE(row.value("sourceId").toString(), sourceId_);
        QCOMPARE(row.value("name").toString(), "Personal");
        QVERIFY(!row.value("cached").toBool());
        QVERIFY(picker.metaObject()->indexOfProperty("sources") < 0);
        picker.setActive(false);
        QVERIFY(picker.choices().isEmpty());
        accounts_.current.insert("calendarSources", QJsonArray{});
        picker.setActive(true);
        QVERIFY(picker.choices().isEmpty());
        QTRY_VERIFY(picker.available());
        QVERIFY(picker.choices().isEmpty());
    }

    void localAndSharedCalendarsRemainIndependent()
    {
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath();
        reader.setNativeDefault(true);
        const QString day = "2026-03-07";
        const QStringList month{"2026-03-01", "2026-03-31"};
        reader.setQuery(month + QStringList{day});
        QTRY_VERIFY(reader.writable());
        QCOMPARE(accounts_.calls, 0);
        reader.setSharedCalendars({sourceId_, sourceId_});
        QTRY_COMPARE(reader.events().size(), 2);
        QCOMPARE(reader.status(), "ready");
        QCOMPARE(reader.events().first().toMap().value("sourceName").toString(), "Personal");
        QCOMPARE(reader.events().last().toMap().value("deleteToken").toString(), "fixture-token");
        auto shared = reader.events().first().toMap();
        QVERIFY(!shared.contains("deleteToken"));
        QVERIFY(!shared.contains("uri"));
        QVERIFY(!shared.contains("recurring"));
        shared.insert("deleteToken", "fixture-token");
        reader.deleteEvent(day, shared, "occurrence");
        QVERIFY(!reader.mutationBusy());

        reader.setQuery(month);
        QTRY_COMPARE(reader.status(), "ready");
        QCOMPARE(reader.occupiedDays(), QStringList({"2026-03-03", "2026-03-07"}));
        QVERIFY(reader.events().isEmpty());
        reader.setLocalVisible(false);
        QCOMPARE(reader.occupiedDays(), QStringList{"2026-03-03"});
        reader.setQuery(month + QStringList{day});
        QTRY_COMPARE(reader.status(), "ready");
        QCOMPARE(reader.events().size(), 1);
        QVERIFY(!reader.writable());
        QVERIFY(!reader.cached());
        auto source = sharedSource();
        source.insert("status", "offline");
        accounts_.publishSources({source});
        QTRY_VERIFY(reader.cached());
        QVERIFY(reader.events().first().toMap().value("cached").toBool());

        reader.setSharedCalendars({});
        QCOMPARE(reader.status(), "no-calendars");
        QVERIFY(!reader.cached());
        QVERIFY(reader.events().isEmpty());
        QVERIFY(!reader.choices_.active());
        reader.setSharedCalendars({sourceId_});
        reader.setQuery({});
        QVERIFY(!reader.choices_.active());
        QTest::qWait(100);
        QCOMPARE(reader.status(), "idle");
        QVERIFY(reader.events().isEmpty());
    }

    void localFailureDoesNotSuppressSharedEventsOrFirstUseEdits()
    {
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath();
        reader.setNativeDefault(true);
        reader.setSharedCalendars({sourceId_});
        reader.setQuery({"2026-03-01", "2026-03-31", "2026-03-09"});
        QTRY_VERIFY(reader.process_ == nullptr && !reader.debounce_.isActive());
        QTRY_COMPARE(reader.events().size(), 1);
        QCOMPARE(reader.status(), "partial");
        QCOMPARE(reader.events().first().toMap().value("sourceId").toString(), sourceId_);
        QVERIFY(!reader.writable());

        reader.setQuery({"2026-03-01", "2026-03-31", "2026-03-10"});
        QTRY_COMPARE(reader.status(), "ready");
        QVERIFY(reader.writable());
        QCOMPARE(reader.events().size(), 1);
        reader.setSharedCalendars({});
        QCOMPARE(reader.status(), "no-source");
        QVERIFY(reader.events().isEmpty());
        QVERIFY(reader.writable());
    }

    void changesToSharingDropRowsWhileOpen()
    {
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath();
        reader.setSharedCalendars({sourceId_});
        QCOMPARE(accounts_.calls, 0);
        reader.setNativeDefault(true);
        reader.setQuery({"2026-03-01", "2026-03-31", "2026-03-07"});
        QTRY_COMPARE(reader.events().size(), 2);
        const auto reset = [&] {
            accounts_.current = sharedSnapshot();
            accounts_.publish();
        };
        for (const auto &action : {"disable", "remove", "retain", "pause", "lock", "reconnect", "change"}) {
            auto account = accounts_.current.value("accounts").toArray().first().toObject();
            auto source = sharedSource();
            const QString mode(action);
            if (mode == "disable")
                account.insert("calendarSharing", QJsonObject{{"enabled", false}, {"status", "off"}, {"errorCode", ""}});
            else if (mode == "remove")
                account.insert("removalPending", true);
            else if (mode == "retain")
                source.insert("retained", true);
            else if (mode == "pause") {
                source.insert("status", "paused");
                source.insert("syncState", "paused:98b4dc5a-fd48-493e-b756-31a6d92cbd87");
            } else if (mode == "lock")
                source.insert("status", "vault-locked");
            else if (mode == "reconnect")
                source.insert("status", "reconnect-required");
            else
                source.insert("status", "binding-changed");
            accounts_.current.insert("accounts", QJsonArray{account});
            accounts_.publishSources({source});
            QTRY_COMPARE(reader.events().size(), 1);
            QCOMPARE(reader.status(), "partial");
            QVERIFY(reader.writable());
            QVERIFY(!reader.events().first().toMap().contains("sourceId"));
            QVERIFY(reader.sharedProcesses_.isEmpty());
            reset();
            QTRY_COMPARE(reader.events().size(), 2);
        }
        QVERIFY(server_.unregisterService(serviceName_));
        QTRY_COMPARE(reader.events().size(), 1);
        QCOMPARE(reader.status(), "partial");
        QVERIFY(reader.writable());
        QVERIFY(server_.registerService(serviceName_));
        QTRY_COMPARE(reader.events().size(), 2);
    }

    void boundedSharedQueueAndRevocationDuringRead()
    {
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath();
        QStringList ids;
        QJsonArray sources;
        for (int i = 0; i != 6; ++i) {
            auto source = sharedSource();
            const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            source.insert("sourceUid", id);
            source.insert("displayName", "Slow");
            ids.append(id);
            sources.append(source);
        }
        accounts_.current.insert("calendarSources", sources);
        reader.setSharedCalendars(ids);
        reader.setQuery({"2026-03-01", "2026-03-31", "2026-03-07"});
        QTRY_COMPARE(reader.sharedProcesses_.size(), 2);
        QTRY_COMPARE(reader.events().size(), 1);
        QCOMPARE(reader.status(), "partial");
        accounts_.publishSources({});
        QTRY_VERIFY(reader.sharedProcesses_.isEmpty());
        QCOMPARE(reader.events().size(), 1);
        reader.sharedDeadline_.setInterval(150);
        accounts_.publishSources(sources);
        QTRY_COMPARE(reader.sharedProcesses_.size(), 2);
        QTRY_VERIFY(reader.sharedProcesses_.isEmpty());
        QCOMPARE(reader.status(), "partial");
        QCOMPARE(reader.events().size(), 1);
        reader.setLocalVisible(false);
        QCOMPARE(reader.status(), "unavailable");
        QVERIFY(reader.events().isEmpty());
    }

    void foreignHelperIdentityAndAggregateLimit()
    {
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath();
        auto source = sharedSource();
        source.insert("displayName", "Wrong source");
        accounts_.current.insert("calendarSources", QJsonArray{source});
        reader.setLocalVisible(false);
        reader.setSharedCalendars({sourceId_});
        reader.setQuery({"2026-03-01", "2026-03-31", "2026-03-07"});
        QTRY_COMPARE(reader.status(), "unavailable");
        QVERIFY(reader.events().isEmpty());
        source.insert("displayName", "Busy");
        accounts_.publishSources({source});
        QTRY_COMPARE(reader.events().size(), 128);
        QCOMPARE(reader.status(), "ready");
        reader.setLocalVisible(true);
        QTRY_COMPARE(reader.status(), "partial");
        QTRY_VERIFY(reader.process_ == nullptr && !reader.debounce_.isActive());
        QCOMPARE(reader.status(), "partial");
        QCOMPARE(reader.events().size(), 128);
    }

    void switchingViewsAndClosingReleasesEvents()
    {
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath();
        const QStringList month{"2026-03-01", "2026-03-31"};
        reader.setQuery(month);
        QTRY_COMPARE(reader.status(), "ready");
        QCOMPARE(reader.occupiedDays(), QStringList{"2026-03-07"});
        QVERIFY(reader.events().isEmpty());

        reader.setQuery(month + QStringList{"2026-03-07"});
        QTRY_COMPARE(reader.status(), "ready");
        QCOMPARE(reader.events().value(0).toMap().value("title").toString(), "Local fixture");
        reader.setQuery(month + QStringList{"2026-03-08"});
        QVERIFY(reader.events().isEmpty());
        QTRY_VERIFY(reader.process_ != nullptr);
        reader.setQuery(month + QStringList{"2026-03-09"});
        QTRY_COMPARE(reader.status(), "unavailable");
        QVERIFY(reader.occupiedDays().isEmpty());

        reader.setQuery(month + QStringList{"2026-03-08"});
        QTRY_VERIFY(reader.process_ != nullptr);
        reader.setQuery({});
        QCOMPARE(reader.status(), "idle");
        QTest::qWait(100);
        QCOMPARE(reader.status(), "idle");
        QVERIFY(reader.events().isEmpty());
    }

    void nativeDayOffersWritesAndUsesStableRetryIdentity()
    {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath();
        reader.editProgram_ = fixture.filePath("agenda-edit");
        QVERIFY(QFile::link(reader.program_, reader.editProgram_));
        const QString day = QStringLiteral("2026-03-07");
        const QStringList query{"2026-03-01", "2026-03-31", day};
        reader.setQuery(query);
        QTRY_COMPARE(reader.status(), "ready");
        QVERIFY(!reader.writable());
        reader.addEvent(day, "Unsubmitted", true, {}, {});
        QVERIFY(!reader.mutationBusy());
        reader.setNativeDefault(true);
        QTRY_VERIFY(reader.writable());
        QCOMPARE(reader.events().at(0).toMap().value("deleteToken").toString(), "fixture-token");

        QSignalSpy saved(&reader, &BarAgendaReader::mutationSucceeded);
        const auto add = [&] { reader.addEvent(day, "Typed draft", true, {}, {}); };
        add();
        add();
        QVERIFY(reader.mutationBusy());
        QTRY_VERIFY(!reader.mutationBusy());
        QVERIFY(!reader.mutationError().isEmpty());
        QVERIFY(saved.isEmpty());
        add();
        QTRY_COMPARE(saved.size(), 1);
        QVERIFY(reader.mutationError().isEmpty());
        QFile requests(fixture.filePath("requests"));
        QVERIFY(requests.open(QIODevice::ReadOnly));
        const auto first = QJsonDocument::fromJson(requests.readLine()).object();
        const auto retry = QJsonDocument::fromJson(requests.readLine()).object();
        QVERIFY(!first.value("requestId").toString().isEmpty());
        QCOMPARE(first, retry);
        QCOMPARE(first.value("day").toString(), day);
        QCOMPARE(first.value("title").toString(), "Typed draft");
        QVERIFY(requests.atEnd());
        reader.deleteEvent(day, reader.events().at(0).toMap(), "occurrence");
        QTRY_COMPARE(saved.size(), 2);
        const auto deletion = QJsonDocument::fromJson(requests.readLine()).object();
        QCOMPARE(deletion.value("scope").toString(), "occurrence");
        QCOMPARE(deletion.value("token").toString(), "fixture-token");
        QVERIFY(!deletion.contains("title"));

        reader.setQuery({});
        QVERIFY(!reader.writable());
        reader.addEvent(day, "Closed", true, {}, {});
        QVERIFY(!reader.mutationBusy());
    }

    void rejectedWriteRefreshesAndRouteChangeDropsOldCompletion()
    {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath();
        reader.editProgram_ = fixture.filePath("agenda-edit");
        QVERIFY(QFile::link(reader.program_, reader.editProgram_));
        const QString day = QStringLiteral("2026-03-07");
        reader.setNativeDefault(true);
        reader.setQuery({"2026-03-01", "2026-03-31", day});
        QTRY_VERIFY(reader.writable());
        QSignalSpy saved(&reader, &BarAgendaReader::mutationSucceeded);
        QSignalSpy refetched(&reader, &BarAgendaReader::resultChanged);
        reader.addEvent(day, "Rejected", true, {}, {});
        QTRY_VERIFY(!reader.mutationError().isEmpty());
        QTRY_VERIFY(!refetched.isEmpty());
        QCOMPARE(reader.mutationError(), "Calendar changed.");
        QVERIFY(saved.isEmpty());
        reader.addEvent(day, "Submitted", true, {}, {});
        reader.setNativeDefault(false);
        QTRY_VERIFY(!reader.mutationBusy());
        QTRY_COMPARE(reader.status(), "ready");
        QVERIFY(!reader.writable());
        QVERIFY(reader.mutationError().isEmpty());
        QVERIFY(saved.isEmpty());
        QVERIFY(!reader.events().first().toMap().contains("deleteToken"));
    }

    void finishingAfterClosingOriginRefreshesOtherReaders()
    {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        auto origin = std::make_unique<BarAgendaReader>();
        origin->program_ = QCoreApplication::applicationFilePath();
        origin->editProgram_ = fixture.filePath("agenda-edit");
        QVERIFY(QFile::link(origin->program_, origin->editProgram_));
        QFile previous(fixture.filePath("requests"));
        QVERIFY(previous.open(QIODevice::WriteOnly));
        previous.close();
        const QString day = QStringLiteral("2026-03-07");
        const QStringList query{"2026-03-01", "2026-03-31", day};
        origin->setNativeDefault(true);
        origin->setQuery(query);
        BarAgendaReader other;
        other.program_ = QCoreApplication::applicationFilePath();
        other.setQuery(query);
        QTRY_VERIFY(origin->writable());
        QTRY_COMPARE(other.status(), "ready");
        QSignalSpy otherResult(&other, &BarAgendaReader::resultChanged);
        origin->addEvent(day, "Submitted", false, "09:00", "10:00");
        origin.reset();
        QTRY_VERIFY(!otherResult.isEmpty());
        QVERIFY(previous.size() > 0);
        QVERIFY(!other.writable());
    }

    void unavailableHelperAndTimeoutRecoverOnNewRequest()
    {
        BarAgendaReader reader;
        reader.program_ = QCoreApplication::applicationFilePath() + QStringLiteral(".absent");
        const QStringList month{"2026-03-01", "2026-03-31"};
        reader.setQuery(month);
        QTRY_COMPARE(reader.status(), "unavailable");
        reader.program_ = QCoreApplication::applicationFilePath();
        reader.deadline_.setInterval(100);
        reader.setQuery(month + QStringList{"2026-03-08"});
        QTRY_COMPARE(reader.status(), "unavailable");
        reader.setQuery(month);
        QTRY_COMPARE(reader.status(), "ready");
    }
};

} // namespace HyprShelld

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (QFileInfo(args.at(0)).fileName() == QStringLiteral("agenda-edit")) {
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly))
            return 2;
        const auto bytes = input.readAll();
        QFile log(QFileInfo(args.at(0)).dir().filePath("requests"));
        const bool uncertain = !log.exists();
        if (!log.open(QIODevice::WriteOnly | QIODevice::Append) || log.write(bytes + '\n') < 0)
            return 2;
        if (QJsonDocument::fromJson(bytes).object().value("title").toString() == "Rejected") {
            std::puts(R"({"ok":false,"error":"Calendar changed."})");
            return 0;
        }
        if (uncertain)
            return 1;
        std::puts(R"({"ok":true,"error":""})");
        return 0;
    }
    if (args.last() == "--shared") {
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly) || (args.size() != 4 && args.size() != 5))
            return 2;
        const auto body = input.readAll();
        const auto source = QJsonDocument::fromJson(body).object();
        if (source.size() != 11 || source.value("loginName") != "person@example.test"
            || body.contains("PRIVATE_SENTINEL") || source.value("retained").toBool())
            return 2;
        const auto name = source.value("name").toString();
        if (name == "Slow")
            QThread::sleep(15);
        const bool cached = source.value("status") == "offline";
        QJsonObject event{{"sourceId", name == "Wrong source" ? QJsonValue("foreign") : source.value("sourceId")},
                          {"sourceName", name}, {"cached", cached}, {"color", "#6e8fd8"},
                          {"allDay", true}, {"start", "2026-03-07"}, {"end", "2026-03-08"}, {"title", "Shared event"},
                          {"deleteToken", "untrusted-token"}, {"recurring", true}, {"uri", source.value("uri")}};
        QJsonArray events;
        for (int i = 0; i != (name == "Busy" ? 128 : 1); ++i)
            events.append(event);
        QJsonObject reply{{"status", "ready"}, {"cached", cached}, {"writable", true},
                          {"occupiedDays", QJsonArray{"2026-03-03"}}, {"events", events}};
        std::puts(QJsonDocument(reply).toJson(QJsonDocument::Compact).constData());
        return 0;
    }
    if (args.value(1) == QStringLiteral("2026-03-01")) {
        if (args.value(3) == QStringLiteral("2026-03-08"))
            QThread::sleep(15);
        if (args.value(3) == QStringLiteral("2026-03-09"))
            return 1;
        if (args.value(3) == "2026-03-10" && args.value(4) == "--editable") {
            std::puts(R"({"status":"no-source","writable":true,"occupiedDays":[],"events":[]})");
            return 0;
        }
        if (args.value(4) == QStringLiteral("--editable")) {
            std::puts(R"({"status":"ready","writable":true,"occupiedDays":[],"events":[{"title":"Local fixture","deleteToken":"fixture-token","recurring":true}]})");
            return 0;
        }
        std::puts(R"({"status":"ready","occupiedDays":["2026-03-07"],"events":[{"title":"Local fixture"}]})");
        return 0;
    }
    HyprShelld::BarAgendaReaderTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "bar_agenda_reader_test.moc"
