#include "accounts_service.h"
#include "contact_accounts_service.h"
#include "drive_accounts.h"
#include "note_accounts.h"
#include "accounts1_adaptor.h"
#include "email_credential_lease_server.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>

#include <QSocketNotifier>
#include <csignal>
#include <sys/eventfd.h>
#include <unistd.h>

namespace {
volatile std::sig_atomic_t stopEvent = -1;
void requestStop(int)
{
    const int saved = errno;
    const uint64_t signal = 1;
    static_cast<void>(::write(stopEvent, &signal, sizeof(signal)));
    errno = saved;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("hyprshelld-accountsd"));
    // Let the lease server retire its own socket on a normal service stop.
    const int fd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    std::unique_ptr<QSocketNotifier> stop;
    if (fd >= 0) {
        stopEvent = fd;
        stop = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
        QObject::connect(stop.get(), &QSocketNotifier::activated, &app, &QCoreApplication::quit);
        std::signal(SIGTERM, requestStop);
    }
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
    credentialLeases.start();
    return app.exec();
}
