#pragma once

#include <QDBusContext>
#include <QMap>
#include <QObject>
#include <QStringList>

namespace HyprShelld {

class FolderRequests final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")
public:
    explicit FolderRequests(QObject *parent = nullptr) : QObject(parent) {}
    static QMap<QString, QStringList> locations(const QStringList &uris, bool items);
    void setEnabled(bool enabled) { enabled_ = enabled; }

public slots:
    void ShowFolders(const QStringList &uris, const QString &);
    void ShowItems(const QStringList &uris, const QString &);
    void ShowItemProperties(const QStringList &uris, const QString &);

signals:
    void requested(const QString &path, const QStringList &names, bool properties);

private:
    void show(const QStringList &uris, bool items, bool properties);
    bool enabled_ = false;
};
} // namespace HyprShelld
