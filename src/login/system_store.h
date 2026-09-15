#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <functional>

namespace HyprShelld::Login {

using LoginAssets = QList<QByteArray>;

struct SystemPaths {
    QString stateDirectory = QStringLiteral("/var/lib/hyprshelld/login");
    QString displayManagerAlias = QStringLiteral("/etc/systemd/system/display-manager.service");
    QString loginUnit = QStringLiteral("/usr/lib/systemd/system/hyprshelld-login.service");
    QStringList requiredFiles;
    QStringList requiredExecutables;
};

struct SystemResult {
    QString error;
    explicit operator bool() const { return error.isEmpty(); }
};

// All paths originate in the installed program or an isolated test fixture.
// None is accepted through the public interface.
class SystemStore {
public:
    using Sanitizer = std::function<bool(const QByteArray &, QByteArray &)>;
    explicit SystemStore(SystemPaths paths, uint fileOwner = 0);
    SystemResult load();
    QJsonObject snapshot(qint64 caller = -1) const;
    SystemResult enroll(uint caller, const QString &mode, const QString &revision);
    SystemResult revoke(const QString &revision);
    SystemResult publish(uint caller, const QByteArray &profile, const LoginAssets &assets,
                         bool automatic, const QString &revision, const Sanitizer &sanitize);
    SystemResult validatePublication(uint caller, const QByteArray &profile, const LoginAssets &assets,
                                    bool automatic, const QString &revision) const;
    SystemResult enable(const QString &revision);
    SystemResult restore(const QString &revision);
    QString revision() const;

private:
    struct Alias { bool valid = false; bool present = false; QString target; };
    Alias alias() const;
    Alias priorAlias() const;
    bool aliasMatches(const Alias &, const Alias &) const;
    bool writeAlias(const Alias &);
    bool persist(QJsonObject next);
    bool trustedDirectory(const QString &) const;
    bool trustedFile(const QString &) const;
    bool writeFile(const QString &, const QByteArray &, bool privateFile = false) const;
    SystemResult checkRevision(const QString &) const;
    SystemResult finishActivation();
    void collectProfiles() const;
    SystemPaths paths_;
    uint fileOwner_;
    QJsonObject state_;
    bool available_ = false;
};

} // namespace HyprShelld::Login
