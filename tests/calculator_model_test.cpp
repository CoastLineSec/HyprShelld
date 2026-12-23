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

    void limits()
    {
        Calculation model;
        model.setExpression("1");
        model.setExpression(QString(1025, u'1'));
        QCOMPARE(model.expression(), "1");
        QVERIFY(!model.error().isEmpty());
        QGuiApplication::clipboard()->setText(QString(8000, u'9'));
        QCOMPARE(model.pasteText().size(), 1025);
    }
};
QTEST_MAIN(CalculatorModelTest)
#include "calculator_model_test.moc"
