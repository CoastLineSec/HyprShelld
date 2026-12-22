#include "spelling/spelling_dictionary.h"
#include "email_spelling.h"

#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using HyprShelld::SpellingDictionary;
using namespace Qt::StringLiterals;

class EmailSpellingDictionaryTest final : public QObject {
    Q_OBJECT

private:
    QTemporaryDir home_;

    void writeFixture(const QString &name, const QByteArray &data)
    {
        QFile file(home_.filePath(u"config/enchant/hunspell/"_s + name));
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

        // Use private language tags so no installed language pack is required.
        for (const auto &tag : {u"zz_ZZ"_s, u"xx_XX"_s, u"yy_YY"_s})
            writeFixture(tag + ".aff", "SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\n");
        writeFixture("zz_ZZ.dic", "6\nhello\nworld\ncan't\nfriend\nsuccess\ncafé\n");
        writeFixture("yy_YY.dic", "1\nhallo\n");
        writeFixture("xx_XX.dic", "1\nbonjour\n");
    }

    void languageSelection()
    {
        SpellingDictionary dictionary;
        const auto tags = dictionary.languages();
        QVERIFY2(tags.contains("zz_ZZ") && tags.contains("xx_XX"), "Install the Hunspell provider for Enchant");
        auto unique = tags;
        unique.sort();
        unique.removeDuplicates();
        QCOMPARE(tags, unique);

        bool truncated, failed;
        QVERIFY(dictionary.check("wrong", truncated, failed).isEmpty());
        QVERIFY(failed);
        QVERIFY(!truncated);
        QVERIFY(dictionary.select("zz_ZZ"));
        QVERIFY(dictionary.check("hello", truncated, failed).isEmpty());
        QVERIFY(!failed);
        QVERIFY(dictionary.select("xx_XX"));
        const auto result = dictionary.check("hello bonjour", truncated, failed);
        QVERIFY(!failed);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result.first().toMap()["word"].toString(), "hello");

        QVERIFY(!dictionary.select("zz_ZZ,xx_XX"));
        QVERIFY(!dictionary.select("../zz_ZZ"));
        QVERIFY(dictionary.check("hello", truncated, failed).isEmpty());
        QVERIFY(failed);
        QVERIFY(dictionary.suggestions("helllo").isEmpty());
        QVERIFY(!dictionary.add("unknown"));
        QVERIFY(dictionary.select("zz_ZZ"));
        QVERIFY(dictionary.select({}));
        QVERIFY(dictionary.check("world", truncated, failed).isEmpty());
        QVERIFY(failed);
    }

    void offsetsAndExclusions()
    {
        SpellingDictionary dictionary;
        QVERIFY(dictionary.select("zz_ZZ"));
        const auto text = u"✉️🌻 hello, can’t can't cafe\u0301! (helllo) succes.\r\n"
                          u"> quuoted\n  > another quuote\n"
                          u"test@fake.test <abc+z@mail.test> https://xyz.site/zz?foo www.foo.test "
                          u"AB123-CD xyz_id 82.2% example.test/path \n"
                          u"‘hypr’s’\tmañanaa\u0301\n"_s;
        const QStringList expected{u"helllo"_s, u"succes"_s, u"hypr’s"_s, u"mañanaa\u0301"_s};
        bool truncated, failed;
        const auto result = dictionary.check(text, truncated, failed);
        QVERIFY(!failed);
        QVERIFY(!truncated);
        QCOMPARE(result.size(), expected.size());
        for (int i = 0; i < expected.size(); ++i) {
            const auto item = result[i].toMap();
            QCOMPARE(item["start"].toInt(), text.indexOf(expected[i]));
            QCOMPARE(item["length"].toInt(), expected[i].size());
            QCOMPARE(item["word"].toString(), expected[i]);
        }
    }

    void boundedInput()
    {
        SpellingDictionary dictionary;
        QVERIFY(dictionary.select("zz_ZZ"));
        bool truncated, failed;
        QCOMPARE(dictionary.check(u"helllo "_s.repeated(128), truncated, failed).size(), 128);
        QVERIFY(!truncated);
        QVERIFY(!failed);
        QCOMPARE(dictionary.check(u"helllo "_s.repeated(129), truncated, failed).size(), 128);
        QVERIFY(truncated);
        QVERIFY(!failed);

        // A field boundary in the middle of a word must not flag its prefix.
        const auto huge = QString(65534, u' ') + "hello " + QString(1024 * 1024, u'a');
        QVERIFY(dictionary.check(huge, truncated, failed).isEmpty());
        QVERIFY(truncated);
        QVERIFY(!failed);
        QVERIFY(dictionary.check(QString(65, u'a'), truncated, failed).isEmpty());
        QVERIFY(!truncated);
        QVERIFY(!failed);
        QVERIFY(dictionary.check(QString(1, QChar(0xd800)), truncated, failed).isEmpty());
        QVERIFY(failed);
    }

    void suggestionsAndPersonalDictionary()
    {
        const auto custom = u"Hyprqwertz"_s;
        bool truncated, failed;
        {
            SpellingDictionary dictionary;
            QVERIFY(dictionary.select("zz_ZZ"));
            const auto choices = dictionary.suggestions("helllo");
            QVERIFY(choices.contains("hello"));
            QVERIFY(choices.size() <= 5);
            auto unique = choices;
            QCOMPARE(unique.removeDuplicates(), 0);
            for (const auto &value : {u""_s, u"a b"_s, u"abc\nnext"_s, u"a\0b"_s,
                                      u"a@example.test"_s, u"abc123"_s, QString(65, u'a')}) {
                QVERIFY(!dictionary.add(value));
                QVERIFY(dictionary.suggestions(value).isEmpty());
            }
            QCOMPARE(dictionary.check(custom, truncated, failed).size(), 1);
            QVERIFY(dictionary.add(custom));
            QVERIFY(dictionary.check(custom, truncated, failed).isEmpty());
            QVERIFY(!failed);
        }
        SpellingDictionary reopened;
        QVERIFY(reopened.select("zz_ZZ"));
        QVERIFY(reopened.check(custom, truncated, failed).isEmpty());
        QVERIFY(!failed);
        QVERIFY(reopened.select("xx_XX"));
        QCOMPARE(reopened.check(custom, truncated, failed).size(), 1);
    }

    void editorSession()
    {
        using HyprShelld::EmailSpelling;
        {
            EmailSpelling spelling;
            QTRY_VERIFY(spelling.ready());
            QVERIFY(spelling.languages().contains("zz_ZZ"));
            spelling.choose("zz_ZZ");
            QTRY_VERIFY(spelling.ready());
            QCOMPARE(spelling.language(), "zz_ZZ");
            QVERIFY(spelling.error().isEmpty());

            QSignalSpy checked(&spelling, &EmailSpelling::checked);
            const auto request = spelling.check("helllo", "hello world");
            QVERIFY(request > 0);
            QTRY_COMPARE(checked.size(), 1);
            const auto reply = checked.takeFirst();
            QCOMPARE(reply.at(0).toInt(), request);
            QCOMPARE(reply.at(1).toList().first().toMap()["word"].toString(), "helllo");
            QVERIFY(reply.at(2).toList().isEmpty());
            QVERIFY(!reply.at(3).toBool());
            QVERIFY(!reply.at(4).toBool());

            QSignalSpy suggested(&spelling, &EmailSpelling::suggested);
            const auto suggestion = spelling.suggest("helllo");
            QTRY_COMPARE(suggested.size(), 1);
            QCOMPARE(suggested.first().at(0).toInt(), suggestion);
            QVERIFY(suggested.first().at(1).toStringList().contains("hello"));

            QSignalSpy added(&spelling, &EmailSpelling::added);
            const auto add = spelling.add("Hyprfixture");
            QTRY_COMPARE(added.size(), 1);
            QCOMPARE(added.first().at(0).toInt(), add);
            QVERIFY(added.first().at(1).toBool());
        }
        {
            EmailSpelling reopened;
            QTRY_VERIFY(reopened.ready());
            QCOMPARE(reopened.language(), "zz_ZZ");
            QSignalSpy checked(&reopened, &EmailSpelling::checked);
            reopened.check("Hyprfixture", "hello");
            QTRY_COMPARE(checked.size(), 1);
            QVERIFY(checked.first().at(1).toList().isEmpty());
            reopened.choose("../bad");
            QCOMPARE(reopened.language(), "zz_ZZ");
            reopened.choose({});
            QTRY_VERIFY(reopened.ready());
            QVERIFY(reopened.language().isEmpty());
            QCOMPARE(reopened.check("helllo", {}), 0);
            QCOMPARE(reopened.suggest("helllo"), 0);
            QCOMPARE(reopened.add("helllo"), 0);
        }
        EmailSpelling disabled;
        QTRY_VERIFY(disabled.ready());
        QVERIFY(disabled.language().isEmpty());
    }

    void correctionThroughEditor()
    {
        HyprShelld::EmailSpelling spelling;
        QTRY_VERIFY(spelling.ready());
        spelling.choose("zz_ZZ");
        QTRY_COMPARE(spelling.language(), "zz_ZZ");

        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(HYPRSHELLD_SPELLING_IMPORTS));
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls
            import "."
            Item {
                required property var spelling
                TextField { id: titleField }
                TextArea { id: messageField; objectName: "body"; text: "🌐 helllo world"; y: 60; width: 400 }
                EmailSpelling {
                    engine: parent.spelling
                    subject: titleField
                    body: messageField
                    locked: false
                }
            })", QUrl::fromLocalFile(QStringLiteral(HYPRSHELLD_SPELLING_VIEW)).resolved(QUrl("SpellingTest.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QQuickWindow window;
        window.resize(480, 420);
        std::unique_ptr<QObject> view(component.createWithInitialProperties({
            {u"spelling"_s, QVariant::fromValue(&spelling)}}));
        QVERIFY2(view, qPrintable(component.errorString()));
        auto *item = qobject_cast<QQuickItem *>(view.get());
        item->setParentItem(window.contentItem());
        item->setSize(window.size());
        window.show();
        window.requestActivate();
        auto *body = item->findChild<QQuickItem *>("body");
        auto *button = item->findChild<QQuickItem *>("emailSpellingButton");
        QVERIFY(body && button);
        body->forceActiveFocus();
        QTRY_COMPARE(button->property("count").toInt(), 1);
        QTest::keyClick(&window, Qt::Key_F7);
        QTRY_VERIFY(window.activeFocusItem() && window.activeFocusItem()->objectName() == "emailSpellingSuggestion0");
        QTest::keyClick(&window, Qt::Key_Return);
        QTRY_COMPARE(body->property("text").toString(), u"🌐 hello world"_s);
        QTRY_VERIFY(!button->property("checking").toBool());
        QCOMPARE(button->property("count").toInt(), 0);
    }

    void failedPersistence()
    {
        // A directory at the personal list's path makes a write fail even as root.
        QVERIFY(QDir().mkpath(home_.filePath("config/enchant/yy_YY.dic")));
        SpellingDictionary dictionary;
        QVERIFY(dictionary.select("yy_YY"));
        QVERIFY(!dictionary.add("unsavedword"));
        bool truncated, failed;
        QCOMPARE(dictionary.check("unsavedword", truncated, failed).size(), 1);
        QVERIFY(!failed);
    }
};

QTEST_MAIN(EmailSpellingDictionaryTest)
#include "email_spelling_dictionary_test.moc"
