#include "mail_event.h"
#include "mail_event_history.h"
#include "first_party_application_gate.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QTimeZone>

namespace HyprShelld {
namespace {
using namespace Qt::StringLiterals;

QDateTime instant(const QVariantMap &event, const QString &which)
{
    const auto day = QDate::fromString(event.value(which + u"Date").toString(), Qt::ISODate);
    const auto time = QTime::fromString(event.value(which + u"Time").toString(), u"HH:mm"_s);
    const QTimeZone zone(event.value(u"timeZone"_s).toString().toUtf8());
    return QDateTime(day, time, zone, QDateTime::TransitionResolution::Reject);
}

QByteArray contentLine(const QByteArray &name, QString text)
{
    text.replace(u"\\"_s, u"\\\\"_s).replace(u","_s, u"\\,"_s).replace(u";"_s, u"\\;"_s);
    const auto bytes = name + ':' + text.toUtf8();
    QByteArray line;
    for (qsizetype pos = 0; pos < bytes.size();) {
        auto end = qMin(bytes.size(), pos + (pos ? 74 : 75));
        while (end < bytes.size() && (bytes[end] & 0xc0) == 0x80)
            --end;
        if (pos)
            line += ' ';
        line += bytes.sliced(pos, end - pos) + "\r\n";
        pos = end;
    }
    return line;
}
}

bool validMailEvent(const QVariantMap &proposal)
{
    auto event = proposal;
    if (!validMailKey(event.value(u"mailKey"_s).toString()))
        return false;
    if (event.contains(u"mailRevision"_s)) {
        const auto revision = event.take(u"mailRevision"_s).toString();
        if (QString::number(revision.toLongLong()) != revision || revision.toLongLong() < 0)
            return false;
    }
    if (event.contains(u"action"_s)) {
        const auto action = event.take(u"action"_s).toString();
        const auto sequence = event.take(u"sequence"_s);
        if ((sequence.typeId() != QMetaType::Int && sequence.typeId() != QMetaType::LongLong)
            || sequence.toLongLong() < 0 || sequence.toLongLong() > 2147483647)
            return false;
        if (action == u"cancel") {
            const auto uid = event.value(u"invitationUid"_s);
            return event.size() == 2 && uid.typeId() == QMetaType::QString && uid.toString().size() <= 512
                && !uid.toString().contains(QRegularExpression(u"[\\p{Cc}\\p{Cf}]"_s));
        }
        if (action != u"update")
            return false;
    }
    static const QRegularExpression unsafe(u"[\\p{Cc}\\p{Zl}\\p{Zp}\\x{202a}-\\x{202e}\\x{2066}-\\x{2069}]"_s);
    if (event.size() != 11 || event.value(u"allDay"_s).typeId() != QMetaType::Bool
        || event.value(u"estimatedEnd"_s).typeId() != QMetaType::Bool)
        return false;
    for (const auto &name : {u"title"_s, u"location"_s, u"timeZone"_s, u"startDate"_s, u"endDate"_s,
                             u"startTime"_s, u"endTime"_s, u"mailKey"_s, u"invitationUid"_s}) {
        const auto field = event.value(name);
        const auto text = field.toString();
        if (field.typeId() != QMetaType::QString || text.size() > 512 || unsafe.match(text).hasMatch())
            return false;
    }
    if (event.value(u"title"_s).toString().trimmed().isEmpty())
        return false;
    for (const auto &which : {u"start"_s, u"end"_s}) {
        const auto time = event.value(which + u"Time").toString();
        if (!isCalendardDate(event.value(which + u"Date").toString())
            || !QTime::fromString(time, u"HH:mm"_s).isValid() || time.size() != 5)
            return false;
    }
    const auto zone = event.value(u"timeZone"_s).toString().toUtf8();
    if (zone != "UTC" && !QTimeZone::availableTimeZoneIds().contains(zone))
        return false;
    if (event.value(u"allDay"_s).toBool()) {
        const auto last = event.value(u"endDate"_s).toString();
        return last >= event.value(u"startDate"_s).toString() && last < u"9999-12-31";
    }
    const auto start = instant(event, u"start"_s);
    const auto end = instant(event, u"end"_s);
    return start.isValid() && end.isValid() && end > start;
}

QByteArray personalCalendarFile(const QVariantMap &event)
{
    if (!validMailEvent(event) || event.contains(u"action"_s))
        return {};
    QByteArray result("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//HyprShelld//Email//EN\r\nBEGIN:VEVENT\r\n");
    result += contentLine("UID", u"hs-mail-"_s + event.value(u"mailKey"_s).toString());
    const auto utc = [](QDateTime time) { return time.toUTC().toString(u"yyyyMMdd'T'HHmmss'Z'"_s).toLatin1(); };
    result += "DTSTAMP:" + utc(QDateTime::currentDateTimeUtc()) + "\r\n";
    if (event.value(u"allDay"_s).toBool()) {
        const auto first = QDate::fromString(event.value(u"startDate"_s).toString(), Qt::ISODate);
        const auto last = QDate::fromString(event.value(u"endDate"_s).toString(), Qt::ISODate);
        result += "DTSTART;VALUE=DATE:" + first.toString(u"yyyyMMdd"_s).toLatin1() + "\r\n";
        result += "DTEND;VALUE=DATE:" + last.addDays(1).toString(u"yyyyMMdd"_s).toLatin1() + "\r\n";
    } else {
        result += "DTSTART:" + utc(instant(event, u"start"_s)) + "\r\n";
        result += "DTEND:" + utc(instant(event, u"end"_s)) + "\r\n";
    }
    result += contentLine("SUMMARY", event.value(u"title"_s).toString());
    if (!event.value(u"location"_s).toString().isEmpty())
        result += contentLine("LOCATION", event.value(u"location"_s).toString());
    return result + "END:VEVENT\r\nEND:VCALENDAR\r\n";
}
} // namespace HyprShelld
