#include "bar_agenda_reader.h"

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

class BarAgendaReaderTest : public QObject {
    Q_OBJECT

private slots:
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
    if (args.value(1) == QStringLiteral("2026-03-01")) {
        if (args.value(3) == QStringLiteral("2026-03-08"))
            QThread::sleep(15);
        if (args.value(3) == QStringLiteral("2026-03-09"))
            return 1;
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
