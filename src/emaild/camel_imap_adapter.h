#pragma once

#include "email_html.h"
#include "email_identity.h"
#include "mail_endpoint.h"
#include "received_part.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <optional>

typedef struct _GCancellable GCancellable;

namespace HyprShelld::Emaild {

enum class ImapSyncStatus {
  Ready,
  Invalid,
  DependencyUnavailable,
  Offline,
  TlsFailed,
  CertificateChanged,
  StartTlsUnavailable,
  AuthenticationRejected,
  AuthenticationUnavailable,
  ProtocolError,
  MalformedResponse,
  TimedOut,
  Cancelled,
  BoundsExceeded,
  FolderUnavailable,
};

[[nodiscard]] QString imapSyncStatusCode(ImapSyncStatus status);

enum class ImapSpecialUse {
  None,
  Inbox,
  Sent,
  Drafts,
  Archive,
  Junk,
  Trash,
  All,
  Flagged,
};

[[nodiscard]] QString imapSpecialUseCode(ImapSpecialUse specialUse);

struct ImapFolderMetadata final {
  QString serverIdentity;
  QString displayName;
  QString delimiter;
  QStringList attributes;
  ImapSpecialUse specialUse = ImapSpecialUse::None;
  bool selectable = true;
  bool subscribed = false;
  quint64 uidValidity = 0;
  quint64 uidNext = 0;
  quint64 highestModSequence = 0;
  std::optional<quint64> totalMessages;
  std::optional<quint64> unreadMessages;
  bool unconfirmedRange = false;

  friend bool operator==(const ImapFolderMetadata &,
                         const ImapFolderMetadata &) = default;
};

enum ImapMessageFlag : quint32 {
  ImapMessageAnswered = 1U << 0U,
  ImapMessageDeleted = 1U << 1U,
  ImapMessageDraft = 1U << 2U,
  ImapMessageFlagged = 1U << 3U,
  ImapMessageSeen = 1U << 4U,
  ImapMessageJunk = 1U << 5U,
  ImapMessageNotJunk = 1U << 6U,
};

struct ImapEnvelopeMetadata final {
  quint64 uid = 0;
  quint32 systemFlags = 0;
  QStringList keywords;
  qint64 internalDateUtcMs = 0;
  quint64 rfcSize = 0;
  QString rfcMessageId;
  QString sender;
  QStringList recipients;
  QString subject;
  QString nativeId;
  QStringList to;
  QStringList cc;
  QStringList replyTo;
  QStringList references;
  QString threadId; // Native API conversation, never an RFC header.

  friend bool operator==(const ImapEnvelopeMetadata &,
                         const ImapEnvelopeMetadata &) = default;
};

enum class ImapPageMode {
  Newest,
  StartingAtUid,
};

// Only Emaild resolves this reference from a stored header.
struct BodyRequest final {
  quint64 uid = 0;
  quint64 rfcSize = 0;
  QString nativeId;
  QString attachmentId;
  std::function<void(int)> progress;
};

enum class BodyState { Unavailable, PlainText, NoPlainText, TooLarge, Html };
struct BodyResult final {
  BodyState state = BodyState::Unavailable;
  QString plainText;
  QString htmlText;
  QList<ReceivedPart> attachments;
  bool moreAttachments = false;
  std::optional<QByteArray> file;
};

// Supplying neither MIME nor a claim callback makes this a read-only lookup.
// The callback durably consumes the single APPEND attempt before any upload.
struct SentRequest final {
  QString messageId;
  QString sender;
  QByteArray mime;
  std::function<bool()> claimAppend;
  // Only the operation that acquired the claim can return it.
  std::function<void()> releaseIncomplete = {};
  qint64 expiresAtUnixMs = 0;
};

struct FlagTarget final {
  quint64 uid = 0;
  QString nativeId;
};

// Change exactly one flag, leaving all other server state intact.
struct FlagRequest final {
  bool seen = false; // true selects Seen, false selects Flagged
  bool value = false;
  QVector<FlagTarget> targets;
};

struct FlagResult final {
  QSet<quint64> confirmed;
  bool permissionDenied = false;
};

struct MoveTarget final {
  quint64 uid = 0;
  QString nativeId;
  // For an inverse operation on a provider with multiple memberships.
  QStringList expectedMembership;
  QStringList restoreMembership;
};

struct MoveRequest final {
  QString destination; // Server identity
  quint64 destinationValidity = 0;
  QString action; // archive, move, trash, restore or undo
  QVector<MoveTarget> targets;
};

struct MoveReceipt final {
  quint64 uid = 0; // Source
  quint64 newUid = 0; // Destination
  QString nativeId; // Destination, empty for IMAP
  QStringList before; // Gmail/JMAP membership only
  QStringList after;
};

struct MoveResult final {
  QVector<MoveReceipt> confirmed;
  bool permissionDenied = false;
  bool unsupported = false;
  bool uncertain = false; // A write may have reached the provider.
  quint64 destinationValidity = 0;
};

struct ImapPageRequest final {
  QString folderServerIdentity = QStringLiteral("INBOX");
  ImapPageMode mode = ImapPageMode::Newest;
  quint64 firstUid = 1;
  quint16 maximumMessages = 50;
  quint64 expectedUidValidity = 0;
  QString role;
  QString pageToken;
  bool inventoryOnly = false;
  std::optional<BodyRequest> body;
  bool discoverIdentities = false;
  // Include an older message when reconciling the Sent mailbox.
  QString sentEmailId;
  std::optional<SentRequest> sent;
  // A bounded refresh of already cached UIDs, independent of the page cursor.
  QList<quint64> refreshUids;
  std::optional<FlagRequest> flags;
  std::optional<MoveRequest> move;
  // Only an incremental check may skip empty ranges ahead of its saved
  // cursor. Older pages and explicit lookups keep their exact bounds.
  bool forward = false;
  quint64 forwardLimit = 0; // Exclusive UIDNEXT from the first page, including sparse ranges.
  int budgetMs = 60000;
};

struct ImapSyncResult final {
  ImapSyncStatus status = ImapSyncStatus::Invalid;
  QString diagnosticCode = QStringLiteral("invalid-request");
  QString authenticationMechanism;
  QStringList capabilities;
  QVector<ImapFolderMetadata> folders;
  std::optional<ImapFolderMetadata> selectedFolder;
  QVector<ImapEnvelopeMetadata> messages;
  quint64 nextFirstUid = 0;
  bool pageComplete = false;
  QDateTime checkedUtc;
  quint64 firstFetchedUid = 0;
  QString nextPageToken;
  BodyResult body;
  std::optional<QList<SendingIdentity>> identities;
  // Missing keys mean expunged messages only after a complete, successful read.
  QHash<quint64, quint32> refreshedFlags;
  FlagResult flags;
  MoveResult move;
};

class CamelImapAdapter final {
public:
  struct Options final {
    int timeoutMs = 15000;
    quint16 maximumFolders = 512;
  };

  CamelImapAdapter();
  explicit CamelImapAdapter(Options options);

  // This is intentionally blocking and must run only on Emaild's worker
  // thread. The password is copied by value so every transient copy owned by
  // this operation can be erased before return.
  [[nodiscard]] ImapSyncResult
  sync(const MailEndpoint &endpoint, QByteArray password,
       const ImapPageRequest &request, GCancellable *cancel = nullptr) const;

private:
  Options options_;
};

} // namespace HyprShelld::Emaild
