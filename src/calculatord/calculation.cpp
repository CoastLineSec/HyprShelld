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
constexpr auto fileName = "history.json";
} // namespace

Calculation::Calculation(const QString &directory, QObject *parent)
    : QObject(parent), directory_(directory), decimal_(QLocale().decimalPoint() == "," ? "," : ".")
{
    if (!loadHistory()) {
        unreadable_ = true;
        historyError_ = tr("Saved history is unreadable. New calculations will stay in this session. Check "
                           "the original file and reopen Calculator.");
    }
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
    if (evaluated_)
        record();
    return evaluated_;
}

void Calculation::clear() { setExpression({}); }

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
    static const QRegularExpression number(QStringLiteral(R"(^-?[0-9]+(?:\.[0-9]+)?(?:e-?[0-9]+)?\z)"));
    QVariantList loaded;
    for (const auto &item : data.value("entries").toArray()) {
        const auto row = item.toObject();
        auto expression = row.value("expression").toString();
        auto result = row.value("result").toString();
        if (expression.isEmpty() || expression.size() > 1024 || !expression.isValidUtf16() ||
            expression.contains(u'\n') || expression.contains(u'\r') || result.size() > 64 ||
            !number.match(result).hasMatch() || !row.value("approximate").isBool())
            return false;
        loaded.append(QVariantMap{{"expression", expression.replace(".", decimal_)},
                                  {"result", result.replace(".", decimal_)},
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
    const QVariantMap row{{"expression", expression_}, {"result", result_}, {"approximate", approximate_}};
    if (!history_.isEmpty() && history_.first().toMap() == row)
        return;
    history_.prepend(row);
    if (history_.size() > historyLimit)
        history_.removeLast();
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
    setExpression(history_.at(index).toMap().value(useResult ? "result" : "expression").toString());
    return true;
}

bool Calculation::copyEntry(int index) const
{
    if (index < 0 || index >= history_.size())
        return false;
    QGuiApplication::clipboard()->setText(history_.at(index).toMap().value("result").toString());
    return true;
}
} // namespace HyprShelld::Calculator
