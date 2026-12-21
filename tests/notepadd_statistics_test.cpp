#include "notepadd/text_statistics.h"

#include <QTest>
#include <QTextCursor>
#include <QTextDocument>

using namespace HyprShelld;

class NotepaddStatisticsTest final : public QObject {
    Q_OBJECT

private slots:
    void linesAndParagraphs()
    {
        QCOMPARE(TextStatistics::count({}), TextStatistics{});
        QCOMPARE(TextStatistics::count(u"\n\n"), (TextStatistics{0, 2, 3, 0}));
        QCOMPARE(TextStatistics::count(u" \t\u00a0\n"), (TextStatistics{0, 4, 2, 0}));
        QCOMPARE(TextStatistics::count(u"one\ntwo\n"), (TextStatistics{2, 8, 3, 1}));
        QCOMPARE(TextStatistics::count(u"\none\n \t\ntwo\n\n\n!"), (TextStatistics{2, 15, 7, 3}));
        QCOMPARE(TextStatistics::count(u"A\n\u2003\nB"), (TextStatistics{2, 5, 3, 2}));
    }

    void words()
    {
        QCOMPARE(TextStatistics::count(u"Don't count what’s missing.").words, 4);
        QCOMPARE(TextStatistics::count(u"1,000.50 + ٠١٢ = 0").words, 3);
        QCOMPARE(TextStatistics::count(u"… (___) + #%! 💬").words, 0);
        QCOMPARE(TextStatistics::count(u"naïve\u00a0résumé привет العالم").words, 4);
        QCOMPARE(TextStatistics::count(u"日本語 カタカナ 안녕").words, 5);
        QCOMPARE(TextStatistics::count(u"𐐀𐐁").words, 1);
    }

    void graphemes()
    {
        QCOMPARE(TextStatistics::count(u"Cafe\u0301").characters, 4);
        QCOMPARE(TextStatistics::count(u"😀👩🏻‍💻 🇺🇸").characters, 4);
        QCOMPARE(TextStatistics::count(u"☁️ \t\n🌊"), (TextStatistics{0, 5, 2, 1}));
    }

    void cursorBoundaries()
    {
        const QString text = QStringLiteral("Cafe\u0301\n😀👩🏻‍💻🇺🇸🇨🇦 क्ष");
        QTextDocument doc(text);
        QTextCursor cursor(&doc);
        int steps = 0;
        while (cursor.movePosition(QTextCursor::NextCharacter))
            ++steps;
        QCOMPARE(TextStatistics::count(text).characters, steps);
    }

    void selectedText()
    {
        const QStringView text = u"outside\n\nred 🦉\nblue\n\noutside";
        const auto section = text.sliced(text.indexOf(u"red"), 11);
        QCOMPARE(TextStatistics::count(section), (TextStatistics{2, 10, 2, 1}));
        QCOMPARE(TextStatistics::count(text.sliced(3, 4)), (TextStatistics{1, 4, 1, 1}));
    }

    void largeDocuments()
    {
        constexpr int size = 2 * 1024 * 1024;
        const auto text = QStringLiteral("a\nb\n\nc \n").repeated(size / 8);
        QCOMPARE(TextStatistics::count(text), (TextStatistics{3 * size / 8, size, size / 2 + 1, size / 8 + 1}));
        QCOMPARE(TextStatistics::count(QString(size, 'a')), (TextStatistics{1, size, 1, 1}));
    }
};

QTEST_MAIN(NotepaddStatisticsTest)
#include "notepadd_statistics_test.moc"
