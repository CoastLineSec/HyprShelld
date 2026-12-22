#include "notepadd/print_layout.h"

#include <QTextBlock>
#include <QTextDocument>
#include <QtTest>
#include <poppler-document.h>
#include <poppler-page.h>

#include <memory>
#include <thread>

using namespace HyprShelld::PrintLayout;

class NotepaddPrintLayoutTest final : public QObject {
    Q_OBJECT

    static Request sample()
    {
        Request job;
        job.text = QStringLiteral("Café by the river\n\nA morning walk.\n");
        job.header = QStringLiteral("Field notes");
        job.footer = QStringLiteral("Local copy");
        job.page = QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Portrait,
                               QMarginsF(18, 18, 18, 18), QPageLayout::Millimeter);
        return job;
    }

    static QString text(poppler::page &page)
    {
        const auto bytes = page.text().to_utf8();
        return QString::fromUtf8(bytes.data(), bytes.size()).simplified();
    }

private slots:
    void portrait()
    {
        const auto job = sample();
        QString error;
        const auto pdf = render(job, false, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(pdf.startsWith("%PDF-"));
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_raw_data(pdf.data(), pdf.size()));
        QVERIFY(doc);
        QCOMPARE(doc->pages(), 1);
        std::unique_ptr<poppler::page> first(doc->create_page(0));
        QVERIFY(first);
        const auto body = text(*first);
        QVERIFY(body.contains(job.header));
        QVERIFY(body.contains(job.footer));
        QVERIFY(body.contains("Café"));
        QVERIFY2(QString(body).remove(u' ').contains("1/1"), qPrintable(body));
    }

    void landscapeAndMargins()
    {
        auto job = sample();
        job.page = QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Landscape,
                               QMarginsF(32, 18, 12, 21), QPageLayout::Millimeter);
        job.header.clear();
        job.footer.clear();
        job.pageNumbers = false;
        job.text = QStringLiteral("<b>plain</b> before   after\n") + QStringLiteral("River walk. ").repeated(500);
        QString error;
        const auto pdf = render(job, false, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_raw_data(pdf.data(), pdf.size()));
        QVERIFY(doc && doc->pages() > 1);
        QVERIFY(doc->get_title().empty());
        const auto area = job.page.paintRect(QPageLayout::Point);
        for (int i = 0; i < doc->pages(); ++i) {
            std::unique_ptr<poppler::page> sheet(doc->create_page(i));
            QVERIFY(sheet);
            QCOMPARE(sheet->page_rect().width(), 792);
            QCOMPARE(sheet->page_rect().height(), 612);
            const auto body = text(*sheet);
            if (!i)
                QVERIFY(body.contains("<b>plain</b>"));
            QVERIFY(!body.contains("Field notes"));
            QVERIFY(!body.contains("Local copy"));
            QVERIFY(!body.contains(QChar('0' + i + 1)));
            const auto boxes = sheet->text_list();
            QVERIFY(!boxes.empty());
            for (const auto &box : boxes) {
                const auto bounds = box.bbox();
                QVERIFY(bounds.left() >= area.left() - 2 && bounds.top() >= area.top() - 2);
                QVERIFY(bounds.right() <= area.right() + 2 && bounds.bottom() <= area.bottom() + 2);
            }
        }
    }

    void wrappedLineNumbers()
    {
        auto job = sample();
        job.page = QPageLayout(QPageSize(QPageSize::A5), QPageLayout::Portrait,
                               QMarginsF(24, 21, 15, 25), QPageLayout::Millimeter);
        job.code = job.lineNumbers = true;
        job.firstLine = 271;
        job.spacing = 135;
        job.text = QString(13009, u'x') + "\n\n\treturn y\n";
        QString error;
        const auto pdf = render(job, false, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_raw_data(pdf.data(), pdf.size()));
        QVERIFY(doc && doc->pages() > 3);
        QString combined;
        for (int i = 0; i < doc->pages(); ++i) {
            std::unique_ptr<poppler::page> sheet(doc->create_page(i));
            QVERIFY(sheet);
            auto body = text(*sheet);
            QVERIFY(body.contains(job.header));
            QVERIFY(body.contains(job.footer));
            QVERIFY(body.remove(u' ').contains(QStringLiteral("%1/%2").arg(i + 1).arg(doc->pages())));
            combined += body;
        }
        QCOMPARE(combined.count(u'x'), 13009);
        QCOMPARE(combined.count("271"), 1);
        QCOMPARE(combined.count("272"), 1);
        QCOMPARE(combined.count("273"), 1);
        QVERIFY(!combined.contains("274"));
        QVERIFY(combined.contains("returny"));
    }

    void selectedCodeSnapshot()
    {
        auto job = sample();
        job.code = true;
        job.text = "const area = 24;";
        {
            QTextDocument original;
            original.setPlainText("before\n" + job.text + "\nafter");
            QTextCharFormat token, overlay;
            token.setForeground(QColor("#b7ddff"));
            token.setBackground(Qt::yellow);
            token.setFontUnderline(true);
            overlay.setBackground(Qt::cyan);
            original.begin().layout()->setFormats({{0, 6, token}});
            original.begin().next().layout()->setFormats({{0, 5, token}, {6, 4, overlay}});
            original.lastBlock().layout()->setFormats({{0, 5, token}});
            captureSyntax(job, &original, 7);
            QCOMPARE(job.syntax.size(), 1);
            QCOMPARE(job.syntax.first().start, 0);
            QCOMPARE(job.syntax.first().end, 5);
            QVERIFY(qGray(job.syntax.first().color) < 120);
        }
        QString error;
        QByteArray pdf;
        std::thread worker([&] { pdf = render(job, false, error); });
        worker.join();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_raw_data(pdf.data(), pdf.size()));
        QVERIFY(doc);
        std::unique_ptr<poppler::page> sheet(doc->create_page(0));
        QVERIFY(sheet);
        const auto body = text(*sheet);
        QVERIFY(!body.contains("before") && !body.contains("after"));
        QVERIFY(body.contains(job.text));
        captureSyntax(job, nullptr, 0);
        QVERIFY(job.syntax.isEmpty());
    }

    void formattedMarkdown()
    {
        auto job = sample();
        job.text = "# Raw source text";
        job.markdownHtml = "<h1>A river walk</h1><p><strong>Morning</strong> by the bridge</p>"
                           "<ul><li>☑ Pack</li><li>☐ Depart</li></ul>"
                           "<pre style='white-space:pre-wrap'><span style='color:#d73a49'>def</span> walk():\n"
                           "    return 'trail'</pre><table width='100%' border='1' cellspacing='0' cellpadding='5'>";
        for (int i = 0; i < 80; ++i)
            job.markdownHtml += QStringLiteral("<tr><td>Point</td><td>Stop%1</td></tr>").arg(i);
        job.markdownHtml += "</table><p>First marker " + QString(13009, u'x') + " Last marker</p>";
        QString error;
        QByteArray pdf;
        std::unique_ptr<QThread> worker(QThread::create([&] { pdf = render(job, false, error); }));
        worker->start();
        QVERIFY(worker->wait());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_raw_data(pdf.data(), pdf.size()));
        QVERIFY(doc && doc->pages() > 3);
        QString combined;
        for (int i = 0; i < doc->pages(); ++i) {
            std::unique_ptr<poppler::page> sheet(doc->create_page(i));
            QVERIFY(sheet);
            auto body = text(*sheet);
            QVERIFY(body.contains(job.header));
            QVERIFY(body.contains(job.footer));
            combined += body;
            QVERIFY(body.remove(u' ').contains(QStringLiteral("%1/%2").arg(i + 1).arg(doc->pages())));
        }
        QVERIFY(!combined.contains("Raw source"));
        for (const auto *expected : {"A river walk", "Morning", "Pack", "Depart", "walk()", "trail",
                                     "Stop79", "First marker", "Last marker"})
            QVERIFY2(combined.contains(expected), expected);
        QCOMPARE(combined.count("Point"), 80);
        QCOMPARE(combined.count(u'x'), 13009);
        QVERIFY(render(job, true, error).isEmpty());
    }

    void splitBlocks_data()
    {
        QTest::addColumn<QString>("markup");
        QTest::newRow("paragraph") << QString("<p><b>%1</b></p>");
        QTest::newRow("list") << QString("<ol><li>%1</li><li>End</li></ol>");
        QTest::newRow("code") << QString("<pre style='white-space:pre-wrap'>%1</pre>");
        QTest::newRow("table") << QString("<table width='100%' border='1'><tr><td>%1</td><td>June</td></tr></table>");
    }

    void splitBlocks()
    {
        QFETCH(QString, markup);
        auto job = sample();
        job.size = 30;
        job.spacing = 172;
        job.markdownHtml = "<p>Start</p>" + markup.arg(QString(8138, u'x')) + "<p>Finish</p>";
        QString error;
        const auto pdf = render(job, false, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_raw_data(pdf.data(), pdf.size()));
        QVERIFY(doc && doc->pages() >= 3);
        QString all;
        for (int i = 0; i < doc->pages(); ++i) {
            std::unique_ptr<poppler::page> sheet(doc->create_page(i));
            QVERIFY(sheet);
            const auto body = text(*sheet);
            QVERIFY(body.contains(job.header) && body.contains(job.footer));
            QVERIFY(body.contains('x') || body.contains("Finish") || body.contains("End"));
            all += body;
        }
        QCOMPARE(all.count(u'x'), 8138);
        QCOMPARE(all.count("Start"), 1);
        QCOMPARE(all.count("Finish"), 1);
        if (markup.contains("<ol>")) {
            QCOMPARE(all.count("1."), 1);
            QCOMPARE(all.count("2."), 1);
        }
    }

    void cancellationAndLimits()
    {
        auto job = sample();
        QString error = "previous error";
        QVERIFY(render(job, true, error).isEmpty());
        QVERIFY(error.isEmpty());
        job.page = {};
        QVERIFY(render(job, false, error).isEmpty());
        QVERIFY(!error.isEmpty());
        job = sample();
        job.text = QString(1, QChar(0xd800));
        QVERIFY(render(job, false, error).isEmpty());
        QVERIFY(!error.isEmpty());
        job.text = QString(2 * 1024 * 1024 + 1, u'X');
        QVERIFY(render(job, false, error).isEmpty());
        QVERIFY(!error.isEmpty());
        job.page = QPageLayout(QPageSize(QPageSize::A5), QPageLayout::Landscape,
                               QMarginsF(50, 50, 50, 50), QPageLayout::Millimeter);
        job.text = QString(maxPages * 8, u'\n');
        job.size = 40;
        job.spacing = 200;
        QVERIFY(render(job, false, error).isEmpty());
        QVERIFY(error.contains(QString::number(maxPages)));
    }
};

QTEST_MAIN(NotepaddPrintLayoutTest)
#include "notepadd_print_layout_test.moc"
