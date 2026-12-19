#pragma once

#include <QObject>
#include <QVariantMap>
#include <atomic>
#include <memory>

namespace HyprShelld {
class FileLibrary final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool remember READ remember NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit FileLibrary(QObject *parent = nullptr);
    ~FileLibrary() override;
    void setEnabled(bool value);
    void opened(const QString &path);
    bool remember() const { return state_.value("remember").toBool(); }
    bool busy() const { return bool(stop_); }
    QString message() const { return message_; }
    QVariantList results() const { return results_; }
    Q_INVOKABLE QObject *createPane(QObject *owner);
    Q_INVOKABLE bool save(const QString &kind, const QString &path, const QString &label = {},
                          const QVariantMap &filters = {});
    Q_INVOKABLE void remove(const QVariantMap &entry);
    Q_INVOKABLE void history(bool remember, bool clear);
    Q_INVOKABLE void find(const QString &kind, const QString &folder, const QString &text,
                          const QVariantMap &filters = {});
    Q_INVOKABLE void cancel();

signals:
    void changed();
    void libraryChanged();

private:
    bool store(const QVariantMap &updated);
    void synchronize(const FileLibrary &source);
    QString scope_;
    QString needle_;
    bool enabled_ = false;
    bool valid_ = false;
    QVariantMap state_;
    QString message_;
    QVariantList results_;
    std::shared_ptr<std::atomic_bool> stop_;
};
} // namespace HyprShelld
