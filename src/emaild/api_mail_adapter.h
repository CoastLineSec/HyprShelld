#pragma once

#include "camel_imap_adapter.h"
#include "outbound_message.h"

#include <QNetworkRequest>

#include <functional>

namespace HyprShelld::Emaild {

struct GmailResult {
  SubmissionOutcome outcome = SubmissionOutcome::Unknown;
  QString emailId;
};

struct FastmailResult {
  SubmissionOutcome outcome = SubmissionOutcome::Unknown;
  bool filed = false;
  bool deliveryFailed = false;
  // A Sent copy alone can confirm filing only after a known acceptance.
  bool filingOnly = false;
};

// A single manual operation on the worker thread. The injected transport is
// synchronous and, like the production transport, must never follow redirects.
class ApiMailAdapter final {
public:
  struct Response {
    int status = 0;
    QByteArray body;
  };
  using Transport = std::function<Response(const QNetworkRequest &,
                                           const QByteArray &postBody)>;

  ApiMailAdapter() = default;
  explicit ApiMailAdapter(Transport transport);

  [[nodiscard]] ImapSyncResult sync(const QString &adapterKind,
                                    const QByteArray &accessToken,
                                    const ImapPageRequest &request,
                                    GCancellable *cancel = nullptr,
                                    const QString &accountId = {}) const;

  // Graph keeps the immutable draft ID as the message moves to Sent.
  [[nodiscard]] SubmissionOutcome submitGraph(
      const QByteArray &accessToken, const OutboundMessage &message,
      const QString &identityId, const std::function<bool(const QString &)> &checkpoint,
      GCancellable *cancel = nullptr) const;

  // Gmail assigns its id after submission. Record the send boundary first
  // so an interrupted request can be reconciled by its RFC Message-ID.
  [[nodiscard]] GmailResult submitGmail(
      const QByteArray &accessToken, const OutboundMessage &message,
      const QString &identityId, const std::function<bool()> &checkpoint,
      GCancellable *cancel = nullptr) const;
  [[nodiscard]] GmailResult checkGmail(
      const QByteArray &accessToken, const QString &emailId,
      const QString &messageId, const QString &sender,
      GCancellable *cancel = nullptr) const;

  // Persist the immutable Fastmail Email id before the only call that can
  // transfer responsibility for delivery. A status check can never submit.
  [[nodiscard]] FastmailResult submitFastmail(
      const QByteArray &accessToken, const QString &accountId,
      const OutboundMessage &message, const QString &identityId,
      const std::function<bool(const QString &)> &checkpoint,
      GCancellable *cancel = nullptr) const;
  [[nodiscard]] FastmailResult checkFastmail(
      const QByteArray &accessToken, const QString &accountId,
      const QString &emailId, const QString &messageId,
      GCancellable *cancel = nullptr) const;

private:
  Transport transport_;
};

} // namespace HyprShelld::Emaild
