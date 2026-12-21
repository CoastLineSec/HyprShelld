#include "notepadd/note_image.h"

#include <QBuffer>
#include <QImageReader>
#include <QTest>

using HyprShelld::NoteImage::decode;

namespace {

QByteArray sample(QSize size = {16, 8}, const char *format = "PNG")
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::cyan);
    image.setText("Description", "private caption");
    QByteArray bytes;
    QBuffer output(&bytes);
    if (!output.open(QIODevice::WriteOnly) || !image.save(&output, format))
        return {};
    return bytes;
}

} // namespace

class NotepaddImageTest final : public QObject {
    Q_OBJECT

private slots:
    void previewOnly()
    {
        const auto bytes = sample();
        QVERIFY(!bytes.isEmpty());
        const auto image = decode(bytes, "IMAGE/PNG");
        QCOMPARE(image.size(), QSize(16, 8));
        QCOMPARE(image.pixelColor(4, 4), QColor(Qt::cyan));
        QCOMPARE(image.format(), QImage::Format_ARGB32_Premultiplied);
        QVERIFY(image.textKeys().isEmpty());

        QImage alpha(2, 1, QImage::Format_ARGB32);
        alpha.fill(QColor(255, 0, 0, 128));
        QByteArray data;
        QBuffer output(&data);
        QVERIFY(output.open(QIODevice::WriteOnly));
        QVERIFY(alpha.save(&output, "PNG"));
        QCOMPARE(decode(data, "image/png").pixelColor(0, 0), alpha.pixelColor(0, 0));
    }

    void boundsAndOrientation()
    {
        QCOMPARE(decode(sample({2400, 1200}), "image/png").size(), QSize(1600, 800));
        QCOMPARE(decode(sample({800, 2400}), "image/png").size(), QSize(400, 1200));
        const auto jpeg = sample({2400, 1200}, "JPEG");
        QVERIFY(!jpeg.isEmpty());
        QCOMPARE(decode(jpeg, "image/jpeg").size(), QSize(1600, 800));
        // EXIF orientation 6 rotates this landscape photograph 90 degrees.
        const auto orientation = QByteArray::fromHex(
            "ffe1002245786966000049492a0008000000010012010300010000000600000000000000");
        const auto rotated = decode(QByteArray(jpeg).insert(2, orientation), "image/jpeg");
        QCOMPARE(rotated.size(), QSize(600, 1200));
        QVERIFY(rotated.textKeys().isEmpty());
    }

    void refusesUnsafeSizes()
    {
        for (const auto size : {QSize(8193, 10), QSize(10, 8193), QSize(4001, 4000)}) {
            const auto jpeg = sample(size, "JPEG");
            QVERIFY(!jpeg.isEmpty());
            QVERIFY(decode(jpeg, "image/jpeg").isNull());
        }
        const auto limit = QImageReader::allocationLimit();
        QVERIFY(decode(QByteArray(8 * 1024 * 1024 + 1, 'x'), "image/png").isNull());
        QCOMPARE(QImageReader::allocationLimit(), limit);
    }

    void rejectsPathsAndFormatConfusion()
    {
        const auto png = sample();
        const auto jpeg = sample({8, 8}, "JPEG");
        for (const auto &label : {"", "image/jpeg", "image/webp", "image/svg+xml",
                                  "application/octet-stream", "image/png;path=file:///tmp/other"})
            QVERIFY(decode(png, label).isNull());
        QVERIFY(decode(jpeg, "image/png").isNull());
        for (const auto &payload : {"", "/tmp/file.png", "file:///tmp/file.png",
                                    "https://example.invalid/x.png", "data:image/png;base64,AAAA",
                                    "<svg><image href='file:///tmp/x'/></svg>", "GIF89a"}) {
            QVERIFY(decode(payload, "image/png").isNull());
            QVERIFY(decode(payload, "image/jpeg").isNull());
            QVERIFY(decode(payload, "image/webp").isNull());
        }
    }

    void rejectsMalformedAndAnimatedPng()
    {
        const auto png = sample();
        QVERIFY(!png.isEmpty());
        QVERIFY(decode(png.chopped(1), "image/png").isNull());
        QVERIFY(decode(png + "trailing", "image/png").isNull());
        QVERIFY(decode(QByteArray(png).replace(8, 4, QByteArray(4, '\xff')), "image/png").isNull());
        QVERIFY(decode(sample({8, 8}, "JPEG").chopped(2), "image/jpeg").isNull());
        for (const auto &tag : {"acTL", "fcTL", "fdAT"}) {
            const auto frame = QByteArray(4, '\0') + tag + QByteArray(4, '\0');
            QVERIFY(decode(QByteArray(png).insert(33, frame), "image/png").isNull());
        }
    }

    void webpRequiresStaticPayloadAndHandler()
    {
        const auto pixels = QByteArray::fromHex(
            "524946461a000000574542505650384c0e0000002f01000000071011fd0f4444ff03");
        const auto preview = decode(pixels, "image/webp");
        if (QImageReader::supportedImageFormats().contains("webp"))
            QCOMPARE(preview.size(), QSize(2, 1));
        else
            QVERIFY(preview.isNull());
        QVERIFY(decode(pixels.chopped(2), "image/webp").isNull());
        for (const auto &tag : {"VP8X", "ANIM", "ANMF"})
            QVERIFY(decode(QByteArray(pixels).replace(12, 4, tag), "image/webp").isNull());
    }
};

QTEST_GUILESS_MAIN(NotepaddImageTest)
#include "notepadd_image_test.moc"
