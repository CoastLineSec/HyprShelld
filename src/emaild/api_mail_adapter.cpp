#include "api_mail_adapter.h"
#include "email_attachment.h"
#include "email_flags.h"
#include "email_identity.h"
#include "email_mime.h"
#include "email_organization.h"
#include "email_recipients.h"
#include "email_thread.h"
#include "graph_submission.h"
#include "note_mailbox.h"
#include "reply_headers.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QHash>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QTimer>
#include <QUrlQuery>
#include <QtEndian>

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

namespace HyprShelld::Emaild {
namespace {

using namespace Qt::StringLiterals;
using Status = ImapSyncStatus;
using Role = ImapSpecialUse;
using HeaderParsing::line;
using HeaderParsing::maxHeader;

constexpr qsizetype maxFolders = 512;
constexpr qsizetype maxReply = 4 * 1024 * 1024;
constexpr int maxBodyParts = 128;
constexpr auto gmailBase = "https://gmail.googleapis.com/gmail/v1/users/me/";
const auto gmailArchive = u"hyprshelld_archive"_s;
constexpr auto graphBase = "https://graph.microsoft.com/v1.0/me/mailFolders";
constexpr auto coreScope = "urn:ietf:params:jmap:core";
constexpr auto mailScope = "urn:ietf:params:jmap:mail";
constexpr auto submissionScope = "urn:ietf:params:jmap:submission";
constexpr auto blobScope = "urn:ietf:params:jmap:blob";

enum class Payload { Metadata, Base64File, BinaryFile, Upload, Mutation };

bool gmailRateLimited(const QByteArray &body) {
  const auto reason = QJsonDocument::fromJson(body)
                          .object()[u"error"][u"errors"][0][u"reason"]
                          .toString();
  return reason == u"dailyLimitExceeded" || reason == u"userRateLimitExceeded" ||
         reason == u"rateLimitExceeded";
}

// Qt can rewind a buffered POST on a connection error. Never let the HTTP
// layer silently replay an import, submission, or mailbox change.
class MutationBody final : public QIODevice {
public:
  explicit MutationBody(QByteArrayView bytes) : remaining_(bytes) {
    open(ReadOnly | Unbuffered);
  }
  bool isSequential() const override { return true; }
  bool reset() override { return false; }
  qint64 bytesAvailable() const override {
    return remaining_.size() + QIODevice::bytesAvailable();
  }

private:
  qint64 readData(char *data, qint64 maximum) override {
    if (remaining_.isEmpty())
      return -1;
    const auto n = std::min<qint64>(maximum, remaining_.size());
    std::memcpy(data, remaining_.data(), n);
    remaining_.slice(n);
    return n;
  }
  qint64 writeData(const char *, qint64) override { return -1; }

  QByteArrayView remaining_;
};

bool identifier(QStringView id, qsizetype maximum = 1024) {
  return !id.isEmpty() && id.size() <= maximum &&
         std::ranges::all_of(
             id, [](QChar c) { return c.unicode() > 32 && c.unicode() < 127; });
}

bool apiId(QStringView value) {
  return !value.isEmpty() && value.size() <= 255 &&
         std::ranges::all_of(value, [](QChar c) {
           return c == u'-' || c == u'_' ||
                  (c.unicode() < 128 && c.isLetterOrNumber());
         });
}

// One native message can be filed under multiple labels. Preserve its identity
// across moves and label changes without publishing provider IDs to the UI.
quint64 messageUid(const QString &id) {
  const auto hash =
      QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256);
  const auto uid = qFromBigEndian<quint64>(hash.constData()) &
                   quint64(std::numeric_limits<qint64>::max());
  return uid ? uid : 1;
}

bool parseTime(const QJsonValue &value, ImapEnvelopeMetadata &message) {
  const auto time = QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
  if (!time.isValid() || time.timeSpec() == Qt::LocalTime)
    return false;
  message.internalDateUtcMs = std::max<qint64>(0, time.toMSecsSinceEpoch());
  return true;
}

QString address(const QJsonValue &value, bool graph) {
  const auto record =
      graph ? value[u"emailAddress"].toObject() : value.toObject();
  return HeaderParsing::mailbox(
      record[u"name"_s].toString(),
      record[graph ? u"address"_s : u"email"_s].toString());
}

bool recipients(const QJsonValue &values, bool graph, QStringList &list,
                bool strict, QStringList *merged = nullptr) {
  if (values.isNull() || values.isUndefined())
    return true;
  if (!values.isArray())
    return false;
  const auto omit = [&] {
    list = {EmailThread::omittedRecipients};
    return !strict;
  };
  if (values.toArray().size() > 256)
    return omit();
  for (const auto &item : values.toArray()) {
    const auto record = graph ? item[u"emailAddress"].toObject() : item.toObject();
    const auto name = record[u"name"_s].toString();
    const auto email = record[graph ? u"address"_s : u"email"_s].toString();
    if (name.size() > maxHeader || email.size() > maxHeader ||
        !name.isValidUtf16() || !email.isValidUtf16() ||
        email.contains(QChar::Null))
      return omit();
    const auto text = HeaderParsing::mailbox(name, email);
    if (text.size() > maxHeader)
      return omit();
    if (text.isEmpty()) {
      if (strict || !item.isObject() || (graph && !item[u"emailAddress"].isObject()))
        return false;
      list.append(QStringLiteral("<>"));
      continue;
    }
    list.append(text);
    if (merged && !merged->contains(text))
      merged->append(text);
  }
  return true;
}

bool jmapReferences(const QJsonObject &item, QStringList &ids, bool strict) {
  QJsonValue values = item[u"references"_s];
  if (values.isNull() || values.isUndefined() ||
      (values.isArray() && values.toArray().isEmpty())) {
    values = item[u"inReplyTo"_s];
    if (values.isNull() || values.isUndefined() ||
        (values.isArray() && values.toArray().size() != 1))
      return true;
  }
  if (!values.isArray() || (strict && values.toArray().size() > 256))
    return false;
  for (const auto &value : values.toArray()) {
    const auto id = value.toString();
    if (id.size() > maxHeader) {
      if (strict)
        return false;
      continue;
    }
    // JMAP exposes each Message-ID without angle brackets.
    HeaderParsing::appendReference(ids, u'<' + id + u'>');
  }
  return true;
}

Role standardRole(QStringView name) {
  if (name == u"inbox")
    return Role::Inbox;
  if (name == u"sent")
    return Role::Sent;
  if (name == u"trash")
    return Role::Trash;
  if (name == u"drafts")
    return Role::Drafts;
  if (name == u"archive")
    return Role::Archive;
  if (name == u"junk")
    return Role::Junk;
  if (name == u"all")
    return Role::All;
  if (name == u"flagged")
    return Role::Flagged;
  return Role::None;
}

bool pathId(QStringView id) {
  return identifier(id) && id != u"." && id != u".." && !id.contains(u'/') &&
         !id.contains(u'\\') && !id.contains(u'%');
}

// Bound each representation separately. A damaged or truncated alternative
// must never be shown as a complete body or discard its usable counterpart.
struct BodyParts {
  enum State { Absent, Ready, TooLarge, Invalid };
  explicit BodyParts(qsizetype byteLimit) : limit(byteLimit) {}
  const qsizetype limit;
  State state = Absent;
  QString text;
  qsizetype bytes = 0;

  void reject(State reason) {
    text.clear();
    state = reason;
  }

  void append(QString value) {
    if (state == Invalid || state == TooLarge)
      return;
    if (!value.isValidUtf16() || value.contains(QChar::Null)) {
      reject(Invalid);
      return;
    }
    value.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n');
    const bool separator = !text.isEmpty() && !value.isEmpty();
    bytes += value.toUtf8().size() + separator;
    if (bytes > limit) {
      reject(TooLarge);
      return;
    }
    if (separator)
      text += u'\n';
    text += value;
    state = Ready;
  }
};

class Operation final {
public:
  Operation(const ApiMailAdapter::Transport &transport, const QByteArray &token,
            const ImapPageRequest &request, GCancellable *cancel)
      : transport_(transport), token_(token), request_(request),
        cancel_(cancel), limit_(std::min<int>(request.maximumMessages, 50)) {}

  ImapSyncResult run(const QString &kind, const QString &account);
  SubmissionOutcome submitGraph(
      const OutboundMessage &message, const QString &identityId,
      const std::function<bool(const QString &)> &checkpoint);
  GmailResult submitGmail(const OutboundMessage &message,
                          const QString &identityId,
                          const std::function<bool()> &checkpoint);
  GmailResult checkGmail(const QString &emailId, const QString &messageId,
                         const QString &sender);
  FastmailResult submit(const QString &account, const OutboundMessage &message,
                        const QString &identityId,
                        const std::function<bool(const QString &)> &checkpoint);
  FastmailResult check(const QString &account, const QString &emailId,
                       const QString &messageId);

private:
  bool cancelled() const {
    return cancel_ && g_cancellable_is_cancelled(cancel_);
  }

  bool staleMessage() {
    failure_ = Status::FolderUnavailable;
    return false;
  }

  bool selectingFile() const {
    return request_.body && !request_.body->attachmentId.isEmpty();
  }
  bool recordFile(const QString &key, const QString &name, const QString &type,
                  qint64 size, bool available = true);
  bool selectFile();
  bool decodeFile(const QJsonValue &data, bool urlEncoding);
  bool rawFile(const QUrl &url);
  void reportProgress(qsizetype received, qsizetype expected);
  ApiMailAdapter::Response download(const QNetworkRequest &request,
                                    const QByteArray &body, qsizetype maximum,
                                    qsizetype expected);
  std::optional<QByteArray> transfer(const QUrl &url, const QByteArray &body,
                                     bool *missing, bool graphText,
                                     Payload payload,
                                     ApiMailAdapter::Response *error = nullptr);
  QJsonObject fetch(const QUrl &url, const QByteArray &body = {},
                    bool *missing = nullptr, bool graphText = false,
                    Payload payload = Payload::Metadata);
  bool appendFolder(ImapFolderMetadata folder);
  bool appendMessage(const QString &id, ImapEnvelopeMetadata message);
  bool select();
  bool updateMessages(const QString &kind, const QString &account);
  bool gmailFlags();
  bool gmailMoves();
  bool updateGraph(const QVector<MoveTarget> &targets);
  bool updateFastmail(const QString &account, const QVector<MoveTarget> &targets);
  bool gmail();
  struct GmailMatch {
    QString id;
    QString thread;
    QString subject;
    QString from;
  };
  // A failed lookup is transient. A successful lookup can also have no
  // unique match, in which case no provider thread or Sent id is inferred.
  std::optional<GmailMatch> gmailMatch(const QString &messageId,
                                       const QString &knownId, bool sent);
  bool gmailPart(const QJsonObject &part, const QString &messageUrl, int depth,
                 bool readText, bool resource = false);
  bool graph();
  ApiMailAdapter::Response graphExchange(const GraphSubmission::Request &operation);
  bool graphBody(bool plain);
  bool graphAttachments(const QString &messageUrl);
  bool finishBody();
  bool openFastmail(const QString &account, QJsonObject &session, QUrl &url);
  bool fastmail(const QString &account);
  struct Filing {
    QString drafts;
    QString sent;
    QJsonObject patch() const {
      return {{"mailboxIds/" + drafts, QJsonValue::Null},
              {"mailboxIds/" + sent, true},
              {"keywords/$draft", QJsonValue::Null}};
    }
  };
  bool openSubmission(const QString &account, QJsonObject &session,
                      Filing &filing);
  QJsonObject findEmail(const QString &account, const QString &emailId,
                        const QString &messageId, QString *state = nullptr);
  QJsonValue submissions(const QString &account, const QString &emailId);
  bool fastmailBody(const QUrl &url, const QString &account,
                    const QJsonObject &session, const QHash<QString, QString> &paths);
  void discoverIdentities(const QString &kind, const QString &account,
                          QStringView submittingAs = {});
  struct SubmissionResponse {
    QJsonObject update;
    QString methodError;
  };
  QJsonObject jmap(const QUrl &url, const QString &account,
                   const QString &method, QJsonObject arguments,
                   SubmissionResponse *submission = nullptr);

  const ApiMailAdapter::Transport &transport_;
  const QByteArray &token_;
  const ImapPageRequest &request_;
  GCancellable *cancel_;
  const int limit_;
  QString host_;
  QUrl submissionUrl_;
  QString username_;
  std::unique_ptr<QNetworkAccessManager> network_;
  QDeadlineTimer deadline_{22000};
  int remainingRequests_ = 96;
  int remainingParts_ = maxBodyParts;
  qsizetype remainingBytes_ = 16 * 1024 * 1024;
  Status failure_ = Status::MalformedResponse;
  ImapSyncResult result_;
  BodyParts plain_{maximumPlainBodyBytes};
  BodyParts html_{maximumHtmlBodyBytes};
  QSet<QString> folderIds_;
  QSet<quint64> uids_;
  QHash<QString, qsizetype> fileKeys_;
  QString selectedId_;
  QJsonObject selectedGmailBody_;
  int progress_ = 0;
};

bool calendarPart(const QString &type) {
  return type.section(u';', 0, 0).trimmed().compare(u"text/calendar", Qt::CaseInsensitive) == 0;
}

// Keep provider locators only for this operation. A selection is resolved
// against the current message and its current attachment list on every retry.
bool Operation::recordFile(const QString &key, const QString &name,
                           const QString &type, qint64 size, bool available) {
  auto &body = result_.body;
  const auto duplicate = fileKeys_.constFind(key);
  if (duplicate != fileKeys_.cend()) {
    body.attachments[*duplicate].downloadable = false;
    return false;
  }
  if (body.attachments.size() == EmailAttachment::maxFiles) {
    body.moreAttachments = true;
    return false;
  }
  fileKeys_.insert(key, body.attachments.size());
  auto file = receivedPart(request_.body->nativeId + u'/' + key, name,
                           type, size, false, available);
  if (calendarPart(type)) {
    file.mimeType = u"text/calendar"_s;
    if (name.isEmpty())
      file.name = u"invitation.ics"_s;
  }
  if (EmailAttachment::contactPart(type)) {
    file.mimeType = u"text/vcard"_s;
    if (name.isEmpty())
      file.name = u"contact.vcf"_s;
  }
  body.attachments.append(file);
  return selectingFile() && file.id == request_.body->attachmentId;
}

bool Operation::selectFile() {
  auto &body = result_.body;
  const auto found = std::ranges::find(
      body.attachments, request_.body->attachmentId, &ReceivedPart::id);
  if (found == body.attachments.end())
    return staleMessage();
  if (found->size < 0 || found->size > EmailAttachment::maxFileBytes) {
    failure_ = Status::BoundsExceeded;
    return false;
  }
  if (!found->downloadable) {
    failure_ = Status::DependencyUnavailable;
    return false;
  }
  body.attachments = {*found};
  body.moreAttachments = false;
  return !cancelled();
}

bool Operation::decodeFile(const QJsonValue &data, bool urlEncoding) {
  const auto size = result_.body.attachments.first().size;
  if ((!data.isString() && !(urlEncoding && !size && data.isUndefined())) ||
      data.toString().size() > ((size + 2) / 3) * 4)
    return false;
  auto bytes = QByteArray::fromBase64Encoding(
      data.toString().toLatin1(), (urlEncoding ? QByteArray::Base64UrlEncoding
                                               : QByteArray::Base64Encoding) |
                                      QByteArray::AbortOnBase64DecodingErrors);
  if (!bytes || bytes.decoded.size() != size)
    return false;
  result_.body.file = std::move(bytes.decoded);
  return true;
}

bool Operation::rawFile(const QUrl &url) {
  auto bytes = transfer(url, {}, nullptr, false, Payload::BinaryFile);
  if (!bytes || bytes->size() != result_.body.attachments.first().size)
    return false;
  result_.body.file = std::move(bytes);
  return true;
}

void Operation::reportProgress(qsizetype received, qsizetype expected) {
  if (expected <= 0 || !request_.body->progress || cancelled())
    return;
  const int percent = std::min(99, int(received * 99 / expected));
  if (percent > progress_) {
    progress_ = percent;
    request_.body->progress(percent);
  }
}

ApiMailAdapter::Response Operation::download(const QNetworkRequest &request,
                                             const QByteArray &body,
                                             qsizetype maximum,
                                             qsizetype expected) {
  if (!network_)
    network_ = std::make_unique<QNetworkAccessManager>();
  std::optional<MutationBody> mutation;
  std::unique_ptr<QNetworkReply> reply;
  if (request.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute).toBool()) {
    auto *device = &mutation.emplace(body);
    reply.reset(request.hasRawHeader("Content-Range") ? network_->put(request, device)
                                                     : network_->post(request, device));
  } else
    reply.reset(body.isEmpty() ? network_->get(request)
                               : network_->post(request, body));
  QEventLoop loop;
  QTimer check;
  QByteArray bytes;
  reply->setReadBufferSize(std::min<qsizetype>(maximum + 1, 64 * 1024));
  auto drain = [&] {
    bytes += reply->read(
        std::min<qint64>(reply->bytesAvailable(), maximum + 1 - bytes.size()));
    if (bytes.size() > maximum) {
      failure_ = Status::BoundsExceeded;
      reply->abort();
    } else if (expected > 0 &&
               reply->attribute(QNetworkRequest::HttpStatusCodeAttribute) ==
                   200) {
      reportProgress(bytes.size(), expected);
      if (cancelled())
        reply->abort();
    }
  };
  QObject::connect(reply.get(), &QNetworkReply::readyRead, &loop, drain);
  QObject::connect(reply.get(), &QNetworkReply::finished, &loop,
                   &QEventLoop::quit);
  // The size-based Gmail POST budget must not extend a stalled upload.
  QDeadlineTimer uploadIdle(QDeadlineTimer::Forever);
  if (request.transferTimeout() > 30000) {
    uploadIdle.setRemainingTime(30000);
    QObject::connect(reply.get(), &QNetworkReply::uploadProgress, &loop,
                     [&](qint64, qint64) { uploadIdle.setRemainingTime(30000); });
  }
  QObject::connect(&check, &QTimer::timeout, &loop, [&] {
    if (cancelled() || deadline_.hasExpired() || uploadIdle.hasExpired())
      reply->abort();
  });
  check.start(50);
  if (!reply->isFinished())
    loop.exec();
  if (reply->isOpen())
    drain();
  const int status =
      reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (reply->error() != QNetworkReply::NoError && status < 400) {
    if (failure_ != Status::BoundsExceeded) {
      if (reply->error() == QNetworkReply::SslHandshakeFailedError)
        failure_ = Status::TlsFailed;
      else if (reply->error() == QNetworkReply::TimeoutError)
        failure_ = Status::TimedOut;
      else
        failure_ = Status::Offline;
    }
    return {};
  }
  return {status, std::move(bytes)};
}

std::optional<QByteArray> Operation::transfer(const QUrl &url,
                                              const QByteArray &body,
                                              bool *missing, bool graphText,
                                              Payload payload,
                                              ApiMailAdapter::Response *error) {
  if (cancelled() || deadline_.hasExpired())
    return {};
  if (!url.isValid() || url.scheme() != u"https" || url.hasFragment() ||
      url.authority() != host_)
    return {};
  if (remainingRequests_-- <= 0) {
    failure_ = Status::BoundsExceeded;
    return {};
  }
  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::ManualRedirectPolicy);
  request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
  if (payload == Payload::Mutation) {
    request.setAttribute(QNetworkRequest::DoNotBufferUploadDataAttribute, true);
    request.setHeader(QNetworkRequest::ContentLengthHeader, qint64(body.size()));
  }
  const bool upload =
      payload == Payload::Upload ||
      (payload == Payload::Mutation && host_ == u"gmail.googleapis.com");
  if (payload == Payload::Mutation && host_ == u"gmail.googleapis.com" &&
      url.path().endsWith(u"/messages/send")) {
    const auto budget = uploadTimeoutMs(body.size());
    deadline_.setRemainingTime(budget);
    request.setTransferTimeout(budget);
  } else {
    request.setTransferTimeout(upload ? 30000 : 10000);
  }
  request.setRawHeader("Accept", payload == Payload::BinaryFile
                                     ? "application/octet-stream"
                                     : "application/json");
  request.setRawHeader("Authorization", "Bearer " + token_);
  if (!body.isEmpty())
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      payload == Payload::Upload ? u"message/rfc822"_s
                                                 : u"application/json"_s);
  if (url.host() == u"graph.microsoft.com") {
    QByteArray prefer = "IdType=\"ImmutableId\"";
    if (request_.body && !selectingFile())
      prefer += graphText ? ", outlook.body-content-type=\"text\""
                          : ", outlook.body-content-type=\"html\"";
    request.setRawHeader("Prefer", prefer);
  }
  qsizetype maximum = maxReply;
  qsizetype expected = 0;
  if (payload == Payload::Base64File || payload == Payload::BinaryFile) {
    expected = result_.body.attachments.first().size;
    maximum = expected;
    if (payload == Payload::Base64File) {
      expected = ((expected + 2) / 3) * 4;
      maximum = expected + 64 * 1024;
    }
  }
  maximum = std::min(maximum, remainingBytes_);
  // Once a move leaves this process, only a definitive provider reply can
  // establish whether retrying is safe. A dropped response is ambiguous.
  const bool moving = request_.move && payload == Payload::Mutation;
  if (moving)
    result_.move.uncertain = true;
  auto response = transport_ ? transport_(request, body)
                             : download(request, body, maximum, expected);
  if (moving && response.status >= 400 && response.status < 500 && response.status != 408)
    result_.move.uncertain = false;
  if (response.status != 200 &&
      !(payload == Payload::Upload && response.status == 201)) {
    if (missing && response.status == 404)
      *missing = true;
    else if ((request_.flags || request_.move) && response.status == 403 && host_ == u"gmail.googleapis.com" &&
             response.body.size() <= maximum && gmailRateLimited(response.body))
      failure_ = Status::Offline;
    else if (response.status == 401 || response.status == 403)
      failure_ = Status::AuthenticationRejected;
    else if (response.status == 429 || response.status >= 500)
      failure_ = Status::Offline;
    else if (response.status)
      failure_ = Status::ProtocolError;
    if (error && response.body.size() <= maximum)
      *error = std::move(response);
    return {};
  }
  if (response.body.size() > maximum) {
    failure_ = Status::BoundsExceeded;
    return {};
  }
  remainingBytes_ -= response.body.size();
  if (transport_)
    reportProgress(response.body.size(), expected);
  if (cancelled())
    return {};
  return std::move(response.body);
}

QJsonObject Operation::fetch(const QUrl &url, const QByteArray &body,
                             bool *missing, bool graphText, Payload payload) {
  const auto bytes = transfer(url, body, missing, graphText, payload);
  return bytes ? QJsonDocument::fromJson(*bytes).object() : QJsonObject{};
}

bool Operation::appendFolder(ImapFolderMetadata folder) {
  if (result_.folders.size() >= maxFolders) {
    failure_ = Status::BoundsExceeded;
    return false;
  }
  if (!identifier(folder.serverIdentity) ||
      folderIds_.contains(folder.serverIdentity) ||
      folder.displayName.isEmpty() || folder.displayName.size() > 1024 ||
      (folder.totalMessages && folder.unreadMessages &&
       *folder.unreadMessages > *folder.totalMessages))
    return false;
  folderIds_.insert(folder.serverIdentity);
  folder.uidValidity = 1;
  folder.delimiter = u"/"_s;
  result_.folders.append(std::move(folder));
  return true;
}

bool Operation::appendMessage(const QString &id, ImapEnvelopeMetadata message) {
  message.nativeId = id;
  message.uid = messageUid(id);
  if (id != request_.sentEmailId)
    HeaderParsing::boundIncoming(message);
  if (!identifier(id) || uids_.contains(message.uid) ||
      !HeaderParsing::withinBounds(message) ||
      message.rfcSize > (quint64{1} << 40U) ||
      result_.messages.size() >= limit_)
    return false;
  uids_.insert(message.uid);
  result_.messages.append(std::move(message));
  return true;
}

bool Operation::select() {
  if (request_.inventoryOnly)
    return false;
  for (const auto &folder : std::as_const(result_.folders)) {
    if (folder.selectable &&
        (request_.role.isEmpty()
             ? folder.serverIdentity == request_.folderServerIdentity
             : folder.specialUse == standardRole(request_.role))) {
      result_.selectedFolder = folder;
      return true;
    }
  }
  result_.status = Status::FolderUnavailable;
  return false;
}

// Gmail omits an empty repeated field. A message with no labels still
// belongs in the virtual Archive, which never goes on the wire as a label.
bool gmailArchived(const QJsonArray &labels) {
  return !labels.contains("INBOX") && !labels.contains("SENT") &&
         !labels.contains("DRAFT") && !labels.contains("SPAM") &&
         !labels.contains("TRASH");
}

bool gmailMember(const QJsonArray &labels, const QString &folder) {
  return folder == gmailArchive ? gmailArchived(labels) : labels.contains(folder);
}

bool gmailLabelList(const QJsonValue &labels, const QString &folder) {
  return labels.isArray() || (folder == gmailArchive && labels.isUndefined());
}

bool Operation::gmail() {
  if (request_.body) {
    const auto &id = request_.body->nativeId;
    const auto url = QString::fromLatin1(gmailBase) + u"messages/" +
                     QString::fromLatin1(QUrl::toPercentEncoding(id));
    bool missing = false;
    const auto message = fetch(
        QUrl(url + u"?format=full&fields=id,labelIds,"
                   "payload(partId,mimeType,filename,headers,body,parts)"),
        {}, &missing);
    if (missing)
      return staleMessage();
    if (message[u"id"] != id ||
        !gmailLabelList(message[u"labelIds"], request_.folderServerIdentity))
      return false;
    if (!gmailMember(message[u"labelIds"].toArray(), request_.folderServerIdentity))
      return staleMessage();
    if (!gmailPart(message[u"payload"].toObject(), url, 0, !selectingFile()))
      return false;
    if (!selectingFile())
      return true;
    if (!selectFile())
      return false;
    auto body = selectedGmailBody_;
    if (body.contains(u"attachmentId"_s)) {
      const auto part =
          QUrl::toPercentEncoding(body[u"attachmentId"].toString());
      body = fetch(QUrl(url + u"/attachments/" + QString::fromLatin1(part) +
                        u"?fields=size,data"),
                   {}, &missing, false, Payload::Base64File);
      if (missing)
        return staleMessage();
    }
    return body[u"size"].toInteger(-1) ==
               result_.body.attachments.first().size &&
           decodeFile(body.value(u"data"), true);
  }
  const QJsonValue labels =
      fetch(QUrl(QString::fromLatin1(gmailBase) + u"labels"))[u"labels"_s];
  if (!labels.isArray() || labels.toArray().isEmpty())
    return false;
  for (const auto &label : labels.toArray()) {
    ImapFolderMetadata folder;
    folder.serverIdentity = label[u"id"].toString();
    folder.displayName = line(label[u"name"].toString());
    folder.subscribed =
        label[u"labelListVisibility"].toString() != u"labelHide";
    const auto id = folder.serverIdentity;
    if (id == gmailArchive)
      return false;
    if (id == u"DRAFT")
      folder.specialUse = Role::Drafts;
    else if (id == u"SPAM")
      folder.specialUse = Role::Junk;
    else if (id == u"STARRED")
      folder.specialUse = Role::Flagged;
    else
      folder.specialUse = standardRole(id.toLower());
    if (!appendFolder(std::move(folder)))
      return false;
  }
  // Prefer real user labels at the inventory limit.
  if (result_.folders.size() < maxFolders) {
    ImapFolderMetadata archive;
    archive.serverIdentity = gmailArchive;
    archive.displayName = u"Archive"_s;
    archive.specialUse = Role::Archive;
    archive.subscribed = true;
    if (!appendFolder(std::move(archive)))
      return false;
  }
  if (!select())
    return true;

  const auto &folder = *result_.selectedFolder;
  const int pageSize = limit_ - (request_.sentEmailId.isEmpty() ? 0 : 1);
  auto listUrl = QString::fromLatin1(gmailBase) + u"messages?maxResults=" +
                 QString::number(pageSize);
  if (folder.serverIdentity == gmailArchive)
    listUrl += u"&q=" + QString::fromLatin1(QUrl::toPercentEncoding(
        u"-in:inbox -in:sent -in:drafts -in:spam -in:trash"_s));
  else
    listUrl += u"&labelIds=" + QString::fromLatin1(QUrl::toPercentEncoding(folder.serverIdentity));
  if (folder.specialUse == Role::Junk || folder.specialUse == Role::Trash)
    listUrl += u"&includeSpamTrash=true";
  if (!request_.pageToken.isEmpty())
    listUrl += u"&pageToken=" +
               QString::fromLatin1(QUrl::toPercentEncoding(request_.pageToken));
  const auto page = fetch(QUrl(listUrl));
  if (!page[u"messages"].isArray() &&
      !(page[u"messages"].isUndefined() &&
        page[u"resultSizeEstimate"].toInteger(-1) == 0))
    return false;
  auto ids = page[u"messages"].toArray();
  if (ids.size() > pageSize || (!page[u"nextPageToken"].isUndefined() &&
                                !page[u"nextPageToken"].isString()))
    return false;
  result_.nextPageToken = page[u"nextPageToken"].toString();
  if (!request_.sentEmailId.isEmpty() &&
      std::ranges::none_of(ids, [&](const QJsonValue &entry) {
        return entry[u"id"] == request_.sentEmailId;
      }))
    ids.append(QJsonObject{{"id", request_.sentEmailId}});
  for (const auto &entry : ids) {
    const auto id = entry[u"id"].toString();
    if (!identifier(id) || id == u"." || id == u"..")
      return false;
    const auto url =
        QString::fromLatin1(gmailBase) + u"messages/" +
        QString::fromLatin1(QUrl::toPercentEncoding(id)) +
        u"?format=metadata&fields=id,threadId,labelIds,internalDate,sizeEstimate,"
        u"payload/headers"
        "&metadataHeaders=From&metadataHeaders=To&metadataHeaders=Cc"
        "&metadataHeaders=Subject&metadataHeaders=Message-ID&metadataHeaders="
        "Date"
        "&metadataHeaders=Reply-To&metadataHeaders=References&metadataHeaders="
        "In-Reply-To";
    const auto item = fetch(QUrl(url));
    const auto headers = item[u"payload"][u"headers"];
    if (item[u"id"].toString() != id || !headers.isArray() ||
        !gmailLabelList(item[u"labelIds"], folder.serverIdentity) ||
        (id == request_.sentEmailId && headers.toArray().size() > 256))
      return false;
    const auto tags = item[u"labelIds"].toArray();
    if (!gmailMember(tags, folder.serverIdentity))
      continue; // Moved between list and get.
    ImapEnvelopeMetadata message;
    const auto thread = item[u"threadId"].toString();
    if (apiId(thread) && (entry[u"threadId"].isUndefined() || entry[u"threadId"] == thread))
      message.threadId = thread;
    message.internalDateUtcMs = item[u"internalDate"].toString().toLongLong();
    message.rfcSize = item[u"sizeEstimate"].toInteger(0);
    if (!tags.contains("UNREAD"))
      message.systemFlags |= ImapMessageSeen;
    if (tags.contains("STARRED"))
      message.systemFlags |= ImapMessageFlagged;
    if (tags.contains("DRAFT"))
      message.systemFlags |= ImapMessageDraft;
    if (tags.contains("SPAM"))
      message.systemFlags |= ImapMessageJunk;
    HeaderParsing::MimeHeaders parsed{message, {}};
    for (const auto &header : headers.toArray()) {
      const auto name = header[u"name"].toString().toLower();
      if (name.isEmpty() || !header[u"value"].isString())
        return false;
      const auto value = header[u"value"].toString();
      if (!(id == request_.sentEmailId ? parsed.add(name, value)
                                       : parsed.addIncoming(name, value)))
        return false;
    }
    parsed.finish();
    message.internalDateUtcMs = std::max<qint64>(0, message.internalDateUtcMs);
    if (!appendMessage(id, std::move(message)))
      return false;
  }
  return true;
}

// Google exposes the decoded MIME tree. A text body can be stored separately
// behind an attachmentId, so check disposition and names before any second GET.
bool Operation::gmailPart(const QJsonObject &part, const QString &messageUrl,
                          int depth, bool readText, bool resource) {
  if (depth > 12 || --remainingParts_ < 0)
    return false;
  const auto type = part[u"mimeType"].toString().toLower();
  if (type.isEmpty() ||
      (part.contains(u"filename"_s) && !part[u"filename"].isString()))
    return false;
  auto filename = part[u"filename"].toString();
  bool attached = false;
  const auto headers = part[u"headers"].toArray();
  if ((part.contains(u"headers"_s) && !part[u"headers"].isArray()) ||
      headers.size() > 256)
    return false;
  QByteArray charset = "UTF-8";
  QSet<QString> seen;
  for (const auto &header : headers) {
    const auto name = header[u"name"].toString().toLower();
    if (name == u"content-id")
      resource = true;
    if (name != u"content-type" && name != u"content-disposition")
      continue;
    const auto raw = header[u"value"].toString().toUtf8();
    if (seen.contains(name) || raw.isEmpty() || raw.size() > maxHeader ||
        raw.contains('\0'))
      return false;
    seen.insert(name);
    if (name == u"content-disposition") {
      const std::unique_ptr<CamelContentDisposition,
                            decltype(&camel_content_disposition_unref)>
          info(camel_content_disposition_decode(raw.constData()),
               camel_content_disposition_unref);
      if (!info || !info->disposition)
        return true;
      if (!g_ascii_strcasecmp(info->disposition, "attachment"))
        attached = true;
      else if (!g_ascii_strcasecmp(info->disposition, "inline"))
        resource = true;
      else
        return true;
      if (const auto *name = camel_header_param(info->params, "filename")) {
        if (filename.isEmpty())
          filename = QString::fromUtf8(name);
        attached = true;
      }
    } else {
      const std::unique_ptr<CamelContentType,
                            decltype(&camel_content_type_unref)>
          info(camel_content_type_decode(raw.constData()),
               camel_content_type_unref);
      if (!info || !info->type || !info->subtype ||
          type != QString::fromLatin1(info->type).toLower() + u'/' +
                      QString::fromLatin1(info->subtype).toLower())
        return false;
      if (const auto *name = camel_content_type_param(info.get(), "name")) {
        if (filename.isEmpty())
          filename = QString::fromUtf8(name);
        attached = true;
      }
      if (const auto *encoding =
              camel_content_type_param(info.get(), "charset"))
        charset = encoding;
    }
  }

  if (attached || !filename.isEmpty() || calendarPart(type) || EmailAttachment::contactPart(type) ||
      (!resource && !type.startsWith(u"text/") &&
       !type.startsWith(u"multipart/") && !type.startsWith(u"message/"))) {
    if (type.startsWith(u"multipart/"))
      return true;
    const auto body = part[u"body"].toObject();
    const auto size = body[u"size"].toInteger(-1);
    const auto partId = part[u"partId"].toString();
    const auto id = body[u"attachmentId"].toString();
    if (size < 0 || (!partId.isEmpty() && !identifier(partId)) ||
        (body.contains(u"attachmentId"_s) &&
         (!pathId(id) || !body[u"data"].toString().isEmpty())))
      return true;
    // The attachmentId is a temporary locator. Bind to Gmail's immutable
    // partId instead and use the fresh locator only for the selected part.
    // An unnumbered root has a single, unambiguous position.
    const auto key = partId.isEmpty()
                         ? u"gmail/position/"_s +
                               QString::number(maxBodyParts - remainingParts_)
                         : u"gmail/part/"_s + partId;
    // Small embedded files stay encoded and transient until selected.
    if (recordFile(key, filename, type, size,
                   !id.isEmpty() || body[u"data"].isString() || size == 0))
      selectedGmailBody_ = body;
    return true;
  }
  if (type.startsWith(u"multipart/")) {
    if (type != u"multipart/alternative" && type != u"multipart/mixed" &&
        type != u"multipart/related")
      return true;
    const auto children = part[u"parts"].toArray();
    if (children.isEmpty() || children.size() > remainingParts_)
      return false;
    for (const auto &child : children) {
      if (!gmailPart(child.toObject(), messageUrl, depth + 1, readText,
                     resource || type == u"multipart/related"))
        return false;
      // Related resources and subsequent mixed siblings are not alternatives.
      const bool hasPlain = plain_.state != BodyParts::Absent;
      const bool hasHtml = html_.state != BodyParts::Absent;
      if (type == u"multipart/related" || (hasPlain && hasHtml) ||
          (type == u"multipart/mixed" && (hasPlain || hasHtml)))
        readText = false;
    }
    return true;
  }

  if (!readText || (type != u"text/plain" && type != u"text/html"))
    return true;
  auto &target = type == u"text/html" ? html_ : plain_;
  if (target.state != BodyParts::Absent)
    return true;
  auto body = part[u"body"].toObject();
  const auto size = body[u"size"].toInteger(-1);
  if (size < 0) {
    target.reject(BodyParts::Invalid);
    return true;
  }
  if (size > target.limit) {
    target.reject(BodyParts::TooLarge);
    return true;
  }
  if (body.contains(u"attachmentId"_s)) {
    const auto id = body[u"attachmentId"].toString();
    if (!pathId(id) || !body[u"data"].toString().isEmpty())
      return false;
    body = fetch(QUrl(messageUrl + u"/attachments/" +
                      QString::fromLatin1(QUrl::toPercentEncoding(id)) +
                      u"?fields=size,data"));
    if (body[u"size"].toInteger(-1) != size)
      return false;
  }
  const auto data = body[u"data"];
  if ((!data.isString() && !(size == 0 && data.isUndefined())) ||
      data.toString().size() > ((size + 2) / 3) * 4) {
    target.reject(BodyParts::Invalid);
    return true;
  }
  const auto encoded = data.toString().toLatin1();
  const auto bytes = QByteArray::fromBase64Encoding(
      encoded,
      QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
  QStringDecoder decode(charset.constData(), QStringConverter::Flag::Stateless);
  if (!bytes || bytes.decoded.size() != size || !decode.isValid()) {
    target.reject(BodyParts::Invalid);
    return true;
  }
  QString value = decode.decode(bytes.decoded);
  if (decode.hasError())
    target.reject(BodyParts::Invalid);
  else
    target.append(std::move(value));
  return true;
}

// Follow Graph's opaque paging URL only for the exact same collection and
// field projection. A saved cursor cannot introduce another route or request
// message bodies, extended properties or attachment expansions.
bool graphPage(const QUrl &initial, const QString &token, QUrl &url) {
  url = QUrl(token, QUrl::StrictMode);
  if (!identifier(token, 3072) || !url.isValid() || url.hasFragment() ||
      url.scheme() != initial.scheme() ||
      url.authority() != initial.authority() ||
      url.path(QUrl::FullyEncoded) != initial.path(QUrl::FullyEncoded))
    return false;
  const QUrlQuery expected(initial);
  QSet<QString> seen;
  for (const auto &[key, value] :
       QUrlQuery(url).queryItems(QUrl::FullyDecoded)) {
    if (seen.contains(key))
      return false;
    seen.insert(key);
    if (key == u"$skip" || key == u"$skiptoken")
      continue;
    auto decoded = value;
    if (key == u"$orderby")
      decoded.replace(u'+', u' ');
    if (!expected.hasQueryItem(key) ||
        expected.queryItemValue(key, QUrl::FullyDecoded) != decoded)
      return false;
  }
  return seen.contains(u"$select"_s) &&
         (seen.contains(u"$skip"_s) || seen.contains(u"$skiptoken"_s));
}

bool Operation::graphAttachments(const QString &messageUrl) {
  const auto base = messageUrl + u"/attachments";
  const auto initial =
      QUrl(base + u"?$select=id,name,size,contentType,isInline&$top=100");
  QUrl url = initial;
  QSet<QUrl> visited;
  while (true) {
    if (visited.contains(url))
      return false;
    visited.insert(url);
    const auto page = fetch(url);
    if (!page[u"value"].isArray() || page[u"value"].toArray().size() > 100)
      return false;
    for (const auto &item : page[u"value"].toArray()) {
      // Reference attachments point at a cloud URL. Item attachments are
      // Outlook objects. Neither is a file that we should download.
      const auto type = item[u"contentType"].toString();
      if (item[u"@odata.type"] != "#microsoft.graph.fileAttachment" ||
          !item[u"isInline"].isBool() || (item[u"isInline"].toBool() && !calendarPart(type) && !EmailAttachment::contactPart(type)))
        continue;
      const auto id = item[u"id"].toString();
      const auto size = item[u"size"].toInteger(-1);
      if (!pathId(id) || size < 0)
        continue;
      if (recordFile(u"graph/"_s + id, item[u"name"].toString(), type, size))
        selectedId_ = id;
    }
    if (result_.body.moreAttachments || page[u"@odata.nextLink"].isUndefined())
      break;
    if (!graphPage(initial, page[u"@odata.nextLink"].toString(), url))
      return false;
  }
  if (!selectingFile())
    return true;
  if (!selectFile())
    return false;
  return rawFile(QUrl(
      base + u'/' + QString::fromLatin1(QUrl::toPercentEncoding(selectedId_)) +
      u"/$value"));
}

bool Operation::graphBody(bool plain) {
  const auto &id = request_.body->nativeId;
  const auto base = u"https://graph.microsoft.com/v1.0/me/messages/"_s +
                    QString::fromLatin1(QUrl::toPercentEncoding(id));
  auto url = base + u"?$select=id,parentFolderId,hasAttachments";
  if (!selectingFile())
    url += u",body";
  bool missing = false;
  const auto message = fetch(QUrl(url), {}, &missing, plain);
  if (missing)
    return staleMessage();
  if (message[u"id"] != id || !message[u"parentFolderId"].isString())
    return false;
  if (message[u"parentFolderId"] != request_.folderServerIdentity)
    return staleMessage();
  if (!plain && message[u"hasAttachments"].toBool()) {
    if (!graphAttachments(base))
      return false;
  } else if (selectingFile()) {
    return staleMessage();
  }
  if (selectingFile())
    return true;
  if (!result_.body.attachments.isEmpty() &&
      (message[u"body"].isNull() || message[u"body"].isUndefined()))
    return true;
  const auto body = message[u"body"].toObject();
  if (!body[u"content"].isString())
    return false;
  if (body[u"contentType"] == "text") {
    plain_.append(body[u"content"].toString());
    return true;
  }
  if (body[u"contentType"] != "html")
    return false;
  // Graph returns one representation. Request its text conversion only if
  // the HTML cannot be used, checking the same message and folder again.
  if (!plain) {
    html_.append(body[u"content"].toString());
    if (html_.state != BodyParts::Ready)
      return graphBody(true);
  }
  return true;
}

ApiMailAdapter::Response Operation::graphExchange(const GraphSubmission::Request &op) {
  const bool put = !op.range.isEmpty();
  if (cancelled() || deadline_.hasExpired() || remainingRequests_-- <= 0 ||
      !op.url.isValid() || op.url.scheme() != u"https" || op.url.hasFragment() ||
      op.url.authority() != (put ? u"outlook.office.com"_s : host_))
    return {};
  QNetworkRequest request(op.url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::ManualRedirectPolicy);
  request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
  request.setTransferTimeout(30000);
  request.setRawHeader("Accept", "application/json");
  if (put) {
    request.setRawHeader("Content-Range", op.range);
  } else {
    request.setRawHeader("Authorization", "Bearer " + token_);
    request.setRawHeader("Prefer", "IdType=\"ImmutableId\"");
    if (!op.etag.isEmpty())
      request.setRawHeader("If-Match", op.etag);
  }
  if (!op.contentType.isEmpty()) {
    request.setRawHeader("Content-Type", op.contentType);
    request.setHeader(QNetworkRequest::ContentLengthHeader, qint64(op.body.size()));
    request.setAttribute(QNetworkRequest::DoNotBufferUploadDataAttribute, true);
  }
  const auto maximum = std::min(maxReply, remainingBytes_);
  auto response = transport_ ? transport_(request, op.body)
                             : download(request, op.body, maximum, 0);
  if (response.body.size() > maximum)
    return {};
  remainingBytes_ -= response.body.size();
  return response;
}

SubmissionOutcome Operation::submitGraph(
    const OutboundMessage &message, const QString &identityId,
    const std::function<bool(const QString &)> &checkpoint) {
  if (!checkpoint || !EmailCredentialLease::validApiAccessToken(token_))
    return SubmissionOutcome::Rejected;
  const auto kind = u"microsoft-graph-mail"_s;
  host_ = EmailCredentialLease::mailApiEndpoint(kind).host;
  deadline_ = QDeadlineTimer(180000);
  discoverIdentities(kind, {});
  if (!result_.identities)
    return SubmissionOutcome::TemporaryFailure;
  const auto &identities = *result_.identities;
  if (identities.size() != 1 || identities.first().id != identityId ||
      identities.first().address.compare(message.sender, Qt::CaseInsensitive) != 0)
    return SubmissionOutcome::Rejected;
  return GraphSubmission::submit(message,
      [this](const auto &operation) { return graphExchange(operation); },
      [&](const QString &id) {
        return !cancelled() && !deadline_.hasExpired() && checkpoint(id);
      });
}

bool Operation::graph() {
  if (request_.body)
    return graphBody(false);
  const auto base = QString::fromLatin1(graphBase);
  // Display names are localized. Resolve the well-known folders to IDs
  // instead of comparing the user's folder names with English strings.
  QHash<QString, Role> roles;
  const std::pair<QString, Role> wellKnown[] = {
      {u"inbox"_s, Role::Inbox},        {u"sentitems"_s, Role::Sent},
      {u"deleteditems"_s, Role::Trash}, {u"drafts"_s, Role::Drafts},
      {u"archive"_s, Role::Archive},    {u"junkemail"_s, Role::Junk}};
  for (const auto &[name, role] : wellKnown) {
    // Optional default folders such as Archive may not exist yet.
    bool missing = false;
    const auto entry =
        fetch(QUrl(base + u'/' + name + u"?$select=id"), {}, &missing);
    if (missing)
      continue;
    const auto id = entry[u"id"].toString();
    if (!identifier(id) || roles.contains(id))
      return false;
    roles.insert(id, role);
  }
  QList<QPair<QString, QString>> pending{{base, {}}};
  while (!pending.isEmpty()) {
    const auto [path, parent] = pending.takeFirst();
    const auto initial =
        QUrl(path + u"?$top=100&$select=id,displayName,childFolderCount,"
                    u"totalItemCount,unreadItemCount");
    QUrl url = initial;
    QSet<QUrl> visited;
    while (true) {
      if (visited.contains(url))
        return false;
      visited.insert(url);
      const auto page = fetch(url);
      if (!page[u"value"].isArray())
        return false;
      for (const auto &item : page[u"value"].toArray()) {
        ImapFolderMetadata folder;
        const auto id = item[u"id"].toString();
        const auto label = line(item[u"displayName"].toString());
        const auto children = item[u"childFolderCount"].toInteger(-1);
        if (id == u"." || id == u".." || label.isEmpty() || children < 0)
          return false;
        folder.serverIdentity = id;
        folder.displayName = parent + label;
        folder.specialUse = roles.value(id, Role::None);
        folder.subscribed = true;
        if (item[u"totalItemCount"].toInteger(-1) >= 0)
          folder.totalMessages = item[u"totalItemCount"].toInteger();
        if (item[u"unreadItemCount"].toInteger(-1) >= 0)
          folder.unreadMessages = item[u"unreadItemCount"].toInteger();
        if (!appendFolder(folder))
          return false;
        if (children > 0)
          pending.append({base + u'/' +
                              QString::fromLatin1(QUrl::toPercentEncoding(id)) +
                              u"/childFolders",
                          folder.displayName + u'/'});
      }
      if (page[u"@odata.nextLink"].isUndefined())
        break;
      if (!graphPage(initial, page[u"@odata.nextLink"].toString(), url))
        return false;
    }
  }
  if (result_.folders.isEmpty())
    return false;
  if (!select())
    return true;
  const auto folderId = QString::fromLatin1(
      QUrl::toPercentEncoding(result_.selectedFolder->serverIdentity));
  const auto legacy = u"id,subject,receivedDateTime,internetMessageId,from,sender,"
                      "toRecipients,ccRecipients,replyTo,isRead,isDraft,flag"_s;
  const auto projection = legacy + u",conversationId";
  // A saved nextLink is bound to its original field list. Finish that page
  // sequence without broadening graphPage's allowlist or rewriting the URL.
  const bool legacyPage = !request_.pageToken.isEmpty() &&
      QUrlQuery(QUrl(request_.pageToken, QUrl::StrictMode))
          .queryItemValue(u"$select"_s, QUrl::FullyDecoded) == legacy;
  const auto &target = request_.sentEmailId;
  const auto listUrl = [&](int size) {
    return QUrl(base + u'/' + folderId + u"/messages?$top=" + QString::number(size) +
                u"&$orderby=receivedDateTime%20desc&$select=" +
                (legacyPage ? legacy : projection));
  };
  const auto pageSize = limit_ - (target.isEmpty() ? 0 : 1);
  auto initial = listUrl(pageSize);
  QUrl url = initial;
  if (!request_.pageToken.isEmpty() && !graphPage(initial, request_.pageToken, url)) {
    // A refresh after sending reserves one slot for the immutable ID.
    if (result_.selectedFolder->specialUse != Role::Sent || limit_ < 2)
      return false;
    initial = listUrl(limit_ - 1);
    if (!graphPage(initial, request_.pageToken, url))
      return false;
  }
  const auto page = fetch(url);
  if (!page[u"value"].isArray() || page[u"value"].toArray().size() > pageSize)
    return false;
  if (!page[u"@odata.nextLink"].isUndefined()) {
    const auto next = page[u"@odata.nextLink"].toString();
    if (!graphPage(initial, next, url))
      return false;
    result_.nextPageToken = next;
  }
  auto rows = page[u"value"].toArray();
  if (!target.isEmpty()) {
    // Exchange can rewrite the RFC Message-ID. Require the immutable item
    // actually to be in this account's Sent folder, even after a lost reply.
    const auto exact = fetch(QUrl(u"https://graph.microsoft.com/v1.0/me/messages/"_s +
        QString::fromLatin1(QUrl::toPercentEncoding(target)) + u"?$select=" + projection +
        u",parentFolderId,sentDateTime"));
    ImapEnvelopeMetadata timestamp;
    if (exact.contains(u"error"_s) || exact[u"id"] != target ||
        exact[u"parentFolderId"] != result_.selectedFolder->serverIdentity ||
        exact[u"isDraft"] != QJsonValue(false) ||
        !parseTime(exact[u"sentDateTime"], timestamp) || timestamp.internalDateUtcMs <= 0 ||
        !EmailThread::validId(exact[u"internetMessageId"].toString()) ||
        address(exact[u"from"], true).isEmpty())
      return false;
    for (qsizetype i = rows.size(); i-- > 0;)
      if (rows.at(i)[u"id"] == target)
        rows.removeAt(i);
    rows.append(exact);
  }
  for (const auto &item : rows) {
    ImapEnvelopeMetadata message;
    const bool strict = item[u"id"] == request_.sentEmailId;
    if (!parseTime(item[u"receivedDateTime"], message) ||
        !item[u"isRead"].isBool() ||
        !recipients(item[u"toRecipients"], true, message.to, strict,
                    &message.recipients) ||
        !recipients(item[u"ccRecipients"], true, message.cc, strict,
                    &message.recipients) ||
        !recipients(item[u"replyTo"], true, message.replyTo, strict))
      return false;
    message.subject = line(item[u"subject"].toString());
    message.sender = address(item[u"from"], true);
    if (message.sender.isEmpty() && (item[u"from"].isUndefined() || item[u"from"].isNull()))
      message.sender = address(item[u"sender"], true);
    message.rfcMessageId = line(item[u"internetMessageId"].toString());
    // Conversation IDs are opaque data, not paths. Preserve base64 padding
    // and slashes that would be unsuitable in an item URL.
    static const QRegularExpression conversation(uR"(\A[A-Za-z0-9_+/-]+={0,2}\z)"_s);
    const auto thread = item[u"conversationId"].toString();
    if (thread.size() <= 1024 && conversation.match(thread).hasMatch())
      message.threadId = thread;
    if (item[u"isRead"].toBool())
      message.systemFlags |= ImapMessageSeen;
    if (item[u"isDraft"].toBool())
      message.systemFlags |= ImapMessageDraft;
    if (result_.selectedFolder->specialUse == Role::Junk)
      message.systemFlags |= ImapMessageJunk;
    if (item[u"flag"][u"flagStatus"].toString() == u"flagged")
      message.systemFlags |= ImapMessageFlagged;
    if (!appendMessage(item[u"id"].toString(), std::move(message)))
      return false;
  }
  return true;
}

QJsonObject Operation::jmap(const QUrl &url, const QString &account,
                            const QString &method, QJsonObject arguments,
                            SubmissionResponse *submission) {
  arguments.insert(u"accountId"_s, account);
  const bool blob = method == u"Blob/get";
  QJsonArray capabilities{coreScope, mailScope};
  if (blob)
    capabilities.append(blobScope);
  if (method == u"Identity/get" || method.startsWith(u"EmailSubmission/"))
    capabilities.append(submissionScope);
  const QJsonObject request{
      {"using", capabilities},
      {"methodCalls", QJsonArray{QJsonArray{method, arguments, "mail"}}}};
  const bool mutate = method == u"Email/import" || method.endsWith(u"/set");
  const auto payload = mutate ? Payload::Mutation
                              : blob ? Payload::Base64File : Payload::Metadata;
  const auto response = fetch(url, QJsonDocument(request).toJson(QJsonDocument::Compact),
                              nullptr, false, payload);
  const auto results = response[u"methodResponses"].toArray();
  if (submission && results.size() == 2) {
    // RFC 8621 §7.5. The implicit Email/set has the same call id. Failure
    // to file a message cannot undo a successful submission.
    const auto update = results.at(1).toArray();
    if (update.size() == 3 && update.at(0) == u"Email/set"_s &&
        update.at(2) == u"mail"_s && update.at(1)[u"accountId"] == account)
      submission->update = update.at(1).toObject();
    else if (!results.at(0)[1][u"created"][u"send"].isObject())
      return {};
  } else if (results.size() != 1) {
    return {};
  }
  const auto entry = results.at(0).toArray();
  if ((submission || request_.flags || request_.move) && results.size() == 1 && entry.size() == 3 &&
      entry.at(0) == u"error"_s && entry.at(2) == u"mail"_s &&
      (entry.at(1)[u"accountId"].isUndefined() ||
       entry.at(1)[u"accountId"] == account)) {
    const auto type = entry.at(1)[u"type"].toString();
    if (submission)
      submission->methodError = type;
    if (request_.move && mutate &&
        (type == u"forbidden" || type == u"accountReadOnly" || type == u"stateMismatch"))
      result_.move.uncertain = false;
    if ((request_.flags || request_.move) && (type == u"forbidden" || type == u"accountReadOnly"))
      failure_ = Status::AuthenticationRejected;
    else if ((request_.flags || request_.move) && type == u"stateMismatch")
      failure_ = Status::FolderUnavailable;
    return {};
  }
  if (entry.size() != 3 || entry.at(0).toString() != method ||
      entry.at(2).toString() != u"mail" ||
      entry.at(1)[u"accountId"].toString() != account)
    return {};
  return entry.at(1).toObject();
}

bool Operation::openFastmail(const QString &account, QJsonObject &session,
                             QUrl &url) {
  session = fetch(QUrl(u"https://api.fastmail.com/jmap/session"_s));
  const auto record = session.value(u"accounts")[account];
  url = QUrl(session.value(u"apiUrl").toString(), QUrl::StrictMode);
  if (session[u"primaryAccounts"][QString::fromLatin1(mailScope)].toString() !=
          account ||
      !record[u"isPersonal"].toBool() ||
      !record[u"accountCapabilities"][QString::fromLatin1(mailScope)]
           .isObject() ||
      !url.isValid() || url.scheme() != u"https" ||
      url.authority() != u"api.fastmail.com" || url.hasFragment() ||
      url.hasQuery() ||
      (url.path(QUrl::FullyEncoded) != u"/jmap/api/" &&
       url.path(QUrl::FullyEncoded) != u"/jmap/api"))
    return false;
  const auto submission = QString::fromLatin1(submissionScope);
  const auto primary = session[u"primaryAccounts"][submission];
  if (record[u"isReadOnly"] == QJsonValue(false) &&
      session[u"capabilities"][submission].isObject() &&
      record[u"accountCapabilities"][submission].isObject() &&
      (primary.isUndefined() || primary.toString() == account)) {
    submissionUrl_ = url;
    username_ = session[u"username"].toString();
  }
  return true;
}

// Resolve the full hierarchy again before every write. A label, search
// result or undo receipt may have been cached before a mailbox was renamed.
bool fastmailPaths(const QJsonArray &list, QHash<QString, QString> &paths) {
  if (list.isEmpty() || list.size() > maxFolders)
    return false;
  QHash<QString, QJsonObject> byId;
  for (const auto &item : list) {
    const auto id = item[u"id"].toString();
    if (!identifier(id) || byId.contains(id) ||
        line(item[u"name"].toString()).isEmpty())
      return false;
    byId.insert(id, item.toObject());
  }
  for (const auto &item : list) {
    const auto id = item[u"id"].toString();
    QString path;
    bool notes = false;
    QSet<QString> ancestors;
    auto current = id;
    for (;;) {
      if (!byId.contains(current) || ancestors.contains(current))
        return false;
      ancestors.insert(current);
      const auto entry = byId.value(current);
      const auto role = entry[u"role"].toString();
      notes |= role.compare(u"xnotes", Qt::CaseInsensitive) == 0;
      const auto name = line(entry[u"name"].toString());
      path = path.isEmpty() ? name : name + u'/' + path;
      if (path.size() > 1024)
        return false;
      const auto parent = entry[u"parentId"];
      if (parent.isNull() || parent.isUndefined())
        break;
      current = parent.toString();
    }
    if (!notes && !fastmailNotesPath(path, u"/"))
      paths.insert(id, path);
  }
  return true;
}

bool mailMemberships(const QJsonObject &owners, const QHash<QString, QString> &paths) {
  // A server can omit its Notes mailbox from Mailbox/get. An unlisted ID
  // is never authority to remove a membership, including during Trash.
  if (owners.isEmpty() || owners.size() > maxFolders)
    return false;
  for (auto it = owners.constBegin(); it != owners.constEnd(); ++it)
    if (it.value() != true || !paths.contains(it.key()))
      return false;
  return true;
}

bool Operation::fastmail(const QString &account) {
  QJsonObject session;
  QUrl url;
  if (!openFastmail(account, session, url))
    return false;
  const auto inventory =
      jmap(url, account, u"Mailbox/get"_s,
           {{"ids", QJsonValue::Null},
            {"properties",
             QJsonArray{"id", "name", "role", "parentId", "totalEmails",
                        "unreadEmails", "isSubscribed", "myRights"}}});
  const auto list = inventory[u"list"].toArray();
  QHash<QString, QString> paths;
  if (!fastmailPaths(list, paths) || inventory[u"notFound"] != QJsonArray{})
    return false;
  if (request_.body) {
    if (!paths.contains(request_.folderServerIdentity))
      return staleMessage();
    return fastmailBody(url, account, session, paths);
  }
  QSet<QString> junk;
  for (const auto &item : list) {
    ImapFolderMetadata folder;
    folder.serverIdentity = item[u"id"].toString();
    if (!paths.contains(folder.serverIdentity))
      continue;
    folder.displayName = paths.value(folder.serverIdentity);
    if (item[u"role"] == u"junk"_s)
      junk.insert(folder.serverIdentity);
    folder.specialUse = standardRole(item[u"role"].toString());
    folder.selectable = item[u"myRights"][u"mayReadItems"].toBool();
    folder.subscribed = item[u"isSubscribed"].toBool();
    if (item[u"totalEmails"].toInteger(-1) >= 0)
      folder.totalMessages = item[u"totalEmails"].toInteger();
    if (item[u"unreadEmails"].toInteger(-1) >= 0)
      folder.unreadMessages = item[u"unreadEmails"].toInteger();
    if (!appendFolder(std::move(folder)))
      return false;
  }
  if (!select())
    return true;
  const auto &folderId = result_.selectedFolder->serverIdentity;
  const int pageSize = limit_ - (request_.sentEmailId.isEmpty() ? 0 : 1);
  QJsonObject query{{"filter", QJsonObject{{"inMailbox", folderId}}},
                    {"sort", QJsonArray{QJsonObject{{"property", "receivedAt"},
                                                    {"isAscending", false}}}},
                    {"limit", pageSize},
                    {"calculateTotal", true}};
  if (!request_.pageToken.isEmpty()) {
    query.insert(u"anchor"_s, request_.pageToken);
    query.insert(u"anchorOffset"_s, 1);
  }
  const auto page = jmap(url, account, u"Email/query"_s, query);
  auto ids = page[u"ids"].toArray();
  const auto position = page[u"position"].toInteger(-1);
  const auto total = page[u"total"].toInteger(-1);
  if (!page[u"ids"].isArray() || ids.size() > pageSize || position < 0 ||
      (total >= 0 && (position > total || ids.size() > total - position)))
    return false;
  // The explicit Sent lookup may be outside this page. The paging anchor
  // must still refer to the actual last result of Email/query.
  if (!ids.isEmpty() &&
      (total >= 0 ? total - position > ids.size() : ids.size() == pageSize))
    result_.nextPageToken = ids.last().toString();
  if (!request_.sentEmailId.isEmpty() && !ids.contains(request_.sentEmailId))
    ids.append(request_.sentEmailId);
  if (ids.isEmpty())
    return true;
  QSet<QString> expected;
  for (const auto &value : ids) {
    const auto id = value.toString();
    if (!identifier(id) || expected.contains(id) || id == request_.pageToken)
      return false;
    expected.insert(id);
  }

  const auto emails =
      jmap(url, account, u"Email/get"_s,
           {{"ids", ids},
            {"properties",
             QJsonArray{"id", "threadId", "mailboxIds", "messageId", "receivedAt", "size",
                        "from", "sender", "to", "cc", "subject", "keywords",
                        "replyTo", "references", "inReplyTo"}}});
  if (!emails[u"list"].isArray() || !emails[u"notFound"].isArray())
    return false;
  for (const auto &id : emails[u"notFound"].toArray()) {
    if (!expected.remove(id.toString()))
      return false;
  }
  for (const auto &item : emails[u"list"].toArray()) {
    const auto id = item[u"id"].toString();
    if (!expected.remove(id) || !item[u"mailboxIds"].isObject())
      return false;
    const auto owners = item[u"mailboxIds"].toObject();
    if (!owners.contains(folderId) || !mailMemberships(owners, paths))
      continue;
    ImapEnvelopeMetadata message;
    const bool strict = id == request_.sentEmailId;
    if (!parseTime(item[u"receivedAt"], message) ||
        !recipients(item[u"to"], false, message.to, strict, &message.recipients) ||
        !recipients(item[u"cc"], false, message.cc, strict, &message.recipients) ||
        !recipients(item[u"replyTo"], false, message.replyTo, strict) ||
        !jmapReferences(item.toObject(), message.references, strict) ||
        !item[u"keywords"].isObject())
      return false;
    message.rfcSize = item[u"size"].toInteger(0);
    message.subject = line(item[u"subject"].toString());
    message.sender = address(item[u"from"][0], false);
    if (message.sender.isEmpty() && item[u"from"].toArray().isEmpty())
      message.sender = address(item[u"sender"][0], false);
    message.rfcMessageId = line(item[u"messageId"][0].toString());
    const auto thread = item[u"threadId"].toString();
    if (apiId(thread))
      message.threadId = thread;
    const auto keywords = item[u"keywords"].toObject();
    if (keywords[u"$flagged"].toBool())
      message.systemFlags |= ImapMessageFlagged;
    if (keywords[u"$seen"].toBool())
      message.systemFlags |= ImapMessageSeen;
    if (keywords[u"$draft"].toBool())
      message.systemFlags |= ImapMessageDraft;
    // A message may also belong to a user folder included in All Inboxes.
    const bool inJunk = std::ranges::any_of(owners.keys(), [&](const auto &box) {
      return junk.contains(box);
    });
    if (inJunk || keywords[u"$junk"].toBool())
      message.systemFlags |= ImapMessageJunk;
    else if (keywords[u"$notjunk"].toBool())
      message.systemFlags |= ImapMessageNotJunk;
    if (!appendMessage(id, std::move(message)))
      return false;
  }
  return expected.isEmpty();
}

bool Operation::fastmailBody(const QUrl &url, const QString &account,
                             const QJsonObject &session, const QHash<QString, QString> &paths) {
  const auto &id = request_.body->nativeId;
  QJsonObject arguments{
      {"ids", QJsonArray{id}},
      {"properties", QJsonArray{"id", "mailboxIds", "attachments"}},
      {"bodyProperties",
       QJsonArray{"partId", "type", "disposition", "name", "size", "blobId"}}};
  if (!selectingFile()) {
    arguments["properties"] =
        QJsonArray{"id",       "mailboxIds", "attachments",
                   "textBody", "htmlBody",   "bodyValues"};
    arguments["fetchTextBodyValues"] = true;
    arguments["fetchHTMLBodyValues"] = true;
    arguments["maxBodyValueBytes"] =
        std::max(maximumPlainBodyBytes, maximumHtmlBodyBytes);
  }
  const auto response = jmap(url, account, u"Email/get"_s, arguments);
  const auto messages = response[u"list"].toArray();
  if (response[u"list"].isArray() && messages.isEmpty() &&
      response[u"notFound"].toArray() == QJsonArray{id})
    return staleMessage();
  if (messages.size() != 1 || !response[u"notFound"].isArray() ||
      !response[u"notFound"].toArray().isEmpty())
    return false;
  const auto message = messages.first().toObject();
  if (message[u"id"] != id || !message[u"mailboxIds"].isObject())
    return false;
  if (!message[u"mailboxIds"][request_.folderServerIdentity].toBool() ||
      !mailMemberships(message[u"mailboxIds"].toObject(), paths))
    return staleMessage();

  // A credential lease only authorizes api.fastmail.com. Prefer RFC 9404
  // Blob/get on that API. Never forward the token to another download host.
  const bool blob = session[u"accounts"][account][u"accountCapabilities"]
                           [QString::fromLatin1(blobScope)]
                               .isObject();
  const auto download = session[u"downloadUrl"].toString();
  const auto allowed =
      u"https://api.fastmail.com/jmap/download/{accountId}/{blobId}/{name}"_s;
  const bool sameHost =
      pathId(account) &&
      (download == allowed || download == allowed + u"?type={type}");
  const auto attachments = message[u"attachments"];
  if (!attachments.isUndefined() && !attachments.isArray())
    return false;
  for (const auto &part : attachments.toArray()) {
    const auto partId = part[u"partId"].toString();
    const auto blobId = part[u"blobId"].toString();
    const auto size = part[u"size"].toInteger(-1);
    if (!identifier(partId) || partId.contains(u'/') || !pathId(blobId) ||
        size < 0)
      continue;
    if (recordFile(u"jmap/"_s + account + u'/' + partId + u'/' + blobId,
                   part[u"name"].toString(), part[u"type"].toString(), size,
                   blob || sameHost))
      selectedId_ = blobId;
    if (result_.body.moreAttachments)
      break;
  }
  if (selectingFile()) {
    if (!selectFile())
      return false;
    if (blob) {
      const auto data =
          jmap(url, account, u"Blob/get"_s,
               {{"ids", QJsonArray{selectedId_}},
                {"properties", QJsonArray{"size", "data:asBase64"}}});
      const auto list = data[u"list"].toArray();
      if (list.size() != 1 || !data[u"notFound"].isArray() ||
          !data[u"notFound"].toArray().isEmpty())
        return false;
      const auto file = list.first().toObject();
      return file[u"id"] == selectedId_ &&
             (file[u"isTruncated"].isUndefined() ||
              !file[u"isTruncated"].toBool(true)) &&
             file[u"size"].toInteger(-1) ==
                 result_.body.attachments.first().size &&
             decodeFile(file[u"data:asBase64"], false);
    }
    auto endpoint = u"https://api.fastmail.com/jmap/download/"_s +
                    QString::fromLatin1(QUrl::toPercentEncoding(account)) +
                    u'/' +
                    QString::fromLatin1(QUrl::toPercentEncoding(selectedId_)) +
                    u"/attachment";
    if (download.endsWith(u"?type={type}"))
      endpoint += u"?type=application%2Foctet-stream";
    return rawFile(QUrl(endpoint));
  }
  if (!result_.body.attachments.isEmpty() &&
      message[u"textBody"].toArray().isEmpty() &&
      message[u"htmlBody"].toArray().isEmpty())
    return true;
  if (!message[u"bodyValues"].isObject())
    return false;
  const auto values = message[u"bodyValues"].toObject();

  // JMAP can list the same part in both projections. Only consume each
  // representation in its own MIME type, never a referenced file.
  QSet<QString> seen;
  const auto collect = [&](QJsonValue parts, QStringView type,
                           BodyParts &target) {
    if (!parts.isArray() || parts.toArray().size() > maxBodyParts)
      return false;
    for (const auto &part : parts.toArray()) {
      if (!part[u"type"].isString())
        return false;
      if (part[u"type"].toString().compare(type, Qt::CaseInsensitive) ||
          (!part[u"name"].isUndefined() && !part[u"name"].isNull()) ||
          (!part[u"disposition"].isUndefined() &&
           !part[u"disposition"].isNull() && part[u"disposition"] != "inline"))
        continue;
      const auto partId = part[u"partId"].toString();
      if (!identifier(partId) || seen.contains(partId))
        return false;
      seen.insert(partId);
      const auto value = values[partId].toObject();
      if (!value[u"isEncodingProblem"].isBool() ||
          value[u"isEncodingProblem"].toBool() ||
          !value[u"isTruncated"].isBool() || !value[u"value"].isString())
        target.reject(BodyParts::Invalid);
      else if (value[u"isTruncated"].toBool())
        target.reject(BodyParts::TooLarge);
      else
        target.append(value[u"value"].toString());
    }
    return true;
  };
  return collect(message[u"textBody"], u"text/plain", plain_) &&
         collect(message[u"htmlBody"], u"text/html", html_);
}

bool Operation::finishBody() {
  auto &body = result_.body;
  if (selectingFile()) {
    if (!body.file || cancelled() || deadline_.hasExpired())
      return false;
    if (request_.body->progress)
      request_.body->progress(100);
    return true;
  }
  if (html_.state == BodyParts::Ready && !html_.text.isEmpty()) {
    body.state = BodyState::Html;
    body.plainText = std::move(plain_.text);
    body.htmlText = std::move(html_.text);
  } else if (plain_.state == BodyParts::Ready ||
             html_.state == BodyParts::Ready) {
    body.state = BodyState::PlainText;
    body.plainText = std::move(plain_.text);
  } else if (plain_.state == BodyParts::Invalid ||
             html_.state == BodyParts::Invalid) {
    if (body.attachments.isEmpty())
      return false;
    body.state = BodyState::NoPlainText;
  } else if (plain_.state == BodyParts::TooLarge ||
             html_.state == BodyParts::TooLarge)
    body.state = BodyState::TooLarge;
  else
    body.state = BodyState::NoPlainText;
  return true;
}

// Gmail applies verificationStatus only to aliases. JMAP Identity/get
// advertises addresses the user may send from (RFC 8621 §6). Respect any
// additional restrictions returned by the provider.
bool usableIdentity(const QJsonObject &item, bool gmail) {
  const auto status = item[u"verificationStatus"];
  if (!status.isUndefined() && status != u"accepted"_s)
    return false;
  if (gmail && !item[u"isPrimary"].toBool() && status.isUndefined())
    return false;
  for (const auto &key : {u"isEnabled"_s, u"enabled"_s, u"isVerified"_s,
                          u"verified"_s, u"maySend"_s}) {
    if (item.contains(key) && item[key] != QJsonValue(true))
      return false;
  }
  for (const auto &key : {u"isDisabled"_s, u"disabled"_s}) {
    if (item.contains(key) && item[key] != QJsonValue(false))
      return false;
  }
  return true;
}

// Gmail accepts a native thread id only alongside matching reply headers and
// subject. Resolve the parent in the sending account. An imported Message-ID
// must never become a caller-supplied Gmail id or an arbitrary search query.
std::optional<Operation::GmailMatch>
Operation::gmailMatch(const QString &messageId, const QString &knownId,
                      bool sent) {
  static const QRegularExpression searchable(
      uR"(\A<[a-zA-Z0-9_.+=%-]+@[a-zA-Z0-9_.-]+>\z)"_s);
  if (!EmailThread::validId(messageId))
    return GmailMatch{};
  const auto messages = QString::fromLatin1(gmailBase) + u"messages";
  QString id = knownId;
  QString listedThread;
  if (id.isEmpty()) {
    if (!searchable.match(messageId).hasMatch())
      return GmailMatch{};
    auto url = messages + u"?maxResults=2&q=" +
               QString::fromLatin1(
                   QUrl::toPercentEncoding(u"rfc822msgid:"_s + messageId));
    if (sent)
      url += u"&labelIds=SENT";
    const auto page = fetch(QUrl(url));
    if (page.isEmpty() || page.contains(u"error"_s))
      return std::nullopt;
    const auto matches = page[u"messages"].toArray();
    if (matches.size() != 1 || page.contains(u"nextPageToken"_s))
      return GmailMatch{};
    id = matches.first()[u"id"].toString();
    listedThread = matches.first()[u"threadId"].toString();
  }
  if (!apiId(id))
    return GmailMatch{};

  const auto url =
      messages + u'/' + id +
      u"?format=metadata&fields=id,threadId,labelIds,payload/headers"
      "&metadataHeaders=Message-ID&metadataHeaders=" +
      (sent ? u"From"_s : u"Subject"_s);
  bool missing = false;
  const auto item = fetch(QUrl(url), {}, &missing);
  if (missing)
    return GmailMatch{};
  if (item.isEmpty() || item.contains(u"error"_s))
    return std::nullopt;
  const auto labels = item[u"labelIds"].toArray();
  const auto thread = item[u"threadId"].toString();
  const auto headers = item[u"payload"][u"headers"].toArray();
  if (item[u"id"] != id || labels.contains("DRAFT") ||
      (sent && !labels.contains("SENT")) ||
      (!listedThread.isEmpty() && listedThread != thread) ||
      headers.size() > 256)
    return GmailMatch{};

  ImapEnvelopeMetadata metadata;
  HeaderParsing::MimeHeaders parser{metadata, {}};
  QSet<QString> fields;
  for (const auto &entry : headers) {
    const auto name = entry[u"name"].toString().toLower();
    if (name != u"message-id" && name != (sent ? u"from" : u"subject"))
      continue;
    if (fields.contains(name) || !entry[u"value"].isString() ||
        !parser.add(name, entry[u"value"].toString()))
      return GmailMatch{};
    fields.insert(name);
  }
  if (metadata.rfcMessageId != messageId || fields.size() != 2)
    return GmailMatch{};
  return GmailMatch{id, thread, metadata.subject, metadata.sender};
}

QString conversationSubject(QString value) {
  static const QRegularExpression prefix(
      uR"(\A(?:re\s*:\s*)+)"_s, QRegularExpression::CaseInsensitiveOption);
  return value.trimmed().remove(prefix).trimmed();
}

// Only an explicit refusal permits another attempt. In particular a 5xx or a
// timeout after POST might follow acceptance, even when no id was returned.
SubmissionOutcome gmailRefusal(const ApiMailAdapter::Response &error) {
  switch (error.status) {
  case 401:
  case 429:
    return SubmissionOutcome::TemporaryFailure;
  case 403: {
    if (gmailRateLimited(error.body))
      return SubmissionOutcome::TemporaryFailure;
    return SubmissionOutcome::Rejected;
  }
  case 400:
  case 404:
  case 413:
  case 422:
    return SubmissionOutcome::Rejected;
  default:
    return SubmissionOutcome::Unknown;
  }
}

GmailResult Operation::submitGmail(const OutboundMessage &message,
                                   const QString &identityId,
                                   const std::function<bool()> &checkpoint) {
  const GmailResult rejected{SubmissionOutcome::Rejected, {}};
  const GmailResult temporary{SubmissionOutcome::TemporaryFailure, {}};
  if (!checkpoint || !EmailCredentialLease::validApiAccessToken(token_))
    return rejected;
  const auto sender = EmailIdentity::make(u"gmail", message.sender);
  if (!sender || sender->id != identityId)
    return rejected;
  const auto mime = privateSubmissionMime(message);
  if (!mime)
    return rejected;

  host_ = EmailCredentialLease::mailApiEndpoint(u"gmail-api"_s).host;
  deadline_ = QDeadlineTimer(60000);
  discoverIdentities(u"gmail-api"_s, {}, message.sender);
  if (!result_.identities)
    return temporary;
  if (!std::ranges::any_of(
          *result_.identities, [&](const SendingIdentity &entry) {
            return entry.id == identityId &&
                   entry.address.compare(message.sender, Qt::CaseInsensitive) ==
                       0;
          }))
    return rejected;

  QJsonObject resource;
  QString parentId;
  if (!message.inReplyTo.isEmpty()) {
    const auto parent = gmailMatch(message.inReplyTo, {}, false);
    if (!parent)
      return temporary;
    parentId = parent->id;
    if (apiId(parent->thread) && conversationSubject(parent->subject) ==
                                     conversationSubject(message.subject))
      resource.insert(u"threadId"_s, parent->thread);
  }
  resource.insert(u"raw"_s, QString::fromLatin1(mime->toBase64(
                                QByteArray::Base64UrlEncoding |
                                QByteArray::OmitTrailingEquals)));
  const auto payload = QJsonDocument(resource).toJson(QJsonDocument::Compact);
  if (cancelled() || deadline_.hasExpired() || !checkpoint())
    return temporary;
  ApiMailAdapter::Response error;
  const auto response =
      transfer(QUrl(QString::fromLatin1(gmailBase) + u"messages/send"), payload,
               nullptr, false, Payload::Mutation, &error);
  if (!response)
    return {gmailRefusal(error), {}};

  const auto sent = QJsonDocument::fromJson(*response).object();
  const auto id = sent[u"id"].toString();
  const auto thread = sent[u"threadId"];
  if (!apiId(id) || id == parentId || sent.contains(u"error"_s) ||
      (!thread.isUndefined() &&
       (!apiId(thread.toString()) || (resource.contains(u"threadId"_s) &&
                                      thread != resource[u"threadId"]))) ||
      (sent.contains(u"labelIds"_s) &&
       (!sent[u"labelIds"].toArray().contains("SENT") ||
        sent[u"labelIds"].toArray().contains("DRAFT"))))
    return {};
  return {SubmissionOutcome::Accepted, id};
}

GmailResult Operation::checkGmail(const QString &emailId,
                                  const QString &messageId,
                                  const QString &sender) {
  if (!EmailCredentialLease::validApiAccessToken(token_) ||
      !EmailIdentity::validAddress(sender))
    return {};
  host_ = EmailCredentialLease::mailApiEndpoint(u"gmail-api"_s).host;
  const auto sent = gmailMatch(messageId, emailId, true);
  if (!sent || sent->id.isEmpty() ||
      EmailRecipients::mailbox(sent->from)
              .address.compare(sender, Qt::CaseInsensitive) != 0)
    return {};
  return {SubmissionOutcome::Accepted, sent->id};
}

bool listComplete(const QJsonObject &value, qsizetype limit) {
  return value[u"notFound"] == QJsonArray{} && value[u"list"].isArray() &&
         value[u"list"].toArray().size() <= limit;
}

bool Operation::openSubmission(const QString &account, QJsonObject &session,
                               Filing &filing) {
  host_ = EmailCredentialLease::mailApiEndpoint(u"fastmail-jmap-mail"_s).host;
  deadline_ = QDeadlineTimer(60000);
  QUrl url;
  if (!EmailCredentialLease::validApiAccessToken(token_) || !apiId(account) ||
      !openFastmail(account, session, url) || submissionUrl_.isEmpty())
    return false;
  const auto folders =
      jmap(url, account, u"Mailbox/get"_s,
           {{"ids", QJsonValue::Null},
            {"properties", QJsonArray{"id", "role", "myRights", "name", "parentId"}}});
  QHash<QString, QString> paths;
  if (!listComplete(folders, maxFolders) || !fastmailPaths(folders[u"list"].toArray(), paths))
    return false;
  QSet<QString> ids;
  for (const auto &item : folders[u"list"].toArray()) {
    const auto id = item[u"id"].toString();
    if (!apiId(id) || ids.contains(id))
      return false;
    ids.insert(id);
    const auto role = item[u"role"].toString();
    if (role != u"sent" && role != u"drafts")
      continue;
    if (!paths.contains(id))
      return false;
    auto &destination = role == u"sent" ? filing.sent : filing.drafts;
    const auto rights = item[u"myRights"];
    if (!destination.isEmpty() || !rights[u"mayReadItems"].toBool() ||
        !rights[u"mayAddItems"].toBool() ||
        (role == u"drafts" && !rights[u"mayRemoveItems"].toBool()))
      return false;
    destination = id;
  }
  return !filing.drafts.isEmpty() && !filing.sent.isEmpty();
}

QJsonObject Operation::findEmail(const QString &account, const QString &emailId,
                                 const QString &messageId, QString *state) {
  const auto records =
      jmap(submissionUrl_, account, u"Email/get"_s,
           {{"ids", QJsonArray{emailId}},
            {"properties", QJsonArray{"id", "blobId", "messageId", "mailboxIds",
                                      "keywords"}}});
  if (!listComplete(records, 1))
    return {};
  if (state)
    *state = records[u"state"].toString();
  const auto email = records[u"list"][0].toObject();
  if (email[u"id"] != emailId ||
      email[u"messageId"] !=
          QJsonArray{messageId.mid(1, messageId.size() - 2)} ||
      !email[u"mailboxIds"].isObject() || !email[u"keywords"].isObject())
    return {};
  return email;
}

QJsonValue Operation::submissions(const QString &account,
                                  const QString &emailId) {
  const auto page =
      jmap(submissionUrl_, account, u"EmailSubmission/query"_s,
           {{"filter", QJsonObject{{"emailIds", QJsonArray{emailId}}}},
            {"limit", 2}});
  if (page[u"position"].toInteger(-1) != 0)
    return {};
  return page[u"ids"];
}

bool updatedEmail(const QJsonObject &result, const QString &emailId) {
  const auto updated = result[u"updated"][emailId];
  return (updated.isNull() || updated.isObject()) &&
         !result[u"notUpdated"].toObject().contains(emailId);
}

bool failedDelivery(const QJsonObject &record) {
  if (record[u"undoStatus"] == u"canceled"_s)
    return true;
  const auto statuses = record[u"deliveryStatus"].toObject();
  return std::ranges::any_of(statuses, [](const QJsonValue &value) {
    return value[u"delivered"] == u"no"_s;
  });
}

FastmailResult
Operation::submit(const QString &account, const OutboundMessage &message,
                  const QString &identityId,
                  const std::function<bool(const QString &)> &checkpoint) {
  constexpr FastmailResult temporary{SubmissionOutcome::TemporaryFailure};
  constexpr FastmailResult rejected{SubmissionOutcome::Rejected};
  if (!checkpoint || !EmailIdentity::validAddress(message.sender) ||
      QUuid::fromString(identityId).isNull() || message.recipients.isEmpty() ||
      message.mime.isEmpty() || message.mime.size() > EmailMime::maxBytes ||
      !message.messageId.startsWith(u'<') || !message.messageId.endsWith(u'>'))
    return rejected;
  QJsonArray recipients;
  QSet<QString> seen;
  for (const auto &address : message.recipients) {
    const auto mailbox = EmailRecipients::mailbox(address);
    if (mailbox.key.isEmpty() || mailbox.address != address ||
        seen.contains(mailbox.key))
      return rejected;
    seen.insert(mailbox.key);
    recipients.append(QJsonObject{{"email", address}});
  }

  Filing filing;
  QJsonObject session;
  if (!openSubmission(account, session, filing))
    return temporary;
  const auto upload = session.value(u"uploadUrl").toString();
  if (upload != u"https://api.fastmail.com/jmap/upload/{accountId}/" &&
      upload != u"https://api.fastmail.com/jmap/upload/{accountId}")
    return rejected;
  const auto maxUpload = session.value(
      u"capabilities")[QString::fromLatin1(coreScope)][u"maxSizeUpload"];
  if (!maxUpload.isUndefined() && maxUpload.toInteger(-1) < message.mime.size())
    return rejected;

  // Resolve the exact reviewed identity again, including its provider key.
  // A replacement identity with the same address still requires a fresh review.
  const auto identities =
      jmap(submissionUrl_, account, u"Identity/get"_s,
           {{"ids", QJsonValue::Null},
            {"properties", QJsonArray{"id", "email", "name"}}});
  if (!listComplete(identities, 100))
    return temporary;
  QString senderId;
  QSet<QString> ids;
  for (const auto &row : identities[u"list"].toArray()) {
    const auto id = row[u"id"].toString();
    if (!apiId(id) || ids.contains(id))
      return rejected;
    ids.insert(id);
    const auto entry = EmailIdentity::make(id, row[u"email"].toString());
    if (entry && entry->id == identityId &&
        entry->address.compare(message.sender, Qt::CaseInsensitive) == 0 &&
        usableIdentity(row.toObject(), false))
      senderId = id;
  }
  if (senderId.isEmpty())
    return rejected;

  const QUrl target(QString(upload).replace(u"{accountId}"_s, account),
                    QUrl::StrictMode);
  const auto uploaded =
      fetch(target, message.mime, nullptr, false, Payload::Upload);
  const auto blob = uploaded[u"blobId"].toString();
  if (uploaded[u"accountId"] != account || !apiId(blob) ||
      uploaded[u"type"] != u"message/rfc822"_s ||
      uploaded[u"size"].toInteger(-1) != message.mime.size())
    return temporary;

  const QJsonObject draft{
      {"blobId", blob},
      {"mailboxIds", QJsonObject{{filing.drafts, true}}},
      {"keywords", QJsonObject{{"$draft", true}, {"$seen", true}}}};
  const auto imported = jmap(submissionUrl_, account, u"Email/import"_s,
                             {{"emails", QJsonObject{{"draft", draft}}}});
  const auto created = imported[u"created"][u"draft"];
  const auto error = imported[u"notCreated"][u"draft"];
  QString emailId;
  if (created.isObject() && error.isUndefined()) {
    emailId = created[u"id"].toString();
    if (!apiId(emailId) || created[u"blobId"] != blob ||
        created[u"size"].toInteger(-1) != message.mime.size())
      return rejected;
  } else if (created.isUndefined() && error[u"type"] == u"alreadyExists"_s) {
    // After a rejected send the original draft may still exist. Message-ID
    // alone is insufficient: an edited draft could share that header.
    emailId = error[u"existingId"].toString();
    if (!apiId(emailId))
      return rejected;
    const auto existing = findEmail(account, emailId, message.messageId);
    if (existing[u"blobId"] != blob ||
        !existing[u"keywords"][u"$draft"].toBool() ||
        existing[u"mailboxIds"] != QJsonObject{{filing.drafts, true}} ||
        submissions(account, emailId) != QJsonArray{})
      return rejected;
  } else {
    return error[u"type"] == u"invalidEmail"_s ? rejected : temporary;
  }

  const QJsonObject envelope{
      {"mailFrom", QJsonObject{{"email", message.sender}}},
      {"rcptTo", recipients}};
  const QJsonObject submission{
      {"emailId", emailId}, {"identityId", senderId}, {"envelope", envelope}};
  if (cancelled() || deadline_.hasExpired() || !checkpoint(emailId))
    return temporary;
  SubmissionResponse receipt;
  const auto response =
      jmap(submissionUrl_, account, u"EmailSubmission/set"_s,
           {{"create", QJsonObject{{"send", submission}}},
            {"onSuccessUpdateEmail", QJsonObject{{"#send", filing.patch()}}}},
           &receipt);

  // RFC 8620 §3.6.2. A method error applies to the entire request. Never
  // infer rejection from a serverPartialFail or from an unknown error.
  const auto &reason = receipt.methodError;
  if (reason == u"serverUnavailable" || reason == u"serverFail" ||
      reason == u"rateLimit" || reason == u"stateMismatch")
    return temporary;
  if (reason == u"forbidden" || reason == u"accountNotFound" ||
      reason == u"accountReadOnly" || reason == u"accountNotSupportedByMethod" ||
      reason == u"invalidArguments" || reason == u"unknownMethod" ||
      reason == u"requestTooLarge")
    return rejected;

  // From this point, any ambiguity must leave the reservation in place.
  const auto &update = receipt.update;
  const auto success = response[u"created"][u"send"];
  const auto failure = response[u"notCreated"][u"send"];
  if (success.isObject() && apiId(success[u"id"].toString()) &&
      failure.isUndefined() &&
      (success[u"emailId"].isUndefined() || success[u"emailId"] == emailId))
    return {SubmissionOutcome::Accepted, updatedEmail(update, emailId),
            failedDelivery(success.toObject())};
  const auto creations = response[u"created"];
  if ((creations.isUndefined() || creations.isNull() ||
       (creations.isObject() && creations.toObject().isEmpty())) &&
      response[u"notCreated"].toObject().size() == 1 && failure.isObject() &&
      update[u"updated"].toObject().isEmpty()) {
    const auto type = failure[u"type"].toString();
    if (type == u"rateLimit" || type == u"serverFail" ||
        type == u"serverUnavailable")
      return temporary;
    if (type == u"invalidEmail" || type == u"invalidProperties" ||
        type == u"tooManyRecipients" || type == u"noRecipients" ||
        type == u"invalidRecipients" || type == u"forbiddenMailFrom" ||
        type == u"forbiddenFrom" || type == u"forbiddenToSend" ||
        type == u"forbidden" || type == u"tooLarge" || type == u"overQuota")
      return rejected;
  }
  return {};
}

FastmailResult Operation::check(const QString &account, const QString &emailId,
                                const QString &messageId) {
  Filing filing;
  QJsonObject session;
  if (!apiId(emailId) || !messageId.startsWith(u'<') ||
      !messageId.endsWith(u'>') || !openSubmission(account, session, filing))
    return {};
  QString emailState;
  const auto email = findEmail(account, emailId, messageId, &emailState);
  if (email.isEmpty())
    return {};
  const auto memberships = email[u"mailboxIds"].toObject();
  const bool filed = memberships.value(filing.sent).toBool() &&
                     !memberships.contains(filing.drafts) &&
                     !email[u"keywords"].toObject().contains(u"$draft"_s);
  const auto matches = submissions(account, emailId);
  // A server may discard the submission record immediately after delivery.
  if (matches == QJsonArray{} && filed)
    return {SubmissionOutcome::Accepted, true, false, true};
  const auto ids = matches.toArray();
  if (ids.size() != 1 || !apiId(ids.at(0).toString()))
    return {};
  const auto records =
      jmap(submissionUrl_, account, u"EmailSubmission/get"_s,
           {{"ids", ids},
            {"properties",
             QJsonArray{"id", "emailId", "undoStatus", "deliveryStatus"}}});
  const auto submission = records[u"list"][0].toObject();
  const auto status = submission[u"undoStatus"].toString();
  if (!listComplete(records, 1) || submission[u"id"] != ids.at(0) ||
      submission[u"emailId"] != emailId ||
      (status != u"pending" && status != u"final" && status != u"canceled"))
    return {};

  FastmailResult result{SubmissionOutcome::Accepted, filed,
                        failedDelivery(submission)};
  // Repair only a confirmed submission still in Drafts. Never change a
  // message the user already moved elsewhere or canceled at the provider.
  if (!filed && status != u"canceled" && identifier(emailState) &&
      memberships == QJsonObject{{filing.drafts, true}} &&
      email[u"keywords"][u"$draft"].toBool()) {
    const auto update =
        jmap(submissionUrl_, account, u"Email/set"_s,
             {{"ifInState", emailState},
              {"update", QJsonObject{{emailId, filing.patch()}}}});
    result.filed = updatedEmail(update, emailId);
  }
  return result;
}

void Operation::discoverIdentities(const QString &kind, const QString &account,
                                   QStringView submittingAs) {
  if (kind == u"microsoft-graph-mail") {
    // Microsoft account subjects and sign-in names are not sending
    // addresses. Only the mailbox returned by the signed-in user is eligible.
    const auto user = fetch(QUrl(u"https://graph.microsoft.com/v1.0/me?$select=id,mail,displayName"_s));
    if (user.isEmpty() || user.contains(u"error"_s))
      return;
    const auto id = user[u"id"].toString();
    const auto identity = EmailIdentity::make(id, user[u"mail"].toString(),
                                               user[u"displayName"].toString(), true);
    if (identity && GraphSubmission::validId(id))
      result_.identities = QList<SendingIdentity>{*identity};
    else
      result_.identities = QList<SendingIdentity>{};
    return;
  }
  const bool gmail = kind == u"gmail-api";
  QJsonValue rows;
  if (gmail) {
    const QUrl url(QString::fromLatin1(gmailBase) +
                   u"settings/sendAs?fields=sendAs(sendAsEmail,displayName,"
                   "isPrimary,isDefault,verificationStatus)");
    const auto response = fetch(url);
    if (response.contains(u"error"_s))
      return;
    rows = response[u"sendAs"];
  } else if (!submissionUrl_.isEmpty()) {
    const auto response =
        jmap(submissionUrl_, account, u"Identity/get"_s,
             {{"ids", QJsonValue::Null},
              {"properties", QJsonArray{"id", "email", "name"}}});
    if (!response[u"notFound"].isArray() ||
        !response[u"notFound"].toArray().isEmpty())
      return;
    rows = response[u"list"];
  }
  if (!rows.isArray() || rows.toArray().size() > 100 || deadline_.hasExpired())
    return;
  QList<SendingIdentity> entries;
  QSet<QString> jmapIds;
  QString preferred, primary;
  bool sawSender = false;
  for (const auto &row : rows.toArray()) {
    const auto item = row.toObject();
    // Discovery can coalesce duplicates for display. A send requires one
    // unambiguous provider row, including any revoked or pending entries.
    if (!submittingAs.isEmpty() &&
        item[u"sendAsEmail"].toString().compare(submittingAs,
                                                Qt::CaseInsensitive) == 0) {
      if (sawSender)
        return;
      sawSender = true;
    }
    if (!usableIdentity(item, gmail))
      continue;
    const auto providerId = gmail ? u"gmail"_s : item[u"id"].toString();
    if (!identifier(providerId, 256))
      continue;
    if (!gmail) {
      if (jmapIds.contains(providerId))
        return; // One immutable JMAP ID cannot identify two senders.
      jmapIds.insert(providerId);
    }
    const auto email = item[gmail ? u"sendAsEmail"_s : u"email"_s].toString();
    const auto name = item[gmail ? u"displayName"_s : u"name"_s].toString();
    const auto identity = EmailIdentity::make(providerId, email, name);
    if (!identity)
      continue;
    const auto key = email.toLower();
    if (gmail && item[u"isPrimary"].toBool()) {
      if (!primary.isEmpty() && primary != key)
        return;
      primary = key;
    }
    if (gmail ? item[u"isDefault"].toBool()
              : email.compare(username_, Qt::CaseInsensitive) == 0) {
      if (!preferred.isEmpty() && preferred != key)
        return;
      preferred = key;
    }
    auto found = std::ranges::find_if(entries, [&](const auto &entry) {
      return entry.address.toLower() == key;
    });
    if (found == entries.end())
      entries.append(*identity);
    else if (identity->id < found->id)
      *found = *identity; // Stable choice across JMAP response reordering.
  }
  if (gmail && primary.isEmpty())
    return;
  if (preferred.isEmpty())
    preferred = primary;
  // JMAP supplies no default flag. If the username isn't a mailbox, keep
  // Automatic stable even when the server returns a different row order.
  if (preferred.isEmpty())
    std::ranges::sort(entries, [](const auto &a, const auto &b) {
      return a.address.compare(b.address, Qt::CaseInsensitive) < 0;
    });
  for (auto &entry : entries)
    entry.preferred = entry.address.toLower() == preferred;
  if (EmailIdentity::valid(entries))
    result_.identities = std::move(entries);
}

bool Operation::updateMessages(const QString &kind, const QString &account) {
  const bool graph = kind == u"microsoft-graph-mail";
  const bool fastmail = kind == u"fastmail-jmap-mail";
  const auto validId = graph ? GraphSubmission::validId : apiId;
  const auto &move = request_.move;
  const auto &source = request_.folderServerIdentity;
  const auto invalid = [&] {
    failure_ = Status::Invalid;
    return false;
  };
  if (request_.expectedUidValidity != 1 || request_.body || request_.sent ||
      request_.mode != ImapPageMode::Newest || request_.firstUid != 1 ||
      request_.inventoryOnly || request_.discoverIdentities ||
      !request_.role.isEmpty() || !request_.pageToken.isEmpty() ||
      !request_.sentEmailId.isEmpty() || !validId(source) ||
      (fastmail && !identifier(account)) || (move && request_.flags))
    return invalid();

  QVector<MoveTarget> targets;
  if (move) {
    if (move->destinationValidity != 1 || !validId(move->destination) ||
        source == move->destination || !Organization::validAction(move->action))
      return invalid();
    targets = move->targets;
  } else {
    if (request_.flags->targets.size() > maximumFlagTargets)
      return invalid();
    for (const auto &item : request_.flags->targets)
      targets.append(MoveTarget{item.uid, item.nativeId});
  }
  if (targets.isEmpty() || targets.size() > (move ? Organization::groupLimit : maximumFlagTargets))
    return invalid();

  // Validate the entire group before the first write. The native id and
  // its local UID must be the same pair the header adapter published.
  for (const auto &target : std::as_const(targets)) {
    if (!validId(target.nativeId) || target.uid != messageUid(target.nativeId) ||
        uids_.contains(target.uid))
      return invalid();
    uids_.insert(target.uid);
    if (move && move->action == u"undo" && !graph) {
      const auto validMembership = [](const QStringList &list, const QString &folder) {
        return list.size() <= maxFolders && list.contains(folder) &&
               std::ranges::all_of(list, apiId) && std::ranges::is_sorted(list) &&
               std::adjacent_find(list.begin(), list.end()) == list.end();
      };
      if (!validMembership(target.expectedMembership, source) ||
          !validMembership(target.restoreMembership, move->destination) ||
          target.expectedMembership == target.restoreMembership)
        return invalid();
    } else if (!target.expectedMembership.isEmpty() || !target.restoreMembership.isEmpty())
      return invalid();
  }
  if (graph)
    return updateGraph(targets);
  if (fastmail)
    return updateFastmail(account, targets);
  if (kind == u"gmail-api")
    return move ? gmailMoves() : gmailFlags();
  return invalid();
}

bool Operation::gmailFlags() {
  const auto &flags = *request_.flags;
  const auto label = flags.seen ? u"UNREAD"_s : u"STARRED"_s;
  const bool add = flags.seen ? !flags.value : flags.value;
  const auto key = add ? u"addLabelIds"_s : u"removeLabelIds"_s;
  const auto patch = QJsonDocument(QJsonObject{{key, QJsonArray{label}}})
                         .toJson(QJsonDocument::Compact);
  const auto validLabels = [&](const QJsonValue &labels) {
    return gmailLabelList(labels, request_.folderServerIdentity) &&
           std::ranges::all_of(labels.toArray(), [](const QJsonValue &id) {
             return apiId(id.toString());
           });
  };
  // Each selected message can require two sequential round trips. Allow
  // two full groups to finish within the client's two-minute page limit.
  deadline_ = QDeadlineTimer(50000);
  remainingRequests_ = 2 * flags.targets.size();
  for (const auto &target : flags.targets) {
    const auto url = QString::fromLatin1(gmailBase) + u"messages/" + target.nativeId;
    // A label can disappear between loading the local page and the action.
    // Check the current membership without fetching the body or headers.
    bool missing = false;
    const auto before = fetch(QUrl(url + u"?format=minimal&fields=id,labelIds"),
                              {}, &missing);
    if (missing) {
      failure_ = Status::FolderUnavailable;
      continue;
    }
    if (before[u"id"] != target.nativeId || !validLabels(before[u"labelIds"]))
      return false;
    const auto labels = before[u"labelIds"].toArray();
    if (labels.contains(label) != add) {
      if (!gmailMember(labels, request_.folderServerIdentity)) {
        failure_ = Status::FolderUnavailable;
        continue;
      }
      const auto after = fetch(QUrl(url + u"/modify?fields=id,labelIds"), patch,
                               &missing, false, Payload::Mutation);
      if (missing) {
        failure_ = Status::FolderUnavailable;
        continue;
      }
      if (after[u"id"] != target.nativeId || !validLabels(after[u"labelIds"]) ||
          after[u"labelIds"].toArray().contains(label) != add)
        return false;
    }
    result_.flags.confirmed.insert(target.uid);
  }
  return result_.flags.confirmed.size() == flags.targets.size();
}

// A label operation is a single messages.modify request, including moves to
// and from Trash. Never delete a message or replace all its labels. Preserve
// independent flag edits even when undoing the last folder operation.
std::optional<QStringList> gmailMembership(const QJsonObject &item, const QString &id,
                                          const QString &folder) {
  const auto labels = item[u"labelIds"];
  if (item[u"id"] != id || !gmailLabelList(labels, folder) ||
      labels.toArray().size() > maxFolders)
    return {};
  QStringList result;
  for (const auto &label : labels.toArray()) {
    const auto name = label.toString();
    if (!apiId(name) || name == gmailArchive || result.contains(name))
      return {};
    result.append(name);
  }
  if (gmailArchived(labels.toArray()))
    result.append(gmailArchive);
  if (result.size() > maxFolders)
    return {};
  result.sort();
  return result;
}

bool Operation::gmailMoves() {
  const auto &move = *request_.move;
  const auto &from = request_.folderServerIdentity;
  const auto &to = move.destination;
  const auto inbox = u"INBOX"_s;
  const auto trash = u"TRASH"_s;
  const auto spam = u"SPAM"_s;
  const bool classify = Organization::classification(move.action);
  const auto role = [](const QString &id) {
    return Organization::role(u"gmail-api", id, {});
  };
  const auto retainFlags = [](QStringList labels, const QStringList &current) {
    for (const auto &name : {u"UNREAD"_s, u"STARRED"_s}) {
      labels.removeOne(name);
      if (current.contains(name))
        labels.append(name);
    }
    labels.sort();
    return labels;
  };
  const bool undo = move.action == u"undo";
  if (!Organization::allows(move.action, role(from), role(to))) {
    result_.move.unsupported = true;
    return false;
  }
  deadline_ = QDeadlineTimer(50000);
  remainingRequests_ = 2 * move.targets.size();
  for (const auto &target : move.targets) {
    const auto url = QString::fromLatin1(gmailBase) + u"messages/" + target.nativeId;
    bool missing = false;
    const auto item = fetch(QUrl(url + u"?format=minimal&fields=id,labelIds"), {}, &missing);
    if (missing) {
      failure_ = Status::FolderUnavailable;
      continue;
    }
    const auto before = gmailMembership(item, target.nativeId, from);
    if (!before)
      return false;
    if (!before->contains(from) || (undo && *before != retainFlags(target.expectedMembership, *before)) ||
        (before->contains(trash) && from != trash)) {
      failure_ = Status::FolderUnavailable;
      continue;
    }
    if (before->contains(u"DRAFT"_s) || (before->contains(spam) && from != spam) ||
        ((to == gmailArchive || move.action == u"junk") && before->contains(u"SENT"_s))) {
      result_.move.unsupported = true;
      continue;
    }

    QStringList desired = *before;
    if (undo)
      desired = retainFlags(target.restoreMembership, *before);
    else if (to == trash || move.action == u"junk") {
      // Keep the user's labels. Gmail hides spam from normal label queries.
      desired.removeOne(inbox);
      desired << to;
    } else {
      desired.removeOne(from);
      if (!desired.contains(to))
        desired << to;
    }
    desired.removeOne(gmailArchive);
    if (gmailArchived(QJsonArray::fromStringList(desired)))
      desired << gmailArchive;
    desired.sort();
    if (!desired.contains(to) || desired == *before || desired.size() > maxFolders ||
        (undo && desired != retainFlags(target.restoreMembership, *before))) {
      result_.move.unsupported = true;
      continue;
    }

    const auto difference = [](const QStringList &a, const QStringList &b) {
      QStringList result;
      for (const auto &id : a)
        if (id != gmailArchive && !b.contains(id))
          result.append(id);
      return result;
    };
    const auto add = difference(desired, *before);
    const auto remove = difference(*before, desired);
    const auto mutableLabel = [&](const QString &label) {
      return label == inbox || label == trash || (classify && label == spam) ||
             (role(label) == u"label" && (label == from || label == to));
    };
    if (!std::ranges::all_of(add, mutableLabel) || !std::ranges::all_of(remove, mutableLabel)) {
      result_.move.unsupported = true;
      continue;
    }
    QJsonObject changes;
    if (!add.isEmpty())
      changes["addLabelIds"] = QJsonArray::fromStringList(add);
    if (!remove.isEmpty())
      changes["removeLabelIds"] = QJsonArray::fromStringList(remove);
    const auto modified = fetch(QUrl(url + u"/modify?fields=id,labelIds"),
        QJsonDocument(changes).toJson(QJsonDocument::Compact), &missing, false, Payload::Mutation);
    if (missing) {
      failure_ = Status::FolderUnavailable;
      continue;
    }
    const auto after = gmailMembership(modified, target.nativeId, to);
    if (!after || *after != desired)
      return false;
    result_.move.uncertain = false;
    result_.move.confirmed.append(MoveReceipt{target.uid, target.uid, target.nativeId,
                                               *before, *after});
  }
  return result_.move.confirmed.size() == move.targets.size();
}

bool Operation::updateGraph(const QVector<MoveTarget> &targets) {
  const auto &move = request_.move;
  const auto &flags = request_.flags;
  const bool report = move && Organization::classification(move->action);
  const auto path = u"/me/mailFolders/"_s +
      QString::fromLatin1(QUrl::toPercentEncoding(request_.folderServerIdentity)) +
      u"/messages/";
  const QJsonObject headers{{"Content-Type", "application/json"},
                            {"Prefer", "IdType=\"ImmutableId\""}};
  QJsonObject body;
  QString fields;
  if (report) {
    const bool junk = move->action == u"junk";
    const auto wellKnown = [](QStringView name) {
      return QUrl(QString::fromLatin1(graphBase) + u'/' + name.toString() + u"?$select=id");
    };
    const auto folder = fetch(wellKnown(u"junkemail"));
    if (folder.isEmpty())
      return false;
    if (folder[u"id"] != (junk ? move->destination : request_.folderServerIdentity))
      return staleMessage();
    if (!junk) {
      const auto inbox = fetch(wellKnown(u"inbox"));
      if (inbox.isEmpty())
        return false;
      if (inbox[u"id"] != move->destination)
        return staleMessage();
    }
    body = QJsonObject{{"IsMessageMoveRequested", true},
                       {"ReportAction", junk ? u"junk"_s : u"notJunk"_s}};
    fields = u"/reportMessage?$select=id,parentFolderId"_s;
  } else if (move) {
    body = QJsonObject{{"destinationId", move->destination}};
    fields = u"/move?$select=id,parentFolderId"_s;
  } else if (flags->seen) {
    body = QJsonObject{{"isRead", flags->value}};
    fields = u"?$select=id,parentFolderId,isRead"_s;
  } else {
    const auto status = flags->value ? u"flagged"_s : u"notFlagged"_s;
    body = QJsonObject{{"flag", QJsonObject{{"flagStatus", status}}}};
    fields = u"?$select=id,parentFolderId,flag"_s;
  }
  // Graph limits a JSON batch to 20 requests. Responses can be returned in
  // any order and a 200 for the batch says nothing about individual writes.
  for (qsizetype start = 0; start < targets.size(); start += 20) {
    QJsonArray requests, checks;
    QHash<QString, FlagTarget> pending;
    const auto end = std::min<qsizetype>(start + 20, targets.size());
    for (auto i = start; i < end; ++i) {
      const auto &target = targets.at(i);
      const auto id = QString::number(i + 1);
      const auto encodedId = QString::fromLatin1(QUrl::toPercentEncoding(target.nativeId));
      const auto url = (report ? u"/me/messages/"_s : path) + encodedId + fields;
      if (report) {
        checks.append(QJsonObject{{"id", id}, {"method", "GET"}, {"headers", headers},
            {"url", path + encodedId + u"?$select=id,parentFolderId,isDraft"}});
      }
      requests.append(QJsonObject{{"id", id}, {"method", move ? "POST" : "PATCH"},
                                  {"url", url}, {"headers", headers}, {"body", body}});
      pending.insert(id, {target.uid, target.nativeId});
    }
    const QUrl endpoint(u"https://graph.microsoft.com/v1.0/$batch"_s);
    if (report) {
      // reportMessage is mailbox-wide. Check source membership first so a
      // stale folder view cannot report a message that has since moved.
      const auto lookup = QJsonDocument(QJsonObject{{"requests", checks}})
                              .toJson(QJsonDocument::Compact);
      const auto rows = fetch(endpoint, lookup)[u"responses"].toArray();
      if (rows.size() != pending.size())
        return false;
      auto unverified = pending;
      for (const auto &row : rows) {
        const auto target = unverified.take(row[u"id"].toString());
        const auto status = row[u"status"].toInt();
        const auto item = row[u"body"].toObject();
        if (status == 401 || status == 403) {
          failure_ = Status::AuthenticationRejected;
          return false;
        }
        if (!target.uid || status != 200 || item[u"id"] != target.nativeId ||
            item[u"parentFolderId"] != request_.folderServerIdentity ||
            item[u"isDraft"] != QJsonValue(false))
          return staleMessage();
      }
    }
    const auto payload = QJsonDocument(QJsonObject{{"requests", requests}})
                             .toJson(QJsonDocument::Compact);
    const auto batch = fetch(endpoint, payload, nullptr, false, Payload::Mutation);
    const auto replies = batch[u"responses"].toArray();
    if (replies.size() != pending.size())
      return false;
    QSet<quint64> confirmed;
    bool uncertain = false;
    for (const auto &reply : replies) {
      const auto target = pending.take(reply[u"id"].toString());
      if (!target.uid)
        return false;
      const auto code = reply[u"status"].toInt();
      if (code == 401 || code == 403) {
        if (move)
          result_.move.permissionDenied = true;
        else
          result_.flags.permissionDenied = true;
        failure_ = Status::AuthenticationRejected;
        continue;
      }
      if (code == 404)
        failure_ = Status::FolderUnavailable;
      const auto item = reply[u"body"].toObject();
      if (move) {
        if (code == (report ? 200 : 201) && item[u"id"] == target.nativeId &&
            item[u"parentFolderId"] == move->destination)
          confirmed.insert(target.uid);
        else if (code < 400 || code >= 500 || code == 408)
          uncertain = true;
      } else if (code == 200 && item[u"id"] == target.nativeId &&
                 item[u"parentFolderId"] == request_.folderServerIdentity &&
                 (flags->seen ? item[u"isRead"] == body[u"isRead"]
                              : item[u"flag"][u"flagStatus"] == body[u"flag"][u"flagStatus"]))
        confirmed.insert(target.uid);
    }
    if (move) {
      result_.move.uncertain = uncertain;
      for (auto i = start; i < end; ++i) {
        const auto &target = targets.at(i);
        if (confirmed.contains(target.uid))
          result_.move.confirmed.append(MoveReceipt{target.uid, target.uid, target.nativeId});
      }
    } else {
      result_.flags.confirmed.unite(confirmed);
    }
    if (confirmed.size() != requests.size())
      return false;
  }
  return true;
}

bool Operation::updateFastmail(const QString &account, const QVector<MoveTarget> &targets) {
  const auto &flags = request_.flags;
  const auto &move = request_.move;
  const auto &source = request_.folderServerIdentity;
  const bool classify = move && Organization::classification(move->action);
  auto &denied = move ? result_.move.permissionDenied : result_.flags.permissionDenied;
  QJsonObject session;
  QUrl url;
  if (!openFastmail(account, session, url))
    return false;
  if (session[u"accounts"][account][u"isReadOnly"] != QJsonValue(false)) {
    failure_ = Status::AuthenticationRejected;
    return false;
  }
  const auto boxes = jmap(url, account, u"Mailbox/get"_s,
      {{"ids", QJsonValue::Null}, {"properties", QJsonArray{"id", "myRights", "role", "name", "parentId"}}});
  const auto mailboxes = boxes[u"list"].toArray();
  QHash<QString, QString> paths;
  if (!fastmailPaths(mailboxes, paths) || boxes[u"notFound"] != QJsonArray{})
    return false;
  QHash<QString, QJsonObject> rights;
  QHash<QString, QString> roles;
  for (const auto &box : mailboxes) {
    const auto id = box[u"id"].toString();
    if (!apiId(id) || rights.contains(id))
      return false;
    rights.insert(id, box[u"myRights"].toObject());
    roles.insert(id, box[u"role"].toString());
  }
  if (!paths.contains(source) || (move && !paths.contains(move->destination)))
    return staleMessage();
  const auto allowed = [&](const QString &id, QStringView operation) {
    const auto box = rights.value(id);
    return box[u"mayReadItems"].toBool() && box[operation].toBool();
  };
  const auto flagRight = flags && flags->seen ? u"maySetSeen"_s : u"maySetKeywords"_s;
  if (!allowed(source, move ? u"mayReadItems"_s : flagRight)) {
    failure_ = Status::AuthenticationRejected;
    return false;
  }
  const auto role = [&](const QString &id) {
    return Organization::role(u"fastmail-jmap-mail", id, imapSpecialUseCode(standardRole(roles.value(id))));
  };
  if (move && !Organization::allows(move->action, role(source), role(move->destination)))
    return staleMessage();

  const auto core = session[u"capabilities"][QString::fromLatin1(coreScope)];
  const auto size = std::min<qsizetype>({
      move ? Organization::groupLimit : maximumFlagTargets,
      core[u"maxObjectsInGet"].toInt(maximumFlagTargets),
      core[u"maxObjectsInSet"].toInt(maximumFlagTargets)});
  if (size < 1)
    return false;
  for (qsizetype start = 0; start < targets.size(); start += size) {
    QJsonArray ids;
    QHash<QString, const MoveTarget *> pending;
    const auto end = std::min<qsizetype>(start + size, targets.size());
    for (auto i = start; i < end; ++i) {
      const auto &target = targets.at(i);
      ids.append(target.nativeId);
      pending.insert(target.nativeId, &target);
    }
    const auto emails = jmap(url, account, u"Email/get"_s,
        {{"ids", ids}, {"properties", QJsonArray{"id", "mailboxIds"}}});
    const auto state = emails[u"state"].toString();
    if (!identifier(state) || !emails[u"list"].isArray() || !emails[u"notFound"].isArray())
      return false;
    for (const auto &id : emails[u"notFound"].toArray()) {
      if (!pending.remove(id.toString()))
        return false;
      failure_ = Status::FolderUnavailable;
    }
    QJsonObject changes;
    QHash<QString, MoveReceipt> receipts;
    for (const auto &email : emails[u"list"].toArray()) {
      const auto id = email[u"id"].toString();
      const auto *target = pending.take(id);
      const auto owners = email[u"mailboxIds"].toObject();
      if (!target || owners.isEmpty() || owners.size() > maxFolders ||
          !std::ranges::all_of(owners, [](const QJsonValue &value) { return value == true; }))
        return false;
      if (!owners.contains(source) || !mailMemberships(owners, paths) ||
          !std::ranges::all_of(target->restoreMembership, [&](const auto &box) {
            return paths.contains(box);
          })) {
        failure_ = Status::FolderUnavailable;
        continue;
      }
      const auto before = owners.keys();
      if (flags) {
        // RFC 8621 §2. A keyword change requires rights in every mailbox.
        if (!std::ranges::all_of(before, [&](const auto &box) { return allowed(box, flagRight); })) {
          denied = true;
          continue;
        }
        const auto keyword = flags->seen ? u"keywords/$seen"_s : u"keywords/$flagged"_s;
        changes.insert(id, QJsonObject{{keyword, flags->value ? QJsonValue(true) : QJsonValue::Null}});
        continue;
      }

      if (role(source) != u"junk" && std::ranges::any_of(before, [&](const auto &box) {
            return roles.value(box) == u"junk";
          })) {
        // A retained alias is not authority to release a message from Junk.
        failure_ = Status::FolderUnavailable;
        continue;
      }
      // Move only the selected membership. Trash removes all existing
      // memberships, so its inverse must restore the full original set.
      QStringList after = before;
      if (move->action == u"undo") {
        if (before != target->expectedMembership) {
          failure_ = Status::FolderUnavailable;
          continue;
        }
        after = target->restoreMembership;
      } else {
        if (move->action == u"trash")
          after.clear();
        else
          after.removeOne(source);
        if (move->action == u"junk") {
          if (std::ranges::any_of(before, [&](const auto &box) {
                const auto &name = roles.value(box);
                return name == u"sent" || name == u"drafts" || name == u"trash";
              })) {
            failure_ = Status::FolderUnavailable;
            continue;
          }
          after.removeIf([&](const auto &box) { return roles.value(box) == u"inbox"; });
        }
        if (!after.contains(move->destination))
          after.append(move->destination);
        after.sort();
      }
      QJsonObject patch;
      bool writable = true;
      if (classify) {
        // Include the paired keyword update in the same state-guarded write.
        // A stale or refused report must not silently become a folder move.
        const auto mayMark = [&](const auto &box) { return allowed(box, u"maySetKeywords"); };
        writable = std::ranges::all_of(before, mayMark) && mayMark(move->destination);
        const bool junk = move->action == u"junk";
        patch.insert(u"keywords/$junk"_s, junk ? QJsonValue(true) : QJsonValue::Null);
        patch.insert(u"keywords/$notjunk"_s, junk ? QJsonValue::Null : QJsonValue(true));
      }
      for (const auto &box : before) {
        if (after.contains(box))
          continue;
        writable &= allowed(box, u"mayRemoveItems");
        patch.insert(u"mailboxIds/"_s + box, QJsonValue::Null);
      }
      for (const auto &box : std::as_const(after)) {
        if (before.contains(box))
          continue;
        writable &= allowed(box, u"mayAddItems");
        patch.insert(u"mailboxIds/"_s + box, true);
      }
      if (!writable || !allowed(move->destination, u"mayReadItems")) {
        denied = true;
        continue;
      }
      receipts.insert(id, {target->uid, target->uid, id, before, after});
      changes.insert(id, patch);
    }
    if (!pending.isEmpty())
      return false;
    if (changes.isEmpty())
      continue;
    const auto response = jmap(url, account, u"Email/set"_s,
                               {{"ifInState", state}, {"update", changes}});
    const auto errors = response[u"notUpdated"];
    if (response.isEmpty() ||
        !(errors.isUndefined() || errors.isNull() || errors.isObject()))
      return false;
    bool uncertain = false;
    for (auto it = changes.constBegin(); it != changes.constEnd(); ++it) {
      const auto id = it.key();
      if (updatedEmail(response, id)) {
        if (move)
          result_.move.confirmed.append(receipts.value(id));
        else
          result_.flags.confirmed.insert(messageUid(id));
      } else if (errors[id][u"type"] == u"forbidden"_s)
        denied = true;
      else if (errors[id][u"type"] == u"notFound"_s)
        failure_ = Status::FolderUnavailable;
      else if (errors[id][u"type"].toString().isEmpty())
        uncertain = true;
      if (errors.toObject().contains(id) && response[u"updated"].toObject().contains(id))
        uncertain = true;
    }
    if (move) {
      result_.move.uncertain = uncertain;
      if (uncertain)
        return false;
    }
  }
  return (move ? result_.move.confirmed.size() : result_.flags.confirmed.size()) == targets.size();
}

ImapSyncResult Operation::run(const QString &kind, const QString &account) {
  host_ = EmailCredentialLease::mailApiEndpoint(kind).host;
  if (selectingFile())
    remainingBytes_ += maxReply;
  const bool valid =
      !host_.isEmpty() && limit_ > 0 && request_.maximumMessages <= 200 &&
      (request_.sentEmailId.isEmpty() ||
       (supportsSubmission(kind) && request_.role == u"sent" &&
        !request_.inventoryOnly && !request_.body &&
        request_.pageToken.isEmpty() && limit_ > 1 &&
        (kind == u"microsoft-graph-mail" ? GraphSubmission::validId(request_.sentEmailId)
                                          : apiId(request_.sentEmailId)))) &&
      (!request_.body ||
       (!request_.inventoryOnly && request_.role.isEmpty() &&
        request_.pageToken.isEmpty() && pathId(request_.body->nativeId) &&
        (!selectingFile() ||
         !QUuid::fromString(request_.body->attachmentId).isNull()) &&
        request_.body->uid == messageUid(request_.body->nativeId))) &&
      (request_.inventoryOnly ||
       (!request_.role.isEmpty()
            ? standardRole(request_.role) != Role::None
            : identifier(request_.folderServerIdentity))) &&
      (request_.pageToken.isEmpty() || identifier(request_.pageToken, 3072)) &&
      EmailCredentialLease::validApiAccessToken(token_);
  bool success = false;
  if (!valid)
    failure_ = Status::Invalid;
  else if (request_.flags || request_.move)
    success = updateMessages(kind, account);
  else if (kind == u"gmail-api")
    success = gmail();
  else if (kind == u"fastmail-jmap-mail" && identifier(account))
    success = fastmail(account);
  else if (kind == u"microsoft-graph-mail")
    success = graph();
  else
    failure_ = Status::Invalid;

  if (success && request_.body)
    success = finishBody();
  if (cancelled() || deadline_.hasExpired()) {
    success = false;
    failure_ = cancelled() ? Status::Cancelled : Status::TimedOut;
  }
  if (success && !result_.nextPageToken.isEmpty() &&
      (result_.nextPageToken == request_.pageToken ||
       !identifier(result_.nextPageToken, 3072))) {
    success = false;
    failure_ = Status::MalformedResponse;
  }
  // An optional lookup runs last. A timeout or denial must not discard a
  // valid mailbox page, but cancellation still stops the entire operation.
  if (success && request_.discoverIdentities && !request_.body &&
      request_.pageToken.isEmpty() && !request_.inventoryOnly &&
      EmailIdentity::supported(kind)) {
    remainingBytes_ = std::min<qsizetype>(remainingBytes_, 256 * 1024);
    deadline_ = std::min(deadline_, QDeadlineTimer(4000));
    discoverIdentities(kind, account);
    if (cancelled()) {
      success = false;
      failure_ = Status::Cancelled;
    }
  }
  if (!success) {
    // Each acknowledged write survives a later failure in the same batch.
    // No partial mailbox inventory or content may be published.
    if (!request_.flags && !request_.move)
      result_ = {};
    else if (failure_ == Status::AuthenticationRejected) {
      if (request_.move)
        result_.move.permissionDenied = true;
      else
        result_.flags.permissionDenied = true;
    }
    result_.status = failure_;
  } else if (result_.status != Status::FolderUnavailable) {
    result_.status = Status::Ready;
    result_.pageComplete = result_.nextPageToken.isEmpty();
  }
  result_.diagnosticCode = imapSyncStatusCode(result_.status);
  result_.checkedUtc = QDateTime::currentDateTimeUtc();
  return std::move(result_);
}

} // namespace

ApiMailAdapter::ApiMailAdapter(Transport transport)
    : transport_(std::move(transport)) {}

ImapSyncResult ApiMailAdapter::sync(const QString &kind,
                                    const QByteArray &accessToken,
                                    const ImapPageRequest &request,
                                    GCancellable *cancel,
                                    const QString &accountId) const {
  return Operation(transport_, accessToken, request, cancel)
      .run(kind, accountId);
}

SubmissionOutcome ApiMailAdapter::submitGraph(
    const QByteArray &accessToken, const OutboundMessage &message,
    const QString &identityId, const std::function<bool(const QString &)> &checkpoint,
    GCancellable *cancel) const {
  return Operation(transport_, accessToken, {}, cancel)
      .submitGraph(message, identityId, checkpoint);
}

GmailResult ApiMailAdapter::submitGmail(
    const QByteArray &accessToken, const OutboundMessage &message,
    const QString &identityId, const std::function<bool()> &checkpoint,
    GCancellable *cancel) const {
  return Operation(transport_, accessToken, {}, cancel)
      .submitGmail(message, identityId, checkpoint);
}

GmailResult ApiMailAdapter::checkGmail(
    const QByteArray &accessToken, const QString &emailId,
    const QString &messageId, const QString &sender, GCancellable *cancel) const {
  return Operation(transport_, accessToken, {}, cancel)
      .checkGmail(emailId, messageId, sender);
}

FastmailResult ApiMailAdapter::submitFastmail(
    const QByteArray &accessToken, const QString &accountId,
    const OutboundMessage &message, const QString &identityId,
    const std::function<bool(const QString &)> &checkpoint,
    GCancellable *cancel) const {
  return Operation(transport_, accessToken, {}, cancel)
      .submit(accountId, message, identityId, checkpoint);
}

FastmailResult ApiMailAdapter::checkFastmail(const QByteArray &accessToken,
                                             const QString &accountId,
                                             const QString &emailId,
                                             const QString &messageId,
                                             GCancellable *cancel) const {
  return Operation(transport_, accessToken, {}, cancel)
      .check(accountId, emailId, messageId);
}

} // namespace HyprShelld::Emaild
