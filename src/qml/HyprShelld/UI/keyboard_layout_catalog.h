#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class KeyboardLayoutCatalog final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList layouts READ layouts CONSTANT)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts CONSTANT)

public:
    explicit KeyboardLayoutCatalog(QObject *parent = nullptr);

    QVariantList layouts() const { return layouts_; }
    QVariantList shortcuts() const { return shortcuts_; }
    Q_INVOKABLE QVariantMap preview(const QString &code, const QString &variant,
                                    const QString &model, const QString &options) const;
    Q_INVOKABLE QVariantMap inspect(const QString &codes, const QString &variants,
                                    const QString &model, const QString &options) const;

private:
    QString compile(const QString &codes, const QString &variants, const QString &model,
                    const QString &options, QVariantMap *keys, QStringList *names) const;

    QVariantList layouts_;
    QVariantList shortcuts_;
    QHash<QPair<QString, QString>, QString> names_;
    QSet<QString> models_;
    QSet<QString> options_;
};

} // namespace HyprShelld
