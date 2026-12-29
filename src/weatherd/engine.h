#pragma once

#include "alerts.h"
#include "explore.h"
#include "feed.h"
#include "outlook.h"
#include <QSet>

namespace HyprShelld::Weather
{

class Engine final : public QObject
{
    Q_OBJECT
  public:
    explicit Engine(QString directory, QNetworkAccessManager &network);
    void setAllowed(bool enabled, bool visible = true);
    bool background() const;
    bool notifications() const;
    void setConditions(const SyncConditions &conditions);
    void setPins(const QSet<QString> &pins);
    QVariantMap request(const QVariantMap &op);
    QVariantMap snapshot() const;
    QVariantMap cached() const;
    void tick();

  signals:
    void changed();

  private:
    void reconcile(bool manual = false);
    bool clearFiles(const QString &id);
    QString directory_;
    QNetworkAccessManager &network_;
    SyncConditions conditions_;
    QTimer clock_;
    QVariantMap settings_;
    QString settingsIssue_;
    QHash<QString, Feed *> feeds_;
    QSet<QString> pins_;
    Alerts alerts_;
    Outlook outlook_;
    Explore explore_;
    bool visible_ = true;
    bool allowed_ = false;
};

} // namespace HyprShelld::Weather
