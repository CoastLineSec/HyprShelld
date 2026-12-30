#pragma once

#include "email_identity.h"
#include "email_mime.h"

#include <QByteArray>
#include <QStringList>
#include <QStringView>

#include <optional>

namespace HyprShelld::Emaild {

struct LocalDraft;

[[nodiscard]] inline bool supportsSubmission(QStringView adapter) {
  return EmailIdentity::supported(adapter);
}

// Keep the envelope private to the engine. The canonical MIME omits Bcc.
// Addresses are stored in To, Cc, Bcc order, without display names.
struct OutboundMessage final {
  QString sender;
  QStringList recipients;
  QByteArray mime;
  QString messageId;
  bool requiresSmtpUtf8 = false;
  qsizetype blindCount = 0;
  QString inReplyTo;
  QString references;
  QString subject;
  qsizetype toCount = 0;
  bool hasAttachments = false;
  // Graph creates a small draft first when the message exceeds its
  // single-request limit. Keep the already reviewed bytes for that path.
  QByteArray detachedMime;
  QList<EmailMime::Attachment> files;
};

[[nodiscard]] bool validReplyAttachments(const LocalDraft &draft);

[[nodiscard]] std::optional<OutboundMessage>
prepareMessage(const LocalDraft &draft, QStringView outboxId, qint64 createdUtcMs);

[[nodiscard]] bool validSentHeaders(const QByteArray &mime, const QString &messageId,
                                    const QString &sender);
[[nodiscard]] bool validSubmissionHeaders(const OutboundMessage &message,
                                          bool detached = false);

// Only for a provider that takes recipients from the uploaded headers.
[[nodiscard]] std::optional<QByteArray>
privateSubmissionMime(const OutboundMessage &message, bool detached = false);

// Allow roughly 32 KiB/s after a one-minute base window. Idle timers
// remain independent so an unresponsive connection cannot use the cap.
[[nodiscard]] inline constexpr int uploadTimeoutMs(qsizetype wireSize) {
  return 60000 + int(qMin<qsizetype>(540, wireSize / (32 * 1024))) * 1000;
}

enum class SubmissionOutcome { Accepted, TemporaryFailure, Rejected, Unknown };
enum class SubmissionPhase { BeforeData, AwaitingAcceptance };

// Classify a terminated exchange. A missing final acknowledgement can mean
// the receiving server accepted the message before the connection closed.
[[nodiscard]] inline SubmissionOutcome smtpOutcome(SubmissionPhase phase,
                                                    int replyCode) {
  if (replyCode >= 400 && replyCode < 500)
    return SubmissionOutcome::TemporaryFailure;
  if (replyCode >= 500 && replyCode < 600)
    return SubmissionOutcome::Rejected;
  if (phase == SubmissionPhase::BeforeData)
    return SubmissionOutcome::TemporaryFailure;
  return replyCode == 250 ? SubmissionOutcome::Accepted : SubmissionOutcome::Unknown;
}

} // namespace HyprShelld::Emaild
