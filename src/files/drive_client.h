#pragma once
#include <QObject>
#include <QVariantMap>
#include <functional>
#include <atomic>
#include <memory>

namespace HyprShelld {
class DriveClient final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool scheduling READ scheduling WRITE setScheduling NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList drives READ drives NOTIFY changed)
public:
    using Runner = std::function<QVariantMap(const QString &, const QVariantMap &, const QVariantMap &, const std::atomic_bool &)>;
    explicit DriveClient(QObject *parent = nullptr, Runner runner = {});
    void setEnabled(bool enabled);
    bool scheduling() const;
    void setScheduling(bool value);
    QVariantList drives() const { return drives_; }
    bool busy() const { return !job_.isEmpty(); }
    QString error() const { return error_; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void request(const QVariantMap &drive, const QVariantMap &data);

signals:
    void changed();
    void revoked();
    void completed(const QString &operation, const QVariantMap &result);

private slots:
    void invalidate();

private:
    Runner runner_;
    std::shared_ptr<std::atomic_bool> stop_;
    bool enabled_ = false;
    QString job_;
    QString error_;
    QVariantList drives_;
};
} // namespace HyprShelld
