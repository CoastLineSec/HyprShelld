#pragma once

#include <QHash>
#include <QObject>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>

class QTcpSocket;

namespace HyprShelld {

// A single authorization response, on a short-lived IPv4 loopback listener.
class GoogleCallback final : public QObject {
  Q_OBJECT
public:
  enum class Provider { Google, Microsoft, Fastmail, Dropbox };
  explicit GoogleCallback(QObject *parent = nullptr);
  ~GoogleCallback() override;
  QUrl start(const QByteArray &state, int deadlineMs = 10 * 60 * 1000,
             int connectionTimeoutMs = 2000, Provider provider = Provider::Google,
             quint16 listenPort = 0);
  void cancel();
  bool listening() const { return server_.isListening(); }

signals:
  void received(const QByteArray &code);
  void failed(const QString &code);

private:
  void acceptConnections();
  void readRequest(QTcpSocket *socket);
  void reject(QTcpSocket *socket);
  void replyAndClose(QTcpSocket *socket, bool accepted);

  QTcpServer server_;
  QTimer deadline_;
  QHash<QTcpSocket *, QByteArray> requests_;
  QByteArray state_;
  QByteArray host_;
  QByteArray path_;
  Provider provider_ = Provider::Google;
  int connectionTimeoutMs_ = 2000;
  int connectionCount_ = 0;
};

} // namespace HyprShelld
