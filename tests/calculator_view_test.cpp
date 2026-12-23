#include "calculatord/calculation.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtTest>

#include <memory>

using HyprShelld::Calculator::Calculation;

namespace {
QQuickItem *visibleItem(QQuickItem *item, const QString &name)
{
    if (!item || !item->isVisible())
        return nullptr;
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *found = visibleItem(child, name))
            return found;
    return nullptr;
}
} // namespace

class CalculatorViewTest final : public QObject
{
    Q_OBJECT
    std::unique_ptr<Calculation> model;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *window = nullptr;

    QQuickItem *item(const QString &name) const { return visibleItem(window->contentItem(), name); }

    void click(const QString &name)
    {
        QTRY_VERIFY2(item(name) && item(name)->isEnabled(), qPrintable(name));
        auto *control = item(name);
        const auto center = control->mapToScene(control->boundingRect().center()).toPoint();
        QVERIFY(window->contentItem()->boundingRect().contains(center));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center);
    }

    void shortcut(Qt::Key key) { QTest::keyClick(window, key, Qt::ControlModifier); }

private slots:
    void initTestCase()
    {
        QCOMPARE(QGuiApplication::platformName(), "offscreen");
        QLocale::setDefault(QLocale::c());
        QQuickStyle::setStyle("Basic");
    }

    void init()
    {
        model = std::make_unique<Calculation>();
        engine = std::make_unique<QQmlApplicationEngine>();
        engine->addImportPath(CALCULATOR_QML_PATH);
        engine->setInitialProperties({{"calculator", QVariant::fromValue(model.get())}});
        engine->load(QUrl::fromLocalFile(QStringLiteral(CALCULATOR_WINDOW)));
        QCOMPARE(engine->rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
        QVERIFY(window);
        window->requestActivate();
        QTRY_VERIFY(item("calculatorExpression") && item("calculatorExpression")->hasActiveFocus());
    }

    void cleanup()
    {
        engine.reset();
        model.reset();
    }

    void editCopyAndRecover()
    {
        for (auto key : {Qt::Key_5, Qt::Key_Plus, Qt::Key_3, Qt::Key_Backspace, Qt::Key_7, Qt::Key_Return})
            QTest::keyClick(window, key);
        QCOMPARE(model->expression(), "5+7");
        QCOMPARE(model->history().size(), 1);
        shortcut(Qt::Key_C);
        QCOMPARE(model->pasteText(), "12");
        QTest::keyClick(window, Qt::Key_Escape);
        shortcut(Qt::Key_V);
        QCOMPARE(model->expression(), "12");
        QGuiApplication::clipboard()->setText("1\n2");
        shortcut(Qt::Key_V);
        QCOMPARE(model->expression(), "12");
        QTest::keyClick(window, Qt::Key_Escape);
        QGuiApplication::clipboard()->setText("4 / 0");
        shortcut(Qt::Key_V);
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(!model->error().isEmpty());
        QTest::keyClick(window, Qt::Key_Backspace);
        QTest::keyClick(window, Qt::Key_2);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(model->result(), "2");
        QCOMPARE(model->history().size(), 2);
    }

    void scientificAndConverter()
    {
        shortcut(Qt::Key_2);
        QTRY_VERIFY(item("calculatorExpression")->hasActiveFocus());
        QGuiApplication::clipboard()->setText("sin(30)");
        shortcut(Qt::Key_V);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(model->result(), "0.5");
        shortcut(Qt::Key_3);
        QTRY_VERIFY(item("converterInput") && item("converterInput")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_5);
        shortcut(Qt::Key_C);
        QCOMPARE(model->pasteText(), "16.40419947506562");
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(model->expression(), model->pasteText());
        QTRY_VERIFY(item("calculatorExpression") && item("calculatorExpression")->hasActiveFocus());
        QCOMPARE(model->history().size(), 1);
        shortcut(Qt::Key_H);
        QTRY_VERIFY(item("calculatorHistoryPage"));
        shortcut(Qt::Key_H);
        QTRY_VERIFY(item("calculatorExpression") && item("calculatorExpression")->hasActiveFocus());
    }

    void keypadParenthesesAndSameValueRestore()
    {
        shortcut(Qt::Key_2);
        QTRY_VERIFY(item("calculatorFunction_sin"));
        QVERIFY(QTest::qWaitForWindowExposed(window));
        click("calculatorFunction_sin");
        for (auto key : {Qt::Key_3, Qt::Key_0, Qt::Key_ParenRight, Qt::Key_Plus, Qt::Key_1, Qt::Key_Return})
            QTest::keyClick(window, key);
        QCOMPARE(model->expression(), "sin(30)+1");
        QCOMPARE(model->result(), "1.5");
        model->setExpression("3.280839895013123");
        shortcut(Qt::Key_A);
        QGuiApplication::clipboard()->clear();
        shortcut(Qt::Key_V);
        QVERIFY(!item("calculatorCopy")->isEnabled());
        shortcut(Qt::Key_3);
        QTRY_VERIFY(item("converterInput") && item("converterInput")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(item("calculatorCopy") && item("calculatorCopy")->isEnabled());
        QTest::keyClick(window, Qt::Key_Plus);
        QCOMPARE(model->expression(), "3.280839895013123+");
    }

    void compactWordEditor()
    {
        window->resize(window->minimumWidth(), window->minimumHeight());
        shortcut(Qt::Key_4);
        QTRY_VERIFY(item("wordLeft") && item("wordLeft")->hasActiveFocus());
        for (auto key :
             {Qt::Key_2, Qt::Key_5, Qt::Key_5, Qt::Key_Ampersand, Qt::Key_3, Qt::Key_1, Qt::Key_Return})
            QTest::keyClick(window, key);
        QCOMPARE(item("wordLeft")->property("text").toString(), "31");
        QVERIFY(item("wordSize")->setProperty("currentIndex", 3));
        QVERIFY(QTest::qWaitForWindowExposed(window));
        click("wordClear");
        click("wordBits");
        auto *dialog = window->findChild<QObject *>("wordEditor");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_COMPARE(dialog->property("reveal").toDouble(), 1.);
        click("wordBit_0");
        click("wordBit_63");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        click("wordCopy_decimal");
        QCOMPARE(model->pasteText(), "9223372036854775809");
        click("wordUse");
        QCOMPARE(model->expression(), model->pasteText());
        model->setPrecision(34);
        QCOMPARE(model->result(), "9223372036854775809");
    }
};

QTEST_MAIN(CalculatorViewTest)
#include "calculator_view_test.moc"
