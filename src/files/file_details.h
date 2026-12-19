#pragma once

#include <QObject>
#include <QVariantMap>

namespace HyprShelld {
class FileModel;
class FileRecovery;
class TransferQueue;

class FileDetails final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit FileDetails(QObject *parent = nullptr) : QObject(parent) {}
    void setEnabled(bool enabled);
    void observe(FileModel *model, FileRecovery *recovery, TransferQueue *transfers);
    Q_INVOKABLE QVariantMap inspect(const QVariantMap &source);
    Q_INVOKABLE QString apply(const QVariantMap &info, int mode, qint64 uid, qint64 gid);
    Q_INVOKABLE void undo(QObject *recovery, QObject *transfers);
    Q_INVOKABLE void clearError();
    QString error() const { return error_; }
    bool canUndo() const { return enabled_ && !outputs_.isEmpty(); }

signals:
    void changed();

private:
    bool enabled_ = false;
    QVariantList outputs_;
    QStringList names_;
    QVariantMap destination_;
    QString error_;
};
} // namespace HyprShelld
