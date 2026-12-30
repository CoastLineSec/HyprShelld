#include <gio/gio.h>

#include "smtp_adapter.h"
#include "email_identity.h"
#include "email_recipients.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QNetworkProxy>
#include <QSet>
#include <QSslSocket>
#include <QTimer>

#include <linux/sockios.h>
#include <sys/ioctl.h>
#include <utility>

namespace HyprShelld::Emaild {
namespace {

using Outcome = SubmissionOutcome;

bool validEnvelope(const OutboundMessage &message) {
  if (!validSubmissionHeaders(message) || !message.mime.endsWith("\r\n") ||
      message.mime.contains('\0'))
    return false;

  QSet<QString> seen;
  for (const auto &address : message.recipients) {
    const auto mailbox = EmailRecipients::mailbox(address);
    const auto bytes = address.toUtf8();
    if (mailbox.key.isEmpty() || mailbox.address != address ||
        seen.contains(mailbox.key) || bytes.size() > 254 ||
        bytes.lastIndexOf('@') > 64 || bytes.contains('<') || bytes.contains('>') ||
        (!message.requiresSmtpUtf8 && address.size() != bytes.size()))
      return false;
    seen.insert(mailbox.key);
  }

  // Refuse bare line breaks before dot stuffing. Servers differ in how
  // they interpret them at the end of DATA.
  const QByteArrayView wire(message.mime);
  for (qsizetype pos = 0; pos < wire.size();) {
    const auto lf = wire.indexOf('\n', pos);
    if (lf <= pos || lf - pos > 999 || wire[lf - 1] != '\r' ||
        wire.sliced(pos, lf - pos - 1).contains('\r'))
      return false;
    pos = lf + 1;
  }
  return true;
}

class Session final {
public:
  Session(GCancellable *cancel, int timeout, SmtpAdapter::Timeouts timeouts = {})
      : cancel_(cancel), deadline_(timeout), timeouts_(timeouts) {
    socket_.setProxy(QNetworkProxy::NoProxy);
    socket_.setProtocol(QSsl::TlsV1_2OrLater);
    socket_.setPeerVerifyMode(QSslSocket::VerifyPeer);
    socket_.setReadBufferSize(64 * 1024);
    QObject::connect(&socket_, &QSslSocket::connected, &loop_, &QEventLoop::quit);
    QObject::connect(&socket_, &QSslSocket::encrypted, &loop_, &QEventLoop::quit);
    QObject::connect(&socket_, &QSslSocket::readyRead, &loop_, &QEventLoop::quit);
    QObject::connect(&socket_, &QSslSocket::bytesWritten, &loop_, &QEventLoop::quit);
    QObject::connect(&socket_, &QSslSocket::encryptedBytesWritten, &loop_, [this](qint64 n) {
      if (n > 0) {
        idle_.setRemainingTime(idleLimitMs_);
        loop_.quit();
      }
    });
    QObject::connect(&socket_, &QSslSocket::disconnected, &loop_, &QEventLoop::quit);
    QObject::connect(&socket_, &QSslSocket::errorOccurred, &loop_, &QEventLoop::quit);
    QObject::connect(&tick_, &QTimer::timeout, &loop_, &QEventLoop::quit);
    tick_.start(100);
  }

  ~Session() { socket_.abort(); }

  bool authenticate(const MailEndpoint &endpoint, const QByteArray &secret) {
    if (!validSmtpEndpoint(endpoint) || !EmailIdentity::validAddress(endpoint.loginName) ||
        secret.isEmpty() || secret.size() > EmailCredentialLease::maximumSecretBytes ||
        secret.contains('\0') || stopped())
      return false;

    const auto pin = endpoint.certificateSha256;
    if (!pin.isEmpty()) {
      // Only the exact loopback certificate approved for Bridge may
      // substitute for a public trust chain and hostname.
      QObject::connect(&socket_, &QSslSocket::sslErrors, &socket_,
                       [this, pin](const QList<QSslError> &errors) {
        if (socket_.peerCertificate().digest(QCryptographicHash::Sha256) != pin)
          return;
        for (const auto &error : errors) {
          if (error.error() != QSslError::SelfSignedCertificate &&
              error.error() != QSslError::SelfSignedCertificateInChain &&
              error.error() != QSslError::HostNameMismatch)
            return;
        }
        socket_.ignoreSslErrors(errors);
      });
    }

    const bool startTls = endpoint.security == ImapTransportSecurity::StartTlsRequired;
    socket_.setPeerVerifyName(endpoint.host);
    socket_.connectToHost(endpoint.host, endpoint.port);
    if (!wait([&] { return socket_.state() == QAbstractSocket::ConnectedState; }))
      return false;
    auto literal = socket_.localAddress().toString().toLatin1();
    if (socket_.localAddress().protocol() == QAbstractSocket::IPv6Protocol)
      literal.prepend("IPv6:");
    const auto ehlo = "EHLO [" + literal + ']';
    if (startTls && (reply() != 220 || !hello(ehlo) || !extensions_.contains("STARTTLS") ||
                     command("STARTTLS") != 220 || socket_.bytesAvailable()))
      return false;
    socket_.startClientEncryption();
    if (!wait([&] { return socket_.isEncrypted(); }) ||
        (!pin.isEmpty() && socket_.peerCertificate().digest(QCryptographicHash::Sha256) != pin))
      return false;
    if ((!startTls && reply() != 220) || !hello(ehlo))
      return false;

    // Only capabilities advertised inside the encrypted session count.
    const auto login = endpoint.loginName.toUtf8();
    if (mechanisms_.contains("PLAIN")) {
      QByteArray plain(1, '\0');
      plain += login;
      plain += '\0';
      plain += secret;
      auto encoded = plain.toBase64();
      plain.fill('\0');
      if (encoded.size() + 13 <= 512)
        encoded.prepend("AUTH PLAIN ");
      else if (command("AUTH PLAIN") != 334) {
        encoded.fill('\0');
        return false;
      }
      return command(std::move(encoded)) == 235;
    }
    if (mechanisms_.contains("LOGIN") && command("AUTH LOGIN") == 334 &&
        command(login.toBase64()) == 334) {
      return command(secret.toBase64()) == 235;
    }
    return false;
  }

  void quit() {
    // A delayed or missing 221 must never change an earlier acceptance.
    if (deadline_.remainingTime() > 1000)
      deadline_.setRemainingTime(1000);
    command("QUIT");
  }

  Outcome deliver(const OutboundMessage &message, const std::function<bool()> &checkpoint) {
    const auto finish = [this](Outcome outcome) {
      quit();
      return outcome;
    };
    auto mail = "MAIL FROM:<" + message.sender.toLatin1() + '>';
    if (message.requiresSmtpUtf8) {
      if (!extensions_.contains("SMTPUTF8") || !extensions_.contains("8BITMIME"))
        return finish(Outcome::Rejected);
      mail += " SMTPUTF8 BODY=8BITMIME";
    }
    if (extensions_.contains("SIZE")) {
      if (sizeLimit_ > 0 && message.mime.size() > sizeLimit_)
        return finish(Outcome::Rejected);
      mail += " SIZE=" + QByteArray::number(message.mime.size());
    }
    auto status = command(mail);
    if (status != 250)
      return finish(smtpOutcome(SubmissionPhase::BeforeData, status));
    // Failure of any recipient closes the connection before DATA. Never
    // silently submit to a subset or retry an already accepted recipient.
    for (const auto &address : message.recipients) {
      status = command("RCPT TO:<" + address.toUtf8() + '>');
      if (status != 250 && status != 251 && status != 252)
        return finish(smtpOutcome(SubmissionPhase::BeforeData, status));
    }
    status = command("DATA");
    if (status >= 400)
      return finish(smtpOutcome(SubmissionPhase::BeforeData, status));
    // Inside DATA even QUIT would count as message content. On interruption
    // abort the stream without a terminator or further SMTP commands.
    if (status != 354 || stopped() || !checkpoint())
      return Outcome::TemporaryFailure;

    const auto &mime = message.mime;
    deadline_.setRemainingTime(qMax(120000, uploadTimeoutMs(mime.size())));
    constexpr qsizetype block = 64 * 1024;
    for (qsizetype at = 0; at < mime.size(); at += block) {
      auto bytes = mime.mid(at, block);
      if ((at == 0 || mime[at - 1] == '\n') && bytes.startsWith('.'))
        bytes.prepend('.');
      bytes.replace("\n.", "\n..");
      if (!write(bytes, true))
        return interruptedUpload();
    }
    // Leave the kernel's congestion window alone, but allow most of
    // the body still waiting locally to drain before handing over DATA's
    // terminator. In-flight bytes need not wait for a round trip.
    if (!wait([&] {
          int pending = 0;
          return socket_.bytesAvailable() ||
                 ioctl(socket_.socketDescriptor(), SIOCOUTQNSD, &pending) != 0 ||
                 pending <= 64 * 1024;
        }, false, true) || socket_.bytesAvailable() ||
        socket_.state() != QAbstractSocket::ConnectedState)
      return interruptedUpload();

    // Once the terminator is handed to TLS the server may have accepted the
    // message, even if the socket reports an error before draining its queue.
    deadline_.setRemainingTime(timeouts_.acceptanceMs, Qt::PreciseTimer);
    if (socket_.write(".\r\n", 3) != 3)
      return Outcome::Unknown;
    const auto outcome = smtpOutcome(SubmissionPhase::AwaitingAcceptance, reply(false, true));
    return outcome == Outcome::Unknown ? outcome : finish(outcome);
  }

private:
  bool stopped() const {
    return deadline_.hasExpired() || (cancel_ && g_cancellable_is_cancelled(cancel_));
  }

  template <typename Done>
  bool wait(Done done, bool finalAnswer = false, bool uploading = false) {
    int previous = 0;
    // TLS writes and a shrinking kernel queue restart the same phase's timer.
    idleLimitMs_ = uploading ? timeouts_.uploadInactivityMs : timeouts_.inactivityMs;
    idle_.setRemainingTime(idleLimitMs_);
    while (!done()) {
      // A full TCP send queue can be draining for seconds without a
      // writable signal. Only count a measured reduction as progress.
      int queued = 0;
      if (uploading && ioctl(socket_.socketDescriptor(), SIOCOUTQ, &queued) == 0) {
        if (queued < previous)
          idle_.setRemainingTime(idleLimitMs_);
        previous = queued;
      }
      if (stopped() || (!finalAnswer && idle_.hasExpired()) ||
          socket_.state() == QAbstractSocket::UnconnectedState)
        return false;
      loop_.exec();
    }
    return !stopped();
  }

  bool write(QByteArrayView bytes, bool content = false) {
    if (stopped() || socket_.state() != QAbstractSocket::ConnectedState ||
        socket_.bytesAvailable() ||
        socket_.write(bytes.data(), bytes.size()) != bytes.size())
      return false;
    // bytesToWrite() omits ciphertext still queued in the transport.
    return wait([&] {
      return (content && socket_.bytesAvailable()) ||
             (socket_.bytesToWrite() == 0 &&
              (!socket_.isEncrypted() || socket_.encryptedBytesToWrite() == 0));
    }, false, content) && (!content || !socket_.bytesAvailable());
  }

  Outcome interruptedUpload() {
    if (!socket_.bytesAvailable())
      return Outcome::TemporaryFailure;
    const auto status = reply();
    // An early positive answer is not a valid acknowledgement. Do not
    // invite a second submission when the server violates the protocol.
    return status >= 400 ? smtpOutcome(SubmissionPhase::BeforeData, status)
                         : Outcome::Unknown;
  }

  int command(QByteArray line, bool capabilities = false) {
    line += "\r\n";
    const bool sent = write(line);
    line.fill('\0');
    return sent ? reply(capabilities) : 0;
  }

  bool hello(const QByteArray &ehlo) {
    mechanisms_.clear();
    extensions_.clear();
    sizeLimit_ = 0;
    return command(ehlo, true) == 250;
  }

  int reply(bool capabilities = false, bool finalAnswer = false) {
    int code = 0;
    for (int i = 0; i < 100; ++i) {
      if (!wait([&] { return socket_.canReadLine() || socket_.bytesAvailable() > 512; }, finalAnswer))
        return 0;
      const auto bytes = socket_.readLine(514);
      if (bytes.size() < 5 || bytes.size() > 512 || !bytes.endsWith("\r\n"))
        return 0;
      const auto line = bytes.chopped(2);
      if (line[0] < '2' || line[0] > '5' || line[1] < '0' || line[1] > '5' ||
          line[2] < '0' || line[2] > '9' || line.contains('\r') ||
          (line.size() > 3 && line[3] != '-' && line[3] != ' '))
        return 0;
      const auto number = line.left(3).toInt();
      if (code && number != code)
        return 0;
      code = number;
      if (capabilities && i > 0 && line.size() > 4) {
        const auto words = line.mid(4).simplified().toUpper().split(' ');
        extensions_.insert(words.first());
        if (words.first() == "AUTH")
          mechanisms_.append(words.mid(1));
        if (words.first() == "SIZE")
          sizeLimit_ = words.value(1).toLongLong();
      }
      if (line.size() == 3 || line[3] == ' ')
        return code;
    }
    return 0;
  }

  GCancellable *cancel_;
  QDeadlineTimer deadline_;
  SmtpAdapter::Timeouts timeouts_;
  int idleLimitMs_ = timeouts_.inactivityMs;
  QDeadlineTimer idle_;
  QSslSocket socket_;
  QTimer tick_;
  QEventLoop loop_;
  QSet<QByteArray> extensions_;
  QByteArrayList mechanisms_;
  qint64 sizeLimit_ = 0;
};

} // namespace

bool SmtpAdapter::verify(const MailEndpoint &endpoint, const QByteArray &secret,
                         GCancellable *cancel) {
  Session session(cancel, 20000);
  if (!session.authenticate(endpoint, secret))
    return false;
  session.quit();
  return true;
}

SubmissionOutcome SmtpAdapter::submit(
    const MailEndpoint &endpoint, const QByteArray &secret, const OutboundMessage &message,
    const std::function<bool()> &checkpoint, GCancellable *cancel) {
  return submitWithTimeouts(endpoint, secret, message, checkpoint, cancel, {});
}

SubmissionOutcome SmtpAdapter::submitWithTimeouts(
    const MailEndpoint &endpoint, const QByteArray &secret, const OutboundMessage &message,
    const std::function<bool()> &checkpoint, GCancellable *cancel, Timeouts timeouts) {
  if (!checkpoint || message.sender != endpoint.loginName || !validEnvelope(message))
    return Outcome::Rejected;
  Session session(cancel, 120000, timeouts);
  if (!session.authenticate(endpoint, secret))
    return Outcome::TemporaryFailure;
  return session.deliver(message, checkpoint);
}

} // namespace HyprShelld::Emaild
