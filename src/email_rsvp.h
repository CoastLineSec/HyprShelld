#pragma once

#include "email_identity.h"
#include "email_recipients.h"

#include <QByteArray>
#include <QDateTime>
#include <QTimeZone>
#include <QUuid>

namespace HyprShelld::EmailRsvp {

inline constexpr qsizetype maximumBytes = 4096;
inline constexpr QStringView fileName = u"hyprshelld-rsvp.ics";

// User-selected files receive random IDs. Only the reply action assigns
// this content-bound ID, so a filename alone cannot select scheduling MIME.
inline QString attachmentId(const QByteArray &data)
{
    if (data.isEmpty() || data.size() > maximumBytes)
        return {};
    return QUuid::createUuidV5(QUuid(u"141cf34a-23a6-4f9f-a232-7c2b61e46061"), data)
        .toString(QUuid::WithoutBraces);
}

inline bool validMailbox(QStringView address)
{
    return EmailIdentity::validAddress(address) && !address.contains(u'?')
        && !address.contains(u'%') && !address.contains(u'#');
}

inline QByteArray encode(const QString &uid, int sequence, const QString &organizer,
                         const QString &attendee, const QString &decision, const QDateTime &stamp)
{
    if (uid.trimmed().isEmpty() || !EmailIdentity::safeText(uid, 512) || sequence < 0
        || !validMailbox(organizer) || !validMailbox(attendee)
        || organizer.compare(attendee, Qt::CaseInsensitive) == 0
        || (decision != u"ACCEPTED" && decision != u"TENTATIVE" && decision != u"DECLINED")
        || !stamp.isValid() || stamp.toUTC().date().year() < 1900 || stamp.toUTC().date().year() > 9999)
        return {};

    QByteArray data("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//HyprShelld//Email//EN\r\n"
                    "METHOD:REPLY\r\nBEGIN:VEVENT\r\n");
    const auto append = [&](const QByteArray &line) {
        // 75 octets including the continuation space. Never split a UTF-8 character.
        for (qsizetype offset = 0; offset < line.size();) {
            const qsizetype room = offset ? 74 : 75;
            auto end = qMin(line.size(), offset + room);
            while (end < line.size() && (line[end] & 0xc0) == 0x80)
                --end;
            if (offset)
                data += ' ';
            data.append(line.constData() + offset, end - offset);
            data += "\r\n";
            offset = end;
        }
    };
    auto text = uid.toUtf8();
    text.replace("\\", "\\\\").replace(";", "\\;").replace(",", "\\,");
    append("UID:" + text);
    append("DTSTAMP:" + stamp.toUTC().toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'")).toLatin1());
    append("SEQUENCE:" + QByteArray::number(sequence));
    append("ORGANIZER:mailto:" + organizer.toLatin1());
    append("ATTENDEE;PARTSTAT=" + decision.toLatin1() + ":mailto:" + attendee.toLatin1());
    data += "END:VEVENT\r\nEND:VCALENDAR\r\n";
    return data;
}

// Reconstruct exactly what the reply action would generate for this reviewed
// envelope. This also rejects extra properties, parameters, components, or
// attendees, including ones hidden in folded content lines.
inline bool matches(const QByteArray &data, const QString &from, const QString &to,
                    const QString &cc, const QString &bcc)
{
    if (data.isEmpty() || data.size() > maximumBytes || !data.isValidUtf8()
        || !cc.trimmed().isEmpty() || !bcc.trimmed().isEmpty())
        return false;
    const auto organizer = EmailRecipients::mailbox(to).address;
    auto unfolded = data;
    unfolded.replace("\r\n ", "").replace("\r\n", "\n");
    const auto lines = unfolded.split('\n');
    if (lines.size() != 13 || !lines[5].startsWith("UID:") || !lines[6].startsWith("DTSTAMP:")
        || !lines[7].startsWith("SEQUENCE:") || !lines[9].startsWith("ATTENDEE;PARTSTAT="))
        return false;
    const auto text = QString::fromUtf8(lines[5]);
    QString uid;
    for (qsizetype i = 4; i < text.size(); ++i) {
        if (text[i] == u'\\' && ++i == text.size())
            return false;
        uid += text[i];
    }
    const auto stamp = QString::fromLatin1(lines[6].mid(8));
    const QDateTime date(QDate::fromString(stamp.left(8), QStringLiteral("yyyyMMdd")),
                         QTime::fromString(stamp.mid(9, 6), QStringLiteral("HHmmss")), QTimeZone::UTC);
    bool valid = false;
    const auto sequence = lines[7].mid(9).toInt(&valid);
    const auto decision = QString::fromLatin1(lines[9]).section(u':', 0, 0).section(u'=', 1);
    return valid && data == encode(uid, sequence, organizer, from, decision, date);
}

} // namespace HyprShelld::EmailRsvp
