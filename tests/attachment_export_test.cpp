#include "email/attachment_export.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>

using HyprShelld::AttachmentExport;
using Choice = AttachmentExport::Choice;
using namespace Qt::StringLiterals;

namespace {

QVariantMap item(const QString &name, const QByteArray &bytes)
{
    return {{u"name"_s, name}, {u"data"_s, bytes}};
}

bool put(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

QByteArray readBytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

} // namespace

class AttachmentExportTest final : public QObject {
    Q_OBJECT

private slots:
    void singleFile();
    void duplicateNames();
    void longNamesAndEmptyFiles();
    void unsafeDestinations();
    void changedDuringConfirmation();
    void invalidSelections();
};

void AttachmentExportTest::singleFile()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto target = folder.filePath(u"export.bin"_s);
    const auto destination = QUrl::fromLocalFile(target);
    const QByteArray bytes("a\0b", 3);
    const QVariantList files{item(u"different.bin"_s, bytes)};
    const auto plan = AttachmentExport::plan(files, destination, false);
    QVERIFY(plan.error().isEmpty());
    QVERIFY(plan.conflicts().isEmpty());
    QVERIFY(!QFile::exists(target));
    QCOMPARE(plan.write(Choice::KeepBoth).saved, 1);
    QCOMPARE(readBytes(target), bytes);
    struct stat info{};
    QCOMPARE(::stat(QFile::encodeName(target).constData(), &info), 0);
    QCOMPARE(info.st_mode & 0777, 0600);

    QVERIFY(put(target, "original"));
    const auto conflict = AttachmentExport::plan(files, destination, false);
    QCOMPARE(conflict.conflicts(), QStringList{u"export.bin"_s});
    QVERIFY(conflict.canReplace());
    QCOMPARE(readBytes(target), QByteArray("original"));
    const auto both = conflict.write(Choice::KeepBoth);
    QCOMPARE(both.saved, 1);
    QCOMPARE(both.renamed, 1);
    QCOMPARE(readBytes(target), QByteArray("original"));
    QCOMPARE(readBytes(folder.filePath(u"export (2).bin"_s)), bytes);
    const auto replace = conflict.write(Choice::Replace);
    QVERIFY2(replace.error.isEmpty(), qPrintable(replace.error));
    QCOMPARE(replace.saved, 1);
    QCOMPARE(replace.renamed, 0);
    QCOMPARE(readBytes(target), bytes);
    QCOMPARE(QDir(folder.path()).entryList(QDir::Files | QDir::Hidden).size(), 2);
}

void AttachmentExportTest::duplicateNames()
{
    const QVariantList files{item(u"notes.txt"_s, "first"), item(u"notes.txt"_s, "second"),
                             item(u"notes (2).txt"_s, "third")};
    for (const auto choice : {Choice::KeepBoth, Choice::Replace}) {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        auto path = [&](const QString &name) { return folder.filePath(name); };
        QVERIFY(put(path(u"notes.txt"_s), "old"));
        QVERIFY(put(path(u"notes (3).txt"_s), "unrelated"));
        const auto plan = AttachmentExport::plan(files, QUrl::fromLocalFile(folder.path()), true);
        QCOMPARE(plan.renamedCount(), 1);
        QCOMPARE(plan.conflicts(), QStringList{u"notes.txt"_s});
        const auto result = plan.write(choice);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.saved, 3);
        const bool both = choice == Choice::KeepBoth;
        QCOMPARE(result.renamed, both ? 2 : 1);
        QCOMPARE(readBytes(path(u"notes.txt"_s)), QByteArray(both ? "old" : "first"));
        QCOMPARE(readBytes(path(u"notes (2).txt"_s)), QByteArray("third"));
        QCOMPARE(readBytes(path(u"notes (3).txt"_s)), QByteArray("unrelated"));
        QCOMPARE(readBytes(path(u"notes (4).txt"_s)), QByteArray(both ? "first" : "second"));
        if (both)
            QCOMPARE(readBytes(path(u"notes (5).txt"_s)), QByteArray("second"));
    }
}

void AttachmentExportTest::longNamesAndEmptyFiles()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto name = u"📷"_s.repeated(62) + u"☕.jpg"_s;
    QCOMPARE(name.toUtf8().size(), 255);
    const QVariantList files{item(name, "a"), item(name, "b"), item(u".file"_s, {}), item(u".file"_s, {})};
    const auto plan = AttachmentExport::plan(files, QUrl::fromLocalFile(folder.path()), true);
    QCOMPARE(plan.renamedCount(), 2);
    const auto saved = plan.write(Choice::KeepBoth);
    QCOMPARE(saved.saved, 4);
    QCOMPARE(saved.renamed, 2);
    QCOMPARE(readBytes(folder.filePath(name)), QByteArray("a"));
    QCOMPARE(readBytes(folder.filePath(u"📷"_s.repeated(61) + u" (2).jpg"_s)), QByteArray("b"));
    QVERIFY(QFile::exists(folder.filePath(u".file"_s)));
    QVERIFY(QFile::exists(folder.filePath(u".file (2)"_s)));
}

void AttachmentExportTest::unsafeDestinations()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto original = folder.filePath(u"original"_s);
    const auto link = folder.filePath(u"link"_s);
    const auto pipe = folder.filePath(u"pipe"_s);
    QVERIFY(put(original, "untouched"));
    QVERIFY(QFile::link(original, link));
    QVERIFY(QDir(folder.path()).mkdir(u"sub"_s));
    QCOMPARE(::mkfifo(QFile::encodeName(pipe).constData(), 0600), 0);
    const QVariantList files{item(u"original"_s, "a"), item(u"link"_s, "b"),
                             item(u"sub"_s, "c"), item(u"pipe"_s, "d")};
    const auto plan = AttachmentExport::plan(files, QUrl::fromLocalFile(folder.path()), true);
    QVERIFY(!plan.canReplace());
    QCOMPARE(plan.conflicts().size(), 4);
    QCOMPARE(plan.write(Choice::Replace).saved, 0);
    QCOMPARE(plan.write(Choice::KeepBoth).renamed, 4);
    QVERIFY(QFileInfo(link).isSymLink());
    QCOMPARE(readBytes(link), QByteArray("untouched"));
    QVERIFY(QFileInfo(folder.filePath(u"sub"_s)).isDir());
}

void AttachmentExportTest::changedDuringConfirmation()
{
    QTemporaryDir parent;
    QVERIFY(parent.isValid());
    const auto dir = parent.filePath(u"out"_s);
    const auto file = dir + u"/file.txt"_s;
    QVERIFY(QDir().mkdir(dir));
    const auto prepare = [&] {
        return AttachmentExport::plan({item(u"first"_s, "a"), item(u"file.txt"_s, "b")},
                                      QUrl::fromLocalFile(dir), true);
    };
    const auto missing = prepare();
    QVERIFY(put(file, "new"));
    QCOMPARE(missing.write(Choice::KeepBoth).saved, 0);
    const auto existing = prepare();
    QVERIFY(existing.canReplace());
    QVERIFY(put(file, "changed"));
    const auto stale = existing.write(Choice::Replace);
    QVERIFY(!stale.error.isEmpty());
    QCOMPARE(stale.saved, 0);
    QCOMPARE(readBytes(file), QByteArray("changed"));
    QVERIFY(!QFile::exists(dir + u"/first"_s));

    const auto replaced = prepare();
    const auto original = parent.filePath(u"original"_s);
    QVERIFY(QFile::rename(file, original));
    QVERIFY(QFile::link(original, file));
    QCOMPARE(replaced.write(Choice::Replace).saved, 0);
    QVERIFY(QFileInfo(file).isSymLink());
    QCOMPARE(readBytes(original), QByteArray("changed"));

    const auto moved = prepare();
    const auto elsewhere = parent.filePath(u"moved"_s);
    QVERIFY(QDir().rename(dir, elsewhere));
    QVERIFY(QDir().mkdir(dir));
    QCOMPARE(moved.write(Choice::KeepBoth).saved, 0);
    QVERIFY(QDir(dir).isEmpty());
    QCOMPARE(QDir(elsewhere).entryList(QDir::Files | QDir::Hidden).size(), 1);
}

void AttachmentExportTest::invalidSelections()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto url = QUrl::fromLocalFile(folder.path());
    const auto valid = item(u"sample.txt"_s, "a");
    for (const auto &invalid : {QUrl(u"https://example.test/path"_s), QUrl(u"file://host/share"_s),
                                QUrl::fromLocalFile(u"relative"_s), QUrl{}})
        QVERIFY(!AttachmentExport::plan({valid}, invalid, true).error().isEmpty());
    QVERIFY(!AttachmentExport::plan({}, url, true).error().isEmpty());
    QVERIFY(!AttachmentExport::plan({valid, valid}, url, false).error().isEmpty());
    QVERIFY(!AttachmentExport::plan({valid, item(u"../other"_s, "b")}, url, true).error().isEmpty());
    QVERIFY(!AttachmentExport::plan({QVariantMap{{u"name"_s, u"no-data"_s}}}, url, true).error().isEmpty());
    QVERIFY(QDir(folder.path()).isEmpty());
}

QTEST_GUILESS_MAIN(AttachmentExportTest)
#include "attachment_export_test.moc"
