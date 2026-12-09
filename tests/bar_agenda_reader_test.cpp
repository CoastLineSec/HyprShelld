#include "bar_agenda_reader.h"

#include <QCoreApplication>
#include <QThread>
#include <QtTest>

#include <cstdio>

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
    if (args.value(1) == QStringLiteral("2026-03-01")) {
        if (args.value(3) == QStringLiteral("2026-03-08"))
            QThread::sleep(15);
        if (args.value(3) == QStringLiteral("2026-03-09"))
            return 1;
        std::puts(R"({"status":"ready","occupiedDays":["2026-03-07"],"events":[{"title":"Local fixture"}]})");
        return 0;
    }
    HyprShelld::BarAgendaReaderTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "bar_agenda_reader_test.moc"
