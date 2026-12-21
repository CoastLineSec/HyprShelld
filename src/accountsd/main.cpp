#include "accounts_service.h"
#include "contact_accounts_service.h"
#include "drive_accounts.h"
#include "note_accounts.h"
#include "accounts1_adaptor.h"
#include "email_credential_lease_server.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("hyprshelld-accountsd"));
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.registerService(QStringLiteral("org.hyprshelld.Accounts1"))) {
        qCritical() << "Cannot own the Accounts1 session service.";
        return 1;
    }
    auto vault = std::make_shared<HyprShelld::Accounts::SecretServiceVault>();
    HyprShelld::AccountsService service(
        bus, HyprShelld::Accounts::AccountStore::defaultPath(), vault);
    HyprShelld::Accounts::ContactAccountsService contacts(
        bus, HyprShelld::Accounts::AccountStore::defaultPath(), vault);
    service.setContactsDependency([&contacts](const QString &account) {
        return contacts.dependsOn(account);
    });
    if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Accounts1/Contacts"), &contacts,
                            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
        return 1;
    HyprShelld::Accounts::DriveAccountsService drives(
        bus, HyprShelld::Accounts::AccountStore::defaultPath(), service);
    if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Accounts1/Files"), &drives,
                            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
        return 1;
    HyprShelld::Accounts::NoteAccountsService notes(
        bus, HyprShelld::Accounts::AccountStore::defaultPath(), service, vault);
    if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Accounts1/Notes"), &notes,
                            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
        return 1;
    const Accounts1Adaptor adaptor(&service);
    if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Accounts1"), &service, QDBusConnection::ExportAdaptors)) return 1;

    auto evidence = std::make_unique<
        HyprShelld::Accounts::SystemEmailCredentialPeerEvidenceProvider>(
            bus, QStringLiteral(HYPRSHELLD_EMAILD_INSTALL_PATH));
    HyprShelld::Accounts::EmailCredentialLeaseServer credentialLeases(
        HyprShelld::Accounts::EmailCredentialLeaseServer::defaultSocketPath(),
        std::move(evidence), [&service] {
            return service.emailCredentialLeaseSnapshot();
        }, vault, &app);
    credentialLeases.setApiLeaseHandler(
        [&service](const auto &request, auto completed) {
            return service.requestEmailApiLease(request, std::move(completed));
        });
    if (!credentialLeases.start()) {
        qCritical() << "Cannot create the private Emaild credential lease channel.";
        return 1;
    }
    return app.exec();
}
