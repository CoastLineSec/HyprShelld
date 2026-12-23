#pragma once

#include "programmer.h"
#include "units.h"

#include <QLocale>
#include <QObject>
#include <QVariantList>

namespace HyprShelld::Calculator {

class Calculation final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *programmer READ programmer CONSTANT)
    Q_PROPERTY(QObject *units READ units CONSTANT)
    Q_PROPERTY(QString expression READ expression WRITE setExpression NOTIFY expressionChanged)
    Q_PROPERTY(QString result READ result NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool approximate READ approximate NOTIFY changed)
    Q_PROPERTY(bool evaluated READ evaluated NOTIFY changed)
    Q_PROPERTY(QString decimalPoint READ decimalPoint CONSTANT)
    Q_PROPERTY(bool degrees READ degrees WRITE setDegrees NOTIFY preferencesChanged)
    Q_PROPERTY(int precision READ precision WRITE setPrecision NOTIFY preferencesChanged)
    Q_PROPERTY(QString preferenceError READ preferenceError NOTIFY preferencesChanged)
    Q_PROPERTY(QString memory READ memory NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(bool rememberHistory READ rememberHistory NOTIFY historyChanged)
    Q_PROPERTY(QString historyError READ historyError NOTIFY historyChanged)
public:
    explicit Calculation(const QString &directory = {}, QObject *parent = nullptr);
    QObject *programmer() { return &programmer_; }
    QObject *units() { return &units_; }
    bool degrees() const { return degrees_; }
    int precision() const { return precision_; }
    QString preferenceError() const { return preferenceError_; }
    void setDegrees(bool value) { setOptions(value, precision_); }
    void setPrecision(int value) { setOptions(degrees_, value); }
    QString memory() const { return memory_; }
    QVariantList history() const { return history_; }
    bool rememberHistory() const { return remember_; }
    QString historyError() const { return historyError_; }
    Q_INVOKABLE bool memoryCommand(const QString &action);
    Q_INVOKABLE bool setRememberHistory(bool enabled);
    Q_INVOKABLE bool removeEntry(int index);
    Q_INVOKABLE bool restoreEntry(int index, bool useResult);
    Q_INVOKABLE bool copyEntry(int index) const;
    Q_INVOKABLE bool clearHistory();
    QString expression() const { return expression_; }
    void setExpression(const QString &expression);
    QString decimalPoint() const { return decimal_; }
    QString result() const { return result_; }
    QString error() const { return error_; }
    bool approximate() const { return approximate_; }
    bool evaluated() const { return evaluated_; }
    Q_INVOKABLE bool calculate();
    Q_INVOKABLE bool copyWord(const QString &word) const;
    Q_INVOKABLE bool copyNumber(const QString &number) const;
    Q_INVOKABLE bool copyResult() const;
    Q_INVOKABLE QString pasteText() const;
    Q_INVOKABLE void clear();

signals:
    void preferencesChanged();
    void historyChanged();
    void expressionChanged();
    void changed();

private:
    Programmer programmer_;
    UnitConverter units_;
    void refresh(bool commit);
    void setOptions(bool degrees, int precision);
    void loadOptions();
    bool degrees_ = true;
    int precision_ = 16;
    bool optionsUnreadable_ = false;
    QString preferenceError_;
    bool loadHistory();
    bool saveHistory(const QVariantList &entries);
    bool replaceHistory(const QVariantList &entries);
    void record();
    const QString directory_;
    QString memory_;
    QString historyError_;
    QVariantList history_;
    bool remember_ = false, unreadable_ = false;
    QString decimal_;
    QString expression_, result_, error_;
    bool approximate_ = false, evaluated_ = false;
};
} // namespace HyprShelld::Calculator
