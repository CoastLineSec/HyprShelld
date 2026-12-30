#pragma once

#include "api_mail_adapter.h"
#include "email_credential_lease_client.h"
#include "email_engine_service.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSharedPointer>
#include <QThreadPool>

#include <functional>
#include <optional>

namespace HyprShelld::Emaild {

class ImapSyncCoordinator final : public QObject {
public:
  using Completion = std::function<void(EmailSyncOutcome)>;
  using LeaseAcquire = std::function<EmailCredentialLeaseResult(
      EmailCredentialLease::Request, int)>;
  using AdapterSync = std::function<ImapSyncResult(
      const MailEndpoint &, QByteArray, const ImapPageRequest &,
      GCancellable *)>;

  struct Runtime final {
    LeaseAcquire acquireLease;
    AdapterSync sync;
    AdapterSync refresh;
    std::function<ImapSyncResult(const QString &, const EmailCredentialLeaseResult &,
                                 const ImapPageRequest &, GCancellable *)> apiSync;
    std::optional<ApiMailAdapter> submissionAdapter;
    std::function<bool(const MailEndpoint &, const QByteArray &, GCancellable *)> smtpVerify;
    std::function<SubmissionOutcome(const MailEndpoint &, const QByteArray &,
                                    const OutboundMessage &, const std::function<bool()> &,
                                    GCancellable *)> smtpSubmit;
  };

  struct Options final {
    int maximumActiveProfiles = 4;
    // Ordinary checks and reads queue before acquiring credentials.
    // Submissions have separate capacity within the same profile limit.
    int workerThreads = 1;
    int leaseTimeoutMs = 3000;
    quint16 pageSize = 50;
    int checkTimeoutMs = 60000;
  };

  explicit ImapSyncCoordinator(EmailStorage &storage,
                               QObject *parent = nullptr);
  ImapSyncCoordinator(EmailStorage &storage, Runtime runtime, Options options,
                      QObject *parent = nullptr);
  ~ImapSyncCoordinator() override;

  ImapSyncCoordinator(const ImapSyncCoordinator &) = delete;
  ImapSyncCoordinator &operator=(const ImapSyncCoordinator &) = delete;

  // Main-thread admission only. Each profile has at most one queued or active
  // job. Completion is delivered on this object's thread.
  [[nodiscard]] bool request(EmailProfileBinding binding,
                             Completion completion, MailboxTarget target = {});
  void cancel(std::optional<QString> profileId = std::nullopt);

private:
  [[nodiscard]] EmailSyncOutcome runSync(
      const EmailProfileBinding &binding, const MailboxTarget &target,
      GCancellable *cancellable) const;
  [[nodiscard]] EmailCredentialLeaseResult acquire(
      const EmailProfileBinding &binding, const QString &role, MailEndpoint &endpoint) const;
  [[nodiscard]] EmailSyncOutcome runOrganization(
      const EmailProfileBinding &binding, const QString &folderId,
      const OrganizationOperation &operation, GCancellable *cancel) const;
  [[nodiscard]] EmailSyncOutcome runFlags(
      const EmailProfileBinding &binding, const QString &folderId,
      const FlagOperation &operation, GCancellable *cancel) const;
  [[nodiscard]] EmailSyncOutcome runSmtpSubmission(
      const EmailProfileBinding &binding, const OutboxOperation &operation,
      SubmissionResult attempt, GCancellable *cancel) const;
  [[nodiscard]] EmailSyncOutcome runSubmission(
      const EmailProfileBinding &binding, const OutboxOperation &operation,
      const EmailCredentialLeaseResult &lease, SubmissionResult attempt,
      GCancellable *cancel) const;
  [[nodiscard]] EmailSyncOutcome savePage(
      const EmailProfileBinding &binding, const EmailCredentialLeaseResult &lease,
      const ImapPageRequest &request,
      const ImapSyncResult &result, const QString &forwardCursor,
      bool native, GCancellable *cancellable, bool background = false,
      bool older = false) const;

  EmailStorage &storage_;
  Runtime runtime_;
  Options options_;
  mutable QMutex refreshMutex_;
  mutable QHash<QString, quint64> refreshAfter_;
  std::atomic_int waiting_ = 0;
  QThreadPool workers_;
  QThreadPool submissions_;
  QHash<QString, QSharedPointer<GCancellable>> active_;
  bool stopping_ = false;
};

} // namespace HyprShelld::Emaild
