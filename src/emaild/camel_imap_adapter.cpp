#include "camel_imap_adapter.h"
#include "email_attachment.h"
#include "email_flags.h"
#include "email_organization.h"
#include "email_recipients.h"
#include "note_mailbox.h"
#include "outbound_message.h"
#include "reply_headers.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QLibrary>
#include <QRegularExpression>
#include <QSet>
#include <QSslCertificate>
#include <QTemporaryDir>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>

// Emaild uses a small portion of the Camel IMAPX provider ABI.
// Camel's public folder API cannot express a bounded UID metadata fetch
// or a PEEK of a specific MIME part. Keep these declarations together so a Camel
// upgrade has one obvious qualification surface.
typedef struct _CamelIMAPXConnManager CamelIMAPXConnManager;
typedef struct _CamelIMAPXServer CamelIMAPXServer;
typedef struct _CamelIMAPXMailbox CamelIMAPXMailbox;
typedef struct _CamelIMAPXCommand CamelIMAPXCommand;

// The completed IMAPX command exposes the SELECT access mode and tagged
// COPYUID. Only inspect the union payload when the condition is COPYUID.
struct HsdImapxStatus {
  gint result;
  gint condition;
  struct {
    guint64 uidValidity;
    GArray *source;
    GArray *destination;
  } copy;
};

struct _CamelIMAPXCommand {
  CamelIMAPXServer *server;
  gint priority;
  guint32 job;
  const HsdImapxStatus *status;
};

struct HsdImapxCapabilityInfo {
  guint32 capabilities;
  GHashTable *authenticationTypes;
};

struct HsdImapxHandler {
  const gchar *response;
  gboolean (*handler)(CamelIMAPXServer *, GInputStream *, GCancellable *,
                      GError **);
  const gchar *next;
  gboolean skipRemainder;
};

namespace {

using HyprShelld::Emaild::CamelImapAdapter;
using HyprShelld::Emaild::BodyRequest;
using HyprShelld::Emaild::BodyResult;
using HyprShelld::Emaild::BodyState;
using HyprShelld::Emaild::ReceivedPart;
using HyprShelld::Emaild::receivedPart;
using HyprShelld::EmailAttachment::maxFileBytes;
using HyprShelld::EmailAttachment::maxFiles;
using HyprShelld::Emaild::maximumHtmlBodyBytes;
using HyprShelld::Emaild::maximumPlainBodyBytes;
using HyprShelld::Emaild::ImapEnvelopeMetadata;
using HyprShelld::Emaild::ImapFolderMetadata;
using HyprShelld::Emaild::ImapPageMode;
using HyprShelld::Emaild::ImapPageRequest;
using HyprShelld::Emaild::ImapSpecialUse;
using HyprShelld::Emaild::ImapSyncResult;
using HyprShelld::Emaild::ImapSyncStatus;
using HyprShelld::Emaild::ImapTransportSecurity;
using HyprShelld::Emaild::MailEndpoint;
using HyprShelld::Emaild::SentRequest;

constexpr guint32 imapxJobSelect = 7;
constexpr guint32 imapxJobStatus = 8;
constexpr guint32 imapxJobGetMessage = 11;
constexpr guint32 imapxJobAppendMessage = 13;
constexpr guint32 imapxJobMoveMessage = 15;
constexpr guint32 imapxJobRefreshInfo = 17;
constexpr guint32 imapxJobSyncChanges = 18;
constexpr guint32 imapxJobUidSearch = 31;
constexpr int imapxAtom = 256;
constexpr int imapxString = 257;
constexpr int imapxNumber = 258;
constexpr int imapxLiteral = 259;
constexpr guint32 imapxCapabilityImap4 = 1U << 0U;
constexpr guint32 imapxCapabilityImap4Rev1 = 1U << 1U;
constexpr guint32 imapxCapabilityStatus = 1U << 2U;
constexpr guint32 imapxCapabilityNamespace = 1U << 3U;
constexpr guint32 imapxCapabilityUidPlus = 1U << 4U;
constexpr guint32 imapxCapabilityLiteralPlus = 1U << 5U;
constexpr guint32 imapxCapabilityStartTls = 1U << 6U;
constexpr guint32 imapxCapabilityIdle = 1U << 7U;
constexpr guint32 imapxCapabilityCondStore = 1U << 8U;
constexpr guint32 imapxCapabilityQResync = 1U << 9U;
constexpr guint32 imapxCapabilityListStatus = 1U << 10U;
constexpr guint32 imapxCapabilityListExtended = 1U << 11U;
constexpr guint32 imapxCapabilityQuota = 1U << 12U;
constexpr guint32 imapxCapabilityMove = 1U << 13U;
constexpr guint32 imapxCapabilityNotify = 1U << 14U;
constexpr guint32 imapxCapabilitySpecialUse = 1U << 15U;
constexpr guint32 imapxCapabilityGmail = 1U << 16U;
constexpr guint32 imapxCapabilityUtf8Accept = 1U << 17U;
constexpr guint32 imapxCapabilityUtf8Only = 1U << 18U;
constexpr guint32 imapxCapabilityLoginDisabled = 1U << 19U;
constexpr guint32 imapxCapabilityPreview = 1U << 20U;
constexpr quint16 maximumPageMessages = 200;
constexpr qsizetype maximumFolderIdentity = 1024;
constexpr qsizetype maximumDisplayName = 1024;
constexpr qsizetype maximumKeywords = 64;
constexpr qsizetype maximumKeywordLength = 255;

struct ImapxApi final {
  using StoreGetConnectionManager =
      CamelIMAPXConnManager *(*)(gpointer);
  using ServerGetCapabilityInfo =
      const HsdImapxCapabilityInfo *(*)(CamelIMAPXServer *);
  using FolderListMailbox = CamelIMAPXMailbox *(*)(gpointer, GCancellable *,
                                                    GError **);
  using MailboxHasAttribute = gboolean (*)(CamelIMAPXMailbox *, const gchar *);
  using MailboxGetName = const gchar *(*)(CamelIMAPXMailbox *);
  using MailboxGetSeparator = gchar (*)(CamelIMAPXMailbox *);
  using MailboxGetUint32 = guint32 (*)(CamelIMAPXMailbox *);
  using MailboxGetUint64 = guint64 (*)(CamelIMAPXMailbox *);
  using ServerEnsureSelected = gboolean (*)(CamelIMAPXServer *,
                                             CamelIMAPXMailbox *,
                                             GCancellable *, GError **);
  using CommandNew = CamelIMAPXCommand *(*)(CamelIMAPXServer *, guint32,
                                             const gchar *, ...);
  using CommandUnref = void (*)(CamelIMAPXCommand *);
  using Tokenise = gint (*)(const gchar *, guint);
  using RegisterHandler = const HsdImapxHandler *(*)(CamelIMAPXServer *,
                                                    const gchar *,
                                                    const HsdImapxHandler *);
  using StreamToken = int (*)(GInputStream *, guchar **, guint *,
                              GCancellable *, GError **);
  using ServerProcessCommand = gboolean (*)(CamelIMAPXServer *,
                                              CamelIMAPXCommand *,
                                              const gchar *, GCancellable *,
                                              GError **);

  QLibrary library;
  StoreGetConnectionManager storeGetConnectionManager = nullptr;
  ServerGetCapabilityInfo serverGetCapabilityInfo = nullptr;
  FolderListMailbox folderListMailbox = nullptr;
  MailboxHasAttribute mailboxHasAttribute = nullptr;
  MailboxGetName mailboxGetName = nullptr;
  MailboxGetSeparator mailboxGetSeparator = nullptr;
  MailboxGetUint32 mailboxGetMessages = nullptr;
  MailboxGetUint32 mailboxGetUnseen = nullptr;
  MailboxGetUint32 mailboxGetUidNext = nullptr;
  MailboxGetUint32 mailboxGetPermanentFlags = nullptr;
  MailboxGetUint32 mailboxGetUidValidity = nullptr;
  MailboxGetUint64 mailboxGetHighestModSequence = nullptr;
  ServerEnsureSelected serverEnsureSelected = nullptr;
  CommandNew commandNew = nullptr;
  CommandUnref commandUnref = nullptr;
  Tokenise tokenise = nullptr;
  ServerProcessCommand serverProcessCommand = nullptr;
  RegisterHandler registerHandler = nullptr;
  StreamToken streamToken = nullptr;
  void (*setLiteral)(GInputStream *, guint) = nullptr;
  void (*setUidNext)(CamelIMAPXMailbox *, guint32) = nullptr;
  bool ready = false;

  ImapxApi() {
    QString providerDirectory;
#ifdef HYPRSHELLD_CAMEL_PROVIDER_DIR
    providerDirectory = QString::fromUtf8(HYPRSHELLD_CAMEL_PROVIDER_DIR);
#endif
    // This fallback is useful only for direct developer compilation. Packaged
    // builds provide the pkg-config camel_providerdir above, so a relocated
    // provider never depends on this conventional path.
    if (providerDirectory.isEmpty())
      providerDirectory =
          QStringLiteral("/usr/lib/evolution-data-server/camel-providers");
    library.setFileName(
        QDir(providerDirectory).filePath(QStringLiteral("libcamelimapx.so")));
    library.setLoadHints(QLibrary::ResolveAllSymbolsHint |
                         QLibrary::PreventUnloadHint);
    if (!library.load())
      return;

    const auto resolve = [this](auto &target, const char *name) {
      using Function = std::remove_reference_t<decltype(target)>;
      target = reinterpret_cast<Function>(library.resolve(name));
      return target != nullptr;
    };
    ready =
        resolve(storeGetConnectionManager,
                "camel_imapx_store_get_conn_manager") &&
        resolve(serverGetCapabilityInfo,
                "camel_imapx_server_get_capability_info") &&
        resolve(folderListMailbox, "camel_imapx_folder_list_mailbox") &&
        resolve(mailboxGetName, "camel_imapx_mailbox_get_name") &&
        resolve(mailboxGetSeparator,
                "camel_imapx_mailbox_get_separator") &&
        resolve(mailboxGetMessages, "camel_imapx_mailbox_get_messages") &&
        resolve(mailboxGetUnseen, "camel_imapx_mailbox_get_unseen") &&
        resolve(mailboxGetUidNext, "camel_imapx_mailbox_get_uidnext") &&
        resolve(mailboxGetUidValidity,
                "camel_imapx_mailbox_get_uidvalidity") &&
        resolve(mailboxGetHighestModSequence,
                "camel_imapx_mailbox_get_highestmodseq") &&
        resolve(serverEnsureSelected,
                "camel_imapx_server_ensure_selected_sync") &&
        resolve(commandNew, "camel_imapx_command_new") &&
        resolve(commandUnref, "camel_imapx_command_unref") &&
        resolve(serverProcessCommand,
                "camel_imapx_server_process_command_sync");
    resolve(mailboxHasAttribute, "camel_imapx_mailbox_has_attribute");
    resolve(mailboxGetPermanentFlags, "camel_imapx_mailbox_get_permanentflags");
    resolve(tokenise, "imapx_tokenise");
    resolve(registerHandler, "camel_imapx_server_register_untagged_handler");
    resolve(streamToken, "camel_imapx_input_stream_token");
    resolve(setLiteral, "camel_imapx_input_stream_set_literal");
    resolve(setUidNext, "camel_imapx_mailbox_set_uidnext");
  }
};

ImapxApi &imapxApi() {
  static ImapxApi api;
  return api;
}

typedef struct _HsdEmaildImapSession HsdEmaildImapSession;
typedef struct _HsdEmaildImapSessionClass HsdEmaildImapSessionClass;

struct _HsdEmaildImapSession {
  CamelSession parentInstance;
  guint authenticationAttempts;
  CamelAuthenticationResult authenticationResult;
  gboolean repeatedAttempt;
  gboolean requirePinnedLoopback;
  gboolean certificatePrompted;
  gboolean certificateMatch;
  guint8 certificateSha256[32];
};

struct _HsdEmaildImapSessionClass {
  CamelSessionClass parentClass;
};

G_DEFINE_TYPE(HsdEmaildImapSession, hsd_emaild_imap_session,
              CAMEL_TYPE_SESSION)

void setClosedAuthenticationError(GError **error) {
  if (error && !*error) {
    g_set_error_literal(error, CAMEL_SERVICE_ERROR,
                        CAMEL_SERVICE_ERROR_CANT_AUTHENTICATE,
                        "Mail authentication failed");
  }
}

gchar *getPassword(CamelSession *, CamelService *, const gchar *,
                   const gchar *, guint32, GError **error) {
  setClosedAuthenticationError(error);
  return nullptr;
}

gboolean forgetPassword(CamelSession *, CamelService *service, const gchar *,
                        GError **) {
  camel_service_set_password(service, nullptr);
  return TRUE;
}

QByteArray certificateSha256(GTlsCertificate *certificate) {
  if (!certificate)
    return {};
  gchar *rawPem = nullptr;
  g_object_get(G_OBJECT(certificate), "certificate-pem", &rawPem, nullptr);
  std::unique_ptr<gchar, decltype(&g_free)> pem(rawPem, &g_free);
  if (!pem)
    return {};
  const QSslCertificate parsed(QByteArray(pem.get()), QSsl::Pem);
  return parsed.isNull() ? QByteArray{}
                         : parsed.digest(QCryptographicHash::Sha256);
}

CamelCertTrust trustPrompt(CamelSession *base, CamelService *,
                           GTlsCertificate *certificate,
                           GTlsCertificateFlags errors) {
  auto *session = reinterpret_cast<HsdEmaildImapSession *>(base);
  if (!session->requirePinnedLoopback)
    return CAMEL_CERT_TRUST_NEVER;

  session->certificatePrompted = TRUE;
  constexpr auto allowedErrors = static_cast<GTlsCertificateFlags>(
      G_TLS_CERTIFICATE_UNKNOWN_CA | G_TLS_CERTIFICATE_BAD_IDENTITY);
  const auto unexpectedErrors =
      static_cast<GTlsCertificateFlags>(errors & ~allowedErrors);
  const auto digest = certificateSha256(certificate);
  const bool matches =
      unexpectedErrors == 0 && digest.size() == 32 &&
      std::memcmp(digest.constData(), session->certificateSha256, 32) == 0;
  if (!matches)
    session->certificateMatch = FALSE;
  return matches ? CAMEL_CERT_TRUST_TEMPORARY : CAMEL_CERT_TRUST_NEVER;
}

gboolean authenticate(CamelSession *base, CamelService *service,
                      const gchar *mechanism, GCancellable *cancellable,
                      GError **error) {
  auto *session = reinterpret_cast<HsdEmaildImapSession *>(base);
  if (session->requirePinnedLoopback &&
      (!session->certificatePrompted || !session->certificateMatch)) {
    session->certificateMatch = FALSE;
    setClosedAuthenticationError(error);
    return FALSE;
  }
  if (session->authenticationAttempts != 0) {
    session->repeatedAttempt = TRUE;
    setClosedAuthenticationError(error);
    return FALSE;
  }

  session->authenticationAttempts = 1;
  session->authenticationResult = camel_service_authenticate_sync(
      service, mechanism, cancellable, error);
  if (session->authenticationResult == CAMEL_AUTHENTICATION_REJECTED ||
      (session->authenticationResult == CAMEL_AUTHENTICATION_ERROR && error &&
       !*error))
    setClosedAuthenticationError(error);
  return session->authenticationResult == CAMEL_AUTHENTICATION_ACCEPTED;
}

void hsd_emaild_imap_session_class_init(HsdEmaildImapSessionClass *klass) {
  auto *sessionClass = CAMEL_SESSION_CLASS(klass);
  sessionClass->get_password = getPassword;
  sessionClass->forget_password = forgetPassword;
  sessionClass->trust_prompt = trustPrompt;
  sessionClass->authenticate_sync = authenticate;
}

void hsd_emaild_imap_session_init(HsdEmaildImapSession *session) {
  session->authenticationAttempts = 0;
  session->authenticationResult = CAMEL_AUTHENTICATION_ERROR;
  session->repeatedAttempt = FALSE;
  session->requirePinnedLoopback = FALSE;
  session->certificatePrompted = FALSE;
  session->certificateMatch = TRUE;
  std::memset(session->certificateSha256, 0,
              sizeof(session->certificateSha256));
}

template <typename T> struct GObjectDeleter {
  void operator()(T *value) const {
    if (value)
      g_object_unref(value);
  }
};

template <typename T>
using GObjectPointer = std::unique_ptr<T, GObjectDeleter<T>>;

struct FolderInfoDeleter {
  void operator()(CamelFolderInfo *value) const {
    if (value)
      camel_folder_info_free(value);
  }
};

using FolderInfoPointer =
    std::unique_ptr<CamelFolderInfo, FolderInfoDeleter>;

void eraseSecret(QByteArray &secret) {
  secret.detach();
  volatile char *bytes = secret.data();
  for (qsizetype index = 0; index < secret.size(); ++index)
    bytes[index] = 0;
  secret.clear();
  secret.squeeze();
}

class SecretEraser final {
public:
  explicit SecretEraser(QByteArray &secret) : secret_(secret) {}
  ~SecretEraser() { eraseSecret(secret_); }

private:
  QByteArray &secret_;
};

bool validPassword(const QByteArray &password) {
  if (password.isEmpty() || password.size() > 4096 || password.contains('\0') ||
      !g_utf8_validate(password.constData(), password.size(), nullptr))
    return false;
  for (const char *cursor = password.constData(),
                  *end = cursor + password.size();
       cursor < end; cursor = g_utf8_next_char(cursor)) {
    const auto character = g_utf8_get_char(cursor);
    const auto category = g_unichar_type(character);
    if (character == 0 || category == G_UNICODE_CONTROL ||
        category == G_UNICODE_FORMAT ||
        category == G_UNICODE_LINE_SEPARATOR ||
        category == G_UNICODE_PARAGRAPH_SEPARATOR)
      return false;
  }
  return true;
}

bool validRequestText(const QString &text, qsizetype maximum,
                      bool allowEmpty = false) {
  if ((!allowEmpty && text.isEmpty()) || text.size() > maximum ||
      !text.isValidUtf16())
    return false;
  for (const auto character : text) {
    if (character.category() == QChar::Other_Control ||
        (character.category() == QChar::Other_Format &&
         character != u'\u200c' && character != u'\u200d') ||
        character.category() == QChar::Separator_Line ||
        character.category() == QChar::Separator_Paragraph)
      return false;
  }
  return true;
}

std::optional<QString> checkedUtf8(const gchar *value, qsizetype maximum,
                                   bool allowEmpty = true) {
  if (!value)
    return allowEmpty ? std::optional<QString>(QString{}) : std::nullopt;
  const auto length = std::strlen(value);
  if (length > static_cast<std::size_t>(maximum) * 4 ||
      !g_utf8_validate(value, static_cast<gssize>(length), nullptr))
    return std::nullopt;
  const auto text = QString::fromUtf8(value, static_cast<qsizetype>(length));
  return validRequestText(text, maximum, allowEmpty)
             ? std::optional<QString>(text)
             : std::nullopt;
}

// A resumed TLS handshake can skip Camel's trust prompt. GIO owns both
// connections (including STARTTLS), so turn off session ticket storage when
// an untrusted loopback certificate is presented. This hook cannot grant
// trust. The session still requires an exact pin on each connection.
gboolean preventBridgeResumption(GSignalInvocationHint *, guint count,
                                 const GValue *values, gpointer) {
  if (count == 0)
    return TRUE;
  auto *connection = G_OBJECT(g_value_get_object(&values[0]));
  if (!G_IS_TLS_CLIENT_CONNECTION(connection))
    return TRUE;
  auto *identity = g_tls_client_connection_get_server_identity(
      G_TLS_CLIENT_CONNECTION(connection));
  if (!G_IS_NETWORK_ADDRESS(identity) ||
      g_strcmp0(g_network_address_get_hostname(G_NETWORK_ADDRESS(identity)),
                "127.0.0.1") != 0)
    return TRUE;
  auto *property = g_object_class_find_property(
      G_OBJECT_GET_CLASS(connection), "session-resumption-enabled");
  if (property && (property->flags & G_PARAM_WRITABLE))
    g_object_set(connection, "session-resumption-enabled", FALSE, nullptr);
  return TRUE;
}

struct CamelRuntime final {
  QTemporaryDir state{
      QDir::tempPath() + QStringLiteral("/hyprshelld-emaild-imap-XXXXXX")};
  bool ready = false;
  std::mutex operationMutex;
  std::condition_variable operationChanged;
  QList<const class ConnectionTurn *> operations;
  guint certificateSignal = 0;
  gulong certificateHook = 0;

  CamelRuntime() {
    if (!state.isValid() ||
        !QFile::setPermissions(state.path(),
                               QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                   QFileDevice::ExeOwner))
      return;
    const auto path = QFile::encodeName(state.path());
    ready = camel_init(path.constData(), FALSE) == 0;
    if (ready) {
      camel_provider_init();
      // Class initialization registers the signal before the first handshake.
      auto *tlsClass = g_type_class_ref(G_TYPE_TLS_CONNECTION);
      certificateSignal =
          g_signal_lookup("accept-certificate", G_TYPE_TLS_CONNECTION);
      g_type_class_unref(tlsClass);
      if (certificateSignal)
        certificateHook = g_signal_add_emission_hook(
            certificateSignal, 0, preventBridgeResumption, nullptr, nullptr);
    }
  }

  ~CamelRuntime() {
    if (certificateHook)
      g_signal_remove_emission_hook(certificateSignal, certificateHook);
    if (ready)
      camel_shutdown();
  }
};

CamelRuntime &camelRuntime() {
  static CamelRuntime runtime;
  return runtime;
}

ImapSyncResult result(ImapSyncStatus status) {
  return {status,
          HyprShelld::Emaild::imapSyncStatusCode(status),
          {},
          {},
          {},
          std::nullopt,
          {},
          0,
          false,
          QDateTime::currentDateTimeUtc()};
}

ImapSyncStatus mapError(const GError *error,
                        ImapTransportSecurity security,
                        bool authenticationRejected, bool repeatedAttempt,
                        bool queryingAuthentication) {
  if (authenticationRejected)
    return ImapSyncStatus::AuthenticationRejected;
  if (repeatedAttempt)
    return ImapSyncStatus::ProtocolError;
  if (!error)
    return ImapSyncStatus::ProtocolError;
  if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    return ImapSyncStatus::Cancelled;
  if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT))
    return ImapSyncStatus::TimedOut;
  const auto *domainName = g_quark_to_string(error->domain);
  if (domainName &&
      std::strcmp(domainName, "camel-imapx-error-quark") == 0 &&
      error->code == 1)
    return ImapSyncStatus::MalformedResponse;
  if (error->domain == G_TLS_ERROR)
    return ImapSyncStatus::TlsFailed;
  if (error->domain == G_RESOLVER_ERROR)
    return ImapSyncStatus::Offline;
  if (error->domain == G_IO_ERROR) {
    switch (error->code) {
    case G_IO_ERROR_INVALID_DATA:
      return ImapSyncStatus::MalformedResponse;
    case G_IO_ERROR_HOST_NOT_FOUND:
    case G_IO_ERROR_HOST_UNREACHABLE:
    case G_IO_ERROR_NETWORK_UNREACHABLE:
    case G_IO_ERROR_CONNECTION_REFUSED:
    case G_IO_ERROR_PROXY_FAILED:
    case G_IO_ERROR_PROXY_AUTH_FAILED:
    case G_IO_ERROR_PROXY_NEED_AUTH:
    case G_IO_ERROR_PROXY_NOT_ALLOWED:
    case G_IO_ERROR_NOT_CONNECTED:
      return ImapSyncStatus::Offline;
    default:
      break;
    }
  }
  if (g_error_matches(error, CAMEL_SERVICE_ERROR,
                      CAMEL_SERVICE_ERROR_CANT_AUTHENTICATE))
    return ImapSyncStatus::AuthenticationUnavailable;
  if (queryingAuthentication &&
      security == ImapTransportSecurity::StartTlsRequired)
    return ImapSyncStatus::StartTlsUnavailable;
  return ImapSyncStatus::ProtocolError;
}

QByteArray chooseMechanism(GList *types) {
  QByteArray plain;
  QByteArray login;
  QByteArray password;
  for (auto *node = types; node; node = node->next) {
    const auto *type = static_cast<const CamelServiceAuthType *>(node->data);
    if (!type || !type->need_password || !type->authproto)
      continue;
    const QByteArray candidate(type->authproto);
    if (candidate.compare("PLAIN", Qt::CaseInsensitive) == 0)
      plain = "PLAIN";
    else if (candidate.compare("LOGIN", Qt::CaseInsensitive) == 0)
      login = "LOGIN";
    else if (candidate.isEmpty())
      password = "PASSWORD";
  }
  if (!plain.isEmpty())
    return plain;
  if (!login.isEmpty())
    return login;
  return password;
}

const char *camelMechanism(const QByteArray &mechanism) {
  return mechanism == "PASSWORD" ? "" : mechanism.constData();
}

struct ServerCapture final {
  CamelIMAPXServer *server = nullptr;

  ~ServerCapture() {
    if (server)
      g_object_unref(server);
  }

  void replace(CamelIMAPXServer *value) {
    if (value)
      g_object_ref(value);
    if (server)
      g_object_unref(server);
    server = value;
  }
};

void connectionCreated(CamelIMAPXConnManager *, CamelIMAPXServer *server,
                       gpointer data) {
  static_cast<ServerCapture *>(data)->replace(server);
}

class SignalGuard final {
public:
  SignalGuard(gpointer instance, gulong handler)
      : instance_(instance), handler_(handler) {}
  ~SignalGuard() {
    if (instance_ && handler_)
      g_signal_handler_disconnect(instance_, handler_);
  }

private:
  gpointer instance_;
  gulong handler_;
};

class ConnectionGuard final {
public:
  explicit ConnectionGuard(CamelService *service) : service_(service) {}
  void activate() { connected_ = true; }
  ~ConnectionGuard() {
    if (connected_)
      camel_service_disconnect_sync(service_, FALSE, nullptr, nullptr);
  }

private:
  CamelService *service_;
  bool connected_ = false;
};

QStringList capabilityNames(guint32 capabilities) {
  struct Entry {
    guint32 flag;
    const char *name;
  };
  static constexpr Entry entries[]{
      {imapxCapabilityImap4, "IMAP4"},
      {imapxCapabilityImap4Rev1, "IMAP4REV1"},
      {imapxCapabilityStatus, "STATUS"},
      {imapxCapabilityNamespace, "NAMESPACE"},
      {imapxCapabilityUidPlus, "UIDPLUS"},
      {imapxCapabilityLiteralPlus, "LITERAL+"},
      {imapxCapabilityStartTls, "STARTTLS"},
      {imapxCapabilityIdle, "IDLE"},
      {imapxCapabilityCondStore, "CONDSTORE"},
      {imapxCapabilityQResync, "QRESYNC"},
      {imapxCapabilityListStatus, "LIST-STATUS"},
      {imapxCapabilityListExtended, "LIST-EXTENDED"},
      {imapxCapabilityQuota, "QUOTA"},
      {imapxCapabilityMove, "MOVE"},
      {imapxCapabilityNotify, "NOTIFY"},
      {imapxCapabilitySpecialUse, "SPECIAL-USE"},
      {imapxCapabilityGmail, "X-GM-EXT-1"},
      {imapxCapabilityUtf8Accept, "UTF8=ACCEPT"},
      {imapxCapabilityUtf8Only, "UTF8=ONLY"},
      {imapxCapabilityLoginDisabled, "LOGINDISABLED"},
      {imapxCapabilityPreview, "PREVIEW"},
  };
  QStringList output;
  for (const auto &entry : entries) {
    if ((capabilities & entry.flag) != 0)
      output.append(QString::fromLatin1(entry.name));
  }
  return output;
}

QStringList folderAttributes(CamelFolderInfoFlags flags) {
  QStringList output;
  const auto add = [&](CamelFolderInfoFlags flag, const char *name) {
    if ((flags & flag) != 0)
      output.append(QString::fromLatin1(name));
  };
  add(CAMEL_FOLDER_NOSELECT, "\\Noselect");
  add(CAMEL_FOLDER_NOINFERIORS, "\\Noinferiors");
  add(CAMEL_FOLDER_CHILDREN, "\\HasChildren");
  add(CAMEL_FOLDER_NOCHILDREN, "\\HasNoChildren");
  add(CAMEL_FOLDER_SUBSCRIBED, "\\Subscribed");
  add(CAMEL_FOLDER_VIRTUAL, "\\Virtual");
  add(CAMEL_FOLDER_SYSTEM, "\\System");
  add(CAMEL_FOLDER_SHARED_TO_ME, "\\SharedToMe");
  add(CAMEL_FOLDER_SHARED_BY_ME, "\\SharedByMe");
  add(CAMEL_FOLDER_READONLY, "\\ReadOnly");
  add(CAMEL_FOLDER_WRITEONLY, "\\WriteOnly");
  add(CAMEL_FOLDER_FLAGGED, "\\Flagged");
  return output;
}

ImapSpecialUse specialUse(CamelFolderInfoFlags flags,
                          const QString &identity) {
  switch (flags & CAMEL_FOLDER_TYPE_MASK) {
  case CAMEL_FOLDER_TYPE_INBOX:
    return ImapSpecialUse::Inbox;
  case CAMEL_FOLDER_TYPE_SENT:
    return ImapSpecialUse::Sent;
  case CAMEL_FOLDER_TYPE_DRAFTS:
    return ImapSpecialUse::Drafts;
  case CAMEL_FOLDER_TYPE_ARCHIVE:
    return ImapSpecialUse::Archive;
  case CAMEL_FOLDER_TYPE_JUNK:
    return ImapSpecialUse::Junk;
  case CAMEL_FOLDER_TYPE_TRASH:
    return ImapSpecialUse::Trash;
  case CAMEL_FOLDER_TYPE_ALL:
    return ImapSpecialUse::All;
  default:
    break;
  }
  if ((flags & CAMEL_FOLDER_FLAGGED) != 0)
    return ImapSpecialUse::Flagged;
  // Servers without SPECIAL-USE sometimes expose these conventional
  // top-level names. Never infer roles from an arbitrary nested path.
  const auto name = identity.toCaseFolded();
  if (name == u"inbox")
    return ImapSpecialUse::Inbox;
  if (name == u"sent" || name == u"sent items" || name == u"sent messages")
    return ImapSpecialUse::Sent;
  if (name == u"junk" || name == u"junk email" || name == u"junk e-mail" ||
      name == u"spam" || name == u"junk mail")
    return ImapSpecialUse::Junk;
  if (name == u"archive")
    return ImapSpecialUse::Archive;
  if (name == u"trash" || name == u"deleted items" || name == u"deleted messages")
    return ImapSpecialUse::Trash;
  return ImapSpecialUse::None;
}

void flattenFolderInfo(CamelFolderInfo *node,
                       QVector<CamelFolderInfo *> &output,
                       quint16 maximumFolders, bool &exceeded) {
  for (auto *current = node; current; current = current->next) {
    if (output.size() >= maximumFolders) {
      exceeded = true;
      return;
    }
    output.append(current);
    if (current->child)
      flattenFolderInfo(current->child, output, maximumFolders, exceeded);
    if (exceeded)
      return;
  }
}

bool runStatus(ImapxApi &api, CamelIMAPXServer *server,
               CamelIMAPXMailbox *mailbox,
               bool condStore, GCancellable *cancellable,
               std::unique_ptr<GError, decltype(&g_error_free)> &error) {
  auto *command = api.commandNew(
      server, imapxJobStatus,
      condStore
          ? "STATUS %M (MESSAGES UNSEEN UIDVALIDITY UIDNEXT HIGHESTMODSEQ)"
          : "STATUS %M (MESSAGES UNSEEN UIDVALIDITY UIDNEXT)",
      mailbox);
  if (!command)
    return false;
  GError *rawError = nullptr;
  const bool success = api.serverProcessCommand(
      server, command, "Mailbox status failed", cancellable, &rawError);
  api.commandUnref(command);
  error.reset(rawError);
  return success;
}

bool readMailboxStatus(ImapxApi &api, CamelIMAPXMailbox *mailbox,
                       ImapFolderMetadata &folder) {
  folder.uidValidity = api.mailboxGetUidValidity(mailbox);
  folder.uidNext = api.mailboxGetUidNext(mailbox);
  folder.highestModSequence = api.mailboxGetHighestModSequence(mailbox);
  folder.totalMessages = api.mailboxGetMessages(mailbox);
  folder.unreadMessages = api.mailboxGetUnseen(mailbox);
  if (folder.serverIdentity.compare(u"INBOX", Qt::CaseInsensitive) == 0 &&
      *folder.unreadMessages > *folder.totalMessages)
    folder.unreadMessages = folder.totalMessages;
  return folder.uidValidity && folder.uidNext &&
         *folder.unreadMessages <= *folder.totalMessages;
}

constexpr auto responseCaptureKey = "hyprshelld-imap-response";

struct FetchField {
  int kind = 0;
  QByteArray text;
  QList<FetchField> children;
};

// In a repaired display name, 0x5c can be the last byte of a character
// rather than an escape. Ambiguous comment nesting can swallow a later
// mailbox, even if the parser reports a successful decode.
bool ambiguousRecipientComment(QByteArrayView value) {
  const auto lastAt = value.lastIndexOf('@');
  int depth = 0;
  bool quoted = false;
  for (qsizetype i = 0; i < lastAt; ++i) {
    const char c = value[i];
    if (c == '\\' && (depth || quoted)) {
      const char next = value[++i];
      if (depth && (next == '(' || next == ')'))
        return true;
    } else if (!depth && c == '"') {
      quoted = !quoted;
    } else if (!quoted && c == '(') {
      ++depth;
    } else if (depth && c == ')') {
      --depth;
    }
  }
  return false;
}

// Read the complete literal without holding an unbounded block or turning
// the prefix of a long address into a plausible delivery target.
struct IncomingHeaders {
  HyprShelld::Emaild::HeaderParsing::MimeHeaders parsed;
  QByteArray field;
  bool clipped = false;
  bool atLineStart = true;

  void flush() {
    const auto colon = field.indexOf(':');
    if (colon > 0) {
      const auto name = QString::fromLatin1(field.first(colon)).trimmed().toLower();
      if (name != u"bcc") {
        const auto bytes = QByteArrayView(field).sliced(colon + 1).trimmed();
        const bool repaired = !bytes.isValidUtf8();
        const bool address = name == u"from" || name == u"reply-to" ||
                             name == u"to" || name == u"cc";
        // A trailing multibyte 0x5c can also hide a closing quote.
        if ((repaired && name != u"subject" &&
             (!address || bytes.contains("\\\"") ||
              (name != u"from" && ambiguousRecipientComment(bytes)))) ||
            !parsed.addIncoming(name, QString::fromUtf8(bytes), clipped, repaired))
          parsed.addIncoming(name, {}, true);
      }
    }
    field.clear();
    clipped = false;
  }

  void consume(QByteArrayView bytes) {
    constexpr qsizetype limit = 4 * HyprShelld::Emaild::HeaderParsing::maxHeader + 64;
    while (!bytes.empty()) {
      if (atLineStart && bytes.front() != ' ' && bytes.front() != '\t')
        flush();
      const auto end = bytes.indexOf('\n');
      atLineStart = end >= 0;
      const auto length = atLineStart ? end + 1 : bytes.size();
      const auto kept = std::min(length, limit - field.size());
      field.append(bytes.data(), kept);
      clipped |= kept < length;
      bytes = bytes.sliced(length);
    }
  }

  bool read(GInputStream *stream, GCancellable *cancel, GError **error,
            int kind, const guchar *data, guint length) {
    if (kind == imapxString) {
      consume(QByteArrayView(reinterpret_cast<const char *>(data), length));
    } else {
      char buffer[16384];
      while (length > 0) {
        const auto count = std::min(length, guint(sizeof(buffer)));
        gsize bytes = 0;
        if (!g_input_stream_read_all(stream, buffer, count, &bytes, cancel, error) ||
            bytes != count)
          return false;
        consume(QByteArrayView(buffer, count));
        length -= count;
      }
    }
    flush();
    parsed.finish();
    HyprShelld::Emaild::HeaderParsing::boundIncoming(parsed.message);
    return true;
  }
};

// Flags can outnumber the structural token budget. Consume all of them,
// retaining system state even if the keyword list is already full.
bool messageFlags(GInputStream *stream, GCancellable *cancel, GError **error,
                  ImapEnvelopeMetadata &message, bool strict) {
  using namespace HyprShelld::Emaild;
  QSet<QString> seen;
  bool finished = false;
  while (!finished) {
    QByteArray text;
    if (strict) {
      guchar *data = nullptr;
      guint length = 0;
      const int kind = imapxApi().streamToken(stream, &data, &length, cancel, error);
      if (kind == ')')
        break;
      if ((kind != imapxAtom && kind != imapxNumber) || length > 4 * maximumKeywordLength)
        return false;
      text = QByteArray(reinterpret_cast<const char *>(data), length);
    } else {
      // Camel's general tokenizer splits brackets and a leading '+'. Read
      // one bounded flag at a time so parts never become independent flags.
      const auto setLiteral = imapxApi().setLiteral;
      if (!setLiteral)
        return false;
      for (;;) {
        char c;
        setLiteral(stream, 1);
        if (g_input_stream_read(stream, &c, 1, cancel, error) != 1 ||
            c == '(' || c == '\0' || c == '\r' || c == '\n' ||
            c == '"' || c == '{' || c == '*')
          return false;
        if (c == ')' || c == ' ') {
          finished = c == ')';
          break;
        }
        if (text.size() <= 4 * maximumKeywordLength)
          text.append(c);
      }
      if (text.isEmpty() || text.size() > 4 * maximumKeywordLength)
        continue;
    }
    const auto flag = text.toUpper();
    if (flag == "\\SEEN")
      message.systemFlags |= ImapMessageSeen;
    else if (flag == "\\ANSWERED")
      message.systemFlags |= ImapMessageAnswered;
    else if (flag == "\\DELETED")
      message.systemFlags |= ImapMessageDeleted;
    else if (flag == "\\DRAFT")
      message.systemFlags |= ImapMessageDraft;
    else if (flag == "\\FLAGGED")
      message.systemFlags |= ImapMessageFlagged;
    else if (flag == "JUNK" || flag == "$JUNK")
      message.systemFlags |= ImapMessageJunk;
    else if (flag == "NOTJUNK" || flag == "$NOTJUNK")
      message.systemFlags |= ImapMessageNotJunk;
    else if (flag != "\\RECENT") {
      const auto keyword = checkedUtf8(text.constData(), maximumKeywordLength, false);
      if (!keyword || text.contains('\0') || message.keywords.size() >= maximumKeywords ||
          seen.contains(keyword->toCaseFolded()) ||
          std::ranges::any_of(*keyword, [](QChar c) { return c.isSpace() || c == u'\\'; })) {
        if (strict)
          return false;
        continue;
      }
      seen.insert(keyword->toCaseFolded());
      message.keywords.append(*keyword);
    }
  }
  // Persistence represents these two system flags as keywords.
  const auto keywordSlots = maximumKeywords - bool(message.systemFlags & ImapMessageJunk)
                                     - bool(message.systemFlags & ImapMessageNotJunk);
  if (message.keywords.size() > keywordSlots)
    message.keywords.resize(keywordSlots);
  message.keywords.sort(Qt::CaseSensitive);
  return true;
}

struct FetchReader {
  ImapEnvelopeMetadata *metadata = nullptr;
  bool strict = false;
  const BodyRequest *download = nullptr;
  guint expectedBytes = 0;
  qsizetype remainingBytes = 96 * 1024;
  int remainingTokens = 8192;

  // Camel's tokenizer leaves literal bytes in the stream. Check their
  // declared size before allocation, including literals in MIME parameters.
  bool readList(GInputStream *stream, GCancellable *cancel, GError **error,
                QList<FetchField> &fields, int depth) {
    if (depth > 24)
      return false;
    while (remainingTokens-- > 0) {
      guchar *data = nullptr;
      guint length = 0;
      const int kind =
          imapxApi().streamToken(stream, &data, &length, cancel, error);
      if (kind == ')')
        return true;
      if (metadata && depth == 1 && !fields.isEmpty()) {
        const auto &key = fields.constLast();
        if (kind == '(' && key.kind == imapxAtom && key.text.toUpper() == "FLAGS") {
          if (!messageFlags(stream, cancel, error, *metadata, strict))
            return false;
          fields.emplaceBack().kind = kind;
          continue;
        }
        if (!strict && key.kind == ']' && (kind == imapxLiteral || kind == imapxString)) {
          IncomingHeaders headers{{*metadata, {}}, {}};
          if (!headers.read(stream, cancel, error, kind, data, length))
            return false;
          fields.emplaceBack().kind = kind;
          continue;
        }
      }
      if (kind < 0 || length > remainingBytes)
        return false;
      remainingBytes -= length;
      auto &field = fields.emplaceBack();
      field.kind = kind;
      if (kind == '(') {
        if (!readList(stream, cancel, error, field.children, depth + 1))
          return false;
      } else if (kind == imapxLiteral) {
        if (download && (depth != 1 || length != expectedBytes))
          return false;
        field.text.resize(length);
        int lastProgress = 0;
        for (guint offset = 0; offset < length;) {
          const guint count = std::min(length - offset, 64U * 1024);
          gsize bytes = 0;
          if (!g_input_stream_read_all(stream, field.text.data() + offset,
                                       count, &bytes, cancel, error) ||
              bytes != count)
            return false;
          offset += count;
          // Leave completion until the UID, section, length and decoded
          // contents have all been checked.
          if (download && download->progress) {
            const int progress = int(quint64(offset) * 99 / length);
            if (progress > lastProgress) {
              lastProgress = progress;
              download->progress(progress);
            }
          }
          if (g_cancellable_is_cancelled(cancel))
            return false;
        }
      } else if (kind == imapxAtom || kind == imapxString ||
                 kind == imapxNumber) {
        field.text = QByteArray(reinterpret_cast<const char *>(data), length);
      } else if (kind != '[' && kind != ']') {
        return false;
      }
    }
    return false;
  }

  bool readFields(GInputStream *stream, GCancellable *cancel, GError **error,
                  QList<FetchField> &fields) {
    guchar *data = nullptr;
    guint length = 0;
    return imapxApi().streamToken(stream, &data, &length, cancel, error) ==
               '(' &&
           readList(stream, cancel, error, fields, 1);
  }
};

// Request only the numbered display parts or an explicitly selected file.
// The general-purpose Camel message downloader also caches attachments.
struct BodyCapture : FetchReader {
  QByteArray uid;
  QByteArray section;
  std::optional<FetchField> response;

  bool receive(GInputStream *stream, GCancellable *cancel, GError **error) {
    QList<FetchField> fields;
    if (!readFields(stream, cancel, error, fields))
      return false;
    QByteArray receivedUid;
    const FetchField *payload = nullptr;
    for (qsizetype i = 0; i < fields.size();) {
      if (fields[i].kind != imapxAtom || i + 1 >= fields.size())
        return false;
      const auto key = fields[i++].text.toUpper();
      if (key == "UID" && receivedUid.isEmpty() &&
          fields[i].kind == imapxNumber) {
        receivedUid = fields[i++].text;
      } else if ((key == "FLAGS" || key == "MODSEQ") && fields[i].kind == '(') {
        ++i;
      } else if (key == "BODYSTRUCTURE" && !payload && section.isEmpty() &&
                 fields[i].kind == '(') {
        payload = &fields[i++];
      } else if (key == "BODY" && !payload && !section.isEmpty()) {
        if (i + 3 >= fields.size() || fields[i++].kind != '[' ||
            fields[i++].text != section || fields[i++].kind != ']')
          return false;
        if (fields[i].kind == imapxAtom && fields[i].text == "<0>")
          ++i;
        if (i >= fields.size() ||
            (fields[i].kind != imapxLiteral && fields[i].kind != imapxString))
          return false;
        payload = &fields[i++];
      } else {
        return false;
      }
    }
    if (!payload)
      return true; // Unsolicited flag updates may accompany either fetch.
    if (response || receivedUid != uid)
      return false;
    response = *payload;
    return true;
  }
};

// SEARCH is a substring match. Accept a single candidate for verification,
// or one explicit empty SEARCH. Missing, repeated or ambiguous results may
// never authorize APPEND.
struct SentSearch {
  bool received = false;
  quint32 uid = 0;

  bool receive(GInputStream *stream, GCancellable *cancel, GError **error) {
    if (received)
      return false;
    received = true;
    guchar *data = nullptr;
    guint length = 0;
    const auto next = [&] {
      return imapxApi().streamToken(stream, &data, &length, cancel, error);
    };
    const int token = next();
    if (token == '\n')
      return true;
    if (token != imapxNumber || !length || length > 10 || *data == '0')
      return false;
    uid = QByteArrayView(reinterpret_cast<const char *>(data), length).toUInt();
    return uid && next() == '\n';
  }
};

// UID numbers are sparse. Ask for matching identifiers before reading a
// page of headers, bounding both the search reply and the subsequent FETCH.
struct PageSearch {
  static constexpr quint64 limit = 65536;
  quint64 first;
  quint64 last;
  bool received = false;
  QSet<quint64> hits{};

  bool receive(GInputStream *stream, GCancellable *cancel, GError **error) {
    if (received)
      return false;
    received = true;
    for (;;) {
      guchar *data = nullptr;
      guint length = 0;
      const auto token = imapxApi().streamToken(stream, &data, &length, cancel, error);
      if (token == '\n')
        return true;
      if (token != imapxNumber || !length || length > 10 || *data == '0' ||
          quint64(hits.size()) >= limit)
        return false;
      const auto uid = QByteArrayView(reinterpret_cast<const char *>(data), length).toUInt();
      if (uid < first || uid > last || hits.contains(uid))
        return false;
      hits.insert(uid);
    }
  }
};

template <typename Capture>
gboolean receiveResponse(CamelIMAPXServer *server, GInputStream *stream,
                         GCancellable *cancel, GError **error) {
  auto *capture = static_cast<Capture *>(
      g_object_get_data(G_OBJECT(server), responseCaptureKey));
  if (capture && capture->receive(stream, cancel, error))
    return TRUE;
  if (error && !*error)
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "Invalid IMAP response");
  return FALSE;
}

bool writeDenied(ImapxApi &api, gint condition) {
  return condition && (condition == api.tokenise("NOPERM", 6) ||
                       condition == api.tokenise("READ-ONLY", 9));
}

template <typename Capture>
bool runCaptured(ImapxApi &api, CamelIMAPXServer *server,
                 CamelIMAPXCommand *command, GCancellable *cancel,
                 Capture &capture, GError **error, bool requireTaggedOk = false,
                 bool *refused = nullptr) {
  if (!command)
    return false;
  if (requireTaggedOk &&
      (!api.tokenise || command->server != server ||
       command->job != (std::is_same_v<Capture, PageSearch> ? imapxJobUidSearch : imapxJobRefreshInfo) || command->status)) {
    api.commandUnref(command);
    return false;
  }
  constexpr bool search = std::is_same_v<Capture, SentSearch> ||
                          std::is_same_v<Capture, PageSearch>;
  static const HsdImapxHandler handler{
      search ? "SEARCH" : "FETCH", receiveResponse<Capture>, nullptr, !search};
  g_object_set_data(G_OBJECT(server), responseCaptureKey, &capture);
  const auto *previous =
      api.registerHandler(server, handler.response, &handler);
  const auto ok = api.serverProcessCommand(server, command, "IMAP read failed",
                                           cancel, error);
  api.registerHandler(server, handler.response, previous);
  g_object_set_data(G_OBJECT(server), responseCaptureKey, nullptr);
  if (refused)
    *refused = command->status && writeDenied(api, command->status->condition);
  const auto accepted = ok && (!requireTaggedOk ||
      (command->status && command->status->result == api.tokenise("OK", 2)));
  api.commandUnref(command);
  return accepted;
}

bool validRefreshRequest(const ImapPageRequest &page) {
  if (page.body || page.sent || page.flags || page.move || page.inventoryOnly ||
      page.discoverIdentities || !page.role.isEmpty() || !page.pageToken.isEmpty() ||
      !page.sentEmailId.isEmpty() || !page.expectedUidValidity ||
      page.expectedUidValidity > std::numeric_limits<quint32>::max() ||
      page.mode != ImapPageMode::Newest || page.firstUid != 1 ||
      page.refreshUids.size() > maximumPageMessages)
    return false;
  QSet<quint64> seen;
  for (auto uid : page.refreshUids) {
    if (!uid || uid > std::numeric_limits<quint32>::max() || seen.contains(uid))
      return false;
    seen.insert(uid);
  }
  return true;
}

template <typename Targets>
bool validWriteRequest(const ImapPageRequest &page, const Targets &targets) {
  if (page.body || page.sent || page.inventoryOnly || page.discoverIdentities ||
      !page.pageToken.isEmpty() || !page.sentEmailId.isEmpty() ||
      !page.role.isEmpty() || !page.expectedUidValidity ||
      page.expectedUidValidity > std::numeric_limits<quint32>::max() ||
      page.mode != ImapPageMode::Newest || page.firstUid != 1 ||
      targets.isEmpty() || targets.size() > (page.move ? HyprShelld::Organization::groupLimit
                                                      : HyprShelld::maximumFlagTargets))
    return false;
  QSet<quint64> ids;
  for (const auto &target : targets) {
    if (!target.uid || target.uid > std::numeric_limits<quint32>::max() ||
        ids.contains(target.uid) || !target.nativeId.isEmpty())
      return false;
    ids.insert(target.uid);
  }
  return true;
}

bool validMoveRequest(const ImapPageRequest &page) {
  const auto &move = *page.move;
  return !page.flags && validWriteRequest(page, move.targets) &&
      validRequestText(move.destination, maximumFolderIdentity) &&
      move.destination != page.folderServerIdentity &&
      move.destinationValidity <= std::numeric_limits<quint32>::max() &&
      HyprShelld::Organization::validAction(move.action) &&
      std::ranges::all_of(move.targets, [](const auto &item) {
        return item.expectedMembership.isEmpty() && item.restoreMembership.isEmpty();
      });
}

bool validSentRequest(const ImapPageRequest &page) {
  const auto &sent = *page.sent;
  if (page.role != u"sent" || page.body || page.inventoryOnly ||
      page.discoverIdentities || !page.pageToken.isEmpty() ||
      !page.sentEmailId.isEmpty())
    return false;
  if (!sent.claimAppend)
    return sent.mime.isEmpty() &&
           HyprShelld::EmailThread::validId(sent.messageId) &&
           HyprShelld::EmailIdentity::validAddress(sent.sender);
  return sent.mime.endsWith("\r\n") && !sent.mime.contains('\0') &&
         HyprShelld::Emaild::validSentHeaders(sent.mime, sent.messageId,
                                              sent.sender);
}

// A regular sync has a single deadline. Only actual progress on the
// APPEND literal earns another idle interval, bounded by size and lease.
class ImapDeadline final {
public:
  using Clock = std::chrono::steady_clock;
  static qint64 budget(int timeoutMs, const std::optional<SentRequest> &sent) {
    if (!sent || !sent->claimAppend)
      return timeoutMs;
    return std::min<qint64>(240000, timeoutMs + sent->mime.size() / (32 * 1024) * 1000);
  }

  ImapDeadline(int timeoutMs, Clock::time_point start, qint64 budgetMs)
      : idle_(timeoutMs), limit_(start + std::chrono::milliseconds(budgetMs)),
        end_(std::min(start + idle_, limit_)) {}

  void progressed(bool last = false) {
    std::lock_guard lock(mutex_);
    const auto now = Clock::now();
    if (now < end_) {
      // The final byte may still be draining. A successful APPEND
      // switches the following verification back to the idle limit.
      end_ = last ? limit_ : std::min(now + idle_, limit_);
      changed_.notify_one();
    }
  }

  bool expired() {
    std::unique_lock lock(mutex_);
    while (!done_ && Clock::now() < end_) {
      const auto until = end_;
      changed_.wait_until(lock, until);
    }
    return !done_;
  }

  void finish() {
    std::lock_guard lock(mutex_);
    done_ = true;
    changed_.notify_one();
  }

private:
  std::chrono::milliseconds idle_;
  Clock::time_point limit_;
  Clock::time_point end_;
  std::mutex mutex_;
  std::condition_variable changed_;
  bool done_ = false;
};

// Keep the connection and certificate checks serialized. A new page must
// queue behind an already waiting job, including one from another account.
class ConnectionTurn final {
public:
  using Clock = ImapDeadline::Clock;
  explicit ConnectionTurn(CamelRuntime &runtime) : runtime_(runtime) {}
  ConnectionTurn(const ConnectionTurn &) = delete;
  ConnectionTurn &operator=(const ConnectionTurn &) = delete;
  ~ConnectionTurn() { unlock(); }

  bool wait(Clock::time_point until, GCancellable *cancel) {
    std::unique_lock lock(runtime_.operationMutex);
    runtime_.operations.append(this);
    while (Clock::now() < until && !(cancel && g_cancellable_is_cancelled(cancel))) {
      if (runtime_.operations.front() == this)
        return true;
      runtime_.operationChanged.wait_until(lock,
          std::min(until, Clock::now() + std::chrono::milliseconds(100)));
    }
    return false;
  }

  void unlock() {
    std::lock_guard lock(runtime_.operationMutex);
    if (runtime_.operations.removeOne(this))
      runtime_.operationChanged.notify_all();
  }

private:
  CamelRuntime &runtime_;
};

// Camel calculates size before submitting the command. Track only the
// actual literal writer, keeping the last byte separate from every earlier
// write so an interrupted prefix cannot have completed the server copy.
struct SentLiteral {
  CamelDataWrapper parent;
  ImapDeadline *deadline;
  bool handedLast;
};

struct SentLiteralClass {
  CamelDataWrapperClass parent;
};

G_DEFINE_TYPE(SentLiteral, sent_literal, CAMEL_TYPE_DATA_WRAPPER)

gssize writeSentLiteral(CamelDataWrapper *wrapper, GOutputStream *stream,
                        GCancellable *cancel, GError **error) {
  auto *literal = reinterpret_cast<SentLiteral *>(wrapper);
  if (!literal->deadline)
    return CAMEL_DATA_WRAPPER_CLASS(sent_literal_parent_class)
        ->write_to_output_stream_sync(wrapper, stream, cancel, error);
  const auto *bytes = camel_data_wrapper_get_byte_array(wrapper);
  for (gsize offset = 0; offset < bytes->len;) {
    if (g_cancellable_set_error_if_cancelled(cancel, error))
      return -1;
    const gsize remaining = bytes->len - offset;
    if (remaining == 1) {
      literal->handedLast = true;
      literal->deadline->progressed(true);
    }
    const auto chunk = remaining == 1 ? 1 : std::min<gsize>(65536, remaining - 1);
    if (!g_output_stream_write_all(stream, bytes->data + offset, chunk,
                                   nullptr, cancel, error))
      return -1;
    if (remaining != 1)
      literal->deadline->progressed();
    offset += chunk;
  }
  return bytes->len;
}

void sent_literal_class_init(SentLiteralClass *klass) {
  klass->parent.write_to_output_stream_sync = writeSentLiteral;
}

void sent_literal_init(SentLiteral *literal) {
  literal->deadline = nullptr;
  literal->handedLast = false;
}

bool appendSent(ImapxApi &api, CamelIMAPXServer *server,
                CamelIMAPXMailbox *mailbox, const SentRequest &sent,
                ImapDeadline &deadline, GCancellable *cancel, GError **error) {
  // Keep the canonical MIME bytes. Reserializing a CamelMimeMessage
  // could rewrite headers or MIME boundaries.
  auto *literal = static_cast<SentLiteral *>(g_object_new(sent_literal_get_type(), nullptr));
  GObjectPointer<CamelDataWrapper> wrapper(&literal->parent);
  if (!camel_data_wrapper_construct_from_data_sync(
          wrapper.get(), sent.mime.constData(), sent.mime.size(), cancel,
          error))
    return false;
  auto *command = api.commandNew(
      server, imapxJobAppendMessage, "APPEND %M %F %D", mailbox,
      static_cast<guint32>(CAMEL_MESSAGE_SEEN),
      static_cast<const CamelNamedFlags *>(nullptr), wrapper.get());
  if (!command)
    return false;
  const bool claimed = !g_cancellable_is_cancelled(cancel) && sent.claimAppend();
  literal->deadline = &deadline;
  const bool ok = claimed && api.serverProcessCommand(
      server, command, "Sent filing failed", cancel, error);
  // The synchronous command has returned. The literal can no longer be written.
  literal->deadline = nullptr;
  // Only the tagged response to this command can prove refusal. BYE,
  // disconnects and timeouts after the last write remain search-only.
  const auto status = command->status ? command->status->result : 0;
  const bool refused = status && api.tokenise &&
      (status == api.tokenise("NO", 2) || status == api.tokenise("BAD", 3));
  const bool incomplete = !literal->handedLast;
  api.commandUnref(command);
  if (claimed && !ok && sent.releaseIncomplete && (refused || incomplete))
    sent.releaseIncomplete();
  if (ok)
    deadline.progressed();
  return ok;
}

struct TextPart {
  QByteArray section;
  QByteArray charset;
  QByteArray encoding;
  quint64 bytes = 0;
};

// BODYSTRUCTURE extensions start after the subtype for multipart containers,
// and after any type-specific fields for leaves (RFC 9051, section 7.5.2).
struct MimeLayout {
  qsizetype children = 0;
  qsizetype parameters = 2;
  qsizetype disposition = 8;

  explicit MimeLayout(const QList<FetchField> &fields) {
    while (children < fields.size() && fields[children].kind == '(')
      ++children;
    if (children) {
      parameters = children + 1;
      disposition = children + 2;
    } else if (!fields.isEmpty() && fields[0].text.toLower() == "text") {
      disposition = 9;
    } else if (fields.size() >= 2 && fields[0].text.toLower() == "message" &&
               (fields[1].text.toLower() == "rfc822" ||
                fields[1].text.toLower() == "global")) {
      disposition = 11;
    }
  }
};

std::optional<TextPart> textPart(const QList<FetchField> &fields,
                                 const QByteArray &format,
                                 const QByteArray &path = {}) {
  if (fields.isEmpty())
    return {};
  const auto [children, parameters, disposition] = MimeLayout(fields);
  if (disposition < fields.size()) {
    const auto &value = fields[disposition];
    if (value.kind == '(') {
      if (value.children.size() != 2 ||
          value.children[0].text.toLower() != "inline" ||
          value.children[1].text.toUpper() != "NIL")
        return {};
    } else if (value.text.toUpper() != "NIL") {
      return {};
    }
  }
  // Reject named files even if the sender omitted the attachment disposition.
  QByteArray charset;
  QByteArray start;
  if (parameters < fields.size()) {
    const auto &params = fields[parameters];
    if (params.children.size() % 2 ||
        (params.kind != '(' && params.text.toUpper() != "NIL"))
      return {};
    for (qsizetype i = 0; i < params.children.size(); i += 2) {
      const auto name = params.children[i].text.toLower();
      if (name.startsWith("name") || name.startsWith("filename"))
        return {};
      if (name == "charset")
        charset = params.children[i + 1].text;
      if (name == "start")
        start = params.children[i + 1].text;
    }
  }
  if (children) {
    if (children >= fields.size())
      return {};
    const auto subtype = fields[children].text.toLower();
    const auto prefix = path.isEmpty() ? path : path + '.';
    // Mixed and signed display only their first branch. Related may name
    // a different root by Content-ID. Never treat resources as alternatives.
    if (subtype != "alternative" && subtype != "mixed" &&
        subtype != "related" && subtype != "signed")
      return {};
    for (qsizetype i = 0; i < children; ++i) {
      const auto &child = fields[i].children;
      if (subtype == "related" && !start.isEmpty()) {
        if (child.size() <= 3 || child[0].kind == '(' || child[3].text != start)
          continue;
      } else if (i && subtype != "alternative") {
        break;
      }
      if (auto part = textPart(child, format, prefix + QByteArray::number(i + 1)))
        return part;
    }
    return {};
  }
  if (fields.size() < 8 || fields[0].text.toLower() != "text" ||
      fields[1].text.toLower() != format || fields[6].kind != imapxNumber ||
      fields[7].kind != imapxNumber)
    return {};
  TextPart part;
  part.charset = charset;
  part.section = path.isEmpty() ? QByteArray("1") : path;
  part.encoding = fields[5].text.toLower();
  bool ok = false;
  part.bytes = fields[6].text.toULongLong(&ok);
  if (!ok)
    return {};
  return part;
}

// Rebuild only name parameters for Camel's MIME decoder, including RFC 2231
// continuations. A present but unusable name still identifies a file.
std::optional<QString> fileName(const FetchField &parameters) {
  static const QRegularExpression nameKey(
      QStringLiteral(R"(\A(?:file)?name(?:\*(?:[0-9]{1,2}\*?)?)?\z)"));
  QByteArray header;
  const auto &pairs = parameters.children;
  for (qsizetype i = 0; i + 1 < pairs.size(); i += 2) {
    const auto key = pairs[i].text.toLower();
    if (key != "filename" && key != "name" && !key.startsWith("filename*") &&
        !key.startsWith("name*"))
      continue;
    auto value = pairs[i + 1].text;
    if (header.size() + value.size() > 4096 || key.size() > 12 ||
        !nameKey.match(QString::fromLatin1(key)).hasMatch() ||
        value.contains('\0') || value.contains('\r') || value.contains('\n'))
      return QString{};
    header += "; " + key + "=\"" +
              value.replace("\\", "\\\\").replace("\"", "\\\"") + '"';
  }
  if (header.isEmpty())
    return std::nullopt;
  auto *decoded = camel_header_param_list_decode(header.constData());
  const auto *name = camel_header_param(decoded, "filename");
  if (!name)
    name = camel_header_param(decoded, "name");
  const auto result = checkedUtf8(name, 255).value_or(QString{});
  camel_header_param_list_free(decoded);
  return result;
}

struct FilePart {
  ReceivedPart metadata;
  QByteArray section;
  QByteArray encoding;
};

void collectFiles(const QList<FetchField> &fields, QList<FilePart> &files,
                  const QString &messageKey, const QByteArray &path = {},
                  bool resource = false) {
  if (fields.isEmpty() || files.size() > maxFiles)
    return;
  const auto [children, parameters, disposition] = MimeLayout(fields);
  QByteArray kind;
  std::optional<QString> name;
  if (disposition < fields.size()) {
    const auto &parts = fields[disposition].children;
    if (parts.size() == 2) {
      kind = parts[0].text.toLower();
      name = fileName(parts[1]);
    }
  }
  if (!name && parameters < fields.size())
    name = fileName(fields[parameters]);
  if (children) {
    if (children >= fields.size() || name || kind == "attachment")
      return;
    const auto subtype = fields[children].text.toLower();
    const auto prefix = path.isEmpty() ? path : path + '.';
    for (qsizetype i = 0; i < children && files.size() <= maxFiles; ++i)
      collectFiles(fields[i].children, files, messageKey,
                   prefix + QByteArray::number(i + 1),
                   resource || subtype == "related" || subtype == "signed" ||
                       subtype == "encrypted");
    return;
  }
  if (fields.size() < 7 || fields[6].kind != imapxNumber)
    return;
  const auto type = fields[0].text.toLower();
  const auto mime = QString::fromLatin1(type + '/' + fields[1].text.toLower());
  if (!name && HyprShelld::EmailAttachment::contactPart(mime) &&
      (kind.isEmpty() || kind == "inline" || kind == "attachment"))
    name = QStringLiteral("contact.vcf");
  // An invitation can be an unnamed alternative to the message body.
  // Give it a file entry without fetching it as display text.
  if (!name && type == "text" && fields[1].text.toLower() == "calendar" &&
      (kind.isEmpty() || kind == "inline" || kind == "attachment"))
    name = QStringLiteral("invitation.ics");
  if (!name && kind != "attachment" &&
      (resource || kind == "inline" || type == "text" ||
       fields[3].text.toUpper() != "NIL"))
    return;
  bool ok = false;
  const auto bytes = fields[6].text.toLongLong(&ok);
  if (!ok || bytes < 0)
    return;
  const auto section = path.isEmpty() ? QByteArray("1") : path;
  const auto encoding = fields[5].text.toLower();
  const bool encoded = encoding == "base64" || encoding == "quoted-printable";
  // Encoded octets include line folding. Enforce the exact cap again after
  // decoding.
  const bool allowed = (encoding == "base64" && bytes <= 14 * 1024 * 1024) ||
                       encoding == "quoted-printable" || encoding == "7bit" ||
                       encoding == "8bit" || encoding == "binary";
  files.append(
      {receivedPart(messageKey + QString::fromLatin1(section + ':' + encoding),
                    name.value_or(QString{}), mime, bytes, encoded, allowed),
       section, encoding});
}

qsizetype partLimit(BodyState format) {
  return format == BodyState::Html ? maximumHtmlBodyBytes : maximumPlainBodyBytes;
}

bool decodeTransfer(const QByteArray &encoding, QByteArray &bytes,
                    bool strict) {
  if (encoding == "base64") {
    bytes.removeIf(
        [](char c) { return c == '\r' || c == '\n' || c == ' ' || c == '\t'; });
    if (strict && bytes.size() % 4)
      return false;
    auto decoded = QByteArray::fromBase64Encoding(
        bytes, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded)
      return false;
    bytes = std::move(decoded.decoded);
  } else if (encoding == "quoted-printable") {
    // Camel preserves malformed escapes as literal text. A saved file must
    // instead fail the transfer if it cannot be decoded faithfully.
    if (strict) {
      for (auto i = bytes.indexOf('='); i >= 0; i = bytes.indexOf('=', i + 1)) {
        if (i + 1 < bytes.size() && bytes.at(i + 1) == '\n')
          continue;
        if (i + 2 >= bytes.size())
          return false;
        const char a = bytes.at(i + 1), b = bytes.at(i + 2);
        if (!(a == '\r' && b == '\n') &&
            !(g_ascii_isxdigit(a) && g_ascii_isxdigit(b)))
          return false;
      }
    }
    int state = 0, saved = 0;
    auto *data = reinterpret_cast<guchar *>(bytes.data());
    const auto size =
        camel_quoted_decode_step(data, bytes.size(), data, &state, &saved);
    if (state)
      return false;
    bytes.resize(size);
  } else if (encoding != "7bit" && encoding != "8bit" && encoding != "binary") {
    return false;
  }
  return true;
}

BodyState decodeTextPart(const TextPart &part, QByteArray bytes,
                         BodyState format, QString &text) {
  if (!decodeTransfer(part.encoding, bytes, false))
    return BodyState::Unavailable;
  const auto charset =
      part.charset.isEmpty() ? QByteArray("UTF-8") : part.charset;
  if (charset.size() > 64 || !std::ranges::all_of(charset, [](char c) {
        return g_ascii_isalnum(c) || c == '-' || c == '_' || c == '.';
      }))
    return BodyState::Unavailable;
  gsize length = 0;
  std::unique_ptr<char, decltype(&g_free)> utf8(
      g_convert(bytes.constData(), bytes.size(), "UTF-8", charset.constData(),
                nullptr, &length, nullptr),
      g_free);
  if (!utf8 || std::memchr(utf8.get(), '\0', length))
    return BodyState::Unavailable;
  if (length > gsize(partLimit(format)))
    return BodyState::TooLarge;
  text = QString::fromUtf8(utf8.get(), length);
  text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"))
      .replace(u'\r', u'\n');
  return format;
}

ImapSyncStatus readBody(ImapxApi &api, CamelIMAPXServer *server,
                        const ImapPageRequest &request, GCancellable *cancel,
                        BodyResult &body) {
  const auto &reader = *request.body;
  const auto uid = reader.uid;
  BodyCapture capture;
  capture.uid = QByteArray::number(uid);
  const auto fetch = [&](CamelIMAPXCommand *command) {
    capture.response.reset();
    GError *error = nullptr;
    const auto ok = runCaptured(api, server, command, cancel, capture, &error);
    g_clear_error(&error);
    if (!ok)
      return ImapSyncStatus::ProtocolError;
    // UID FETCH succeeds with no matching rows when a message was removed.
    return capture.response ? ImapSyncStatus::Ready
                            : ImapSyncStatus::FolderUnavailable;
  };

  auto status =
      fetch(api.commandNew(server, imapxJobGetMessage,
                           "UID FETCH %llu (UID BODYSTRUCTURE)", guint64(uid)));
  if (status != ImapSyncStatus::Ready)
    return status;
  const auto peek = [&](const QByteArray &section, guint length) {
    capture.section = section;
    capture.expectedBytes = length;
    capture.remainingBytes += length;
    const auto fetched = fetch(api.commandNew(
        server, imapxJobGetMessage, "UID FETCH %llu (UID BODY.PEEK[%t]<0.%u>)",
        guint64(uid), capture.section.data(), length));
    if (fetched != ImapSyncStatus::Ready)
      return fetched;
    if (capture.response->text.size() != length)
      return ImapSyncStatus::MalformedResponse;
    return ImapSyncStatus::Ready;
  };

  // Re-discover the section each time. The caller supplies only an opaque
  // identity, never a MIME path or other material for the IMAP command.
  QList<FilePart> files;
  const auto messageKey = request.folderServerIdentity + u':' +
                          QString::number(request.expectedUidValidity) + u':' +
                          QString::number(uid) + u':';
  collectFiles(capture.response->children, files, messageKey);
  if (files.size() > maxFiles) {
    files.removeLast();
    body.moreAttachments = reader.attachmentId.isEmpty();
  }
  if (!reader.attachmentId.isEmpty()) {
    const auto selected =
        std::ranges::find_if(files, [&](const FilePart &part) {
          return part.metadata.id == reader.attachmentId;
        });
    if (selected == files.end())
      return ImapSyncStatus::FolderUnavailable;
    const auto &metadata = selected->metadata;
    if (!metadata.downloadable ||
        (!metadata.encodedSize && metadata.size > maxFileBytes))
      return ImapSyncStatus::BoundsExceeded;
    QByteArray data;
    if (metadata.size) {
      capture.download = &reader;
      status = peek(selected->section, guint(metadata.size));
      if (status != ImapSyncStatus::Ready)
        return status;
      data = std::move(capture.response->text);
      if (!decodeTransfer(selected->encoding, data, true))
        return ImapSyncStatus::MalformedResponse;
      if (data.size() > maxFileBytes)
        return ImapSyncStatus::BoundsExceeded;
    }
    if (g_cancellable_is_cancelled(cancel))
      return ImapSyncStatus::Cancelled;
    body.attachments.append(metadata);
    body.file = std::move(data);
    return ImapSyncStatus::Ready;
  }
  for (const auto &file : std::as_const(files))
    body.attachments.append(file.metadata);

  // Resolve both sections before fetching either. A new FETCH replaces
  // the captured structure. A malformed protocol reply invalidates the
  // whole read, while an unusable MIME encoding affects just that format.
  const auto plain = textPart(capture.response->children, "plain");
  const auto html = textPart(capture.response->children, "html");
  body.state = BodyState::NoPlainText;
  const auto readPart = [&](const std::optional<TextPart> &part,
                            BodyState format, QString &text) {
    if (!part)
      return ImapSyncStatus::Ready;
    if (!part->bytes) {
      if (body.state == BodyState::NoPlainText)
        body.state = BodyState::PlainText;
      return ImapSyncStatus::Ready;
    }
    auto state = BodyState::TooLarge;
    if (part->bytes <= quint64(4 * partLimit(format))) {
      const auto fetched = peek(part->section, guint(part->bytes));
      if (fetched != ImapSyncStatus::Ready)
        return fetched;
      state = decodeTextPart(*part, std::move(capture.response->text), format,
                             text);
    }
    // Never replace a usable alternative with an HTML decoding error.
    if (state == BodyState::Html || body.state != BodyState::PlainText)
      body.state = state;
    return ImapSyncStatus::Ready;
  };
  status = readPart(plain, BodyState::PlainText, body.plainText);
  if (status != ImapSyncStatus::Ready)
    return status;
  status = readPart(html, BodyState::Html, body.htmlText);
  if (status != ImapSyncStatus::Ready)
    return status;
  if (body.state == BodyState::Unavailable && !body.attachments.isEmpty())
    body.state = BodyState::NoPlainText;
  if (body.state == BodyState::Unavailable)
    return ImapSyncStatus::MalformedResponse;
  return ImapSyncStatus::Ready;
}

// A tagged OK for UID STORE may refer to no messages. Only the flags read
// back for a requested UID can confirm that user's change.
struct FlagCapture {
  QSet<quint64> targets;
  bool exact = false;
  QHash<quint64, quint32> received;

  bool receive(GInputStream *stream, GCancellable *cancel, GError **error) {
    ImapEnvelopeMetadata message;
    FetchReader reader;
    reader.metadata = &message;
    reader.strict = false;
    QList<FetchField> fields;
    if (!reader.readFields(stream, cancel, error, fields))
      return false;
    bool flags = false;
    for (qsizetype i = 0; i < fields.size();) {
      if (fields[i].kind != imapxAtom || i + 1 >= fields.size())
        return false;
      const auto key = fields[i++].text.toUpper();
      const auto &value = fields[i++];
      if (key == "UID" && value.kind == imapxNumber && !message.uid) {
        message.uid = value.text.toUInt();
        if (!message.uid)
          return false;
      } else if (key == "FLAGS" && value.kind == '(' && !flags) {
        flags = true;
      } else if (key != "MODSEQ" || value.kind != '(') {
        return false;
      }
    }
    if (!flags)
      return false;
    if (!targets.contains(message.uid))
      // An unrelated flag update can never confirm a write. For a cache
      // refresh an ambiguous answer must not authorize removing other rows.
      return !exact;
    if (received.contains(message.uid))
      return false;
    received.insert(message.uid, message.systemFlags);
    return true;
  }
};

// MOVE may report COPYUID before EXPUNGE in an untagged OK, or in the
// final tagged OK. Accept one mapping only, bounded by the request.
struct CopyUid {
  quint64 validity = 0;
  QVector<quint32> source;
  QVector<quint32> destination;

  static bool parseSet(QByteArrayView text, QVector<quint32> &ids) {
    const auto number = [](QByteArrayView value) {
      if (value.isEmpty() || value.size() > 10 || value.startsWith('0') ||
          !std::ranges::all_of(value, [](char c) { return c >= '0' && c <= '9'; }))
        return 0u;
      return value.toUInt();
    };
    for (const auto &item : text.toByteArray().split(',')) {
      const auto range = item.split(':');
      const quint64 first = number(range.first());
      const quint64 last = number(range.last());
      if (range.size() > 2 || !first || first > last ||
          last - first >= quint64(HyprShelld::Organization::groupLimit - ids.size()))
        return false;
      for (auto id = first; id <= last; ++id)
        ids.append(quint32(id));
    }
    return !ids.isEmpty();
  }

  bool receive(GInputStream *stream, GCancellable *cancel, GError **error) {
    guchar *data = nullptr;
    guint length = 0;
    const auto next = [&] {
      return imapxApi().streamToken(stream, &data, &length, cancel, error);
    };
    const auto text = [&] {
      return QByteArrayView(reinterpret_cast<const char *>(data), length);
    };
    const auto readSet = [&](auto &ids) {
      const auto kind = next();
      return (kind == imapxNumber || kind == imapxAtom) &&
             length <= HyprShelld::Organization::groupLimit * 22 && parseSet(text(), ids);
    };
    const auto first = next();
    if (first != '[')
      return first == imapxAtom || first == imapxNumber;
    if (next() != imapxAtom || text().compare("COPYUID", Qt::CaseInsensitive) ||
        validity || next() != imapxNumber || !length || length > 10 || *data == '0')
      return false;
    validity = text().toUInt();
    return validity && readSet(source) && readSet(destination) && next() == ']';
  }

  bool tagged(const HsdImapxStatus &status) {
    if (status.condition != imapxApi().tokenise("COPYUID", 7))
      return true;
    const auto &copy = status.copy;
    if (validity || !copy.uidValidity || !copy.source || !copy.destination ||
        copy.source->len != copy.destination->len ||
        copy.source->len > HyprShelld::Organization::groupLimit)
      return false;
    validity = copy.uidValidity;
    for (guint i = 0; i < copy.source->len; ++i) {
      source.append(g_array_index(copy.source, guint32, i));
      destination.append(g_array_index(copy.destination, guint32, i));
    }
    return true;
  }
};

ImapSyncResult moveMessages(ImapxApi &api, CamelIMAPXServer *server,
                            CamelIMAPXMailbox *mailbox, CamelIMAPXMailbox *destination,
                            const ImapPageRequest &page, ImapTransportSecurity security,
                            GCancellable *cancel) {
  using namespace HyprShelld::Emaild;
  const auto validity = api.mailboxGetUidValidity(destination);
  const auto uidNext = api.mailboxGetUidNext(destination);
  if (!validity || !uidNext ||
      api.mailboxHasAttribute(destination, "\\XNotes") ||
      checkedUtf8(api.mailboxGetName(destination), maximumFolderIdentity,
                  false) != page.move->destination ||
      (page.move->destinationValidity && validity != page.move->destinationValidity))
    return result(ImapSyncStatus::FolderUnavailable);

  QSet<quint64> requested;
  QByteArray ids;
  for (const auto &target : page.move->targets) {
    if (target.uid >= api.mailboxGetUidNext(mailbox))
      return result(ImapSyncStatus::FolderUnavailable);
    requested.insert(target.uid);
    if (!ids.isEmpty())
      ids.append(',');
    ids += QByteArray::number(target.uid);
  }

  // The server owns the ACL decision. Never emulate MOVE with COPY,
  // deleted flags and EXPUNGE, or retry after a dropped acknowledgement.
  auto *command = api.commandNew(server, imapxJobMoveMessage,
                                 "UID MOVE %t %M", ids.constData(), destination);
  if (!command)
    return result(ImapSyncStatus::ProtocolError);
  CopyUid mapping;
  static const HsdImapxHandler handler{"OK", receiveResponse<CopyUid>, nullptr, TRUE};
  g_object_set_data(G_OBJECT(server), responseCaptureKey, &mapping);
  const auto *previous = api.registerHandler(server, "OK", &handler);
  GError *error = nullptr;
  const bool ok = api.serverProcessCommand(server, command, "Move failed", cancel, &error);
  api.registerHandler(server, "OK", previous);
  g_object_set_data(G_OBJECT(server), responseCaptureKey, nullptr);
  const auto *status = command->status;
  const bool denied = status && writeDenied(api, status->condition);
  const bool accepted = ok && status && status->result == api.tokenise("OK", 2) &&
                        mapping.tagged(*status);
  api.commandUnref(command);
  auto failure = result(ok ? ImapSyncStatus::MalformedResponse
                           : mapError(error, security, false, false, false));
  g_clear_error(&error);
  failure.move.permissionDenied = denied;
  failure.move.uncertain = !denied || mapping.validity != 0;
  if (!accepted || denied || mapping.validity != validity ||
      mapping.source.isEmpty() || mapping.source.size() != mapping.destination.size() ||
      api.mailboxGetUidValidity(mailbox) != page.expectedUidValidity)
    return failure;

  auto output = result(mapping.source.size() == requested.size()
                           ? ImapSyncStatus::Ready : ImapSyncStatus::FolderUnavailable);
  QSet<quint32> assigned;
  for (qsizetype i = 0; i < mapping.source.size(); ++i) {
    const auto oldUid = mapping.source.at(i);
    const auto newUid = mapping.destination.at(i);
    if (!requested.remove(oldUid) || newUid < uidNext || assigned.contains(newUid))
      return failure;
    assigned.insert(newUid);
    output.move.confirmed.append(MoveReceipt{.uid = oldUid, .newUid = newUid});
  }
  output.move.destinationValidity = validity;
  return output;
}

ImapSyncResult updateMessages(ImapxApi &api, CamelIMAPXServer *server,
                              CamelIMAPXMailbox *mailbox, CamelIMAPXMailbox *destination,
                              guint32 capabilities, const ImapPageRequest &page,
                              ImapTransportSecurity security, GCancellable *cancel) {
  using namespace HyprShelld::Emaild;
  if (!api.registerHandler || !api.streamToken ||
      !api.tokenise || !api.mailboxGetPermanentFlags)
    return result(ImapSyncStatus::DependencyUnavailable);
  if (page.move && (!(capabilities & imapxCapabilityMove) ||
                    !(capabilities & imapxCapabilityUidPlus) ||
                    !api.tokenise("COPYUID", 7))) {
    auto output = result(ImapSyncStatus::DependencyUnavailable);
    output.move.unsupported = true;
    return output;
  }
  const auto current = [&] {
    return api.mailboxGetUidValidity(mailbox) == page.expectedUidValidity &&
           !api.mailboxHasAttribute(mailbox, "\\XNotes") &&
           checkedUtf8(api.mailboxGetName(mailbox), maximumFolderIdentity,
                       false) == page.folderServerIdentity;
  };
  if (!current())
    return result(ImapSyncStatus::FolderUnavailable);

  const auto denied = [&] {
    auto output = result(ImapSyncStatus::ProtocolError);
    output.flags.permissionDenied = page.flags.has_value();
    output.move.permissionDenied = page.move.has_value();
    return output;
  };
  const auto failed = [&](GError *error) {
    const auto status = mapError(error, security, false, false, false);
    g_clear_error(&error);
    return result(status);
  };
  GError *error = nullptr;
  if (!api.serverEnsureSelected(server, mailbox, cancel, &error))
    return failed(error);
  if (!current())
    return result(ImapSyncStatus::FolderUnavailable);

  // Camel may have selected the inbox during authentication. Re-select
  // that same mailbox explicitly to inspect the tagged access mode.
  auto *command = api.commandNew(server, imapxJobSelect, "SELECT %M", mailbox);
  if (!command)
    return result(ImapSyncStatus::ProtocolError);
  // Reject an incompatible command layout before inspecting the provider's
  // tagged response or attempting a write.
  if (command->server != server || command->job != imapxJobSelect || command->status) {
    api.commandUnref(command);
    return result(ImapSyncStatus::DependencyUnavailable);
  }
  const bool selected = api.serverProcessCommand(
      server, command, "Mailbox selection failed", cancel, &error);
  const auto condition = command->status ? command->status->condition : 0;
  api.commandUnref(command);
  if (writeDenied(api, condition)) {
    g_clear_error(&error);
    return denied();
  }
  if (!selected)
    return failed(error);
  if (!current())
    return result(ImapSyncStatus::FolderUnavailable);
  const auto writable = api.tokenise("READ-WRITE", 10);
  if (!writable || condition != writable)
    return denied();
  if (page.move)
    return moveMessages(api, server, mailbox, destination, page, security, cancel);

  const auto &request = *page.flags;
  const auto flag = request.seen ? CAMEL_MESSAGE_SEEN : CAMEL_MESSAGE_FLAGGED;
  if (!(api.mailboxGetPermanentFlags(mailbox) & flag))
    return denied();

  FlagCapture verification;
  QByteArray ids;
  for (const auto &target : request.targets) {
    if (target.uid >= api.mailboxGetUidNext(mailbox))
      return result(ImapSyncStatus::FolderUnavailable);
    verification.targets.insert(target.uid);
    if (!ids.isEmpty())
      ids.append(',');
    ids += QByteArray::number(target.uid);
  }
  // Only decimal UIDs and the two fixed system flags enter these tokens.
  auto *store = api.commandNew(
      server, imapxJobSyncChanges, "UID STORE %t %tFLAGS.SILENT (%t)",
      ids.constData(), request.value ? "+" : "-",
      request.seen ? "\\Seen" : "\\Flagged");
  if (!store)
    return result(ImapSyncStatus::ProtocolError);
  // Unsolicited reports are legal even with .SILENT. Consume them with
  // the same reader, but only the separate FETCH below confirms the write.
  FlagCapture unsolicited;
  bool refused = false;
  const bool stored = runCaptured(api, server, store, cancel, unsolicited, &error,
                                  false, &refused);
  if (refused) {
    g_clear_error(&error);
    return denied();
  }
  if (!stored)
    return failed(error);
  if (!current())
    return result(ImapSyncStatus::FolderUnavailable);

  auto *fetch = api.commandNew(server, imapxJobRefreshInfo,
                               "UID FETCH %t (UID FLAGS)", ids.constData());
  if (!runCaptured(api, server, fetch, cancel, verification, &error))
    return failed(error);
  if (!current())
    return result(ImapSyncStatus::FolderUnavailable);

  QSet<quint64> confirmed;
  const auto bit = request.seen ? ImapMessageSeen : ImapMessageFlagged;
  for (const auto &[uid, flags] : verification.received.asKeyValueRange()) {
    if (bool(flags & bit) == request.value)
      confirmed.insert(uid);
  }
  auto output = result(confirmed.size() == request.targets.size()
                           ? ImapSyncStatus::Ready
                           : ImapSyncStatus::FolderUnavailable);
  output.flags.confirmed = std::move(confirmed);
  return output;
}

bool readHeaders(const QByteArray &bytes, ImapEnvelopeMetadata &message,
                 const SentRequest *sent) {
  using namespace HyprShelld::Emaild;
  if (bytes == "\r\n")
    return !sent; // No requested fields were present.
  if (bytes.contains('\0'))
    return false;
  GObjectPointer<CamelMimeParser> parser(camel_mime_parser_new());
  GBytes *source = g_bytes_new_static(bytes.constData(), bytes.size());
  camel_mime_parser_init_with_bytes(parser.get(), source);
  g_bytes_unref(source);
  if (camel_mime_parser_step(parser.get(), nullptr, nullptr) !=
      CAMEL_MIME_PARSER_STATE_HEADER)
    return false;
  std::unique_ptr<CamelNameValueArray, decltype(&camel_name_value_array_free)>
      headers(camel_mime_parser_dup_headers(parser.get()),
              camel_name_value_array_free);
  if (!headers || camel_name_value_array_get_length(headers.get()) > 256)
    return false;
  HeaderParsing::MimeHeaders parsed{message, {}};
  bool from = false;
  bool id = false;
  for (guint i = 0; i < camel_name_value_array_get_length(headers.get()); ++i) {
    const char *name = nullptr;
    const char *raw = nullptr;
    if (!camel_name_value_array_get(headers.get(), i, &name, &raw) ||
        !parsed.add(QString::fromLatin1(name).toLower(),
                    QString::fromUtf8(raw)))
      return false;
    if (sent && g_ascii_strcasecmp(name, "From") == 0 &&
        std::exchange(from, true))
      return false;
    if (sent && g_ascii_strcasecmp(name, "Message-ID") == 0 &&
        std::exchange(id, true))
      return false;
  }
  parsed.finish();
  if (sent) {
    const auto sender = HyprShelld::EmailRecipients::mailbox(message.sender);
    if (message.rfcMessageId != sent->messageId ||
        sender.address.compare(sent->sender, Qt::CaseInsensitive) != 0)
      return false;
  }
  return HeaderParsing::withinBounds(message);
}

// The stock refresh command requests ENVELOPE and the complete header, both
// of which disclose Bcc. Bind the selected fields to their UID instead.
struct HeaderCapture {
  quint64 first;
  quint64 last;
  QVector<ImapEnvelopeMetadata> messages;
  QSet<quint64> seen;
  const SentRequest *sent;
  const QList<quint64> *expected = nullptr;

  bool receive(GInputStream *stream, GCancellable *cancel, GError **error) {
    ImapEnvelopeMetadata message;
    FetchReader reader;
    reader.metadata = &message;
    reader.strict = sent != nullptr;
    QList<FetchField> fields;
    if (!reader.readFields(stream, cancel, error, fields))
      return false;
    const QByteArray *headers = nullptr;
    bool flags = false;
    bool date = false;
    bool size = false;
    for (qsizetype i = 0; i < fields.size();) {
      if (fields[i].kind != imapxAtom || i + 1 >= fields.size())
        return false;
      const auto key = fields[i++].text.toUpper();
      const auto &value = fields[i++];
      if (key == "UID" && value.kind == imapxNumber && !message.uid) {
        message.uid = value.text.toULongLong();
        if (!message.uid)
          return false;
      } else if (key == "FLAGS" && value.kind == '(' && !flags) {
        flags = true;
      } else if (key == "MODSEQ" && value.kind == '(') {
        continue;
      } else if (key == "RFC822.SIZE" && value.kind == imapxNumber && !size) {
        message.rfcSize = value.text.toULongLong(&size);
        if (!size || message.rfcSize > (quint64{1} << 40U))
          return false;
      } else if (key == "INTERNALDATE" && value.kind == imapxString && !date) {
        const auto stamp =
            QDateTime::fromString(QString::fromLatin1(value.text).trimmed(),
                                  QStringLiteral("d-MMM-yyyy HH:mm:ss tt"));
        if (stamp.isValid())
          message.internalDateUtcMs =
              std::max<qint64>(0, stamp.toMSecsSinceEpoch());
        date = true;
      } else if (key == "BODY" && value.kind == '[' && !headers) {
        if (i + 3 >= fields.size() ||
            fields[i++].text.toUpper() != "HEADER.FIELDS" ||
            fields[i++].kind != '(' || fields[i++].kind != ']' ||
            (fields[i].kind != imapxLiteral && fields[i].kind != imapxString))
          return false;
        headers = &fields[i++].text;
      } else {
        return false;
      }
    }
    if (!headers)
      return flags && !size && !date; // Unsolicited flags update.
    if (!flags || !date || !size || message.uid < first || message.uid > last ||
        (expected && !expected->contains(message.uid)) ||
        seen.contains(message.uid) || (sent && !readHeaders(*headers, message, sent)))
      return false;
    seen.insert(message.uid);
    messages.append(std::move(message));
    return true;
  }
};

bool requestedFolderMatches(const QString &requested, const QString &identity,
                            const QString &folderPath) {
  if (requested == identity || requested == folderPath)
    return true;
  return requested.compare(QStringLiteral("INBOX"), Qt::CaseInsensitive) == 0 &&
         identity.compare(QStringLiteral("INBOX"), Qt::CaseInsensitive) == 0;
}

ImapSyncResult runSync(const MailEndpoint &endpoint, QByteArrayView password,
                       const ImapPageRequest &request,
                       const CamelImapAdapter::Options &options,
                       ConnectionTurn &operationLock, ImapDeadline &deadline, GCancellable *cancellable) {
  auto &runtime = camelRuntime();
  if (!runtime.ready)
    return result(ImapSyncStatus::DependencyUnavailable);

  if (cancellable && g_cancellable_is_cancelled(cancellable))
    return result(ImapSyncStatus::Cancelled);

  // Camel caches temporary trust by hostname. This private, serialized
  // process must validate each connection against its own account's pin.
  GObjectPointer<CamelCertDB> certificates(camel_certdb_get_default());
  if (!certificates)
    return result(ImapSyncStatus::DependencyUnavailable);
  camel_certdb_clear(certificates.get());

  QTemporaryDir operation(runtime.state.path() +
                          QStringLiteral("/sync-XXXXXX"));
  if (!operation.isValid() ||
      !QFile::setPermissions(operation.path(),
                             QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                 QFileDevice::ExeOwner))
    return result(ImapSyncStatus::DependencyUnavailable);
  const auto dataPath = operation.path() + QStringLiteral("/data");
  const auto cachePath = operation.path() + QStringLiteral("/cache");
  if (!QDir().mkpath(dataPath) || !QDir().mkpath(cachePath) ||
      !QFile::setPermissions(dataPath,
                             QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                 QFileDevice::ExeOwner) ||
      !QFile::setPermissions(cachePath,
                             QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                 QFileDevice::ExeOwner))
    return result(ImapSyncStatus::DependencyUnavailable);

  const auto dataBytes = QFile::encodeName(dataPath);
  const auto cacheBytes = QFile::encodeName(cachePath);
  GObjectPointer<HsdEmaildImapSession> session(
      reinterpret_cast<HsdEmaildImapSession *>(g_object_new(
          hsd_emaild_imap_session_get_type(), "user-data-dir",
          dataBytes.constData(), "user-cache-dir", cacheBytes.constData(),
          "online", TRUE, nullptr)));
  if (!session)
    return result(ImapSyncStatus::DependencyUnavailable);
  if (!endpoint.certificateSha256.isEmpty()) {
    session->requirePinnedLoopback = TRUE;
    std::memcpy(session->certificateSha256,
                endpoint.certificateSha256.constData(), 32);
  }

  GError *rawError = nullptr;
  GObjectPointer<CamelService> service(camel_session_add_service(
      CAMEL_SESSION(session.get()), "emaild-imap-sync", "imapx",
      CAMEL_PROVIDER_STORE, &rawError));
  std::unique_ptr<GError, decltype(&g_error_free)> error(rawError,
                                                         &g_error_free);
  if (!service)
    return result(ImapSyncStatus::DependencyUnavailable);
  ConnectionGuard connectionGuard(service.get());
  auto &api = imapxApi();
  if (!api.ready)
    return result(ImapSyncStatus::DependencyUnavailable);

  GObjectPointer<CamelSettings> settings(
      camel_service_ref_settings(service.get()));
  if (!settings || !CAMEL_IS_NETWORK_SETTINGS(settings.get()))
    return result(ImapSyncStatus::DependencyUnavailable);
  auto *network = CAMEL_NETWORK_SETTINGS(settings.get());
  const auto host = endpoint.host.toUtf8();
  const auto login = endpoint.loginName.toUtf8();
  camel_network_settings_set_host(network, host.constData());
  camel_network_settings_set_port(network, endpoint.port);
  camel_network_settings_set_user(network, login.constData());
  camel_network_settings_set_security_method(
      network,
      endpoint.security == ImapTransportSecurity::ImplicitTls
          ? CAMEL_NETWORK_SECURITY_METHOD_SSL_ON_ALTERNATE_PORT
          : CAMEL_NETWORK_SECURITY_METHOD_STARTTLS_ON_STANDARD_PORT);
  // Keep the selected mailbox and the bounded fetch on the same server
  // connection. A manual refresh must never leave an IDLE listener behind.
  g_object_set(G_OBJECT(settings.get()), "concurrent-connections", 1U,
               "single-client-mode", TRUE, "use-subscriptions", FALSE,
               "use-idle", FALSE, nullptr);

  auto *connectionManager = api.storeGetConnectionManager(service.get());
  if (!connectionManager)
    return result(ImapSyncStatus::DependencyUnavailable);
  ServerCapture capture;
  const auto signal = g_signal_connect(connectionManager, "connection-created",
                                       G_CALLBACK(connectionCreated), &capture);
  SignalGuard signalGuard(connectionManager, signal);

  rawError = nullptr;
  GList *authenticationTypes = camel_service_query_auth_types_sync(
      service.get(), cancellable, &rawError);
  error.reset(rawError);
  if (error) {
    if (session->requirePinnedLoopback && session->certificatePrompted &&
        !session->certificateMatch)
      return result(ImapSyncStatus::CertificateChanged);
    return result(mapError(error.get(), endpoint.security, false, false, true));
  }
  const auto mechanism = chooseMechanism(authenticationTypes);
  g_list_free(authenticationTypes);
  if (mechanism.isEmpty())
    return result(ImapSyncStatus::AuthenticationUnavailable);

  camel_network_settings_set_auth_mechanism(network,
                                            camelMechanism(mechanism));
  // The probe and login are distinct connections. Neither the probe nor
  // another account may vouch for the peer on the login connection.
  if (session->requirePinnedLoopback) {
    if (!session->certificatePrompted || !session->certificateMatch)
      return result(ImapSyncStatus::CertificateChanged);
    camel_certdb_clear(certificates.get());
    session->certificatePrompted = FALSE;
  }
  QByteArray secret(password.data(), password.size());
  SecretEraser erase(secret);
  camel_service_set_password(service.get(), secret.constData());

  rawError = nullptr;
  const bool connected = camel_offline_store_set_online_sync(
      CAMEL_OFFLINE_STORE(service.get()), TRUE, cancellable, &rawError);
  error.reset(rawError);
  camel_service_set_password(service.get(), nullptr);
  const bool attempted = session->authenticationAttempts == 1;
  const bool rejected = attempted &&
      session->authenticationResult == CAMEL_AUTHENTICATION_REJECTED;
  const bool repeated = session->repeatedAttempt;
  if (!connected) {
    if (session->requirePinnedLoopback && !session->certificateMatch)
      return result(ImapSyncStatus::CertificateChanged);
    return result(mapError(error.get(), endpoint.security, rejected, repeated,
                           false));
  }
  connectionGuard.activate();

  if (session->requirePinnedLoopback &&
      (!session->certificatePrompted || !session->certificateMatch))
    return result(ImapSyncStatus::CertificateChanged);
  if (!attempted || repeated ||
      session->authenticationResult != CAMEL_AUTHENTICATION_ACCEPTED)
    return result(ImapSyncStatus::ProtocolError);
  if (!capture.server)
    return result(ImapSyncStatus::ProtocolError);

  const auto *capabilityInfo = api.serverGetCapabilityInfo(capture.server);
  if (!capabilityInfo)
    return result(ImapSyncStatus::ProtocolError);
  const auto capabilities = capabilityInfo->capabilities;

  rawError = nullptr;
  FolderInfoPointer folderInfo(camel_store_get_folder_info_sync(
      CAMEL_STORE(service.get()), nullptr,
      static_cast<CamelStoreGetFolderInfoFlags>(
          CAMEL_STORE_FOLDER_INFO_RECURSIVE |
          CAMEL_STORE_FOLDER_INFO_SUBSCRIPTION_LIST |
          CAMEL_STORE_FOLDER_INFO_NO_VIRTUAL),
      cancellable, &rawError));
  error.reset(rawError);
  if (!folderInfo)
    return result(mapError(error.get(), endpoint.security, false, false,
                           false));

  QVector<CamelFolderInfo *> flattened;
  bool folderBoundExceeded = false;
  flattenFolderInfo(folderInfo.get(), flattened, options.maximumFolders,
                    folderBoundExceeded);
  if (folderBoundExceeded)
    return result(ImapSyncStatus::BoundsExceeded);

  QVector<ImapFolderMetadata> folders;
  folders.reserve(flattened.size());
  QSet<QString> identities;
  GObjectPointer<CamelIMAPXMailbox> destination;
  QString destinationRole;
  QString selectedFolderPath;
  qsizetype selectedIndex = -1;
  const bool listStatus = (capabilities & imapxCapabilityListStatus) != 0;
  const bool condStore = (capabilities & imapxCapabilityCondStore) != 0;
  const bool fastmail = endpoint.host.compare(u"imap.fastmail.com", Qt::CaseInsensitive) == 0;
  QStringList noteParents;

  if ((request.sent || request.move || request.flags || !request.refreshUids.isEmpty()) &&
      !api.mailboxHasAttribute)
    return result(ImapSyncStatus::DependencyUnavailable);
  for (const auto *info : flattened) {
    bool explicitSent = false;
    const auto path = checkedUtf8(info->full_name, maximumFolderIdentity,
                                  false);
    const auto display = checkedUtf8(info->display_name, maximumDisplayName);
    if (!path || !display)
      return result(ImapSyncStatus::MalformedResponse);
    if ((fastmail && HyprShelld::Emaild::fastmailNotesPath(*path, u"/")) ||
        std::ranges::any_of(noteParents, [&](const auto &root) { return path->startsWith(root); }))
      continue;

    ImapFolderMetadata folder;
    folder.serverIdentity = *path;
    folder.displayName = *display;
    folder.attributes = folderAttributes(info->flags);
    folder.selectable = (info->flags & CAMEL_FOLDER_NOSELECT) == 0;
    folder.subscribed = (info->flags & CAMEL_FOLDER_SUBSCRIBED) != 0;
    folder.specialUse = specialUse(info->flags, folder.serverIdentity);

    if (folder.selectable) {
      rawError = nullptr;
      GObjectPointer<CamelFolder> camelFolder(camel_store_get_folder_sync(
          CAMEL_STORE(service.get()), info->full_name, CAMEL_STORE_FOLDER_NONE,
          cancellable, &rawError));
      error.reset(rawError);
      if (!camelFolder)
        return result(mapError(error.get(), endpoint.security, false, false,
                               false));
      rawError = nullptr;
      GObjectPointer<CamelIMAPXMailbox> mailbox(api.folderListMailbox(
          camelFolder.get(), cancellable, &rawError));
      error.reset(rawError);
      if (!mailbox)
        return result(mapError(error.get(), endpoint.security, false, false,
                               false));

      const auto identity = checkedUtf8(api.mailboxGetName(mailbox.get()),
                                        maximumFolderIdentity, false);
      if (!identity)
        return result(ImapSyncStatus::MalformedResponse);
      folder.serverIdentity = *identity;
      const auto separator = api.mailboxGetSeparator(mailbox.get());
      if (separator != 0)
        folder.delimiter = QString(QChar::fromLatin1(separator));
      // Check the fresh LIST before the folder can become a MOVE source,
      // a destination, or a Sent filing target. Camel lists parents first.
      if ((fastmail && HyprShelld::Emaild::fastmailNotesPath(*identity, folder.delimiter)) ||
          (api.mailboxHasAttribute && api.mailboxHasAttribute(mailbox.get(), "\\XNotes"))) {
        noteParents.append(*path + u'/');
        continue;
      }

      // CamelFolderInfo may discard the server's type bits. Prefer the
      // original LIST attributes, including on localized and nested folders.
      if (api.mailboxHasAttribute) {
        static constexpr std::pair<const char *, ImapSpecialUse> roles[] = {
            {"\\Inbox", ImapSpecialUse::Inbox}, {"\\Sent", ImapSpecialUse::Sent},
            {"\\Trash", ImapSpecialUse::Trash}, {"\\Archive", ImapSpecialUse::Archive},
            {"\\Drafts", ImapSpecialUse::Drafts}, {"\\Junk", ImapSpecialUse::Junk},
            {"\\All", ImapSpecialUse::All}, {"\\Flagged", ImapSpecialUse::Flagged}};
        auto listed = ImapSpecialUse::None;
        bool ambiguous = false;
        for (const auto &[attribute, role] : roles) {
          if (api.mailboxHasAttribute(mailbox.get(), attribute)) {
            ambiguous |= listed != ImapSpecialUse::None;
            listed = role;
          }
        }
        const bool inbox = identity->compare(u"INBOX", Qt::CaseInsensitive) == 0;
        if (listed != ImapSpecialUse::None) {
          ambiguous |= inbox != (listed == ImapSpecialUse::Inbox);
          if (ambiguous && ((request.sent && api.mailboxHasAttribute(mailbox.get(), "\\Sent")) ||
              (request.move && (request.folderServerIdentity == *identity ||
                                request.move->destination == *identity))))
            return result(ImapSyncStatus::MalformedResponse);
          if (!ambiguous)
            folder.specialUse = listed;
        }
        // Sent filing still requires an explicit role, never a name match.
        explicitSent = request.sent && listed == ImapSpecialUse::Sent;
      }
      // LIST-STATUS is trusted only when it actually supplied UID metadata.
      // Otherwise issue the ordinary IMAP4rev1 STATUS fallback explicitly.
      if (!listStatus ||
          api.mailboxGetUidValidity(mailbox.get()) == 0) {
        if (!runStatus(api, capture.server, mailbox.get(), condStore,
                       cancellable, error))
          return result(mapError(error.get(), endpoint.security, false, false,
                                 false));
      }

      if (!readMailboxStatus(api, mailbox.get(), folder))
        return result(ImapSyncStatus::MalformedResponse);

      if (request.move && request.move->destination == folder.serverIdentity) {
        destinationRole = HyprShelld::Organization::role(
            u"imap-smtp", folder.serverIdentity, imapSpecialUseCode(folder.specialUse));
        destination = std::move(mailbox);
      }
    }

    const auto identityKey =
        folder.serverIdentity.compare(u"INBOX", Qt::CaseInsensitive) == 0
            ? QStringLiteral("INBOX") : folder.serverIdentity;
    if (identities.contains(identityKey))
      return result(ImapSyncStatus::MalformedResponse);
    identities.insert(identityKey);
    bool matches = explicitSent;
    if (!request.sent)
      matches = request.role.isEmpty()
                    ? requestedFolderMatches(request.folderServerIdentity,
                                             folder.serverIdentity, *path)
                    : selectedIndex < 0 &&
                          imapSpecialUseCode(folder.specialUse) == request.role;
    if (folder.selectable && !request.inventoryOnly && matches) {
      if (selectedIndex >= 0)
        return result(ImapSyncStatus::MalformedResponse);
      selectedFolderPath = *path;
      selectedIndex = folders.size();
    }
    folders.append(std::move(folder));
  }

  if (selectedIndex >= 0 && request.move) {
    const auto &source = folders[selectedIndex];
    const auto role = HyprShelld::Organization::role(
        u"imap-smtp", source.serverIdentity, imapSpecialUseCode(source.specialUse));
    if (!destination || !HyprShelld::Organization::allows(
            request.move->action, role, destinationRole))
      selectedIndex = -1;
  }
  if (selectedIndex < 0) {
    if (request.sent || request.flags || request.move) {
      auto missing = result(ImapSyncStatus::FolderUnavailable);
      missing.authenticationMechanism = QString::fromLatin1(mechanism);
      return missing;
    }
    if (folders.isEmpty())
      return result(ImapSyncStatus::ProtocolError);
    auto inventory = result(request.inventoryOnly ? ImapSyncStatus::Ready
                                                 : ImapSyncStatus::FolderUnavailable);
    inventory.authenticationMechanism = QString::fromLatin1(mechanism);
    inventory.folders = std::move(folders);
    return inventory;
  }

  rawError = nullptr;
  GObjectPointer<CamelFolder> selectedCamelFolder(
      camel_store_get_folder_sync(CAMEL_STORE(service.get()),
                                  selectedFolderPath.toUtf8().constData(),
                                  CAMEL_STORE_FOLDER_NONE, cancellable,
                                  &rawError));
  error.reset(rawError);
  if (!selectedCamelFolder)
    return result(mapError(error.get(), endpoint.security, false, false,
                           false));
  rawError = nullptr;
  GObjectPointer<CamelIMAPXMailbox> selectedMailbox(api.folderListMailbox(
      selectedCamelFolder.get(), cancellable, &rawError));
  error.reset(rawError);
  if (!selectedMailbox)
    return result(mapError(error.get(), endpoint.security, false, false,
                           false));
  if (api.mailboxHasAttribute && api.mailboxHasAttribute(selectedMailbox.get(), "\\XNotes"))
    return result(ImapSyncStatus::FolderUnavailable);

  if (request.flags || request.move) {
    auto output = updateMessages(api, capture.server, selectedMailbox.get(),
                                 destination.get(), capabilities, request,
                                 endpoint.security, cancellable);
    output.authenticationMechanism = QString::fromLatin1(mechanism);
    return output;
  }

  rawError = nullptr;
  const bool selected = api.serverEnsureSelected(
      capture.server, selectedMailbox.get(), cancellable, &rawError);
  error.reset(rawError);
  if (!selected)
    return result(mapError(error.get(), endpoint.security, false, false,
                           false));

  auto selectedMetadata = folders[selectedIndex];
  const auto listedValidity = selectedMetadata.uidValidity;
  if (selectedMetadata.serverIdentity.compare(u"INBOX", Qt::CaseInsensitive) == 0) {
    // Authentication can leave INBOX selected. LIST then overwrites its
    // counters and ensure_selected is a no-op. Require fresh SELECT proof
    // before allowing a rewind, even when the server omits UIDNEXT.
    if (!api.setUidNext)
      return result(ImapSyncStatus::DependencyUnavailable);
    auto *select = api.commandNew(capture.server, imapxJobSelect, "SELECT %M", selectedMailbox.get());
    if (!select)
      return result(ImapSyncStatus::ProtocolError);
    api.setUidNext(selectedMailbox.get(), 0);
    rawError = nullptr;
    const bool opened = api.serverProcessCommand(capture.server, select, "Mailbox selection failed",
                                                  cancellable, &rawError);
    api.commandUnref(select);
    error.reset(rawError);
    if (!opened)
      return result(mapError(error.get(), endpoint.security, false, false, false));
    if (!api.mailboxGetUidNext(selectedMailbox.get())) {
      selectedMetadata.unconfirmedRange = true;
      auto hint = selectedMetadata.uidNext;
      if (request.forward &&
          request.expectedUidValidity == api.mailboxGetUidValidity(selectedMailbox.get()))
        hint = std::max(hint, request.firstUid);
      api.setUidNext(selectedMailbox.get(), hint);
    }
  }
  if (!readMailboxStatus(api, selectedMailbox.get(), selectedMetadata))
    return result(ImapSyncStatus::MalformedResponse);
  folders[selectedIndex] = selectedMetadata;

  if (!api.registerHandler || !api.streamToken)
    return result(ImapSyncStatus::DependencyUnavailable);
  if (!request.refreshUids.isEmpty()) {
    const auto unavailable = [&] {
      auto output = result(ImapSyncStatus::FolderUnavailable);
      output.authenticationMechanism = QString::fromLatin1(mechanism);
      return output;
    };
    if (request.expectedUidValidity != selectedMetadata.uidValidity ||
        selectedMetadata.serverIdentity != request.folderServerIdentity)
      return unavailable();

    FlagCapture flags;
    flags.exact = true;
    QByteArray ids;
    for (auto uid : request.refreshUids) {
      flags.targets.insert(uid);
      if (!ids.isEmpty())
        ids.append(',');
      ids.append(QByteArray::number(uid));
    }
    auto *command = api.commandNew(capture.server, imapxJobRefreshInfo,
                                   "UID FETCH %t (UID FLAGS)", ids.constData());
    rawError = nullptr;
    const bool complete = runCaptured(api, capture.server, command, cancellable,
                                      flags, &rawError, true);
    error.reset(rawError);
    if (!complete)
      return result(mapError(error.get(), endpoint.security, false, false, false));
    if (api.mailboxGetUidValidity(selectedMailbox.get()) != request.expectedUidValidity ||
        api.mailboxHasAttribute(selectedMailbox.get(), "\\XNotes") ||
        checkedUtf8(api.mailboxGetName(selectedMailbox.get()), maximumFolderIdentity,
                    false) != request.folderServerIdentity)
      return unavailable();

    auto output = result(ImapSyncStatus::Ready);
    output.authenticationMechanism = QString::fromLatin1(mechanism);
    output.selectedFolder = selectedMetadata;
    output.refreshedFlags = std::move(flags.received);
    return output;
  }
  if (request.body) {
    const auto missing = [&] {
      auto output = result(ImapSyncStatus::FolderUnavailable);
      output.authenticationMechanism = QString::fromLatin1(mechanism);
      return output;
    };
    if (request.expectedUidValidity != selectedMetadata.uidValidity ||
        (!selectedMetadata.unconfirmedRange && request.body->uid >= selectedMetadata.uidNext) ||
        selectedMetadata.serverIdentity != request.folderServerIdentity)
      return missing();
    auto output = result(ImapSyncStatus::Ready);
    output.authenticationMechanism = QString::fromLatin1(mechanism);
    const auto status =
        readBody(api, capture.server, request, cancellable, output.body);
    if (status == ImapSyncStatus::FolderUnavailable ||
        api.mailboxGetUidValidity(selectedMailbox.get()) !=
            request.expectedUidValidity)
      return missing();
    if (status != ImapSyncStatus::Ready)
      return result(status);
    output.selectedFolder = selectedMetadata;
    if (output.body.file && request.body->progress)
      request.body->progress(100);
    return output;
  }

  quint64 sentUid = 0;
  if (request.sent) {
    const auto &sent = *request.sent;
    const auto stillSelected = [&] {
      return api.mailboxGetUidValidity(selectedMailbox.get()) ==
                 listedValidity &&
             !api.mailboxHasAttribute(selectedMailbox.get(), "\\XNotes") &&
             api.mailboxHasAttribute(selectedMailbox.get(), "\\Sent");
    };
    if (!stillSelected() || (request.expectedUidValidity &&
                             request.expectedUidValidity != listedValidity))
      return result(ImapSyncStatus::FolderUnavailable);
    // Search the entire mailbox. Fetch only the matching UID, even when
    // it falls outside the newest page. Never APPEND on a failed search.
    const auto search = [&]() -> ImapSyncStatus {
      SentSearch hit;
      auto *command = api.commandNew(capture.server, imapxJobUidSearch,
                                     "UID SEARCH HEADER Message-ID %S",
                                     sent.messageId.toLatin1().constData());
      rawError = nullptr;
      const auto ok = runCaptured(api, capture.server, command, cancellable,
                                  hit, &rawError);
      error.reset(rawError);
      if (!ok)
        return mapError(error.get(), endpoint.security, false, false, false);
      if (!hit.received || !stillSelected())
        return ImapSyncStatus::MalformedResponse;
      sentUid = hit.uid;
      return ImapSyncStatus::Ready;
    };
    if (const auto status = search(); status != ImapSyncStatus::Ready)
      return result(status);
    if (!sentUid && sent.claimAppend) {
      // From here through verification only direct commands on the
      // selected, authenticated server remain. No new connection or
      // certificate decision can occur, so let other accounts connect.
      operationLock.unlock();
      rawError = nullptr;
      const bool appended =
          appendSent(api, capture.server, selectedMailbox.get(), sent,
                     deadline, cancellable, &rawError);
      error.reset(rawError);
      if (!appended)
        return result(
            mapError(error.get(), endpoint.security, false, false, false));
      // A lost reply consumes the durable claim. Any later recovery call
      // is lookup-only, including when the server indexes mail slowly.
      if (const auto status = search(); status != ImapSyncStatus::Ready)
        return result(status);
    }
    if (!sentUid)
      return result(ImapSyncStatus::FolderUnavailable);
    if (sentUid >= selectedMetadata.uidNext) {
      // The server (or our APPEND) filed the message after SELECT.
      if (!runStatus(api, capture.server, selectedMailbox.get(), condStore,
                     cancellable, error))
        return result(
            mapError(error.get(), endpoint.security, false, false, false));
      if (!readMailboxStatus(api, selectedMailbox.get(), selectedMetadata) ||
          !stillSelected() || sentUid >= selectedMetadata.uidNext)
        return result(ImapSyncStatus::MalformedResponse);
      folders[selectedIndex] = selectedMetadata;
    }
  }

  const quint64 uidNext = selectedMetadata.uidNext;
  quint64 firstUid = request.firstUid;
  quint64 lastUid = request.firstUid;
  bool pageComplete = false;
  // A backwards cursor or a new UIDVALIDITY needs a fresh head. At the
  // forward edge keep the cursor and leave flags to the separate refresh.
  const bool atEnd = request.forward && request.expectedUidValidity == selectedMetadata.uidValidity &&
                     request.firstUid == uidNext;
  std::optional<QList<quint64>> requested;
  const bool newest =
      !request.sent &&
      (request.mode == ImapPageMode::Newest ||
       (request.expectedUidValidity &&
        (request.expectedUidValidity != selectedMetadata.uidValidity ||
         (!atEnd && request.firstUid >= uidNext))));
  if (request.sent) {
    firstUid = lastUid = sentUid;
  } else if (newest) {
    firstUid = uidNext > request.maximumMessages
                   ? uidNext - request.maximumMessages
                   : 1;
    lastUid = uidNext > 1 ? uidNext - 1 : 0;
    pageComplete = firstUid == 1;
  } else if (request.forward && firstUid < uidNext &&
             uidNext - firstUid > request.maximumMessages &&
             selectedMetadata.totalMessages != uidNext - 1) {
    // A small mailbox can span the whole UID space. Larger ones are
    // searched in bounded windows, regardless of the size of their gaps.
    const auto end = request.forwardLimit ? std::min(uidNext, request.forwardLimit) : uidNext;
    const auto upper = selectedMetadata.totalMessages.value_or(PageSearch::limit + 1)
                           <= PageSearch::limit
                       ? end - 1
                       : std::min(end - 1, firstUid + PageSearch::limit - 1);
    PageSearch pageSearch{firstUid, upper};
    auto *command = api.commandNew(capture.server, imapxJobUidSearch,
                                   "UID SEARCH UID %lld:%lld",
                                   static_cast<gint64>(firstUid), static_cast<gint64>(upper));
    rawError = nullptr;
    const auto ok = runCaptured(api, capture.server, command, cancellable, pageSearch, &rawError, true);
    error.reset(rawError);
    if (!ok)
      return result(mapError(error.get(), endpoint.security, false, false, false));
    if (!pageSearch.received ||
        api.mailboxGetUidValidity(selectedMailbox.get()) != selectedMetadata.uidValidity)
      return result(ImapSyncStatus::MalformedResponse);
    auto ids = pageSearch.hits.values();
    std::ranges::sort(ids);
    lastUid = upper;
    if (ids.size() > request.maximumMessages) {
      ids.resize(request.maximumMessages);
      lastUid = ids.last();
    }
    pageComplete = lastUid + 1 == uidNext;
    requested = std::move(ids);
  } else {
    const auto requestedLast =
        request.firstUid >
                std::numeric_limits<quint64>::max() -
                    (request.maximumMessages - 1)
            ? std::numeric_limits<quint64>::max()
            : request.firstUid + request.maximumMessages - 1;
    lastUid = uidNext > 1 ? std::min(requestedLast, uidNext - 1) : 0;
    pageComplete = request.firstUid >= uidNext ||
                   (lastUid != 0 && lastUid + 1 >= uidNext);
  }

  HeaderCapture page{firstUid, lastUid, {}, {},
                     request.sent ? &*request.sent : nullptr,
                     requested ? &*requested : nullptr};
  if (lastUid >= firstUid && (!requested || !requested->isEmpty())) {
    QByteArray selector;
    if (requested) {
      for (auto uid : *requested) {
        if (!selector.isEmpty())
          selector += ',';
        selector += QByteArray::number(uid);
      }
    } else {
      selector = QByteArray::number(firstUid) + ':' + QByteArray::number(lastUid);
    }
    auto *command = api.commandNew(
        capture.server, imapxJobRefreshInfo,
        "UID FETCH %t (UID FLAGS RFC822.SIZE INTERNALDATE "
        "BODY.PEEK[HEADER.FIELDS (DATE FROM REPLY-TO TO CC SUBJECT MESSAGE-ID "
        "REFERENCES IN-REPLY-TO)])", selector.constData());
    GError *fetchError = nullptr;
    const auto ok = runCaptured(api, capture.server, command, cancellable, page,
                                &fetchError, request.forward);
    error.reset(fetchError);
    if (!ok)
      return result(
          mapError(error.get(), endpoint.security, false, false, false));
  }
  if (request.forward &&
      ((requested && page.seen.size() != requested->size()) ||
       api.mailboxGetUidValidity(selectedMailbox.get()) != selectedMetadata.uidValidity))
    return result(ImapSyncStatus::MalformedResponse);
  auto &messages = page.messages;
  if (request.sent &&
      (messages.size() != 1 ||
       (messages.front().systemFlags &
        (HyprShelld::Emaild::ImapMessageDraft |
         HyprShelld::Emaild::ImapMessageDeleted)) ||
       api.mailboxGetUidValidity(selectedMailbox.get()) != listedValidity))
    return result(ImapSyncStatus::MalformedResponse);
  std::ranges::sort(messages, {}, &ImapEnvelopeMetadata::uid);

  auto output = result(ImapSyncStatus::Ready);
  output.authenticationMechanism = QString::fromLatin1(mechanism);
  output.capabilities = capabilityNames(capabilities);
  output.folders = std::move(folders);
  output.selectedFolder = selectedMetadata;
  output.messages = std::move(messages);
  output.firstFetchedUid = firstUid;
  output.nextFirstUid = newest
                            ? uidNext
                            : (lastUid >= firstUid &&
                                       lastUid !=
                                           std::numeric_limits<quint64>::max()
                                   ? lastUid + 1
                                   : request.firstUid);
  output.pageComplete = pageComplete;
  return output;
}

void cancelChild(GCancellable *, gpointer data) {
  g_cancellable_cancel(G_CANCELLABLE(data));
}

void clearPayload(ImapSyncResult &value) {
  value.authenticationMechanism.clear();
  value.capabilities.clear();
  value.folders.clear();
  value.selectedFolder.reset();
  value.refreshedFlags.clear();
  value.messages.clear();
  value.body = {};
  value.nextFirstUid = 0;
  value.pageComplete = false;
}

} // namespace

namespace HyprShelld::Emaild {

QString imapSyncStatusCode(ImapSyncStatus status) {
  switch (status) {
  case ImapSyncStatus::Ready:
    return QStringLiteral("ready");
  case ImapSyncStatus::Invalid:
    return QStringLiteral("invalid-request");
  case ImapSyncStatus::DependencyUnavailable:
    return QStringLiteral("dependency-unavailable");
  case ImapSyncStatus::Offline:
    return QStringLiteral("offline");
  case ImapSyncStatus::TlsFailed:
    return QStringLiteral("tls-error");
  case ImapSyncStatus::CertificateChanged:
    return QStringLiteral("certificate-changed");
  case ImapSyncStatus::StartTlsUnavailable:
    return QStringLiteral("starttls-unavailable");
  case ImapSyncStatus::AuthenticationRejected:
    return QStringLiteral("authentication-rejected");
  case ImapSyncStatus::AuthenticationUnavailable:
    return QStringLiteral("authentication-method-unavailable");
  case ImapSyncStatus::ProtocolError:
    return QStringLiteral("protocol-error");
  case ImapSyncStatus::MalformedResponse:
    return QStringLiteral("malformed-response");
  case ImapSyncStatus::TimedOut:
    return QStringLiteral("timed-out");
  case ImapSyncStatus::Cancelled:
    return QStringLiteral("cancelled");
  case ImapSyncStatus::BoundsExceeded:
    return QStringLiteral("bounds-exceeded");
  case ImapSyncStatus::FolderUnavailable:
    return QStringLiteral("folder-unavailable");
  }
  return QStringLiteral("protocol-error");
}

QString imapSpecialUseCode(ImapSpecialUse specialUse) {
  switch (specialUse) {
  case ImapSpecialUse::None:
    return QStringLiteral("none");
  case ImapSpecialUse::Inbox:
    return QStringLiteral("inbox");
  case ImapSpecialUse::Sent:
    return QStringLiteral("sent");
  case ImapSpecialUse::Drafts:
    return QStringLiteral("drafts");
  case ImapSpecialUse::Archive:
    return QStringLiteral("archive");
  case ImapSpecialUse::Junk:
    return QStringLiteral("junk");
  case ImapSpecialUse::Trash:
    return QStringLiteral("trash");
  case ImapSpecialUse::All:
    return QStringLiteral("all");
  case ImapSpecialUse::Flagged:
    return QStringLiteral("flagged");
  }
  return QStringLiteral("none");
}

CamelImapAdapter::CamelImapAdapter() : CamelImapAdapter(Options{}) {}

CamelImapAdapter::CamelImapAdapter(Options options) : options_(options) {}

ImapSyncResult CamelImapAdapter::sync(const MailEndpoint &endpoint,
                                      QByteArray password,
                                      const ImapPageRequest &request,
                                      GCancellable *cancel) const {
  SecretEraser erase(password);
  const auto validMode = request.mode == ImapPageMode::Newest ||
                         request.mode == ImapPageMode::StartingAtUid;
  if (options_.timeoutMs < 1 || options_.timeoutMs > 60000 ||
      options_.maximumFolders < 1 || options_.maximumFolders > 4096 ||
      !validMailEndpoint(endpoint) || !validPassword(password) || !validMode ||
      !validRequestText(request.folderServerIdentity, maximumFolderIdentity,
                        request.sent.has_value()) ||
      (request.sent && !validSentRequest(request)) ||
      (!request.refreshUids.isEmpty() && !validRefreshRequest(request)) ||
      (request.flags && !validWriteRequest(request, request.flags->targets)) ||
      (request.move && !validMoveRequest(request)) ||
      (request.body &&
       (!request.expectedUidValidity || !request.body->uid ||
        request.body->uid > std::numeric_limits<quint32>::max() ||
        !request.role.isEmpty() || request.inventoryOnly || !request.pageToken.isEmpty() ||
        !request.body->nativeId.isEmpty())) ||
      request.firstUid == 0 || request.maximumMessages == 0 ||
      request.maximumMessages > maximumPageMessages)
    return result(ImapSyncStatus::Invalid);
  if (cancel && g_cancellable_is_cancelled(cancel))
    return result(ImapSyncStatus::Cancelled);

  using Clock = ImapDeadline::Clock;
  const auto timeout = (request.forward || !request.refreshUids.isEmpty()) && !request.sent && request.budgetMs > 0
                           ? std::min(options_.timeoutMs, request.budgetMs)
                           : options_.timeoutMs;
  const auto budget = ImapDeadline::budget(timeout, request.sent);
  auto start = Clock::now();
  // Sent has its own clock, but only start if the lease still covers
  // the entire operation. Ordinary checks keep counting time in line.
  const auto expiry = request.sent ? request.sent->expiresAtUnixMs : 0;
  qint64 queueMs = request.sent ? 240000 : timeout;
  if (expiry)
    queueMs = std::min(queueMs, expiry - QDateTime::currentMSecsSinceEpoch() - budget);
  ConnectionTurn turn(camelRuntime());
  if (queueMs <= 0 || !turn.wait(start + std::chrono::milliseconds(queueMs), cancel) ||
      (expiry && expiry - QDateTime::currentMSecsSinceEpoch() < budget))
    return result(cancel && g_cancellable_is_cancelled(cancel)
                      ? ImapSyncStatus::Cancelled : ImapSyncStatus::TimedOut);
  if (request.sent)
    start = Clock::now();

  GObjectPointer<GCancellable> child(g_cancellable_new());
  gulong cancellationHandler = 0;
  if (cancel) {
    cancellationHandler = g_cancellable_connect(
        cancel, G_CALLBACK(cancelChild), g_object_ref(child.get()),
        reinterpret_cast<GDestroyNotify>(g_object_unref));
  }

  std::atomic_bool timedOut = false;
  ImapDeadline deadline(timeout, start, budget);
  std::thread timer([&] {
    if (deadline.expired()) {
      timedOut.store(true, std::memory_order_release);
      g_cancellable_cancel(child.get());
    }
  });

  auto output = runSync(endpoint, QByteArrayView(password), request, options_,
                        turn, deadline, child.get());
  deadline.finish();
  timer.join();
  if (cancel && cancellationHandler)
    g_cancellable_disconnect(cancel, cancellationHandler);

  if (timedOut.load(std::memory_order_acquire) ||
      (cancel && g_cancellable_is_cancelled(cancel))) {
    const bool uncertain = output.move.uncertain || !output.move.confirmed.isEmpty();
    output = result(timedOut ? ImapSyncStatus::TimedOut : ImapSyncStatus::Cancelled);
    output.move.uncertain = uncertain;
  } else if (output.status == ImapSyncStatus::Ready ||
           output.status == ImapSyncStatus::FolderUnavailable) {
    static const QStringList mechanisms{
        QStringLiteral("PLAIN"), QStringLiteral("LOGIN"),
        QStringLiteral("PASSWORD")};
    if (!mechanisms.contains(output.authenticationMechanism) ||
        output.messages.size() > request.maximumMessages ||
        output.folders.size() > options_.maximumFolders)
      output = result(ImapSyncStatus::ProtocolError);
  } else {
    clearPayload(output);
    output.diagnosticCode = imapSyncStatusCode(output.status);
    output.checkedUtc = QDateTime::currentDateTimeUtc();
  }
  return output;
}

} // namespace HyprShelld::Emaild
