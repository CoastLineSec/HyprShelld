#include "notepadd/editor_tabs.h"
#include "notepadd/local_note_images.h"
#include "notepadd/note_preview.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <unistd.h>

using namespace HyprShelld;

namespace {
const auto body = QStringLiteral("Trip to Montréal 📷\n  Field notes\n");
const auto caption = QStringLiteral("Café by the river — été");

QByteArray readFile(const QUrl &url)
{
    QFile file(url.toLocalFile());
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

bool idle(LocalNoteImages &images)
{
    return !images.busy() && !images.preview()->busy();
}

int saveAndInterrupt(const QString &png, const QString &jpeg)
{
    EditorTabs tabs;
    tabs.startRecovery();
    if (!tabs.setRecoveryEnabled(false) || !tabs.createNote("Album"))
        return 1;
    LocalNoteImages images;
    images.setTabs(&tabs);
    auto *doc = tabs.current();
    doc->setText(body);
    const auto id = doc->noteId();
    if (!images.addFiles(id, {QUrl::fromLocalFile(jpeg), QUrl::fromLocalFile(png)}))
        return 2;
    if (!QTest::qWaitFor([&] { return idle(images) && !doc->modified(); }, 5000)
        || !images.error().isEmpty() || doc->localImageCount() != 2)
        return 3;
    const auto blocks = images.preview()->blocks();
    const auto first = blocks.value(0).toMap()["imageKey"].toString();
    const auto second = blocks.value(1).toMap()["imageKey"].toString();
    if (!images.setCaption(id, second, caption) || !QTest::qWaitFor([&] { return idle(images); }, 5000)
        || !images.moveImage(id, second, 0))
        return 4;
    const auto keys = (second + '\n' + first).toUtf8();
    if (::write(STDOUT_FILENO, keys.constData(), keys.size()) != keys.size())
        return 5;
    // Do not run any shutdown hooks, destructors or explicit save commands.
    ::_exit(42);
}
}

class NotepaddLocalImagesTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    QString root;
    QUrl png, jpeg, destination;

    QUrl file(const QString &name) const
    {
        return QUrl::fromLocalFile(root + "/" + name);
    }

private slots:
    void init()
    {
        QCOMPARE(QGuiApplication::platformName(), "offscreen");
        QVERIFY(home.isValid());
        root = home.filePath(QTest::currentTestFunction());
        QVERIFY(QDir().mkpath(root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        for (auto *name : {"HOME", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME", "XDG_CACHE_HOME"})
            QVERIFY(qputenv(name, root.toUtf8()));
        QVERIFY(qputenv("XDG_DATA_HOME", (root + "/data").toUtf8()));
        QVERIFY(qputenv("XDG_STATE_HOME", (root + "/state").toUtf8()));
        png = file("Café photo.png");
        QImage photo(1920, 960, QImage::Format_RGB32);
        photo.fill(Qt::cyan);
        photo.setPixelColor(1919, 959, Qt::yellow);
        photo.setText("Description", "Metadata kept in the original file");
        QVERIFY(photo.save(png.toLocalFile()));
        jpeg = file("Portrait.jpg");
        QImage portrait(80, 120, QImage::Format_RGB32);
        portrait.fill(Qt::red);
        QVERIFY(portrait.save(jpeg.toLocalFile()));
        destination = file("exports");
        QVERIFY(QDir().mkdir(destination.toLocalFile()));
    }

    void importPreviewAndRemove()
    {
        EditorTabs tabs;
        tabs.startRecovery();
        LocalNoteImages images;
        images.setTabs(&tabs);
        QVERIFY(tabs.createNote("Album"));
        auto *doc = tabs.current();
        const auto id = doc->noteId();
        doc->setText(body);
        QVERIFY(images.available());
        QVERIFY(images.addFiles(id, {png, jpeg}));
        QTRY_VERIFY(idle(images));
        QVERIFY2(images.error().isEmpty(), qPrintable(images.error()));
        QCOMPARE(doc->localImageCount(), 2);
        QCOMPARE(doc->text(), body);
        auto *library = tabs.library();
        const auto stored = library->localImages(id, doc->noteRevision());
        QVERIFY(stored);
        QCOMPARE(stored->size(), 2);
        const auto &first = stored->first();
        const auto &last = stored->last();
        QVERIFY(!QUuid(first.id).isNull() && !QUuid(last.id).isNull() && first.id != last.id);
        QCOMPARE(first.mimeType, "image/png");
        QCOMPARE(first.bytes, readFile(png));
        QCOMPARE(last.mimeType, "image/jpeg");
        QCOMPARE(last.bytes, readFile(jpeg));

        auto *preview = images.preview();
        const auto blocks = preview->blocks();
        QCOMPARE(blocks.size(), 2);
        QCOMPARE(blocks[0].toMap()["kind"], "image");
        QCOMPARE(blocks[0].toMap()["imageKey"].toString(), first.id);
        QCOMPARE(blocks[1].toMap()["imageKey"].toString(), last.id);
        QCOMPARE(preview->thumbnail(blocks[0].toMap()["imageKey"].toString()).size(), QSize(320, 160));
        QVERIFY(preview->openImage(first.id));
        QTRY_VERIFY(!preview->imageLoading());
        QCOMPARE(preview->fullImage().size(), QSize(1920, 960));
        QCOMPARE(preview->fullImage().pixelColor(1919, 959), QColor(Qt::yellow));
        QVERIFY(preview->copyImage(first.id).isEmpty());
        const auto output = file("export.png");
        QVERIFY(preview->saveImage(first.id, output).isEmpty());
        QCOMPARE(readFile(output), first.bytes);
        preview->closeImage();

        doc->setText("A new caption");
        QVERIFY(images.removeImage(id, first.id));
        QTRY_VERIFY(idle(images));
        QCOMPARE(doc->localImageCount(), 1);
        QCOMPARE(doc->text(), "A new caption");
        QCOMPARE(preview->blocks().size(), 1);
        QCOMPARE(preview->blocks().first().toMap()["imageKey"].toString(), last.id);
        QVERIFY(!preview->openImage(first.id));
        const auto revision = doc->noteRevision();
        QVERIFY(!images.removeImage(id, first.id));
        QCOMPARE(doc->noteRevision(), revision);
        const auto remaining = library->localImages(id, revision);
        QVERIFY(remaining);
        QCOMPARE(remaining->size(), 1);
        QCOMPARE(remaining->first().bytes, last.bytes);
        QVERIFY(images.removeImage(id, last.id));
        QTRY_VERIFY(idle(images));
        QCOMPARE(doc->localImageCount(), 0);
        QVERIFY(preview->blocks().isEmpty());
        const auto note = library->read(id);
        QVERIFY(note);
        QCOMPARE(note->text, "A new caption");
        QCOMPARE(note->localImageCount, 0);
        QCOMPARE(readFile(png), first.bytes);
        QCOMPARE(readFile(jpeg), last.bytes);
    }

    void reorderAndCaptionByIdentity()
    {
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(tabs.createNote("Album"));
        LocalNoteImages images;
        images.setTabs(&tabs);
        auto *doc = tabs.current();
        const auto id = doc->noteId();
        // Two copies of the same file must remain independently editable.
        QVERIFY(images.addFiles(id, {png, jpeg, png}));
        QTRY_VERIFY(idle(images));
        auto *preview = images.preview();
        const auto block = [&](int index) { return preview->blocks().value(index).toMap(); };
        const auto first = block(0)["imageKey"].toString();
        const auto middle = block(1)["imageKey"].toString();
        const auto last = block(2)["imageKey"].toString();
        QVERIFY(!first.isEmpty() && !middle.isEmpty() && !last.isEmpty() && first != last);
        const auto revision = doc->noteRevision();
        QVERIFY(!images.moveImage(id, first, -1));
        QVERIFY(!images.moveImage(id, first, 3));
        QVERIFY(!images.setCaption(id, first, "first\nsecond"));
        QVERIFY(!images.setCaption(id, first, QString(241, 'x')));
        QCOMPARE(doc->noteRevision(), revision);

        doc->setText(body);
        QVERIFY(images.setCaption(id, first, "  " + caption + "  "));
        QTRY_VERIFY(idle(images));
        QCOMPARE(block(0)["caption"].toString(), caption);
        QVERIFY(images.moveImage(id, first, 2));
        QTRY_VERIFY(idle(images));
        QCOMPARE(block(0)["imageKey"].toString(), middle);
        QCOMPARE(block(1)["imageKey"].toString(), last);
        QVERIFY(block(1)["caption"].toString().isEmpty());
        QCOMPARE(block(2)["imageKey"].toString(), first);
        QCOMPARE(block(2)["caption"].toString(), caption);
        QCOMPARE(preview->thumbnail(first).size(), QSize(320, 160));
        QVERIFY(images.setCaption(id, first, ""));
        QTRY_VERIFY(idle(images));
        QVERIFY(block(2)["caption"].toString().isEmpty());
        const auto note = tabs.library()->read(id);
        QVERIFY(note);
        QCOMPARE(note->text, body);
        QCOMPARE(note->localImageCount, 3);
        const auto stored = tabs.library()->localImages(id, note->revision);
        QVERIFY(stored);
        QCOMPARE(stored->size(), 3);
        QCOMPARE(stored->at(2).id, first);
        QVERIFY(stored->at(2).caption.isEmpty());
    }

    void invalidBatchAndStaleRevisionLeaveOriginalIntact()
    {
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(tabs.createNote("Original"));
        LocalNoteImages images;
        images.setTabs(&tabs);
        auto *doc = tabs.current();
        const auto id = doc->noteId();
        QVERIFY(images.addFiles(id, {png, jpeg}));
        QTRY_VERIFY(idle(images));
        const auto before = doc->noteRevision();
        const auto original = tabs.library()->localImages(id, before);
        QVERIFY(original);
        QCOMPARE(original->size(), 2);
        const auto key = original->first().id;
        const auto bad = file("broken.png");
        QFile broken(bad.toLocalFile());
        QVERIFY(broken.open(QIODevice::WriteOnly));
        QCOMPARE(broken.write("broken"), 6);
        broken.close();
        QVERIFY(images.addFiles(id, {png, bad}));
        QTRY_VERIFY(idle(images));
        QVERIFY(!images.error().isEmpty());
        QCOMPARE(doc->noteRevision(), before);
        QCOMPARE(doc->localImageCount(), 2);
        QCOMPARE(images.preview()->blocks().value(0).toMap()["imageKey"].toString(), key);

        NoteLibrary other;
        QVERIFY(other.open());
        auto changed = other.read(id);
        QVERIFY(changed);
        changed->text = "Changed in another session";
        // Change the revision before the asynchronous import can commit.
        QVERIFY(images.addFiles(id, {png}));
        const auto saved = other.update(*changed);
        QVERIFY(saved);
        QTRY_VERIFY(idle(images));
        QVERIFY(!images.error().isEmpty());
        QVERIFY(!images.removeImage(id, key));
        QVERIFY(!images.setCaption(id, key, caption));
        QVERIFY(!images.moveImage(id, key, 1));
        images.clearError();
        images.exportAll(id, destination);
        QTRY_VERIFY(idle(images));
        QVERIFY(!images.error().isEmpty());
        QVERIFY(images.exportedFolder().isEmpty());
        QVERIFY(QDir(destination.toLocalFile()).isEmpty());
        const auto result = other.read(id);
        QVERIFY(result);
        QCOMPARE(result->text, saved->text);
        QCOMPARE(result->revision, saved->revision);
        const auto intact = other.localImages(id, result->revision);
        QVERIFY(intact);
        QCOMPARE(intact->size(), 2);
        QCOMPARE(intact->first().id, key);
        QVERIFY(intact->first().caption.isEmpty());
        QCOMPARE(intact->first().bytes, original->first().bytes);
        QCOMPARE(intact->last().id, original->last().id);
    }

    void importTargetsOriginalOpenTab()
    {
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(tabs.createNote("Target"));
        LocalNoteImages images;
        images.setTabs(&tabs);
        const auto target = tabs.current()->noteId();
        QVERIFY(images.addFiles(target, {png}));
        tabs.current()->setText("Typed while importing");
        QVERIFY(tabs.createNote("Other"));
        const auto other = tabs.current()->noteId();
        QTRY_VERIFY(idle(images));
        QVERIFY2(images.error().isEmpty(), qPrintable(images.error()));
        QCOMPARE(tabs.current()->noteId(), other);
        QCOMPARE(tabs.current()->localImageCount(), 0);
        QVERIFY(images.preview()->blocks().isEmpty());
        QVERIFY(!images.addFiles(target, {png}));
        QVERIFY(tabs.openNote(target));
        QTRY_VERIFY(idle(images));
        QCOMPARE(tabs.current()->text(), "Typed while importing");
        QCOMPARE(tabs.current()->localImageCount(), 1);
        QCOMPARE(images.preview()->blocks().size(), 1);
        const auto key = images.preview()->blocks().first().toMap()["imageKey"].toString();
        const auto revision = tabs.current()->noteRevision();
        QVERIFY(images.addFiles(target, {png}));
        QVERIFY(tabs.closeTab(tabs.currentIndex()));
        QTRY_VERIFY(idle(images));
        QVERIFY(!images.error().isEmpty());
        QCOMPARE(tabs.current()->noteId(), other);
        QVERIFY(!images.removeImage(target, key));
        const auto remaining = tabs.library()->localImages(target, revision);
        QVERIFY(remaining);
        QCOMPARE(remaining->size(), 1);
        QCOMPARE(remaining->first().id, key);
    }

    void onlyLocalSavedNotesAcceptImages()
    {
        EditorTabs tabs;
        tabs.startRecovery();
        LocalNoteImages images;
        images.setTabs(&tabs);
        auto reject = [&] {
            auto *doc = tabs.current();
            const auto before = doc->text();
            QVERIFY(!images.available());
            QVERIFY(!images.addFiles(doc->noteId(), {png}));
            const auto key = QUuid::createUuid().toString(QUuid::WithoutBraces);
            QVERIFY(!images.removeImage(doc->noteId(), key));
            QVERIFY(!images.moveImage(doc->noteId(), key, 0));
            QVERIFY(!images.setCaption(doc->noteId(), key, caption));
            QVERIFY(!images.exportAll(doc->noteId(), destination));
            QVERIFY(!images.busy());
            QVERIFY(QDir(destination.toLocalFile()).isEmpty());
            QCOMPARE(doc->localImageCount(), 0);
            QCOMPARE(doc->text(), before);
            QVERIFY(images.preview()->blocks().isEmpty());
        };
        reject();
        const auto url = file("notes.txt");
        QFile text(url.toLocalFile());
        QVERIFY(text.open(QIODevice::WriteOnly));
        QCOMPARE(text.write("Plain text"), 10);
        text.close();
        QVERIFY(tabs.openFile(url));
        reject();
        QCOMPARE(readFile(url), "Plain text");
        tabs.openScratchPad();
        QVERIFY(tabs.current()->pad());
        tabs.current()->setText("Scratch");
        reject();
        QVERIFY(tabs.flushScratchPad());

        auto *sync = tabs.noteSync();
        QSignalSpy calls(sync, &NoteSync::requested);
        const auto uuid = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
        const auto cloud = uuid(), mail = uuid();
        sync->start();
        QCOMPARE(calls.size(), 1);
        sync->complete(calls.takeFirst().first().toULongLong(), QJsonDocument(QJsonArray{
            QJsonObject{{"id", uuid()}, {"generation", cloud}, {"label", "Nextcloud"}},
            QJsonObject{{"id", uuid()}, {"generation", mail}, {"label", "Mail"}, {"provider", "fastmail"}}
        }).toJson());
        for (int i = 0; i < 2; ++i) {
            QCOMPARE(calls.size(), 1);
            const auto request = calls.takeFirst();
            QCOMPARE(QJsonDocument::fromJson(request.at(3).toByteArray()).object()["op"].toString(), "list");
            sync->complete(request.first().toULongLong(), R"({"notes":[]})");
        }
        QVERIFY(!sync->busy());
        for (const auto &collection : {cloud, mail}) {
            QVERIFY(tabs.createNote("Account note", collection));
            QCOMPARE(tabs.current()->collection(), collection);
            reject();
        }
        QVERIFY(calls.isEmpty());
    }

    void recoverAndExportAfterInterruptedSession()
    {
        const auto original = readFile(png);
        const auto portrait = readFile(jpeg);
        QVERIFY(!original.isEmpty());
        QVERIFY(!portrait.isEmpty());
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("NOTEPADD_TEST_IMAGE", png.toLocalFile());
        environment.insert("NOTEPADD_TEST_PORTRAIT", jpeg.toLocalFile());
        child.setProcessEnvironment(environment);
        child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        child.start(QCoreApplication::applicationFilePath(), {"--save-and-interrupt"});
        QVERIFY(child.waitForStarted(3000));
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 42);
        const auto keys = QString::fromUtf8(child.readAllStandardOutput()).split('\n');
        QCOMPARE(keys.size(), 2);
        QVERIFY(QFile::rename(png.toLocalFile(), file("moved.png").toLocalFile()));
        QVERIFY(QFile::rename(jpeg.toLocalFile(), file("moved.jpg").toLocalFile()));

        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(!tabs.recoveryEnabled());
        auto *library = tabs.library();
        QVERIFY(library->open());
        QCOMPARE(library->count(), 1);
        const auto id = library->data(library->index(0), library->roleNames().key("noteId")).toString();
        QVERIFY(tabs.openNote(id));
        QCOMPARE(tabs.current()->text(), body);
        QCOMPARE(tabs.current()->localImageCount(), 2);
        const auto revision = tabs.current()->noteRevision();
        const auto stored = library->localImages(id, revision);
        QVERIFY(stored);
        QCOMPARE(stored->size(), 2);
        QCOMPARE(stored->first().id, keys.first());
        QCOMPARE(stored->first().caption, caption);
        QCOMPARE(stored->first().bytes, original);
        QCOMPARE(stored->last().id, keys.last());
        QVERIFY(stored->last().caption.isEmpty());
        QCOMPARE(stored->last().bytes, portrait);
        LocalNoteImages images;
        images.setTabs(&tabs);
        QTRY_VERIFY(idle(images));
        const auto blocks = images.preview()->blocks();
        QCOMPARE(blocks.size(), 2);
        QCOMPARE(blocks.first().toMap()["imageKey"].toString(), keys.first());
        QCOMPARE(blocks.first().toMap()["caption"].toString(), caption);
        QCOMPARE(blocks.last().toMap()["imageKey"].toString(), keys.last());

        QVERIFY(images.exportAll(id, destination));
        QVERIFY(images.busy());
        QTRY_VERIFY(idle(images));
        QVERIFY2(images.error().isEmpty(), qPrintable(images.error()));
        QCOMPARE(images.exportedFolder(), "Note Images");
        const QDir output(destination.toLocalFile() + "/" + images.exportedFolder());
        QCOMPARE(output.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
                 QStringList({"image-01.png", "image-02.jpg"}));
        QCOMPARE(readFile(QUrl::fromLocalFile(output.filePath("image-01.png"))), original);
        QCOMPARE(readFile(QUrl::fromLocalFile(output.filePath("image-02.jpg"))), portrait);
        QCOMPARE(readFile(file("moved.png")), original);
        QCOMPARE(readFile(file("moved.jpg")), portrait);
        QCOMPARE(tabs.current()->noteRevision(), revision);
        QVERIFY(library->localImages(id, revision));
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    if (argc == 2 && QByteArrayView(argv[1]) == "--save-and-interrupt" && qEnvironmentVariableIsSet("NOTEPADD_TEST_IMAGE"))
        return saveAndInterrupt(qEnvironmentVariable("NOTEPADD_TEST_IMAGE"), qEnvironmentVariable("NOTEPADD_TEST_PORTRAIT"));
    NotepaddLocalImagesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "notepadd_local_images_test.moc"
