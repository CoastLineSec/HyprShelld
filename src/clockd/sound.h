#pragma once

#include "store.h"

#include <QObject>
#include <QTimer>
#include <memory>

namespace HyprShelld::Clock {

class Sound final : public QObject {
    Q_OBJECT

public:
    class Output {
    public:
        virtual ~Output() = default;
        virtual bool start(QByteArray samples, int rate, int channels, qreal gain) = 0;
        virtual bool setGain(qreal gain) = 0;
        virtual void stop() = 0;
    };

    explicit Sound(const QString &directory, std::unique_ptr<Output> output = {},
                   Store::Now now = Store::systemTime);
    QVariantMap request(const QVariantMap &action);
    void setRinging(const QStringList &occurrences);
    void stop();

signals:
    void changed();

private slots:
    void updatePlayback();

private:
    struct Settings {
        QString tone = "chime";
        int volume = 65;
        bool ramp = true;
        QString filename;
        QByteArray wav;

        bool configure(const QVariantMap &data);
        bool valid() const;
    };

    bool load();
    QString save(const QVariantMap &action);
    void play(bool preview);
    void fail();
    qreal gain(qint64 elapsed) const;
    qint64 elapsed() const;
    QVariantMap snapshot(const QString &error = {}) const;

    QString directory_;
    std::unique_ptr<Output> output_;
    Store::Now now_;
    QTimer timer_;
    Settings settings_;
    QStringList active_;
    Store::Time started_{};
    bool previewing_ = false;
    bool playbackRamp_ = false;
    qreal playbackLevel_ = 0;
    bool loaded_;
    QString error_;
};

} // namespace HyprShelld::Clock
