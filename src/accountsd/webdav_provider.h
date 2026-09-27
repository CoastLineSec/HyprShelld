#pragma once

#include "webdav_types.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;

namespace HyprShelld {

class WebDavProvider final : public QObject {
  Q_OBJECT

public:
  struct Options final {
    int requestTimeoutMs = 15000;
    int operationTimeoutMs = 60000;
  };

  explicit WebDavProvider(QObject *parent = nullptr);
  WebDavProvider(QNetworkAccessManager *network, Options options,
                 QObject *parent = nullptr);
  ~WebDavProvider() override;

  [[nodiscard]] static QString canonicalRoot(const QString &preset,
                                             const QString &server,
                                             const QString &loginName);
  [[nodiscard]] bool busy() const;
  void start(const QString &preset, const QString &server,
             const QString &loginName, const QString &password);
  void cancel();

signals:
  // Authenticated collection metadata only; never credentials or file names.
  void discovered(const HyprShelld::WebDavDiscovery &result);
  void failed(const QString &code);

private:
  enum class Stage { Idle, Options, Properties };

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
  QByteArray loginName_;
  QByteArray password_;
  WebDavDiscovery discovery_;
  QByteArray body_;
  QSet<QString> redirects_;
  int redirectCount_ = 0;
};

} // namespace HyprShelld
