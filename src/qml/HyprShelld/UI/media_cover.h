#pragma once

#include <QFutureWatcher>
#include <QImage>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class MediaCover : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged FINAL)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged FINAL)

public:
    explicit MediaCover(QQuickItem *parent = nullptr);
    QString source() const { return source_; }
    void setSource(const QString &source);
    bool ready() const { return !image_.isNull(); }
    void paint(QPainter *painter) override;

signals:
    void sourceChanged();
    void readyChanged();

private:
    void load();
    QString source_;
    QImage image_;
    QFutureWatcher<QImage> pending_;
    bool loading_ = false;
    bool changed_ = false;
};

} // namespace HyprShelld
