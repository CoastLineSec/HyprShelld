#include "notepadd/print_queue.h"
#include "notepadd_print_server.h"

#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;
using namespace TestPrinter;

class NotepaddPrintQueueTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home_;
    int listener_ = -1;
    const QByteArray pdf_ = "%PDF-1.6\n" + QByteArray(33000, '\0') + "%%EOF\n";
    const QPageLayout page_{QPageSize(QPageSize::A4), QPageLayout::Landscape, {}};

private slots:
    void initTestCase()
    {
        QVERIFY(home_.isValid());
        const auto path = home_.filePath("cups.sock").toUtf8();
        QVERIFY(qputenv("HOME", home_.path().toUtf8()));
        QVERIFY(qputenv("CUPS_SERVERROOT", home_.path().toUtf8()));
        QVERIFY(qputenv("CUPS_SERVER", path));
        QVERIFY(qputenv("CUPS_ENCRYPTION", "Never"));
        qunsetenv("LPDEST");
        qunsetenv("PRINTER");
        cupsSetServer(path.constData());
        QCOMPARE(QByteArray(cupsServer()), path);
        listener_ = listenAt(path);
        QVERIFY(listener_ >= 0);
    }

    void cleanupTestCase()
    {
        if (listener_ >= 0)
            ::close(listener_);
    }

    void printerList()
    {
        QString error;
        auto listener = std::async(std::launch::async, serve, listener_, Reply::Accept);
        const auto printers = PrintQueue::printers(error);
        QCOMPARE(listener.get().jobs, 0);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(printers, QStringList({"Office", "Alpha", "Disabled", "Group"}));
    }

    void submit_data()
    {
        QTest::addColumn<int>("size");
        QTest::addColumn<QByteArray>("media");
        QTest::newRow("A4") << int(QPageSize::A4) << QByteArray("iso_a4_210x297mm");
        QTest::newRow("A5") << int(QPageSize::A5) << QByteArray("iso_a5_148x210mm");
        QTest::newRow("Letter") << int(QPageSize::Letter) << QByteArray("na_letter_8.5x11in");
        QTest::newRow("Legal") << int(QPageSize::Legal) << QByteArray("na_legal_8.5x14in");
    }

    void submit()
    {
        QFETCH(int, size);
        QFETCH(QByteArray, media);
        const auto paper = QPageSize(QPageSize::PageSizeId(size));
        const QPageLayout page{paper, QPageLayout::Landscape, {}};
        QString error;
        auto listener = std::async(std::launch::async, serve, listener_, Reply::Accept);
        const int id = PrintQueue::submit("Alpha", pdf_, page, 2, error);
        const auto request = listener.get();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(id, 41);
        QCOMPARE(request.jobs, 1);
        QCOMPARE(request.path, "/printers/Alpha");
        QCOMPARE(request.uri, "ipp://localhost/printers/Alpha");
        QCOMPARE(request.title, "Notepadd");
        QCOMPARE(request.format, "application/pdf");
        QCOMPARE(request.media, media);
        QCOMPARE(request.copies, 2);
        QVERIFY(!request.orientation);
        QCOMPARE(request.payload, pdf_);
    }

    void printerGroup()
    {
        QString error;
        auto listener = std::async(std::launch::async, serve, listener_, Reply::Accept);
        const QByteArray pdf = "%PDF-1.6\n%%EOF\n";
        const int id = PrintQueue::submit("Group", pdf, page_, PrintQueue::maxCopies, error);
        const auto request = listener.get();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(id, 41);
        QCOMPARE(request.jobs, 1);
        QCOMPARE(request.path, "/classes/Group");
        QCOMPARE(request.uri, "ipp://localhost/classes/Group");
        QCOMPARE(request.copies, PrintQueue::maxCopies);
        QCOMPARE(request.payload, pdf);
    }

    void invalidJob()
    {
        QString error;
        const QPageLayout unsupported{QPageSize(QPageSize::A3), QPageLayout::Portrait, {}};
        QCOMPARE(PrintQueue::submit("", pdf_, page_, 1, error), 0);
        QCOMPARE(PrintQueue::submit("Alpha", "not PDF", page_, 1, error), 0);
        QCOMPARE(PrintQueue::submit("Alpha", pdf_, page_, 0, error), 0);
        QCOMPARE(PrintQueue::submit("Alpha", pdf_, page_, PrintQueue::maxCopies + 1, error), 0);
        QCOMPARE(PrintQueue::submit("Alpha", pdf_, unsupported, 1, error), 0);
        QCOMPARE(PrintQueue::submit("Alpha", pdf_, {}, 1, error), 0);
        QVERIFY(!error.isEmpty());
    }

    void noFallback()
    {
        for (const auto *name : {"Removed", "Disabled", "Nearby"}) {
            QString error;
            auto listener = std::async(std::launch::async, serve, listener_, Reply::Accept);
            QCOMPARE(PrintQueue::submit(name, pdf_, page_, 1, error), 0);
            QCOMPARE(listener.get().jobs, 0);
            QVERIFY(!error.isEmpty());
        }
    }

    void neverRetry()
    {
        for (const auto reply : {Reply::Reject, Reply::MissingId, Reply::Disconnect}) {
            QString error;
            auto listener = std::async(std::launch::async, serve, listener_, reply);
            QCOMPARE(PrintQueue::submit("Alpha", pdf_, page_, 1, error), 0);
            const auto request = listener.get();
            QCOMPARE(request.jobs, 1);
            QCOMPARE(request.payload, pdf_);
            QVERIFY2(error.contains(reply == Reply::Reject ? "rejected" : "queue"), qPrintable(error));
        }
    }
};

QTEST_GUILESS_MAIN(NotepaddPrintQueueTest)
#include "notepadd_print_queue_test.moc"
