#include "files/file_actions.h"
#include "files/file_model.h"
#include "files/transfer_engine.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace HyprShelld;

namespace {

bool writeFile(const QString &path, const QByteArray &text)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(text) == text.size();
}

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

class FileActionsTest final : public QObject {
    Q_OBJECT
    QClipboard *clipboard = QGuiApplication::clipboard();
    QTemporaryDir root;
    const QString one = root.filePath("A #1 %20 résumé.txt");
    const QString two = root.filePath("B.txt");

    QVariantList pair() const { return {Transfers::describe(one), Transfers::describe(two)}; }

private slots:
    void init()
    {
        QVERIFY(root.isValid());
        QVERIFY(writeFile(one, "first"));
        QVERIFY(writeFile(two, "second"));
    }

    void cleanup() { clipboard->clear(); }

    void selection()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto a = folder.filePath("a");
        const auto b = folder.filePath("b");
        const auto dir = folder.filePath("Dir");
        QVERIFY(writeFile(a, "a"));
        QVERIFY(writeFile(b, "bb"));
        QVERIFY(QDir(dir).mkpath("."));
        QVERIFY(QFile::link(dir, folder.filePath("Alias")));

        FileModel model;
        model.setEnabled(true);
        model.navigate(folder.path());
        QTRY_COMPARE(model.count(), 4);
        QCOMPARE(model.destination(-1), Transfers::describe(folder.path()));
        QCOMPARE(model.destination(0), Transfers::describe(dir));
        QCOMPARE(model.destination(1), Transfers::describe(dir));
        QVERIFY(model.destination(2).isEmpty());
        QVERIFY(model.sources({2, 2}).isEmpty());
        QVERIFY(model.sources({3, -1}).isEmpty());
        QVERIFY(model.sources({0.5}).isEmpty());
        const auto selected = model.sources({3, 1});
        QCOMPARE(selected, QVariantList({Transfers::describe(b), Transfers::describe(dir)}));
        QVariantList saved;
        connect(&model, &FileModel::modelAboutToBeReset, this, [&] {
            if (saved.isEmpty())
                saved = model.snapshot({3, 1});
        });
        model.sortBy("name");
        QTRY_VERIFY(!model.busy());
        QCOMPARE(model.reselect(selected), QVariantList({0, 2}));
        QCOMPARE(model.reselect(saved), QVariantList({0, 2}));
        QVERIFY(QFile::rename(b, b + ".old"));
        QVERIFY(writeFile(b, "new"));
        QVERIFY(model.sources({0, 2}).isEmpty());
        model.refresh();
        QTRY_VERIFY(!model.busy());
        QCOMPARE(model.reselect(selected), QVariantList({0}));
        QCOMPARE(model.reselect(saved), QVariantList({0}));
        model.setEnabled(false);
        QVERIFY(model.reselect(selected).isEmpty());
        QVERIFY(model.sources({0}).isEmpty());
        QVERIFY(model.destination(-1).isEmpty());
    }

    void pathAndCut()
    {
        FileActions actions;
        const auto sources = pair();
        clipboard->setText("untouched");
        QVERIFY(!actions.copy(sources, true));
        QVERIFY(!actions.copyPaths(sources));
        QCOMPARE(clipboard->text(), "untouched");
        actions.setEnabled(true);
        QVERIFY(actions.copyPaths({Transfers::describe("/")}));
        QCOMPARE(clipboard->text(), "/");
        QVERIFY(!actions.copy({Transfers::describe("/")}, true));
        QVERIFY(actions.copyPaths(sources));
        QCOMPARE(clipboard->text(), one + '\n' + two);
        QVERIFY(!actions.canPaste());
        QVERIFY(!clipboard->mimeData()->hasUrls());
        QVERIFY(actions.copy(sources, true));
        QVERIFY(actions.canPaste());
        QVERIFY(actions.cut());
        QCOMPARE(clipboard->mimeData()->urls(), QList<QUrl>({QUrl::fromLocalFile(one), QUrl::fromLocalFile(two)}));
        QCOMPARE(clipboard->mimeData()->data("application/x-kde-cutselection"), "1");
        QVERIFY(clipboard->mimeData()->data("x-special/gnome-copied-files").startsWith("cut\nfile:///"));
        actions.consumeCut();
        QVERIFY(actions.cut());
        QCOMPARE(actions.pasteSources(), sources);
        actions.consumeCut();
        QVERIFY(!actions.canPaste());
        QVERIFY(!actions.cut());
        QVERIFY(actions.copy(sources, false));
        QCOMPARE(actions.pasteSources(), sources);
        actions.consumeCut();
        QVERIFY(actions.canPaste());
        QVERIFY(!actions.cut());
        QCOMPARE(contents(one), "first");
        QCOMPARE(contents(two), "second");
    }

    void replacedCut()
    {
        FileActions actions;
        actions.setEnabled(true);
        const auto sources = pair();
        QVERIFY(actions.copy(sources, true));
        QCOMPARE(actions.pasteSources(), sources);
        clipboard->setText("new clipboard");
        actions.consumeCut();
        QCOMPARE(clipboard->text(), "new clipboard");
        QVERIFY(!actions.cut());
        QVERIFY(actions.copy(sources, true));
        QVERIFY(QFile::rename(two, two + ".old"));
        QVERIFY(writeFile(two, "replacement"));
        QVERIFY(actions.pasteSources().isEmpty());
        QVERIFY(!actions.error().isEmpty());
        actions.consumeCut();
        QVERIFY(actions.canPaste());
        QVERIFY(!actions.copyPaths(sources));
        QVERIFY(actions.dragData(sources).isEmpty());
    }

    void externalClipboardAndDrop()
    {
        FileActions actions;
        actions.setEnabled(true);
        const auto sources = pair();
        const auto urls = actions.dragData(sources).value("text/uri-list").toList();
        QCOMPARE(actions.dropSources(urls), sources);
        auto *data = new QMimeData;
        data->setData("x-special/gnome-copied-files", "cut\n" + QUrl::fromLocalFile(one).toEncoded());
        clipboard->setMimeData(data);
        QVERIFY(actions.canPaste());
        QCOMPARE(actions.pasteSources(), QVariantList({sources.first()}));
        QVERIFY(!actions.cut());
        auto *replacement = new QMimeData;
        replacement->setUrls({QUrl::fromLocalFile(one), QUrl::fromLocalFile(two)});
        replacement->setData("application/x-kde-cutselection", "1");
        clipboard->setMimeData(replacement);
        QCOMPARE(actions.pasteSources(), sources);
        QVERIFY(!actions.cut());
        for (const auto &url : {QUrl("https://example.test/remote"), QUrl("file://server/share"),
                                QUrl("file:relative"), QUrl("file:///"), QUrl("file:///missing"),
                                QUrl::fromLocalFile(one + "/../B.txt"), QUrl::fromLocalFile(one)}) {
            QVERIFY(actions.dropSources({urls.first(), url}).isEmpty());
            QVERIFY(!actions.error().isEmpty());
        }
        actions.setEnabled(false);
        QVERIFY(!actions.canPaste());
        QVERIFY(actions.pasteSources().isEmpty());
        QVERIFY(actions.dropSources(urls).isEmpty());
        QVERIFY(actions.dragData(sources).isEmpty());
    }

    void terminal()
    {
        QTemporaryDir bin;
        QVERIFY(bin.isValid());
        const auto marker = bin.filePath("launched");
        const auto dir = bin.filePath("work ' $HOME ; $(false)");
        QVERIFY(QDir().mkpath(dir));
        const auto resolver = bin.filePath("xdg-terminal-exec");
        QVERIFY(writeFile(resolver,
            "#!/bin/sh\nprintf '%s|%s|%s' \"$PWD\" \"$#\" \"$1\" > \"$FILES_TEST_MARKER\"\n"));
        QVERIFY(QFile::setPermissions(resolver, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        qputenv("FILES_TEST_MARKER", QFile::encodeName(marker));
        qputenv("PATH", QFile::encodeName(bin.path()));
        qputenv("TERMINAL", "ignored");
        FileActions actions;
        actions.openTerminal(dir);
        QVERIFY(!QFile::exists(marker));
        actions.setEnabled(true);
        actions.openTerminal(one);
        QVERIFY(!actions.error().isEmpty());
        actions.openTerminal(dir);
        QVERIFY(actions.error().isEmpty());
        QTRY_COMPARE(contents(marker), (dir + "|1|--dir=" + dir).toUtf8());
        QVERIFY(QFile::remove(marker));
        QVERIFY(QFile::rename(resolver, bin.filePath("example-terminal")));
        qputenv("TERMINAL", "example-terminal --bad");
        actions.openTerminal(dir);
        QVERIFY(!actions.error().isEmpty());
        qputenv("TERMINAL", "example-terminal");
        actions.openTerminal(dir);
        QVERIFY(actions.error().isEmpty());
        QTRY_COMPARE(contents(marker), (dir + "|0|").toUtf8());
    }
};

QTEST_MAIN(FileActionsTest)
#include "file_actions_test.moc"
