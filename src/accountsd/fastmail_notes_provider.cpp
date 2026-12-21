#include "fastmail_notes_provider.h"

#include "component/strict_json.h"
#include "fastmail_note_mime.h"
#include "oauth_provider_utils.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSslSocket>
#include <QUuid>

#include <algorithm>

namespace HyprShelld::Accounts {
namespace {

constexpr int timeout = 30000;
constexpr qsizetype maxMessage = 8 * 1024 * 1024;
constexpr qsizetype maxResponse = 16 * 1024 * 1024;
constexpr qsizetype maxHeader = 16 * 1024;
constexpr qsizetype maxLine = 128 * 1024;
constexpr qsizetype maxNotes = 10000;
constexpr auto fields = "HEADER.FIELDS (X-UNIFORM-TYPE-IDENTIFIER X-UNIVERSALLY-UNIQUE-IDENTIFIER)";

bool validCredential(const QString &text) {
  if (text.size() > 1024 || text.trimmed().isEmpty())
    return false;
  for (const auto ch : text)
    if (ch < u' ' || ch > u'~')
      return false;
  return true;
}

void quoteInto(QByteArray &command, const QString &value) {
  command += '"';
  for (const auto ch : value) {
    if (ch == u'"' || ch == u'\\')
      command += '\\';
    command += ch.toLatin1();
  }
  command += '"';
}

bool uuid(const QString &id) {
  const QUuid value(id);
  return !value.isNull() && value.toString(QUuid::WithoutBraces) == id;
}

quint32 number(const QByteArray &token) {
  const auto value = token.toUInt();
  return token == QByteArray::number(value) ? value : 0;
}

bool validGet(const QString &id, const QString &etag) {
  if (etag.size() > 21 || !uuid(id.left(36)) || (id.size() != 36 && id.mid(36) != ':' + etag))
    return false;
  const auto parts = etag.toLatin1().split(':');
  return parts.size() == 2 && number(parts[0]) && number(parts[1]);
}

QByteArray notesFolder(const QByteArray &row) {
  static const QRegularExpression pattern(
      R"re(^\* LIST \(([^)]*)\) (?:"([./])"|NIL) ("?)([a-z./]+)\3$)re",
      QRegularExpression::CaseInsensitiveOption);
  const auto match = pattern.match(QString::fromLatin1(row));
  if (!match.hasMatch() || match.captured(1).toLower().split(' ').contains("\\noselect"))
    return {};
  const auto name = match.captured(4).toLatin1();
  const auto separator = match.captured(2).toLatin1();
  if (name.toLower() == "notes" ||
      (!separator.isEmpty() && name.toLower() == "inbox" + separator + "notes"))
    return name;
  return {};
}

} // namespace

FastmailNotesProvider::FastmailNotesProvider(QObject *parent)
    : FastmailNotesProvider(nullptr, timeout, parent) {}

FastmailNotesProvider::FastmailNotesProvider(QIODevice *stream, int timeoutMs, QObject *parent)
    : QObject(parent), stream_(stream) {
  deadline_.setSingleShot(true);
  deadline_.setInterval(qBound(1, timeoutMs, timeout));
  connect(&deadline_, &QTimer::timeout, this, &FastmailNotesProvider::cancel);
}

FastmailNotesProvider::~FastmailNotesProvider() { clear(); }

void FastmailNotesProvider::setAuthorized(std::function<bool()> authorized) {
  authorized_ = std::move(authorized);
}

void FastmailNotesProvider::start(const QString &, const QString &loginName,
                                  const QString &appPassword, const QByteArray &request) {
  if (stage_ != Stage::Idle)
    return;
  const auto parsed = Components::parseStrictJsonObject(request, {maxResponse, 2});
  if (!parsed || !validCredential(loginName) || !validCredential(appPassword))
    return fail("invalid");
  const auto &command = *parsed.value;
  const auto op = command.value("op").toString();
  if (op == "get" && command.size() == 3) {
    id_ = command.value("id").toString();
    etag_ = command.value("etag").toString();
    if (!validGet(id_, etag_))
      return fail("invalid");
  } else if (op == "create" && command.size() == 4) {
    id_ = command.value("uuid").toString();
    if (!uuid(id_) || !command.value("title").isString() || !command.value("content").isString())
      return fail("invalid");
    message_ = FastmailNoteMime::encode(id_, command.value("title").toString(),
                                        command.value("content").toString());
    if (message_.isEmpty() || message_.size() > maxMessage)
      return fail("invalid");
  } else if (op != "list" || command.size() != 1) {
    return fail("invalid");
  }

  if (authorized_ && !authorized_())
    return fail("denied");
  if (stage_ != Stage::Idle)
    return;
  login_ = "LOGIN ";
  quoteInto(login_, loginName);
  login_ += ' ';
  quoteInto(login_, appPassword);
  stage_ = Stage::Greeting;
  deadline_.start();
  if (!stream_) {
    auto *socket = new QSslSocket(this);
    stream_ = socket;
    socket->setPeerVerifyMode(QSslSocket::VerifyPeer);
    socket->setProtocol(QSsl::TlsV1_2OrLater);
    socket->setReadBufferSize(64 * 1024);
    connect(socket, &QSslSocket::errorOccurred, this, &FastmailNotesProvider::cancel);
    connect(socket, &QSslSocket::sslErrors, this, &FastmailNotesProvider::cancel);
    connect(socket, &QSslSocket::disconnected, this, &FastmailNotesProvider::cancel);
    connect(socket, &QSslSocket::encrypted, this, [this, socket] {
      connect(socket, &QIODevice::readyRead, this, &FastmailNotesProvider::receive);
      receive();
    });
    socket->connectToHostEncrypted("imap.fastmail.com", 993);
  } else {
    connect(stream_, &QIODevice::readyRead, this, &FastmailNotesProvider::receive);
    connect(stream_, &QIODevice::readChannelFinished, this, &FastmailNotesProvider::cancel);
    receive();
  }
}

void FastmailNotesProvider::cancel() {
  if (stage_ != Stage::Done && stage_ != Stage::Idle)
    fail("unavailable");
}

void FastmailNotesProvider::send(Stage stage, const QByteArray &command) {
  if (authorized_ && !authorized_())
    return fail("denied");
  if (stage_ == Stage::Done)
    return;
  stage_ = stage;
  tag_ = "N" + QByteArray::number(++serial_);
  auto bytes = tag_ + ' ' + command + "\r\n";
  const auto written = stream_ ? stream_->write(bytes) : -1;
  const auto expected = bytes.size();
  if (stage == Stage::Login) {
    OAuthProviderUtils::clear(bytes);
    OAuthProviderUtils::clear(login_);
  }
  if (written != expected)
    fail("unavailable");
}

void FastmailNotesProvider::receive() {
  // A literal is opaque, even if its contents look like a tagged IMAP reply.
  QPointer<FastmailNotesProvider> self(this);
  while (self && stream_ && stream_->bytesAvailable() > 0) {
    const auto bytes = stream_->read(64 * 1024);
    received_ += bytes.size();
    if (bytes.isEmpty() || received_ > maxResponse)
      return fail("invalid");
    buffer_ += bytes;
    while (self && stage_ != Stage::Done && buffer_.size() >= literalSize_) {
      const auto end = buffer_.indexOf("\r\n", literalSize_);
      if (end < 0) {
        if (buffer_.size() - literalSize_ > maxLine)
          return fail("invalid");
        break;
      }
      const auto row = buffer_.mid(literalSize_, end - literalSize_);
      if (row.size() > maxLine || row.contains('\0') || row.contains('\n') || row.contains('\r'))
        return fail("invalid");
      auto literal = buffer_.left(literalSize_);
      buffer_.remove(0, end + 2);
      if (literalSize_) {
        literalSize_ = 0;
        fetch(literal, row);
      } else {
        line(row);
      }
    }
  }
}

void FastmailNotesProvider::line(const QByteArray &row) {
  if (stage_ == Stage::Greeting) {
    if (!row.toUpper().startsWith("* OK "))
      return fail("unavailable");
    return send(Stage::Login, login_);
  }
  if (row.startsWith("* "))
    return untagged(row);
  if (stage_ == Stage::Append && (row == "+" || row.startsWith("+ "))) {
    // Check the grant once more immediately before sending the literal. After
    // this point a disconnect is ambiguous and must never trigger a replay.
    if (authorized_ && !authorized_())
      return fail("denied");
    if (stage_ == Stage::Done)
      return;
    stage_ = Stage::Ack;
    mutationSubmitted_ = true;
    message_ += "\r\n";
    if (!stream_ || stream_->write(message_) != message_.size())
      return fail("unavailable");
    return;
  }
  if (!row.startsWith(tag_ + ' '))
    return fail("invalid");
  const auto status = row.mid(tag_.size() + 1).split(' ').value(0).toUpper();
  if (status == "NO" || status == "BAD") {
    if (stage_ == Stage::Ack || stage_ == Stage::Append)
      return complete({{"error", "readonly"}});
    return fail(stage_ == Stage::Login ? "denied" : "unavailable");
  }
  if (status != "OK")
    return fail("invalid");
  advance();
}

void FastmailNotesProvider::untagged(const QByteArray &row) {
  const auto upper = row.toUpper();
  if (upper.startsWith("* BYE"))
    return fail("unavailable");
  if (upper.startsWith("* LIST ")) {
    if (stage_ != Stage::Mailbox)
      return fail("invalid");
    const auto name = notesFolder(row);
    if (!name.isEmpty()) {
      if (!mailbox_.isEmpty() && mailbox_ != name)
        return fail("invalid");
      mailbox_ = name;
    }
    return;
  }
  if (upper.startsWith("* OK [UIDVALIDITY ")) {
    const auto start = qsizetype(sizeof("* OK [UIDVALIDITY ") - 1);
    const auto end = row.indexOf(']', start);
    if (stage_ != Stage::Examine || !epoch_.isEmpty() || end <= start)
      return fail("invalid");
    epoch_ = row.mid(start, end - start);
    if (!number(epoch_))
      return fail("invalid");
    return;
  }
  if (upper == "* SEARCH" || upper.startsWith("* SEARCH ")) {
    if (searched_ || (stage_ != Stage::Inventory && stage_ != Stage::Collision))
      return fail("invalid");
    searched_ = true;
    if (upper == "* SEARCH")
      return;
    const auto tokens = row.mid(9).split(' ');
    if (tokens.size() > maxNotes)
      return fail("invalid");
    for (const auto &token : tokens) {
      const auto uid = number(token);
      if (!uid)
        return fail("invalid");
      uids_.append(uid);
    }
    std::sort(uids_.begin(), uids_.end());
    if (std::adjacent_find(uids_.cbegin(), uids_.cend()) != uids_.cend())
      return fail("invalid");
    return;
  }

  if (upper.startsWith("* OK ") || upper.startsWith("* CAPABILITY ") ||
      upper.startsWith("* FLAGS ") || upper.endsWith(" EXISTS") || upper.endsWith(" RECENT"))
    return;
  static const QRegularExpression literal(
      R"(^\* [1-9][0-9]{0,9} FETCH \((.+) \{([1-9][0-9]{0,6})\}$)");
  const auto match = literal.match(QString::fromLatin1(upper));
  if ((stage_ != Stage::Get && stage_ != Stage::Headers) || !match.hasMatch())
    return fail("invalid");
  prefix_ = match.captured(1).toLatin1();
  literalSize_ = match.captured(2).toInt();
  if (literalSize_ > (stage_ == Stage::Get ? maxMessage : maxHeader))
    return fail("invalid");
}

void FastmailNotesProvider::fetch(const QByteArray &literal, const QByteArray &suffix) {
  // Servers may put UID, RFC822.SIZE and FLAGS on either side of the literal.
  const bool body = stage_ == Stage::Get;
  const auto section = body ? QByteArray("BODY[]") : "BODY[" + QByteArray(fields) + ']';
  if (prefix_.endsWith("<0>"))
    prefix_.chop(3);
  const auto start = prefix_.lastIndexOf("BODY[");
  if (start < 0 || !suffix.endsWith(')'))
    return fail("invalid");
  // IMAP header field names can be returned as atoms or quoted strings.
  auto part = prefix_.mid(start);
  if (!body) {
    part.replace("\"X-UNIFORM-TYPE-IDENTIFIER\"", "X-UNIFORM-TYPE-IDENTIFIER");
    part.replace("\"X-UNIVERSALLY-UNIQUE-IDENTIFIER\"", "X-UNIVERSALLY-UNIQUE-IDENTIFIER");
  }
  if (part != section)
    return fail("invalid");
  prefix_.truncate(start);
  auto metadata = (prefix_ + suffix.chopped(1).toUpper()).simplified();
  static const QRegularExpression flags(R"((?:^| )FLAGS \(([^()]*)\)(?= |$))");
  const auto match = flags.match(QString::fromLatin1(metadata));
  if (!match.hasMatch())
    return fail("invalid");
  if (match.captured(1).split(' ').contains("\\DELETED"))
    return fail("conflict");
  metadata.remove(match.capturedStart(), match.capturedLength());
  const auto parts = metadata.simplified().split(' ');
  if (parts.size() != (body ? 4 : 2))
    return fail("invalid");
  quint32 uid = 0;
  quint32 size = 0;
  for (qsizetype i = 0; i < parts.size(); i += 2) {
    if (parts[i] == "UID")
      uid = number(parts[i + 1]);
    else if (parts[i] == "RFC822.SIZE")
      size = number(parts[i + 1]);
    else
      return fail("invalid");
  }
  if (!pending_.remove(uid))
    return fail("invalid");
  if (body) {
    if (size != literal.size() || FastmailNoteMime::identity(literal) != id_.left(36))
      return fail("invalid");
    message_ = literal;
  } else {
    if (!literal.endsWith("\r\n\r\n") && literal != "\r\n")
      return fail("invalid");
    const auto key = FastmailNoteMime::identity(literal);
    if (!key.isEmpty())
      identities_.insert(uid, key);
  }
}

void FastmailNotesProvider::advance() {
  switch (stage_) {
  case Stage::Login:
    return send(Stage::Mailbox, R"(LIST "" "*Notes")");
  case Stage::Mailbox:
    if (mailbox_.isEmpty())
      return fail("unsupported");
    return send(Stage::Examine, "EXAMINE \"" + mailbox_ + '"');
  case Stage::Examine:
    if (epoch_.isEmpty())
      return fail("invalid");
    if (id_.isEmpty())
      return send(Stage::Inventory, "UID SEARCH UNDELETED");
    if (etag_.isEmpty())
      return send(Stage::Collision,
                  "UID SEARCH HEADER X-Universally-Unique-Identifier " + id_.toLatin1());
    if (!etag_.startsWith(QString::fromLatin1(epoch_) + ':'))
      return fail("conflict");
    {
      const auto uid = etag_.section(':', 1).toLatin1();
      pending_.insert(number(uid));
      return send(Stage::Get, "UID FETCH " + uid + " (UID FLAGS RFC822.SIZE BODY.PEEK[]<0." +
                                  QByteArray::number(maxMessage) + ">)");
    }
  case Stage::Inventory:
  case Stage::Headers:
    if (!searched_ || !pending_.isEmpty())
      return fail("invalid");
    return nextBatch();
  case Stage::Get: {
    if (!pending_.isEmpty())
      return fail("missing");
    auto note = FastmailNoteMime::decode(message_);
    if (note.isEmpty())
      return fail("invalid");
    note.insert("id", id_);
    note.insert("etag", etag_);
    note.insert("original", QString::fromLatin1(message_.toBase64()));
    note.insert("favorite", false);
    note.insert("readonly", false);
    return complete({{"note", note}});
  }
  case Stage::Collision:
    if (!searched_)
      return fail("invalid");
    if (!uids_.isEmpty())
      return fail("conflict");
    return send(Stage::Append, "APPEND \"" + mailbox_ + "\" (\\Seen) {" +
                                   QByteArray::number(message_.size()) + '}');
  case Stage::Ack:
    return complete({{"created", true}});
  default:
    return fail("invalid");
  }
}

void FastmailNotesProvider::nextBatch() {
  if (nextUid_ < uids_.size()) {
    QByteArray ids;
    while (nextUid_ < uids_.size() && pending_.size() < 128) {
      const auto uid = uids_[nextUid_++];
      pending_.insert(uid);
      if (!ids.isEmpty())
        ids += ',';
      ids += QByteArray::number(uid);
    }
    return send(Stage::Headers, "UID FETCH " + ids + " (UID FLAGS BODY.PEEK[" + fields + "]<0." +
                                    QByteArray::number(maxHeader + 1) + ">)");
  }

  // Keep the oldest UID as the primary copy regardless of FETCH order.
  QSet<QString> seen;
  QJsonArray notes;
  for (const auto &[uid, key] : identities_.asKeyValueRange()) {
    const auto etag = QString::fromLatin1(epoch_) + ':' + QString::number(uid);
    const auto id = seen.contains(key) ? key + ':' + etag : key;
    seen.insert(key);
    notes.append(QJsonObject{{"id", id}, {"etag", etag}});
  }
  complete({{"notes", notes}});
}

void FastmailNotesProvider::fail(const QString &reason) {
  complete({{"error", mutationSubmitted_ ? "uncertain" : reason}});
}

void FastmailNotesProvider::complete(const QJsonObject &result) {
  if (stage_ == Stage::Done)
    return;
  auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact);
  if (bytes.size() > maxResponse)
    bytes = R"({"error":"invalid"})";
  clear();
  emit finished(bytes);
}

void FastmailNotesProvider::clear() {
  stage_ = Stage::Done;
  deadline_.stop();
  if (stream_) {
    stream_->disconnect(this);
    if (auto *socket = qobject_cast<QSslSocket *>(stream_.data()))
      socket->abort();
    stream_.clear();
  }
  OAuthProviderUtils::clear(login_);
  OAuthProviderUtils::clear(buffer_);
  OAuthProviderUtils::clear(message_);
  authorized_ = {};
}

} // namespace HyprShelld::Accounts
