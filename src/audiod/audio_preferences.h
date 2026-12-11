#pragma once

#include <QJsonObject>
#include <QObject>

namespace HyprShelld {

class AudioPreferences : public QObject {
    Q_OBJECT
public:
    AudioPreferences();
    static bool validAlias(const QString &name);
    static QString key(const char *category, const QByteArray &name);
    QJsonObject device(const QString &key) const;
    bool setDeviceValue(const QString &key, const QString &field, const QJsonValue &value);
    bool mono() const;
    bool setMono(bool enabled);
    bool showVirtual() const;
    bool setShowVirtual(bool show);

signals:
    void changed();

private:
    bool save(const QJsonObject &data);
    QString file_;
    QJsonObject data_;
    bool readable_ = true;
};

} // namespace HyprShelld
