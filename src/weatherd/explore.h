#pragma once

#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QVariantMap>

namespace HyprShelld::Weather
{

class Explore final : public QObject
{
    Q_OBJECT
  public:
    explicit Explore(QNetworkAccessManager &network);
    ~Explore() override;
    void select(const QVariantMap &place, bool paused);
    void load(const QString &kind);
    void clear();
    QVariantMap snapshot() const { return cards_; }

  signals:
    void changed();

  private:
    void cancel();
    void fetch(const QString &kind, const QUrl &url, bool directory = false);
    void tides();
    void fail(const QString &kind, const QString &message);
    QNetworkAccessManager &network_;
    QVariantMap place_, cards_, station_;
    QMap<QString, QPointer<QNetworkReply>> replies_;
    QMap<QString, qint64> next_;
    QJsonArray stations_;
    bool paused_ = false;
};

} // namespace HyprShelld::Weather
