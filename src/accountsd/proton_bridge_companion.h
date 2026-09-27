#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QString>

#include <memory>

class QProcess;
class QTimer;

namespace HyprShelld::Accounts {

enum class ProtonBridgeCompanionError {
    None,
    Busy,
    Cancelled,
    NotInstalled,
    UnsafeExecutable,
    SessionOwnerMismatch,
    FailedToStart,
    TimedOut,
    MalformedVersion,
    UnsupportedVersion,
};

struct ProtonBridgeCompanionResult final {
    ProtonBridgeCompanionError error = ProtonBridgeCompanionError::FailedToStart;
    QString version;
    uint sessionOwnerUid = 0;
    QString sessionSlot;
    QString displayName;

    bool operator==(const ProtonBridgeCompanionResult &) const = default;
};

// Qualifies only the fixed companion executable and its exact supported
// version. It does not inspect Bridge configuration, accounts, keyrings, or
// sessions and it never starts or stops the long-running Bridge process.
class ProtonBridgeCompanion final : public QObject {
    Q_OBJECT

  public:
    explicit ProtonBridgeCompanion(QString executablePath = QStringLiteral("/usr/lib/protonmail/bridge/bridge"),
                                   QObject *parent = nullptr);
    ~ProtonBridgeCompanion() override;

    [[nodiscard]] bool available() const;
    [[nodiscard]] QString qualifiedVersion() const;
    [[nodiscard]] bool busy() const;

    void qualify(uint expectedOwnerUid);
    void cancel();

  signals:
    void qualificationFinished(HyprShelld::Accounts::ProtonBridgeCompanionResult result);

  private:
    struct ExecutableIdentity;

    void appendStandardOutput();
    void appendStandardError();
    void processFinished(int exitCode, int exitStatus);
    void terminateProcess(bool waitForExit = false);
    void complete(ProtonBridgeCompanionError error, const QString &version = {});
    [[nodiscard]] ProtonBridgeCompanionError inspectExecutable();
    [[nodiscard]] bool executableUnchanged() const;

    QString executablePath_;
    QProcess *process_ = nullptr;
    QTimer *timer_ = nullptr;
    QByteArray standardOutput_;
    QByteArray standardError_;
    std::unique_ptr<ExecutableIdentity> executableIdentity_;
    qint64 processGroupId_ = 0;
    uint expectedOwnerUid_ = 0;
    QString qualifiedVersion_;
    ProtonBridgeCompanionError pendingError_ = ProtonBridgeCompanionError::None;
    bool busy_ = false;
};

} // namespace HyprShelld::Accounts

Q_DECLARE_METATYPE(HyprShelld::Accounts::ProtonBridgeCompanionError)
Q_DECLARE_METATYPE(HyprShelld::Accounts::ProtonBridgeCompanionResult)
