#include "notepadd/editor_tabs.h"

#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>

using namespace HyprShelld;

class NotepaddEditorStatisticsTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid());
        for (const auto *name : {"XDG_DATA_HOME", "XDG_STATE_HOME", "HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, home.path().toUtf8()));
    }

    void followsActiveText()
    {
        EditorTabs tabs;
        auto *stats = tabs.statistics();
        QTRY_VERIFY(!stats->busy());
        QCOMPARE(stats->document()["lines"], 1);
        QCOMPARE(stats->document()["words"], 0);
        QVERIFY(!stats->selected());
        auto *first = tabs.current();
        first->setText(QStringLiteral("rain\n\nCafe\u0301 🦊\n"));
        stats->select(6, 14);
        QTRY_VERIFY(!stats->busy());
        QCOMPARE(stats->document()["words"], 2);
        QCOMPARE(stats->document()["characters"], 13);
        QCOMPARE(stats->document()["lines"], 4);
        QCOMPARE(stats->document()["paragraphs"], 2);
        QCOMPARE(stats->selection()["characters"], 6);
        QCOMPARE(stats->selection()["words"], 1);
        QVERIFY(stats->selected());
        stats->select(7, 7);
        QVERIFY(stats->selection().isEmpty());
        QVERIFY(!stats->busy());
        tabs.newTab();
        tabs.current()->setText("second");
        first->setText("a completely different note");
        QTRY_VERIFY(!stats->busy());
        QCOMPARE(stats->document()["words"], 1);
        tabs.setCurrentIndex(0);
        QTRY_VERIFY(!stats->busy());
        QCOMPARE(stats->document()["words"], 4);
        stats->select(0, first->text().size());
        QTRY_VERIFY(!stats->busy());
        QCOMPARE(stats->selection(), stats->document());
        first->setText({});
        QTRY_VERIFY(!stats->busy());
        QVERIFY(!stats->selected());
        QCOMPARE(stats->document()["paragraphs"], 0);
    }

    void ignoresStaleCounts()
    {
        EditorTabs tabs;
        auto *stats = tabs.statistics();
        const auto text = QStringLiteral("one two\n").repeated(262144);
        tabs.current()->setText(text);
        stats->select(0, text.size() / 2);
        QCoreApplication::processEvents();
        for (int i = 1; i < 100; ++i)
            stats->select(i, text.size() - i);
        stats->select(0, 3);
        QTRY_VERIFY(!stats->busy());
        QCOMPARE(stats->selection()["words"], 1);
        QCOMPARE(stats->document()["words"], 524288);
        QCOMPARE(stats->document()["lines"], 262145);
        stats->select(0, text.size() - 3);
        QCoreApplication::processEvents();
        tabs.newTab();
        tabs.current()->setText("new tab");
        stats->select(4, 7);
        QTRY_VERIFY(!stats->busy());
        QCOMPARE(stats->document()["words"], 2);
        QCOMPARE(stats->selection()["characters"], 3);
        tabs.setCurrentIndex(0);
        QCoreApplication::processEvents();
        tabs.current()->setText("shortened");
        QTRY_VERIFY(!stats->busy());
        QCOMPARE(stats->document()["characters"], 9);
        QVERIFY(!stats->selected());
    }

    void closeWithPendingUpdate()
    {
        {
            EditorTabs tabs;
            tabs.current()->setText(QString(2 * 1024 * 1024, 'x'));
            QCoreApplication::processEvents();
        }
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
    }
};

QTEST_GUILESS_MAIN(NotepaddEditorStatisticsTest)
#include "notepadd_editor_statistics_test.moc"
