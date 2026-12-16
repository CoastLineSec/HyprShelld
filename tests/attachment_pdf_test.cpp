#include "email/attachment_pdf.h"
#include "email_attachment.h"

#include <QImage>
#include <QTest>

using namespace HyprShelld;
using namespace Qt::StringLiterals;

namespace {

// A small in-memory PDF with a red lower-left quadrant on each page.
QByteArray samplePdf(const QList<QByteArray> &pages, bool locked = false)
{
    const QByteArray paint("1 0 0 rg 0 0 100 200 re f");
    QByteArray kids;
    QList<QByteArray> objects{
        "<< /Type /Catalog /Pages 2 0 R >>", {},
        "<< /Length " + QByteArray::number(paint.size()) + " >>\nstream\n" + paint + "\nendstream"};
    for (const auto &page : pages) {
        kids += QByteArray::number(objects.size() + 1) + " 0 R ";
        objects.append("<< /Type /Page /Parent 2 0 R /Contents 3 0 R /Resources <<>> " + page + " >>");
    }
    objects[1] = "<< /Type /Pages /Count " + QByteArray::number(pages.size()) + " /Kids [" + kids + "] >>";
    QByteArray trailer;
    if (locked) {
        objects.append("<< /Filter /Standard /V 1 /R 2 /P -4 /U <" + QByteArray(64, '0')
                       + "> /O <" + QByteArray(64, 'f') + "> >>");
        trailer = " /Encrypt " + QByteArray::number(objects.size()) + " 0 R /ID [<1234><1234>]";
    }
    const auto size = QByteArray::number(objects.size() + 1);
    QByteArray pdf = "%PDF-1.4\n";
    QByteArray xref = "xref\n0 " + size + "\n0000000000 65535 f \n";
    for (qsizetype i = 0; i < objects.size(); ++i) {
        xref += QByteArray::number(pdf.size()).rightJustified(10, '0') + " 00000 n \n";
        pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects.at(i) + "\nendobj\n";
    }
    return pdf + xref + "trailer\n<< /Size " + size + " /Root 1 0 R" + trailer
        + " >>\nstartxref\n" + QByteArray::number(pdf.size()) + "\n%%EOF\n";
}

} // namespace

class AttachmentPdfTest final : public QObject {
    Q_OBJECT

private slots:
    void rendersRequestedPage();
    void rejectsInvalidDocumentsAndPages();
};

void AttachmentPdfTest::rendersRequestedPage()
{
    const QByteArray box = "/MediaBox [0 0 200 400]";
    const auto pdf = samplePdf({box, box + " /Rotate 90", box + " /Rotate 180", box + " /Rotate 270"});
    const QList<QPoint> red{{1, 3}, {1, 1}, {3, 1}, {3, 3}};
    for (int i = 0; i < red.size(); ++i) {
        const auto result = attachmentPdfPreview(pdf, i);
        QCOMPARE(result.size(), 3);
        QCOMPARE(result.value(u"page"_s).toInt(), i);
        QCOMPARE(result.value(u"pageCount"_s).toInt(), 4);
        const auto url = result.value(u"image"_s).toString();
        QVERIFY(url.startsWith(u"data:image/png;base64,"));
        const auto image = QImage::fromData(QByteArray::fromBase64(url.section(u',', 1).toLatin1()), "PNG");
        QCOMPARE(image.size(), i % 2 ? QSize(1440, 720) : QSize(720, 1440));
        const QPoint pixel(image.width() * red[i].x() / 4, image.height() * red[i].y() / 4);
        QCOMPARE(image.pixelColor(pixel), QColor(Qt::red));
        QCOMPARE(image.pixelColor(image.width() - pixel.x(), image.height() - pixel.y()), QColor(Qt::white));
    }
}

void AttachmentPdfTest::rejectsInvalidDocumentsAndPages()
{
    const QByteArray box = "/MediaBox [0 0 200 400]";
    const auto pdf = samplePdf({box});
    const auto invalid = attachmentPdfPreview("%PDF-1.7\n", 0);
    QVERIFY(!invalid.value(u"error"_s).toString().isEmpty());
    QCOMPARE(invalid.size(), 1);
    QCOMPARE(attachmentPdfPreview(pdf, -1), invalid);
    QCOMPARE(attachmentPdfPreview(pdf, 1), invalid);
    QCOMPARE(attachmentPdfPreview(samplePdf({"/MediaBox [0 0 14401 400]"}), 0), invalid);
    QCOMPARE(attachmentPdfPreview(pdf + QByteArray(EmailAttachment::maxFileBytes, ' '), 0), invalid);
    const auto locked = attachmentPdfPreview(samplePdf({box}, true), 0);
    QVERIFY(locked.value(u"error"_s).toString().contains(u"password"));
    QVERIFY(!locked.contains(u"image"_s));
    const auto longPdf = attachmentPdfPreview(samplePdf(QList<QByteArray>(1001, box)), 0);
    QVERIFY(longPdf.value(u"error"_s).toString().contains(u"too many pages"));
    QVERIFY(!longPdf.contains(u"image"_s));
}

QTEST_GUILESS_MAIN(AttachmentPdfTest)
#include "attachment_pdf_test.moc"
