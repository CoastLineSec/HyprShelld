#include "outbound_message.h"
#include "email_attachment.h"
#include "email_identity.h"
#include "email_mime.h"
#include "email_recipients.h"
#include "email_rsvp.h"
#include "email_storage.h"
#include "email_thread.h"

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

bool validReplyAttachments(const LocalDraft &draft) {
  if (!draft.attachments)
    return true;
  for (const auto &file : *draft.attachments) {
    if (file.name == EmailRsvp::fileName)
      return draft.attachmentCount == 1 && draft.attachments->size() == 1 &&
             file.data && !file.id.isEmpty() && file.id == EmailRsvp::attachmentId(*file.data) &&
             EmailRsvp::matches(*file.data, draft.identityAddress, draft.to, draft.cc, draft.bcc);
  }
  return true;
}

std::optional<OutboundMessage> prepareMessage(const LocalDraft &draft,
                                              QStringView outboxId,
                                              qint64 createdUtcMs) {
  const auto id = QUuid::fromString(outboxId);
  if (id.isNull() || id.toString(QUuid::WithoutBraces) != outboxId ||
      createdUtcMs <= 0 ||
      !EmailIdentity::validAddress(draft.identityAddress) ||
      !EmailRecipients::validate(draft.to, draft.cc, draft.bcc).isEmpty() ||
      !validReplyAttachments(draft) ||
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
  if (!appendEnvelope(result, draft.to))
    return std::nullopt;
  result.toCount = result.recipients.size();
  if (!appendEnvelope(result, draft.cc))
    return std::nullopt;
  const auto visible = result.recipients.size();
  if (!appendEnvelope(result, draft.bcc))
    return std::nullopt;
  result.blindCount = result.recipients.size() - visible;
  result.inReplyTo = draft.inReplyTo;
  result.references = draft.references;
  result.subject = draft.subject;

  EmailMime::Content content{.to = draft.to,
                             .cc = draft.cc,
                             .subject = draft.subject,
                             .plainBody = draft.plainBody,
                             .inReplyTo = draft.inReplyTo,
                             .references = draft.references,
                             .formatting = draft.formatting};
  if (draft.attachments) {
    for (const auto &file : *draft.attachments) {
      if (!file.data)
        return std::nullopt;
      if (file.name == EmailRsvp::fileName)
        content.calendarReply = *file.data;
      else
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
  const auto prefix = result.mime;
  if (!EmailMime::appendContent(result.mime, content, boundary))
    return std::nullopt;
  // Graph excludes inline parts from hasAttachments. Keep the calendar
  // alternative in the MIME upload even for a formatted response.
  result.hasAttachments = !content.attachments.isEmpty();
  // Leave room for base64 expansion and the private recipient field in
  // Graph's 4 MiB request. Larger files use attachment requests.
  constexpr qsizetype inlineLimit = 3 * 1024 * 1024 - 64 * 1024;
  if (result.hasAttachments && result.mime.size() > inlineLimit) {
    result.files.swap(content.attachments);
    result.detachedMime = prefix;
    if (!EmailMime::appendContent(result.detachedMime, content, boundary))
      return std::nullopt;
  }
  return result;
}

bool validSubmissionHeaders(const OutboundMessage &message, bool detached) {
  const auto &mime = detached ? message.detachedMime : message.mime;
  return !message.recipients.isEmpty() && message.blindCount >= 0 &&
         message.blindCount <= message.recipients.size() &&
         EmailThread::valid(message.inReplyTo, message.references) &&
         validSentHeaders(mime, message.messageId, message.sender);
}

bool validSentHeaders(const QByteArray &mime, const QString &messageId,
                      const QString &sender) {
  if (mime.isEmpty() || mime.size() > EmailMime::maxBytes ||
      !EmailIdentity::validAddress(sender) || !EmailThread::validId(messageId))
    return false;

  const auto end = mime.indexOf("\r\n\r\n");
  if (end <= 0)
    return false;
  // Require the same single sender and recovery key as the canonical
  // encoder. The API reads these from the upload itself.
  bool from = false;
  bool id = false;
  for (const auto &line : mime.first(end).split('\n')) {
    const auto name = line.left(line.indexOf(':')).trimmed().toLower();
    if (name == "bcc" || name == "resent-bcc")
      return false;
    if (name == "from") {
      if (from || line.trimmed() != "From: " + sender.toLatin1())
        return false;
      from = true;
    }
    if (name == "message-id") {
      if (id || line.trimmed() != "Message-ID: " + messageId.toLatin1())
        return false;
      id = true;
    }
  }
  return from && id;
}

std::optional<QByteArray> privateSubmissionMime(const OutboundMessage &message,
                                                 bool detached) {
  // This copy may contain blind addresses. Never cache or export it.
  const auto &mime = detached ? message.detachedMime : message.mime;
  constexpr qsizetype limit = 35 * 1024 * 1024;
  if (!validSubmissionHeaders(message, detached))
    return std::nullopt;
  const auto end = mime.indexOf("\r\n\r\n");
  QByteArray blind;
  QSet<QString> seen;
  for (qsizetype i = 0; i < message.recipients.size(); ++i) {
    const auto &address = message.recipients.at(i);
    const auto item = EmailRecipients::mailbox(address);
    if (item.key.isEmpty() || item.address != address || seen.contains(item.key) ||
        address.toUtf8().size() > 254)
      return std::nullopt;
    seen.insert(item.key);
    if (i >= message.recipients.size() - message.blindCount) {
      blind += blind.isEmpty() ? "\r\nBcc: " : ",\r\n ";
      blind += address.toUtf8();
    }
  }
  if (mime.size() + blind.size() > limit)
    return std::nullopt;
  if (blind.isEmpty())
    return mime;
  auto upload = mime;
  upload.insert(end, blind);
  return upload;
}

} // namespace HyprShelld::Emaild
