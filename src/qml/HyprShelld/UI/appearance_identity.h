#pragma once

#include <QFont>
#include <QColor>
#include <QUrl>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class AppearanceIdentity : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY changed)
    Q_PROPERTY(QString iconTheme READ iconTheme WRITE setIconTheme NOTIFY changed)
    Q_PROPERTY(QString effectiveFontFamily READ effectiveFontFamily NOTIFY changed)
    Q_PROPERTY(QString effectiveIconTheme READ effectiveIconTheme NOTIFY changed)
    Q_PROPERTY(QVariantList fontChoices READ fontChoices CONSTANT)
    Q_PROPERTY(QVariantList iconChoices READ iconChoices CONSTANT)
    Q_PROPERTY(bool fontAvailable READ fontAvailable NOTIFY changed)
    Q_PROPERTY(bool iconsAvailable READ iconsAvailable NOTIFY changed)
public:
    explicit AppearanceIdentity(QObject *parent = nullptr);
    QString fontFamily() const { return fontFamily_; }
    QString iconTheme() const { return iconTheme_; }
    QString effectiveFontFamily() const;
    QString effectiveIconTheme() const;
    QVariantList fontChoices() const;
    QVariantList iconChoices() const;
    bool fontAvailable() const;
    bool iconsAvailable() const;
    void setFontFamily(const QString &value);
    void setIconTheme(const QString &value);
    Q_INVOKABLE QString previewFont(const QString &family) const;
    Q_INVOKABLE QString previewTheme(const QString &theme) const;
    Q_INVOKABLE QUrl previewIcon(const QString &theme, const QString &name) const;
    Q_INVOKABLE QUrl avatarSource(const QColor &foreground, const QColor &background) const;
    Q_INVOKABLE QUrl neutralAvatarSource(const QColor &foreground, const QColor &background) const;
signals:
    void changed();
private:
    QFont defaultFont_;
    QString defaultIconTheme_;
    QString fontFamily_;
    QString iconTheme_;
    QStringList systemFonts_;
    QStringList systemIcons_;
};

} // namespace HyprShelld
