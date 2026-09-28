#include "mail_probe.h"

#include <QDir>
#include <QFile>
#include <QCryptographicHash>
#include <QSslCertificate>
#include <QTemporaryDir>

#ifdef signals
#undef signals
#endif
#include <camel/camel.h>

#include <atomic>
#include <cstring>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace {

typedef struct _HsdMailProbeSession HsdMailProbeSession;
typedef struct _HsdMailProbeSessionClass HsdMailProbeSessionClass;

struct _HsdMailProbeSession {
    CamelSession parent_instance;
    guint authentication_attempts;
    CamelAuthenticationResult authentication_result;
    gboolean repeated_attempt;
    gboolean require_pinned_self_signed_loopback;
    gboolean certificate_prompted;
    gboolean certificate_match;
    guint8 certificate_sha256[32];
};

struct _HsdMailProbeSessionClass {
    CamelSessionClass parent_class;
};

G_DEFINE_TYPE(HsdMailProbeSession, hsd_mail_probe_session, CAMEL_TYPE_SESSION)

void setClosedAuthenticationError(GError **error)
{
    if (error && !*error) {
        g_set_error_literal(error, CAMEL_SERVICE_ERROR,
                            CAMEL_SERVICE_ERROR_CANT_AUTHENTICATE,
                            "Mail authentication failed");
    }
}

gchar *hsdMailProbeGetPassword(CamelSession *, CamelService *, const gchar *,
                               const gchar *, guint32, GError **error)
{
    setClosedAuthenticationError(error);
    return nullptr;
}

gboolean hsdMailProbeForgetPassword(CamelSession *, CamelService *service,
                                    const gchar *, GError **)
{
    camel_service_set_password(service, nullptr);
    return TRUE;
}

QByteArray certificateSha256(GTlsCertificate *certificate)
{
    if (!certificate)
        return {};

    gchar *rawPem = nullptr;
    g_object_get(G_OBJECT(certificate), "certificate-pem", &rawPem, nullptr);
    std::unique_ptr<gchar, decltype(&g_free)> pem(rawPem, &g_free);
    if (!pem)
        return {};

    const QSslCertificate parsed(QByteArray(pem.get()), QSsl::Pem);
    if (parsed.isNull())
        return {};
    return parsed.digest(QCryptographicHash::Sha256);
}

CamelCertTrust hsdMailProbeTrustPrompt(CamelSession *base, CamelService *,
                                      GTlsCertificate *certificate,
                                      GTlsCertificateFlags errors)
{
    auto *session = reinterpret_cast<HsdMailProbeSession *>(base);
    if (!session->require_pinned_self_signed_loopback)
        return CAMEL_CERT_TRUST_NEVER;

    session->certificate_prompted = TRUE;
    constexpr auto allowedErrors = static_cast<GTlsCertificateFlags>(
        G_TLS_CERTIFICATE_UNKNOWN_CA | G_TLS_CERTIFICATE_BAD_IDENTITY);
    const auto unexpectedErrors = static_cast<GTlsCertificateFlags>(errors & ~allowedErrors);
    const auto digest = certificateSha256(certificate);
    const bool matches = unexpectedErrors == 0 && digest.size() == 32
        && std::memcmp(digest.constData(), session->certificate_sha256, 32) == 0;
    if (!matches)
        session->certificate_match = FALSE;
    return matches ? CAMEL_CERT_TRUST_TEMPORARY : CAMEL_CERT_TRUST_NEVER;
}

gboolean hsdMailProbeAuthenticate(CamelSession *base, CamelService *service,
                                  const gchar *mechanism, GCancellable *cancel,
                                  GError **error)
{
    auto *session = reinterpret_cast<HsdMailProbeSession *>(base);
    if (session->authentication_attempts != 0) {
        session->repeated_attempt = TRUE;
        setClosedAuthenticationError(error);
        return FALSE;
    }

    session->authentication_attempts = 1;
    session->authentication_result =
        camel_service_authenticate_sync(service, mechanism, cancel, error);
    if (session->authentication_result == CAMEL_AUTHENTICATION_REJECTED)
        setClosedAuthenticationError(error);
    else if (session->authentication_result == CAMEL_AUTHENTICATION_ERROR
             && error && !*error)
        setClosedAuthenticationError(error);
    return session->authentication_result == CAMEL_AUTHENTICATION_ACCEPTED;
}

void hsd_mail_probe_session_class_init(HsdMailProbeSessionClass *klass)
{
    auto *sessionClass = CAMEL_SESSION_CLASS(klass);
    sessionClass->get_password = hsdMailProbeGetPassword;
    sessionClass->forget_password = hsdMailProbeForgetPassword;
    sessionClass->trust_prompt = hsdMailProbeTrustPrompt;
    sessionClass->authenticate_sync = hsdMailProbeAuthenticate;
}

void hsd_mail_probe_session_init(HsdMailProbeSession *session)
{
    session->authentication_attempts = 0;
    session->authentication_result = CAMEL_AUTHENTICATION_ERROR;
    session->repeated_attempt = FALSE;
    session->require_pinned_self_signed_loopback = FALSE;
    session->certificate_prompted = FALSE;
    session->certificate_match = TRUE;
    std::memset(session->certificate_sha256, 0, sizeof(session->certificate_sha256));
}

template<typename T>
struct GObjectDeleter {
    void operator()(T *value) const
    {
        if (value)
            g_object_unref(value);
    }
};

template<typename T>
using GObjectPointer = std::unique_ptr<T, GObjectDeleter<T>>;

void eraseSecret(QByteArray &secret)
{
    volatile char *bytes = secret.data();
    for (qsizetype i = 0; i < secret.size(); ++i)
        bytes[i] = 0;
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

bool validPassword(const QByteArray &password)
{
    if (password.isEmpty() || password.size() > 4096 || password.contains('\0'))
        return false;
    if (!g_utf8_validate(password.constData(), password.size(), nullptr))
        return false;

    const auto *cursor = password.constData();
    const auto *end = cursor + password.size();
    while (cursor < end) {
        const auto character = g_utf8_get_char(cursor);
        const auto category = g_unichar_type(character);
        if (character == 0 || category == G_UNICODE_CONTROL
            || category == G_UNICODE_FORMAT
            || category == G_UNICODE_LINE_SEPARATOR
            || category == G_UNICODE_PARAGRAPH_SEPARATOR)
            return false;
        cursor = g_utf8_next_char(cursor);
    }
    return true;
}

struct CamelRuntime final {
    QTemporaryDir state{QDir::tempPath() + QStringLiteral("/hyprshelld-accountsd-mail-XXXXXX")};
    bool ready = false;
    std::mutex operationMutex;

    CamelRuntime()
    {
        if (!state.isValid()
            || !QFile::setPermissions(state.path(), QFileDevice::ReadOwner
                                      | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
            return;
        const auto path = QFile::encodeName(state.path());
        ready = camel_init(path.constData(), FALSE) == 0;
        if (ready)
            camel_provider_init();
    }

    ~CamelRuntime()
    {
        if (ready)
            camel_shutdown();
    }
};

CamelRuntime &camelRuntime()
{
    static CamelRuntime runtime;
    return runtime;
}

HyprShelld::Accounts::MailProbeResult result(
    HyprShelld::Accounts::MailProbeStatus status,
    const QString &mechanism = {})
{
    return {status, mechanism, QDateTime::currentDateTimeUtc()};
}

HyprShelld::Accounts::MailProbeStatus mapError(
    const GError *error,
    HyprShelld::Accounts::MailTransportSecurity security,
    bool authenticationRejected,
    bool repeatedAttempt,
    bool queryingAuthentication)
{
    using namespace HyprShelld::Accounts;
    if (authenticationRejected)
        return MailProbeStatus::AuthenticationRejected;
    if (repeatedAttempt)
        return MailProbeStatus::ProtocolError;
    if (!error)
        return MailProbeStatus::ProtocolError;
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        return MailProbeStatus::Cancelled;
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT))
        return MailProbeStatus::TimedOut;
    if (error->domain == G_TLS_ERROR)
        return MailProbeStatus::TlsFailed;
    if (error->domain == G_RESOLVER_ERROR)
        return MailProbeStatus::Offline;
    if (error->domain == G_IO_ERROR) {
        switch (error->code) {
        case G_IO_ERROR_HOST_NOT_FOUND:
        case G_IO_ERROR_HOST_UNREACHABLE:
        case G_IO_ERROR_NETWORK_UNREACHABLE:
        case G_IO_ERROR_CONNECTION_REFUSED:
        case G_IO_ERROR_PROXY_FAILED:
        case G_IO_ERROR_PROXY_AUTH_FAILED:
        case G_IO_ERROR_PROXY_NEED_AUTH:
        case G_IO_ERROR_PROXY_NOT_ALLOWED:
        case G_IO_ERROR_NOT_CONNECTED:
            return MailProbeStatus::Offline;
        default:
            break;
        }
    }
    if (g_error_matches(error, CAMEL_SERVICE_ERROR,
                        CAMEL_SERVICE_ERROR_CANT_AUTHENTICATE))
        return MailProbeStatus::AuthenticationUnavailable;
    if (queryingAuthentication
        && security == MailTransportSecurity::StartTlsRequired)
        return MailProbeStatus::StartTlsUnavailable;
    return MailProbeStatus::ProtocolError;
}

QByteArray chooseMechanism(GList *types, HyprShelld::Accounts::MailProtocol protocol)
{
    QByteArray plain;
    QByteArray login;
    QByteArray password;
    for (auto *node = types; node; node = node->next) {
        const auto *type = static_cast<const CamelServiceAuthType *>(node->data);
        if (!type || !type->need_password || !type->authproto)
            continue;
        const QByteArray auth(type->authproto);
        if (auth.compare("PLAIN", Qt::CaseInsensitive) == 0)
            plain = "PLAIN";
        else if (auth.compare("LOGIN", Qt::CaseInsensitive) == 0)
            login = "LOGIN";
        else if (protocol == HyprShelld::Accounts::MailProtocol::Imap
                 && auth.isEmpty())
            password = "PASSWORD";
    }
    if (!plain.isEmpty())
        return plain;
    if (!login.isEmpty())
        return login;
    return password;
}

const char *camelMechanism(const QByteArray &mechanism)
{
    return mechanism == "PASSWORD" ? "" : mechanism.constData();
}

class CamelMailProbeBackend final : public HyprShelld::Accounts::MailProbeBackend {
public:
    HyprShelld::Accounts::MailProbeResult
    probe(const HyprShelld::Accounts::MailConnection &connection,
          QByteArrayView password, GCancellable *cancel, int) override
    {
        using namespace HyprShelld::Accounts;
        auto &runtime = camelRuntime();
        if (!runtime.ready)
            return result(MailProbeStatus::DependencyUnavailable);

        std::lock_guard lock(runtime.operationMutex);
        if (cancel && g_cancellable_is_cancelled(cancel))
            return result(MailProbeStatus::Cancelled);

        QTemporaryDir operation(runtime.state.path() + QStringLiteral("/probe-XXXXXX"));
        if (!operation.isValid()
            || !QFile::setPermissions(operation.path(), QFileDevice::ReadOwner
                                      | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
            return result(MailProbeStatus::DependencyUnavailable);
        const auto dataPath = operation.path() + QStringLiteral("/data");
        const auto cachePath = operation.path() + QStringLiteral("/cache");
        if (!QDir().mkpath(dataPath) || !QDir().mkpath(cachePath)
            || !QFile::setPermissions(dataPath, QFileDevice::ReadOwner
                                      | QFileDevice::WriteOwner | QFileDevice::ExeOwner)
            || !QFile::setPermissions(cachePath, QFileDevice::ReadOwner
                                      | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
            return result(MailProbeStatus::DependencyUnavailable);

        const auto dataBytes = QFile::encodeName(dataPath);
        const auto cacheBytes = QFile::encodeName(cachePath);
        GObjectPointer<HsdMailProbeSession> session(
            reinterpret_cast<HsdMailProbeSession *>(
                g_object_new(hsd_mail_probe_session_get_type(),
                             "user-data-dir", dataBytes.constData(),
                             "user-cache-dir", cacheBytes.constData(),
                             "online", TRUE, nullptr)));
        if (!session)
            return result(MailProbeStatus::DependencyUnavailable);
        if (connection.allowPinnedSelfSignedLoopback) {
            session->require_pinned_self_signed_loopback = TRUE;
            std::memcpy(session->certificate_sha256,
                        connection.certificateSha256.constData(), 32);
        }

        GError *rawError = nullptr;
        const char *protocol = connection.protocol == MailProtocol::Imap ? "imapx" : "smtp";
        const auto providerType = connection.protocol == MailProtocol::Imap
            ? CAMEL_PROVIDER_STORE : CAMEL_PROVIDER_TRANSPORT;
        GObjectPointer<CamelService> service(camel_session_add_service(
            CAMEL_SESSION(session.get()), "mail-probe", protocol, providerType, &rawError));
        std::unique_ptr<GError, decltype(&g_error_free)> error(rawError, &g_error_free);
        if (!service) {
            return result(MailProbeStatus::DependencyUnavailable);
        }

        GObjectPointer<CamelSettings> settings(camel_service_ref_settings(service.get()));
        if (!settings || !CAMEL_IS_NETWORK_SETTINGS(settings.get()))
            return result(MailProbeStatus::DependencyUnavailable);
        auto *network = CAMEL_NETWORK_SETTINGS(settings.get());
        const auto host = connection.host.toUtf8();
        const auto login = connection.loginName.toUtf8();
        camel_network_settings_set_host(network, host.constData());
        camel_network_settings_set_port(network, connection.port);
        camel_network_settings_set_user(network, login.constData());
        camel_network_settings_set_security_method(
            network, connection.security == MailTransportSecurity::ImplicitTls
                ? CAMEL_NETWORK_SECURITY_METHOD_SSL_ON_ALTERNATE_PORT
                : CAMEL_NETWORK_SECURITY_METHOD_STARTTLS_ON_STANDARD_PORT);

        rawError = nullptr;
        GList *authTypes = camel_service_query_auth_types_sync(
            service.get(), cancel, &rawError);
        error.reset(rawError);
        if (error) {
            if (connection.allowPinnedSelfSignedLoopback
                && session->certificate_prompted && !session->certificate_match)
                return result(MailProbeStatus::CertificateChanged);
            return result(mapError(error.get(), connection.security, false, false, true));
        }
        const auto mechanism = chooseMechanism(authTypes, connection.protocol);
        g_list_free(authTypes);
        if (mechanism.isEmpty())
            return result(MailProbeStatus::AuthenticationUnavailable);

        camel_network_settings_set_auth_mechanism(network, camelMechanism(mechanism));
        QByteArray secret(password.data(), password.size());
        SecretEraser erase(secret);
        camel_service_set_password(service.get(), secret.constData());

        rawError = nullptr;
        const bool connected = connection.protocol == MailProtocol::Imap
            && CAMEL_IS_OFFLINE_STORE(service.get())
            ? camel_offline_store_set_online_sync(
                  CAMEL_OFFLINE_STORE(service.get()), TRUE, cancel, &rawError)
            : camel_service_connect_sync(service.get(), cancel, &rawError);
        error.reset(rawError);
        camel_service_set_password(service.get(), nullptr);
        const bool attempted = session->authentication_attempts == 1;
        const bool rejected = attempted
            && session->authentication_result == CAMEL_AUTHENTICATION_REJECTED;
        const bool repeated = session->repeated_attempt;

        if (connected) {
            if (connection.allowPinnedSelfSignedLoopback
                && (!session->certificate_prompted || !session->certificate_match)) {
                camel_service_disconnect_sync(service.get(), FALSE, cancel, nullptr);
                return result(MailProbeStatus::CertificateChanged);
            }
            // PREAUTH/anonymous success is not accepted as proof of the supplied
            // credential. A successful result requires exactly one real attempt.
            if (!attempted || repeated
                || session->authentication_result != CAMEL_AUTHENTICATION_ACCEPTED) {
                camel_service_disconnect_sync(service.get(), FALSE, cancel, nullptr);
                return result(MailProbeStatus::ProtocolError);
            }
            camel_service_disconnect_sync(service.get(), TRUE, cancel, nullptr);
            return result(MailProbeStatus::Ready, QString::fromLatin1(mechanism));
        }

        if (connection.allowPinnedSelfSignedLoopback
            && session->certificate_prompted && !session->certificate_match)
            return result(MailProbeStatus::CertificateChanged);
        return result(mapError(error.get(), connection.security, rejected, repeated, false));
    }
};

void cancelChild(GCancellable *, gpointer data)
{
    g_cancellable_cancel(G_CANCELLABLE(data));
}

} // namespace

namespace HyprShelld::Accounts {

std::shared_ptr<MailProbeBackend> makeCamelMailProbeBackend()
{
    return std::make_shared<CamelMailProbeBackend>();
}

MailProbe::MailProbe() : MailProbe(Options{}) {}

MailProbe::MailProbe(Options options)
    : MailProbe(makeCamelMailProbeBackend(), options)
{
}

MailProbe::MailProbe(std::shared_ptr<MailProbeBackend> backend, Options options)
    : backend_(std::move(backend)), options_(options)
{
}

MailProbeResult MailProbe::probe(const MailConnection &connection,
                                 QByteArray password,
                                 GCancellable *cancel) const
{
    SecretEraser erase(password);
    const auto checked = [] {
        return QDateTime::currentDateTimeUtc();
    };
    if (!backend_ || options_.timeoutMs < 1 || options_.timeoutMs > 60000
        || !validMailConnection(connection) || !validPassword(password))
        return {MailProbeStatus::Invalid, {}, checked()};
    if (cancel && g_cancellable_is_cancelled(cancel))
        return {MailProbeStatus::Cancelled, {}, checked()};

    GObjectPointer<GCancellable> child(g_cancellable_new());
    gulong cancellationHandler = 0;
    if (cancel) {
        cancellationHandler = g_cancellable_connect(
            cancel, G_CALLBACK(cancelChild), g_object_ref(child.get()),
            reinterpret_cast<GDestroyNotify>(g_object_unref));
    }

    std::mutex timerMutex;
    std::condition_variable timerChanged;
    bool done = false;
    std::atomic_bool timedOut = false;
    auto *timerCancel = G_CANCELLABLE(g_object_ref(child.get()));
    std::thread timer([&, timerCancel] {
        std::unique_lock lock(timerMutex);
        if (!timerChanged.wait_for(lock, std::chrono::milliseconds(options_.timeoutMs),
                                   [&] { return done; })) {
            timedOut.store(true, std::memory_order_release);
            g_cancellable_cancel(timerCancel);
        }
        g_object_unref(timerCancel);
    });

    auto outcome = backend_->probe(connection, QByteArrayView(password),
                                   child.get(), options_.timeoutMs);
    {
        std::lock_guard lock(timerMutex);
        done = true;
    }
    timerChanged.notify_one();
    timer.join();
    if (cancel && cancellationHandler)
        g_cancellable_disconnect(cancel, cancellationHandler);

    if (timedOut.load(std::memory_order_acquire))
        outcome = {MailProbeStatus::TimedOut, {}, checked()};
    else if (cancel && g_cancellable_is_cancelled(cancel))
        outcome = {MailProbeStatus::Cancelled, {}, checked()};
    else {
        static const QStringList mechanisms{
            QStringLiteral("PLAIN"), QStringLiteral("LOGIN"), QStringLiteral("PASSWORD")};
        if (outcome.status == MailProbeStatus::Ready
            && !mechanisms.contains(outcome.authenticationMechanism))
            outcome = {MailProbeStatus::ProtocolError, {}, checked()};
        else {
            if (outcome.status != MailProbeStatus::Ready)
                outcome.authenticationMechanism.clear();
            outcome.checkedUtc = checked();
        }
    }
    return outcome;
}

} // namespace HyprShelld::Accounts
