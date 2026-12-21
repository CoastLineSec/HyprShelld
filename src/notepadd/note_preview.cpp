#include "note_preview.h"

#include "accountsd/fastmail_note_mime.h"
#include "local_note_images.h"
#include "note_image.h"
#include "note_markup.h"
#include "text_document.h"

#include <QClipboard>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QMimeData>
#include <QPainter>
#include <QQuickPaintedItem>
#include <QUuid>
#include <QtConcurrentRun>

#include <cmath>
#include <utility>

namespace HyprShelld {
namespace {

// Only decoded pixels cross into the scene. The image never has a URL.
class NotePicture : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QImage picture READ picture WRITE setPicture NOTIFY pictureChanged)
    Q_PROPERTY(QRectF target READ target WRITE setTarget NOTIFY targetChanged)

public:
    QImage picture() const { return image_; }

    void setPicture(const QImage &image)
    {
        image_ = image;
        setImplicitSize(image.width(), image.height());
        update();
        emit pictureChanged();
    }

    QRectF target() const { return target_; }

    void setTarget(const QRectF &rect)
    {
        if (target_ == rect)
            return;
        target_ = rect;
        update();
        emit targetChanged();
    }

    void paint(QPainter *painter) override
    {
        if (image_.isNull())
            return;
        // Keep the backing texture bounded by the viewport even at high zoom.
        const auto target = target_.isEmpty() ? boundingRect() : target_;
        const auto visible = target.intersected(boundingRect());
        if (visible.isEmpty())
            return;
        const auto scaleX = image_.width() / target.width();
        const auto scaleY = image_.height() / target.height();
        const QRectF source((visible.x() - target.x()) * scaleX, (visible.y() - target.y()) * scaleY,
                            visible.width() * scaleX, visible.height() * scaleY);
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(visible, image_, source);
    }

signals:
    void pictureChanged();
    void targetChanged();

private:
    QImage image_;
    QRectF target_;
};

} // namespace

void registerNotePreviewTypes()
{
    qmlRegisterType<NotePreview>("HyprShelld.NoteReader", 1, 0, "NotePreview");
    qmlRegisterType<NotePicture>("HyprShelld.NoteReader", 1, 0, "NotePicture");
    qmlRegisterType<LocalNoteImages>("HyprShelld.NoteReader", 1, 0, "LocalNoteImages");
}

NotePreview::Result NotePreview::render(const QByteArray &message)
{
    const auto source = Accounts::FastmailNoteMime::preview(message);
    if (!source)
        return {};
    const auto parts = NoteMarkup::parse(source->body, source->html);
    if (parts.isEmpty())
        return {};

    Result result{source->title, {}, {}};
    QHash<QString, int> byId;
    for (int i = 0; i < source->images.size(); ++i) {
        const auto &id = source->images[i].cid;
        if (!id.isEmpty())
            byId.insert(id, i);
    }

    // Reserve room for each distinct image so a large or repeated picture
    // cannot make later originals inaccessible. Zoom uses the original bytes.
    QHash<int, QImage> decoded;
    QHash<int, QString> keys;
    qint64 pixelsLeft = 8 * 1024 * 1024;
    const auto share = pixelsLeft / qMax<qsizetype>(1, source->images.size());
    auto addImage = [&](int index) {
        if (index >= 0 && !decoded.contains(index)) {
            const auto &part = source->images[index];
            auto image = NoteImage::decode(part.bytes, part.mimeType);
            const auto pixels = qint64(image.width()) * image.height();
            if (pixels > share) {
                const auto ratio = std::sqrt(double(share) / pixels);
                image = image.scaled(int(image.width() * ratio), int(image.height() * ratio),
                                     Qt::KeepAspectRatio, Qt::SmoothTransformation);
            }
            decoded.insert(index, std::move(image));
        }
        const auto image = decoded.value(index);
        const auto pixels = qint64(image.width()) * image.height();
        const auto reserved = share * (source->images.size() - decoded.size());
        if (pixels > 0 && pixels <= pixelsLeft - reserved) {
            pixelsLeft -= pixels;
            if (!keys.contains(index)) {
                // Identify a part within this snapshot only. A stale file picker
                // must never export a new note's image at the same position.
                const auto key = QUuid::createUuid().toString(QUuid::WithoutBraces);
                const auto &part = source->images[index];
                keys.insert(index, key);
                result.images.insert(key, Original{part.bytes, part.mimeType, image});
            }
            result.blocks.append(QVariantMap{{"kind", "image"}, {"imageKey", keys.value(index)}});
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
    schedule({});
}

void NotePreview::load(NoteLibrary *library, const QString &id, const QString &revision)
{
    const auto message = library ? library->originalMessage(id, revision) : QByteArray{};
    if (message.isEmpty())
        return clear();
    schedule([message] { return render(message); });
}

void NotePreview::loadLocal(QList<NoteLibrary::Image> images)
{
    if (images.isEmpty())
        return clear();
    schedule([images = std::move(images)] {
        Result result;
        for (const auto &image : images) {
            auto thumb = NoteImage::decode(image.bytes, image.mimeType);
            result.blocks.append(QVariantMap{{"kind", thumb.isNull() ? "missing" : "image"},
                                             {"imageKey", image.id}, {"caption", image.caption}});
            if (thumb.isNull())
                continue;
            if (thumb.width() > 320 || thumb.height() > 200)
                thumb = thumb.scaled(320, 200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            result.images.insert(image.id, Original{image.bytes, image.mimeType, thumb});
        }
        return result;
    });
}

int NotePreview::localIndex(const QString &key) const
{
    for (int i = 0; i < result_.blocks.size(); ++i) {
        const auto block = result_.blocks.at(i).toMap();
        if (block.contains("caption") && block.value("imageKey") == key)
            return i;
    }
    return -1;
}

// Metadata changes leave the decoded thumbnails and any open viewer intact.
void NotePreview::moveLocalImage(int from, int to)
{
    if (from != to) {
        result_.blocks.move(from, to);
        emit changed();
    }
}

void NotePreview::setLocalCaption(int index, const QString &caption)
{
    auto block = result_.blocks.at(index).toMap();
    if (block.value("caption") != caption) {
        block.insert("caption", caption);
        result_.blocks[index] = block;
        emit changed();
    }
}

QImage NotePreview::thumbnail(const QString &key) const
{
    // A ListView can create delegates long after the QML model was evaluated.
    // Keep pixels in the preview until a visible tile requests them by ID.
    const auto entry = result_.images.constFind(key);
    return entry == result_.images.cend() ? QImage{} : entry->thumbnail;
}

void NotePreview::schedule(std::function<Result()> work)
{
    closeImage();
    result_ = {};
    pending_ = std::move(work);
    busy_ = bool(pending_);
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
        if (pending_) {
            start();
        } else if (busy_) {
            result_ = watcher->result();
            busy_ = false;
            emit changed();
        }
    });
    watcher->setFuture(QtConcurrent::run(std::exchange(pending_, {})));
}

bool NotePreview::openImage(const QString &key)
{
    if (!result_.images.contains(key))
        return false;
    imageKey_ = key;
    fullImage_ = {};
    if (!decoding_)
        decodeImage();
    emit imageChanged();
    return true;
}

void NotePreview::closeImage()
{
    if (imageKey_.isEmpty())
        return;
    imageKey_.clear();
    fullImage_ = {};
    emit imageChanged();
}

void NotePreview::decodeImage()
{
    decoding_ = true;
    auto *watcher = new QFutureWatcher<QImage>(this);
    connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, key = imageKey_] {
        decoding_ = false;
        watcher->deleteLater();
        if (imageKey_ == key) {
            fullImage_ = watcher->result();
            emit imageChanged();
        } else if (!imageKey_.isEmpty()) {
            // Only the most recent selection needs a full-size decode.
            decodeImage();
        }
    });
    const auto &image = result_.images.constFind(imageKey_).value();
    watcher->setFuture(QtConcurrent::run(&NoteImage::decodeFull, image.bytes, image.mimeType));
}

QString NotePreview::imageSuffix() const
{
    const auto type = result_.images.value(imageKey_).mimeType;
    if (type == "image/jpeg")
        return "jpg";
    if (type == "image/png")
        return "png";
    return type == "image/webp" ? "webp" : QString{};
}

const NotePreview::Original *NotePreview::selectedImage(const QString &key) const
{
    if (imageKey_ != key || fullImage_.isNull())
        return nullptr;
    const auto it = result_.images.constFind(key);
    return it == result_.images.cend() ? nullptr : &it.value();
}

QString NotePreview::copyImage(const QString &key) const
{
    const auto *image = selectedImage(key);
    if (!image)
        return tr("Reopen the image before copying it.");
    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return tr("The clipboard is unavailable.");
    auto *data = new QMimeData;
    data->setData(QString::fromLatin1(image->mimeType), image->bytes);
    data->setImageData(fullImage_);
    clipboard->setMimeData(data);
    return {};
}

QString NotePreview::saveImage(const QString &key, const QUrl &file) const
{
    const auto *image = selectedImage(key);
    if (!image)
        return tr("This image is no longer open. Reopen it and try again.");
    return TextDocument::saveOriginalImage(file, image->bytes, image->mimeType);
}

} // namespace HyprShelld

#include "note_preview.moc"
