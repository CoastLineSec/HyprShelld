#pragma once

#include "feed.h"
#include <QSet>

namespace HyprShelld::Weather {

class Engine final : public QObject {
    Q_OBJECT
public:
    explicit Engine(QString directory, QNetworkAccessManager &network);
    void setAllowed(bool enabled);
    void setConditions(const SyncConditions &conditions);
    void setPins(const QSet<QString> &pins);
    QVariantMap request(const QVariantMap &op);
    QVariantMap snapshot() const;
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
    QHash<QString, Feed *> feeds_;
    QSet<QString> pins_;
    bool allowed_ = false;
};

} // namespace HyprShelld::Weather
