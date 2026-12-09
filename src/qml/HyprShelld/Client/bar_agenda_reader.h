#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QProcess;

namespace HyprShelld {

class BarAgendaReader : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QStringList query READ query WRITE setQuery NOTIFY queryChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY resultChanged FINAL)
    Q_PROPERTY(QStringList occupiedDays READ occupiedDays NOTIFY resultChanged FINAL)
    Q_PROPERTY(QVariantList events READ events NOTIFY resultChanged FINAL)

public:
    explicit BarAgendaReader(QObject *parent = nullptr);
    ~BarAgendaReader() override;

    QStringList query() const { return query_; }
    void setQuery(const QStringList &query);
    QString status() const { return status_; }
    QStringList occupiedDays() const { return occupiedDays_; }
    QVariantList events() const { return events_; }

signals:
    void queryChanged();
    void resultChanged();

private:
    friend class BarAgendaReaderTest;
    void start();
    void cancel();
    void finish(const QString &status, QStringList days = {}, QVariantList events = {});

    QString program_;
    QStringList query_;
    QString status_ = QStringLiteral("idle");
    QStringList occupiedDays_;
    QVariantList events_;
    QByteArray output_;
    QProcess *process_ = nullptr;
    QTimer debounce_;
    QTimer deadline_;
};

} // namespace HyprShelld
