#include "files/media_preview.h"

#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

class FileMediaTest : public QObject {
    Q_OBJECT
    QQmlEngine engine;
    QTemporaryDir location;

    QImage read(const QString &path, QString kind = "image", bool small = true, int offset = 0, int limit = 0)
    {
        const auto encoded = QUrl::toPercentEncoding(path, {}, "_").replace('%', '_');
        const auto id = QString("%1/%2/%3/1/%4%5").arg(small ? "thumb" : "preview", kind)
            .arg(offset).arg(limit ? QString::number(limit) + "/" : QString(), QString::fromLatin1(encoded));
        return static_cast<QQuickImageProvider *>(engine.imageProvider("filesmedia"))->requestImage(id, nullptr, {});
    }
    static bool write(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(location.isValid());
        MediaPreview::install(&engine);
    }

    void localText()
    {
        const auto name = location.filePath("sample.txt");
        QVERIFY(write(name, "<b>Plain text</b>"));
        QCOMPARE(MediaPreview::text(name), "<b>Plain text</b>");
        QVERIFY(write(name, QByteArray("b\0c", 3)));
        QVERIFY(MediaPreview::text(name).isEmpty());
        QVERIFY(write(name, QByteArray(65536, 'x')));
        const auto preview = MediaPreview::text(name);
        QVERIFY(preview.endsWith("\n…"));
        QVERIFY(preview.size() < 33000);
        const auto link = location.filePath("link.txt");
        QVERIFY(QFile::link(name, link));
        QVERIFY(MediaPreview::text(link).isEmpty());
        QVERIFY(MediaPreview::text("/proc/self/status").isEmpty());
        const auto hidden = location.filePath(".hidden.txt");
        QVERIFY(write(hidden, "secret"));
        QVERIFY(MediaPreview::text(hidden).isEmpty());
    }

    void malformed()
    {
        const auto bad = location.filePath("bad.png");
        QVERIFY(write(bad, "invalid"));
        QCOMPARE(read(bad).size(), QSize(1, 1));
        QVERIFY(QFile::resize(bad, 1024LL * 1024 * 1024));
        QCOMPARE(read(bad).size(), QSize(1, 1));
        QCOMPARE(read(bad, "pdf", false).size(), QSize(1, 1));
        QCOMPARE(read(bad, "video", false, -1).size(), QSize(1, 1));
    }

    void images()
    {
        if (!QFile::exists("/usr/bin/ffmpeg"))
            QSKIP("ffmpeg is optional");
        const auto path = location.filePath("Sunset #% • 1.png");
        QImage image(960, 480, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(path));
        const auto first = read(path);
        QCOMPARE(first.size(), QSize(176, 88));
        QVERIFY(first.pixelColor(2, 2).red() > 200);
        QVERIFY(read(path, "image", false).width() > first.width());
        QVERIFY(QDir(location.path()).mkdir(".private"));
        const auto hidden = location.filePath(".private/photo.png");
        QVERIFY(image.save(hidden));
        QCOMPARE(read(hidden).size(), QSize(1, 1));
        const auto link = location.filePath("link.png");
        QVERIFY(QFile::link(path, link));
        QCOMPARE(read(link).size(), QSize(1, 1));
        QVERIFY(QFile::resize(path, (1 << 20) + 1));
        QCOMPARE(read(path, "image", true, 0, 2).size(), first.size());
        QCOMPARE(read(path, "image", true, 0, 1).size(), QSize(1, 1));
        QCOMPARE(read(path, "image", true, 0, 97).size(), QSize(1, 1));
        image.fill(Qt::green);
        QVERIFY(image.save(path));
        QVERIFY(read(path).pixelColor(2, 2).green() > 200);
    }

    void documents()
    {
        if (!QFile::exists("/usr/bin/pdftoppm"))
            QSKIP("pdftoppm unavailable");
        const auto path = location.filePath("paper.pdf");
        {
            QPdfWriter writer(path);
            QPainter painter(&writer);
            painter.fillRect(0, 0, writer.width(), writer.height(), Qt::blue);
            QVERIFY(writer.newPage());
            painter.fillRect(0, 0, writer.width(), writer.height(), Qt::red);
        }
        QCOMPARE(read(path, "pdf", true).size(), QSize(1, 1));
        const auto first = read(path, "pdf", false);
        QVERIFY(first.width() > 300 && first.height() <= 1200);
        QVERIFY(first.pixelColor(220, 220).blue() > 200);
        const auto second = read(path, "pdf", false, 1);
        QCOMPARE(second.size(), first.size());
        QVERIFY(second.pixelColor(220, 220).red() > 200);
        QCOMPARE(read(path, "pdf", false, 2).size(), QSize(1, 1));
    }

    void videos()
    {
        if (!QFile::exists("/usr/bin/ffmpeg"))
            QSKIP("ffmpeg is optional");
        const auto path = location.filePath("sample.mkv");
        QCOMPARE(QProcess::execute("/usr/bin/ffmpeg", {"-v", "error", "-nostdin", "-f", "lavfi", "-i",
                 "color=c=blue:s=320x160:d=2", "-c:v", "ffv1", path}), 0);
        QCOMPARE(read(path, "video").size(), QSize(176, 88));
        const auto frame = read(path, "video", false, 1);
        QVERIFY(frame.width() > 176 && frame.height() <= 1200);
        QVERIFY(frame.pixelColor(12, 12).blue() > 200);
    }
};

QTEST_MAIN(FileMediaTest)
#include "file_media_test.moc"
