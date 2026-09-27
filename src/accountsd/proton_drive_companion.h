#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtTypes>

#include <memory>

class QProcess;
class QTimer;

namespace HyprShelld {

// Proton Drive owns the credential and remote account identity.  This value is
// deliberately limited to the non-secret facts accountsd needs to reference an
// already authenticated, user-owned CLI session.
struct ProtonDriveCompanionResult final {
    QString version;
    quint64 sessionOwnerUid = 0;
    QString sessionSlot;
    QString displayName;
    QString resourceId;

    friend bool operator==(const ProtonDriveCompanionResult &, const ProtonDriveCompanionResult &) = default;
};

class ProtonDriveCompanion final : public QObject {
    Q_OBJECT
  public:
    struct Options final {
        QString executablePath;
        int versionTimeoutMs = 8000;
        int sessionTimeoutMs = 20000;
        qsizetype maximumOutputBytes = 128 * 1024;
    };

    explicit ProtonDriveCompanion(QObject *parent = nullptr);
    explicit ProtonDriveCompanion(const QString &executablePath, QObject *parent = nullptr);
    ProtonDriveCompanion(Options options, QObject *parent = nullptr);
    ~ProtonDriveCompanion() override;

    [[nodiscard]] bool available() const;
    [[nodiscard]] QString qualifiedVersion() const;
    [[nodiscard]] bool busy() const;

    // Qualifies the fixed executable, then performs a bounded metadata read of
    // /my-files.  It never starts login, logs out, enumerates user files, or
    // reads/copies the companion's credential.
    void checkSession();
    void cancel();

  signals:
    void checked(const HyprShelld::ProtonDriveCompanionResult &result);
    void failed(const QString &code);

  private:
    struct ExecutableIdentity;
    enum class Stage { Idle, Version, RootInfo };

    void start(Stage stage, const QStringList &arguments, int timeoutMs);
    void readStandardOutput(QProcess *process, quint64 generation);
    void readStandardError(QProcess *process, quint64 generation);
    void processFinished(QProcess *process, quint64 generation, int exitCode, int exitStatus);
    void finishFailure(const QString &code);
    void releaseProcess(bool waitForExit = false);
    [[nodiscard]] bool executableStillQualified() const;
    [[nodiscard]] static std::unique_ptr<ExecutableIdentity> inspectExecutable(const QString &path);

    Options options_;
    QString executablePath_;
    QString initialFailure_;
    QString qualifiedVersion_;
    std::unique_ptr<ExecutableIdentity> executableIdentity_;
    QProcess *process_ = nullptr;
    qint64 processGroupId_ = 0;
    QTimer *timer_ = nullptr;
    QByteArray standardOutput_;
    QByteArray standardError_;
    Stage stage_ = Stage::Idle;
    quint64 generation_ = 0;
};

} // namespace HyprShelld

Q_DECLARE_METATYPE(HyprShelld::ProtonDriveCompanionResult)
