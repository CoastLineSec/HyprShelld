#pragma once

#include <QObject>
#include <QVariantMap>

#include <atomic>
#include <memory>

namespace HyprShelld {

class FileArchive final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QString total READ total NOTIFY changed)

public:
    explicit FileArchive(QObject *parent = nullptr) : QObject(parent) {}
    ~FileArchive() override { cancel(); }
    void setEnabled(bool enabled);
    bool busy() const { return bool(stop_); }
    QString error() const { return error_; }
    QVariantList items() const { return items_; }
    QString total() const { return total_; }
    Q_INVOKABLE void browse(const QVariantMap &source);
    Q_INVOKABLE void extract(const QVariantMap &source, const QVariantMap &folder, const QString &name);
    Q_INVOKABLE void create(const QVariantList &sources, const QVariantMap &folder, const QString &name);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearError();

signals:
    void changed();
    void saved();

private:
    void run(const QVariantList &sources, const QVariantMap &folder, const QString &name, bool creating);
    bool enabled_ = false;
    QString error_;
    QVariantList items_;
    QString total_;
    std::shared_ptr<std::atomic_bool> stop_;
};

} // namespace HyprShelld
