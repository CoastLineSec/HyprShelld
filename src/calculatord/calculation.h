#pragma once

#include <QLocale>
#include <QObject>

namespace HyprShelld::Calculator {

class Calculation final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString expression READ expression WRITE setExpression NOTIFY expressionChanged)
    Q_PROPERTY(QString result READ result NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool approximate READ approximate NOTIFY changed)
    Q_PROPERTY(bool evaluated READ evaluated NOTIFY changed)
    Q_PROPERTY(QString decimalPoint READ decimalPoint CONSTANT)
public:
    explicit Calculation(QObject *parent = nullptr);
    QString expression() const { return expression_; }
    void setExpression(const QString &expression);
    QString decimalPoint() const { return decimal_; }
    QString result() const { return result_; }
    QString error() const { return error_; }
    bool approximate() const { return approximate_; }
    bool evaluated() const { return evaluated_; }
    Q_INVOKABLE bool calculate();
    Q_INVOKABLE bool copyResult() const;
    Q_INVOKABLE QString pasteText() const;
    Q_INVOKABLE void clear();

signals:
    void expressionChanged();
    void changed();

private:
    void refresh(bool commit);
    QString decimal_;
    QString expression_, result_, error_;
    bool approximate_ = false, evaluated_ = false;
};
} // namespace HyprShelld::Calculator
