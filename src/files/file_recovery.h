#pragma once

#include <QObject>
#include <QUrl>
#include <QVariantList>

namespace HyprShelld {

class FileRecovery final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)

public:
    explicit FileRecovery(QObject *parent = nullptr);
    void setEnabled(bool enabled);
    bool busy() const { return busy_; }
    bool canUndo() const { return !undo_.isEmpty(); }
    QString error() const { return error_; }
    QVariantList items() const { return items_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void trash(const QVariantList &sources);
    Q_INVOKABLE void erase(const QVariantList &sources, bool confirmed);
    Q_INVOKABLE void restore(const QString &id);
    Q_INVOKABLE void restoreSelected(const QStringList &ids);
    Q_INVOKABLE void restoreTo(const QStringList &ids, const QString &folder, bool keepBoth);
    Q_INVOKABLE QString localFolder(const QUrl &url) const;
    Q_INVOKABLE void purge(const QString &id, bool confirmed);
    Q_INVOKABLE void empty(bool confirmed);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void clearUndo();
    Q_INVOKABLE void clearError();

signals:
    void changed();
    void mutationFinished();

private:
    enum class Action { Refresh, Trash, Erase, Restore, Purge };
    void submit(Action action, const QVariantList &selected, const QString &folder = {}, bool keepBoth = false);
    QVariantList selection(const QStringList &ids) const;

    bool enabled_ = false;
    bool busy_ = false;
    QString error_;
    QVariantList items_;
    QVariantList undo_;
    QStringList volumes_;
};

} // namespace HyprShelld
