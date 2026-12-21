#include "notepadd/note_image.h"

#include <QBuffer>
#include <QColorSpace>
#include <QImageReader>
#include <QTest>

using HyprShelld::NoteImage::decode;
using HyprShelld::NoteImage::decodeFull;

namespace {

QByteArray encode(const QImage &image, const char *format = "PNG")
{
    QByteArray bytes;
    QBuffer output(&bytes);
    if (!output.open(QIODevice::WriteOnly) || !image.save(&output, format))
        return {};
    return bytes;
}

QByteArray sample(QSize size = {16, 8}, const char *format = "PNG")
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::cyan);
    image.setText("Description", "private caption");
    return encode(image, format);
}

bool rejected(const QByteArray &bytes, const QByteArray &mimeType)
{
    return decode(bytes, mimeType).isNull() && decodeFull(bytes, mimeType).isNull();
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
        QCOMPARE(decode(encode(alpha), "image/png").pixelColor(0, 0), alpha.pixelColor(0, 0));
    }

    void fullResolutionKeepsAlphaAndPrecision()
    {
        QImage source(2048, 2, QImage::Format_RGBA64);
        source.fill(QColor::fromRgba64(0x0367, 0xaaa3, 0xf0f1, 0x0123));
        source.setPixelColor(2047, 1, QColor::fromRgba64(0xbeef, 0x1267, 0xab05, 0x8931));
        source.setColorSpace(QColorSpace::SRgb);
        source.setText("Comment", "private details");
        source.setDotsPerMeterX(12345);
        const auto bytes = encode(source);
        const auto full = decodeFull(bytes, "image/png");
        QCOMPARE(full.size(), source.size());
        QCOMPARE(full.depth(), 64);
        QCOMPARE(full.pixelColor(0, 0), source.pixelColor(0, 0));
        QCOMPARE(full.pixelColor(2047, 1), source.pixelColor(2047, 1));
        QVERIFY(full.textKeys().isEmpty());
        QVERIFY(!full.colorSpace().isValid());
        QVERIFY(full.dotsPerMeterX() != source.dotsPerMeterX());
    }

    void fullResolutionKeepsPalette()
    {
        QImage source(3, 2, QImage::Format_Indexed8);
        source.setColorTable({qRgb(240, 21, 43), qRgb(4, 201, 230)});
        source.fill(0);
        source.setPixel(2, 1, 1);
        const auto full = decodeFull(encode(source), "image/png");
        QCOMPARE(full.size(), source.size());
        QCOMPARE(full.pixelColor(0, 0), source.pixelColor(0, 0));
        QCOMPARE(full.pixelColor(2, 1), source.pixelColor(2, 1));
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
        const auto oriented = QByteArray(jpeg).insert(2, orientation);
        const auto rotated = decode(oriented, "image/jpeg");
        QCOMPARE(rotated.size(), QSize(600, 1200));
        QVERIFY(rotated.textKeys().isEmpty());
        const auto full = decodeFull(oriented, "image/jpeg");
        QCOMPARE(full.size(), QSize(1200, 2400));
        QVERIFY(full.textKeys().isEmpty());
    }

    void refusesUnsafeSizes()
    {
        for (const auto size : {QSize(8193, 10), QSize(10, 8193), QSize(4001, 4000)}) {
            const auto jpeg = sample(size, "JPEG");
            QVERIFY(!jpeg.isEmpty());
            QVERIFY(rejected(jpeg, "image/jpeg"));
        }
        const auto limit = QImageReader::allocationLimit();
        QVERIFY(rejected(QByteArray(8 * 1024 * 1024 + 1, 'x'), "image/png"));
        QCOMPARE(QImageReader::allocationLimit(), limit);
    }

    void rejectsPathsAndFormatConfusion()
    {
        const auto png = sample();
        const auto jpeg = sample({8, 8}, "JPEG");
        for (const auto &label : {"", "image/jpeg", "image/webp", "image/svg+xml",
                                  "application/octet-stream", "image/png;path=file:///tmp/other"})
            QVERIFY(rejected(png, label));
        QVERIFY(rejected(jpeg, "image/png"));
        for (const auto &payload : {"", "/tmp/file.png", "file:///tmp/file.png",
                                    "https://example.invalid/x.png", "data:image/png;base64,AAAA",
                                    "<svg><image href='file:///tmp/x'/></svg>", "GIF89a"}) {
            QVERIFY(rejected(payload, "image/png"));
            QVERIFY(rejected(payload, "image/jpeg"));
            QVERIFY(rejected(payload, "image/webp"));
        }
    }

    void rejectsMalformedAndAnimatedPng()
    {
        const auto png = sample();
        QVERIFY(!png.isEmpty());
        QVERIFY(rejected(png.chopped(1), "image/png"));
        QVERIFY(rejected(png + "trailing", "image/png"));
        QVERIFY(rejected(QByteArray(png).replace(8, 4, QByteArray(4, '\xff')), "image/png"));
        QVERIFY(rejected(sample({8, 8}, "JPEG").chopped(2), "image/jpeg"));
        for (const auto &tag : {"acTL", "fcTL", "fdAT"}) {
            const auto frame = QByteArray(4, '\0') + tag + QByteArray(4, '\0');
            QVERIFY(rejected(QByteArray(png).insert(33, frame), "image/png"));
        }
    }

    void webpRequiresStaticPayloadAndHandler()
    {
        const auto pixels = QByteArray::fromHex(
            "524946461a000000574542505650384c0e0000002f01000000071011fd0f4444ff03");
        if (QImageReader::supportedImageFormats().contains("webp")) {
            QCOMPARE(decode(pixels, "image/webp").size(), QSize(2, 1));
            QCOMPARE(decodeFull(pixels, "image/webp").size(), QSize(2, 1));
        } else {
            QVERIFY(rejected(pixels, "image/webp"));
        }
        QVERIFY(rejected(pixels.chopped(2), "image/webp"));
        for (const auto &tag : {"VP8X", "ANIM", "ANMF"})
            QVERIFY(rejected(QByteArray(pixels).replace(12, 4, tag), "image/webp"));
    }
};

QTEST_GUILESS_MAIN(NotepaddImageTest)
#include "notepadd_image_test.moc"
