#include "files/file_details.h"
#include "files/file_model.h"
#include "files/file_recovery.h"
#include "files/transfer_engine.h"
#include "files/transfer_queue.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

class FileDetailsTest : public QObject {
    Q_OBJECT
private slots:
    void permissions()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto path = temp.filePath("sample.txt");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("notes"), 5);
        file.close();
        const auto source = Transfers::describe(path);
        FileDetails details;
        QVERIFY(!details.inspect(source).value("error").toString().isEmpty());
        details.setEnabled(true);
        const auto info = details.inspect(source);
        QVERIFY(info.value("editable").toBool());
        QCOMPARE(info.value("name").toString(), "sample.txt");
        auto change = [&](const QVariantMap &data, int mode) {
            return details.apply(data, mode, data.value("uid").toLongLong(), data.value("gid").toLongLong());
        };
        QVERIFY(!change(info, 04755).isEmpty());
        const int mode = info.value("mode").toInt() == 0600 ? 0640 : 0600;
        QCOMPARE(change(info, mode), "");
        QCOMPARE(details.inspect(Transfers::describe(path)).value("mode").toInt(), mode);
        QVERIFY(!change(info, 0777).isEmpty());
        const auto link = temp.filePath("pointer");
        QVERIFY(QFile::link(path, link));
        const auto linked = details.inspect(Transfers::describe(link));
        QVERIFY(!linked.value("editable").toBool());
        QVERIFY(!change(linked, 0777).isEmpty());
        QCOMPARE(linked.value("linkTarget").toString(), path);
        const auto before = details.inspect(Transfers::describe(path));
        QVERIFY(QFile::rename(path, temp.filePath("other")));
        QVERIFY(QFile::link(temp.filePath("other"), path));
        QVERIFY(!change(before, 0777).isEmpty());
    }

    void changedUndo()
    {
        QTemporaryDir temp;
        const auto path = temp.filePath("report.txt");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        FileModel model;
        FileDetails details;
        FileRecovery recovery;
        TransferQueue transfers;
        details.setEnabled(true);
        details.observe(&model, &recovery, &transfers);
        emit model.itemChanged(Transfers::describe(path), "old.txt");
        QVERIFY(details.canUndo());
        QCOMPARE(file.write("new"), 3);
        file.close();
        details.undo(&recovery, &transfers);
        QVERIFY(!details.error().isEmpty());
        QVERIFY(QFile::exists(path));
        details.setEnabled(false);
        QVERIFY(!details.canUndo());
    }
};

QTEST_GUILESS_MAIN(FileDetailsTest)
#include "file_details_test.moc"
