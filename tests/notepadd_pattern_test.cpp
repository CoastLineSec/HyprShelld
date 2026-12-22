#include "notepadd/find_pattern.h"

#include <QTest>

using namespace HyprShelld::FindPattern;

class NotepaddPatternTest final : public QObject {
    Q_OBJECT
    const std::atomic_bool running{false};

private slots:
    void literal()
    {
        Query query{"a+b a.B A+B a+ba+b", "a+b"};
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,3}, {8,11}, {12,15}, {15,18}}));
        query.caseSensitive = true;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,3}, {12,15}, {15,18}}));
        const auto all = replace(query, R"($0\n)", -1, running);
        QVERIFY2(all.error.isEmpty(), qPrintable(all.error));
        QCOMPARE(all.text, R"($0\n a.B A+B $0\n$0\n)");
        QCOMPARE(all.count, 3);
        QCOMPARE(all.next, all.text.size());
        const auto one = replace(query, {}, 1, running);
        QCOMPARE(one.text, "a+b a.B A+B a+b");
        QCOMPARE(one.next, 12);
        QCOMPARE(one.count, 1);
        query = {"aaaaa", "aa"};
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,2}, {2,4}}));
        QCOMPARE(replace(query, "aaa", -1, running).text, "aaaaaaa");
        for (auto marker : {QChar(0xfdd0), QChar(0xfdd1)})
            QVERIFY(!replace(query, marker, -1, running).error.isEmpty());
    }

    void wordEdgesAndUnicode()
    {
        Query query{"🌲Café café CAFÉ cafés café_ _café café7 café.", "café"};
        query.wholeWord = true;
        const auto last = int(query.text.lastIndexOf(query.pattern));
        QCOMPARE(search(query, running).matches, QList<QPoint>({{2,6}, {13,17}, {last,last+4}}));
        query.caseSensitive = true;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{last,last+4}}));
        query = {"𐐀cat cat𐐀 cat́ cat‿ cat!", "cat"};
        query.wholeWord = true;
        const auto end = int(query.text.size()) - 1;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{end-3,end}}));
        query.regex = true;
        query.pattern = "c[a-z]+";
        QCOMPARE(search(query, running).matches, QList<QPoint>({{end-3,end}}));
        query = {"C++ C++17", "C++"};
        query.wholeWord = true;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,3}}));
        query = {"ca a a", "a a"};
        query.wholeWord = true;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{3,6}}));
        QCOMPARE(replace(query, "X", -1, running).text, "ca X");
        query = {"x📷 📷 📷", "📷 📷"};
        query.wholeWord = true;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{4,9}}));
        query = {"car cart carpet", "(car|cart)"};
        query.wholeWord = query.regex = true;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,3}, {4,8}}));
        QCOMPARE(replace(query, "[$1]", -1, running).text, "[car] [cart] carpet");
        query.pattern = "car)|(cart";
        QVERIFY(!search(query, running).error.isEmpty());
    }

    void selection()
    {
        Query query{"aCAT cat cata CAT", "cat", 1, 12};
        QCOMPARE(search(query, running).matches, QList<QPoint>({{1,4}, {5,8}, {9,12}}));
        query.wholeWord = true;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{5,8}}));
        QCOMPARE(replace(query, "animal", -1, running).text, "aCAT animal cata CAT");
        query.wholeWord = false;
        query.regex = true;
        query.pattern = R"(\A(cat) (cat) (cat)\z)";
        QCOMPARE(search(query, running).matches, QList<QPoint>({{1,12}}));
        const auto result = replace(query, "$2,$1", -1, running);
        QCOMPARE(result.text, "acat,CATa CAT");
        QCOMPARE(result.next, 8);
        query.pattern = R"((?<=a)CAT)";
        QVERIFY(search(query, running).matches.isEmpty());
    }

    void captures()
    {
        Query query{"x=2 y=3 z", R"((\w)(?:=(\d))?)"};
        query.regex = true;
        const auto result = replace(query, R"($2:$1 $$ $0\n\t\\\$)", -1, running);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.text, "2:x $ x=2\n\t\\$ 3:y $ y=3\n\t\\$ :z $ z\n\t\\$");
        QCOMPARE(result.count, 3);
        const auto one = replace(query, "$2$1", 1, running);
        QCOMPARE(one.text, "x=2 3y z");
        QCOMPARE(one.next, 6);
        for (const auto *invalid : {"$", "$3", "$name", "\\", "\\q"}) {
            const auto bad = replace(query, invalid, -1, running);
            QVERIFY(!bad.error.isEmpty());
            QVERIFY(bad.text.isEmpty());
            QCOMPARE(bad.count, 0);
        }
    }

    void emptyMatchesAdvance()
    {
        Query query{"📷a\nb", "^"};
        query.regex = true;
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,0}, {4,4}}));
        QCOMPARE(replace(query, "> ", -1, running).text, "> 📷a\n> b");
        query.pattern = "(?=.)";
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,0}, {2,2}, {4,4}}));
        query.pattern = R"(\z)";
        QCOMPARE(replace(query, "!", -1, running).text, "📷a\nb!");
        query.text = "";
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,0}}));
        query.text = "a";
        query.pattern = "(?=a)|a";
        QCOMPARE(search(query, running).matches, QList<QPoint>({{0,0}, {0,1}}));
        QCOMPARE(replace(query, "_", -1, running).text, "__");
    }

    void invalidSearch()
    {
        Query query{"📷a", "a"};
        query.regex = true;
        for (const auto *pattern : {"", "[", "(", "\\C"}) {
            query.pattern = pattern;
            const auto bad = search(query, running);
            QVERIFY(!bad.error.isEmpty());
            QVERIFY(bad.matches.isEmpty());
            QVERIFY(!replace(query, "X", -1, running).error.isEmpty());
        }
        query.pattern = ".";
        for (const auto range : {QPoint(-1, 3), QPoint(0, 4), QPoint(2, 1), QPoint(1, 3), QPoint(0, 1)}) {
            query.start = range.x();
            query.end = range.y();
            QVERIFY(!search(query, running).error.isEmpty());
        }
        query = {"hello", "l"};
        QVERIFY(!replace(query, "x", 2, running).error.isEmpty());
        QVERIFY(!replace(query, "x", -2, running).error.isEmpty());
        QVERIFY(!replace(query, QString(QChar::Null), 0, running).error.isEmpty());
        const std::atomic_bool cancelled{true};
        QVERIFY(!search(query, cancelled).error.isEmpty());
        QVERIFY(!replace(query, "x", -1, cancelled).error.isEmpty());
    }

    void limitsAndDenseResults()
    {
        Query query{QString(200000, 'a'), "a"};
        QCOMPARE(search(query, running).matches.size(), query.text.size());
        const auto result = replace(query, "bb", -1, running);
        QCOMPARE(result.text, QString(400000, 'b'));
        QCOMPARE(result.count, 200000);
        query.regex = true;
        QCOMPARE(replace(query, "$0", -1, running).text, query.text);
        const auto large = replace(query, QString(6, u'ü'), -1, running);
        QVERIFY(!large.error.isEmpty());
        QVERIFY(large.text.isEmpty());
        QCOMPARE(large.count, 0);
        query.pattern = "(?=(a+))";
        QVERIFY(!replace(query, "$1", -1, running).error.isEmpty());
        query.pattern = "a|(?:b+)+$";
        query.text = "a" + QString(100, 'b') + "!";
        const auto expensive = search(query, running);
        QVERIFY(!expensive.error.isEmpty());
        QVERIFY(expensive.matches.isEmpty());
        QVERIFY(replace(query, "Z", -1, running).text.isEmpty());
    }
};

QTEST_GUILESS_MAIN(NotepaddPatternTest)
#include "notepadd_pattern_test.moc"
