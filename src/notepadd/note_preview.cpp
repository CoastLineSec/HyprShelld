#include "note_preview.h"

#include "accountsd/fastmail_note_mime.h"
#include "note_image.h"
#include "note_markup.h"

#include <QFutureWatcher>
#include <QPainter>
#include <QQuickPaintedItem>
#include <QtConcurrentRun>

#include <utility>

namespace HyprShelld {
namespace {

// Only decoded pixels cross into the scene. The image never has a URL.
class NotePicture : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QImage picture READ picture WRITE setPicture NOTIFY pictureChanged)

public:
    QImage picture() const { return image_; }

    void setPicture(const QImage &image)
    {
        image_ = image;
        setImplicitSize(image.width(), image.height());
        update();
        emit pictureChanged();
    }

    void paint(QPainter *painter) override
    {
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(boundingRect(), image_);
    }

signals:
    void pictureChanged();

private:
    QImage image_;
};

} // namespace

void registerNotePreviewTypes()
{
    qmlRegisterType<NotePreview>("HyprShelld.NoteReader", 1, 0, "NotePreview");
    qmlRegisterType<NotePicture>("HyprShelld.NoteReader", 1, 0, "NotePicture");
}

NotePreview::Result NotePreview::render(const QByteArray &message)
{
    const auto source = Accounts::FastmailNoteMime::preview(message);
    if (!source)
        return {};
    const auto parts = NoteMarkup::parse(source->body, source->html);
    if (parts.isEmpty())
        return {};

    Result result{source->title, {}};
    QHash<QString, int> byId;
    for (int i = 0; i < source->images.size(); ++i) {
        const auto &id = source->images[i].cid;
        if (!id.isEmpty())
            byId.insert(id, i);
    }

    // Repeated references share the decode, but each also needs its own
    // scene texture. Budget for every occurrence.
    QHash<int, QImage> decoded;
    qint64 pixelsLeft = 8 * 1024 * 1024;
    auto addImage = [&](int index) {
        if (index >= 0 && !decoded.contains(index)) {
            const auto &part = source->images[index];
            auto image = pixelsLeft > 0 ? NoteImage::decode(part.bytes, part.mimeType) : QImage{};
            if (qint64(image.width()) * image.height() > pixelsLeft)
                image = {};
            decoded.insert(index, std::move(image));
        }
        const auto image = decoded.value(index);
        const auto pixels = qint64(image.width()) * image.height();
        if (pixels > 0 && pixels <= pixelsLeft) {
            pixelsLeft -= pixels;
            result.blocks.append(QVariantMap{{"kind", "image"}, {"picture", image}});
        } else {
            result.blocks.append(QVariantMap{{"kind", "missing"}});
        }
    };
    for (const auto &part : parts) {
        if (part.image)
            addImage(byId.value(part.cid, -1));
        else if (!part.html.isEmpty())
            result.blocks.append(QVariantMap{{"kind", "text"}, {"html", part.html}});
    }
    if (decoded.size() < source->images.size()) {
        result.blocks.append(QVariantMap{{"kind", "embedded"}});
        for (int i = 0; i < source->images.size(); ++i) {
            if (!decoded.contains(i))
                addImage(i);
        }
    }
    if (source->imageParts > source->images.size())
        result.blocks.append(QVariantMap{{"kind", "omitted"}});
    return result;
}

void NotePreview::clear()
{
    pending_.clear();
    busy_ = false;
    result_ = {};
    emit changed();
}

void NotePreview::load(NoteLibrary *library, const QString &id, const QString &revision)
{
    result_ = {};
    pending_ = library ? library->originalMessage(id, revision) : QByteArray{};
    busy_ = !pending_.isEmpty();
    if (busy_ && !running_)
        start();
    emit changed();
}

void NotePreview::start()
{
    // One worker and at most one waiting snapshot. Never hand a database
    // handle or a document pointer to the worker.
    running_ = true;
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher] {
        watcher->deleteLater();
        running_ = false;
        if (!pending_.isEmpty()) {
            start();
        } else if (busy_) {
            result_ = watcher->result();
            busy_ = false;
            emit changed();
        }
    });
    watcher->setFuture(QtConcurrent::run(&NotePreview::render, std::exchange(pending_, {})));
}

} // namespace HyprShelld

#include "note_preview.moc"
