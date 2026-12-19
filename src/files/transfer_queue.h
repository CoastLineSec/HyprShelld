#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

#include <functional>

namespace HyprShelld {

// Runs synchronously on the Filesd worker thread. An idle worker exits.
int runTransferWorker();

class TransferQueue final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList jobs READ jobs NOTIFY jobsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool launchPending READ launchPending NOTIFY launchPendingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit TransferQueue(QObject *parent = nullptr);
    void setLauncher(std::function<bool()> launcher);
    void setEnabled(bool enabled);
    QVariantList jobs() const { return jobs_; }
    bool busy() const { return busy_; }
    bool launchPending() const { return launchPending_; }
    QString error() const { return error_; }

    Q_INVOKABLE bool enqueue(const QString &operation, const QVariantList &sources,
                             const QVariantMap &destination, const QStringList &names = {});
    Q_INVOKABLE void cancel(const QString &id);
    Q_INVOKABLE void resolve(const QString &id, const QString &choice, bool remaining);
    Q_INVOKABLE void retry(const QString &id);
    Q_INVOKABLE void dismiss(const QString &id);
    Q_INVOKABLE void clearError();

signals:
    void jobsChanged();
    void busyChanged();
    void launchPendingChanged();
    void errorChanged();
    void jobFinished();
    void finishedOperation(const QVariantList &outputs, const QStringList &names, const QVariantMap &destination);
    void attentionRequired();

private:
    void refresh();
    void publish(const QVariantList &rows);
    void modify(const QString &id, const std::function<bool(QVariantMap &)> &change);
    void setError(const QString &message);
    void setPending(bool pending);

    std::function<bool()> launcher_;
    QTimer poll_;
    QElapsedTimer launchTime_;
    QVariantList jobs_;
    QString error_;
    bool enabled_ = false;
    bool busy_ = false;
    bool launchPending_ = false;
    int attempts_ = 0;
};

} // namespace HyprShelld
