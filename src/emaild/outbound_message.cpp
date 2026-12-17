#include "outbound_message.h"
#include "email_attachment.h"
#include "email_identity.h"
#include "email_mime.h"
#include "email_recipients.h"
#include "email_storage.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QTimeZone>
#include <QUuid>

namespace HyprShelld::Emaild {
namespace {

bool appendEnvelope(OutboundMessage &message, QStringView field) {
  if (field.size() > 4096 || field.contains(u'\r') || field.contains(u'\n'))
    return false;
  if (field.trimmed().isEmpty())
    return true;
  return EmailRecipients::visitMailboxes(
      field, [&](const EmailRecipients::Mailbox &recipient) {
        const auto bytes = recipient.address.toUtf8();
        // The composer measures characters. SMTP limits paths in octets.
        if (recipient.key.isEmpty() || bytes.size() > 254 ||
            bytes.lastIndexOf('@') > 64)
          return false;
        if (bytes.size() != recipient.address.size())
          message.requiresSmtpUtf8 = true;
        message.recipients.append(recipient.address);
        return true;
      });
}

} // namespace

std::optional<OutboundMessage> prepareMessage(const LocalDraft &draft,
                                              QStringView outboxId,
                                              qint64 createdUtcMs) {
  const auto id = QUuid::fromString(outboxId);
  if (id.isNull() || id.toString(QUuid::WithoutBraces) != outboxId ||
      createdUtcMs <= 0 ||
      !EmailIdentity::validAddress(draft.identityAddress) ||
      !EmailRecipients::validate(draft.to, draft.cc, draft.bcc).isEmpty() ||
      draft.attachmentCount > EmailAttachment::maxFiles ||
      draft.attachmentCount !=
          (draft.attachments ? draft.attachments->size() : 0))
    return std::nullopt;
  const auto date =
      QDateTime::fromMSecsSinceEpoch(createdUtcMs, QTimeZone::UTC);
  if (!date.isValid() || date.date().year() > 9999)
    return std::nullopt;

  OutboundMessage result;
  result.sender = draft.identityAddress;
  if (!appendEnvelope(result, draft.to) || !appendEnvelope(result, draft.cc) ||
      !appendEnvelope(result, draft.bcc))
    return std::nullopt;

  EmailMime::Content content{.to = draft.to,
                             .cc = draft.cc,
                             .subject = draft.subject,
                             .plainBody = draft.plainBody,
                             .inReplyTo = draft.inReplyTo,
                             .references = draft.references};
  if (draft.attachments) {
    for (const auto &file : *draft.attachments) {
      if (!file.data)
        return std::nullopt;
      content.attachments.append({file.name, *file.data});
    }
  }

  // Derive stable, opaque wire identifiers from this queue entry. A retry
  // reproduces the same bytes without exposing the local database key.
  const auto domain = result.sender.section(u'@', 1).toLatin1();
  const auto digest = QCryptographicHash::hash(id.toRfc4122() + domain,
                                               QCryptographicHash::Sha256)
                          .toHex();
  const auto boundary = "=_email_" + digest.right(32);
  const auto messageId = '<' + digest.left(32) + '@' + domain + '>';
  result.messageId = QString::fromLatin1(messageId);
  result.mime = "Date: " + date.toString(Qt::RFC2822Date).toLatin1() + "\r\n";
  result.mime += "Message-ID: " + messageId + "\r\n";
  result.mime += "From: " + result.sender.toLatin1() + "\r\n";
  if (draft.to.trimmed().isEmpty() && draft.cc.trimmed().isEmpty())
    result.mime += "To: undisclosed-recipients:;\r\n";
  if (!EmailMime::appendContent(result.mime, content, boundary))
    return std::nullopt;
  return result;
}

} // namespace HyprShelld::Emaild
