#include "reply_message.h"
#include "email_recipients.h"
#include "email_thread.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace HyprShelld::ReplyMessage {
namespace {

using namespace Qt::StringLiterals;

QString tr(const char *text)
{
    return QCoreApplication::translate("ReplyMessage", text);
}

using EmailRecipients::mailbox;
using EmailRecipients::Mailbox;
using EmailRecipients::Mailboxes;

Mailboxes mailboxes(const QStringList &headers)
{
    Mailboxes result;
    for (const auto &header : headers) {
        const QStringView text(header);
        if (text.size() > 8192 || text.contains(u'\r') || text.contains(u'\n'))
            continue;
        EmailRecipients::visitMailboxes(text, [&](const Mailbox &item) {
            if (!item.key.isEmpty())
                result.append(item);
            return true;
        });
    }
    return result;
}

QString joined(const Mailboxes &items)
{
    QStringList values;
    for (const auto &item : items)
        values.append(item.text);
    auto text = values.join(u", "_s);
    if (text.size() <= 4096)
        return text;
    // Preserve every recipient before sacrificing space for display names.
    values.clear();
    for (const auto &item : items)
        values.append(item.address);
    return values.join(u',');
}

QString shortened(const QString &text, qsizetype limit)
{
    if (text.size() <= limit)
        return text;
    auto remaining = limit - 1;
    if (text[remaining - 1].isHighSurrogate())
        --remaining;
    return text.left(remaining) + u'…';
}

QString subject(const QString &original, bool forward)
{
    static const QRegularExpression replies(uR"(\A(?:re\s*:\s*)+)"_s, QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression forwards(uR"(\A(?:fwd?\s*:\s*)+)"_s, QRegularExpression::CaseInsensitiveOption);
    auto text = original.trimmed();
    text.remove(forward ? forwards : replies);
    return shortened(((forward ? u"Fwd: "_s : u"Re: "_s) + text).trimmed(), 998);
}

QString quotedBody(const Source &source, bool forward, const Mailboxes &from,
                   const Mailboxes &to, const Mailboxes &cc)
{
    const auto sender = shortened(joined(from), 4096);
    const auto date = source.receivedAtUtcMs > 0
        ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(source.receivedAtUtcMs), QLocale::ShortFormat) : QString{};
    auto text = source.plainBody;
    text.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n');
    QStringList lines;
    if (forward) {
        lines << tr("---------- Forwarded message ----------");
        if (!sender.isEmpty())
            lines << tr("From: %1").arg(sender);
        if (!date.isEmpty())
            lines << tr("Date: %1").arg(date);
        lines << tr("Subject: %1").arg(source.subject);
        if (!to.isEmpty())
            lines << tr("To: %1").arg(joined(to));
        if (!cc.isEmpty())
            lines << tr("Cc: %1").arg(joined(cc));
        lines << QString{} << text;
    } else {
        if (sender.isEmpty())
            lines << tr("Original message");
        else if (date.isEmpty())
            lines << tr("%1 wrote:").arg(sender);
        else
            lines << tr("On %1, %2 wrote:").arg(date, sender);
        if (!text.isEmpty())
            lines << (u"> "_s + text.replace(u"\n"_s, u"\n> "_s));
    }
    const auto body = u"\n\n"_s + lines.join(u'\n');
    // In a message consisting mostly of newlines, quote markers alone can
    // exhaust the draft budget. Always leave space to write a response.
    constexpr auto budget = 1024 * 1024 - 8192;
    return body.size() <= budget ? body : shortened(body, budget) + u'\n' + tr("[Quoted message shortened]");
}

QString messageId(QStringView value)
{
    if (value.size() > 997 || value.contains(u'\n') || value.contains(u'\r'))
        return {};
    auto id = value.trimmed().toString();
    if (!id.startsWith(u'<'))
        id = u'<' + id + u'>';
    return EmailThread::validId(id) ? id : QString{};
}

QString references(const QStringList &headers, const QString &parent)
{
    if (parent.isEmpty())
        return {};
    QSet<QString> seen{parent};
    QStringList ids;
    qsizetype length = parent.size();
    for (const auto &header : headers) {
        if (header.size() > 8192 || header.contains(u'\n') || header.contains(u'\r'))
            continue;
        for (const auto part : QStringView(header).split(u' ', Qt::SkipEmptyParts)) {
            const auto id = messageId(part);
            if (id.isEmpty() || seen.contains(id))
                continue;
            seen.insert(id);
            ids.append(id);
            length += id.size() + 1;
            // Preserve the root and the newest ancestors of a long thread.
            while (length > 4096)
                length -= ids.takeAt(1).size() + 1;
        }
    }
    ids.append(parent);
    return ids.join(u' ');
}

} // namespace

QStringList contactMailboxes(const Source &source)
{
    QStringList result;
    QSet<QString> seen;
    for (const auto &mailbox : mailboxes(QStringList{source.sender} + source.to + source.cc)) {
        if (seen.contains(mailbox.key))
            continue;
        seen.insert(mailbox.key);
        result.append(mailbox.text.size() <= EmailRecipients::maximumRecipientText ? mailbox.text : mailbox.address);
    }
    return result;
}

QString matchingAddress(const Source &source, const QStringList &addresses)
{
    QSet<QString> known;
    for (const auto &address : addresses)
        known.insert(address.toLower());
    // A sent copy identifies our address by From. For incoming mail, a
    // direct recipient takes precedence over copied recipients. Ambiguous
    // matches leave the choice with the account default.
    const auto matches = [&](const QStringList &headers) {
        QSet<QString> found;
        for (const auto &item : mailboxes(headers))
            if (known.contains(item.key))
                found.insert(item.key);
        return found;
    };
    auto found = source.sent ? matches({source.sender}) : matches(source.to);
    if (found.isEmpty() && !source.sent)
        found = matches(source.cc);
    return found.size() == 1 ? *found.cbegin() : QString{};
}

Result build(const QString &operation, const Source &source, const QStringList &ownAddresses)
{
    const bool forward = operation == u"forward";
    const bool all = operation == u"replyAll";
    if (!forward && !all && operation != u"reply")
        return {{}, tr("Choose Reply, Reply All or Forward.")};
    static const QRegularExpression badHeader(uR"([\p{Cc}\p{Zl}\p{Zp}])"_s);
    static const QRegularExpression badBody(uR"([\x00-\x08\x0b\x0c\x0e-\x1f\x7f-\x9f])"_s);
    if (source.subject.size() > 8192 || !source.subject.isValidUtf16() || badHeader.match(source.subject).hasMatch()
        || source.plainBody.size() > 1024 * 1024 || !source.plainBody.isValidUtf16() || badBody.match(source.plainBody).hasMatch()
        || source.to.size() > 256 || source.cc.size() > 256 || source.replyTo.size() > 256 || source.references.size() > 256)
        return {{}, tr("This message cannot be copied to a draft.")};

    const bool missingTo = source.to.contains(EmailThread::omittedRecipients);
    if (all && (missingTo || source.cc.contains(EmailThread::omittedRecipients)
                || source.replyTo.contains(EmailThread::omittedRecipients)))
        return {{}, tr("Some recipients could not be read. Use Reply and add recipients yourself.")};

    const auto from = mailboxes({source.sender});
    const auto visibleTo = mailboxes(source.to);
    const auto visibleCc = mailboxes(source.cc);
    Mailboxes to, cc;
    if (!forward) {
        QSet<QString> own;
        for (const auto &identity : ownAddresses) {
            const auto key = mailbox(identity).key;
            if (!key.isEmpty())
                own.insert(key);
        }
        auto seen = own;
        const auto append = [&](Mailboxes &target, const Mailboxes &input, bool firstOnly = false) {
            for (const auto &item : input) {
                if (seen.contains(item.key))
                    continue;
                seen.insert(item.key);
                target.append(item);
                if (firstOnly)
                    break;
            }
        };
        const bool sent = source.sent || (!from.isEmpty() && std::ranges::all_of(from,
            [&](const Mailbox &item) { return own.contains(item.key); }));
        if (sent) {
            append(to, visibleTo, !all);
            if (to.isEmpty() && !missingTo)
                append(to, visibleCc, true);
        } else {
            append(to, source.replyTo.isEmpty() ? from : mailboxes(source.replyTo));
            // If the author supplied an unusable reply address, let the user
            // choose. Do not address the reply to bystanders alone.
            if (all && !to.isEmpty())
                append(to, visibleTo);
        }
        if (all && !to.isEmpty())
            append(cc, visibleCc);
    }
    auto primary = joined(to);
    if (!all && primary.size() > 4096)
        primary.clear();
    const auto copies = joined(cc);
    if (primary.size() > 4096 || copies.size() > 4096)
        return {{}, tr("There are too many recipients for this draft.")};
    const auto parent = forward ? QString{} : messageId(source.messageId);
    return {{{u"to"_s, primary}, {u"cc"_s, copies}, {u"bcc"_s, QString{}},
             {u"subject"_s, subject(source.subject, forward)},
             {u"plainBody"_s, quotedBody(source, forward, from, visibleTo, visibleCc)},
             {u"inReplyTo"_s, parent}, {u"references"_s, references(source.references, parent)}}, {}};
}

} // namespace HyprShelld::ReplyMessage
