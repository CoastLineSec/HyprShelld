#include "files/transfer_engine.h"
#include "files/transfer_queue.h"

#include <QCoreApplication>
#include <QDir>
#include <QLockFile>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>

using namespace HyprShelld;
namespace {

bool launch()
{
    return QProcess::startDetached(QCoreApplication::applicationFilePath(), {"--run-worker"});
}

bool put(const QString &path, const QByteArray &content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

QByteArray get(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QVariantMap first(const TransferQueue &queue)
{
    return queue.jobs().value(0).toMap();
}

QString status(const TransferQueue &queue)
{
    return first(queue).value("status").toString();
}

QString jobId(const TransferQueue &queue)
{
    return first(queue).value("id").toString();
}

} // namespace

class TransferQueueTest : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    QString dest, a, b, folder, journal;
    QVariantList sources;
    QVariantMap destination;

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QString::fromLatin1(QTest::currentTestFunction()));
        qputenv("XDG_STATE_HOME", root.toUtf8() + "/state");
        folder = root + "/state/hyprshelld/files/transfers";
        journal = folder + "/queue.json";
        dest = root + "/out";
        QVERIFY(QDir().mkpath(dest));
        a = root + "/a.txt";
        b = root + "/b.txt";
        QVERIFY(put(a, "first"));
        QVERIFY(put(b, "second"));
        sources = {Transfers::describe(a), Transfers::describe(b)};
        destination = Transfers::describe(dest);
    }

    void idleAndDuplicateWorkers()
    {
        // Drive-only activations can run before a first local transfer.
        QCOMPARE(runTransferWorker(), 0);
        QVERIFY(!QFileInfo::exists(folder));

        TransferQueue queue;
        queue.setLauncher([] { return true; });
        queue.setEnabled(true);
        QVERIFY(queue.enqueue("move", sources, destination));
        queue.setEnabled(false);
        {
            QLockFile active(folder + "/worker.lock");
            QLockFile writing(folder + "/queue.lock");
            QVERIFY(active.tryLock() && writing.tryLock());
            QCOMPARE(runTransferWorker(), 0);
            QCOMPARE(get(a), "first");
        }
        QCOMPARE(runTransferWorker(), 0);
        QCOMPARE(get(dest + "/a.txt"), "first");
        QCOMPARE(get(dest + "/b.txt"), "second");
    }

    void workerSurvivesWindowClose()
    {
        QProcess worker;
        {
            TransferQueue queue;
            queue.setLauncher([&] {
                worker.start(QCoreApplication::applicationFilePath(), {"--run-worker"});
                return worker.waitForStarted();
            });
            queue.setEnabled(true);
            QVERIFY(queue.jobs().isEmpty());
            QVERIFY(!QFileInfo::exists(journal));
            QVERIFY(queue.enqueue("copy", sources, destination));
            QVERIFY(queue.launchPending());
        }
        QVERIFY(worker.waitForFinished());
        QCOMPARE(worker.exitCode(), 0);
        QCOMPARE(get(dest + "/a.txt"), "first");
        QCOMPARE(get(dest + "/b.txt"), "second");
        TransferQueue reopened;
        reopened.setEnabled(true);
        QCOMPARE(status(reopened), "done");
        QCOMPARE(first(reopened).value("completed"), 2);
        QCOMPARE(first(reopened).value("progress").toDouble(), 1.);
        QVERIFY(!reopened.busy());
        QVERIFY(!reopened.launchPending());
        struct stat info{};
        QVERIFY(!::stat(QFile::encodeName(folder).constData(), &info));
        QCOMPARE(int(info.st_mode & 0777), 0700);
        QVERIFY(!::stat(QFile::encodeName(journal).constData(), &info));
        QCOMPARE(int(info.st_mode & 0777), 0600);
        QVERIFY(QDir(folder).entryList({"*.plan"}, QDir::Files).isEmpty());
        reopened.dismiss(jobId(reopened));
        QVERIFY(reopened.jobs().isEmpty());
    }

    void conflictAndApplyToRemaining()
    {
        QVERIFY(put(dest + "/a.txt", "old a"));
        QVERIFY(put(dest + "/b.txt", "old b"));
        TransferQueue queue;
        queue.setLauncher(launch);
        queue.setEnabled(true);
        QSignalSpy attention(&queue, &TransferQueue::attentionRequired);
        QVERIFY(queue.enqueue("copy", sources, destination));
        QTRY_COMPARE(status(queue), "conflict");
        QVERIFY(queue.busy());
        QCOMPARE(attention.count(), 1);
        QCOMPARE(first(queue).value("incoming").toMap().value("path"), a);
        QCOMPARE(first(queue).value("existing").toMap().value("path"), dest + "/a.txt");
        QVERIFY(first(queue).value("canReplace").toBool());
        queue.resolve(jobId(queue), "keep", true);
        QTRY_COMPARE(status(queue), "done");
        QCOMPARE(get(dest + "/a.txt"), "old a");
        QCOMPARE(get(dest + "/b.txt"), "old b");
        QCOMPARE(QDir(dest).entryList(QDir::Files).size(), 4);
        QCOMPARE(get(first(queue).value("output").toString()), "second");

        QVERIFY(queue.enqueue("move", sources, destination));
        QTRY_COMPARE(status(queue), "conflict");
        queue.resolve(jobId(queue), "skip", false);
        QTRY_COMPARE(status(queue), "conflict");
        QCOMPARE(first(queue).value("skipped"), 1);
        queue.resolve(jobId(queue), "replace", false);
        QTRY_COMPARE(status(queue), "done");
        QCOMPARE(get(a), "first");
        QCOMPARE(get(dest + "/a.txt"), "old a");
        QVERIFY(!QFileInfo::exists(b));
        QCOMPARE(get(dest + "/b.txt"), "second");
    }

    void keepBothReservesLaterTargets()
    {
        const auto later = QFileInfo(a).dir().filePath("a (2).txt");
        QVERIFY(put(later, "third"));
        QVERIFY(put(dest + "/a.txt", "old first"));
        QVERIFY(put(dest + "/b.txt", "old second"));
        sources.append(Transfers::describe(later));
        TransferQueue queue;
        queue.setLauncher(launch);
        queue.setEnabled(true);
        QVERIFY(queue.enqueue("move", sources, destination));
        QTRY_COMPARE(status(queue), "conflict");
        queue.resolve(jobId(queue), "keep", false);
        QTRY_COMPARE(status(queue), "conflict");
        QCOMPARE(first(queue).value("source"), b);
        queue.resolve(jobId(queue), "replace", true);
        QTRY_COMPARE(status(queue), "done");
        QCOMPARE(get(dest + "/a.txt"), "old first");
        QCOMPARE(get(dest + "/b.txt"), "second");
        QCOMPARE(get(dest + "/a (2).txt"), "third");
        QCOMPARE(get(dest + "/a (3).txt"), "first");
    }

    void busyJournalIsPolledAgain()
    {
        TransferQueue queue;
        queue.setLauncher([] { return true; });
        queue.setEnabled(true);
        QVERIFY(queue.enqueue("copy", sources, destination));
        QLockFile held(folder + "/queue.lock");
        QVERIFY(held.tryLock());
        QTest::qWait(350);
        held.unlock();
        QCOMPARE(runTransferWorker(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(status(queue), "done", 1600);
        QVERIFY(queue.error().isEmpty());
        QCOMPARE(get(dest + "/a.txt"), "first");
    }

    void changedConflictCannotBeOverwritten()
    {
        QVERIFY(put(dest + "/a.txt", "old"));
        TransferQueue queue;
        queue.setLauncher(launch);
        queue.setEnabled(true);
        QVERIFY(queue.enqueue("move", {sources.first()}, destination));
        QTRY_COMPARE(status(queue), "conflict");
        QVERIFY(put(dest + "/a.txt", "someone else's edit"));
        queue.resolve(jobId(queue), "replace", true);
        QTRY_COMPARE(status(queue), "error");
        QCOMPARE(get(dest + "/a.txt"), "someone else's edit");
        QCOMPARE(get(a), "first");
        queue.retry(jobId(queue));
        QTRY_COMPARE(status(queue), "conflict");
        queue.cancel(jobId(queue));
        QCOMPARE(status(queue), "cancelled");
        QVERIFY(!queue.busy());
        QCOMPARE(get(dest + "/a.txt"), "someone else's edit");
    }

    void launchFailureAndRetry()
    {
        TransferQueue queue;
        queue.setLauncher([] { return false; });
        QVERIFY(!queue.enqueue("copy", sources, destination));
        queue.setEnabled(true);
        QVERIFY(queue.enqueue("copy", sources, destination));
        QCOMPARE(status(queue), "error");
        QVERIFY(!queue.error().isEmpty());
        QVERIFY(!first(queue).value("message").toString().isEmpty());
        QVERIFY(!queue.launchPending());
        QVERIFY(!queue.busy());
        queue.setLauncher(launch);
        queue.retry(jobId(queue));
        QTRY_COMPARE(status(queue), "done");
        QCOMPARE(get(dest + "/a.txt"), "first");
    }

    void silentStartAndQueuedCancel()
    {
        TransferQueue queue;
        int requests = 0;
        queue.setLauncher([&] { ++requests; return true; });
        queue.setEnabled(true);
        QVERIFY(queue.enqueue("move", sources, destination));
        QVERIFY(queue.launchPending());
        queue.cancel(jobId(queue));
        QVERIFY(!queue.launchPending());
        QCOMPARE(status(queue), "cancelled");
        QCOMPARE(runTransferWorker(), 0);
        QCOMPARE(requests, 1);
        QVERIFY(!QFileInfo::exists(dest + "/a.txt"));
        QCOMPARE(get(a), "first");
        queue.setLauncher([&] { return ++requests == 2 || launch(); });
        QVERIFY(queue.enqueue("copy", sources, destination));
        QTRY_COMPARE_WITH_TIMEOUT(status(queue), "done", 7000);
        QCOMPARE(requests, 3);
    }

    void interruptedItemRequiresReview()
    {
        TransferQueue queue;
        queue.setEnabled(true);
        queue.setLauncher([] { return true; });
        QVERIFY(queue.enqueue("copy", sources, destination));
        queue.setEnabled(false);
        // Recreate the precise crash boundary between publication and receipt.
        auto state = QJsonDocument::fromJson(get(journal)).toVariant().toMap();
        auto running = state.value("jobs").toList().first().toMap();
        running["status"] = "running";
        running["completed"] = 1;
        running["token"] = "64c47398-1de7-4ed8-bc61-fa59acdebe9e";
        running["source"] = b;
        running["incoming"] = sources.last();
        running["name"] = "b.txt";
        running["checkpoint"] = QVariantMap{{"output", dest + "/b.txt"}};
        state["jobs"] = QVariantList{running};
        QVERIFY(put(journal, QJsonDocument::fromVariant(state).toJson()));
        QVERIFY(put(dest + "/a.txt", "already completed"));
        QVERIFY(put(dest + "/b.txt", "uncertain"));
        queue.setLauncher(launch);
        queue.setEnabled(true);
        QTRY_COMPARE(status(queue), "interrupted");
        QCOMPARE(first(queue).value("completed"), 1);
        QCOMPARE(get(dest + "/b.txt"), "uncertain");
        QVERIFY(!first(queue).value("message").toString().isEmpty());
        queue.retry(jobId(queue));
        QTRY_COMPARE(status(queue), "conflict");
        QCOMPARE(first(queue).value("source"), b);
        queue.resolve(jobId(queue), "skip", false);
        QTRY_COMPARE(status(queue), "done");
        QCOMPARE(get(dest + "/a.txt"), "already completed");
        QCOMPARE(get(dest + "/b.txt"), "uncertain");
    }

    void malformedJournalAndChangedPlan()
    {
        TransferQueue queue;
        queue.setEnabled(true);
        queue.setLauncher([] { return true; });
        QVERIFY(queue.enqueue("move", sources, destination));
        const auto plan = folder + "/" + jobId(queue) + ".plan";
        QVERIFY(put(plan, "{}"));
        QCOMPARE(runTransferWorker(), 0);
        QTRY_COMPARE(status(queue), "error");
        QVERIFY(!QFileInfo::exists(dest + "/a.txt"));
        QCOMPARE(get(a), "first");
        QVERIFY(put(journal, "{broken"));
        QVERIFY(!queue.enqueue("move", sources, destination));
        QVERIFY(!queue.error().isEmpty());
        QCOMPARE(get(journal), "{broken");
        QVERIFY(runTransferWorker() != 0);
    }

    void boundedHistory()
    {
        TransferQueue queue;
        queue.setLauncher([] { return true; });
        queue.setEnabled(true);
        QString oldest;
        for (int i = 0; i < 15; ++i) {
            QVERIFY(queue.enqueue("copy", sources, destination));
            if (!i)
                oldest = jobId(queue);
            queue.cancel(jobId(queue));
        }
        QCOMPARE(queue.jobs().size(), 12);
        for (const auto &job : queue.jobs())
            QVERIFY(job.toMap().value("id") != oldest);
        QVERIFY(QDir(folder).entryList({"*.plan"}, QDir::Files).isEmpty());
        QVERIFY(!queue.enqueue("copy", sources, Transfers::describe(folder)));
        QCOMPARE(runTransferWorker(), 0);
        QVERIFY(!QFileInfo::exists(dest + "/a.txt"));
    }

    void batchRename()
    {
        TransferQueue queue;
        queue.setLauncher(launch);
        queue.setEnabled(true);
        const auto parent = Transfers::describe(QFileInfo(a).absolutePath());
        QVERIFY(!queue.enqueue("rename", sources, parent, {"same", "same"}));
        QVERIFY(!queue.enqueue("rename", sources, parent, {"b.txt", "c.txt"}));
        QVERIFY(!queue.enqueue("rename", sources, parent, {"c.txt", "a.txt"}));
        QVERIFY(!queue.enqueue("rename", sources, parent, {"../outside", "second"}));
        QVERIFY(queue.enqueue("rename", sources, parent, {"A-one", "B-two"}));
        QTRY_COMPARE(status(queue), "done");
        QCOMPARE(get(QFileInfo(a).dir().filePath("A-one")), "first");
        QCOMPARE(get(QFileInfo(b).dir().filePath("B-two")), "second");
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains("--run-worker"))
        return runTransferWorker();
    TransferQueueTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "transfer_queue_test.moc"
