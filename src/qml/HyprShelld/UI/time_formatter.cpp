#include "time_formatter.h"

#include "config/time_preferences.h"

#include <QCoreApplication>
#include <QEvent>
#include <QTimeZone>
#include <QVariantMap>

#include <algorithm>
#include <limits>

namespace HyprShelld {
namespace {

enum class Field { Literal, Hour, Minute, Second, Period, Zone, Fraction };
struct Part {
    Field field;
    QString text;
};

QList<Part> parts(const QString &pattern)
{
    QList<Part> result;
    QString literal;
    auto flush = [&] {
        if (!literal.isEmpty()) {
            result.append({Field::Literal, literal});
            literal.clear();
        }
    };
    bool quoted = false;
    for (qsizetype i = 0; i < pattern.size();) {
        const auto c = pattern[i];
        if (c == QLatin1Char('\'')) {
            if (i + 1 < pattern.size() && pattern[i + 1] == c) {
                literal += c;
                i += 2;
            } else {
                quoted = !quoted;
                ++i;
            }
            continue;
        }
        if (quoted) {
            literal += c;
            ++i;
            continue;
        }
        Field field = Field::Literal;
        if (c == QLatin1Char('h') || c == QLatin1Char('H'))
            field = Field::Hour;
        else if (c == QLatin1Char('m'))
            field = Field::Minute;
        else if (c == QLatin1Char('s'))
            field = Field::Second;
        else if (c == QLatin1Char('A') || c == QLatin1Char('a'))
            field = Field::Period;
        else if (c == QLatin1Char('t'))
            field = Field::Zone;
        else if (c == QLatin1Char('z'))
            field = Field::Fraction;
        if (field == Field::Literal) {
            literal += c;
            ++i;
            continue;
        }
        flush();
        qsizetype end = i + 1;
        if (field == Field::Period) {
            if (end < pattern.size() && (pattern[end] == QLatin1Char('p')
                                        || pattern[end] == QLatin1Char('P')))
                ++end;
        } else {
            while (end < pattern.size() && pattern[end] == c)
                ++end;
        }
        result.append({field, pattern.mid(i, end - i)});
        i = end;
    }
    flush();
    return result;
}

bool prefixPeriod(const QLocale &locale)
{
    for (const auto format : {QLocale::ShortFormat, QLocale::LongFormat}) {
        bool sawHour = false;
        for (const auto &part : parts(locale.timeFormat(format))) {
            if (part.field == Field::Hour)
                sawHour = true;
            if (part.field == Field::Period)
                return !sawHour;
        }
    }
    // These locales normally publish a 24-hour pattern, but place a day
    // period before the hour when the user explicitly selects twelve hours.
    return locale.language() == QLocale::Japanese
        || locale.language() == QLocale::Chinese
        || locale.language() == QLocale::Korean
        || locale.language() == QLocale::Hungarian;
}

QString number(const QLocale &locale, int value, int width)
{
    QLocale digits(locale);
    digits.setNumberOptions(digits.numberOptions() | QLocale::OmitGroupSeparator);
    QString text = digits.toString(value);
    const auto count = text.toUcs4().size();
    if (value >= 0 && count < width)
        text.prepend(digits.zeroDigit().repeated(width - count));
    return text;
}

} // namespace

TimeFormatter::TimeFormatter(QObject *parent)
    : QObject(parent), hourCycle_(TimePreferences::systemHourCycle())
{
    if (auto *application = QCoreApplication::instance())
        application->installEventFilter(this);
}

QLocale TimeFormatter::locale() const
{
    return localeName_.isEmpty() ? QLocale::system() : QLocale(localeName_);
}

QString TimeFormatter::canonicalLocaleName() const
{
    if (localeName_.isEmpty())
        return {};
    return locale().language() == QLocale::C ? QStringLiteral("C")
                                           : locale().bcp47Name();
}

QStringList TimeFormatter::dayPeriods() const
{
    const auto current = locale();
    return {current.amText(), current.pmText()};
}

bool TimeFormatter::periodBeforeHour() const
{
    return prefixPeriod(locale());
}

QString TimeFormatter::timeSeparator() const
{
    bool sawHour = false;
    QString separator;
    for (const auto &part : parts(locale().timeFormat(QLocale::ShortFormat))) {
        if (part.field == Field::Hour)
            sawHour = true;
        else if (sawHour && part.field == Field::Minute)
            return separator;
        else if (sawHour && part.field == Field::Literal)
            separator += part.text;
    }
    return QStringLiteral(":");
}

QVariantList TimeFormatter::localeOptions() const
{
    static const QVariantList choices = [] {
        QVariantList result;
        result.append(QVariantMap{{QStringLiteral("value"), QString()},
                                  {QStringLiteral("label"), tr("Follow system")}});
        for (const auto &name : TimePreferences::supportedLocaleNames()) {
            const QLocale current(name);
            QString label = current.nativeLanguageName();
            if (label.isEmpty())
                label = QLocale::languageToString(current.language());
            const auto territory = current.nativeTerritoryName();
            if (!territory.isEmpty())
                label += QStringLiteral(" — ") + territory;
            label += QStringLiteral(" (") + name + QLatin1Char(')');
            result.append(QVariantMap{{QStringLiteral("value"), name},
                                      {QStringLiteral("label"), label}});
        }
        return result;
    }();
    return choices;
}

void TimeFormatter::setHourCycle(const QString &value)
{
    if (value == hourCycle_ || !TimePreferences::isValidHourCycle(value))
        return;
    hourCycle_ = value;
    invalidate();
}

void TimeFormatter::setLocaleName(const QString &value)
{
    if (value == localeName_ || !TimePreferences::isValidLocale(value))
        return;
    localeName_ = value;
    invalidate();
}

void TimeFormatter::setLeadingZero(bool value)
{
    if (value == leadingZero_)
        return;
    leadingZero_ = value;
    invalidate();
}

void TimeFormatter::setShowPeriod(bool value)
{
    if (value == showPeriod_)
        return;
    showPeriod_ = value;
    invalidate();
}

void TimeFormatter::invalidate()
{
    revision_ = revision_ == std::numeric_limits<int>::max() ? 0 : revision_ + 1;
    emit changed();
}

bool TimeFormatter::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::LocaleChange && localeName_.isEmpty())
        invalidate();
    return QObject::eventFilter(watched, event);
}

QString TimeFormatter::localizedNumber(int value, int width) const
{
    return number(locale(), value, std::clamp(width, 1, 10));
}

QString TimeFormatter::timeText(const QTime &time, bool showSeconds,
                               bool showPeriod) const
{
    if (!time.isValid())
        return {};
    const auto current = locale();
    const bool twelve = hourCycle_ == QStringLiteral("12h");
    const bool periodVisible = twelve && showPeriod;
    const auto format = parts(current.timeFormat(showSeconds ? QLocale::LongFormat
                                                            : QLocale::ShortFormat));
    bool hadPeriod = false;
    QString text;
    bool trimNextLiteral = false;
    for (const auto &part : format) {
        switch (part.field) {
        case Field::Hour: {
            const auto hour = twelve ? (time.hour() + 11) % 12 + 1 : time.hour();
            text += number(current, hour, !twelve || leadingZero_ ? 2 : 1);
            break;
        }
        case Field::Minute:
            text += number(current, time.minute(), 2);
            break;
        case Field::Second:
            if (showSeconds)
                text += number(current, time.second(), 2);
            break;
        case Field::Period:
            hadPeriod = true;
            if (periodVisible) {
                text += time.hour() < 12 ? current.amText() : current.pmText();
                break;
            }
            [[fallthrough]];
        case Field::Zone:
        case Field::Fraction:
            while (!text.isEmpty() && text.back().isSpace())
                text.chop(1);
            trimNextLiteral = true;
            break;
        case Field::Literal: {
            auto literal = part.text;
            if (trimNextLiteral) {
                while (!literal.isEmpty() && literal.front().isSpace())
                    literal.remove(0, 1);
                trimNextLiteral = false;
            }
            text += literal;
            break;
        }
        }
    }
    text = text.trimmed();
    if (periodVisible && !hadPeriod) {
        const auto period = time.hour() < 12 ? current.amText() : current.pmText();
        text = prefixPeriod(current) ? period + QLatin1Char(' ') + text
                                     : text + QLatin1Char(' ') + period;
    }
    return text;
}

QString TimeFormatter::formatTime(const QDateTime &value, bool showSeconds) const
{
    return value.isValid() ? timeText(value.time(), showSeconds, showPeriod_)
                           : QString();
}

QString TimeFormatter::formatAccessibleTime(const QDateTime &value,
                                           bool showSeconds) const
{
    return value.isValid() ? timeText(value.time(), showSeconds, true) : QString();
}

QString TimeFormatter::formatDate(const QDateTime &value, const QString &style,
                                  const QString &customFormat) const
{
    if (!value.isValid())
        return {};
    const auto current = locale();
    if (style == QStringLiteral("custom"))
        return current.toString(value.date(), customFormat);
    return current.toString(value.date(), style == QStringLiteral("long")
        ? QLocale::LongFormat : QLocale::ShortFormat);
}

QString TimeFormatter::stackedDate(const QDateTime &value) const
{
    if (!value.isValid())
        return {};
    const auto current = locale();
    const auto day = number(current, value.date().day(), 2);
    const auto month = number(current, value.date().month(), 2);
    // Qt date formats quote literal letters, which must not determine field order.
    bool quoted = false;
    for (const auto token : current.dateFormat(QLocale::ShortFormat)) {
        if (token == QLatin1Char('\''))
            quoted = !quoted;
        else if (!quoted && token == QLatin1Char('d'))
            return day + QLatin1Char('\n') + month;
        else if (!quoted && token == QLatin1Char('M'))
            break;
    }
    return month + QLatin1Char('\n') + day;
}

QString TimeFormatter::formatMinutes(int minuteOfDay) const
{
    if (minuteOfDay < 0 || minuteOfDay >= 24 * 60)
        return {};
    return timeText(QTime(minuteOfDay / 60, minuteOfDay % 60), false, showPeriod_);
}

QString TimeFormatter::formatTimeZone(const QString &id, const QDateTime &instant) const
{
    if (id.isEmpty() || id.size() > 128 || !QTimeZone::isTimeZoneIdAvailable(id.toUtf8()))
        return {};
    const QTimeZone zone(id.toUtf8());
    return instant.isValid() ? zone.displayName(instant, QTimeZone::LongName, locale())
                             : zone.displayName(QTimeZone::GenericTime, QTimeZone::LongName, locale());
}

QString TimeFormatter::formatDateTime(const QDateTime &value, bool showSeconds,
                                      bool includeZone) const
{
    if (!value.isValid())
        return {};
    QString result = locale().toString(value.date(), QLocale::ShortFormat)
        + QLatin1Char(' ') + timeText(value.time(), showSeconds, showPeriod_);
    if (includeZone)
        result += QLatin1Char(' ') + value.timeZoneAbbreviation();
    return result;
}

} // namespace HyprShelld
