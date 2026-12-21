#pragma once

#include "note_library.h"

#include <QVariantList>

namespace HyprShelld {

void registerNotePreviewTypes();

class NotePreview : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QVariantList blocks READ blocks NOTIFY changed)

public:
    using QObject::QObject;

    bool busy() const { return busy_; }
    QString title() const { return result_.title; }
    QVariantList blocks() const { return result_.blocks; }

    Q_INVOKABLE void load(NoteLibrary *library, const QString &id, const QString &revision);
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    struct Result {
        QString title;
        QVariantList blocks;
    };
    static Result render(const QByteArray &message);
    void start();

    Result result_;
    QByteArray pending_;
    bool running_ = false;
    bool busy_ = false;
};

} // namespace HyprShelld
