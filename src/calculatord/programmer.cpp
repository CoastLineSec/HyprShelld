#include "programmer.h"

#include <QStringView>

#include <limits>
#include <optional>

namespace HyprShelld::Calculator {
namespace {

constexpr int inputLimit = 66; // 64 binary digits and an optional prefix

QVariantMap failure(const QString &reason)
{
    return {{"value", QString{}}, {"decimal", QString{}}, {"hex", QString{}},
            {"octal", QString{}}, {"binary", QString{}}, {"error", reason}};
}

std::optional<quint64> magnitude(QStringView digits, quint64 base, quint64 limit)
{
    if (digits.isEmpty())
        return {};
    quint64 number = 0;
    for (QChar ch : digits) {
        quint64 digit;
        if (ch >= '0' && ch <= '9')
            digit = ch.unicode() - '0';
        else if (ch >= 'A' && ch <= 'F')
            digit = ch.unicode() - 'A' + 10;
        else if (ch >= 'a' && ch <= 'f')
            digit = ch.unicode() - 'a' + 10;
        else
            return {};
        if (digit >= base || number > limit / base || (number == limit / base && digit > limit % base))
            return {};
        number = number * base + digit;
    }
    return number;
}

std::optional<quint64> operand(QStringView text, int base, quint64 mask, bool signedMode)
{
    if (text.size() > inputLimit)
        return {};
    text = text.trimmed();
    if (base != 10) {
        const auto prefix = base == 2 ? u"0b" : base == 8 ? u"0o" : u"0x";
        if (text.startsWith(prefix, Qt::CaseInsensitive))
            text.slice(2);
        return magnitude(text, base, mask);
    }
    const bool negative = text.startsWith('-') || text.startsWith(u'−');
    if (negative && !signedMode)
        return {};
    if (negative || text.startsWith('+'))
        text.slice(1);
    const auto limit = signedMode ? (mask >> 1) + quint64(negative) : mask;
    const auto number = magnitude(text, 10, limit);
    if (!number)
        return {};
    return negative ? (quint64(0) - *number) & mask : *number;
}

} // namespace

QVariantMap Programmer::compute(const QString &left, const QString &op, const QString &right,
                                int base, int width, bool signedMode) const
{
    if (base != 2 && base != 8 && base != 10 && base != 16)
        return failure(tr("Choose binary, octal, decimal or hexadecimal."));
    if (width != 8 && width != 16 && width != 32 && width != 64)
        return failure(tr("Choose 8, 16, 32 or 64 bits."));

    // Keep every operation unsigned. Narrow only after computing the result,
    // so even the most negative signed word can be entered and negated safely.
    const quint64 mask = std::numeric_limits<quint64>::max() >> (64 - width);
    const quint64 signBit = quint64(1) << (width - 1);
    const auto a = operand(left, base, mask, signedMode);
    if (!a)
        return failure(tr("Enter a valid first number for this base and bit width."));

    quint64 result = *a;
    if (op == "NOT") {
        result = ~result;
    } else if (op == "SHL" || op == "SHR" || op == "TOGGLE") {
        const auto count = right.size() <= inputLimit
            ? magnitude(QStringView(right).trimmed(), 10, width - 1) : std::nullopt;
        if (!count)
            return failure(tr("Enter a decimal bit position or shift count from 0 to %1.").arg(width - 1));
        if (op == "TOGGLE") {
            result ^= quint64(1) << *count;
        } else if (op == "SHL") {
            result <<= *count;
        } else {
            result >>= *count;
            if (signedMode && (*a & signBit))
                result |= mask ^ (mask >> *count);
        }
    } else if (!op.isEmpty()) {
        const auto b = operand(right, base, mask, signedMode);
        if (!b)
            return failure(tr("Enter a valid second number for this base and bit width."));
        if (op == "AND")
            result &= *b;
        else if (op == "OR")
            result |= *b;
        else if (op == "XOR")
            result ^= *b;
        else if (op == "+")
            result += *b;
        else if (op == "-")
            result -= *b;
        else if (op == "*")
            result *= *b;
        else
            return failure(tr("Choose a supported operation."));
    }

    result &= mask;
    const auto decimal = signedMode && (result & signBit)
        ? "-" + QString::number((quint64(0) - result) & mask) : QString::number(result);
    const auto binary = QString::number(result, 2).rightJustified(width, '0');
    const auto octal = QString::number(result, 8);
    const auto hex = QString::number(result, 16).toUpper();
    const auto active = base == 2 ? binary : base == 8 ? octal : base == 10 ? decimal : hex;
    return {{"value", active}, {"decimal", decimal}, {"hex", hex},
            {"octal", octal}, {"binary", binary}, {"error", QString{}}};
}

} // namespace HyprShelld::Calculator
