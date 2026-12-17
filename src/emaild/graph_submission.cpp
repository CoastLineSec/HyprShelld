#include "graph_submission.h"

#include "email_attachment.h"
#include "email_recipients.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

namespace HyprShelld::Emaild::GraphSubmission {
using namespace Qt::StringLiterals;

bool validId(QStringView id) {
  // Exchange item IDs may include base64 padding. Never interpret them as paths.
  static const QRegularExpression pattern(uR"(\A[A-Za-z0-9_+-]+={0,2}\z)"_s);
  return id.size() <= 1024 && pattern.matchView(id).hasMatch();
}

namespace {
using Outcome = SubmissionOutcome;
using Response = ApiMailAdapter::Response;

const auto messages = u"https://graph.microsoft.com/v1.0/me/messages"_s;

QString itemUrl(const QString &id) {
  return messages + u'/' + QString::fromLatin1(QUrl::toPercentEncoding(id));
}

QJsonObject object(const Response &reply) {
  return QJsonDocument::fromJson(reply.body).object();
}

Outcome refusal(const Response &reply) {
  // A lost response during draft creation can leave an unsent draft.
  // After /send, only an explicit refusal permits another submission.
  switch (reply.status) {
  case 401:
  case 429:
    return Outcome::TemporaryFailure;
  case 400:
  case 403:
  case 413:
  case 422:
    return Outcome::Rejected;
  default:
    return Outcome::Unknown;
  }
}

bool sameRecipients(const QJsonValue &value, const QStringList &addresses) {
  if ((!value.isArray() && !value.isUndefined() && !value.isNull()) ||
      value.toArray().size() != addresses.size())
    return false;
  QSet<QString> expected;
  for (const auto &address : addresses)
    expected.insert(EmailRecipients::mailbox(address).key);
  for (const auto &row : value.toArray()) {
    const auto address = row[u"emailAddress"][u"address"].toString();
    const auto mailbox = EmailRecipients::mailbox(address);
    if (mailbox.address != address || !expected.remove(mailbox.key))
      return false;
  }
  return expected.isEmpty();
}

bool matchesDraft(const QJsonObject &draft, const OutboundMessage &message,
                  const QString &thread) {
  const auto visible = message.recipients.size() - message.blindCount;
  return draft[u"isDraft"] == QJsonValue(true) &&
         draft[u"subject"].isString() && draft[u"subject"] == message.subject &&
         draft[u"from"][u"emailAddress"][u"address"].toString().compare(
             message.sender, Qt::CaseInsensitive) == 0 &&
         (thread.isEmpty() || draft[u"conversationId"] == thread) &&
         sameRecipients(draft[u"toRecipients"], message.recipients.first(message.toCount)) &&
         sameRecipients(draft[u"ccRecipients"],
                        message.recipients.sliced(message.toCount, visible - message.toCount)) &&
         sameRecipients(draft[u"bccRecipients"], message.recipients.sliced(visible));
}

QString normalizedSubject(QString value) {
  static const QRegularExpression prefix(
      uR"(\A(?:re\s*:\s*)+)"_s, QRegularExpression::CaseInsensitiveOption);
  return value.trimmed().remove(prefix).trimmed();
}

struct Parent {
  QString id;
  QString thread;
};

// Resolve only within the account that will send the reply. Cross-account
// replies still carry the original References and In-Reply-To headers.
std::optional<Parent> parentFor(const OutboundMessage &message, const Exchange &exchange) {
  if (message.inReplyTo.isEmpty())
    return Parent{};
  auto quoted = message.inReplyTo;
  quoted.replace(u"'"_s, u"''"_s);
  const auto filter = QUrl::toPercentEncoding(u"internetMessageId eq '"_s + quoted + u'\'');
  const QUrl url(messages + u"?$top=2&$select=id,internetMessageId,conversationId,subject,isDraft"
                             "&$filter=" + QString::fromLatin1(filter));
  const auto response = exchange({url});
  const auto result = object(response);
  if (response.status != 200 || !result[u"value"].isArray() || result.contains(u"error"_s))
    return {};
  const auto rows = result[u"value"].toArray();
  if (rows.size() != 1 || result.contains(u"@odata.nextLink"_s))
    return Parent{};
  const auto row = rows.first().toObject();
  Parent parent{row[u"id"].toString(), row[u"conversationId"].toString()};
  if (!validId(parent.id) || parent.thread.isEmpty() || parent.thread.size() > 1024 ||
      row[u"isDraft"] != QJsonValue(false) || row[u"internetMessageId"] != message.inReplyTo ||
      !row[u"subject"].isString() ||
      normalizedSubject(row[u"subject"].toString()) != normalizedSubject(message.subject))
    return Parent{};
  return parent;
}

Response attach(const QString &draftUrl, const EmailMime::Attachment &file,
                const Exchange &exchange) {
  const auto size = file.data.size();
  const auto url = draftUrl + u"/attachments";
  if (size < 3 * 1024 * 1024) {
    const QJsonObject item{{"@odata.type", "#microsoft.graph.fileAttachment"},
                           {"name", file.name}, {"contentType", "application/octet-stream"},
                           {"contentBytes", QString::fromLatin1(file.data.toBase64())}};
    const auto result = exchange({QUrl(url), "application/json",
                                  QJsonDocument(item).toJson(QJsonDocument::Compact)});
    if (result.status == 201 && object(result)[u"id"].toString().isEmpty())
      return {};
    return result;
  }

  const QJsonObject item{{"attachmentType", "file"}, {"name", file.name}, {"size", size}};
  const QJsonObject session{{"AttachmentItem", item}};
  const auto response = exchange({QUrl(url + u"/createUploadSession"), "application/json",
                                  QJsonDocument(session).toJson(QJsonDocument::Compact)});
  if (response.status != 201)
    return response;
  // Graph returns a preauthorized URL. Never forward the account bearer
  // token to it, follow redirects, store it, or include it in diagnostics.
  const auto target = object(response)[u"uploadUrl"].toString();
  if (target.isEmpty() || target.size() > 16384)
    return {};
  const QUrl upload(target, QUrl::StrictMode);
  if (!upload.isValid() || upload.scheme() != u"https" ||
      upload.authority() != u"outlook.office.com" || upload.hasFragment() ||
      !upload.path().startsWith(u"/api/v2.0/") || !upload.path().contains(u"/AttachmentSessions(") ||
      !upload.hasQuery())
    return {};

  constexpr qsizetype chunk = 10 * 320 * 1024;
  for (qsizetype start = 0; start < size;) {
    const auto count = std::min(chunk, size - start);
    const auto next = start + count;
    const auto range = "bytes " + QByteArray::number(start) + '-' +
                       QByteArray::number(next - 1) + '/' + QByteArray::number(size);
    const auto reply = exchange({upload, "application/octet-stream",
                                 file.data.sliced(start, count), range});
    if (next == size)
      return reply;
    if (reply.status != 200)
      return reply.status == 201 ? Response{} : reply;
    const auto ranges = object(reply)[u"nextExpectedRanges"].toArray();
    const auto expected = QString::number(next);
    if (ranges.size() != 1 || (ranges.first() != expected && ranges.first() != expected + u'-'))
      return {};
    start = next;
  }
  return {};
}
} // namespace

SubmissionOutcome submit(const OutboundMessage &message, const Exchange &exchange,
                         const std::function<bool(const QString &)> &checkpoint) {
  const bool separate = !message.files.isEmpty();
  const auto mime = privateSubmissionMime(message, separate);
  if (!mime || !checkpoint || message.toCount < 0 ||
      message.toCount > message.recipients.size() - message.blindCount ||
      message.files.size() > EmailAttachment::maxFiles)
    return Outcome::Rejected;
  qsizetype total = 0;
  for (const auto &file : message.files) {
    total += file.data.size();
    if (!EmailAttachment::validName(file.name) || file.data.size() > EmailAttachment::maxFileBytes ||
        total > EmailAttachment::maxTotalBytes)
      return Outcome::Rejected;
  }
  const auto encoded = mime->toBase64();
  if (encoded.size() > 4 * 1024 * 1024)
    return Outcome::Rejected;
  const auto parent = parentFor(message, exchange);
  if (!parent)
    return Outcome::TemporaryFailure;
  const QUrl endpoint(parent->id.isEmpty() ? messages : itemUrl(parent->id) + u"/createReply");
  const auto created = exchange({endpoint, "text/plain", encoded});
  if (created.status != 201)
    return refusal(created) == Outcome::Rejected ? Outcome::Rejected : Outcome::TemporaryFailure;
  const auto saved = object(created);
  const auto id = saved[u"id"].toString();
  if (!validId(id) || id == parent->id || saved[u"isDraft"] != QJsonValue(true) ||
      saved.contains(u"error"_s) || (!parent->thread.isEmpty() &&
                                    saved[u"conversationId"] != parent->thread))
    return Outcome::Rejected;
  const auto url = itemUrl(id);
  for (const auto &file : message.files) {
    const auto attached = attach(url, file, exchange);
    if (attached.status != 201)
      return refusal(attached) == Outcome::Rejected ? Outcome::Rejected : Outcome::TemporaryFailure;
  }

  // A reply draft can inherit recipients from Exchange. Compare every
  // address group independently before permitting the irreversible call.
  const auto read = exchange({QUrl(url + u"?$select=id,changeKey,isDraft,subject,from,"
                                         "toRecipients,ccRecipients,bccRecipients,"
                                         "conversationId,hasAttachments")});
  if (read.status != 200)
    return Outcome::TemporaryFailure;
  const auto draft = object(read);
  const auto revision = draft[u"changeKey"].toString();
  if (draft[u"id"] != id || draft.contains(u"error"_s) ||
      revision.isEmpty() || (!separate && saved[u"changeKey"] != revision) ||
      draft[u"hasAttachments"] != QJsonValue(message.hasAttachments) ||
      !matchesDraft(draft, message, parent->thread))
    return Outcome::Rejected;
  const auto etag = draft[u"@odata.etag"].toString().toLatin1();
  if (etag.size() > 1024 || etag.contains('\r') || etag.contains('\n') || etag.contains('\0'))
    return Outcome::Rejected;
  if (!checkpoint(id))
    return Outcome::TemporaryFailure;
  const auto sent = exchange({QUrl(url + u"/send"), "application/json", {}, {}, etag});
  if (sent.status == 202 && sent.body.isEmpty())
    return Outcome::Accepted;
  return refusal(sent);
}

} // namespace HyprShelld::Emaild::GraphSubmission
