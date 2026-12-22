#include "notepadd/scratch_pad.h"
#include "notepadd/state_directory.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <sys/stat.h>

using namespace HyprShelld;

namespace {
const auto sample = QStringLiteral("\ufeffThings to do\n\n  tea\u00a0and cake ☕\n  通話\n");

QString notePath()
{
    return notepaddStateDirectory() + "/scratch-pad/note";
}

int editAndWait()
{
    ScratchPad pad;
    pad.edit(sample);
    if (!QTest::qWaitFor([&] { return !pad.pending(); }, 3000) || !pad.error().isEmpty())
        return 1;
    std::puts("done");
    std::fflush(stdout);
    return QCoreApplication::exec();
}
} // namespace

class ScratchPadTest final : public QObject {
    Q_OBJECT
    QTemporaryDir root;

private slots:
    void init()
    {
        QVERIFY(root.isValid());
        const auto dir = root.filePath(QTest::currentTestFunction()).toUtf8();
        for (auto name : {"HOME", "XDG_STATE_HOME", "XDG_DATA_HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, dir));
    }

    void liveAcrossProcessesAndAbruptExit()
    {
        ScratchPad editor;
        QVERIFY(!editor.hasText());
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {"--write-fixture"});
        QVERIFY(child.waitForStarted());
        QVERIFY(child.waitForReadyRead(5000));
        QCOMPARE(child.readLine(), "done\n");
        QTRY_COMPARE(editor.text(), sample);
        child.kill();
        QVERIFY(child.waitForFinished());
        QCOMPARE(child.exitStatus(), QProcess::CrashExit);
        ScratchPad reopened;
        QCOMPARE(reopened.text(), sample);
        QCOMPARE(editor.revision(), reopened.revision());
        struct stat st{};
        QVERIFY(!::stat(QFile::encodeName(notePath()), &st));
        QCOMPARE(st.st_mode & 0777, 0600);
        QVERIFY(!::stat(QFile::encodeName(QFileInfo(notePath()).absolutePath()), &st));
        QCOMPARE(st.st_mode & 0777, 0700);
        QVERIFY(reopened.clear(reopened.revision()));
        QTRY_VERIFY(!editor.hasText());
        ScratchPad empty;
        QVERIFY(!empty.hasText());
        QVERIFY(empty.error().isEmpty());
    }

    void staleConfirmationCannotClearNewerText()
    {
        ScratchPad bar, editor;
        bar.edit("first");
        QVERIFY(bar.flush());
        QTRY_COMPARE(editor.text(), "first");
        const auto first = bar.revision();
        editor.edit("second");
        QVERIFY(editor.flush());
        QVERIFY(!bar.clear(first));
        QCOMPARE(bar.text(), "second");
        QVERIFY(!bar.clear(first));
        bar.edit("third");
        QVERIFY(!bar.clear(bar.revision()));
        QVERIFY(bar.flush());
        QTRY_COMPARE(editor.text(), "third");
        QVERIFY(editor.clear(editor.revision()));
        QTRY_VERIFY(!bar.hasText());
        bar.edit("first");
        QVERIFY(bar.flush());
        QVERIFY(!bar.clear(first));
        QCOMPARE(bar.text(), "first");
    }

    void conflictingEditsRequireExplicitReload()
    {
        ScratchPad bar, editor;
        editor.edit("first edit");
        bar.edit("local copy");
        QVERIFY(editor.flush());
        QVERIFY(!bar.flush());
        QVERIFY(bar.pending() && bar.conflict());
        QCOMPARE(bar.text(), "local copy");
        bar.refresh();
        QCOMPARE(bar.text(), "local copy");
        ScratchPad fresh;
        QCOMPARE(fresh.text(), "first edit");
        bar.reload();
        QCOMPARE(bar.text(), "first edit");
        QVERIFY(!bar.pending() && !bar.conflict());
        editor.edit("never resurrect this");
        QVERIFY(bar.clear(bar.revision()));
        QVERIFY(!editor.flush());
        QVERIFY(editor.conflict());
        editor.reload();
        QVERIFY(!editor.hasText());
    }

    void malformedOrLinkedStorageIsNeverReplaced()
    {
        ScratchPad pad;
        pad.edit("saved");
        QVERIFY(pad.flush());
        QFile data(notePath());
        QVERIFY(data.open(QIODevice::ReadWrite));
        QVERIFY(data.seek(data.size() - 1));
        QCOMPARE(data.write("x"), 1);
        data.close();
        pad.edit("pending");
        QVERIFY(!pad.flush());
        QVERIFY(!pad.error().isEmpty());
        QVERIFY(pad.pending());
        const auto other = root.filePath("other");
        QVERIFY(data.rename(other));
        QVERIFY(QFile::link(other, notePath()));
        QVERIFY(!pad.flush());
        QCOMPARE(pad.text(), "pending");
        QVERIFY(QFileInfo(notePath()).isSymLink());
        QVERIFY(data.open(QIODevice::ReadOnly));
        QVERIFY(data.readAll().endsWith("savex"));
    }

    void rejectsFrameMarkersWithoutChangingSavedPad()
    {
        ScratchPad pad;
        pad.edit(sample);
        QVERIFY(pad.flush());
        const auto revision = pad.revision();
        for (auto marker : {QChar(0xfdd0), QChar(0xfdd1)}) {
            pad.edit(sample + marker);
            QVERIFY(!pad.flush());
            QVERIFY(pad.pending());
            QVERIFY(!pad.error().isEmpty());
            ScratchPad other;
            QCOMPARE(other.revision(), revision);
            QCOMPARE(other.text(), sample);
        }
        pad.reload();
        QCOMPARE(pad.text(), sample);
        QVERIFY(!pad.pending());
    }

    void sizeLimitAndDelayedWriteOnClose()
    {
        {
            ScratchPad pad;
            pad.edit("safe");
            QVERIFY(pad.flush());
            pad.edit(QString(1024 * 1024 + 1, u'ü'));
            QVERIFY(!pad.flush());
            QVERIFY(pad.pending());
            ScratchPad other;
            QCOMPARE(other.text(), "safe");
            pad.edit("trimmed");
        }
        ScratchPad reopened;
        QCOMPARE(reopened.text(), "trimmed");
        QVERIFY(reopened.error().isEmpty());
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 2 && QByteArrayView(argv[1]) == "--write-fixture")
        return editAndWait();
    ScratchPadTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "scratch_pad_test.moc"
