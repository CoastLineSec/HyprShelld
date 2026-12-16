#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QVariantMap>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class ColorClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QVariantMap palettes READ palettes NOTIFY changed)
    Q_PROPERTY(QVariantMap sources READ sources NOTIFY changed)
    Q_PROPERTY(bool previewBusy READ previewBusy NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap previewResult READ previewResult NOTIFY previewChanged)
public:
    explicit ColorClient(QObject *parent = nullptr);
    ColorClient(QDBusConnection connection, QObject *parent);
    bool available() const { return available_; }
    QString status() const { return status_; }
    QString errorMessage() const { return error_; }
    QVariantMap palettes() const { return palettes_; }
    QVariantMap sources() const { return sources_; }
    bool previewBusy() const { return previewBusy_; }
    QVariantMap previewResult() const { return previewResult_; }
    Q_INVOKABLE void requestPreview(const QVariantMap &settings);
    Q_INVOKABLE void cancelPreview();
    Q_INVOKABLE void retry();
    Q_INVOKABLE bool copyText(const QString &text);
    Q_INVOKABLE QString localFilePath(const QUrl &url) const;
signals:
    void changed();
    void previewChanged();
private slots:
    void snapshotChanged(const QString &json, const QDBusMessage &message);
    void previewReady(const QString &id, const QString &json, const QDBusMessage &message);
private:
    void refresh();
    bool acceptSnapshot(const QString &json);
    void acceptPreview(const QString &json);
    void cancelRemote(const QString &owner, const QString &id);
    static QVariantMap parseSnapshot(const QString &json);
    QDBusConnection connection_;
    QString owner_;
    quint64 observation_ = 0;
    quint64 paletteGeneration_ = 0;
    bool generationEstablished_ = false;
    bool hasSavedPalette_ = false;
    quint64 previewSerial_ = 0;
    bool available_ = false;
    bool previewBusy_ = false;
    QString status_ = QStringLiteral("unavailable");
    QString error_;
    QVariantMap palettes_;
    QVariantMap sources_;
    QVariantMap previewResult_;
    QString previewId_;
    QMap<QString, QString> earlyPreviews_;
};

} // namespace HyprShelld
