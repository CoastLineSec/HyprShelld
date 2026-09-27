#include <libedataserver/libedataserver.h>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QtTest>
#include <future>

namespace {
constexpr auto uid = "46f1b1cf-26d8-49a4-a06b-dddc9e85d3bb";
class WakeupPeer final : public QDBusVirtualObject {
public:
    bool accept = true;
    int calls = 0;
    QString source;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        if (message.interface() != "org.hyprshelld.Accounts1" || message.member() != "RequestCalendarAuthentication") return false;
        ++calls;
        source = message.arguments().value(0).toString();
        bus.send(message.createReply(QVariantList{accept}));
        return true;
    }
};
struct LookupResult { bool result = false; bool secret = false; int code = -1; };
}

class AccountsEdsModuleTest final : public QObject {
    Q_OBJECT
    EModule *module_ = nullptr;
    ESourceCredentialsProvider *provider_ = nullptr;
    ESource *source_ = nullptr;
    WakeupPeer peer_;
    QDBusConnection bus_ = QDBusConnection::sessionBus();
private slots:
    void initTestCase() {
        QVERIFY(bus_.isConnected());
        QVERIFY(bus_.registerService("org.hyprshelld.Accounts1"));
        QVERIFY(bus_.registerVirtualObject("/org/hyprshelld/Accounts1", &peer_));
        module_ = e_module_load_file(EDS_CREDENTIAL_MODULE);
        QVERIFY(module_);
        // No registry, personal data, keyring or source files are needed to
        // exercise provider selection and this deliberately secret-free lookup.
        provider_ = E_SOURCE_CREDENTIALS_PROVIDER(g_object_new(E_TYPE_SOURCE_CREDENTIALS_PROVIDER, nullptr));
        QVERIFY(provider_);
    }
    void init() {
        source_ = e_source_new_with_uid(uid, nullptr, nullptr);
        QVERIFY(source_);
        auto *calendar = E_SOURCE_BACKEND(e_source_get_extension(source_, E_SOURCE_EXTENSION_CALENDAR));
        e_source_backend_set_backend_name(calendar, "caldav");
        auto *auth = E_SOURCE_AUTHENTICATION(e_source_get_extension(source_, E_SOURCE_EXTENSION_AUTHENTICATION));
        e_source_authentication_set_method(auth, "HyprShelld");
        e_source_get_extension(source_, E_SOURCE_EXTENSION_WEBDAV_BACKEND);
        peer_.calls = 0; peer_.source.clear(); peer_.accept = true;
    }
    void cleanup() { g_clear_object(&source_); }
    void cleanupTestCase() {
        g_clear_object(&provider_);
        // Registered dynamic GTypes keep their module descriptor for process
        // lifetime, as in EDS's own e_module_load_all_in_directory callers.
        g_type_module_unuse(G_TYPE_MODULE(module_));
        bus_.unregisterObject("/org/hyprshelld/Accounts1");
        bus_.unregisterService("org.hyprshelld.Accounts1");
    }
    void managedSourceCannotPromptOrStoreAndNeverReturnsSecrets() {
        QVERIFY(!e_source_credentials_provider_can_prompt(provider_, source_));
        QVERIFY(!e_source_credentials_provider_can_store(provider_, source_));
        auto job = std::async(std::launch::async, [&] {
            ENamedParameters *credentials = nullptr; GError *error = nullptr;
            LookupResult result;
            result.result = e_source_credentials_provider_lookup_sync(provider_, source_, nullptr, &credentials, &error);
            result.secret = credentials != nullptr; result.code = error ? error->code : -1;
            e_named_parameters_free(credentials); g_clear_error(&error);
            return result;
        });
        QTRY_VERIFY_WITH_TIMEOUT(job.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 8000);
        const auto result = job.get();
        QVERIFY(!result.result); QVERIFY(!result.secret); QCOMPARE(result.code, int(G_IO_ERROR_CANCELLED));
        QCOMPARE(peer_.calls, 1); QCOMPARE(peer_.source, QString::fromLatin1(uid));
    }
    void deniedRequestIsNotAnAuthenticationSuccess() {
        peer_.accept = false;
        auto job = std::async(std::launch::async, [&] {
            ENamedParameters *credentials = nullptr; GError *error = nullptr;
            const auto success = e_source_credentials_provider_lookup_sync(provider_, source_, nullptr, &credentials, &error);
            LookupResult result{bool(success), credentials != nullptr, error ? error->code : -1};
            e_named_parameters_free(credentials); g_clear_error(&error);
            return result;
        });
        QTRY_VERIFY_WITH_TIMEOUT(job.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 8000);
        const auto result = job.get();
        QVERIFY(!result.result); QVERIFY(!result.secret); QCOMPARE(result.code, int(G_IO_ERROR_PERMISSION_DENIED));
        QCOMPARE(peer_.calls, 1);
    }
    void unrelatedPasswordSourceRetainsItsProvider() {
        auto *auth = E_SOURCE_AUTHENTICATION(e_source_get_extension(source_, E_SOURCE_EXTENSION_AUTHENTICATION));
        e_source_authentication_set_method(auth, "password");
        QVERIFY(e_source_credentials_provider_can_prompt(provider_, source_));
        QVERIFY(e_source_credentials_provider_can_store(provider_, source_));
        QCOMPARE(peer_.calls, 0);
    }
    void wrongBackendIsNotClaimed() {
        auto *calendar = E_SOURCE_BACKEND(e_source_get_extension(source_, E_SOURCE_EXTENSION_CALENDAR));
        e_source_backend_set_backend_name(calendar, "local");
        QVERIFY(e_source_credentials_provider_can_prompt(provider_, source_));
        QCOMPARE(peer_.calls, 0);
    }
    void cancelledLookupDoesNotWakeTheService() {
        auto *cancel = g_cancellable_new(); g_cancellable_cancel(cancel);
        ENamedParameters *credentials = nullptr; GError *error = nullptr;
        QVERIFY(!e_source_credentials_provider_lookup_sync(provider_, source_, cancel, &credentials, &error));
        QVERIFY(g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED));
        QVERIFY(!credentials); QCOMPARE(peer_.calls, 0);
        g_clear_error(&error); g_object_unref(cancel);
    }
};
QTEST_GUILESS_MAIN(AccountsEdsModuleTest)
#include "accounts_eds_module_test.moc"
