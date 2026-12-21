#include "nextcloud_notes_provider.h"

#include "component/strict_json.h"
#include "nextcloud_provider.h"
#include "oauth_provider_utils.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSet>

#include <cstring>

namespace HyprShelld::Accounts {
namespace {

constexpr int operationTimeoutMs = 30000;
constexpr qsizetype maxContentBytes = 2 * 1024 * 1024;
constexpr qsizetype maxJsonBytes = 5 * 1024 * 1024;
constexpr qsizetype maxNotes = 10000;

bool validCredential(const QString &text, qsizetype limit) {
  if (text.size() > limit || text.trimmed().isEmpty() || !text.isValidUtf16())
    return false;
  for (const auto ch : text)
    if (ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format ||
        ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
      return false;
  return true;
}

bool validEtag(const QString &etag) {
  if (etag.isEmpty() || etag.size() > 128)
    return false;
  for (const auto ch : etag)
    if (ch < u'!' || ch > u'~' || ch == u'"' || ch == u',' || ch == u'*' || ch == u'\\')
      return false;
  return true;
}

bool validFields(const QJsonObject &note) {
  const auto title = note.value("title").toString();
  const auto content = note.value("content").toString();
  if (title.isEmpty() || title.size() > 120 || title.trimmed() != title || !title.isValidUtf16() ||
      !note.value("favorite").isBool() || !note.value("content").isString() ||
      content.size() > maxContentBytes || !content.isValidUtf16() ||
      content.toUtf8().size() > maxContentBytes)
    return false;
  for (const auto ch : title)
    if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator ||
        ch == QChar::ParagraphSeparator)
      return false;
  for (const auto ch : content)
    if (ch == QChar::ParagraphSeparator ||
        (ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\t'))
      return false;
  return true;
}

bool validRequest(const QJsonObject &request) {
  const auto op = request.value("op").toString();
  if (op == "list")
    return request.size() == 1;
  if (op != "create") {
    const auto id = request.value("id").toString();
    if (id.size() > 19 || id.toLongLong() <= 0 || QString::number(id.toLongLong()) != id)
      return false;
    if (op == "get")
      return request.size() == 2;
    if (!validEtag(request.value("etag").toString()))
      return false;
    if (op == "delete")
      return request.size() == 3;
    if (op != "update")
      return false;
  }
  // Nextcloud strips byte-order marks even within the note.
  return request.size() == (op == "create" ? 4 : 6) && validFields(request) &&
         !request.value("content").toString().contains(QChar::ByteOrderMark);
}

bool supported(const QString &version) {
  if (!version.startsWith("1."))
    return false;
  const auto minor = version.mid(2);
  return minor.toInt() >= 2 && QString::number(minor.toInt()) == minor;
}

bool supportedHeader(const QByteArray &versions) {
  for (const auto &version : versions.split(','))
    if (supported(QString::fromLatin1(version.trimmed())))
      return true;
  return false;
}

// Prevent a disconnected upload from being rewound and replayed. In
// particular, the server may have created a note before the reply was lost.
class Upload final : public QIODevice {
public:
  Upload(const QJsonObject &request, QObject *parent)
      : QIODevice(parent), data_(QJsonDocument(QJsonObject{{"title", request.value("title")},
                                                           {"content", request.value("content")},
                                                           {"favorite", request.value("favorite")}})
                                     .toJson(QJsonDocument::Compact)) {
    open(ReadOnly | Unbuffered);
  }
  ~Upload() override { OAuthProviderUtils::clear(data_); }
  bool isSequential() const override { return true; }
  bool reset() override { return false; }
  qint64 bytesAvailable() const override { return data_.size() - offset_; }

protected:
  qint64 readData(char *destination, qint64 maximum) override {
    const auto count = qMin(maximum, bytesAvailable());
    if (count <= 0)
      return -1;
    std::memcpy(destination, data_.constData() + offset_, size_t(count));
    offset_ += count;
    return count;
  }
  qint64 writeData(const char *, qint64) override { return -1; }

private:
  QByteArray data_;
  qint64 offset_ = 0;
};

} // namespace

NextcloudNotesProvider::NextcloudNotesProvider(QObject *parent)
    : NextcloudNotesProvider(nullptr, operationTimeoutMs, parent) {}

NextcloudNotesProvider::NextcloudNotesProvider(QNetworkAccessManager *network, int timeoutMs,
                                               QObject *parent)
    : QObject(parent), network_(network) {
  if (!network_)
    network_ = new QNetworkAccessManager(this);
  deadline_.setSingleShot(true);
  deadline_.setInterval(qBound(1, timeoutMs, operationTimeoutMs));
  connect(&deadline_, &QTimer::timeout, this, &NextcloudNotesProvider::cancel);
}

NextcloudNotesProvider::~NextcloudNotesProvider() { clear(); }

void NextcloudNotesProvider::setAuthorized(std::function<bool()> authorized) {
  authorized_ = std::move(authorized);
}

void NextcloudNotesProvider::start(const QString &server, const QString &loginName,
                                   const QString &appPassword, const QByteArray &request) {
  if (stage_ != Stage::Idle)
    return;
  server_ = NextcloudProvider::canonicalServer(server);
  const auto command = Components::parseStrictJsonObject(request, {maxJsonBytes, 2});
  if (command)
    request_ = *command.value;
  if (server_.isEmpty() || !validCredential(loginName, 1024) || loginName.contains(u':') ||
      !validCredential(appPassword, 4096) || !validRequest(request_))
    return fail("invalid");

  auto credentials = loginName.toUtf8() + ':' + appPassword.toUtf8();
  authorization_ = "Basic " + credentials.toBase64();
  OAuthProviderUtils::clear(credentials);
  deadline_.start();
  send(Stage::Capabilities);
}

void NextcloudNotesProvider::cancel() {
  if (stage_ != Stage::Idle && stage_ != Stage::Done)
    interrupted("unavailable");
}

void NextcloudNotesProvider::send(Stage stage) {
  if (!network_)
    return fail("unavailable");
  if (authorized_ && !authorized_())
    return fail("denied");
  if (stage_ == Stage::Done)
    return;

  stage_ = stage;
  QString endpoint = server_;
  if (stage == Stage::Capabilities) {
    endpoint += "/ocs/v2.php/cloud/capabilities?format=json";
  } else {
    endpoint += "/index.php/apps/notes/api/v1/notes";
    if (stage == Stage::List)
      endpoint += "?exclude=content";
    else if (stage != Stage::Create)
      endpoint += u'/' + request_.value("id").toString();
  }
  auto request = OAuthProviderUtils::request(QUrl(endpoint, QUrl::StrictMode), 15000);
  request.setRawHeader("Authorization", authorization_);
  if (stage == Stage::Capabilities)
    request.setRawHeader("OCS-APIRequest", "true");
  if (stage == Stage::Update || stage == Stage::Delete)
    request.setRawHeader("If-Match", '"' + request_.value("etag").toString().toLatin1() + '"');

  if (stage == Stage::Create || stage == Stage::Update) {
    auto *upload = new Upload(request_, this);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::ContentLengthHeader, upload->bytesAvailable());
    request.setAttribute(QNetworkRequest::DoNotBufferUploadDataAttribute, true);
    mutationSubmitted_ = true;
    reply_ =
        stage == Stage::Create ? network_->post(request, upload) : network_->put(request, upload);
  } else if (stage == Stage::Delete) {
    mutationSubmitted_ = true;
    reply_ = network_->deleteResource(request);
  } else {
    reply_ = network_->get(request);
  }
  reply_->setReadBufferSize(64 * 1024);
  connect(reply_, &QNetworkReply::sslErrors, this, &NextcloudNotesProvider::cancel);
  connect(reply_, &QNetworkReply::readyRead, this, &NextcloudNotesProvider::readAvailable);
  connect(reply_, &QNetworkReply::finished, this, &NextcloudNotesProvider::receive);
}

bool NextcloudNotesProvider::readAvailable() {
  if (!reply_ || reply_ != sender())
    return false;
  const auto limit = stage_ == Stage::Capabilities ? 512 * 1024 : maxJsonBytes;
  body_.append(reply_->read(qMin(reply_->bytesAvailable(), limit + 1 - body_.size())));
  if (body_.size() <= limit)
    return true;
  interrupted("invalid");
  return false;
}

void NextcloudNotesProvider::receive() {
  if (!readAvailable())
    return;
  auto *reply = reply_.data();
  reply_.clear();
  reply->disconnect(this);
  reply->deleteLater();

  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid() ||
      reply->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool() ||
      reply->url() != reply->request().url())
    return interrupted("unavailable");
  if ((status == 401 || status == 403) && stage_ != Stage::Create)
    return fail(status == 403 && (stage_ == Stage::Update || stage_ == Stage::Delete) ? "readonly"
                                                                                      : "denied");
  if ((status == 412 || status == 409) && (stage_ == Stage::Update || stage_ == Stage::Delete))
    return fail("conflict");
  const bool single = stage_ == Stage::Get || stage_ == Stage::Update || stage_ == Stage::Delete;
  const bool missing = single && status == 404 &&
                       (reply->error() == QNetworkReply::NoError ||
                        reply->error() == QNetworkReply::ContentNotFoundError);
  if (!missing && (status != 200 || reply->error() != QNetworkReply::NoError))
    return interrupted("unavailable");

  if (reply->rawHeader("Content-Type").split(';').first().trimmed().toLower() !=
          "application/json" ||
      reply->hasRawHeader("Content-Range") || reply->hasRawHeader("X-Notes-Chunk-Cursor") ||
      reply->hasRawHeader("X-Notes-Chunk-Pending") ||
      (reply->hasRawHeader("Content-Length") &&
       reply->rawHeader("Content-Length").toLongLong() != body_.size()))
    return interrupted("invalid");
  if (stage_ != Stage::Capabilities && !supportedHeader(reply->rawHeader("X-Notes-API-Versions")))
    return interrupted("unsupported");

  const auto document = QJsonDocument::fromJson(body_);
  OAuthProviderUtils::clear(body_);
  if (missing) {
    // Never treat a generic reverse-proxy 404 as evidence of deletion.
    if (document.object().value("errorType").toString().isEmpty())
      return interrupted("unavailable");
    return fail("missing");
  }
  if (stage_ == Stage::Capabilities)
    return checkCapabilities(document.object().value("ocs").toObject());
  if (stage_ == Stage::List && document.isArray())
    return readList(document.array());
  if (stage_ == Stage::Delete && document.isArray() && document.array().isEmpty())
    return complete({{"deleted", true}});
  if (stage_ == Stage::Get || stage_ == Stage::Update || stage_ == Stage::Create)
    return readNote(document.object());
  interrupted("invalid");
}

void NextcloudNotesProvider::checkCapabilities(const QJsonObject &ocs) {
  const auto meta = ocs.value("meta").toObject();
  const auto code = meta.value("statuscode").toInt();
  if (code == 401 || code == 403 || code == 997)
    return fail("denied");
  if ((code != 100 && code != 200) || meta.value("status") != "ok")
    return fail("invalid");
  const auto capabilities = ocs.value("data").toObject().value("capabilities").toObject();
  const auto versions = capabilities.value("notes").toObject().value("api_version").toArray();
  for (const auto &version : versions) {
    if (supported(version.toString())) {
      const auto op = request_.value("op").toString();
      return send(op == "list" ? Stage::List : op == "create" ? Stage::Create : Stage::Get);
    }
  }
  fail("unsupported");
}

void NextcloudNotesProvider::readList(const QJsonArray &notes) {
  if (notes.size() > maxNotes)
    return fail("invalid");
  QSet<qint64> seen;
  QJsonArray result;
  for (const auto &item : notes) {
    const auto note = item.toObject();
    const auto id = note.value("id").toInteger();
    const auto etag = note.value("etag").toString();
    if (id <= 0 || seen.contains(id) || !validEtag(etag) ||
        (note.contains("error") && note.value("error") != false))
      return fail("invalid");
    seen.insert(id);
    result.append(QJsonObject{{"id", QString::number(id)}, {"etag", etag}});
  }
  complete({{"notes", result}});
}

void NextcloudNotesProvider::readNote(const QJsonObject &note) {
  const auto number = note.value("id").toInteger();
  const auto id = QString::number(number);
  const auto etag = note.value("etag").toString();
  if (number <= 0 || (stage_ != Stage::Create && id != request_.value("id").toString()) ||
      !validEtag(etag) || !note.value("readonly").isBool() || !note.value("error").isBool())
    return interrupted("invalid");
  if (note.value("error").toBool())
    return interrupted("unavailable");
  if (!validFields(note))
    return interrupted("invalid");
  const bool readonly = note.value("readonly").toBool();
  const auto op = request_.value("op").toString();
  if (op != "get" && readonly)
    return interrupted("readonly");
  if (stage_ == Stage::Get && op != "get") {
    // The Notes API only promises atomic If-Match for PUT. Test DELETE's
    // revision immediately before sending it, but a concurrent edit can race.
    if (etag != request_.value("etag").toString())
      return fail("conflict");
    return send(op == "delete" ? Stage::Delete : Stage::Update);
  }
  if (stage_ != Stage::Get && (note.value("content") != request_.value("content") ||
                               note.value("favorite") != request_.value("favorite")))
    return fail("uncertain");
  complete({{"note", QJsonObject{{"id", id},
                                 {"etag", etag},
                                 {"readonly", readonly},
                                 {"title", note.value("title")},
                                 {"content", note.value("content")},
                                 {"favorite", note.value("favorite")}}}});
}

void NextcloudNotesProvider::interrupted(const QString &reason) {
  fail(mutationSubmitted_ ? "uncertain" : reason);
}

void NextcloudNotesProvider::fail(const QString &reason) { complete({{"error", reason}}); }

void NextcloudNotesProvider::complete(const QJsonObject &result) {
  if (stage_ == Stage::Done)
    return;
  clear();
  emit finished(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

void NextcloudNotesProvider::clear() {
  stage_ = Stage::Done;
  deadline_.stop();
  if (reply_) {
    reply_->disconnect(this);
    reply_->abort();
    reply_->deleteLater();
    reply_.clear();
  }
  OAuthProviderUtils::clear(authorization_);
  OAuthProviderUtils::clear(body_);
  request_ = {};
  authorized_ = {};
}

} // namespace HyprShelld::Accounts
