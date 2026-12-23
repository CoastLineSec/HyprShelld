#include "calculation.h"
#include "expression.h"

#include <QClipboard>
#include <QGuiApplication>

namespace HyprShelld::Calculator {

Calculation::Calculation(QObject *parent)
    : QObject(parent), decimal_(QLocale().decimalPoint() == "," ? "," : ".")
{
}

void Calculation::setExpression(const QString &expression)
{
    if (expression.size() > 1024) {
        error_ = tr("An expression can contain up to 1,024 characters.");
        emit changed();
        return;
    }
    if (expression == expression_ && !evaluated_ && error_.isEmpty())
        return;
    expression_ = expression;
    refresh(false);
    emit expressionChanged();
}

void Calculation::refresh(bool commit)
{
    QString source = expression_.trimmed();
    if (decimal_ == ",")
        source.replace(u',', u'.');
    const auto answer = source.isEmpty() ? Result{} : evaluate(source, 16);
    result_ = answer.value;
    if (decimal_ == ",")
        result_.replace(u'.', u',');
    error_ = commit ? answer.error : QString{};
    approximate_ = answer.approximate;
    evaluated_ = commit && !result_.isEmpty() && error_.isEmpty();
    emit changed();
}

bool Calculation::calculate()
{
    refresh(true);
    return evaluated_;
}

void Calculation::clear()
{
    setExpression({});
}

bool Calculation::copyResult() const
{
    if (result_.isEmpty() || !error_.isEmpty())
        return false;
    QGuiApplication::clipboard()->setText(result_);
    return true;
}

QString Calculation::pasteText() const
{
    // One extra character lets the editor reject oversized pastes without changing their value.
    return QGuiApplication::clipboard()->text().trimmed().left(1025);
}
} // namespace HyprShelld::Calculator
