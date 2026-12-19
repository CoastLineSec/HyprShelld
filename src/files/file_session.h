#pragma once

#include <QObject>
#include <QVariantMap>

namespace HyprShelld {

class FileSession final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    static bool localFolder(const QString &path);
    static bool clear();

    Q_INVOKABLE QVariantMap available(const QVariantMap &tab) const;
    Q_INVOKABLE QVariantMap startup(const QVariantMap &options) const;
    bool save(const QVariantMap &options, const QVariantList &tabs, int current) const;

private:
    QVariantMap filtered(const QVariantList &tabs, int current) const;
};

} // namespace HyprShelld
