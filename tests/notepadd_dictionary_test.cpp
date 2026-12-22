#include "spelling/spelling_dictionary.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using HyprShelld::SpellingDictionary;
using namespace Qt::StringLiterals;

class NotepaddDictionaryTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home_;

    void fixture(const QString &name, const QByteArray &data)
    {
        QFile file(home_.filePath("config/enchant/hunspell/" + name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home_.isValid());
        const auto home = QFile::encodeName(home_.path());
        QVERIFY(qputenv("HOME", home));
        QVERIFY(qputenv("XDG_CONFIG_HOME", home + "/config"));
        QVERIFY(qputenv("XDG_DATA_HOME", home + "/data"));
        QVERIFY(qputenv("XDG_CACHE_HOME", home + "/cache"));
        QVERIFY(qputenv("ENCHANT_CONFIG_DIR", home + "/config/enchant"));
        QVERIFY(QDir().mkpath(home_.filePath("config/enchant/hunspell")));
        for (const auto &tag : {"zz_ZZ"_L1, "xx_XX"_L1})
            fixture(tag + ".aff", "SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\n");
        fixture("zz_ZZ.dic", "4\nhello\nworld\ncan't\ncafé\n");
        fixture("xx_XX.dic", "1\nbonjour\n");
    }

    void documentOffsetsAndExclusions()
    {
        SpellingDictionary dictionary;
        QVERIFY(dictionary.select("zz_ZZ"));
        const auto text = u"🌱 hello, world! cafe\u0301, can't can’t. helllo!\n"
                          u"  > quuoted\n<alias+suffix@fake.test> user@localhost "
                          u"https://example.test/paath?name=boook#secttion www.example.test "
                          u"example.test/paath file:///home/exaample/abc [liink](https://example.test) "
                          u"ignored\u00a0Ignored\t‘hypr’s’\n"_s;
        bool truncated, failed;
        const auto issues = dictionary.checkDocument(text, {"ignored"}, false, truncated, failed);
        QVERIFY(!failed);
        QVERIFY(!truncated);
        const QStringList expected{"helllo", "quuoted", "liink", "Ignored", "hypr’s"};
        QCOMPARE(issues.size(), expected.size());
        for (int i = 0; i < issues.size(); ++i) {
            const auto start = text.indexOf(expected[i]);
            QCOMPARE(issues[i], QPoint(start, start + expected[i].size()));
        }
    }

    void cancellationAndLimits()
    {
        SpellingDictionary dictionary;
        bool truncated, failed;
        QVERIFY(dictionary.checkDocument("word", {}, false, truncated, failed).isEmpty());
        QVERIFY(failed);
        QVERIFY(dictionary.select("zz_ZZ"));
        QVERIFY(dictionary.checkDocument(QString(1, QChar(0xd800)), {}, false, truncated, failed).isEmpty());
        QVERIFY(failed);
        const auto many = u"helllo "_s.repeated(5000);
        QVERIFY(dictionary.checkDocument(many, {}, true, truncated, failed).isEmpty());
        QVERIFY(!truncated && !failed);
        QCOMPARE(dictionary.checkDocument(many, {}, false, truncated, failed).size(), 5000);
        QVERIFY(!truncated && !failed);
        QCOMPARE(dictionary.checkDocument(many + "helllo", {}, false, truncated, failed).size(), 5000);
        QVERIFY(truncated && !failed);
        constexpr int size = 2 * 1024 * 1024;
        const auto note = u"hello world\n"_s.repeated(size / 12 - 1);
        const auto full = note + QString(size - note.size() - 6, ' ') + "helllo";
        const auto last = dictionary.checkDocument(full, {}, false, truncated, failed);
        QVERIFY(!truncated && !failed);
        QCOMPARE(last, QList<QPoint>{QPoint(size - 6, size)});
        QVERIFY(dictionary.checkDocument(full + "@fake.test", {}, false, truncated, failed).isEmpty());
        QVERIFY(truncated && !failed);
    }

    void languageAndPersonalDictionary()
    {
        const auto custom = u"Hyprqwertz"_s;
        bool truncated, failed;
        {
            SpellingDictionary dictionary;
            QVERIFY(dictionary.select("zz_ZZ"));
            QVERIFY(dictionary.suggestions("helllo").contains("hello"));
            QCOMPARE(dictionary.checkDocument(custom, {}, false, truncated, failed).size(), 1);
            QVERIFY(dictionary.add(custom));
            QVERIFY(dictionary.checkDocument(custom, {}, false, truncated, failed).isEmpty());
            QVERIFY(!truncated && !failed);
        }
        SpellingDictionary reopened;
        QVERIFY(reopened.select("zz_ZZ"));
        QVERIFY(reopened.checkDocument(custom, {}, false, truncated, failed).isEmpty());
        QVERIFY(!truncated && !failed);
        QVERIFY(reopened.select("xx_XX"));
        QCOMPARE(reopened.checkDocument(custom, {}, false, truncated, failed).size(), 1);
        QVERIFY(!truncated && !failed);
    }
};

QTEST_GUILESS_MAIN(NotepaddDictionaryTest)
#include "notepadd_dictionary_test.moc"
