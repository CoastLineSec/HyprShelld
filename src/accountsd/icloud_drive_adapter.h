#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QtTypes>

#include <memory>

namespace HyprShelld {

enum class ICloudDriveError : quint8 {
  None,
  CompanionUnavailable,
  UnsafeExecutable,
  ExecutableChanged,
  UnsupportedVersion,
  InvalidInput,
  InvalidState,
  InvalidResponse,
  TimedOut,
  AuthenticationFailed,
  ReconnectRequired,
  AdpWebApprovalRequired,
  TermsRequired,
  SecurityKeyUnsupported,
  RateLimited,
  UnsupportedChallenge,
  ProtocolError,
};

enum class ICloudDriveChallengeKind : quint8 {
  TwoFactor,
  Sms,
};

struct ICloudDriveChallenge final {
  ICloudDriveChallengeKind kind = ICloudDriveChallengeKind::TwoFactor;
  bool smsAlternativeAvailable = false;

  friend bool operator==(const ICloudDriveChallenge &,
                         const ICloudDriveChallenge &) = default;
};

struct ICloudDriveAvailability final {
  bool available = false;
  ICloudDriveError error = ICloudDriveError::CompanionUnavailable;

  friend bool operator==(const ICloudDriveAvailability &,
                         const ICloudDriveAvailability &) = default;
};

// protectedConfigState is an opaque, passwordless session owned by accountsd's
// credential vault. It contains cookies/trust material but never rclone's
// reversible `password` value or transient 2FA state. Callers must never log,
// display, or persist it outside that vault.
struct ICloudDriveResult final {
  QString version;
  // Privacy-sensitive SHA-256 Apple Account identity binding. It belongs only
  // in the private vault credential's historical rootBinding field and must
  // never be projected over D-Bus as a public resource ID. It is not a claim
  // that Drive root metadata was fetched.
  QString rootBinding;
  QString rootLabel;
  QByteArray protectedConfigState;

  friend bool operator==(const ICloudDriveResult &,
                         const ICloudDriveResult &) = default;
};

// A deliberately narrow adapter for rclone's experimental iCloud Drive
// backend.  It exposes authentication/session qualification only: there is no
// generic rclone command surface and no file enumeration or mutation API.
class ICloudDriveAdapter final : public QObject {
  Q_OBJECT
public:
  struct Options final {
    // Empty selects the only production path, /usr/bin/rclone.  Injection
    // exists solely so the adapter can be exercised with a synthetic CLI.
    QString executablePath;
    int versionTimeoutMs = 8000;
    int obscureTimeoutMs = 8000;
    int authenticationTimeoutMs = 120000;
    int probeTimeoutMs = 30000;
    qsizetype maximumOutputBytes = 128 * 1024;
    qsizetype maximumStateBytes = 16 * 1024;
  };

  explicit ICloudDriveAdapter(QObject *parent = nullptr);
  explicit ICloudDriveAdapter(const QString &executablePath,
                              QObject *parent = nullptr);
  ICloudDriveAdapter(Options options, QObject *parent = nullptr);
  ~ICloudDriveAdapter() override;

  [[nodiscard]] ICloudDriveAvailability availability() const;
  [[nodiscard]] QString qualifiedVersion() const;
  [[nodiscard]] bool busy() const;

  void begin(QString appleId, QByteArray password);
  void check(QByteArray protectedConfigState);
  void submitChallenge(ICloudDriveChallengeKind kind,
                       const QString &response = {});
  void cancel();

signals:
  void challengeRequested(const HyprShelld::ICloudDriveChallenge &challenge);
  void completed(const HyprShelld::ICloudDriveResult &result);
  void failed(HyprShelld::ICloudDriveError error);

private:
  struct Private;
  std::unique_ptr<Private> d_;
};

} // namespace HyprShelld

Q_DECLARE_METATYPE(HyprShelld::ICloudDriveError)
Q_DECLARE_METATYPE(HyprShelld::ICloudDriveChallengeKind)
Q_DECLARE_METATYPE(HyprShelld::ICloudDriveChallenge)
Q_DECLARE_METATYPE(HyprShelld::ICloudDriveAvailability)
Q_DECLARE_METATYPE(HyprShelld::ICloudDriveResult)
