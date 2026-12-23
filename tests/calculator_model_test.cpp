#include "calculatord/calculation.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QtTest>

using namespace HyprShelld::Calculator;

class CalculatorModelTest final : public QObject
{
    Q_OBJECT
private slots:
    void init() { QLocale::setDefault(QLocale::c()); }

    void editPreviewAndCopy()
    {
        Calculation model;
        model.setExpression("12.5 * (4 + 2)");
        QCOMPARE(model.result(), "75");
        QVERIFY(!model.evaluated());
        QVERIFY(model.calculate());
        QVERIFY(model.evaluated());
        QVERIFY(model.copyResult());
        QCOMPARE(QGuiApplication::clipboard()->text(), "75");
        model.setExpression("12.5 * (4 + 3)");
        QCOMPARE(model.result(), "87.5");
        QVERIFY(!model.evaluated());
        QCOMPARE(model.pasteText(), "75");
        model.clear();
        QVERIFY(model.result().isEmpty());
        QVERIFY(!model.copyResult());
        QCOMPARE(QGuiApplication::clipboard()->text(), "75");
    }

    void localeAndErrors()
    {
        QLocale::setDefault(QLocale("de_DE"));
        Calculation model;
        QCOMPARE(model.decimalPoint(), ",");
        model.setExpression("0,1 + 0,2");
        QVERIFY(model.calculate());
        QCOMPARE(model.result(), "0,3");
        QVERIFY(!model.approximate());
        model.setExpression("4/0");
        QVERIFY(!model.calculate());
        QVERIFY(!model.error().isEmpty());
        QVERIFY(model.result().isEmpty());
        QVERIFY(!model.copyResult());
        model.setExpression("4/3");
        QVERIFY(model.error().isEmpty());
        QVERIFY(model.calculate());
        QVERIFY(model.approximate());
        QVERIFY(model.copyResult());
        QVERIFY(model.pasteText().startsWith("1,333"));
    }

    void memoryIsSeparateFromHistory()
    {
        Calculation model;
        QVERIFY(!model.memoryCommand("recall"));
        model.setExpression("13.5+1.5");
        QVERIFY(model.memoryCommand("store"));
        QCOMPARE(model.memory(), "15");
        model.setExpression("7");
        QVERIFY(model.memoryCommand("subtract"));
        model.clear();
        QVERIFY(model.memoryCommand("recall"));
        QCOMPARE(model.expression(), "8");
        QVERIFY(model.memoryCommand("add"));
        QCOMPARE(model.memory(), "16");
        QVERIFY(model.memoryCommand("clear"));
        QVERIFY(model.memory().isEmpty());
        QVERIFY(model.history().isEmpty());
    }

    void privateHistory()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("history.json");
        {
            Calculation model(directory.path());
            QVERIFY(!model.rememberHistory());
            model.setExpression("2+1");
            QCOMPARE(model.history().size(), 0);
            QVERIFY(model.calculate());
            QVERIFY(model.calculate());
            QCOMPARE(model.history().size(), 1);
            QVERIFY(!QFile::exists(path));
            QVERIFY(model.setRememberHistory(true));
            QVERIFY(QFile::exists(path));
            QVERIFY(!(QFileInfo(path).permissions() & (QFile::ReadGroup | QFile::ReadOther)));
            model.setExpression("2.5/4");
            QVERIFY(model.calculate());
            QVERIFY(model.memoryCommand("store"));
            model.setExpression("3/0");
            QVERIFY(!model.calculate());
        }
        QLocale::setDefault(QLocale("de_DE"));
        Calculation reopened(directory.path());
        QVERIFY(reopened.rememberHistory());
        QCOMPARE(reopened.history().size(), 2);
        QVERIFY(reopened.memory().isEmpty());
        QVERIFY(reopened.restoreEntry(0, false));
        QCOMPARE(reopened.expression(), "2,5/4");
        QVERIFY(reopened.restoreEntry(0, true));
        QCOMPARE(reopened.expression(), "0,625");
        QVERIFY(reopened.copyEntry(0));
        QCOMPARE(reopened.pasteText(), "0,625");
        QVERIFY(!reopened.restoreEntry(-1, false));
        QVERIFY(!reopened.removeEntry(2));
        QVERIFY(reopened.removeEntry(1));
        QVERIFY(reopened.setRememberHistory(false));
        QVERIFY(!QFile::exists(path));
        QCOMPARE(reopened.history().size(), 1);
        QVERIFY(reopened.clearHistory());
        QVERIFY(reopened.history().isEmpty());
        Calculation last(directory.path());
        QVERIFY(last.history().isEmpty());
    }

    void historyBoundsAndRecovery()
    {
        QTemporaryDir directory;
        Calculation model(directory.path());
        for (int i = 0; i < 200; ++i) {
            model.setExpression(QString::number(i));
            QVERIFY(model.calculate());
        }
        QCOMPARE(model.history().size(), 100);
        QCOMPARE(model.history().last().toMap().value("result"), "100");
        QVERIFY(model.setRememberHistory(true));
        Calculation next(directory.path());
        QCOMPARE(next.history(), model.history());
        QVERIFY(next.clearHistory());
        Calculation empty(directory.path());
        QVERIFY(empty.history().isEmpty());
        QVERIFY(empty.rememberHistory());
        QFile file(directory.filePath("history.json"));
        QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
        file.write("{broken");
        file.close();
        Calculation damaged(directory.path());
        QVERIFY(!damaged.historyError().isEmpty());
        damaged.setExpression("1+1");
        QVERIFY(damaged.calculate());
        QVERIFY(!damaged.setRememberHistory(true));
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), "{broken");
    }

    void scientificReplayAndPreferences()
    {
        QTemporaryDir directory;
        {
            Calculation model(directory.path());
            QCOMPARE(model.precision(), 16);
            QVERIFY(model.degrees());
            model.setPrecision(34);
            model.setExpression("1/3");
            QCOMPARE(model.result(), "0." + QString(34, '3'));
            model.setPrecision(11);
            QCOMPARE(model.precision(), 34);
            model.setExpression("sin(90)");
            QVERIFY(model.calculate());
            QCOMPARE(model.result(), "1");
            model.setDegrees(false);
            model.setPrecision(10);
            QVERIFY(model.result().startsWith("0.893996"));
            QCOMPARE(model.history().size(), 1);
            QVERIFY(model.calculate());
            QVERIFY(model.setRememberHistory(true));
        }
        Calculation loaded(directory.path());
        QVERIFY(!loaded.degrees());
        QCOMPARE(loaded.precision(), 10);
        QVERIFY(loaded.restoreEntry(1, true));
        QVERIFY(!loaded.degrees());
        QCOMPARE(loaded.expression(), "1");
        QVERIFY(loaded.restoreEntry(1, false));
        QVERIFY(loaded.degrees());
        QCOMPARE(loaded.precision(), 34);
        QCOMPARE(loaded.expression(), "sin(90)");
        QCOMPARE(loaded.result(), "1");
        QVERIFY(loaded.setRememberHistory(false));
        Calculation again(directory.path());
        QVERIFY(again.history().isEmpty());
        QCOMPARE(again.precision(), 34);
    }

    void unreadablePreferences()
    {
        QTemporaryDir directory;
        QFile file(directory.filePath("preferences.json"));
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("{broken");
        file.close();
        Calculation model(directory.path());
        QVERIFY(!model.preferenceError().isEmpty());
        model.setPrecision(10);
        QCOMPARE(model.precision(), 10);
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), "{broken");
    }

    void historyRetriesAfterWriteFailure()
    {
        QTemporaryDir directory;
        Calculation model(directory.path());
        QVERIFY(model.setRememberHistory(true));
        const auto path = directory.filePath("history.json");
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::ReadOther));
        model.setExpression("4+5");
        QVERIFY(model.calculate());
        QVERIFY(!model.historyError().isEmpty());
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
        QVERIFY(model.calculate());
        QVERIFY(model.historyError().isEmpty());
        QCOMPARE(Calculation(directory.path()).history().size(), 1);
    }

    void conversionClipboard()
    {
        QLocale::setDefault(QLocale("de_DE"));
        Calculation model;
        QVERIFY(model.units());
        QVERIFY(model.copyNumber("-2,5e-14"));
        QVERIFY(!model.copyNumber("8 miles"));
        QCOMPARE(model.pasteText(), "-2,5e-14");
        model.setExpression(model.pasteText());
        QVERIFY(model.calculate());
        QCOMPARE(model.result(), "-2,5e-14");
    }

    void programmerClipboard()
    {
        Calculation model;
        QVERIFY(model.programmer());
        QVERIFY(model.copyWord("FFFFFFFFFFFFFFFF"));
        QCOMPARE(model.pasteText(), "FFFFFFFFFFFFFFFF");
        QVERIFY(model.copyWord("-9223372036854775808"));
        QCOMPARE(model.pasteText(), "-9223372036854775808");
        QVERIFY(model.copyWord(QString(64, '1')));
        QVERIFY(!model.copyWord(QString(65, '1')));
        QVERIFY(!model.copyWord("paste text"));
        QCOMPARE(model.pasteText(), QString(64, '1'));
    }

    void limits()
    {
        Calculation model;
        model.setExpression("1");
        model.setExpression("1\n+2");
        QCOMPARE(model.expression(), "1");
        QVERIFY(!model.error().isEmpty());
        model.setExpression(QString(1025, u'1'));
        QCOMPARE(model.expression(), "1");
        QVERIFY(!model.error().isEmpty());
        QGuiApplication::clipboard()->setText(QString(8000, u'9'));
        QCOMPARE(model.pasteText().size(), 1025);
    }
};
QTEST_MAIN(CalculatorModelTest)
#include "calculator_model_test.moc"
