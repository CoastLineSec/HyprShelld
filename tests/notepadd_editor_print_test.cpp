#include "notepadd/editor_tabs.h"

#include <QTemporaryDir>
#include <QtTest>
#include <poppler-document.h>
#include <poppler-page.h>

using namespace HyprShelld;

class NotepaddEditorPrintTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

    static QString contents(const QString &path)
    {
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_file(path.toStdString()));
        if (!doc)
            return {};
        QString text;
        for (int i = 0; i < doc->pages(); ++i) {
            std::unique_ptr<poppler::page> page(doc->create_page(i));
            if (!page)
                return {};
            const auto utf8 = page->text().to_utf8();
            text += QString::fromUtf8(utf8.data(), utf8.size());
        }
        return text;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid());
        for (auto *key : {"HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME"})
            QVERIFY(qputenv(key, home.path().toUtf8()));
    }

    void selectionAndReplace()
    {
        EditorTabs tabs;
        const QString note = "Hidden text 🌿\nprint('Visible')\nPrivate content";
        tabs.current()->setText(note);
        auto *job = tabs.printing();
        job->begin(true, "monospace", note.indexOf("print"), note.lastIndexOf('\n'));
        QVERIFY(job->hasSelection());
        job->configure({{"selection", true}, {"lineNumbers", true}, {"header", "Sample"},
                        {"footer", "Local"}, {"paper", 1}, {"landscape", true}});
        QTRY_VERIFY(job->ready());
        QCOMPARE(job->count(), 1);
        QVERIFY(job->image().width() > job->image().height());
        const auto url = QUrl::fromLocalFile(home.filePath("excerpt.pdf"));
        job->exportPdf(url);
        QTRY_VERIFY(!job->saving());
        QVERIFY2(job->error().isEmpty(), qPrintable(job->error()));
        const auto excerpt = contents(url.toLocalFile());
        for (const auto *value : {"Sample", "Local", "2", "Visible"})
            QVERIFY2(excerpt.contains(value), qPrintable(excerpt));
        QVERIFY(!excerpt.contains("Hidden") && !excerpt.contains("Private"));
        job->configure({{"selection", false}, {"pageNumbers", false}});
        QTRY_VERIFY(job->ready());
        QVERIFY(job->image().width() < job->image().height());
        QSignalSpy asked(job, &EditorPrint::confirmOverwrite);
        job->exportPdf(url);
        QTRY_COMPARE(asked.count(), 1);
        QVERIFY(!job->ready());
        QCOMPARE(job->destination(), url.toLocalFile());
        job->replacePdf(false);
        QVERIFY(job->ready());
        QCOMPARE(contents(url.toLocalFile()), excerpt);
        job->exportPdf(url);
        QTRY_COMPARE(asked.count(), 2);
        job->replacePdf(true);
        QTRY_VERIFY(job->ready());
        const auto complete = contents(url.toLocalFile());
        QVERIFY(complete.contains("Hidden") && complete.contains("Private"));
        QVERIFY(!complete.contains("Sample"));
        QCOMPARE(tabs.current()->text(), note);
        QVERIFY(tabs.modified());
        job->clear();
        QVERIFY(job->image().isNull() && job->destination().isEmpty());
    }

    void markdownSelection()
    {
        EditorTabs tabs;
        const QString note = "Hidden text\n# North trail\n\n**Field notes**\n\n![Map](https://example.org/blocked)\nPrivate";
        tabs.current()->setText(note);
        auto *job = tabs.printing();
        job->begin(true, "monospace", note.indexOf('#'), note.lastIndexOf('\n'));
        job->configure({{"selection", true}, {"markdown", true}, {"lineNumbers", true}, {"pageNumbers", false}});
        QTRY_VERIFY(job->ready());
        const auto url = QUrl::fromLocalFile(home.filePath("rendered.pdf"));
        job->exportPdf(url);
        QTRY_VERIFY(!job->saving());
        const auto excerpt = contents(url.toLocalFile());
        for (const auto *value : {"North", "Field", "[Map]"})
            QVERIFY2(excerpt.contains(value), qPrintable(excerpt));
        for (const auto *value : {"Hidden", "Private", "blocked", "#", "**", "2"})
            QVERIFY2(!excerpt.contains(value), qPrintable(excerpt));
        QCOMPARE(tabs.current()->text(), note);
        QVERIFY(tabs.modified());
    }

    void navigationAndInvalidation()
    {
        EditorTabs tabs;
        auto *job = tabs.printing();
        tabs.current()->setText(QString("walking by the river\n").repeated(200) + "End of book");
        job->begin(false, "sans-serif", 0, 0);
        job->configure({});
        QVERIFY(job->rendering());
        QVERIFY(!job->ready());
        QTRY_VERIFY(job->ready());
        const auto count = job->count();
        QVERIFY(count >= 3);
        const auto first = job->image();
        job->goTo(count + 1);
        QCOMPARE(job->page(), 1);
        job->goTo(count);
        QTRY_VERIFY(job->ready());
        QCOMPARE(job->page(), count);
        QVERIFY(job->image() != first);
        const auto url = QUrl::fromLocalFile(home.filePath("book.pdf"));
        job->exportPdf(url);
        QTRY_VERIFY(job->ready());
        const auto book = contents(url.toLocalFile());
        QVERIFY(book.contains("walking") && book.contains("End of book"));
        job->goTo(1);
        tabs.current()->setText("New text");
        QVERIFY(!job->error().isEmpty() && !job->ready());
        job->exportPdf(url);
        QCOMPARE(job->destination(), QString());
        job->begin(false, "sans-serif", 0, 0);
        job->configure({{"selection", true}});
        QTRY_VERIFY(!job->rendering());
        QVERIFY(!job->ready() && !job->error().isEmpty());
        job->configure({{"paper", 99}});
        QTRY_VERIFY(!job->rendering());
        QVERIFY(!job->ready() && !job->error().isEmpty());
        job->configure({});
        QTRY_VERIFY(job->ready());
        tabs.newTab();
        QVERIFY(!job->ready());
        job->clear();
        QCOMPARE(contents(url.toLocalFile()), book);
    }

    void rapidChanges()
    {
        EditorTabs tabs;
        auto *job = tabs.printing();
        tabs.current()->setText(QString("Lots of text\n").repeated(32000));
        job->begin(false, {}, 0, 4);
        job->configure({});
        QTest::qWait(165);
        for (int i = 0; i < 50; ++i)
            job->configure({{"landscape", i % 2 == 1}});
        job->configure({{"selection", true}, {"landscape", true}});
        QTRY_VERIFY(job->ready());
        QCOMPARE(job->count(), 1);
        QVERIFY(job->image().width() > job->image().height());
        job->configure({});
        QTest::qWait(170);
        job->clear();
        QVERIFY(!job->ready() && job->image().isNull());
        job->begin(false, {}, -1, 200);
        job->configure({});
        QVERIFY(!job->ready() && !job->error().isEmpty());
    }
};

QTEST_MAIN(NotepaddEditorPrintTest)
#include "notepadd_editor_print_test.moc"
