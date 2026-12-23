#include "expression.h"

#include <QCoreApplication>
#include <QStringView>

#include <gmpxx.h>
#include <mpfr.h>

#include <algorithm>
#include <utility>

namespace HyprShelld::Calculator {
namespace {

constexpr int maxLength = 1024;
constexpr int maxNesting = 64;
constexpr int maxExponent = 4096;
constexpr int maxBits = 32768;

[[noreturn]] void fail(const char *message)
{
    throw QCoreApplication::translate("Calculator", message);
}

[[noreturn]] void tooLarge()
{
    fail("The result is outside the calculator’s range.");
}

void checkSize(const mpq_class &number)
{
    if (mpz_sizeinbase(number.get_num_mpz_t(), 2) > maxBits ||
        mpz_sizeinbase(number.get_den_mpz_t(), 2) > maxBits)
        tooLarge();
}

mpz_class tenTo(int exponent)
{
    mpz_class power;
    mpz_ui_pow_ui(power.get_mpz_t(), 10, exponent);
    return power;
}

void scaleDecimal(mpz_class &numerator, mpz_class &denominator, int places)
{
    if (places > 0)
        numerator *= tenTo(places);
    else if (places < 0)
        denominator *= tenTo(-places);
}

// Keep decimal inputs and intermediate fractions exact. Round the final quotient
// just once, including for halfway cases and carries across a power of ten.
Result display(const mpq_class &number, int precision, bool approximate)
{
    if (number == 0)
        return {QStringLiteral("0"), {}, approximate};

    mpz_class numerator = abs(number.get_num());
    mpz_class denominator = number.get_den();
    int exponent = int(numerator.get_str().size()) - int(denominator.get_str().size());
    if (exponent < -maxExponent || exponent > maxExponent + 1)
        tooLarge();
    scaleDecimal(numerator, denominator, -exponent);
    if (numerator < denominator) {
        numerator *= 10;
        --exponent;
    }
    numerator *= tenTo(precision - 1);
    mpz_class rounded, remainder;
    mpz_tdiv_qr(rounded.get_mpz_t(), remainder.get_mpz_t(), numerator.get_mpz_t(), denominator.get_mpz_t());
    remainder *= 2;
    if (remainder > denominator || (remainder == denominator && mpz_odd_p(rounded.get_mpz_t())))
        ++rounded;

    QString text = QString::fromStdString(rounded.get_str());
    if (text.size() > precision)
        ++exponent;
    if (exponent < -maxExponent || exponent > maxExponent)
        tooLarge();
    while (text.endsWith('0'))
        text.chop(1);
    if (exponent < -6 || exponent >= precision) {
        if (text.size() > 1)
            text.insert(1, '.');
        text += "e" + QString::number(exponent);
    } else if (exponent < 0) {
        text.prepend("0." + QString(-exponent - 1, '0'));
    } else if (text.size() > exponent + 1) {
        text.insert(exponent + 1, '.');
    } else {
        text += QString(exponent + 1 - text.size(), '0');
    }
    if (number < 0)
        text.prepend('-');
    return {text, {}, approximate || remainder != 0};
}

mpq_class integerPower(const mpq_class &base, const mpq_class &exponent)
{
    if (exponent.get_den() != 1)
        fail("Enter a whole number for the exponent.");
    if (exponent < -maxExponent || exponent > maxExponent)
        fail("Use an exponent between −4096 and 4096.");
    if (base == 0 && exponent <= 0)
        fail("Zero needs a positive exponent.");
    const auto power = static_cast<unsigned long>(std::abs(exponent.get_num().get_si()));
    // Reject oversized powers before GMP allocates the result.
    auto raise = [power](const mpz_class &value) {
        if ((mpz_sizeinbase(value.get_mpz_t(), 2) - 1) * power >= maxBits)
            tooLarge();
        mpz_class result;
        mpz_pow_ui(result.get_mpz_t(), value.get_mpz_t(), power);
        return result;
    };
    mpq_class result(raise(base.get_num()), raise(base.get_den()));
    if (exponent < 0)
        mpq_inv(result.get_mpq_t(), result.get_mpq_t());
    checkSize(result);
    return result;
}

mpq_class squareRoot(const mpq_class &value, bool &approximate)
{
    if (value < 0)
        fail("A square root needs a nonnegative number.");
    if (mpz_perfect_square_p(value.get_num_mpz_t()) && mpz_perfect_square_p(value.get_den_mpz_t()))
        return {sqrt(value.get_num()), sqrt(value.get_den())};

    mpfr_t root;
    mpfr_init2(root, 256);
    mpfr_set_q(root, value.get_mpq_t(), MPFR_RNDN);
    mpfr_sqrt(root, root, MPFR_RNDN);
    mpq_class result;
    mpfr_get_q(result.get_mpq_t(), root);
    mpfr_clear(root);
    approximate = true;
    return result;
}

struct Term {
    mpq_class value;
    bool percent = false;
};

class Parser
{
public:
    explicit Parser(QStringView text) : text_(text) {}

    Result run(int precision)
    {
        if (text_.size() > maxLength)
            fail("Use at most 1024 characters.");
        if (text_.trimmed().isEmpty())
            fail("Enter a calculation.");
        const auto result = sum(0);
        if (!remaining().isEmpty())
            fail("Check for a missing operator or an extra character.");
        return display(result.value, precision, approximate_);
    }

private:
    QStringView remaining()
    {
        while (!text_.isEmpty() && text_.front().isSpace())
            text_.slice(1);
        return text_;
    }

    bool take(QChar token)
    {
        if (!remaining().startsWith(token))
            return false;
        text_.slice(1);
        return true;
    }

    QStringView digits()
    {
        qsizetype i = 0;
        while (i < text_.size() && text_[i] >= '0' && text_[i] <= '9')
            ++i;
        const auto result = text_.first(i);
        text_.slice(i);
        return result;
    }

    mpq_class number()
    {
        const auto whole = digits();
        QStringView fraction;
        if (text_.startsWith('.')) {
            text_.slice(1);
            fraction = digits();
        }
        if (whole.isEmpty() && fraction.isEmpty())
            fail("Enter a number or a parenthesized expression.");

        int exponent = 0;
        if (text_.startsWith('e') || text_.startsWith('E')) {
            text_.slice(1);
            const bool negative = text_.startsWith('-') || text_.startsWith(u'−');
            if (negative || text_.startsWith('+'))
                text_.slice(1);
            const auto part = digits();
            if (part.isEmpty())
                fail("Enter an exponent after E.");
            for (const auto digit : part) {
                exponent = exponent * 10 + digit.digitValue();
                if (exponent > maxExponent)
                    fail("Use an exponent between −4096 and 4096.");
            }
            if (negative)
                exponent = -exponent;
        }
        mpz_class numerator((whole.toString() + fraction.toString()).toStdString(), 10);
        mpz_class denominator = 1;
        scaleDecimal(numerator, denominator, exponent - int(fraction.size()));
        mpq_class value(numerator, denominator);
        value.canonicalize();
        return value;
    }

    Term primary(int depth)
    {
        const bool root = remaining().startsWith(u"sqrt") || text_.startsWith(u'√');
        if (root)
            text_.slice(text_.startsWith(u'√') ? 1 : 4);
        if (take('(')) {
            auto result = sum(depth + 1);
            if (!take(')'))
                fail("Check the closing parenthesis.");
            if (root)
                return {squareRoot(result.value, approximate_)};
            return result;
        }
        if (root)
            fail("Put the number inside sqrt(…).");
        return {number()};
    }

    // Exponentiation binds more tightly than a leading sign, and associates to the right.
    Term unary(int depth)
    {
        if (depth > maxNesting)
            fail("Use fewer nested operations.");
        if (take('+'))
            return unary(depth + 1);
        if (take('-') || take(u'−')) {
            auto result = unary(depth + 1);
            result.value = -result.value;
            return result;
        }
        auto result = primary(depth);
        if (take('%')) {
            result.value /= 100;
            result.percent = true;
            checkSize(result.value);
        }
        if (take('^'))
            return {integerPower(result.value, unary(depth + 1).value)};
        return result;
    }

    Term product(int depth)
    {
        auto result = unary(depth);
        while (true) {
            if (take('*') || take(u'×')) {
                result.value *= unary(depth).value;
            } else if (take('/') || take(u'÷')) {
                const auto divisor = unary(depth);
                if (divisor.value == 0)
                    fail("Cannot divide by zero.");
                result.value /= divisor.value;
            } else {
                return result;
            }
            result.percent = false;
            checkSize(result.value);
        }
    }

    Term sum(int depth)
    {
        auto result = product(depth);
        while (true) {
            const bool subtract = take('-') || take(u'−');
            if (!subtract && !take('+'))
                return result;
            auto next = product(depth);
            // A standalone percentage after + or − refers to the current subtotal.
            if (next.percent)
                next.value *= result.value;
            if (subtract)
                result.value -= next.value;
            else
                result.value += next.value;
            result.percent = false;
            checkSize(result.value);
        }
    }

    QStringView text_;
    bool approximate_ = false;
};

} // namespace

Result evaluate(const QString &expression, int precision, bool degrees)
{
    Q_UNUSED(degrees);
    try {
        return Parser(expression).run(std::clamp(precision, 1, 50));
    } catch (const QString &message) {
        return {{}, message};
    }
}

} // namespace HyprShelld::Calculator
