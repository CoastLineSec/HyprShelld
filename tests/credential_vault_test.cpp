#include "accountsd/credential_vault.h"
#include "accountsd/google_crypto.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <atomic>
#include <future>
#include <map>
#include <thread>

#ifdef signals
#pragma push_macro("signals")
#undef signals
#endif
#include <gio/gio.h>
#pragma pop_macro("signals")

using namespace HyprShelld::Accounts;

namespace {
constexpr char servicePath[] = "/org/freedesktop/secrets";
constexpr char collectionPath[] = "/org/freedesktop/secrets/collection/login";
constexpr char otherCollectionPath[] = "/org/freedesktop/secrets/collection/other";
constexpr char sessionPath[] = "/org/freedesktop/secrets/session/test";
constexpr char promptPath[] = "/org/freedesktop/secrets/prompt/test";
constexpr char serviceInterface[] = "org.freedesktop.Secret.Service";
constexpr char collectionInterface[] = "org.freedesktop.Secret.Collection";
constexpr char itemInterface[] = "org.freedesktop.Secret.Item";

const char *introspection = R"XML(<node>
<interface name="org.freedesktop.Secret.Service">
 <method name="OpenSession"><arg type="s" direction="in"/><arg type="v" direction="in"/><arg type="v" direction="out"/><arg type="o" direction="out"/></method>
 <method name="ReadAlias"><arg type="s" direction="in"/><arg type="o" direction="out"/></method>
 <method name="SearchItems"><arg type="a{ss}" direction="in"/><arg type="ao" direction="out"/><arg type="ao" direction="out"/></method>
 <method name="Unlock"><arg type="ao" direction="in"/><arg type="ao" direction="out"/><arg type="o" direction="out"/></method>
 <method name="GetSecrets"><arg type="ao" direction="in"/><arg type="o" direction="in"/><arg type="a{o(oayays)}" direction="out"/></method>
 <property name="Collections" type="ao" access="read"/>
</interface>
<interface name="org.freedesktop.Secret.Collection">
 <method name="CreateItem"><arg type="a{sv}" direction="in"/><arg type="(oayays)" direction="in"/><arg type="b" direction="in"/><arg type="o" direction="out"/><arg type="o" direction="out"/></method>
 <property name="Items" type="ao" access="read"/><property name="Label" type="s" access="read"/>
 <property name="Locked" type="b" access="read"/><property name="Created" type="t" access="read"/><property name="Modified" type="t" access="read"/>
</interface>
<interface name="org.freedesktop.Secret.Item">
 <method name="Delete"><arg type="o" direction="out"/></method>
 <method name="GetSecret"><arg type="o" direction="in"/><arg type="(oayays)" direction="out"/></method>
 <property name="Locked" type="b" access="read"/><property name="Attributes" type="a{ss}" access="read"/>
 <property name="Label" type="s" access="read"/><property name="Created" type="t" access="read"/><property name="Modified" type="t" access="read"/>
</interface>
<interface name="org.freedesktop.Secret.Session"><method name="Close"/></interface>
<interface name="org.freedesktop.Secret.Prompt">
 <method name="Prompt"><arg type="s" direction="in"/></method><method name="Dismiss"/>
 <signal name="Completed"><arg type="b"/><arg type="v"/></signal>
</interface>
</node>)XML";

class FakeSecretService {
public:
    std::atomic_bool locked = false;
    std::atomic_bool otherLocked = false;
    std::atomic_bool dismiss = false;
    std::atomic_bool ephemeralDefault = false;
    std::atomic_bool missingDefault = false;
    std::atomic_bool failWrite = false;
    std::atomic_bool failDelete = false;
    std::atomic_bool malformedSecret = false;
    std::atomic_bool hangUnlock = false;
    std::atomic_int unlockCalls = 0;
    std::atomic_int promptCalls = 0;
    std::atomic_int itemCount = 0;
    std::atomic_bool opaqueAttributes = true;

    explicit FakeSecretService(const QByteArray &address) {
        std::promise<bool> ready;
        auto future = ready.get_future();
        thread_ = std::thread([this, address, &ready] {
            context_ = g_main_context_new();
            g_main_context_push_thread_default(context_);
            GError *error = nullptr;
            connection_ = g_dbus_connection_new_for_address_sync(address.constData(),
                GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
                nullptr, nullptr, &error);
            if (!connection_) {
                if (error) g_error_free(error);
                ready.set_value(false);
                g_main_context_pop_thread_default(context_);
                g_main_context_unref(context_);
                context_ = nullptr;
                return;
            }
            node_ = g_dbus_node_info_new_for_xml(introspection, nullptr);
            registerObject(servicePath, serviceInterface);
            registerObject(collectionPath, collectionInterface);
            registerObject(otherCollectionPath, collectionInterface);
            registerObject(sessionPath, "org.freedesktop.Secret.Session");
            registerObject(promptPath, "org.freedesktop.Secret.Prompt");
            auto *reply = g_dbus_connection_call_sync(connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                "org.freedesktop.DBus", "RequestName", g_variant_new("(su)", "org.freedesktop.secrets", 0U),
                G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, &error);
            loop_ = g_main_loop_new(context_, false);
            ready.set_value(reply != nullptr);
            if (reply) g_variant_unref(reply);
            if (error) g_error_free(error);
            g_main_loop_run(loop_);
            for (auto *call : pending_) {
                g_dbus_method_invocation_return_dbus_error(call, "org.freedesktop.DBus.Error.Failed", "Stopped");
                g_object_unref(call);
            }
            for (const auto registration : registrations_) g_dbus_connection_unregister_object(connection_, registration);
            for (auto &[path, item] : items_) {
                Q_UNUSED(path);
                g_variant_unref(item.attributes);
                g_variant_unref(item.secret);
            }
            g_dbus_node_info_unref(node_);
            g_dbus_connection_close_sync(connection_, nullptr, nullptr);
            g_object_unref(connection_);
            g_main_loop_unref(loop_);
            g_main_context_pop_thread_default(context_);
            g_main_context_unref(context_);
        });
        started = future.get();
    }
    ~FakeSecretService() {
        if (context_) g_main_context_invoke(context_, [](gpointer data) -> gboolean {
            g_main_loop_quit(static_cast<FakeSecretService *>(data)->loop_);
            return G_SOURCE_REMOVE;
        }, this);
        if (thread_.joinable()) thread_.join();
    }
    bool started = false;

private:
    struct Item { GVariant *attributes; GVariant *secret; QByteArray label; guint registration; };
    std::thread thread_;
    GMainContext *context_ = nullptr;
    GMainLoop *loop_ = nullptr;
    GDBusConnection *connection_ = nullptr;
    GDBusNodeInfo *node_ = nullptr;
    std::vector<guint> registrations_;
    std::vector<GDBusMethodInvocation *> pending_;
    std::map<QByteArray, Item> items_;
    int serial_ = 0;

    guint registerObject(const char *path, const char *interface) {
        static const GDBusInterfaceVTable vtable {
            [](GDBusConnection *, const gchar *, const gchar *path, const gchar *interface, const gchar *method,
               GVariant *parameters, GDBusMethodInvocation *call, gpointer data) {
                static_cast<FakeSecretService *>(data)->method(path, interface, method, parameters, call);
            },
            [](GDBusConnection *, const gchar *, const gchar *path, const gchar *interface, const gchar *property,
               GError **, gpointer data) -> GVariant * {
                return static_cast<FakeSecretService *>(data)->property(path, interface, property);
            }, nullptr, {nullptr}
        };
        const guint result = g_dbus_connection_register_object(connection_, path,
            g_dbus_node_info_lookup_interface(node_, interface), &vtable, this, nullptr, nullptr);
        registrations_.push_back(result);
        return result;
    }
    static GVariant *paths(const std::vector<QByteArray> &values) {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("ao"));
        for (const auto &value : values) g_variant_builder_add(&builder, "o", value.constData());
        return g_variant_builder_end(&builder);
    }
    std::vector<QByteArray> matching(GVariant *attributes) {
        std::vector<QByteArray> result;
        for (const auto &[path, item] : items_) {
            bool match = true;
            GVariantIter iter;
            g_variant_iter_init(&iter, attributes);
            const gchar *key = nullptr, *value = nullptr;
            while (g_variant_iter_loop(&iter, "{&s&s}", &key, &value)) {
                const gchar *candidate = nullptr;
                if (!g_variant_lookup(item.attributes, key, "&s", &candidate) || g_strcmp0(candidate, value) != 0) match = false;
            }
            if (match) result.push_back(path);
        }
        return result;
    }
    GVariant *property(const QByteArray &path, const QByteArray &interface, const QByteArray &name) {
        if (name == "Locked") return g_variant_new_boolean(path == otherCollectionPath ? otherLocked.load() : locked.load());
        if (name == "Created" || name == "Modified") return g_variant_new_uint64(1);
        if (interface == serviceInterface && name == "Collections") return paths({collectionPath, otherCollectionPath});
        if (interface == collectionInterface) {
            if (name == "Label") return g_variant_new_string("Isolated test vault");
            if (name == "Items") {
                std::vector<QByteArray> all;
                for (const auto &[itemPath, item] : items_) { Q_UNUSED(item); all.push_back(itemPath); }
                return paths(all);
            }
        }
        if (interface == itemInterface && items_.contains(path)) {
            const auto &item = items_.at(path);
            if (name == "Attributes") return g_variant_ref(item.attributes);
            if (name == "Label") return g_variant_new_string(item.label.constData());
        }
        return nullptr;
    }
    GVariant *secret(const Item &item) {
        if (!malformedSecret) return item.secret;
        const QByteArray invalid("not-json");
        return g_variant_new("(o@ay@ays)", sessionPath,
            g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, nullptr, 0, 1),
            g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, invalid.constData(), invalid.size(), 1), "application/json");
    }
    void method(const QByteArray &path, const QByteArray &interface, const QByteArray &name,
                GVariant *parameters, GDBusMethodInvocation *call) {
        if (interface == serviceInterface) {
            if (name == "OpenSession") {
                const gchar *algorithm = nullptr;
                GVariant *input = nullptr;
                g_variant_get(parameters, "(&s@v)", &algorithm, &input);
                g_variant_unref(input);
                if (g_strcmp0(algorithm, "plain") != 0) {
                    g_dbus_method_invocation_return_dbus_error(call, "org.freedesktop.DBus.Error.NotSupported", "Test transport");
                } else g_dbus_method_invocation_return_value(call, g_variant_new("(vo)", g_variant_new_string(""), sessionPath));
                return;
            }
            if (name == "ReadAlias") {
                const gchar *alias = nullptr;
                g_variant_get(parameters, "(&s)", &alias);
                const bool requestedDefault = g_strcmp0(alias, "default") == 0;
                const char *answer = requestedDefault ? (missingDefault ? "/" : collectionPath)
                    : ephemeralDefault ? collectionPath : "/org/freedesktop/secrets/collection/session";
                g_dbus_method_invocation_return_value(call, g_variant_new("(o)", answer));
                return;
            }
            if (name == "SearchItems") {
                auto *attributes = g_variant_get_child_value(parameters, 0);
                const auto matches = matching(attributes);
                g_variant_unref(attributes);
                g_dbus_method_invocation_return_value(call, g_variant_new("(@ao@ao)",
                    paths(locked ? std::vector<QByteArray>{} : matches), paths(locked ? matches : std::vector<QByteArray>{})));
                return;
            }
            if (name == "Unlock") {
                ++unlockCalls;
                if (hangUnlock) { pending_.push_back(G_DBUS_METHOD_INVOCATION(g_object_ref(call))); return; }
                auto *requested = g_variant_get_child_value(parameters, 0);
                if (dismiss) {
                    g_variant_unref(requested);
                    g_dbus_method_invocation_return_value(call, g_variant_new("(@aoo)", paths({}), promptPath));
                } else {
                    locked = false;
                    g_dbus_method_invocation_return_value(call, g_variant_new("(@aoo)", requested, "/"));
                    g_variant_unref(requested);
                }
                return;
            }
            if (name == "GetSecrets") {
                auto *requested = g_variant_get_child_value(parameters, 0);
                GVariantBuilder builder;
                g_variant_builder_init(&builder, G_VARIANT_TYPE("a{o(oayays)}"));
                GVariantIter iter;
                g_variant_iter_init(&iter, requested);
                const gchar *itemPath = nullptr;
                while (g_variant_iter_loop(&iter, "&o", &itemPath)) {
                    if (!locked && items_.contains(itemPath))
                        g_variant_builder_add(&builder, "{o@(oayays)}", itemPath, secret(items_.at(itemPath)));
                }
                g_variant_unref(requested);
                g_dbus_method_invocation_return_value(call, g_variant_new("(a{o(oayays)})", &builder));
                return;
            }
        }
        if (interface == collectionInterface && name == "CreateItem") {
            if (failWrite || locked) {
                g_dbus_method_invocation_return_dbus_error(call,
                    locked ? "org.freedesktop.Secret.Error.IsLocked" : "org.freedesktop.DBus.Error.Failed", "Rejected");
                return;
            }
            GVariant *properties = nullptr, *value = nullptr;
            gboolean replace = false;
            g_variant_get(parameters, "(@a{sv}@(oayays)b)", &properties, &value, &replace);
            auto *attributes = g_variant_lookup_value(properties, "org.freedesktop.Secret.Item.Attributes", G_VARIANT_TYPE("a{ss}"));
            const gchar *label = nullptr;
            g_variant_lookup(properties, "org.freedesktop.Secret.Item.Label", "&s", &label);
            const gchar *account = nullptr, *generation = nullptr, *schemaName = nullptr;
            g_variant_lookup(attributes, "account", "&s", &account);
            g_variant_lookup(attributes, "generation", "&s", &generation);
            g_variant_lookup(attributes, "xdg:schema", "&s", &schemaName);
            opaqueAttributes = opaqueAttributes && g_variant_n_children(attributes) == 3
                && validAccountId(QString::fromUtf8(account)) && validAccountId(QString::fromUtf8(generation))
                && g_strcmp0(schemaName, "org.hyprshelld.AccountCredential1") == 0
                && g_strcmp0(label, "HyprShelld account") == 0;
            const auto matches = matching(attributes);
            QByteArray itemPath;
            guint registration = 0;
            if (replace && !matches.empty()) {
                itemPath = matches.front();
                auto &existing = items_.at(itemPath);
                registration = existing.registration;
                g_variant_unref(existing.attributes);
                g_variant_unref(existing.secret);
            } else {
                itemPath = QByteArray(collectionPath) + "/item" + QByteArray::number(++serial_);
                registration = registerObject(itemPath.constData(), itemInterface);
            }
            items_.insert_or_assign(itemPath, Item {attributes, value, QByteArray(label), registration});
            itemCount = static_cast<int>(items_.size());
            g_variant_unref(properties);
            g_dbus_method_invocation_return_value(call, g_variant_new("(oo)", itemPath.constData(), "/"));
            return;
        }
        if (interface == itemInterface && items_.contains(path)) {
            if (name == "GetSecret") {
                if (locked) g_dbus_method_invocation_return_dbus_error(call, "org.freedesktop.Secret.Error.IsLocked", "Locked");
                else g_dbus_method_invocation_return_value(call, g_variant_new("(@(oayays))", secret(items_.at(path))));
                return;
            }
            if (name == "Delete") {
                if (failDelete || locked) {
                    g_dbus_method_invocation_return_dbus_error(call,
                        locked ? "org.freedesktop.Secret.Error.IsLocked" : "org.freedesktop.DBus.Error.Failed", "Rejected");
                } else {
                    const auto &item = items_.at(path);
                    g_variant_unref(item.attributes);
                    g_variant_unref(item.secret);
                    g_dbus_connection_unregister_object(connection_, item.registration);
                    std::erase(registrations_, item.registration);
                    items_.erase(path);
                    itemCount = static_cast<int>(items_.size());
                    g_dbus_method_invocation_return_value(call, g_variant_new("(o)", "/"));
                }
                return;
            }
        }
        if (interface == "org.freedesktop.Secret.Prompt") {
            if (name == "Prompt") {
                ++promptCalls;
                g_dbus_method_invocation_return_value(call, nullptr);
                g_dbus_connection_emit_signal(connection_, g_dbus_method_invocation_get_sender(call), promptPath,
                    "org.freedesktop.Secret.Prompt", "Completed", g_variant_new("(bv)", true, paths({})), nullptr);
                return;
            }
        }
        if (name == "Close" || name == "Dismiss") { g_dbus_method_invocation_return_value(call, nullptr); return; }
        g_dbus_method_invocation_return_dbus_error(call, "org.freedesktop.DBus.Error.UnknownMethod", "Unsupported");
    }
};
}

class CredentialVaultTest final : public QObject {
    Q_OBJECT
    QTemporaryDir directory_;
    QProcess bus_;
    std::unique_ptr<FakeSecretService> service_;
    QByteArray previousBus_;
    bool hadBus_ = false;
    static CredentialReference reference() {
        return {QUuid::createUuid().toString(QUuid::WithoutBraces), QUuid::createUuid().toString(QUuid::WithoutBraces)};
    }
private slots:
    void microsoftBundleRetainsOnlyRenewalAndIdentityBinding() {
        Credential credential;
        credential.providerId = "microsoft";
        credential.refreshToken = "sentinel-microsoft-refresh";
        credential.oidcNonce = QString(43, u'n');
        credential.issuer = "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0";
        const auto bytes = serializeCredential(credential);
        QVERIFY(!bytes.isEmpty());
        QCOMPARE(parseCredential(bytes).credential, credential);
        const auto ref = reference();
        SecretServiceVault vault;
        QCOMPARE(vault.write(ref, credential, true, nullptr), VaultStatus::Ready);
        SecretServiceVault restarted;
        QCOMPARE(restarted.read(ref, false, nullptr).credential, credential);
        QVERIFY(service_->opaqueAttributes);
        credential.refreshToken = "rotated-microsoft-refresh";
        QCOMPARE(restarted.write(ref, credential, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        QCOMPARE(vault.removeAccount(ref.accountId, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::NotFound);
        auto invalid = credential; invalid.dpopKey = "google-field";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.nonce = "google-field";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.password = "password";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.issuer = "https://login.microsoftonline.com/common/v2.0";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.oidcNonce.clear();
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.refreshToken.append('\n');
        QVERIFY(serializeCredential(invalid).isEmpty());
        auto object = QJsonDocument::fromJson(bytes).object();
        object["provider"] = "google";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object["provider"] = "microsoft"; object["accessToken"] = "not-retained";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
    }
    void initTestCase() {
        QVERIFY(directory_.isValid());
        hadBus_ = qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS");
        previousBus_ = qgetenv("DBUS_SESSION_BUS_ADDRESS");
        const auto configPath = directory_.filePath(QStringLiteral("bus.conf"));
        QFile config(configPath);
        QVERIFY(config.open(QIODevice::WriteOnly));
        const auto configBytes = QByteArray("<busconfig><type>session</type><listen>unix:tmpdir=")
            + directory_.path().toUtf8() + "</listen><policy context=\"default\"><allow send_destination=\"*\"/>"
              "<allow receive_sender=\"*\"/><allow own=\"*\"/></policy></busconfig>";
        QCOMPARE(config.write(configBytes), configBytes.size());
        config.close();
        bus_.start(QStringLiteral("dbus-daemon"), {QStringLiteral("--nofork"), QStringLiteral("--nopidfile"),
            QStringLiteral("--print-address=1"), QStringLiteral("--config-file=") + configPath});
        QVERIFY(bus_.waitForStarted());
        QVERIFY(bus_.waitForReadyRead());
        const auto address = bus_.readLine().trimmed();
        QVERIFY(address.startsWith("unix:"));
        qputenv("DBUS_SESSION_BUS_ADDRESS", address);
        SecretServiceVault vault;
        QCOMPARE(vault.ensureReady(false, nullptr), VaultStatus::Unavailable);
        service_ = std::make_unique<FakeSecretService>(address);
        QVERIFY(service_->started);
    }
    void cleanupTestCase() {
        service_.reset();
        bus_.terminate();
        if (!bus_.waitForFinished(3000)) { bus_.kill(); bus_.waitForFinished(1000); }
        if (hadBus_) qputenv("DBUS_SESSION_BUS_ADDRESS", previousBus_); else qunsetenv("DBUS_SESSION_BUS_ADDRESS");
    }
    void init() {
        QVERIFY(service_);
        service_->locked = false;
        service_->otherLocked = false;
        service_->dismiss = false;
        service_->ephemeralDefault = false;
        service_->missingDefault = false;
        service_->failWrite = false;
        service_->failDelete = false;
        service_->malformedSecret = false;
        service_->hangUnlock = false;
    }
    void roundTripOpaqueAttributesAndIndependentClients() {
        const auto ref = reference();
        const Credential original {QStringLiteral("synthetic@example.test"), QByteArray("sentinel-app-password")};
        SecretServiceVault vault;
        QCOMPARE(vault.ensureReady(false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.write(ref, original, true, nullptr), VaultStatus::Ready);
        QVERIFY(service_->opaqueAttributes);
        SecretServiceVault restored;
        QCOMPARE(restored.read(ref, false, nullptr).status, VaultStatus::Ready);
        QCOMPARE(restored.read(ref, false, nullptr).credential, original);
        auto changed = original; changed.password = "replacement-sentinel";
        QCOMPARE(restored.write(ref, changed, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).credential, changed);
        QCOMPARE(vault.remove(ref, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.remove(ref, true, nullptr), VaultStatus::Ready);
    }
    void googleBundleRoundTripsThroughSecretServiceOnly() {
        Credential credential;
        credential.providerId = "google";
        credential.refreshToken = "sentinel-google-refresh";
        credential.dpopKey = HyprShelld::GoogleCrypto::generateDpopPrivateKey();
        credential.nonce = "provider-dpop-nonce";
        credential.oidcNonce = QString::fromLatin1(HyprShelld::GoogleCrypto::randomUrlToken());
        credential.issuer = "https://accounts.google.com";
        QVERIFY(!credential.dpopKey.isEmpty());
        const auto bytes = serializeCredential(credential);
        QVERIFY(!bytes.isEmpty());
        QCOMPARE(parseCredential(bytes).status, VaultStatus::Ready);
        QCOMPARE(parseCredential(bytes).credential, credential);
        const auto ref = reference();
        SecretServiceVault vault;
        QCOMPARE(vault.write(ref, credential, true, nullptr), VaultStatus::Ready);
        SecretServiceVault restarted;
        QCOMPARE(restarted.read(ref, false, nullptr).credential, credential);
        QVERIFY(service_->opaqueAttributes);
        credential.refreshToken = "rotated-google-refresh";
        QCOMPARE(restarted.write(ref, credential, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        QCOMPARE(vault.remove(ref, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::NotFound);
    }
    void typedCredentialEnvelopeRejectsConfusionAndMalformedSecrets() {
        const Credential nextcloud{"login", "app-password"};
        QCOMPARE(parseCredential(serializeCredential(nextcloud)).credential, nextcloud);
        Credential google;
        google.providerId = "google";
        google.refreshToken = "refresh";
        google.dpopKey = HyprShelld::GoogleCrypto::generateDpopPrivateKey();
        google.oidcNonce = QString::fromLatin1(HyprShelld::GoogleCrypto::randomUrlToken());
        google.issuer = "accounts.google.com";
        const auto bytes = serializeCredential(google);
        QVERIFY(!bytes.isEmpty());
        auto invalid = google; invalid.password = "not-an-oauth-field";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = google; invalid.dpopKey = "broken-key";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = google; invalid.refreshToken.append('\n');
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = google; invalid.oidcNonce.clear();
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = google; invalid.issuer = "https://attacker.example";
        QVERIFY(serializeCredential(invalid).isEmpty());
        auto object = QJsonDocument::fromJson(bytes).object();
        object["unexpected"] = "secret";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object.remove("unexpected"); object["dpopKey"] = "!!!!";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        QCOMPARE(parseCredential("{\"version\":2,\"version\":1}").status, VaultStatus::Invalid);
        QCOMPARE(parseCredential(QByteArray(32769, ' ')).status, VaultStatus::Invalid);
    }
    void fastmailBundleIsDistinctAndRetainedOnlyInVault() {
        Credential credential;
        credential.providerId = "fastmail";
        credential.refreshToken = "fastmail-refresh-sentinel";
        credential.issuer = "https://api.fastmail.com";
        const auto bytes = serializeCredential(credential);
        QVERIFY(!bytes.isEmpty());
        QCOMPARE(parseCredential(bytes).credential, credential);
        auto invalid = credential; invalid.oidcNonce = "not-oidc";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.dpopKey = "not-dpop";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.password = "not-password";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.refreshToken.append('\n');
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.issuer = "https://api.fastmail.com.evil.test";
        QVERIFY(serializeCredential(invalid).isEmpty());
        auto object = QJsonDocument::fromJson(bytes).object();
        object["provider"] = "google";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object = QJsonDocument::fromJson(bytes).object(); object["password"] = "confused";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        SecretServiceVault vault;
        const auto ref = reference();
        QCOMPARE(vault.write(ref, credential, false, nullptr), VaultStatus::Ready);
        SecretServiceVault restored;
        QCOMPARE(restored.read(ref, false, nullptr).credential, credential);
        credential.refreshToken = "fastmail-rotated-sentinel";
        QCOMPARE(restored.write(ref, credential, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        QVERIFY(service_->opaqueAttributes);
        QCOMPARE(vault.removeAccount(ref.accountId, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::NotFound);
    }
    void dropboxEnvelopeBindsPublicClientAndStableIdentity() {
        Credential credential;
        credential.providerId = "dropbox";
        credential.clientId = "synthetic-public-app-key";
        credential.identity = "dbid:SyntheticAccountId0123456789012345";
        credential.refreshToken = "dropbox-refresh-sentinel";
        credential.issuer = "https://api.dropboxapi.com";
        const auto bytes = serializeCredential(credential);
        QVERIFY(!bytes.isEmpty());
        QCOMPARE(parseCredential(bytes).status, VaultStatus::Ready);
        QCOMPARE(parseCredential(bytes).credential, credential);
        auto invalid = credential; invalid.clientId.clear();
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.clientId = "client secret with spaces";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.identity = "other-account";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.refreshToken.append('\n');
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.issuer = "https://api.dropboxapi.com.evil.test";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.password = "confused";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.dpopKey = "confused";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.authorities = {"https://api.dropboxapi.com"};
        QVERIFY(serializeCredential(invalid).isEmpty());
        auto object = QJsonDocument::fromJson(bytes).object();
        object["provider"] = "fastmail";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object = QJsonDocument::fromJson(bytes).object(); object["accessToken"] = "not-stored";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object = QJsonDocument::fromJson(bytes).object(); object.remove("identity");
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object = QJsonDocument::fromJson(bytes).object(); object["clientId"] = "";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        SecretServiceVault vault;
        const auto ref = reference();
        QCOMPARE(vault.write(ref, credential, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        QVERIFY(service_->opaqueAttributes);
        QCOMPARE(vault.removeAccount(ref.accountId, false, nullptr), VaultStatus::Ready);
    }
    void iCloudDriveCredentialsAreStrictlySplitByPurpose() {
        Credential sessionOnly;
        sessionOnly.providerId = "icloud-drive-session";
        sessionOnly.loginName = QStringLiteral("person@example.test");
        sessionOnly.sessionState = QByteArrayLiteral(
            "[hsd-icloud]\ntype = iclouddrive\ntrust_token = opaque-session-sentinel\n");
        sessionOnly.rootBinding = QString(64, u'a');
        const auto bytes = serializeCredential(sessionOnly);
        QVERIFY(!bytes.isEmpty());
        const auto object = QJsonDocument::fromJson(bytes).object();
        QCOMPARE(object.size(), 5);
        QCOMPARE(object.value(QStringLiteral("version")).toInt(), 9);
        QCOMPARE(object.value(QStringLiteral("provider")).toString(),
                 QStringLiteral("icloud-drive-session"));
        QVERIFY(!object.contains(QStringLiteral("passwordBase64")));
        QVERIFY(!bytes.contains("opaque-session-sentinel"));
        QCOMPARE(parseCredential(bytes).status, VaultStatus::Ready);
        QCOMPARE(parseCredential(bytes).credential, sessionOnly);

        SecretServiceVault vault;
        const auto sessionReference = reference();
        QCOMPARE(vault.write(sessionReference, sessionOnly, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(sessionReference, false, nullptr).credential, sessionOnly);
        QVERIFY(service_->opaqueAttributes);

        Credential retained;
        retained.providerId = QStringLiteral("icloud-drive-reconnect-password");
        retained.loginName = sessionOnly.loginName;
        retained.password = "primary-password-sentinel";
        retained.rootBinding = sessionOnly.rootBinding;
        const auto retainedBytes = serializeCredential(retained);
        QVERIFY(!retainedBytes.isEmpty());
        const auto retainedObject = QJsonDocument::fromJson(retainedBytes).object();
        QCOMPARE(retainedObject.size(), 5);
        QVERIFY(!retainedObject.contains(QStringLiteral("sessionStateBase64")));
        QCOMPARE(parseCredential(retainedBytes).credential, retained);
        const auto retainedReference = reference();
        QCOMPARE(vault.write(retainedReference, retained, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(retainedReference, false, nullptr).credential, retained);

        auto invalid = sessionOnly; invalid.password = "not-session-only";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = retained; invalid.password.clear();
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = retained; invalid.password = QByteArray(1025, 'x');
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = retained; invalid.sessionState = "provider-confusion";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.sessionState.clear();
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.sessionState = QByteArray(16385, 'x');
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.sessionState += "password = obscured-secret\n";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.sessionState += "_auth_session = secret\n";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.rootBinding = QStringLiteral("https://www.icloud.com/drive");
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.rootBinding = QStringLiteral("root/child");
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.rootBinding = QStringLiteral("root child");
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.refreshToken = "provider-confusion";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.clientId = QStringLiteral("provider-confusion");
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = sessionOnly; invalid.authorities = {QStringLiteral("https://www.icloud.com")};
        QVERIFY(serializeCredential(invalid).isEmpty());

        auto malformed = object;
        malformed[QStringLiteral("sessionStateBase64")] = QStringLiteral("!!!!");
        QCOMPARE(parseCredential(QJsonDocument(malformed).toJson()).status,
                 VaultStatus::Invalid);
        malformed = retainedObject;
        malformed[QStringLiteral("passwordBase64")] = QStringLiteral("A");
        QCOMPARE(parseCredential(QJsonDocument(malformed).toJson()).status,
                 VaultStatus::Invalid);
        malformed = object;
        malformed[QStringLiteral("accessToken")] = QStringLiteral("not-retained");
        QCOMPARE(parseCredential(QJsonDocument(malformed).toJson()).status,
                 VaultStatus::Invalid);
        malformed = object;
        malformed[QStringLiteral("provider")] = QStringLiteral("icloud-drive-reconnect-password");
        QCOMPARE(parseCredential(QJsonDocument(malformed).toJson()).status,
                 VaultStatus::Invalid);
        malformed = retainedObject;
        malformed[QStringLiteral("provider")] = QStringLiteral("icloud-drive-session");
        QCOMPARE(parseCredential(QJsonDocument(malformed).toJson()).status,
                 VaultStatus::Invalid);

        const QByteArray combined = R"({"version":9,"provider":"icloud-drive","loginName":"person@example.test","passwordBase64":"c2VjcmV0","sessionStateBase64":"c2Vzc2lvbg==","rootBinding":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","retentionMode":"primary-password-retained"})";
        QCOMPARE(parseCredential(combined).status, VaultStatus::Invalid);

        const Credential legacy{QStringLiteral("legacy"), QByteArray("legacy-password")};
        const auto parsedLegacy = parseCredential(serializeCredential(legacy));
        QCOMPARE(parsedLegacy.status, VaultStatus::Ready);
        QVERIFY(parsedLegacy.credential.sessionState.isEmpty());
        QVERIFY(parsedLegacy.credential.rootBinding.isEmpty());
        QCOMPARE(vault.removeAccount(sessionReference.accountId, false, nullptr),
                 VaultStatus::Ready);
        QCOMPARE(vault.removeAccount(retainedReference.accountId, false, nullptr),
                 VaultStatus::Ready);
    }
    void caldavEnvelopeHasCanonicalEndpointAndNoOAuthFields() {
        Credential credential{"calendar-user@example.test", "app-password-sentinel"};
        credential.providerId = "caldav";
        credential.issuer = "https://dav.example.test/account";
        const auto bytes = serializeCredential(credential);
        QVERIFY(!bytes.isEmpty());
        QCOMPARE(parseCredential(bytes).status, VaultStatus::Ready);
        QCOMPARE(parseCredential(bytes).credential, credential);
        for (const auto &issuer : {"http://dav.example.test", "https://user:password@dav.example.test",
                "https://dav.example.test/?secret=x", "https://dav.example.test/#fragment",
                "https://dav.example.test/account/", "https://dav.example.test/a/../account"}) {
            auto invalid = credential; invalid.issuer = QString::fromLatin1(issuer);
            QVERIFY(serializeCredential(invalid).isEmpty());
        }
        auto invalid = credential; invalid.refreshToken = "refresh";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.dpopKey = "key";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.nonce = "nonce";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.oidcNonce = "nonce";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.loginName = "bad:user";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.loginName.append(u'\n');
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.password.clear();
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.password = QByteArray(16385, 'x');
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.password = QByteArray(4097, 'x');
        QVERIFY(serializeCredential(invalid).isEmpty());
        for (const auto character : {QChar(0), QChar(0x1b), QChar(0x202e), QChar(0x2028), QChar(0x2029)}) {
            invalid = credential; invalid.loginName += character;
            QVERIFY(serializeCredential(invalid).isEmpty());
            invalid = credential; invalid.password += QString(character).toUtf8();
            QVERIFY(serializeCredential(invalid).isEmpty());
        }
        for (const auto &password : {QByteArray::fromHex("c328"), QByteArray::fromHex("eda080"),
                QByteArray::fromHex("f4908080"), QByteArray("   ")}) {
            invalid = credential; invalid.password = password;
            QVERIFY(serializeCredential(invalid).isEmpty());
            auto malformed = QJsonDocument::fromJson(bytes).object();
            malformed["passwordBase64"] = QString::fromLatin1(password.toBase64());
            QCOMPARE(parseCredential(QJsonDocument(malformed).toJson()).status, VaultStatus::Invalid);
        }
        auto multibyte = credential;
        multibyte.loginName = QString(1024, QChar(0x03c0));
        multibyte.password = QString(4096, QChar(0x03c0)).toUtf8();
        QCOMPARE(parseCredential(serializeCredential(multibyte)).credential, multibyte);
        invalid = multibyte; invalid.loginName += QChar(0x03c0);
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = multibyte; invalid.password += QString(QChar(0x03c0)).toUtf8();
        QVERIFY(serializeCredential(invalid).isEmpty());
        auto object = QJsonDocument::fromJson(bytes).object(); object["provider"] = "nextcloud";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object = QJsonDocument::fromJson(bytes).object(); object["accessToken"] = "must-not-retain";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object = QJsonDocument::fromJson(bytes).object(); object["passwordBase64"] = "!!!!";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object = QJsonDocument::fromJson(bytes).object(); object.remove("issuer");
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
    }
    void mailPasswordEnvelopeBindsExactTransportAuthorities() {
        Credential credential{"mail-user@example.test", "mail-app-password-sentinel"};
        credential.providerId = "mail-password";
        credential.authorities = {"imaps://imap.example.test:993", "smtp+starttls://smtp.example.test:587"};
        const auto bytes = serializeCredential(credential);
        QVERIFY(!bytes.isEmpty());
        QCOMPARE(parseCredential(bytes).credential, credential);
        const auto ref = reference();
        SecretServiceVault vault;
        QCOMPARE(vault.write(ref, credential, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        QVERIFY(service_->opaqueAttributes);

        for (const auto &authority : {QStringLiteral("imap://imap.example.test:143"),
                 QStringLiteral("imaps://imap.example.test"),
                 QStringLiteral("imaps://user@imap.example.test:993"),
                 QStringLiteral("imaps://imap.example.test:993/path"),
                 QStringLiteral("imaps://IMAP.example.test:993"),
                 QStringLiteral("smtp+starttls://smtp.example.test:0")}) {
            auto invalid = credential;
            invalid.authorities = {authority};
            QVERIFY2(serializeCredential(invalid).isEmpty(), qPrintable(authority));
        }
        auto invalid = credential; invalid.authorities.clear();
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.authorities.append(credential.authorities.constFirst());
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.issuer = "https://mail.example.test/";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.refreshToken = "confused";
        QVERIFY(serializeCredential(invalid).isEmpty());
        auto object = QJsonDocument::fromJson(bytes).object();
        object["provider"] = "webdav-password";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        object = QJsonDocument::fromJson(bytes).object();
        object["authorities"] = QJsonArray::fromStringList(
            {"imaps://imap.example.test:993", "imaps://imap.example.test:993"});
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        QCOMPARE(vault.removeAccount(ref.accountId, false, nullptr), VaultStatus::Ready);
    }
    void webDavPasswordEnvelopeBindsExactCanonicalRoot() {
        Credential credential{"files-user@example.test", "webdav-app-password-sentinel"};
        credential.providerId = "webdav-password";
        credential.issuer = "https://files.example.test/dav/root/";
        const auto bytes = serializeCredential(credential);
        QVERIFY(!bytes.isEmpty());
        QCOMPARE(parseCredential(bytes).credential, credential);
        const auto ref = reference();
        SecretServiceVault vault;
        QCOMPARE(vault.write(ref, credential, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        QVERIFY(service_->opaqueAttributes);

        for (const auto &issuer : {QStringLiteral("http://files.example.test/dav/root/"),
                 QStringLiteral("https://user@files.example.test/dav/root/"),
                 QStringLiteral("https://files.example.test/dav/root"),
                 QStringLiteral("https://files.example.test/dav/root/?token=secret"),
                 QStringLiteral("https://FILES.example.test/dav/root/")}) {
            auto invalid = credential; invalid.issuer = issuer;
            QVERIFY2(serializeCredential(invalid).isEmpty(), qPrintable(issuer));
        }
        auto invalid = credential; invalid.authorities = {"imaps://imap.example.test:993"};
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.refreshToken = "confused";
        QVERIFY(serializeCredential(invalid).isEmpty());
        invalid = credential; invalid.loginName = "bad:user";
        QVERIFY(serializeCredential(invalid).isEmpty());
        auto object = QJsonDocument::fromJson(bytes).object();
        object["provider"] = "mail-password";
        QCOMPARE(parseCredential(QJsonDocument(object).toJson()).status, VaultStatus::Invalid);
        QCOMPARE(vault.removeAccount(ref.accountId, false, nullptr), VaultStatus::Ready);
    }
    void calendarGrantCoexistsWithPrimaryAndScopedCleanup() {
        SecretServiceVault vault;
        const auto primary = reference();
        const CredentialReference calendar{primary.accountId, reference().generation};
        const CredentialReference replacement{primary.accountId, reference().generation};
        const auto foreign = reference();
        Credential identity;
        identity.providerId = "fastmail";
        identity.refreshToken = "identity-only-sentinel";
        identity.issuer = "https://api.fastmail.com";
        Credential grant{"calendar-user@example.test", "calendar-app-password-sentinel"};
        grant.providerId = "caldav";
        grant.issuer = "https://caldav.fastmail.com";
        QCOMPARE(vault.write(primary, identity, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.write(calendar, grant, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.write(foreign, grant, false, nullptr), VaultStatus::Ready);
        SecretServiceVault restarted;
        QCOMPARE(restarted.read(primary, false, nullptr).credential, identity);
        QCOMPARE(restarted.read(calendar, false, nullptr).credential, grant);
        service_->locked = true;
        const auto prompts = service_->promptCalls.load();
        QCOMPARE(restarted.read(calendar, false, nullptr).status, VaultStatus::Locked);
        QCOMPARE(restarted.remove(calendar, false, nullptr), VaultStatus::Locked);
        QCOMPARE(service_->promptCalls.load(), prompts);
        service_->locked = false;
        auto changed = grant; changed.password = "replacement-calendar-password";
        QCOMPARE(restarted.write(replacement, changed, false, nullptr), VaultStatus::Ready);
        QCOMPARE(restarted.read(calendar, false, nullptr).credential, grant);
        QCOMPARE(restarted.remove(calendar, false, nullptr), VaultStatus::Ready);
        QCOMPARE(restarted.read(primary, false, nullptr).credential, identity);
        QCOMPARE(restarted.read(replacement, false, nullptr).credential, changed);
        QVERIFY(service_->opaqueAttributes);
        QCOMPARE(restarted.removeAccount(primary.accountId, false, nullptr), VaultStatus::Ready);
        QCOMPARE(restarted.read(primary, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(restarted.read(calendar, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(restarted.read(replacement, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(restarted.read(foreign, false, nullptr).credential, grant);
        QCOMPARE(restarted.removeAccount(foreign.accountId, false, nullptr), VaultStatus::Ready);
    }
    void lockedVaultNeverPromptsWithoutExplicitPermission() {
        SecretServiceVault vault;
        service_->locked = true;
        const auto before = service_->unlockCalls.load();
        QCOMPARE(vault.ensureReady(false, nullptr), VaultStatus::Locked);
        QCOMPARE(vault.write(reference(), {QStringLiteral("name"), "password"}, false, nullptr), VaultStatus::Locked);
        QCOMPARE(service_->unlockCalls.load(), before);
        QCOMPARE(vault.ensureReady(true, nullptr), VaultStatus::Ready);
        QCOMPARE(service_->unlockCalls.load(), before + 1);
    }
    void dismissedPromptIsCancellation() {
        service_->locked = true;
        service_->dismiss = true;
        SecretServiceVault vault;
        const auto before = service_->promptCalls.load();
        QCOMPARE(vault.ensureReady(true, nullptr), VaultStatus::Cancelled);
        QCOMPARE(service_->promptCalls.load(), before + 1);
    }
    void missingOrEphemeralCollectionIsNotRetention() {
        SecretServiceVault vault;
        service_->missingDefault = true;
        QCOMPARE(vault.ensureReady(true, nullptr), VaultStatus::Unavailable);
        service_->missingDefault = false;
        service_->ephemeralDefault = true;
        QCOMPARE(vault.ensureReady(true, nullptr), VaultStatus::Unavailable);
        QCOMPARE(vault.write(reference(), {QStringLiteral("name"), "password"}, true, nullptr), VaultStatus::Unavailable);
    }
    void accountScopedCleanupPreservesOtherAccounts() {
        SecretServiceVault vault;
        auto first = reference();
        auto staged = first; staged.generation = reference().generation;
        const auto other = reference();
        const Credential credential {QStringLiteral("user"), "secret"};
        QCOMPARE(vault.write(first, credential, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.write(staged, credential, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.write(other, credential, true, nullptr), VaultStatus::Ready);
        service_->locked = true;
        const auto before = service_->unlockCalls.load();
        QCOMPARE(vault.removeAccount(first.accountId, false, nullptr), VaultStatus::Locked);
        QCOMPARE(service_->unlockCalls.load(), before);
        service_->locked = false;
        QCOMPARE(vault.removeAccount(first.accountId, true, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(first, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(staged, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(other, false, nullptr).credential, credential);
        QCOMPARE(vault.removeAccount(other.accountId, true, nullptr), VaultStatus::Ready);
    }
    void failureAndMalformedSecretDoNotClaimSuccess() {
        SecretServiceVault vault;
        const auto ref = reference();
        const Credential credential {QStringLiteral("user"), "secret"};
        service_->failWrite = true;
        QCOMPARE(vault.write(ref, credential, true, nullptr), VaultStatus::Failed);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::NotFound);
        service_->failWrite = false;
        QCOMPARE(vault.write(ref, credential, true, nullptr), VaultStatus::Ready);
        service_->malformedSecret = true;
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::Invalid);
        service_->malformedSecret = false;
        service_->failDelete = true;
        QCOMPARE(vault.remove(ref, true, nullptr), VaultStatus::Failed);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        service_->failDelete = false;
        QCOMPARE(vault.remove(ref, true, nullptr), VaultStatus::Ready);
    }
    void hiddenOlderCollectionDoesNotImplyMissingOrRemoved() {
        SecretServiceVault vault;
        const auto ref = reference();
        const Credential credential {QStringLiteral("user"), "secret"};
        QCOMPARE(vault.write(ref, credential, true, nullptr), VaultStatus::Ready);
        service_->otherLocked = true;
        const auto before = service_->unlockCalls.load();
        QCOMPARE(vault.read(reference(), true, nullptr).status, VaultStatus::Locked);
        QCOMPARE(vault.removeAccount(ref.accountId, true, nullptr), VaultStatus::Locked);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        QCOMPARE(service_->unlockCalls.load(), before);
        service_->otherLocked = false;
        QCOMPARE(vault.removeAccount(ref.accountId, true, nullptr), VaultStatus::Ready);
    }
    void invalidInputAndCancellationNeverReachVault() {
        SecretServiceVault vault;
        QCOMPARE(vault.write({}, {QStringLiteral("name"), "password"}, true, nullptr), VaultStatus::Invalid);
        QCOMPARE(vault.read({}, true, nullptr).status, VaultStatus::Invalid);
        QCOMPARE(vault.remove({}, true, nullptr), VaultStatus::Invalid);
        QCOMPARE(vault.removeAccount(QStringLiteral("arbitrary"), true, nullptr), VaultStatus::Invalid);
        QCOMPARE(vault.write(reference(), {QStringLiteral("injected\r\nname"), "password"}, true, nullptr), VaultStatus::Invalid);
        const auto cancel = makeVaultCancellation();
        cancelVaultOperation(cancel);
        QCOMPARE(vault.ensureReady(true, cancel.get()), VaultStatus::Cancelled);
    }
    void cancellationInterruptsBlockedWorker() {
        SecretServiceVault vault;
        service_->locked = true;
        service_->hangUnlock = true;
        const auto cancel = makeVaultCancellation();
        auto result = std::async(std::launch::async, [&] { return vault.ensureReady(true, cancel.get()); });
        QTest::qWait(80);
        cancelVaultOperation(cancel);
        QVERIFY(result.wait_for(std::chrono::seconds(3)) == std::future_status::ready);
        QCOMPARE(result.get(), VaultStatus::Cancelled);
    }
    void realGnomeKeyringPersistence() {
        const auto executable = qEnvironmentVariable("HSD_TEST_GNOME_KEYRING_DAEMON");
        if (executable.isEmpty()) QSKIP("Set HSD_TEST_GNOME_KEYRING_DAEMON to run the private real-vault qualification.");
        QVERIFY(QFileInfo(executable).isExecutable());
        service_.reset();
        const auto root = directory_.filePath(QStringLiteral("real-vault"));
        for (const QString &name : {QStringLiteral("home"), QStringLiteral("config"), QStringLiteral("data"),
                QStringLiteral("state"), QStringLiteral("runtime"), QStringLiteral("control")})
            QVERIFY(QDir().mkpath(root + u'/' + name));
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("HOME"), root + QStringLiteral("/home"));
        environment.insert(QStringLiteral("XDG_CONFIG_HOME"), root + QStringLiteral("/config"));
        environment.insert(QStringLiteral("XDG_DATA_HOME"), root + QStringLiteral("/data"));
        environment.insert(QStringLiteral("XDG_STATE_HOME"), root + QStringLiteral("/state"));
        environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), root + QStringLiteral("/runtime"));
        environment.insert(QStringLiteral("GNOME_KEYRING_CONTROL"), root + QStringLiteral("/control"));
        environment.remove(QStringLiteral("DISPLAY"));
        environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
        environment.remove(QStringLiteral("SSH_AUTH_SOCK"));
        QProcess daemon;
        daemon.setProcessEnvironment(environment);
        const auto stop = [&] {
            if (daemon.state() == QProcess::NotRunning) return;
            daemon.terminate();
            if (!daemon.waitForFinished(3000)) { daemon.kill(); daemon.waitForFinished(1000); }
        };
        const auto cleanup = qScopeGuard(stop);
        const QStringList arguments {QStringLiteral("--foreground"), QStringLiteral("--components=secrets"),
            QStringLiteral("--control-directory=") + root + QStringLiteral("/control")};
        daemon.start(executable, arguments + QStringList{QStringLiteral("--unlock")});
        QVERIFY(daemon.waitForStarted());
        daemon.write("hyprshelld-synthetic-vault-password");
        daemon.closeWriteChannel();
        SecretServiceVault vault;
        QTRY_COMPARE_WITH_TIMEOUT(vault.ensureReady(false, nullptr), VaultStatus::Ready, 5000);
        const auto ref = reference();
        const Credential credential {QStringLiteral("private-test@example.test"), "gnome-persistence-sentinel"};
        QCOMPARE(vault.write(ref, credential, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        const auto googleRef = reference();
        Credential google;
        google.providerId = "google";
        google.refreshToken = "google-real-vault-refresh-sentinel";
        google.dpopKey = HyprShelld::GoogleCrypto::generateDpopPrivateKey();
        google.oidcNonce = QString::fromLatin1(HyprShelld::GoogleCrypto::randomUrlToken());
        google.nonce = "google-real-vault-nonce-sentinel";
        google.issuer = "https://accounts.google.com";
        QCOMPARE(vault.write(googleRef, google, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(googleRef, false, nullptr).credential, google);
        const auto microsoftRef = reference();
        Credential microsoft;
        microsoft.providerId = "microsoft";
        microsoft.refreshToken = "microsoft-real-vault-refresh-sentinel";
        microsoft.oidcNonce = QString(43, u'n');
        microsoft.issuer = "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0";
        QCOMPARE(vault.write(microsoftRef, microsoft, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(microsoftRef, false, nullptr).credential, microsoft);
        const auto fastmailRef = reference();
        Credential fastmail;
        fastmail.providerId = "fastmail";
        fastmail.refreshToken = "fastmail-real-vault-refresh-sentinel";
        fastmail.issuer = "https://api.fastmail.com";
        QCOMPARE(vault.write(fastmailRef, fastmail, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(fastmailRef, false, nullptr).credential, fastmail);
        const CredentialReference calendarRef{fastmailRef.accountId, reference().generation};
        Credential calendar{"private-calendar@example.test", "caldav-real-vault-password-sentinel"};
        calendar.providerId = "caldav";
        calendar.issuer = "https://caldav.fastmail.com";
        QCOMPARE(vault.write(calendarRef, calendar, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(calendarRef, false, nullptr).credential, calendar);
        const CredentialReference mailRef{fastmailRef.accountId, reference().generation};
        Credential mail{"private-mail@example.test", "mail-real-vault-password-sentinel"};
        mail.providerId = "mail-password";
        mail.authorities = {"imaps://imap.fastmail.com:993", "smtps://smtp.fastmail.com:465"};
        QCOMPARE(vault.write(mailRef, mail, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(mailRef, false, nullptr).credential, mail);
        const CredentialReference filesRef{fastmailRef.accountId, reference().generation};
        Credential webdavCredential{"private-files@example.test", "webdav-real-vault-password-sentinel"};
        webdavCredential.providerId = "webdav-password";
        webdavCredential.issuer = "https://myfiles.fastmail.com/";
        QCOMPARE(vault.write(filesRef, webdavCredential, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(filesRef, false, nullptr).credential, webdavCredential);
        stop();
        const QDir keyrings(root + QStringLiteral("/data/keyrings"));
        const auto files = keyrings.entryList(QDir::Files);
        QVERIFY(!files.isEmpty());
        for (const auto &name : files) {
            QFile file(keyrings.filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto bytes = file.readAll();
            QVERIFY(!bytes.contains(credential.password));
            QVERIFY(!bytes.contains(credential.loginName.toUtf8()));
            QVERIFY(!bytes.contains(google.refreshToken));
            QVERIFY(!bytes.contains(google.dpopKey.toBase64()));
            QVERIFY(!bytes.contains(google.oidcNonce.toUtf8()));
            QVERIFY(!bytes.contains(microsoft.refreshToken));
            QVERIFY(!bytes.contains(microsoft.oidcNonce.toUtf8()));
            QVERIFY(!bytes.contains(fastmail.refreshToken));
            QVERIFY(!bytes.contains(calendar.loginName.toUtf8()));
            QVERIFY(!bytes.contains(calendar.password));
            QVERIFY(!bytes.contains(calendar.password.toBase64()));
            QVERIFY(!bytes.contains(mail.loginName.toUtf8()));
            QVERIFY(!bytes.contains(mail.password));
            QVERIFY(!bytes.contains(mail.password.toBase64()));
            QVERIFY(!bytes.contains(webdavCredential.loginName.toUtf8()));
            QVERIFY(!bytes.contains(webdavCredential.password));
            QVERIFY(!bytes.contains(webdavCredential.password.toBase64()));
        }
        daemon.start(executable, arguments);
        QVERIFY(daemon.waitForStarted());
        QTRY_COMPARE_WITH_TIMEOUT(vault.ensureReady(false, nullptr), VaultStatus::Locked, 5000);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::Locked);
        QCOMPARE(vault.remove(ref, false, nullptr), VaultStatus::Locked);
        QCOMPARE(vault.read(googleRef, false, nullptr).status, VaultStatus::Locked);
        QCOMPARE(vault.remove(googleRef, false, nullptr), VaultStatus::Locked);
        QCOMPARE(vault.read(microsoftRef, false, nullptr).status, VaultStatus::Locked);
        QCOMPARE(vault.remove(microsoftRef, false, nullptr), VaultStatus::Locked);
        QCOMPARE(vault.read(fastmailRef, false, nullptr).status, VaultStatus::Locked);
        QCOMPARE(vault.remove(fastmailRef, false, nullptr), VaultStatus::Locked);
        QCOMPARE(vault.read(calendarRef, false, nullptr).status, VaultStatus::Locked);
        QCOMPARE(vault.remove(calendarRef, false, nullptr), VaultStatus::Locked);
        QCOMPARE(vault.read(mailRef, false, nullptr).status, VaultStatus::Locked);
        QCOMPARE(vault.remove(mailRef, false, nullptr), VaultStatus::Locked);
        QCOMPARE(vault.read(filesRef, false, nullptr).status, VaultStatus::Locked);
        QCOMPARE(vault.remove(filesRef, false, nullptr), VaultStatus::Locked);
        stop();
        daemon.start(executable, arguments + QStringList{QStringLiteral("--unlock")});
        QVERIFY(daemon.waitForStarted());
        daemon.write("hyprshelld-synthetic-vault-password");
        daemon.closeWriteChannel();
        QTRY_COMPARE_WITH_TIMEOUT(vault.ensureReady(false, nullptr), VaultStatus::Ready, 5000);
        QCOMPARE(vault.read(ref, false, nullptr).credential, credential);
        QCOMPARE(vault.read(googleRef, false, nullptr).credential, google);
        QCOMPARE(vault.read(microsoftRef, false, nullptr).credential, microsoft);
        QCOMPARE(vault.read(fastmailRef, false, nullptr).credential, fastmail);
        QCOMPARE(vault.read(calendarRef, false, nullptr).credential, calendar);
        QCOMPARE(vault.read(mailRef, false, nullptr).credential, mail);
        QCOMPARE(vault.read(filesRef, false, nullptr).credential, webdavCredential);
        // Match service renewal: a separate generation is written before the
        // consumed generation is removed. Other providers remain untouched.
        const CredentialReference rotatedFastmailRef{fastmailRef.accountId, reference().generation};
        auto rotatedFastmail = fastmail;
        rotatedFastmail.refreshToken = "fastmail-real-vault-rotated-refresh-sentinel";
        QCOMPARE(vault.write(rotatedFastmailRef, rotatedFastmail, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(rotatedFastmailRef, false, nullptr).credential, rotatedFastmail);
        QCOMPARE(vault.read(fastmailRef, false, nullptr).credential, fastmail);
        QCOMPARE(vault.remove(fastmailRef, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(fastmailRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(rotatedFastmailRef, false, nullptr).credential, rotatedFastmail);
        QCOMPARE(vault.read(calendarRef, false, nullptr).credential, calendar);
        microsoft.refreshToken = "microsoft-real-vault-renewed-sentinel";
        QCOMPARE(vault.write(microsoftRef, microsoft, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(microsoftRef, false, nullptr).credential, microsoft);
        auto rotatedGoogle = google;
        rotatedGoogle.refreshToken = "google-real-vault-rotated-refresh-sentinel";
        QCOMPARE(vault.write(googleRef, rotatedGoogle, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(googleRef, false, nullptr).credential, rotatedGoogle);
        QCOMPARE(vault.removeAccount(ref.accountId, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(googleRef, false, nullptr).credential, rotatedGoogle);
        QCOMPARE(vault.removeAccount(googleRef.accountId, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(googleRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(microsoftRef, false, nullptr).credential, microsoft);
        QCOMPARE(vault.removeAccount(microsoftRef.accountId, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(microsoftRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(rotatedFastmailRef, false, nullptr).credential, rotatedFastmail);
        const CredentialReference rotatedCalendarRef{calendarRef.accountId, reference().generation};
        auto rotatedCalendar = calendar;
        rotatedCalendar.password = "caldav-real-vault-replacement-sentinel";
        QCOMPARE(vault.write(rotatedCalendarRef, rotatedCalendar, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(calendarRef, false, nullptr).credential, calendar);
        QCOMPARE(vault.read(rotatedCalendarRef, false, nullptr).credential, rotatedCalendar);
        QCOMPARE(vault.read(mailRef, false, nullptr).credential, mail);
        QCOMPARE(vault.read(filesRef, false, nullptr).credential, webdavCredential);
        QCOMPARE(vault.remove(calendarRef, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(rotatedFastmailRef, false, nullptr).credential, rotatedFastmail);
        stop();
        daemon.start(executable, arguments + QStringList{QStringLiteral("--unlock")});
        QVERIFY(daemon.waitForStarted());
        daemon.write("hyprshelld-synthetic-vault-password");
        daemon.closeWriteChannel();
        QTRY_COMPARE_WITH_TIMEOUT(vault.ensureReady(false, nullptr), VaultStatus::Ready, 5000);
        QCOMPARE(vault.read(fastmailRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(rotatedFastmailRef, false, nullptr).credential, rotatedFastmail);
        QCOMPARE(vault.read(calendarRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(rotatedCalendarRef, false, nullptr).credential, rotatedCalendar);
        QCOMPARE(vault.read(mailRef, false, nullptr).credential, mail);
        QCOMPARE(vault.read(filesRef, false, nullptr).credential, webdavCredential);
        QCOMPARE(vault.read(ref, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(googleRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(microsoftRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.removeAccount(fastmailRef.accountId, false, nullptr), VaultStatus::Ready);
        QCOMPARE(vault.read(rotatedFastmailRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(rotatedCalendarRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(mailRef, false, nullptr).status, VaultStatus::NotFound);
        QCOMPARE(vault.read(filesRef, false, nullptr).status, VaultStatus::NotFound);
        stop();
    }
};

QTEST_GUILESS_MAIN(CredentialVaultTest)
#include "credential_vault_test.moc"
