#include "notepadd/note_diff.h"

#include <QTest>

#include <algorithm>

using HyprShelld::NoteDiff::compare;

class NotepaddDiffTest final : public QObject {
    Q_OBJECT

private slots:
    void identical()
    {
        for (const QString &text : QStringList{"", "one\ntwo\n", "\t  "}) {
            const auto diff = compare(text, text);
            QVERIFY(diff.value("rows").toList().isEmpty());
            QCOMPARE(diff.value("added"), 0);
            QCOMPARE(diff.value("removed"), 0);
            QCOMPARE(diff.value("limited"), false);
        }
    }

    void comparison()
    {
        const auto diff = compare("Header\nold\nsame\nrepeat\nrepeat\nend",
                                  "Header\nnew\nsame\nrepeat\nend\n<em>café</em>");
        QCOMPARE(diff.value("added"), 2);
        QCOMPARE(diff.value("removed"), 2);
        QCOMPARE(diff.value("limited"), false);
        const auto rows = diff.value("rows").toList();
        QCOMPARE(rows.size(), 8);
        const auto check = [&](int i, const QString &kind, const QString &text, int before, int after) {
            const auto row = rows.at(i).toMap();
            QCOMPARE(row.value("kind"), kind);
            QCOMPARE(row.value("text"), text);
            QCOMPARE(row.value("before"), before);
            QCOMPARE(row.value("after"), after);
        };
        check(0, "equal", "Header", 1, 1);
        check(1, "removed", "old", 2, 0);
        check(2, "added", "new", 0, 2);
        check(3, "equal", "same", 3, 3);
        check(4, "equal", "repeat", 4, 4);
        check(5, "removed", "repeat", 5, 0);
        check(6, "equal", "end", 6, 5);
        check(7, "added", "<em>café</em>", 0, 6);
    }

    void whitespace()
    {
        const auto blank = compare("", "  \t");
        QCOMPARE(blank.value("removed"), 0);
        QCOMPARE(blank.value("added"), 1);
        QCOMPARE(blank.value("rows").toList().first().toMap().value("text"), "  \t");
        const auto trailing = compare("A\nB", "A\nB\n");
        QCOMPARE(trailing.value("added"), 1);
        QCOMPARE(trailing.value("removed"), 0);
        const auto last = trailing.value("rows").toList().last().toMap();
        QCOMPARE(last.value("kind"), "added");
        QCOMPARE(last.value("text"), "");
        QCOMPARE(last.value("after"), 3);
        const auto indent = compare("\tA\n\nB ", "  A\nB");
        QCOMPARE(indent.value("removed"), 3);
        QCOMPARE(indent.value("added"), 2);
    }

    void context()
    {
        const auto block = QString("stay\n").repeated(20);
        const auto diff = compare(block + "old\n" + block + "end\n" + block,
                                  block + "new\n" + block + "end!\n" + block);
        const auto rows = diff.value("rows").toList();
        QCOMPARE(diff.value("limited"), false);
        QCOMPARE(rows.size(), 15);
        QCOMPARE(rows[0].toMap().value("kind"), "gap");
        QCOMPARE(rows[0].toMap().value("text"), "18 unchanged lines");
        QCOMPARE(rows[1].toMap().value("before"), 19);
        QCOMPARE(rows[3].toMap().value("text"), "old");
        QCOMPARE(rows[7].toMap().value("text"), "16 unchanged lines");
        QCOMPARE(rows[10].toMap().value("before"), 42);
        QCOMPARE(rows[14].toMap().value("text"), "19 unchanged lines");
    }

    void longLine()
    {
        const auto prefix = QString("🌲").repeated(200000) + " ";
        const auto ending = QString("📷").repeated(1000);
        const auto diff = compare(prefix + "old" + ending, prefix + "new" + ending);
        const auto rows = diff.value("rows").toList();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(diff.value("limited"), true);
        for (int i = 0; i < 2; ++i) {
            const auto text = rows[i].toMap().value("text").toString();
            QVERIFY(text.isValidUtf16());
            QVERIFY(text.size() <= 514);
            QVERIFY(text.contains(i ? "new" : "old"));
        }
    }

    void largeChanges()
    {
        const auto diff = compare(QString("A\n").repeated(200000), QString("B\n").repeated(210000));
        QCOMPARE(diff.value("limited"), true);
        QCOMPARE(diff.value("added"), 210000);
        QCOMPARE(diff.value("removed"), 200000);
        const auto rows = diff.value("rows").toList();
        QVERIFY(rows.size() <= 321);
        QCOMPARE(rows[0].toMap().value("kind"), "removed");
        QVERIFY(std::any_of(rows.begin(), rows.end(), [](const QVariant &row) {
            return row.toMap().value("kind") == "added";
        }));
        const auto scattered = compare(QString("same\nold\n").repeated(512), QString("same\nnew\n").repeated(512));
        QCOMPARE(scattered.value("added"), 512);
        QCOMPARE(scattered.value("removed"), 512);
        QCOMPARE(scattered.value("limited"), true);
        const auto partial = scattered.value("rows").toList();
        QCOMPARE(partial.size(), 321);
        QCOMPARE(partial.last().toMap().value("kind"), "gap");
    }
};

QTEST_GUILESS_MAIN(NotepaddDiffTest)

#include "notepadd_diff_test.moc"
