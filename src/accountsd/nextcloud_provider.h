#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace HyprShelld {

class NextcloudProvider final : public QObject {
  Q_OBJECT

public:
  struct Options final {
    int requestTimeoutMs = 15000;
    int signInTimeoutMs = 20 * 60 * 1000;
    int pollIntervalMs = 2000;
  };

  explicit NextcloudProvider(QObject *parent = nullptr);
  // The injected manager must outlive this object. Requests retain the same
  // HTTPS, redirect, cookie, authentication and response-size policy.
  NextcloudProvider(QNetworkAccessManager *network, Options options,
                    QObject *parent = nullptr);
  ~NextcloudProvider() override;

  [[nodiscard]] static QString canonicalServer(const QString &server);
  [[nodiscard]] bool busy() const;

  void begin(const QString &server);
  void check(const QString &server, const QString &loginName,
             const QString &appPassword);
  void cancel();

signals:
  void authorizationRequired(const QUrl &url);
  // Native service only: credentials must never be forwarded to a UI client.
  void authenticated(const QString &server, const QString &loginName,
                     const QString &appPassword, const QString &identity,
                     const QString &displayName);
  void checked(const QString &identity, const QString &displayName);
  void failed(const QString &code);

private:
  enum class Stage { Idle, Begin, Poll, Identity };

  void request(Stage stage);
  void readAvailable(QNetworkReply *reply, quint64 generation);
  void finish(QNetworkReply *reply, quint64 generation, bool timedOut = false);
  void waitForRetry(int minimumWaitMs, bool normalPoll = false);
  void fail(const QString &code);
  void clearSensitive();
  [[nodiscard]] bool sameInstanceEndpoint(const QUrl &url) const;

  QPointer<QNetworkAccessManager> network_;
  QPointer<QNetworkReply> reply_;
  Options options_;
  QTimer requestTimer_;
  QTimer signInTimer_;
  QTimer pollTimer_;
  int retryDelayMs_ = 0;
  Stage stage_ = Stage::Idle;
  quint64 generation_ = 0;
  bool newSignIn_ = false;
  QString server_;
  QUrl pollEndpoint_;
  QString pollToken_;
  QString loginName_;
  QString password_;
  QByteArray body_;
};

} // namespace HyprShelld
