#pragma once

#include "caldav_types.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;

namespace HyprShelld {

class CalDavProvider final : public QObject {
  Q_OBJECT

public:
  struct Options final {
    int requestTimeoutMs = 15000;
    int operationTimeoutMs = 60000;
  };

  explicit CalDavProvider(QObject *parent = nullptr);
  CalDavProvider(QNetworkAccessManager *network, Options options,
                 QObject *parent = nullptr);
  ~CalDavProvider() override;

  [[nodiscard]] static QString canonicalServer(const QString &preset,
                                             const QString &server);
  [[nodiscard]] bool busy() const;
  void start(const QString &preset, const QString &server,
             const QString &loginName, const QString &appPassword);
  void cancel();

signals:
  // Authenticated discovery metadata only; no credential or event payload.
  void discovered(const HyprShelld::CalDavDiscovery &result);
  void failed(const QString &code);

private:
  enum class Stage { Idle, Principal, Home, Calendars };

  void request(Stage stage, const QUrl &url, bool redirect = false);
  void readAvailable(QNetworkReply *reply, quint64 generation);
  void finish(QNetworkReply *reply, quint64 generation);
  void fail(const QString &code);

  QPointer<QNetworkAccessManager> network_;
  QPointer<QNetworkReply> reply_;
  Options options_;
  QTimer requestTimer_;
  QTimer operationTimer_;
  Stage stage_ = Stage::Idle;
  quint64 generation_ = 0;
  QString preset_;
  QString loginName_;
  QString password_;
  CalDavDiscovery discovery_;
  QByteArray body_;
  QSet<QString> redirects_;
  int redirectCount_ = 0;
  bool triedWellKnown_ = false;
};

} // namespace HyprShelld
