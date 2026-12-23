#include "expression.h"

#include <QCoreApplication>
#include <QStringView>

#include <gmpxx.h>
#include <mpfr.h>

#include <algorithm>
#include <optional>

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

// Work well beyond the largest display precision, then return to the exact
// rational path so subsequent arithmetic has no extra rounding steps.
class Real
{
public:
    explicit Real(mpfr_prec_t bits = 256) { mpfr_init2(value, bits); }
    ~Real() { mpfr_clear(value); }
    Real(const Real &) = delete;
    Real &operator=(const Real &) = delete;

    mpq_class fraction() const
    {
        if (!mpfr_number_p(value))
            tooLarge();
        // An exponential result can have an enormous binary exponent even
        // though its mantissa fits. Check before allocating an mpq denominator.
        if (!mpfr_zero_p(value) && std::abs(mpfr_get_exp(value)) > maxBits - 256)
            tooLarge();
        mpq_class result;
        mpfr_get_q(result.get_mpq_t(), value);
        return result;
    }

    mpfr_t value;
};

const mpq_class &pi()
{
    static const mpq_class value = [] {
        Real number;
        mpfr_const_pi(number.value, MPFR_RNDN);
        return number.fraction();
    }();
    return value;
}

mpq_class factorial(const mpq_class &value)
{
    if (value.get_den() != 1 || value < 0 || value > 1000)
        fail("Factorial needs a whole number between 0 and 1000.");
    mpz_class answer;
    mpz_fac_ui(answer.get_mpz_t(), value.get_num().get_ui());
    return answer;
}

std::optional<mpq_class> exactRoot(const mpq_class &value, unsigned long degree)
{
    mpz_class numerator, denominator;
    if (!mpz_root(numerator.get_mpz_t(), value.get_num_mpz_t(), degree) ||
        !mpz_root(denominator.get_mpz_t(), value.get_den_mpz_t(), degree))
        return std::nullopt;
    return mpq_class(numerator, denominator);
}

mpq_class power(const mpq_class &base, const mpq_class &exponent, bool &approximate)
{
    if (exponent < -maxExponent || exponent > maxExponent)
        fail("Use an exponent between −4096 and 4096.");
    if (exponent.get_den() == 1) {
        // Do not inflate an already rounded function result into a huge
        // fraction for large integer powers such as e^1000.
        const auto bits = std::max(mpz_sizeinbase(base.get_num_mpz_t(), 2),
                                   mpz_sizeinbase(base.get_den_mpz_t(), 2));
        if (!approximate || base == 0 || bits * std::abs(exponent.get_num().get_si()) < maxBits)
            return integerPower(base, exponent);
    } else if (base <= 0) {
        fail("A fractional exponent needs a positive base.");
    } else if (exponent.get_den() <= maxExponent && abs(exponent.get_num()) <= maxExponent) {
        if (const auto root = exactRoot(base, exponent.get_den().get_ui()))
            return integerPower(*root, exponent.get_num());
    }
    Real x, y;
    mpfr_set_q(x.value, base.get_mpq_t(), MPFR_RNDN);
    mpfr_set_q(y.value, exponent.get_mpq_t(), MPFR_RNDN);
    mpfr_pow(x.value, x.value, y.value, MPFR_RNDN);
    approximate = true;
    return x.fraction();
}

mpq_class trig(QStringView name, mpq_class angle, bool degrees, bool &approximate)
{
    // Use exact rational reduction for degrees and rational multiples of π.
    // Converting π/2 through a floating-point tangent would miss its pole.
    if (!degrees) {
        const mpq_class turns = angle / pi();
        if (turns.get_den() <= 360) {
            degrees = true;
            angle = turns * 180;
        }
    }
    int quadrant = 0;
    int extraBits = 0;
    if (degrees) {
        // Reduce exactly to within 45° of the nearest quarter turn. Even at
        // 90 + 1e-4096, only the tiny offset needs floating-point evaluation.
        const mpz_class step = 90 * angle.get_den();
        mpz_class turns;
        mpz_fdiv_qr(turns.get_mpz_t(), angle.get_num_mpz_t(), angle.get_num_mpz_t(), step.get_mpz_t());
        if (2 * angle.get_num() > step) {
            angle.get_num() -= step;
            ++turns;
        }
        quadrant = int(mpz_fdiv_ui(turns.get_mpz_t(), 4));
        if (name == u"tan" && quadrant % 2 && angle == 0)
            fail("Tangent is undefined at this angle.");
    } else {
        // MPFR still needs the integer bits when reducing large radian inputs.
        const int numeratorBits = int(mpz_sizeinbase(angle.get_num_mpz_t(), 2));
        const int denominatorBits = int(mpz_sizeinbase(angle.get_den_mpz_t(), 2));
        extraBits = std::max(0, numeratorBits - denominatorBits);
    }

    Real input(256 + extraBits), out;
    const bool rounded = mpfr_set_q(input.value, angle.get_mpq_t(), MPFR_RNDN) != 0;
    int status;
    if (!degrees) {
        const auto fn = name == u"sin" ? mpfr_sin : name == u"cos" ? mpfr_cos : mpfr_tan;
        status = fn(out.value, input.value, MPFR_RNDN);
    } else if (name == u"tan") {
        status = mpfr_tanu(out.value, input.value, 360, MPFR_RNDN);
        if (quadrant % 2)
            status |= mpfr_si_div(out.value, -1, out.value, MPFR_RNDN);
    } else {
        // cos(x) = sin(x + 90°). Quarter turns cycle through sin, cos, −sin, −cos.
        const int phase = (quadrant + (name == u"cos")) % 4;
        const auto fn = phase % 2 ? mpfr_cosu : mpfr_sinu;
        status = fn(out.value, input.value, 360, MPFR_RNDN);
        if (phase >= 2)
            mpfr_neg(out.value, out.value, MPFR_RNDN);
    }
    approximate |= rounded || status != 0;
    return out.fraction();
}

mpq_class function(QStringView name, const mpq_class &value, bool degrees, bool &approximate)
{
    if (name == u"abs")
        return abs(value);
    if (name == u"sin" || name == u"cos" || name == u"tan")
        return trig(name, value, degrees, approximate);

    // Preserve small offsets before converting a logarithm's input. Only
    // inverse sine and cosine need extra bits close to their endpoints.
    const bool logOffset = (name == u"log" || name == u"ln") && value >= mpq_class(1, 2) && value <= 2;
    int extraBits = 0;
    if ((name == u"asin" || name == u"acos") && abs(value) >= mpq_class(1, 2)) {
        // The inverse functions lose up to half their input bits near ±1.
        // Only acos near +1 also has a vanishing result.
        const int bits = int(mpz_sizeinbase(value.get_den_mpz_t(), 2));
        extraBits = name == u"acos" && value > 0 ? bits : std::min(bits, 256);
    }
    Real input(256 + extraBits), out;
    const bool rounded = logOffset
        ? mpfr_set_q(input.value, mpq_class(value - 1).get_mpq_t(), MPFR_RNDN) != 0
        : mpfr_set_q(input.value, value.get_mpq_t(), MPFR_RNDN) != 0;
    int status;
    if (name == u"sqrt" || name == u"cbrt") {
        const bool square = name == u"sqrt";
        if (square && value < 0)
            fail("A square root needs a nonnegative number.");
        if (const auto result = exactRoot(value, square ? 2 : 3))
            return *result;
        status = square ? mpfr_sqrt(out.value, input.value, MPFR_RNDN)
                        : mpfr_cbrt(out.value, input.value, MPFR_RNDN);
    } else if (name == u"log" || name == u"ln") {
        if (value <= 0)
            fail("A logarithm needs a positive number.");
        const auto fn = name == u"log" ? (logOffset ? mpfr_log10p1 : mpfr_log10)
                                       : (logOffset ? mpfr_log1p : mpfr_log);
        status = fn(out.value, input.value, MPFR_RNDN);
    } else if (name == u"exp") {
        if (abs(value) > 20000)
            tooLarge();
        status = mpfr_exp(out.value, input.value, MPFR_RNDN);
    } else if (name == u"asin" || name == u"acos" || name == u"atan") {
        if (name != u"atan" && abs(value) > 1)
            fail("Inverse sine and cosine need a number between −1 and 1.");
        if (degrees) {
            const auto fn = name == u"asin" ? mpfr_asinu : name == u"acos" ? mpfr_acosu : mpfr_atanu;
            status = fn(out.value, input.value, 360, MPFR_RNDN);
        } else {
            const auto fn = name == u"asin" ? mpfr_asin : name == u"acos" ? mpfr_acos : mpfr_atan;
            status = fn(out.value, input.value, MPFR_RNDN);
        }
    } else {
        fail("Unknown calculator function.");
    }
    approximate |= rounded || status != 0;
    return out.fraction();
}

struct Term {
    mpq_class value;
    bool percent = false;
};

class Parser
{
public:
    Parser(QStringView text, bool degrees) : text_(text), degrees_(degrees) {}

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
        QStringView name;
        if (take(u'π')) {
            name = u"pi";
        } else if (take(u'√')) {
            name = u"sqrt";
        } else if (take(u'∛')) {
            name = u"cbrt";
        } else {
            qsizetype i = 0;
            while (i < text_.size() && text_[i] >= 'a' && text_[i] <= 'z')
                ++i;
            name = text_.first(i);
            text_.slice(i);
        }
        if (name == u"pi") {
            approximate_ = true;
            return {pi()};
        }
        if (name == u"e")
            return {function(u"exp", 1, degrees_, approximate_)};
        if (take('(')) {
            auto result = sum(depth + 1);
            if (!take(')'))
                fail("Check the closing parenthesis.");
            if (!name.isEmpty())
                return {function(name, result.value, degrees_, approximate_)};
            return result;
        }
        if (!name.isEmpty())
            fail("Put the function argument in parentheses.");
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
        if (take('!'))
            result = {factorial(result.value)};
        if (take('%')) {
            result.value /= 100;
            result.percent = true;
            checkSize(result.value);
        }
        if (take('^'))
            return {power(result.value, unary(depth + 1).value, approximate_)};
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
    bool degrees_;
    bool approximate_ = false;
};

} // namespace

Result evaluate(const QString &expression, int precision, bool degrees)
{
    try {
        return Parser(expression, degrees).run(std::clamp(precision, 1, 50));
    } catch (const QString &message) {
        return {{}, message};
    }
}

} // namespace HyprShelld::Calculator
