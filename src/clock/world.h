#pragma once

#include <QDateTime>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld::Clock {

class WorldClock : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList cities READ cities NOTIFY changed)
    Q_PROPERTY(bool analog READ analog NOTIFY changed)
    Q_PROPERTY(bool showWeather READ showWeather NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit WorldClock(QObject *parent = nullptr);
    explicit WorldClock(QString file, QObject *parent = nullptr);

    QVariantList cities() const { return cities_; }
    bool analog() const { return analog_; }
    bool showWeather() const { return weather_; }
    QString error() const { return error_; }

    Q_INVOKABLE QVariantList search(const QString &query) const;
    Q_INVOKABLE QVariantMap reading(int index, const QDateTime &now) const;
    Q_INVOKABLE bool add(const QVariantMap &place);
    Q_INVOKABLE bool remove(int index);
    Q_INVOKABLE bool move(int index, int delta);
    Q_INVOKABLE bool setAnalog(bool enabled);
    Q_INVOKABLE bool setWeather(bool enabled);

signals:
    void changed();

private:
    bool save(const QVariantList &cities, bool analog, bool weather);
    bool fail(const QString &message);

    QString file_;
    QString error_;
    QVariantList cities_;
    bool analog_ = false;
    bool weather_ = false;
    bool readOnly_ = false;
};

} // namespace HyprShelld::Clock
