#include "google_callback.h"

#include <QHostAddress>
#include <QSet>
#include <QTcpSocket>

namespace HyprShelld {
namespace {
constexpr qsizetype maximumRequestBytes = 16384;

bool equalState(const QByteArray &left, const QByteArray &right) {
  if (left.size() != right.size())
    return false;
  unsigned char difference = 0;
  for (qsizetype i = 0; i < left.size(); ++i)
    difference |= static_cast<unsigned char>(left[i] ^ right[i]);
  return difference == 0;
}

bool printable(const QByteArray &value) {
  for (const auto character : value) {
    const auto byte = static_cast<unsigned char>(character);
    if (byte < 0x20 || byte > 0x7e)
      return false;
  }
  return true;
}

bool decode(const QByteArray &value, QByteArray *result, bool ignoredDescription = false) {
  const auto hex = [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
  };
  for (qsizetype i = 0; i < value.size(); ++i) {
    if (value[i] == '%') {
      if (i + 2 >= value.size() || !hex(value[i + 1]) || !hex(value[i + 2]))
        return false;
      i += 2;
    }
  }
  auto encoded = value;
  encoded.replace('+', ' ');
  *result = QByteArray::fromPercentEncoding(encoded);
  if (ignoredDescription)
    return !result->contains('\0') && QString::fromUtf8(*result).toUtf8() == *result;
  return printable(*result);
}
} // namespace

GoogleCallback::GoogleCallback(QObject *parent) : QObject(parent) {
  server_.setMaxPendingConnections(8);
  deadline_.setSingleShot(true);
  connect(&server_, &QTcpServer::newConnection, this,
          &GoogleCallback::acceptConnections);
  connect(&deadline_, &QTimer::timeout, this, [this] {
    cancel();
    emit failed(QStringLiteral("timed-out"));
  });
}

GoogleCallback::~GoogleCallback() { cancel(); }

QUrl GoogleCallback::start(const QByteArray &state, int deadlineMs,
                          int connectionTimeoutMs, Provider provider,
                          quint16 listenPort) {
  cancel();
  if (state.size() < 32 || state.size() > 128 || !printable(state) ||
      !server_.listen(QHostAddress::LocalHost, listenPort))
    return {};
  state_ = state;
  provider_ = provider;
  host_ = provider == Provider::Microsoft ? "localhost" : "127.0.0.1";
  path_ = provider == Provider::Microsoft ? "/hyprshelld/microsoft"
        : provider == Provider::Fastmail ? "/hyprshelld/fastmail"
        : provider == Provider::Dropbox ? "/hyprshelld/dropbox" : "/oauth2/callback";
  connectionCount_ = 0;
  connectionTimeoutMs_ = qBound(1, connectionTimeoutMs, 2000);
  deadline_.start(qBound(1, deadlineMs, 10 * 60 * 1000));
  return QUrl(QStringLiteral("http://%1:%2%3")
                  .arg(QString::fromLatin1(host_)).arg(server_.serverPort())
                  .arg(QString::fromLatin1(path_)));
}

void GoogleCallback::cancel() {
  deadline_.stop();
  server_.close();
  const auto sockets = requests_.keys();
  for (auto *socket : sockets)
    reject(socket);
  state_.fill('\0');
  state_.clear();
}

void GoogleCallback::acceptConnections() {
  while (server_.hasPendingConnections()) {
    auto *socket = server_.nextPendingConnection();
    if (!socket)
      break;
    if (++connectionCount_ > 128) {
      socket->abort();
      socket->deleteLater();
      cancel();
      emit failed(QStringLiteral("invalid-response"));
      return;
    }
    if (requests_.size() >= 8 || socket->peerAddress() != QHostAddress::LocalHost) {
      socket->abort();
      socket->deleteLater();
      continue;
    }
    socket->setReadBufferSize(maximumRequestBytes + 1);
    requests_.insert(socket, {});
    connect(socket, &QTcpSocket::readyRead, this,
            [this, socket] { readRequest(socket); });
    connect(socket, &QTcpSocket::disconnected, this,
            [this, socket] { reject(socket); });
    QTimer::singleShot(connectionTimeoutMs_, socket,
                       [this, socket] { reject(socket); });
  }
}

void GoogleCallback::reject(QTcpSocket *socket) {
  if (!requests_.contains(socket))
    return;
  auto &bytes = requests_[socket];
  bytes.fill('\0');
  requests_.remove(socket);
  socket->disconnect(this);
  socket->abort();
  socket->deleteLater();
}

void GoogleCallback::replyAndClose(QTcpSocket *socket, bool accepted) {
  auto &bytes = requests_[socket];
  bytes.fill('\0');
  requests_.remove(socket);
  socket->disconnect(this);
  const QByteArray body = accepted
      ? "<!doctype html><title>HyprShelld</title><p>Return to HyprShelld Settings to finish connecting your account.</p>"
      : "<!doctype html><title>HyprShelld</title><p>Account authorization was not completed. Return to HyprShelld Settings.</p>";
  socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                "Cache-Control: no-store\r\nContent-Security-Policy: default-src 'none'; frame-ancestors 'none'\r\n"
                "Referrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: " +
                QByteArray::number(body.size()) + "\r\n\r\n" + body);
  connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
  socket->disconnectFromHost();
  QTimer::singleShot(1000, socket, [socket] {
    socket->abort();
    socket->deleteLater();
  });
}

void GoogleCallback::readRequest(QTcpSocket *socket) {
  if (!requests_.contains(socket))
    return;
  auto &bytes = requests_[socket];
  bytes.append(socket->read(maximumRequestBytes + 1 - bytes.size()));
  if (bytes.size() > maximumRequestBytes) {
    reject(socket);
    return;
  }
  const auto end = bytes.indexOf("\r\n\r\n");
  if (end < 0)
    return;
  auto header = bytes.left(end);
  header.replace("\r\n", "");
  if (header.contains('\r') || header.contains('\n')) {
    reject(socket);
    return;
  }
  const auto lines = bytes.left(end).split('\n');
  if (end + 4 != bytes.size() || lines.isEmpty() || lines.size() > 65) {
    reject(socket);
    return;
  }
  auto firstLine = lines.front();
  if (firstLine.endsWith('\r'))
    firstLine.chop(1);
  const auto parts = firstLine.split(' ');
  if (parts.size() != 3 || parts[0] != "GET" || parts[2] != "HTTP/1.1" ||
      !printable(parts[1]) || parts[1].contains('#') ||
      !parts[1].startsWith(path_ + '?')) {
    reject(socket);
    return;
  }
  QSet<QByteArray> names;
  bool hostSeen = false;
  for (qsizetype i = 1; i < lines.size(); ++i) {
    auto line = lines[i];
    if (line.endsWith('\r'))
      line.chop(1);
    const auto colon = line.indexOf(':');
    if (colon <= 0 || !printable(line)) {
      reject(socket);
      return;
    }
    const auto name = line.left(colon).toLower();
    for (auto character : name) {
      if (!((character >= 'a' && character <= 'z') ||
            (character >= '0' && character <= '9') || character == '-')) {
        reject(socket);
        return;
      }
    }
    const auto value = line.mid(colon + 1).trimmed();
    if (names.contains(name) || name == "transfer-encoding" ||
        (name == "content-length" && value != "0")) {
      reject(socket);
      return;
    }
    names.insert(name);
    if (name == "host") {
      hostSeen = value == host_ + ':' + QByteArray::number(server_.serverPort());
      if (!hostSeen) {
        reject(socket);
        return;
      }
    }
  }
  const auto fields = parts[1].mid(path_.size() + 1).split('&');
  if (!hostSeen || fields.size() > 16) {
    reject(socket);
    return;
  }
  QHash<QByteArray, QByteArray> query;
  for (const auto &field : fields) {
    const auto equal = field.indexOf('=');
    QByteArray name, value;
    if (equal < 1 || !decode(field.left(equal), &name) ||
        !decode(field.mid(equal + 1), &value,
                provider_ != Provider::Google && name == "error_description") || query.contains(name) ||
        name.size() > 128 || value.size() > 8192) {
      reject(socket);
      return;
    }
    query.insert(name, value);
  }
  if (!equalState(query.value("state"), state_) ||
      (query.contains("iss") &&
       (provider_ != Provider::Google ||
        (query.value("iss") != "https://accounts.google.com" &&
         query.value("iss") != "accounts.google.com")))) {
    reject(socket);
    return;
  }
  const auto code = query.value("code");
  const bool success = !code.isEmpty() && !code.contains(' ') && !query.contains("error");
  const bool denied = query.value("error") == "access_denied" && !query.contains("code");
  QString failure = denied ? QStringLiteral("authorization-denied")
                           : QStringLiteral("invalid-response");
  if (provider_ == Provider::Microsoft && !query.contains("code")) {
    const auto error = query.value("error");
    if (error == "interaction_required" || error == "login_required" || error == "consent_required")
      failure = QStringLiteral("microsoft-interaction-required");
    else if (error == "unauthorized_client")
      failure = QStringLiteral("microsoft-policy-blocked");
    else if (error == "invalid_client")
      failure = QStringLiteral("provider-unavailable");
    else if (error == "temporarily_unavailable" || error == "server_error")
      failure = QStringLiteral("server-unavailable");
  }
  if (provider_ == Provider::Fastmail && !query.contains("code")) {
    const auto error = query.value("error");
    if (error == "invalid_client" || error == "unauthorized_client")
      failure = QStringLiteral("provider-unavailable");
    else if (error == "invalid_scope")
      failure = QStringLiteral("insufficient-scope");
    else if (error == "temporarily_unavailable" || error == "server_error")
      failure = QStringLiteral("server-unavailable");
  }
  if (provider_ == Provider::Dropbox && !query.contains("code")) {
    const auto error = query.value("error");
    if (error == "invalid_client" || error == "unauthorized_client")
      failure = QStringLiteral("provider-unavailable");
    else if (error == "invalid_scope")
      failure = QStringLiteral("insufficient-scope");
    else if (error == "temporarily_unavailable" || error == "server_error")
      failure = QStringLiteral("server-unavailable");
  }
  replyAndClose(socket, success);
  cancel();
  if (success)
    emit received(code);
  else
    emit failed(failure);
}
} // namespace HyprShelld
