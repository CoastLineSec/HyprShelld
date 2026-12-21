#pragma once

#include "note_library.h"

#include <QImage>
#include <QVariantList>

#include <functional>

namespace HyprShelld {

void registerNotePreviewTypes();

class NotePreview : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QVariantList blocks READ blocks NOTIFY changed)
    Q_PROPERTY(QString imageKey READ imageKey NOTIFY imageChanged)
    Q_PROPERTY(bool imageLoading READ imageLoading NOTIFY imageChanged)
    Q_PROPERTY(QImage fullImage READ fullImage NOTIFY imageChanged)
    Q_PROPERTY(QString imageSuffix READ imageSuffix NOTIFY imageChanged)

public:
    using QObject::QObject;

    bool busy() const { return busy_; }
    QString title() const { return result_.title; }
    QVariantList blocks() const { return result_.blocks; }

    Q_INVOKABLE void load(NoteLibrary *library, const QString &id, const QString &revision);
    Q_INVOKABLE void clear();
    void loadLocal(QList<NoteLibrary::Image> images);
    int localIndex(const QString &key) const;
    void moveLocalImage(int from, int to);
    void setLocalCaption(int index, const QString &caption);
    Q_INVOKABLE QImage thumbnail(const QString &key) const;

    QString imageKey() const { return imageKey_; }
    bool imageLoading() const { return decoding_ && !imageKey_.isEmpty(); }
    QImage fullImage() const { return fullImage_; }
    QString imageSuffix() const;
    Q_INVOKABLE bool openImage(const QString &key);
    Q_INVOKABLE void closeImage();
    Q_INVOKABLE QString copyImage(const QString &key) const;
    Q_INVOKABLE QString saveImage(const QString &key, const QUrl &file) const;

signals:
    void changed();
    void imageChanged();

private:
    struct Original {
        QByteArray bytes, mimeType;
        QImage thumbnail;
    };
    struct Result {
        QString title;
        QVariantList blocks;
        QHash<QString, Original> images;
    };
    static Result render(const QByteArray &message);
    void schedule(std::function<Result()> work);
    void start();
    void decodeImage();
    const Original *selectedImage(const QString &key) const;

    Result result_;
    std::function<Result()> pending_;
    bool running_ = false;
    bool busy_ = false;
    QString imageKey_;
    QImage fullImage_;
    bool decoding_ = false;
};

} // namespace HyprShelld
