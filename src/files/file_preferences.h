#pragma once

#include "document_scope.h"

#include <QFileSystemWatcher>
#include <QVariantMap>

namespace HyprShelld {

class FilePreferences final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit FilePreferences(QObject *parent = nullptr, DocumentScope scope = {});
    QVariantMap values() const { return values_; }
    int folderCount() const { return folders_.size(); }
    QString error() const { return error_; }
    Q_INVOKABLE bool apply(const QVariantMap &changes);
    Q_INVOKABLE void reset();
    Q_INVOKABLE bool saveSession(const QVariantList &tabs, int current);
    Q_INVOKABLE QVariantMap forFolder(const QString &path) const;
    Q_INVOKABLE bool customized(const QString &path) const;
    Q_INVOKABLE bool saveFolder(const QString &path, const QVariantMap &changes);
    Q_INVOKABLE void resetFolder(const QString &path);
    Q_INVOKABLE void clearFolders();
    Q_INVOKABLE bool chooseFolder(const QUrl &url);
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void openSecretFolder();
    Q_INVOKABLE void clearError();

signals:
    void changed();
    void errorChanged();

private:
    enum class Action { Defaults, Reset, Folder, Remove, Clear };
    bool update(Action action, const QVariantMap &changes = {}, const QString &path = {});
    bool read(QVariantMap &values, QVariantMap &folders);
    void publish(const QVariantMap &values, const QVariantMap &folders);
    bool fail(const QString &message);
    DocumentScope scope_;
    QFileSystemWatcher watcher_;
    QString directory_, error_;
    QVariantMap values_, folders_;
};

} // namespace HyprShelld
