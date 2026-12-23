#include "calculation.h"
#include "expression.h"
#include "application/private_state_file.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QRegularExpression>

namespace HyprShelld::Calculator {

namespace {
constexpr int historyLimit = 100;
constexpr int fileLimit = 512 * 1024;
constexpr auto preferences = "preferences.json";
bool validPrecision(int digits) { return digits == 10 || digits == 16 || digits == 34; }
bool numeric(const QString &value)
{
    static const QRegularExpression number(QStringLiteral(R"(^-?[0-9]+(?:\.[0-9]+)?(?:e-?[0-9]+)?\z)"));
    return value.size() <= 64 && number.match(value).hasMatch();
}

bool singleLine(const QString &text)
{
    return text.isValidUtf16() && !text.contains(u'\r') && !text.contains(u'\n') &&
           !text.contains(QChar::LineSeparator) && !text.contains(QChar::ParagraphSeparator);
}
constexpr auto fileName = "history.json";
} // namespace

Calculation::Calculation(const QString &directory, QObject *parent)
    : QObject(parent), directory_(directory), decimal_(QLocale().decimalPoint() == "," ? "," : ".")
{
    loadOptions();
    if (!loadHistory()) {
        unreadable_ = true;
        historyError_ = tr("Saved history is unreadable. New calculations will stay in this session. Check "
                           "the original file and reopen Calculator.");
    }
}

void Calculation::loadOptions()
{
    if (directory_.isEmpty())
        return;
    QJsonObject data;
    if (PrivateState::read(directory_, preferences, data)) {
        if (data.isEmpty())
            return;
        if (data.value("version").toInt() == 1 && data.value("degrees").isBool() &&
            validPrecision(data.value("precision").toInt())) {
            degrees_ = data.value("degrees").toBool();
            precision_ = data.value("precision").toInt();
            return;
        }
    }
    optionsUnreadable_ = true;
    preferenceError_ = tr("Could not read preferences. Changes apply to this session only.");
}

void Calculation::setOptions(bool degrees, int precision)
{
    if (!validPrecision(precision) || (degrees == degrees_ && precision == precision_))
        return;
    degrees_ = degrees;
    precision_ = precision;
    if (!directory_.isEmpty() && !optionsUnreadable_) {
        const QJsonObject data{{"version", 1}, {"degrees", degrees_}, {"precision", precision_}};
        preferenceError_ = PrivateState::write(directory_, preferences, data)
                               ? QString{}
                               : tr("Could not save preferences. Changes apply to this session only.");
    }
    refresh(evaluated_);
    emit preferencesChanged();
}

void Calculation::setExpression(const QString &expression)
{
    if (!singleLine(expression)) {
        error_ = tr("Enter a single line of text.");
        emit changed();
        return;
    }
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
    const auto answer = source.isEmpty() ? Result{} : evaluate(source, precision_, degrees_);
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
    if (evaluated_)
        record();
    return evaluated_;
}

void Calculation::clear() { setExpression({}); }

bool Calculation::copyWord(const QString &word) const
{
    static const QRegularExpression digits(QStringLiteral(R"(\A(?:[0-9A-F]+|-[0-9]+)\z)"));
    if (word.size() > 64 || !digits.match(word).hasMatch())
        return false;
    QGuiApplication::clipboard()->setText(word);
    return true;
}

bool Calculation::copyNumber(const QString &number) const
{
    auto canonical = number;
    if (decimal_ == ",")
        canonical.replace(u',', u'.');
    if (!numeric(canonical))
        return false;
    QGuiApplication::clipboard()->setText(number);
    return true;
}

bool Calculation::copyResult() const
{
    if (result_.isEmpty() || !error_.isEmpty())
        return false;
    return copyNumber(result_);
}

QString Calculation::pasteText() const
{
    // One extra character lets the editor reject oversized pastes without changing their value.
    return QGuiApplication::clipboard()->text().trimmed().left(1025);
}

bool Calculation::memoryCommand(const QString &action)
{
    if (action == "clear") {
        memory_.clear();
    } else if (action == "recall") {
        if (memory_.isEmpty())
            return false;
        setExpression(memory_);
        return true;
    } else {
        if (result_.isEmpty() || !error_.isEmpty())
            return false;
        if (action == "store") {
            memory_ = result_;
        } else if (action == "add" || action == "subtract") {
            const QString left = memory_.isEmpty() ? QStringLiteral("0") : memory_;
            auto input = left + (action == "add" ? "+(" : "-(") + result_ + ")";
            const auto answer = evaluate(input.replace(u',', u'.'), 34);
            if (!answer.error.isEmpty()) {
                error_ = answer.error;
                emit changed();
                return false;
            }
            memory_ = answer.value;
            memory_.replace(".", decimal_);
        } else {
            return false;
        }
    }
    emit changed();
    return true;
}

bool Calculation::loadHistory()
{
    if (directory_.isEmpty())
        return true;
    const auto file = QFileInfo(QDir(directory_), fileName);
    if (!file.exists() && !file.isSymLink())
        return true;
    QJsonObject data;
    if (!PrivateState::read(directory_, fileName, data, fileLimit) || data.value("version").toInt() != 1 ||
        !data.value("entries").isArray() || data.value("entries").toArray().size() > historyLimit)
        return false;
    QVariantList loaded;
    for (const auto &item : data.value("entries").toArray()) {
        const auto row = item.toObject();
        auto expression = row.value("expression").toString();
        auto result = row.value("result").toString();
        const int digits = row.contains("precision") ? row.value("precision").toInt() : 16;
        if (!validPrecision(digits) || (row.contains("degrees") && !row.value("degrees").isBool()) ||
            expression.isEmpty() || expression.size() > 1024 || !singleLine(expression) || !numeric(result) ||
            !row.value("approximate").isBool())
            return false;
        loaded.append(QVariantMap{{"expression", expression.replace(".", decimal_)},
                                  {"result", result.replace(".", decimal_)},
                                  {"precision", digits},
                                  {"degrees", row.value("degrees").toBool(true)},
                                  {"approximate", row.value("approximate").toBool()}});
    }
    history_ = loaded;
    remember_ = true;
    return true;
}

bool Calculation::saveHistory(const QVariantList &entries)
{
    if (unreadable_)
        return false;
    QJsonArray rows;
    for (const auto &item : entries) {
        auto row = item.toMap();
        for (auto key : {"expression", "result"})
            row[key] = row.value(key).toString().replace(u',', u'.');
        rows.append(QJsonObject::fromVariantMap(row));
    }
    if (directory_.isEmpty() ||
        !PrivateState::write(directory_, fileName, {{"version", 1}, {"entries", rows}}, fileLimit)) {
        historyError_ = tr("Could not save history. Check available space and permissions.");
        return false;
    }
    historyError_.clear();
    return true;
}

bool Calculation::setRememberHistory(bool enabled)
{
    if (enabled == remember_)
        return true;
    if (enabled) {
        remember_ = saveHistory(history_);
    } else {
        const auto path = QDir(directory_).filePath(fileName);
        bool exists = false;
        if (!PrivateState::privateDirectory(directory_) ||
            !PrivateState::privateFile(path, exists, fileLimit) || (exists && !QFile::remove(path))) {
            historyError_ = tr("Could not remove saved history. It is still enabled.");
        } else {
            historyError_.clear();
            remember_ = false;
        }
    }
    emit historyChanged();
    return remember_ == enabled;
}

void Calculation::record()
{
    const QVariantMap row{{"expression", expression_},
                          {"result", result_},
                          {"approximate", approximate_},
                          {"precision", precision_},
                          {"degrees", degrees_}};
    if (history_.isEmpty() || history_.first().toMap() != row) {
        history_.prepend(row);
        if (history_.size() > historyLimit)
            history_.removeLast();
    } else if (!remember_ || historyError_.isEmpty()) {
        return;
    }
    if (remember_)
        saveHistory(history_);
    emit historyChanged();
}

bool Calculation::replaceHistory(const QVariantList &entries)
{
    const bool success = !remember_ || saveHistory(entries);
    if (success)
        history_ = entries;
    emit historyChanged();
    return success;
}

bool Calculation::removeEntry(int index)
{
    if (index < 0 || index >= history_.size())
        return false;
    auto next = history_;
    next.removeAt(index);
    return replaceHistory(next);
}

bool Calculation::clearHistory() { return replaceHistory({}); }

bool Calculation::restoreEntry(int index, bool useResult)
{
    if (index < 0 || index >= history_.size())
        return false;
    const auto row = history_.at(index).toMap();
    if (!useResult)
        setOptions(row.value("degrees").toBool(), row.value("precision").toInt());
    setExpression(row.value(useResult ? "result" : "expression").toString());
    return true;
}

bool Calculation::copyEntry(int index) const
{
    if (index < 0 || index >= history_.size())
        return false;
    return copyNumber(history_.at(index).toMap().value("result").toString());
}
} // namespace HyprShelld::Calculator
