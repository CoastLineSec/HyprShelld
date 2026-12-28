#include "notepadd/editor_tabs.h"
#include "notepadd/note_preview.h"
#include "notepadd/scratch_pad.h"
#include "accountsd/fastmail_note_mime.h"
#include "calculatord/calculation.h"
#include "notepadd_print_server.h"

#include <QBuffer>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeData>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickTextDocument>
#include <QTextDocument>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

using namespace HyprShelld;

namespace {
QByteArray illustratedNote()
{
    QImage photo(2200, 780, QImage::Format_RGB32);
    photo.setText("Description", "Original illustration");
    QPainter painter(&photo);
    painter.scale(2, 2);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    QLinearGradient sky(0, 0, 0, 310);
    sky.setColorAt(0, QColor("#9994ca"));
    sky.setColorAt(0.55, QColor("#f5aba0"));
    sky.setColorAt(1, QColor("#ffdda1"));
    painter.fillRect(photo.rect(), sky);
    painter.setBrush(QColor("#ffefb5"));
    painter.drawEllipse(QPoint(745, 158), 85, 85);
    painter.setBrush(QColor("#a56d90"));
    painter.drawPolygon(QPolygon{{0,100},{138,178},{256,123},{291,137},{398,79},{514,164},
                                {586,145},{772,248},{1010,95},{1100,125},{1100,390},{0,390}});
    painter.setBrush(QColor("#514c79"));
    painter.drawPolygon(QPolygon{{0,205},{170,110},{300,175},{354,155},{614,282},
                                {776,215},{850,200},{1100,65},{1100,390},{0,390}});
    painter.fillRect(0, 281, 1100, 109, QColor("#edb1a3"));
    painter.setBrush(QColor("#232f53"));
    painter.drawPolygon(QPolygon{{0,157},{307,236},{495,288},{204,313},{504,390},{0,390}});
    painter.drawPolygon(QPolygon{{1100,170},{995,211},{715,310},{951,320},{830,390},{1100,390}});
    painter.end();
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    if (!photo.save(&bytes, "PNG"))
        return {};
    return "X-Uniform-Type-Identifier: com.apple.mail-note\r\n"
           "X-Universally-Unique-Identifier: 935b693b-14ff-4c65-90dc-e9e2aa98a8eb\r\n"
           "Subject: Weekend walks\r\nMIME-Version: 1.0\r\n"
           "Content-Type: multipart/related; boundary=note\r\n\r\n"
           "--note\r\nContent-Type: text/html; charset=UTF-8\r\n\r\n"
           "<div><b>Cedar Ridge</b> &nbsp; &middot; &nbsp; <i>Saturday at sunrise</i></div>"
           "<div>Take the north trail past the lookout and follow the creek.</div>"
           "<object type='application/x-apple-msg-attachment' data='cid:sunrise'></object>"
           "<div><b>Pack for the trail</b></div><ul><li>Water and a warm layer</li>"
           "<li>Camera and spare batteries</li></ul>"
           "\r\n--note\r\nContent-Type: image/png\r\nContent-ID: <sunrise>\r\n"
           "Content-Transfer-Encoding: base64\r\n\r\n" + bytes.data().toBase64() + "\r\n--note--\r\n";
}

QQuickItem *visibleItem(QQuickItem *root, const QString &name)
{
    if (!root || !root->isVisible())
        return nullptr;
    if (root->objectName() == name)
        return root;
    for (auto *child : root->childItems())
        if (auto *result = visibleItem(child, name))
            return result;
    return nullptr;
}
}

class NotepaddViewTest final : public QObject {
    Q_OBJECT
    QTemporaryDir folder;
    std::unique_ptr<EditorTabs> tabs;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *window = nullptr;
    QObject *view = nullptr;

    QQuickItem *item(const QString &name) const { return visibleItem(window->contentItem(), name); }

    void chooseFirstFile(QObject *choose, const QString &name)
    {
        const auto firstFile = []() -> QQuickItem * {
            for (auto *w : QGuiApplication::allWindows()) {
                if (auto *quick = qobject_cast<QQuickWindow *>(w))
                    if (auto *entry = visibleItem(quick->contentItem(), "fileDialogDelegate0"))
                        return entry;
            }
            return nullptr;
        };
        QTRY_VERIFY_WITH_TIMEOUT(firstFile(), 1800);
        auto *entry = firstFile();
        QCOMPARE(entry->property("fileName").toString(), name);
        const auto point = entry->mapToScene(entry->boundingRect().center()).toPoint();
        QTest::mouseDClick(entry->window(), Qt::LeftButton, {}, point, 40);
        QTRY_VERIFY(!choose->property("visible").toBool());
    }

    void click(const QString &name)
    {
        QTRY_VERIFY2_WITH_TIMEOUT(item(name) && item(name)->isEnabled(), qPrintable(name), 1500);
        QTest::qWait(40);
        auto *target = item(name);
        QVERIFY(target);
        const auto pos = target->mapToScene(target->boundingRect().center()).toPoint();
        QVERIFY2(QRect({}, window->size()).contains(pos), qPrintable(name));
        QTest::mouseClick(window, Qt::LeftButton, {}, pos);
    }

    void open(const QUrl &path, bool expected = true)
    {
        bool result = false;
        QVERIFY(QMetaObject::invokeMethod(view, "openFile", Q_RETURN_ARG(bool, result), Q_ARG(QUrl, path)));
        QCOMPARE(result, expected);
    }

    void type(const QString &text)
    {
        QTRY_VERIFY_WITH_TIMEOUT(window->activeFocusItem()
            && window->activeFocusItem()->objectName() == "editor" + QString::number(tabs->currentIndex()), 1200);
        for (QChar letter : text)
            QTest::keyClick(window, letter.toLatin1());
    }

    QUrl file(const QString &name, const QByteArray &content)
    {
        QFile f(folder.filePath(name));
        if (!f.open(QIODevice::WriteOnly) || f.write(content) != content.size())
            return {};
        return QUrl::fromLocalFile(f.fileName());
    }

    QByteArray read(const QUrl &url)
    {
        QFile f(url.toLocalFile());
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
    }

    void submitSaveDialog(QObject *save, const QUrl &path)
    {
        QTRY_VERIFY(save->property("visible").toBool());
        // Quick dialogs can use a separate popup window. Drive the visible
        // field so the dialog itself commits the selection on acceptance.
        const auto field = []() -> QQuickItem * {
            for (auto *w : QGuiApplication::allWindows()) {
                if (auto *quick = qobject_cast<QQuickWindow *>(w))
                    if (auto *input = visibleItem(quick->contentItem(), "fileNameTextField"))
                        return input;
            }
            return nullptr;
        };
        QTRY_VERIFY_WITH_TIMEOUT(field(), 1800);
        auto *input = field();
        auto *dialogWindow = input->window();
        input->forceActiveFocus();
        QTest::keyClick(dialogWindow, Qt::Key_A, Qt::ControlModifier);
        for (auto ch : path.fileName())
            QTest::keyClick(dialogWindow, ch.toLatin1());
        QTest::keyClick(dialogWindow, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!save->property("visible").toBool(), 1800);
        QCOMPARE(save->property("selectedFile").toUrl(), path);
        // The offscreen platform has no window manager to return keyboard
        // focus from a separate file picker to its parent.
        if (dialogWindow != window) {
            window->requestActivate();
            QTRY_COMPARE(QGuiApplication::focusWindow(), window);
        }
    }

    void capture(const QString &filename)
    {
        const QString dir = qEnvironmentVariable("NOTEPADD_CAPTURES");
        if (!dir.isEmpty()) {
            QTest::qWait(70);
            QVERIFY(window->grabWindow().save(QDir(dir).filePath(filename)));
        }
    }

    void restartEditor()
    {
        engine.reset();
        tabs.reset();
        tabs = std::make_unique<EditorTabs>();
        tabs->startRecovery();
        engine = std::make_unique<QQmlApplicationEngine>();
        engine->addImportPath(NOTEPADD_QML_PATH);
        engine->setInitialProperties({{"tabs", QVariant::fromValue(tabs.get())}});
        engine->load(QUrl::fromLocalFile(NOTEPADD_WINDOW_FIXTURE));
        QVERIFY(!engine->rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
        QVERIFY(window);
        view = window->findChild<QObject *>("view");
        QVERIFY(view);
        QVERIFY(QTest::qWaitForWindowActive(window));
    }

    void submitNote(const QString &name)
    {
        QTRY_VERIFY(item("noteTitle") && item("noteTitle")->hasActiveFocus());
        QCOMPARE(item("noteTitle")->property("selectedText"), item("noteTitle")->property("text"));
        for (auto letter : name)
            QTest::keyClick(window, letter.toLatin1());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!item("confirmNote"));
    }

    void openIllustrated(const QByteArray &raw, QSignalSpy &calls, int imageCount = 1)
    {
        auto note = Accounts::FastmailNoteMime::decode(raw);
        QCOMPARE(note["images"].toInt(), imageCount);
        note.insert("original", QString::fromLatin1(raw.toBase64()));
        note.insert("favorite", false);
        note.insert("readonly", false);
        note.insert("id", "935b693b-14ff-4c65-90dc-e9e2aa98a8eb");
        note.insert("etag", "21:54");
        auto *sync = tabs->noteSync();
        auto reply = [&](const QByteArray &json) {
            QCOMPARE(calls.size(), 1);
            sync->complete(calls.takeFirst().at(0).toULongLong(), json);
        };
        sync->start();
        reply(R"([{"id":"d5c00d45-c181-40e0-aa6f-4bb06cf4a885","generation":"29252794-245c-402f-ae43-c1fb5308ec5a","label":"Fastmail · Studio","provider":"fastmail"}])");
        reply(R"({"notes":[{"id":"935b693b-14ff-4c65-90dc-e9e2aa98a8eb","etag":"21:54"}]})");
        reply(QJsonDocument(QJsonObject{{"note", note}}).toJson());
        QVERIFY(sync->select("29252794-245c-402f-ae43-c1fb5308ec5a"));
        window->resize(1024, 700);
        click("toggleNotes");
        click("noteRow0");
    }

private slots:
    void initTestCase()
    {
        const auto directory = qEnvironmentVariable("ENCHANT_CONFIG_DIR") + "/hunspell";
        QVERIFY(QDir().mkpath(directory));
        QFile aff(directory + "/zz_ZZ.aff"), dic(directory + "/zz_ZZ.dic");
        QVERIFY(aff.open(QIODevice::WriteOnly) && dic.open(QIODevice::WriteOnly));
        QVERIFY(aff.write("SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\n") > 0);
        QVERIFY(dic.write("18\ntrail\njournal\nthe\nmorning\nlight\nwas\nbeautiful\nwe\ntook\nbeside\nriver\n"
                          "contact\nmap\nhello\nworld\nridge\npath\ntrips\n") > 0);
    }

    void init()
    {
        QVERIFY(folder.isValid());
        QVERIFY(QDir::setCurrent(folder.path()));
        const auto state = folder.filePath(QString::fromLatin1(QTest::currentTestFunction()));
        QVERIFY(qputenv("XDG_STATE_HOME", state.toUtf8()));
        QVERIFY(qputenv("XDG_DATA_HOME", (state + "/data").toUtf8()));
        restartEditor();
    }

    void cleanup()
    {
        engine.reset();
        QVERIFY(QDir::setCurrent(QDir::homePath()));
        tabs.reset();
    }

    void pasteCalculatorResult()
    {
        const QLocale previous;
        const auto restoreLocale = qScopeGuard([previous] { QLocale::setDefault(previous); });
        QLocale::setDefault(QLocale("de_DE"));
        Calculator::Calculation calculator;
        calculator.setExpression("12,5 / 4");
        QVERIFY(calculator.calculate());
        QVERIFY(calculator.copyResult());

        QTRY_VERIFY(item("editor0") && item("editor0")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE(tabs->current()->text(), "3,125");

        // History copies the localized number without the approximation marker.
        calculator.setExpression("1 / 3");
        QVERIFY(calculator.calculate());
        QVERIFY(calculator.approximate());
        QVERIFY(calculator.copyEntry(0));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE(tabs->current()->text(), "0,3333333333333333");
    }

    void noteActionsAndSearch()
    {
        QVERIFY(!tabs->library()->available());
        click("toggleNotes");
        QVERIFY(item("notesEmpty"));
        click("newNote");
        QTRY_VERIFY(item("noteTitle"));
        item("noteTitle")->setProperty("text", "   ");
        QVERIFY(!item("confirmNote")->isEnabled());
        click("cancelNote");
        QCOMPARE(tabs->library()->count(), 0);
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
        submitNote("shopping");
        const auto first = tabs->current()->noteId();
        QVERIFY(!first.isEmpty());
        QCOMPARE(tabs->rowCount(), 1);
        type("bread and coffee");
        QTRY_VERIFY(item("noteStatus") && item("noteStatus")->property("text").toString() == "Saved locally");
        QVERIFY(!item("draftStatus"));
        click("newNote");
        submitNote("garden");
        type("plant mint");
        click("renameNote0");
        submitNote("herbs");
        QCOMPARE(tabs->current()->title(), "herbs");
        QCOMPARE(tabs->current()->text(), "plant mint");
        click("pinNote1");
        QTRY_VERIFY(item("noteRow0") && item("noteRow0")->property("noteId").toString() == first);
        QVERIFY(item("noteRow0")->property("pinned").toBool());
        click("noteRow0");
        QCOMPARE(tabs->rowCount(), 2);
        QCOMPARE(tabs->current()->noteId(), first);
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            capture("notes-" + style + ".png");
        }
        click("deleteNote1");
        capture("confirm-delete.png");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("confirmNote"));
        QCOMPARE(tabs->rowCount(), 2);
        click("deleteNote1");
        click("confirmNote");
        QTRY_COMPARE(tabs->rowCount(), 1);
        QCOMPARE(tabs->current()->noteId(), first);
        restartEditor();
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(item("notesSearch") && item("notesSearch")->hasActiveFocus());
        QCOMPARE(tabs->library()->count(), 1);
        QTRY_VERIFY(item("noteRow0") && item("noteRow0")->property("pinned").toBool());
        for (const auto c : QByteArray("coffee"))
            QTest::keyClick(window, c, Qt::ShiftModifier);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(tabs->current()->noteId(), first);
        QCOMPARE(tabs->current()->text(), "bread and coffee");
        click("pinNote0");
        QTRY_VERIFY(item("noteRow0") && !item("noteRow0")->property("pinned").toBool());
        click("deleteNote0");
        click("confirmNote");
        QTRY_COMPARE(tabs->library()->count(), 0);
        QCOMPARE(tabs->rowCount(), 1);
        QVERIFY(tabs->current()->text().isEmpty());
        QVERIFY(tabs->current()->noteId().isEmpty());
    }

    void savedNoteReading()
    {
        window->resize(920, 610);
        click("toggleNotes");
        auto *library = tabs->library();
        const auto source = QStringLiteral("📍 Café\u00a0stop\n\n## Camera bag\n\n- [x] Charge\n- [ ] Pack");
        auto note = library->create("Field day", source);
        QVERIFY(note);
        click("noteRow0");
        click("readNote");
        QTRY_VERIFY(item("noteReading"));
        QVERIFY(item("notesSidebar"));
        const auto meta = library->metadata(note->id, note->revision);
        QVERIFY(meta.value("updated").toLongLong() > 0);
        QVERIFY(!meta.value("pinned").toBool());
        click("readingPin");
        QTRY_VERIFY(tabs->current()->savedNote().pinned);
        QVERIFY(library->metadata(note->id, note->revision).isEmpty());
        click("readingTask3");
        QTRY_COMPARE(tabs->current()->text(), QString(source).replace("[ ]", "[x]"));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(tabs->current()->text(), source);
        window->resize(450, 560);
        QTRY_VERIFY(!item("notesSidebar"));
        QVERIFY(item("noteReading"));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item("searchField") && !item("notesSidebar"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(item("noteReading"));
        click("formatBold");
        QTRY_VERIFY(item("editor0") && !item("noteReading"));
        QVERIFY(tabs->current()->text().contains("****"));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(tabs->current()->text(), source);
        QVERIFY(tabs->flushNotes());
        QCOMPARE(library->read(note->id)->text, source);
    }

    void noteVersionHistory()
    {
        window->resize(1024, 630);
        QVERIFY(!item("openNoteHistory"));
        click("toggleNotes");
        auto *library = tabs->library();
        auto note = library->create("Cedar Ridge", "Saturday morning\nMeet at the bridge at 8.\nBring a trail map.\n\nWalk to the lake.");
        QVERIFY(note);
        const auto photo = Accounts::FastmailNoteMime::preview(illustratedNote());
        QVERIFY(photo && !photo->images.isEmpty());
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        note = library->addImages(note->id, note->revision,
            {{id, photo->images.first().bytes, "image/png", "At the lake"}});
        QVERIFY(note);
        note = library->setImageCaption(note->id, note->revision, id, "Morning light");
        QVERIFY(note);
        click("noteRow0");
        click("toggleNotes");
        QTRY_VERIFY(item("localImage0"));
        auto *doc = tabs->current();
        const QString latest = "Saturday morning\nMeet at the station at 9.\nBring a trail map.\nPack water and binoculars.\n\nWalk to the lake.";
        doc->setText(latest);
        click("openNoteHistory");
        QTRY_VERIFY(item("historyChanges"));
        QVERIFY(!doc->modified());
        QCOMPARE(tabs->history()->entries().size(), 3);
        QCOMPARE(tabs->history()->comparison().value("added"), 2);
        QCOMPARE(tabs->history()->comparison().value("removed"), 1);
        capture("compare-versions.png");
        click("historyOlder");
        QCOMPARE(item("historyVersion")->property("currentIndex"), 1);
        QTRY_VERIFY(item("historyText0"));
        QVERIFY(item("historyText0")->property("text").toString().contains("At the lake"));
        capture("compare-pictures.png");
        click("historyNewer");
        click("restoreNoteVersion");
        capture("confirm-restore.png");
        click("closeNoteHistory");
        QCOMPARE(doc->text(), latest);
        click("historyOlder");
        click("restoreNoteVersion");
        click("restoreNoteVersion");
        QTRY_VERIFY(!view->property("dialogOpen").toBool());
        QCOMPARE(doc->text(), note->text);
        QCOMPARE(item("editor0")->property("text"), note->text);
        QTRY_VERIFY(item("localImage0"));
        click("localImage0");
        QTRY_VERIFY(item("viewCaption"));
        QCOMPARE(item("viewCaption")->property("text"), "At the lake");
        click("closeNoteImage");
        QTRY_VERIFY(item("editor0")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier | Qt::AltModifier);
        QTRY_VERIFY(item("historyChanges"));
        window->resize(420, 340);
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            window->requestUpdate();
            QTRY_VERIFY_WITH_TIMEOUT(!rendered.isEmpty(), 1500);
            QTRY_VERIFY(item("historyChanges") && item("historyChanges")->height() >= 40);
            const auto *button = item("restoreNoteVersion");
            QVERIFY(button && QRectF({}, window->size()).contains(button->mapRectToScene(button->boundingRect())));
            capture("history-" + style + ".png");
        }
        click("restoreNoteVersion");
        click("restoreNoteVersion");
        QTRY_COMPARE(doc->text(), latest);
        QTRY_VERIFY(item("editor0"));
        QCOMPARE(item("editor0")->property("text"), latest);
        QVERIFY(!doc->modified());
        window->resize(1024, 630);
        capture("version-restored.png");
    }

    void noteHistorySettings()
    {
        window->resize(960, 600);
        click("toggleNotes");
        auto *library = tabs->library();
        const auto initial = library->create("Ideas", "Version one");
        QVERIFY(initial);
        click("noteRow0");
        click("toggleNotes");
        click("openNoteHistory");
        QTRY_VERIFY(item("historyStatus"));
        QVERIFY(!item("restoreNoteVersion"));
        click("closeNoteHistory");
        auto *doc = tabs->current();
        doc->setText("Version two");
        QVERIFY(tabs->flushNotes());
        doc->setText("Version three");
        QVERIFY(tabs->flushNotes());
        click("preferences");
        click("historyPreferences");
        QTRY_VERIFY(item("historyDays"));
        QCOMPARE(item("historyDays")->property("value"), 30);
        QCOMPARE(item("historyCount")->property("value"), 100);
        QCOMPARE(item("historyStorage")->property("value"), 128);
        capture("history-preferences.png");
        item("historyCount")->setProperty("value", 1);
        item("historyDays")->setProperty("value", 7);
        item("historyStorage")->setProperty("value", 64);
        click("applyHistoryOptions");
        QTRY_VERIFY(item("historyWarning"));
        capture("history-limits.png");
        click("cancelHistoryOptions");
        click("cancelHistoryOptions");
        click("openNoteHistory");
        QTRY_COMPARE(tabs->history()->entries().size(), 2);
        click("closeNoteHistory");
        click("preferences");
        click("historyPreferences");
        QTRY_VERIFY(item("historyCount"));
        item("historyCount")->setProperty("value", 1);
        click("applyHistoryOptions");
        click("applyHistoryOptions");
        click("openNoteHistory");
        QTRY_COMPARE(tabs->history()->entries().size(), 1);
        click("closeNoteHistory");
        window->resize(420, 340);
        click("preferences");
        click("historyPreferences");
        QTRY_VERIFY(item("historyCount"));
        QCOMPARE(item("historyCount")->property("value"), 1);
        click("historyDefaults");
        QCOMPARE(item("historyCount")->property("value"), 100);
        click("automaticHistory");
        click("applyHistoryOptions");
        QTRY_VERIFY(item("historyWarning"));
        capture("disable-history.png");
        click("applyHistoryOptions");
        click("openNoteHistory");
        QTRY_VERIFY(item("historyStatus"));
        QVERIFY(!tabs->history()->settings().value("enabled").toBool());
        QVERIFY(tabs->history()->entries().isEmpty());
        QCOMPARE(doc->text(), "Version three");
        click("closeNoteHistory");
    }

    void portableNoteBackups()
    {
        window->resize(1024, 630);
        click("toggleNotes");
        auto *library = tabs->library();
        const auto photo = Accounts::FastmailNoteMime::preview(illustratedNote());
        QVERIFY(photo && !photo->images.isEmpty());
        const auto bytes = photo->images.first().bytes;
        auto trip = library->create("Cedar Ridge", "Walk to the lake before breakfast.");
        QVERIFY(trip);
        trip->pinned = true;
        trip = library->update(*trip);
        QVERIFY(trip);
        trip = library->addImages(trip->id, trip->revision,
            {{QUuid::createUuid().toString(QUuid::WithoutBraces), bytes, "image/png", "Morning light"}});
        QVERIFY(trip);
        QVERIFY(library->organize(trip->id, {}, "Trips", {"Travel", "Hike"}));
        QVERIFY(library->changeLabel(false, {}, "Ideas"));
        QVERIFY(library->create("Field guides", "Look up birds of the southeast"));
        QVERIFY(library->create("Packing list", "Thermos, map and camera"));
        click("noteRow0");
        click("noteBackups");
        QTRY_VERIFY(item("createNoteBackup"));
        capture("backup-dialog.png");
        QTemporaryDir output(folder.filePath("backup-XXXXXX"));
        QVERIFY(output.isValid());
        const auto directory = QUrl::fromLocalFile(output.path());
        auto *picker = window->findChild<QObject *>("noteBackupDestination");
        QVERIFY(picker && picker->setProperty("currentFolder", directory));
        click("createNoteBackup");
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(picker->setProperty("selectedFolder", directory));
        QTRY_COMPARE(picker->property("selectedFolder").toUrl(), directory);
        QVERIFY(QMetaObject::invokeMethod(picker, "accept"));
        window->requestActivate();
        QTRY_VERIFY(!tabs->backup()->busy());
        QVERIFY2(tabs->backup()->error().isEmpty(), qPrintable(tabs->backup()->error()));
        auto name = tabs->backup()->filename();
        QVERIFY(name.endsWith(".notepadd.zip"));
        QVERIFY(QFile::exists(output.filePath(name)));
        capture("backup-created.png");
        click("closeNoteBackups");
        const auto fresh = folder.filePath("recovered-library").toUtf8();
        QVERIFY(qputenv("XDG_DATA_HOME", fresh));
        restartEditor();
        window->resize(1024, 630);
        click("toggleNotes");
        library = tabs->library();
        const auto current = library->create("Packing list", "A different list");
        QVERIFY(current);
        click("noteBackups");
        auto *source = window->findChild<QObject *>("noteBackupSource");
        QVERIFY(source && source->setProperty("currentFolder", directory));
        click("openNoteBackup");
        QTRY_VERIFY(source->property("visible").toBool());
        chooseFirstFile(source, name);
        window->requestActivate();
        QTRY_VERIFY(!tabs->backup()->busy());
        QVERIFY2(tabs->backup()->reviewing(), qPrintable(tabs->backup()->error()));
        QTRY_VERIFY(item("backupNote0") && item("backupNote2"));
        QCOMPARE(item("backupCount")->property("text"), "2 of 3 selected");
        QCOMPARE(item("backupMatch1")->property("text"), "Same title");
        QVERIFY(!item("backupNote1")->property("checked").toBool());
        QCOMPARE(library->count(), 1);
        capture("restore-selection.png");
        click("selectNoNotes");
        click("restoreEmptyFolders");
        QVERIFY(!item("restoreSelectedNotes")->isEnabled());
        click("selectAllNotes");
        QCOMPARE(item("backupCount")->property("text"), "3 of 3 selected");
        click("selectNewNotes");
        click("backupNote2");
        QCOMPARE(item("backupCount")->property("text"), "1 of 3 selected");
        click("backupSearch");
        for (const auto c : QByteArray("packing"))
            QTest::keyClick(window, c);
        QTRY_VERIFY(item("backupTitle0") && item("backupTitle0")->property("text") == "Packing list");
        click("selectAllNotes");
        QCOMPARE(item("backupCount")->property("text"), "2 of 3 selected");
        click("selectNoNotes");
        QCOMPARE(item("backupCount")->property("text"), "1 of 3 selected");
        click("backupNote0");
        QCOMPARE(item("backupCount")->property("text"), "2 of 3 selected");
        click("backupSearchClear");
        window->resize(420, 340);
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            window->requestUpdate();
            QTRY_VERIFY_WITH_TIMEOUT(!rendered.isEmpty(), 1500);
            QTRY_VERIFY(item("backupNotes") && item("backupNotes")->height() >= 42);
            QTRY_VERIFY(item("restoreSelectedNotes"));
            const auto *button = item("restoreSelectedNotes");
            QVERIFY(QRectF({}, window->size()).contains(button->mapRectToScene(button->boundingRect())));
            capture("backup-" + style + ".png");
        }
        click("restoreSelectedNotes");
        QTRY_VERIFY(!tabs->backup()->busy());
        QVERIFY2(tabs->backup()->error().isEmpty(), qPrintable(tabs->backup()->error()));
        QCOMPARE(library->count(), 3);
        QCOMPARE(library->folders(), QStringList{"Trips"});
        const auto kept = library->read(current->id);
        QVERIFY(kept);
        QCOMPARE(kept->text, "A different list");
        QTRY_VERIFY(item("backupStatus"));
        capture("backup-restored.png");
        QVERIFY(QFile::resize(output.filePath(name), 18));
        click("openNoteBackup");
        QTRY_VERIFY(source->property("visible").toBool());
        chooseFirstFile(source, name);
        window->requestActivate();
        QTRY_VERIFY(!tabs->backup()->busy());
        QVERIFY(!tabs->backup()->reviewing());
        QVERIFY(!tabs->backup()->error().isEmpty());
        QCOMPARE(library->count(), 3);
        QTRY_COMPARE(item("backupStatus")->property("text"), tabs->backup()->error());
        capture("backup-damaged.png");
        click("closeNoteBackups");
        click("noteRow0");
        QCOMPARE(tabs->current()->noteId(), trip->id);
        QTRY_VERIFY(item("localImage0"));
        const auto images = library->localImages(trip->id, tabs->current()->noteRevision());
        QVERIFY(images && images->size() == 1);
        QCOMPARE(images->first().bytes, bytes);
        QCOMPARE(images->first().caption, "Morning light");
    }

    void recentlyDeletedNotes()
    {
        window->resize(1024, 630);
        click("toggleNotes");
        click("recentlyDeleted");
        QTRY_VERIFY(item("deletedNotesEmpty"));
        click("closeDeletedNotes");
        auto *library = tabs->library();
        const auto other = library->create("Weekend list", "Thermos, map and camera");
        QVERIFY(other);
        QVERIFY(library->remove(other->id, other->revision));
        QVERIFY(library->create("Trail guide", "The east loop is open again."));
        const auto photo = Accounts::FastmailNoteMime::preview(illustratedNote());
        QVERIFY(photo && !photo->images.isEmpty());
        const auto image = photo->images.first().bytes;
        auto note = library->create("Cedar Ridge", "Saturday morning\n\nWe took the north trail to the lookout.");
        QVERIFY(note);
        const auto id = note->id;
        note->pinned = true;
        note = library->update(*note);
        QVERIFY(note);
        note = library->addImages(id, note->revision,
            {{QUuid::createUuid().toString(QUuid::WithoutBraces), image, "image/png", "Sunrise over the lake"}});
        QVERIFY(note);
        QVERIFY(library->organize(id, {}, "Trips", {"Travel", "Hike"}));
        click("noteRow0");
        QTRY_VERIFY(item("localImage0"));
        click("deleteNote0");
        QTRY_VERIFY(item("cancelNote") && item("cancelNote")->hasActiveFocus());
        capture("move-to-recently-deleted.png");
        click("cancelNote");
        QCOMPARE(library->count(), 2);
        click("deleteNote0");
        click("confirmNote");
        QCOMPARE(library->count(), 1);
        QVERIFY(tabs->current()->noteId() != id);
        QCOMPARE(library->recentlyDeleted().size(), 2);
        restartEditor();
        window->resize(1024, 630);
        click("toggleNotes");
        library = tabs->library();
        QTRY_VERIFY(item("recentlyDeleted") && item("recentlyDeleted")->property("text") == "Recently Deleted (2)");
        capture("deleted-sidebar.png");
        click("recentlyDeleted");
        QTRY_VERIFY(item("deletedTitle0") && item("deletedTitle0")->property("text") == "Cedar Ridge");
        QVERIFY(item("deletedDetails0"));
        QCOMPARE(item("deletedDetails0")->property("text"), "Pinned  ·  1 picture  ·  Trips  ·  #Travel  ·  #Hike");
        capture("recently-deleted.png");
        click("deleteForever0");
        QTRY_VERIFY(item("cancelPermanentDelete") && item("cancelPermanentDelete")->hasActiveFocus());
        QVERIFY(item("permanentDeleteMessage")->property("text").toString().contains("Cedar Ridge"));
        capture("delete-forever.png");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("confirmPermanentDelete"));
        QCOMPARE(library->recentlyDeleted().size(), 2);
        click("restoreNote0");
        QTRY_COMPARE(tabs->current()->noteId(), id);
        QCOMPARE(tabs->current()->text(), note->text);
        QTRY_VERIFY(item("localImage0"));
        QVERIFY(item("noteLabels0") && item("noteRow0")->property("pinned").toBool());
        const auto pictures = library->localImages(id, tabs->current()->noteRevision());
        QVERIFY(pictures && pictures->size() == 1);
        QCOMPARE(pictures->first().bytes, image);
        QCOMPARE(pictures->first().caption, "Sunrise over the lake");
        capture("restored-note.png");
        click("recentlyDeleted");
        click("deleteForever0");
        click("cancelPermanentDelete");
        QCOMPARE(library->recentlyDeleted().size(), 1);
        click("deleteForever0");
        click("confirmPermanentDelete");
        QTRY_VERIFY(item("deletedNotesEmpty"));
        click("closeDeletedNotes");
        restartEditor();
        click("toggleNotes");
        QVERIFY(tabs->library()->recentlyDeleted().isEmpty());
        QCOMPARE(tabs->library()->count(), 2);
        QVERIFY(tabs->library()->read(id));
    }

    void deletedNotesInSmallWindows()
    {
        window->resize(420, 340);
        click("toggleNotes");
        auto *library = tabs->library();
        const auto note = library->create("Saturday walk", "Creek and hillside");
        QVERIFY(note);
        QVERIFY(library->organize(note->id, {}, "Trips", {"Trail"}));
        QVERIFY(library->remove(note->id, note->revision));
        click("recentlyDeleted");
        QTRY_VERIFY(item("restoreNote0"));
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            window->requestUpdate();
            QTRY_VERIFY_WITH_TIMEOUT(!rendered.isEmpty(), 1500);
            auto *list = item("deletedNotesList");
            QVERIFY(list);
            for (const auto *name : {"deleteForever0", "restoreNote0"}) {
                auto *control = item(name);
                QVERIFY(control);
                QTRY_VERIFY2_WITH_TIMEOUT(list->mapRectToScene(list->boundingRect())
                    .contains(control->mapRectToScene(control->boundingRect())), qPrintable(style), 1200);
            }
            capture("deleted-" + style + ".png");
        }
        click("deleteForever0");
        QTRY_VERIFY(item("confirmPermanentDelete"));
        // A second session restored and removed the same note during confirmation.
        NoteLibrary peer;
        QVERIFY(peer.open());
        const auto revision = peer.recentlyDeleted().first().toMap().value("revision").toString();
        QVERIFY(peer.restoreNote(note->id, revision));
        const auto restored = peer.read(note->id);
        QVERIFY(restored);
        QVERIFY(peer.remove(note->id, restored->revision));
        click("confirmPermanentDelete");
        QTRY_VERIFY(item("deletedNotesMessage") && item("deletedNotesMessage")->property("text").toString().contains("changed"));
        QCOMPARE(library->recentlyDeleted().size(), 1);
        click("restoreNote0");
        QTRY_VERIFY(!item("notesSidebar") && tabs->current()->noteId() == note->id);
    }

    void organizeAndSearchNotes()
    {
        QCOMPARE(QGuiApplication::platformName(), "offscreen");
        window->resize(1024, 630);
        auto *library = tabs->library();
        click("toggleNotes");
        QVERIFY(library->create("Packing list", "Trail map, water, camera"));
        QVERIFY(library->create("Reading list", "Field guides"));
        click("newNote");
        submitNote("Cedar Ridge");
        auto *doc = tabs->current();
        doc->setText("Saturday morning\n\nWe took the north trail to the lookout.\nThe boardwalk was still damp from last night.");
        QVERIFY(tabs->flushNotes());
        const auto original = Accounts::FastmailNoteMime::preview(illustratedNote());
        QVERIFY(original && !original->images.isEmpty());
        QGuiApplication::clipboard()->setImage(QImage::fromData(original->images.first().bytes));
        click("pasteNoteImage");
        QGuiApplication::clipboard()->clear();
        click("localImage0");
        click("editImageCaption");
        QTRY_VERIFY(item("captionInput"));
        item("captionInput")->setProperty("text", "Sunrise over the lake");
        click("saveCaption");
        click("closeNoteImage");
        click("pinNote0");
        click("organizeNote0");
        click("newNoteFolder");
        QTRY_VERIFY(item("noteLabelName"));
        item("noteLabelName")->setProperty("text", "Trips");
        click("confirmNoteLabel");
        QTRY_VERIFY_WITH_TIMEOUT(!item("noteLabelName"), 1000);
        QCOMPARE(library->folders(), QStringList{"Trips"});
        QVERIFY(item("noteTags"));
        item("noteTags")->setProperty("text", "Travel, #Hike, HIKE");
        click("applyOrganization");
        QTRY_VERIFY(item("noteLabels0"));
        QCOMPARE(item("noteLabels0")->property("text").toString(), "Trips  ·  #Travel  ·  #Hike");
        capture("organized-notes.png");
        click("organizeNote0");
        QTRY_VERIFY(item("addNoteTag"));
        QCOMPARE(item("noteTags")->property("text"), "Travel, Hike");
        capture("file-note.png");
        item("noteTags")->setProperty("text", "Do not save");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("noteTags"));
        QCOMPARE(library->tags(), (QStringList{"Hike", "Travel"}));
        click("filterNotes");
        auto choose = [&](const QString &name, int index) {
            QTRY_VERIFY(item(name));
            auto *combo = item(name);
            combo->forceActiveFocus();
            for (int step = 0; step < index; ++step)
                QTest::keyClick(window, Qt::Key_Down);
            QCOMPARE(combo->property("currentIndex").toInt(), index);
        };
        choose("noteFolder", 2);
        choose("noteTagFilter", 1);
        choose("noteSort", 2);
        click("notesWithPictures");
        capture("filters.png");
        click("applyOrganization");
        QCOMPARE(library->folderFilter(), "Trips");
        QCOMPARE(library->tagFilter(), "Hike");
        QCOMPARE(library->sortOrder(), "title");
        QVERIFY(library->picturesOnly());
        QCOMPARE(library->count(), 1);
        QTRY_VERIFY(item("notesSearch") && item("notesSearch")->hasActiveFocus());
        for (const auto c : QByteArray("sunrise"))
            QTest::keyClick(window, c);
        QTRY_VERIFY(item("noteRow0") && item("noteRow0")->property("matchedCaption") == "Sunrise over the lake");
        capture("caption-search.png");
        click("clearNoteFilters");
        QCOMPARE(library->count(), 1);
        QVERIFY(!library->picturesOnly());
        QCOMPARE(library->sortOrder(), "title");
        restartEditor();
        click("toggleNotes");
        auto *restored = tabs->library();
        QCOMPARE(restored->sortOrder(), "title");
        QCOMPARE(restored->count(), 3);
        QTRY_VERIFY(item("noteRow0") && item("noteRow0")->property("title") == "Cedar Ridge");
        QTRY_VERIFY(item("noteRow1") && item("noteRow1")->property("title") == "Packing list");
        click("filterNotes");
        click("resetNoteFilters");
        click("applyOrganization");
        QCOMPARE(restored->sortOrder(), "recent");
    }

    void manageNoteLabels()
    {
        window->resize(420, 340);
        click("toggleNotes");
        click("filterNotes");
        click("newNoteFolder");
        QTRY_VERIFY(item("noteLabelName"));
        item("noteLabelName")->setProperty("text", "A,B");
        click("confirmNoteLabel");
        QTRY_VERIFY(item("noteLabelMessage") && item("noteLabelMessage")->property("text").toString().contains("commas"));
        item("noteLabelName")->setProperty("text", "Walks");
        click("confirmNoteLabel");
        click("applyOrganization");
        auto *library = tabs->library();
        QCOMPARE(library->folderFilter(), "Walks");
        QCOMPARE(library->count(), 0);
        click("newNote");
        submitNote("Riverside");
        const auto id = tabs->current()->noteId();
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(item("noteLabels0"));
        QCOMPARE(item("noteLabels0")->property("text"), "Walks");
        click("organizeNote0");
        QTRY_VERIFY(item("noteTags"));
        item("noteTags")->setProperty("text", "Nature");
        click("applyOrganization");
        click("filterNotes");
        QTRY_VERIFY(item("noteTagFilter"));
        item("noteTagFilter")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Down);
        click("editNoteTag");
        QTRY_VERIFY(item("noteLabelName"));
        item("noteLabelName")->setProperty("text", "#Outdoors");
        click("confirmNoteLabel");
        QCOMPARE(library->tags(), QStringList{"Outdoors"});
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            capture("filters-" + style + ".png");
            for (const auto *name : {"noteFolder", "noteTagFilter", "noteSort", "notesWithPictures", "applyOrganization"}) {
                auto *control = item(name);
                QVERIFY(control);
                QVERIFY(QRectF({}, window->size()).contains(control->mapRectToScene(control->boundingRect())));
            }
        }
        click("editNoteFolder");
        click("removeNoteLabel");
        capture("remove-folder.png");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("confirmNoteLabel"));
        QCOMPARE(library->folders(), QStringList{"Walks"});
        click("editNoteFolder");
        click("removeNoteLabel");
        click("confirmNoteLabel");
        click("applyOrganization");
        QVERIFY(library->folders().isEmpty());
        QVERIFY(library->folderFilter().isEmpty());
        QCOMPARE(library->tagFilter(), "Outdoors");
        QCOMPARE(library->count(), 1);
        QVERIFY(library->read(id));
        QTRY_VERIFY(item("noteLabels0") && item("noteLabels0")->property("text") == "#Outdoors");
    }

    void accountNotesAndRetention()
    {
        const QString key = "29252794-245c-402f-ae43-c1fb5308ec5a";
        const auto accounts = R"([{"id":"d5c00d45-c181-40e0-aa6f-4bb06cf4a885","generation":"29252794-245c-402f-ae43-c1fb5308ec5a","label":"Nextcloud · Work"}])";
        auto *sync = tabs->noteSync();
        QSignalSpy calls(sync, &NoteSync::requested);
        auto reply = [&](const QByteArray &json) {
            QCOMPARE(calls.size(), 1);
            sync->complete(calls.takeFirst().at(0).toULongLong(), json);
        };
        sync->start();
        reply(accounts);
        reply(R"({"notes":[{"id":"41","etag":"a"}]})");
        reply(R"({"note":{"id":"41","etag":"a","content":"Cedar Ridge","title":"Weekend walks","favorite":true,"readonly":false}})");
        click("toggleNotes");
        QTRY_VERIFY(item("noteCollection"));
        QCOMPARE(tabs->library()->count(), 0);
        auto choose = [&](const QString &name) {
            QTRY_VERIFY(item(name));
            auto *combo = item(name);
            QCOMPARE(combo->property("currentIndex").toInt(), 0);
            combo->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Down);
            QTRY_COMPARE(combo->property("currentIndex").toInt(), 1);
        };
        choose("noteCollection");
        QCOMPARE(tabs->library()->collection(),key);
        QVERIFY(!item("recentlyDeleted"));
        QVERIFY(!item("noteBackups"));
        click("noteRow0");
        QCOMPARE(tabs->current()->text(), "Cedar Ridge");
        capture("nextcloud.png");
        click("syncNow");
        reply(accounts);
        reply(R"({"notes":[{"id":"41","etag":"b"}]})");
        reply(R"({"note":{"id":"41","etag":"b","content":"Lake trail","title":"Walks","favorite":true,"readonly":true}})");
        QTRY_VERIFY(item("editor0") && item("editor0")->property("readOnly").toBool());
        QCOMPARE(item("editor0")->property("text").toString(),"Lake trail");
        QTRY_COMPARE(tabs->statistics()->document()["words"], 2);
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTRY_VERIFY(item("searchField"));
        item("searchField")->setProperty("text", "Lake");
        QTRY_COMPARE(tabs->finder()->count(), 1);
        QVERIFY(!item("replaceField"));
        QVERIFY(!item("findExpand")->isEnabled());
        QTRY_COMPARE(tabs->statistics()->selection()["words"], 1);
        tabs->finder()->replace("River", true, 0, 4);
        QVERIFY(!tabs->finder()->error().isEmpty());
        QCOMPARE(tabs->current()->text(), "Lake trail");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!view->property("finding").toBool());
        QVERIFY(!item("deleteNote0"));
        click("saveToNotes");
        submitNote("local copy");
        QCOMPARE(tabs->library()->collection(), QString{});
        QCOMPARE(tabs->current()->text(),"Lake trail");
        QVERIFY(!tabs->current()->lockedNote());
        click("saveToNotes");
        choose("noteDestination");
        capture("choose-destination.png");
        click("confirmNote");
        QTRY_COMPARE(tabs->current()->collection(),key);
        QCOMPARE(tabs->current()->syncState(),"queued");
        capture("pending.png");
        sync->invalidate();
        sync->sync();
        reply("[]");
        QTRY_VERIFY(item("keepCollection"));
        capture("disconnected.png");
        click("removeCollection");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("confirmDetach"));
        QCOMPARE(tabs->library()->count(),2);
        click("keepCollection");
        click("confirmDetach");
        QTRY_COMPARE(tabs->library()->collection(),QString{});
        QCOMPARE(tabs->library()->count(),3);
        QCOMPARE(tabs->current()->collection(),QString{});
        QVERIFY(!item("noteCollection"));
    }

    void fastmailOriginalPreview()
    {
        const auto raw = illustratedNote();
        QSignalSpy calls(tabs->noteSync(), &NoteSync::requested);
        openIllustrated(raw, calls);
        auto *doc = tabs->current();
        const auto originalText = doc->text();
        const auto revision = doc->noteRevision();
        QVERIFY(originalText.contains("Cedar Ridge"));
        click("viewOriginal");
        QTRY_VERIFY(item("previewPicture"));
        QCOMPARE(item("previewTitle")->property("text"), "Weekend walks");
        QVERIFY(item("previewText") && item("previewText")->property("readOnly").toBool());
        QCOMPARE(item("previewPicture")->property("picture").value<QImage>().width(), 1600);
        QVERIFY(item("previewPicture")->height() > 100);
        QVERIFY(!item("previewPlaceholder"));
        capture("fastmail-preview.png");
        item("previewText")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_X);
        QTest::keyClick(window, Qt::Key_F9);
        QVERIFY(!view->property("coding").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("previewPicture"));
        QCOMPARE(doc->text(), originalText);
        QCOMPARE(doc->noteRevision(), revision);
        auto *editor = item("editor" + QString::number(tabs->currentIndex()));
        QVERIFY(editor);
        QTRY_VERIFY(editor->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End, Qt::ControlModifier);
        type(" draft");
        const auto draft = doc->text();
        QVERIFY(draft.endsWith(" draft"));
        QTest::keyClick(window, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(editor->property("selectedText").toString(), "t");
        click("viewOriginal");
        QVERIFY(tabs->flushNotes());
        QTRY_VERIFY(item("previewPicture"));
        QCOMPARE(item("backToText")->property("text"), "Back to Draft");
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            window->resize(420, 340);
            QTest::qWait(35);
            auto *back = item("backToText");
            QVERIFY(back && QRectF({}, window->size()).contains(back->mapRectToScene(back->boundingRect())));
            back->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_PageDown);
            QTRY_VERIFY(item("previewScroll")->property("contentY").toReal() > 0);
            if (style == "simple")
                capture("compact-preview.png");
        }
        click("backToText");
        QTRY_VERIFY(editor->hasActiveFocus());
        QCOMPARE(doc->text(), draft);
        QCOMPARE(editor->property("selectedText").toString(), "t");
        for (const auto *name : {"viewOriginal", "saveOriginal", "publishFastmail"}) {
            auto *button = item(name);
            QVERIFY2(button && QRectF({}, window->size()).contains(button->mapRectToScene(button->boundingRect())), name);
        }
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(doc->text(), originalText);
        QVERIFY(tabs->flushNotes());
        const auto path = QUrl::fromLocalFile(folder.filePath("Previewed.eml"));
        QVERIFY(tabs->library()->exportOriginal(doc->noteId(), doc->noteRevision(), path));
        QCOMPARE(read(path), raw);
        QVERIFY(calls.isEmpty());
        click("viewOriginal");
        tabs->newTab();
        QTRY_VERIFY(!view->property("dialogOpen").toBool());
        QVERIFY(!item("previewPicture"));
    }

    void localNoteImages()
    {
        QCOMPARE(QGuiApplication::platformName(), "offscreen");
        QVERIFY(!item("addNoteImages"));
        QSignalSpy calls(tabs->noteSync(), &NoteSync::requested);
        window->resize(1024, 610);
        click("toggleNotes");
        click("newNote");
        submitNote("weekend walks");
        auto *doc = tabs->current();
        const auto id = doc->noteId();
        QVERIFY(!id.isEmpty());
        auto *clipboard = QGuiApplication::clipboard();
        const QString plan = "Cedar Ridge   ·   Saturday at sunrise\n\n"
            "Follow the creek past the lookout.\nMeet at the north trailhead at 6:30.\n\n"
            "Pack water, a warm layer and the camera.";
        clipboard->setText(plan);
        QTRY_VERIFY(item("editor0") && item("editor0")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE(doc->text(), plan);

        const auto original = Accounts::FastmailNoteMime::preview(illustratedNote());
        QVERIFY(original && !original->images.isEmpty());
        const auto bytes = original->images.front().bytes;
        const auto photo = QImage::fromData(bytes);
        auto *mime = new QMimeData;
        mime->setData("image/png", bytes);
        mime->setText("do not replace the text selection");
        clipboard->setMimeData(mime);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE(doc->localImageCount(), 1);
        QCOMPARE(doc->text(), plan);
        click("localImage0");
        clipboard->clear();
        click("copyNoteImage");
        QCOMPARE(clipboard->mimeData()->data("image/png"), bytes);
        click("closeNoteImage");
        QTest::keyClick(window, Qt::Key_End, Qt::ControlModifier);
        clipboard->setImage(photo.copy(1230, 0, 530, 780));
        click("pasteNoteImage");
        QTRY_COMPARE(doc->localImageCount(), 2);
        clipboard->clear();

        QBuffer jpeg;
        QVERIFY(jpeg.open(QIODevice::WriteOnly));
        QVERIFY(photo.copy(0, 0, 940, 780).save(&jpeg, "JPEG"));
        const auto path = file("lookout.jpg", jpeg.data());
        QMimeData dropData;
        dropData.setUrls({path});
        auto *area = item("localNoteImages");
        QVERIFY(area);
        const auto pos = area->mapToScene(area->boundingRect().center()).toPoint();
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        QDragEnterEvent enter(QPointF(pos), Qt::CopyAction, &dropData, Qt::LeftButton, {});
#else
        QDragEnterEvent enter(pos, Qt::CopyAction, &dropData, Qt::LeftButton, {});
#endif
        QCoreApplication::sendEvent(window, &enter);
        QVERIFY(enter.isAccepted());
        QTRY_VERIFY(area->property("dragging").toBool());
        capture("drop-images.png");
        QDropEvent drop(pos, Qt::CopyAction, &dropData, Qt::LeftButton, {});
        QCoreApplication::sendEvent(window, &drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(drop.dropAction(), Qt::CopyAction);
        QVERIFY(view->property("imageOperationPending").toBool());
        QVERIFY(!item("saveAs")->isEnabled());
        QVERIFY(!window->close());
        QTRY_COMPARE(doc->localImageCount(), 3);
        QTRY_VERIFY(item("localImage2"));
        QCOMPARE(doc->text(), plan);
        capture("local-images.png");

        click("removeLocalImage2");
        QTRY_VERIFY(item("cancelImageRemoval") && item("cancelImageRemoval")->hasActiveFocus());
        capture("remove-image.png");
        click("cancelImageRemoval");
        QCOMPARE(doc->localImageCount(), 3);
        item("localImage2")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Delete);
        click("confirmImageRemoval");
        QTRY_COMPARE(doc->localImageCount(), 2);
        QCOMPARE(read(path), jpeg.data());
        QCOMPARE(calls.size(), 0);
        restartEditor();
        click("toggleNotes");
        click("noteRow0");
        QTRY_VERIFY(item("localImage1"));
        QTRY_VERIFY(item("noteThumbnail1") && item("noteThumbnail1")->width() > 0);
        QCOMPARE(item("noteThumbnail1")->property("picture").value<QImage>().height(), 200);
        QCOMPARE(item("saveAs")->property("text").toString(), "Save Text…");
        QCOMPARE(tabs->current()->noteId(), id);
        QCOMPARE(tabs->current()->localImageCount(), 2);
        QCOMPARE(tabs->current()->text(), plan);
        const auto images = tabs->library()->localImages(id, tabs->current()->noteRevision());
        QVERIFY(images && images->size() == 2);
        QCOMPARE(images->front().bytes, bytes);
        QCOMPARE(QImage::fromData(images->last().bytes).size(), QSize(530, 780));
        click("toggleNotes");
        window->resize(420, 340);
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            QTRY_VERIFY(item("editor0")->height() > 35);
            QVERIFY(item("addNoteImages") && item("pasteNoteImage") && item("localImage0"));
            capture("local-images-" + style + ".png");
        }
        window->resize(900, 600);
        auto *save = window->findChild<QObject *>("saveDialog");
        QVERIFY(save && save->setProperty("currentFolder", QUrl::fromLocalFile(folder.path())));
        click("saveAs");
        const auto textFile = QUrl::fromLocalFile(folder.filePath("walks.txt"));
        submitSaveDialog(save, textFile);
        QTRY_COMPARE(tabs->current()->fileUrl(), textFile);
        QCOMPARE(read(textFile), plan.toUtf8());
        QVERIFY(!item("localImageStrip"));
        const auto retained = tabs->library()->read(id);
        QVERIFY(retained);
        QCOMPARE(retained->localImageCount, 2);
    }

    void localImageFilePicker()
    {
        click("toggleNotes");
        click("newNote");
        submitNote("sunrise");
        QTemporaryDir images(folder.filePath("pictures-XXXXXX"));
        QVERIFY(images.isValid());
        const auto original = Accounts::FastmailNoteMime::preview(illustratedNote());
        QVERIFY(original && !original->images.isEmpty());
        const auto bytes = original->images.front().bytes;
        const auto path = file(QDir(folder.path()).relativeFilePath(images.filePath("sunrise.png")), bytes);
        auto *choose = window->findChild<QObject *>("chooseNoteImages");
        QVERIFY(choose && choose->setProperty("currentFolder", QUrl::fromLocalFile(images.path())));
        click("addNoteImages");
        QTRY_VERIFY(choose->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(choose, "reject"));
        QTRY_VERIFY(!choose->property("visible").toBool());
        QCOMPARE(tabs->current()->localImageCount(), 0);
        window->requestActivate();
        click("addNoteImages");
        QTRY_VERIFY(choose->property("visible").toBool());
        chooseFirstFile(choose, "sunrise.png");
        window->requestActivate();
        QTRY_COMPARE(tabs->current()->localImageCount(), 1);
        click("localImage0");
        QTRY_VERIFY(item("fullNoteImage"));
        QCOMPARE(read(path), bytes);
        click("closeNoteImage");
        QTRY_VERIFY(item("editor0")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_F9);
        QTRY_VERIFY(view->property("coding").toBool());
        auto *clipboard = QGuiApplication::clipboard();
        QCOMPARE(QGuiApplication::platformName(), "offscreen");
        auto *bad = new QMimeData;
        bad->setUrls({path, file("broken.png", "corrupt")});
        clipboard->setMimeData(bad);
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY(item("documentMessage"));
        QCOMPARE(tabs->current()->localImageCount(), 1);
        QVERIFY(tabs->current()->text().isEmpty());
        auto *files = new QMimeData;
        files->setUrls({path, path, path, path, path});
        clipboard->setMimeData(files);
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        clipboard->clear();
        QTRY_COMPARE(tabs->current()->localImageCount(), 6);
        QTRY_VERIFY(item("noteThumbnail5") && item("noteThumbnail5")->width() > 0);
        QTRY_VERIFY(item("localImageList")->property("contentX").toReal() > 0);
        QVERIFY(!item("documentMessage"));
        QVERIFY(tabs->current()->text().isEmpty());
    }

    void organizeLocalImages()
    {
        QCOMPARE(QGuiApplication::platformName(), "offscreen");
        window->resize(1080, 620);
        click("toggleNotes");
        click("newNote");
        submitNote("trail journal");
        const auto original = Accounts::FastmailNoteMime::preview(illustratedNote());
        QVERIFY(original && !original->images.isEmpty());
        const auto bytes = original->images.front().bytes;
        const auto photo = QImage::fromData(bytes);
        QBuffer detail, hills;
        QVERIFY(detail.open(QIODevice::WriteOnly) && hills.open(QIODevice::WriteOnly));
        QVERIFY(photo.copy(1230, 0, 530, 780).save(&detail, "JPEG"));
        QVERIFY(photo.copy(0, 0, 940, 780).save(&hills, "PNG"));
        const QString journal = "Cedar Ridge   ·   Saturday\n\n"
            "The lookout was still in shadow when we reached the bend.\n"
            "A few minutes later the sun cleared the ridge.\n\n"
            "Next time, follow the creek back to the north trail.";
        auto *doc = tabs->current();
        doc->setText(journal);
        auto *clipboard = QGuiApplication::clipboard();
        auto *mime = new QMimeData;
        mime->setUrls({file("ridge.png", bytes), file("detail.jpg", detail.data()), file("hills.png", hills.data())});
        clipboard->setMimeData(mime);
        click("pasteNoteImage");
        clipboard->clear();
        QTRY_VERIFY(item("localImage2"));
        item("localImage0")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_VERIFY_WITH_TIMEOUT(item("localImage1")->hasActiveFocus(), 1100);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(item("editImageCaption") && item("editImageCaption")->isEnabled());
        QCOMPARE(item("imagePosition")->property("text"), "2 of 3");
        click("editImageCaption");
        QTRY_VERIFY(item("captionInput") && item("captionInput")->hasActiveFocus());
        clipboard->setText("Sunrise");
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(item("viewCaption"));
        QCOMPARE(item("viewCaption")->property("text"), "Sunrise");
        QTest::keyClick(window, Qt::Key_Left);
        QTRY_VERIFY(item("imageActual")->isEnabled());
        QCOMPARE(item("imagePosition")->property("text"), "1 of 3");
        QVERIFY(!item("previousNoteImage")->isEnabled());
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(item("captionInput") && item("captionInput")->hasActiveFocus());
        item("captionInput")->setProperty("text", "Cedar Ridge");
        capture("edit-caption.png");
        click("saveCaption");
        QTRY_VERIFY(item("viewCaption"));
        QCOMPARE(item("viewCaption")->property("text"), "Cedar Ridge");
        capture("browse-images.png");
        click("imageActual");
        QTest::keyClick(window, Qt::Key_PageDown);
        QTRY_COMPARE_WITH_TIMEOUT(item("imagePosition")->property("text").toString(), "2 of 3", 1200);
        QCOMPARE(item("viewCaption")->property("text"), "Sunrise");
        click("nextNoteImage");
        QTRY_VERIFY(item("editImageCaption")->isEnabled());
        QCOMPARE(item("imagePosition")->property("text"), "3 of 3");
        click("editImageCaption");
        item("captionInput")->setProperty("text", "cancel this edit");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(item("viewCaption"));
        QCOMPARE(item("viewCaption")->property("text").toString(), QString{});
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(item("captionInput"));
        item("captionInput")->setProperty("text", "West trail");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(item("viewCaption"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(item("localImage2") && item("localImage2")->hasActiveFocus(), 1500);
        QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(item("localImage1") && item("localImage1")->hasActiveFocus(), 1200);
        QCOMPARE(item("imageCaption1")->property("text"), "West trail");
        const auto center = [this](const QString &name) {
            auto *tile = item(name);
            return tile->mapToScene(tile->boundingRect().center()).toPoint();
        };
        const auto start = center("localImage2");
        const auto end = center("localImage0");
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        for (int i = 1; i <= 12; ++i)
            QTest::mouseMove(window, start + (end - start) * i / 12, 12);
        QTRY_COMPARE_WITH_TIMEOUT(item("localImageList")->property("destination").toInt(), 0, 900);
        capture("reorder-images.png");
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
        QTRY_VERIFY_WITH_TIMEOUT(item("imageCaption0") && item("imageCaption0")->property("text") == "Sunrise", 1200);
        QCOMPARE(item("imageCaption1")->property("text"), "Cedar Ridge");
        QCOMPARE(item("imageCaption2")->property("text"), "West trail");
        QVERIFY(!item("fullNoteImage"));
        QCOMPARE(doc->text(), journal);
        capture("organized-images.png");
        QTemporaryDir output(folder.filePath("export-XXXXXX"));
        QVERIFY(output.isValid());
        const auto parent = QUrl::fromLocalFile(output.path());
        auto *picker = window->findChild<QObject *>("exportImagesDialog");
        QVERIFY(picker && picker->setProperty("currentFolder", parent));
        click("exportNoteImages");
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(QDir(output.path()).isEmpty());
        window->requestActivate();
        click("exportNoteImages");
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(picker->setProperty("selectedFolder", parent));
        QTRY_COMPARE(picker->property("selectedFolder").toUrl(), parent);
        QVERIFY(QMetaObject::invokeMethod(picker, "accept"));
        window->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(item("exportImagesNotice"), 2500);
        QCOMPARE(read(QUrl::fromLocalFile(output.filePath("Note Images/image-01.jpg"))), detail.data());
        QCOMPARE(read(QUrl::fromLocalFile(output.filePath("Note Images/image-02.png"))), bytes);
        QCOMPARE(read(QUrl::fromLocalFile(output.filePath("Note Images/image-03.png"))), hills.data());
        capture("export-images.png");
        restartEditor();
        click("toggleNotes");
        click("noteRow0");
        QTRY_VERIFY(item("imageCaption0"));
        QCOMPARE(item("imageCaption0")->property("text"), "Sunrise");
        QCOMPARE(tabs->current()->text(), journal);
        click("toggleNotes");
        window->resize(420, 340);
        click("localImage0");
        QTRY_VERIFY(item("editImageCaption")->isEnabled());
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            capture("captions-" + style + ".png");
            click("editImageCaption");
            QTRY_VERIFY(item("captionInput") && item("captionInput")->width() > 90);
            click("cancelCaption");
        }
        clipboard->clear();
    }

    void scrollAndCancelImageDrag()
    {
        QCOMPARE(QGuiApplication::platformName(), "offscreen");
        window->resize(420, 340);
        click("toggleNotes");
        click("newNote");
        submitNote("album");
        const auto original = Accounts::FastmailNoteMime::preview(illustratedNote());
        QVERIFY(original && !original->images.isEmpty());
        const auto path = file("valley.png", original->images.front().bytes);
        auto *mime = new QMimeData;
        mime->setUrls(QList<QUrl>(8, path));
        QGuiApplication::clipboard()->setMimeData(mime);
        click("pasteNoteImage");
        QGuiApplication::clipboard()->clear();
        // The delegate exists before asynchronous thumbnail decoding and
        // the compact layout have finished. Measure the rendered target.
        QTRY_VERIFY(item("localImage0") && item("localImage0")->isEnabled());
        QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
        window->requestUpdate();
        QTRY_VERIFY_WITH_TIMEOUT(!rendered.isEmpty(), 1500);
        auto *gallery = item("localImageList");
        QVERIFY(gallery && gallery->width() < gallery->property("contentWidth").toReal());
        auto *doc = tabs->current();
        const auto id = doc->noteId();
        const auto revision = doc->noteRevision();
        const auto stored = tabs->library()->localImages(id, revision);
        QVERIFY(stored && stored->size() == 8);
        const auto start = item("localImage0")->mapToScene(item("localImage0")->boundingRect().center()).toPoint();
        const auto edge = gallery->mapToScene({gallery->width() - 6, gallery->height() / 2}).toPoint();
        const auto drag = [&](QPoint destination) {
            QTest::mousePress(window, Qt::LeftButton, {}, start);
            for (int i = 1; i <= 8; ++i)
                QTest::mouseMove(window, start + (destination - start) * i / 8, 12);
        };
        const auto middle = (start + edge) / 2;
        drag(middle);
        QVERIFY(!gallery->property("draggedKey").toString().isEmpty());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(gallery->property("draggedKey").toString().isEmpty(), 750);
        QTest::mouseRelease(window, Qt::LeftButton, {}, middle);
        QCOMPARE(doc->noteRevision(), revision);
        drag(edge);
        QTRY_COMPARE_WITH_TIMEOUT(gallery->property("destination").toInt(), 7, 3000);
        QTest::mouseRelease(window, Qt::LeftButton, {}, edge);
        QTRY_VERIFY_WITH_TIMEOUT(doc->noteRevision() != revision, 1200);
        const auto moved = tabs->library()->localImages(id, doc->noteRevision());
        QVERIFY(moved && moved->size() == 8);
        QCOMPARE(moved->last().id, stored->first().id);
        QTRY_VERIFY_WITH_TIMEOUT(item("localImage7") && item("localImage7")->hasActiveFocus(), 1200);
        QTest::keyClick(window, Qt::Key_Home);
        QTRY_VERIFY_WITH_TIMEOUT(item("localImage0") && item("localImage0")->hasActiveFocus(), 1200);
        QTest::keyClick(window, Qt::Key_End);
        QTRY_VERIFY_WITH_TIMEOUT(item("localImage7") && item("localImage7")->hasActiveFocus(), 1200);
    }

    void browseOriginalImages()
    {
        auto raw = illustratedNote();
        const auto first = raw.indexOf("--note\r\nContent-Type: image/png");
        const auto end = raw.indexOf("--note--");
        QVERIFY(first > 0 && end > first);
        raw.insert(end, raw.mid(first, end - first).replace("<sunrise>", "<ridge>"));
        raw.replace("<div><b>Pack", "<img src='cid:sunrise'><img src='cid:ridge'><div><b>Pack");
        QSignalSpy calls(tabs->noteSync(), &NoteSync::requested);
        openIllustrated(raw, calls, 2);
        auto *doc = tabs->current();
        const auto revision = doc->noteRevision();
        click("viewOriginal");
        click("enlargeImage");
        QTRY_VERIFY(item("nextNoteImage") && item("nextNoteImage")->isEnabled());
        QCOMPARE(item("imagePosition")->property("text"), "1 of 2");
        QVERIFY(!item("editImageCaption"));
        QTest::keyClick(window, Qt::Key_PageDown);
        QTRY_COMPARE(item("imagePosition")->property("text").toString(), "2 of 2");
        QTRY_VERIFY(item("imageActual")->isEnabled());
        QTest::keyClick(window, Qt::Key_F2);
        QVERIFY(!item("captionInput"));
        QTest::keyClick(window, Qt::Key_PageUp);
        QTRY_COMPARE(item("imagePosition")->property("text").toString(), "1 of 2");
        click("closeNoteImage");
        QCOMPARE(doc->noteRevision(), revision);
        QCOMPARE(tabs->library()->originalMessage(doc->noteId(), revision), raw);
        QCOMPARE(calls.size(), 0);
    }

    void embeddedImageViewer()
    {
        QCOMPARE(QGuiApplication::platformName(), "offscreen");
        const auto raw = illustratedNote();
        const auto original = Accounts::FastmailNoteMime::preview(raw);
        QVERIFY(original && original->images.size() == 1);
        const auto bytes = original->images.front().bytes;
        const auto full = QImage::fromData(bytes);
        QCOMPARE(full.size(), QSize(2200, 780));
        QSignalSpy calls(tabs->noteSync(), &NoteSync::requested);
        openIllustrated(raw, calls);
        auto *doc = tabs->current();
        doc->setText("Separate draft");
        auto *clipboard = QGuiApplication::clipboard();
        clipboard->setText("unchanged");
        click("viewOriginal");
        QTRY_VERIFY(item("enlargeImage"));
        click("enlargeImage");
        QVERIFY(tabs->flushNotes());
        const auto revision = doc->noteRevision();
        QTRY_VERIFY(item("imageActual") && item("imageActual")->isEnabled());
        QCOMPARE(clipboard->text(), "unchanged");
        auto *pan = item("imagePan");
        auto *photo = item("fullNoteImage");
        QVERIFY(pan && photo);
        const auto fit = pan->property("factor").toReal();
        QVERIFY(fit > 0 && fit < 1);
        QCOMPARE(photo->property("picture").value<QImage>().size(), full.size());
        QCOMPARE(item("imageDimensions")->property("text").toString(), "PNG  ·  2200 × 780");
        capture("image-fit.png");
        click("imageActual");
        QTRY_COMPARE(pan->property("factor").toReal(), 1.);
        QVERIFY(pan->property("contentX").toReal() > 0);
        const auto center = pan->property("contentX").toReal();
        pan->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Right);
        QVERIFY(pan->property("contentX").toReal() > center);
        click("imageZoomIn");
        QTRY_COMPARE(pan->property("factor").toReal(), 1.25);
        QVERIFY(photo->width() <= window->width());
        capture("image-zoom.png");
        click("imageZoomOut");
        QCOMPARE(pan->property("factor").toReal(), 1.);
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QTRY_COMPARE(pan->property("factor").toReal(), fit);
        QTest::keyClick(window, Qt::Key_Equal, Qt::ControlModifier);
        QTRY_VERIFY(pan->property("factor").toReal() > fit);
        click("imageFit");
        QCOMPARE(pan->property("factor").toReal(), fit);
        const auto point = pan->mapToScene(QPointF(pan->width() * 0.65, pan->height() / 2));
        QWheelEvent wheel(point, window->mapToGlobal(point.toPoint()), {}, QPoint(0, 120), {}, {},
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTRY_VERIFY(pan->property("factor").toReal() > fit);
        QVERIFY(pan->property("contentX").toReal() > 0);
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTRY_COMPARE(pan->property("factor").toReal(), 1.);
        const auto startX = pan->property("contentX").toReal();
        const auto middle = pan->mapToScene(pan->boundingRect().center()).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, middle);
        for (int i = 1; i <= 8; ++i)
            QTest::mouseMove(window, middle - QPoint(i * 12, 0), 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, middle - QPoint(96, 0));
        QTRY_VERIFY(pan->property("contentX").toReal() > startX);
        QTRY_VERIFY(!pan->property("moving").toBool());
        QTest::mouseDClick(window, Qt::LeftButton, {}, middle, 30);
        QTRY_COMPARE_WITH_TIMEOUT(pan->property("factor").toReal(), fit, 1000);

        click("copyNoteImage");
        QCOMPARE(clipboard->mimeData()->data("image/png"), bytes);
        QCOMPARE(clipboard->image().size(), full.size());
        QCOMPARE(clipboard->image().pixelColor(500, 300), full.pixelColor(500, 300));
        QVERIFY(clipboard->image().textKeys().isEmpty());
        QVERIFY(!clipboard->mimeData()->hasUrls());
        clipboard->clear();
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(clipboard->mimeData()->data("image/png"), bytes);

        auto *save = window->findChild<QObject *>("saveNoteImageDialog");
        QVERIFY(save && save->setProperty("currentFolder", QUrl::fromLocalFile(folder.path())));
        const auto dest = file("existing.png", "unchanged");
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        submitSaveDialog(save, dest);
        QCOMPARE(read(dest), "unchanged");
        QTRY_VERIFY(item("imageStatus") && item("imageStatus")->property("text").toString().contains("new filename"));
        const auto path = QUrl::fromLocalFile(folder.filePath("sunrise.png"));
        click("saveNoteImage");
        submitSaveDialog(save, path);
        QCOMPARE(read(path), bytes);
        QCOMPARE(QImage(path.toLocalFile()).text("Description"), "Original illustration");
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            window->resize(420, 340);
            QTest::qWait(40);
            QVERIFY(!item("imageDimensions")->property("truncated").toBool());
            for (const auto *name : {"copyNoteImage", "saveNoteImage", "closeNoteImage", "imageZoomOut",
                                     "imageZoomIn", "imageFit", "imageActual"}) {
                auto *button = item(name);
                QVERIFY2(button && QRectF({}, window->size()).contains(button->mapRectToScene(button->boundingRect())), name);
            }
        }
        click("imageFit");
        capture("image-compact.png");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("imagePan") && item("previewPicture"));
        QCOMPARE(clipboard->mimeData()->data("image/png"), bytes);
        item("enlargeImage")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(item("imageActual") && item("imageActual")->isEnabled());
        QCOMPARE(pan->property("manual").toReal(), 0.);
        click("saveNoteImage");
        QTRY_VERIFY(save->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(save, "reject"));
        QTRY_VERIFY(!save->property("visible").toBool());
        window->requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), window);
        QCOMPARE(read(path), bytes);
        click("closeNoteImage");
        click("backToText");
        QCOMPARE(doc->text(), "Separate draft");
        QCOMPARE(doc->noteRevision(), revision);
        QCOMPARE(tabs->library()->originalMessage(doc->noteId(), revision), raw);
        QVERIFY(calls.isEmpty());
        clipboard->clear();
    }

    void fastmailTextCopy()
    {
        const auto accounts = R"([{"id":"d5c00d45-c181-40e0-aa6f-4bb06cf4a885","generation":"29252794-245c-402f-ae43-c1fb5308ec5a","label":"Fastmail · Studio","provider":"fastmail"}])";
        const auto list = R"({"notes":[{"id":"935b693b-14ff-4c65-90dc-e9e2aa98a8eb","etag":"21:54"}]})";
        auto *sync = tabs->noteSync();
        QSignalSpy calls(sync, &NoteSync::requested);
        auto reply = [&](const QByteArray &json) {
            QCOMPARE(calls.size(), 1);
            sync->complete(calls.takeFirst().at(0).toULongLong(), json);
        };
        sync->start();
        reply(accounts);
        reply(list);
        reply(R"({"note":{"id":"935b693b-14ff-4c65-90dc-e9e2aa98a8eb","etag":"21:54","title":"Weekend walks","content":"Cedar Ridge","favorite":false,"readonly":false,"original":"TUlNRQ==","images":1,"html":true}})");
        QVERIFY(sync->select("29252794-245c-402f-ae43-c1fb5308ec5a"));
        click("toggleNotes");
        click("noteRow0");
        QTRY_VERIFY(item("saveOriginal"));
        click("viewOriginal");
        QTRY_VERIFY(item("previewNotice") && item("previewNotice")->property("text").toString().contains("Save Original"));
        click("backToText");
        QCOMPARE(tabs->current()->text(), "Cedar Ridge");
        QVERIFY(!item("deleteNote0"));
        QVERIFY(!item("pinNote0"));
        QVERIFY(!item("publishFastmail"));
        tabs->current()->setText("Cedar Ridge\nMeet at the trailhead at 9.");
        QVERIFY(tabs->flushNotes());
        QTRY_VERIFY(item("publishFastmail"));
        capture("fastmail.png");
        click("publishFastmail");
        reply(accounts);
        reply(list);
        QCOMPARE(calls.size(),1);
        const auto request = QJsonDocument::fromJson(calls.first().at(3).toByteArray()).object();
        QCOMPARE(request["op"].toString(),"create");
        QCOMPARE(request["content"].toString(),tabs->current()->text());
        reply(R"({"error":"uncertain"})");
        QTRY_VERIFY(!item("publishFastmail"));
        QTRY_VERIFY(item("keepUnconfirmed1"));
        click("keepUnconfirmed1");
        QCOMPARE(tabs->current()->collection(),QString{});
        QVERIFY(!item("saveOriginal"));
        QVERIFY(sync->select("29252794-245c-402f-ae43-c1fb5308ec5a"));
        click("noteRow0");
        QCOMPARE(tabs->current()->text(),"Cedar Ridge");
        QVERIFY(item("saveOriginal"));
    }

    void remoteDeletionWhileCopying()
    {
        open(file("neighbor.txt", "private"));
        auto *sync = tabs->noteSync();
        QSignalSpy calls(sync, &NoteSync::requested);
        auto reply = [&](const QByteArray &json) {
            QCOMPARE(calls.size(), 1);
            sync->complete(calls.takeFirst().at(0).toULongLong(), json);
        };
        const auto accounts = R"([{"id":"d5c00d45-c181-40e0-aa6f-4bb06cf4a885","generation":"29252794-245c-402f-ae43-c1fb5308ec5a","label":"Nextcloud"}])";
        sync->start();
        reply(accounts);
        reply(R"({"notes":[{"id":"41","etag":"a"}]})");
        reply(R"({"note":{"id":"41","etag":"a","content":"Trail","title":"Walks","favorite":false,"readonly":false}})");
        click("toggleNotes");
        QVERIFY(sync->select("29252794-245c-402f-ae43-c1fb5308ec5a"));
        click("noteRow0");
        click("saveToNotes");
        QTRY_VERIFY(item("noteDestination"));
        item("noteDestination")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(item("noteDestination")->property("currentIndex").toInt(), 1);
        sync->sync();
        reply(accounts);
        reply(R"({"notes":[]})");
        reply(R"({"error":"missing"})");
        QCOMPARE(tabs->current()->text(), "private");
        click("confirmNote");
        QTRY_VERIFY(item("noteDialogError"));
        QCOMPARE(tabs->library()->count(), 0);
        click("cancelNote");
    }

    void switchedTabWhileReplacing()
    {
        const auto path = file("replace.txt", "old");
        open(file("neighbor.txt", "private"));
        tabs->newTab();
        type("new");
        QVERIFY(QMetaObject::invokeMethod(view, "captureFileSource"));
        QVERIFY(QMetaObject::invokeMethod(view, "chooseDestination", Q_ARG(QUrl, path)));
        QTRY_VERIFY(item("confirmReplace"));
        tabs->setCurrentIndex(0);
        click("confirmReplace");
        QCOMPARE(read(path), "old");
        QVERIFY(!view->property("saveWarning").toString().isEmpty());
    }

    void compactNotesAndScratchPad()
    {
        window->resize(420, 340);
        click("openScratchPad");
        type("book train");
        QVERIFY(tabs->flushScratchPad());
        ScratchPad widget;
        QCOMPARE(widget.text(), "book train");
        click("toggleNotes");
        QVERIFY(!item("editor0"));
        click("saveToNotes");
        QTRY_VERIFY(item("noteTitle") && item("noteTitle")->hasActiveFocus());
        QCOMPARE(item("noteTitle")->property("text").toString(), "book train");
        widget.edit("train at noon");
        QVERIFY(widget.flush());
        click("confirmNote");
        QTRY_VERIFY(item("noteDialogError"));
        QCOMPARE(tabs->library()->count(), 0);
        click("cancelNote");
        QTRY_VERIFY(item("notesSearch") && item("notesSearch")->hasActiveFocus());
        click("saveToNotes");
        submitNote("tickets");
        QTRY_VERIFY(!item("notesSidebar"));
        widget.refresh();
        QVERIFY(!widget.hasText());
        QCOMPARE(tabs->current()->text(), "train at noon");
        QCOMPARE(tabs->current()->title(), "tickets");
        click("toggleNotes");
        capture("notes-compact.png");
        click("noteRow0");
        QTRY_VERIFY(item("editor0") && item("editor0")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
        type("new ");
        QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
        QTRY_VERIFY(window->property("finished").toBool());
        QCOMPARE(tabs->library()->read(tabs->current()->noteId())->text, "new train at noon");
    }

    void noteCopyAndRecovery()
    {
        const auto path = file("Recipes.txt", "Soup\r\n");
        open(path);
        type("onion ");
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier | Qt::AltModifier);
        submitNote("recipes");
        QCOMPARE(tabs->rowCount(), 2);
        const auto id = tabs->current()->noteId();
        type("red ");
        QVERIFY(tabs->flushRecovery());
        QCOMPARE(read(path), "Soup\r\n");
        restartEditor();
        QCOMPARE(tabs->rowCount(), 1);
        QVERIFY(tabs->current()->recovered());
        QCOMPARE(tabs->current()->text(), "onion Soup\n");
        QVERIFY(tabs->openNote(id));
        QCOMPARE(tabs->current()->text(), "red onion Soup\n");
        type("a ");
        const auto copy = QUrl::fromLocalFile(folder.filePath("export.txt"));
        QVERIFY(tabs->saveAs(copy, false));
        QVERIFY(tabs->current()->noteId().isEmpty());
        QCOMPARE(read(copy), "a red onion Soup\n");
        QCOMPARE(tabs->library()->read(id)->text, "a red onion Soup\n");
        QCOMPARE(read(path), "Soup\r\n");
    }

    void editSaveUndoAndReopen()
    {
        const QByteArray original = QByteArray::fromHex("efbbbf") + "<b>literal</b>\xc2\xa0title\r\nsecond\r\n\r\n";
        const auto path = file("space #100%.txt", original);
        open(path);
        QCOMPARE(tabs->rowCount(), 1);
        QVERIFY(!tabs->modified());
        type("x");
        QVERIFY(tabs->modified());
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!tabs->modified());
        type("y");
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(!tabs->modified());
        QCOMPARE(read(path), original.left(3) + "y" + original.mid(3));
        click("newTab");
        QCOMPARE(tabs->rowCount(), 2);
        tabs->closeTab(0);
        open(path);
        QCOMPARE(tabs->current()->text(), QString::fromUtf8("y<b>literal</b>\xc2\xa0title\nsecond\n\n"));
        QCOMPARE(tabs->current()->lineEnding(), "CRLF");
    }

    void handlesTabsAndFailedOpen()
    {
        const auto a = file("a.txt", "document");
        const auto b = file("b.txt", "second");
        open(a);
        type("x");
        open(b);
        open(a);
        QCOMPARE(tabs->rowCount(), 2);
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(tabs->current()->text(), "xdocument");
        open(file("binary.txt", QByteArray("abc\0d", 5)), false);
        QCOMPARE(tabs->rowCount(), 2);
        QCOMPARE(tabs->current()->text(), "xdocument");
        QVERIFY(!tabs->error().isEmpty());
        QVERIFY(!tabs->saveAs(b, true));
        QCOMPARE(read(b), "second");
        click("closeTab0");
        click("cancelClose");
        QCOMPARE(tabs->current()->text(), "xdocument");
        click("closeTab0");
        click("discardChanges");
        QTRY_COMPARE(tabs->rowCount(), 1);
        QCOMPARE(tabs->current()->text(), "second");
        QVERIFY(!tabs->modified());
        type("z");
        QCOMPARE(tabs->current()->text(), "zsecond");
    }

    void windowCloseReviewCanBeCancelled()
    {
        type("alpha");
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        QTRY_COMPARE(tabs->rowCount(), 2);
        type("beta");
        QVERIFY(tabs->flushRecovery());
        QVERIFY(!window->close());
        click("discardChanges");
        click("cancelClose");
        QCOMPARE(tabs->rowCount(), 2);
        QCOMPARE(tabs->nextModified(0), 0);
        QCOMPARE(tabs->nextModified(1), 1);
        restartEditor();
        QCOMPARE(tabs->rowCount(), 2);
        tabs->setCurrentIndex(0);
        QCOMPARE(tabs->current()->text(), "alpha");
        tabs->setCurrentIndex(1);
        QCOMPARE(tabs->current()->text(), "beta");
        QVERIFY(!window->close());
        click("discardChanges");
        click("discardChanges");
        QTRY_VERIFY(window->property("finished").toBool());
        restartEditor();
        QCOMPARE(tabs->rowCount(), 1);
        QVERIFY(!tabs->modified());
        QVERIFY(tabs->current()->text().isEmpty());
    }

    void recoveryPreferenceRequiresConfirmation()
    {
        type("draft");
        QVERIFY(tabs->recoveryEnabled());
        QTRY_VERIFY(item("draftStatus"));
        QTRY_COMPARE(item("draftStatus")->property("text").toString(), "Draft saved locally");
        window->resize(420, 340);
        click("preferences");
        click("recoverDrafts");
        QVERIFY(tabs->recoveryEnabled());
        QVERIFY(!window->close());
        click("cancelPreferences");
        QVERIFY(tabs->recoveryEnabled());
        restartEditor();
        QCOMPARE(tabs->current()->text(), "draft");
        QTest::keyClick(window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_VERIFY(item("recoverDrafts"));
        capture("preferences.png");
        click("recoverDrafts");
        click("applyPreferences");
        QVERIFY(!tabs->recoveryEnabled());
        QCOMPARE(tabs->current()->text(), "draft");
        QVERIFY(tabs->modified());
        QTRY_VERIFY(item("draftStatus"));
        QCOMPARE(item("draftStatus")->property("text").toString(), "Unsaved");
        restartEditor();
        QVERIFY(!tabs->recoveryEnabled());
        QVERIFY(tabs->current()->text().isEmpty());
        type("new");
        click("preferences");
        click("recoverDrafts");
        click("applyPreferences");
        QVERIFY(tabs->recoveryEnabled());
        QTRY_COMPARE(item("draftStatus")->property("text").toString(), "Draft saved locally");
        restartEditor();
        QVERIFY(tabs->recoveryEnabled());
        QCOMPARE(tabs->current()->text(), "new");
    }

    void retryAfterStorageBecomesAvailable()
    {
        const auto blocked = file("blocked", "placeholder").toLocalFile();
        QVERIFY(!blocked.isEmpty());
        QVERIFY(qputenv("XDG_STATE_HOME", blocked.toUtf8()));
        restartEditor();
        window->resize(420, 340);
        type("temporary");
        QTRY_VERIFY(item("retryRecovery") && item("documentMessage") && item("draftStatus"));
        QCOMPARE(item("draftStatus")->property("text").toString(), "Unsaved");
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier | Qt::ShiftModifier);
        click("showWords");
        click("applyStatistics");
        QTRY_VERIFY(item("statisticsError"));
        QVERIFY(tabs->statisticsPreferences()["words"].toBool());
        click("cancelStatistics");
        QTRY_VERIFY(tabs->spelling()->ready());
        QTest::keyClick(window, Qt::Key_F7);
        click("checkSpelling");
        click("applySpelling");
        QTRY_VERIFY(item("spellingFailure"));
        QVERIFY(tabs->spelling()->enabled());
        click("cancelSpelling");
        QVERIFY(QFile::rename(blocked, blocked + ".old"));
        click("retryRecovery");
        QTRY_VERIFY(!item("retryRecovery"));
        QTRY_COMPARE(item("draftStatus")->property("text").toString(), "Draft saved locally");
        restartEditor();
        QCOMPARE(tabs->current()->text(), "temporary");
        QVERIFY(tabs->current()->recovered());
    }

    void recoveredDraftWithChangedOriginalUsesSaveAs()
    {
        const auto path = file("Trail notes.txt", "Field notes\n");
        open(path);
        const QString draft = "Saturday, 20 December\n\nThe first snow settled on the ridge overnight.\n"
                              "Take the north trail past the lookout and follow the creek.\n\n"
                              "Before leaving\n\n  Pack the field recorder\n  Bring the spare batteries\n";
        QTRY_VERIFY(item("editor0"));
        QVERIFY(item("editor0")->setProperty("text", draft));
        QCOMPARE(tabs->current()->text(), draft);
        QTRY_VERIFY(!tabs->recoveryPending());
        QCOMPARE(read(path), "Field notes\n");
        file("Trail notes.txt", "Other edits\n");
        restartEditor();
        QVERIFY(tabs->current()->originalChanged());
        QTRY_VERIFY(item("editor0") && item("documentMessage") && item("draftStatus"));
        QCOMPARE(item("editor0")->property("text").toString(), draft);
        QCOMPARE(item("draftStatus")->property("text").toString(), "Recovered draft");
        QVERIFY(item("documentMessage")->property("text").toString().contains("Save As"));
        capture("recovered.png");
        click("save");
        auto *dialog = window->findChild<QObject *>("saveDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!view->property("dialogOpen").toBool());
        restartEditor();
        QCOMPARE(tabs->current()->text(), draft);
        const auto copy = QUrl::fromLocalFile(folder.filePath("recovered.txt"));
        QVERIFY(QMetaObject::invokeMethod(view, "captureFileSource"));
        QVERIFY(QMetaObject::invokeMethod(view, "chooseDestination", Q_ARG(QUrl, copy)));
        QCOMPARE(read(copy), draft.toUtf8());
        QCOMPARE(read(path), "Other edits\n");
        QVERIFY(!item("documentMessage"));
        restartEditor();
        QVERIFY(!tabs->modified());
    }

    void cancelledSaveAsKeepsChanges()
    {
        type("draft");
        QVERIFY(!window->close());
        click("saveChanges");
        auto *dialog = window->findChild<QObject *>("saveDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!view->property("dialogOpen").toBool());
        QVERIFY(!window->property("finished").toBool());
        QVERIFY(tabs->modified());
        QCOMPARE(tabs->current()->text(), "draft");
    }

    void saveOnCloseKeepsConflict()
    {
        const auto path = file("new.txt", "original");
        open(path);
        type("my");
        file("new.txt", "external");
        QVERIFY(!window->close());
        click("saveChanges");
        QVERIFY(!tabs->current()->error().isEmpty());
        QVERIFY(!window->property("finished").toBool());
        QCOMPARE(read(path), "external");
        QCOMPARE(tabs->current()->text(), "myoriginal");
        const auto copy = QUrl::fromLocalFile(folder.filePath("copy.txt"));
        QVERIFY(QMetaObject::invokeMethod(view, "captureFileSource"));
        QVERIFY(QMetaObject::invokeMethod(view, "chooseDestination", Q_ARG(QUrl, copy)));
        QCOMPARE(read(copy), "myoriginal");
        type("a");
        QVERIFY(!window->close());
        click("saveChanges");
        QTRY_VERIFY(window->property("finished").toBool());
        QCOMPARE(read(copy), "myaoriginal");
    }

    void saveNewDocumentAndReopenThroughDialogs()
    {
        const auto path = QUrl::fromLocalFile(folder.filePath("first save.txt"));
        type("notepadd");
        const auto dir = QUrl::fromLocalFile(folder.path());
        auto *save = window->findChild<QObject *>("saveDialog");
        QVERIFY(save);
        QVERIFY(save->setProperty("currentFolder", dir));
        click("save");
        submitSaveDialog(save, path);
        QCOMPARE(read(path), QByteArray("notepadd"));
        QVERIFY(!tabs->modified());
        click("newTab");
        tabs->closeTab(0);
        auto *choose = window->findChild<QObject *>("openDialog");
        QVERIFY(choose);
        QVERIFY(choose->setProperty("currentFolder", dir));
        QVERIFY(choose->setProperty("selectedFile", path));
        click("open");
        QTRY_VERIFY(choose->property("visible").toBool());
        QTRY_COMPARE(choose->property("selectedFile").toUrl(), path);
        QVERIFY(QMetaObject::invokeMethod(choose, "accept"));
        QTRY_COMPARE(tabs->current()->fileUrl(), path);
        QCOMPARE(tabs->current()->text(), "notepadd");
        QCOMPARE(tabs->rowCount(), 1);
    }

    void tabLimitKeepsDraftsAndAllowsReselection()
    {
        const auto path = file("kept.txt", " text");
        open(path);
        type("new");
        for (int i = 1; i < 24; ++i)
            tabs->newTab();
        QCOMPARE(tabs->rowCount(), 24);
        tabs->newTab();
        QCOMPARE(tabs->rowCount(), 24);
        QVERIFY(!tabs->error().isEmpty());
        open(path);
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(tabs->current()->text(), "new text");
        QVERIFY(tabs->modified());
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(tabs->rowCount(), 25);
        QVERIFY(tabs->current()->pad());
        tabs->newTab();
        QCOMPARE(tabs->rowCount(), 25);
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(tabs->rowCount(), 24);
        open(path);
        QCOMPARE(tabs->current()->text(), "new text");
    }

    void sharedPadLivesOutsideDraftRecovery()
    {
        ScratchPad widget;
        const QString sample = QStringLiteral("Field notes\n\nCheck trail markers near the bridge.\nPack extra batteries.");
        widget.edit(sample);
        QVERIFY(widget.flush());
        click("openScratchPad");
        QCOMPARE(tabs->rowCount(), 1);
        QCOMPARE(tabs->current()->title(), "Scratch Pad");
        QCOMPARE(tabs->current()->text(), sample);
        QTRY_VERIFY(item("padStatus") && item("editor0"));
        capture("scratch-pad.png");
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(tabs->rowCount(), 1);
        type("m");
        QVERIFY(!tabs->recoveryPending());
        QVERIFY(!tabs->current()->modified());
        QTRY_COMPARE(widget.text(), "m" + sample);
        QVERIFY(tabs->setRecoveryEnabled(false));
        QTRY_COMPARE(item("padStatus")->property("text").toString(), "Saved locally");
        widget.edit("new note");
        QVERIFY(widget.flush());
        QTRY_COMPARE(item("editor0")->property("text").toString(), "new note");
        QVERIFY(!item("editor0")->property("canUndo").toBool());
        open(file("alongside.txt", "file"));
        QCOMPARE(tabs->rowCount(), 2);
        click("openScratchPad");
        QCOMPARE(tabs->currentIndex(), 0);
        tabs->current()->setText("keep me");
        click("closeTab0");
        QTRY_COMPARE(tabs->rowCount(), 1);
        QCOMPARE(tabs->current()->text(), "file");
        QTRY_COMPARE(widget.text(), "keep me");
        restartEditor();
        QVERIFY(!tabs->recoveryEnabled());
        QVERIFY(tabs->current()->text().isEmpty());
        click("openScratchPad");
        QCOMPARE(tabs->current()->text(), "keep me");
        tabs->current()->setText("closing");
        QVERIFY(window->close());
        QTRY_COMPARE(widget.text(), "closing");
    }

    void clearRequiresSameRevision()
    {
        ScratchPad widget;
        click("openScratchPad");
        type("first");
        QTRY_COMPARE(widget.text(), "first");
        click("clearPad");
        click("cancelPadAction");
        QCOMPARE(tabs->current()->text(), "first");
        click("clearPad");
        widget.edit("newer");
        QVERIFY(widget.flush());
        QTRY_COMPARE(tabs->current()->text(), "newer");
        click("confirmPadAction");
        QCOMPARE(tabs->current()->text(), "newer");
        QCOMPARE(widget.text(), "newer");
        QTRY_VERIFY(!view->property("dialogOpen").toBool());
        click("clearPad");
        click("confirmPadAction");
        QTRY_VERIFY(widget.text().isEmpty());
        QVERIFY(tabs->current()->text().isEmpty());
        QVERIFY(!item("editor0")->property("canUndo").toBool());
        restartEditor();
        click("openScratchPad");
        QVERIFY(tabs->current()->text().isEmpty());
    }

    void saveSharedPadThroughDialogs()
    {
        ScratchPad widget;
        widget.edit("sample");
        QVERIFY(widget.flush());
        auto *dialog = window->findChild<QObject *>("saveDialog");
        QVERIFY(dialog);
        const auto dir = QUrl::fromLocalFile(folder.path());
        QVERIFY(dialog->setProperty("currentFolder", dir));
        // During a cold launch the bar still has keyboard focus until the
        // editor acknowledges the request and the panel retracts.
        QQuickWindow bar;
        bar.show();
        bar.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&bar));
        bool opened = false;
        QVERIFY(QMetaObject::invokeMethod(view, "openScratchPad", Q_RETURN_ARG(bool, opened), Q_ARG(bool, true)));
        QVERIFY(opened);
        QCoreApplication::processEvents();
        QVERIFY(!dialog->property("visible").toBool());
        bar.hide();
        window->requestActivate();
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!view->property("dialogOpen").toBool());
        QCOMPARE(widget.text(), "sample");
        const auto dest = file("scratch.txt", "original");
        click("save");
        submitSaveDialog(dialog, dest);
        click("cancelReplace");
        QCOMPARE(read(dest), "original");
        QCOMPARE(widget.text(), "sample");
        click("save");
        submitSaveDialog(dialog, dest);
        widget.edit("newer");
        QVERIFY(widget.flush());
        click("confirmReplace");
        QVERIFY(!tabs->error().isEmpty());
        QCOMPARE(read(dest), "original");
        QCOMPARE(widget.text(), "newer");
        click("save");
        submitSaveDialog(dialog, dest);
        click("confirmReplace");
        QCOMPARE(read(dest), "newer");
        QTRY_VERIFY(widget.text().isEmpty());
        QCOMPARE(tabs->current()->fileUrl(), dest);
        QVERIFY(!tabs->current()->pad());
        QVERIFY(!tabs->current()->modified());
        type("x");
        QVERIFY(tabs->recoveryPending());
        click("openScratchPad");
        QCOMPARE(tabs->rowCount(), 2);
        QVERIFY(tabs->current()->text().isEmpty());
    }

    void failedPadFlushKeepsLocalEdits()
    {
        ScratchPad widget;
        click("openScratchPad");
        widget.edit("from bar");
        QVERIFY(widget.flush());
        // Both edits start before a directory change can be delivered.
        tabs->current()->setText("from editor");
        QVERIFY(!window->close());
        click("keepPad");
        QCOMPARE(tabs->current()->text(), "from editor");
        QVERIFY(tabs->modified());
        click("retryRecovery");
        click("cancelPadAction");
        QCOMPARE(tabs->current()->text(), "from editor");
        auto *dialog = window->findChild<QObject *>("saveDialog");
        QVERIFY(dialog);
        QVERIFY(dialog->setProperty("currentFolder", QUrl::fromLocalFile(folder.path())));
        QVERIFY(!window->close());
        click("rescuePad");
        const auto dest = QUrl::fromLocalFile(folder.filePath("local.txt"));
        submitSaveDialog(dialog, dest);
        QCOMPARE(read(dest), "from editor");
        QCOMPARE(widget.text(), "from bar");
        click("openScratchPad");
        QCOMPARE(tabs->current()->text(), "from bar");
    }

    void changedDestination_data()
    {
        QTest::addColumn<bool>("pad");
        QTest::newRow("file") << false;
        QTest::newRow("Scratch Pad") << true;
    }

    void changedDestination()
    {
        QFETCH(bool, pad);
        const auto path = file("replace.txt", "old");
        if (pad)
            click("openScratchPad");
        type("keep me");
        QVERIFY(QMetaObject::invokeMethod(view, "captureFileSource"));
        QVERIFY(QMetaObject::invokeMethod(view, "chooseDestination", Q_ARG(QUrl, path)));
        QTRY_VERIFY(item("confirmReplace"));
        QCOMPARE(file("replace.txt", "edited elsewhere"), path);
        click("confirmReplace");
        QCOMPARE(read(path), "edited elsewhere");
        QCOMPARE(tabs->current()->text(), "keep me");
        QVERIFY(!tabs->current()->error().isEmpty());
        if (pad) {
            ScratchPad widget;
            QCOMPARE(widget.text(), "keep me");
        } else {
            QVERIFY(tabs->modified());
            QVERIFY(tabs->flushRecovery());
            restartEditor();
            QCOMPARE(tabs->current()->text(), "keep me");
        }
    }

    void overwriteNeedsConfirmation()
    {
        const auto path = file("replace.txt", "old");
        type("new");
        QVERIFY(QMetaObject::invokeMethod(view, "captureFileSource"));
        QVERIFY(QMetaObject::invokeMethod(view, "chooseDestination", Q_ARG(QUrl, path)));
        click("cancelReplace");
        QCOMPARE(read(path), "old");
        QVERIFY(tabs->modified());
        QVERIFY(QMetaObject::invokeMethod(view, "captureFileSource"));
        QVERIFY(QMetaObject::invokeMethod(view, "chooseDestination", Q_ARG(QUrl, path)));
        click("confirmReplace");
        QCOMPARE(read(path), "new");
        QVERIFY(!tabs->modified());
    }

    void toggleCodePreservesDocument()
    {
        const QByteArray bytes = QByteArray::fromHex("efbbbf") + "def hello(name):\r\n    return 'hi ' + name\r\n";
        const auto path = file("hello.py", bytes);
        open(path);
        type("x");
        auto *field = item("editor0");
        QVERIFY(field);
        const auto before = tabs->current()->text();
        field->setProperty("cursorPosition", 10);
        for (int n = 0; n < 5; ++n)
            QTest::keyClick(window, Qt::Key_Left, Qt::ShiftModifier);
        const auto selected = field->property("selectedText").toString();
        QCOMPARE(selected, "hello");
        for (int i = 0; i < 6; ++i) {
            QTest::keyClick(window, Qt::Key_F9);
            QCOMPARE(view->property("coding").toBool(), i % 2 == 0);
            QCOMPARE(field, item("editor0"));
            QCOMPARE(field->property("selectedText").toString(), selected);
            QCOMPARE(field->property("cursorPosition").toInt(), 5);
            QVERIFY(field->property("canUndo").toBool());
            QCOMPARE(tabs->current()->text(), before);
            QCOMPARE(read(path), bytes);
        }
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!tabs->modified());
        click("toggleCode");
        QVERIFY(item("codeSettings")->property("text").toString().contains("Python"));
        QVERIFY(field->property("canRedo").toBool());
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(tabs->current()->text(), before);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!tabs->modified());
        click("openScratchPad");
        QVERIFY(!view->property("coding").toBool());
        QTest::keyClick(window, Qt::Key_F9);
        QVERIFY(item("codeSettings")->property("text").toString().contains("Plain Text"));
        type("a");
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_COMPARE(tabs->current()->text(), "a   ");
        QTest::keyClick(window, Qt::Key_F9);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(tabs->current()->text(), "a");
        QTest::keyClick(window, Qt::Key_Tab, Qt::ControlModifier);
        QVERIFY(view->property("coding").toBool());
        QVERIFY(!tabs->current()->modified());
        QCOMPARE(read(path), bytes);
    }

    void codeNavigationAndEditing()
    {
        const auto path = file("routes.py", "def plan():\n    return [1, 2]\n\n# notes\n");
        open(path);
        click("toggleCode");
        auto *field = item("editor0");
        QVERIFY(field);
        QTRY_VERIFY(item("lineNumber5"));
        QVERIFY(item("currentLine"));
        QTest::keyClick(window, Qt::Key_End);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(tabs->current()->text().startsWith("def plan():\n    \n"));
        QCOMPARE(field->property("cursorPosition").toInt(), 16);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!tabs->current()->modified());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_COMPARE(tabs->current()->text(), "    def plan():\n        return [1, 2]\n    \n    # notes\n");
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
        QTRY_VERIFY(!tabs->current()->modified());
        QTest::keyClick(window, Qt::Key_G, Qt::ControlModifier);
        QTRY_VERIFY(item("lineInput") && item("lineInput")->hasActiveFocus());
        item("lineInput")->setProperty("text", "6");
        QVERIFY(!item("jumpToLine")->isEnabled());
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(view->property("dialogOpen").toBool());
        item("lineInput")->setProperty("text", "5");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(field->property("cursorPosition").toInt(), tabs->current()->text().size());
        QVERIFY(!tabs->modified());
        click("linePosition");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!view->property("dialogOpen").toBool());
    }

    void codeScrollAndWrap_data()
    {
        QTest::addColumn<int>("spacing");
        QTest::newRow("normal") << 100;
        QTest::newRow("expanded") << 150;
    }

    void codeScrollAndWrap()
    {
        QFETCH(int, spacing);
        auto code = tabs->codeAppearance();
        code["spacing"] = spacing;
        QVERIFY(tabs->setAppearancePreferences(tabs->regularAppearance(), code));
        const auto data = QByteArray("item = 123\n").repeated(4000)
            + QByteArray(180, 'a') + "\nlast = True\n";
        open(file("repeated.py", data));
        click("toggleCode");
        auto *field = item("editor0");
        QVERIFY(field);
        QTest::keyClick(window, Qt::Key_G, Qt::ControlModifier);
        QTRY_VERIFY(item("lineInput") && item("lineInput")->hasActiveFocus());
        for (char key : QByteArray("4002"))
            QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(field->property("cursorPosition").toInt(), data.indexOf("last"));
        QTRY_VERIFY(item("lineNumber4002"));
        QVERIFY(!item("lineNumber1"));
        const auto aligned = [&] {
            auto *number = item("lineNumber4002");
            auto *current = item("currentLine");
            if (!current || !number)
                return false;
            const auto y = number->mapToScene(QPointF()).y();
            return y > 0 && y < window->height() - 30 && qAbs(y - current->mapToScene(QPointF()).y()) < 2;
        };
        QTRY_VERIFY(aligned());
        QTRY_VERIFY(item("lineNumber4001"));
        const auto rowHeight = item("lineNumber4002")->y() - item("lineNumber4001")->y();
        QVERIFY(rowHeight > 8);
        QTest::keyClick(window, Qt::Key_Plus, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(aligned() && item("lineNumber4001")
            && item("lineNumber4002")->y() - item("lineNumber4001")->y() > rowHeight, 1500);
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(aligned(), 1500);
        click("wrap");
        QTRY_VERIFY(aligned());
        QTRY_VERIFY(item("lineNumber4001"));
        QTRY_VERIFY_WITH_TIMEOUT(item("lineNumber4002") && item("lineNumber4001")
            && item("lineNumber4002")->y() - item("lineNumber4001")->y() > rowHeight * 1.8, 1500);
        capture(spacing == 100 ? "wrapped.png" : "appearance-wrapped.png");
        click("wrap");
        QTRY_VERIFY_WITH_TIMEOUT(item("lineNumber4002") && item("lineNumber4001")
            && qAbs(item("lineNumber4002")->y() - item("lineNumber4001")->y() - rowHeight) < 1, 1500);
        QTest::keyClick(window, Qt::Key_End, Qt::ControlModifier);
        QTRY_VERIFY(item("lineNumber4003"));
        QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
        QTRY_VERIFY(item("lineNumber1"));
        QVERIFY(!tabs->modified());
        QCOMPARE(tabs->current()->text().toUtf8(), data);
    }

    void codePadFollowsExternalEditsAndNewFilename()
    {
        ScratchPad widget;
        widget.edit("first");
        QVERIFY(widget.flush());
        click("openScratchPad");
        click("toggleCode");
        const auto revision = widget.revision();
        auto code = tabs->codeAppearance();
        code["spacing"] = 150;
        code["size"] = 19;
        QVERIFY(tabs->setAppearancePreferences(tabs->regularAppearance(), code));
        QVERIFY(tabs->flushScratchPad());
        QCOMPARE(widget.revision(), revision);
        widget.edit("def test():\n    return 'hello'\n");
        QVERIFY(widget.flush());
        QTRY_VERIFY(item("lineNumber3"));
        QVERIFY(!item("editor0")->property("canUndo").toBool());
        QCOMPARE(tabs->current()->text(), widget.text());
        const auto path = QUrl::fromLocalFile(folder.filePath("from-pad.py"));
        QVERIFY(tabs->saveAs(path, false, widget.revision()));
        QTRY_VERIFY(item("codeSettings")->property("text").toString().contains("Python"));
        QTRY_VERIFY(widget.text().isEmpty());
        QCOMPARE(read(path), QByteArray("def test():\n    return 'hello'\n"));
        QVERIFY(!tabs->modified());
    }

    void codeOptionsAndStyles()
    {
        open(file("weekend.py", "# A walk through the hills\nfrom math import ceil\n\n"
                  "def hiking_time(miles, pace=2.5):\n    minutes = ceil(miles / pace * 60)\n"
                  "    return f'{minutes} min'\n\ntrails = {'Cedar Ridge': 4.2, 'Old Mill': 2.5}\n"
                  "for trail, length in trails.items():\n    print(trail, hiking_time(length))\n"));
        click("toggleCode");
        auto *field = item("editor0");
        QVERIFY(field);
        field->setProperty("cursorPosition", tabs->current()->text().indexOf('('));
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            QTest::qWait(130);
            capture("code-" + style + ".png");
            window->resize(420, 340);
            QTest::qWait(50);
            for (const auto *name : {"toggleCode", "linePosition", "codeSettings", "openScratchPad"}) {
                auto *button = item(name);
                QVERIFY2(button, name);
                QVERIFY2(QRectF({}, window->size()).contains(button->mapRectToScene(button->boundingRect())), name);
            }
            if (style == "fluid") {
                click("codeSettings");
                QTRY_VERIFY(item("codeLanguage"));
                capture("code-compact.png");
                click("applyCodeOptions");
            }
            window->resize(890, 536);
        }
        click("codeSettings");
        QTRY_VERIFY(item("codeLanguage"));
        capture("code-options.png");
        auto *choice = item("codeLanguage");
        QVERIFY(choice->property("count").toInt() > 10);
        choice->setProperty("currentIndex", 1);
        click("indentSpaces");
        click("autoIndent");
        item("tabWidth")->setProperty("value", 3);
        click("applyCodeOptions");
        QTRY_VERIFY(item("codeSettings")->property("text").toString().contains("Plain Text"));
        QVERIFY(!tabs->modified());
        QVERIFY(!tabs->setCodePreferences(0, true, true));
        QVERIFY(!tabs->setCodePreferences(9, true, true));
        restartEditor();
        QCOMPARE(tabs->tabWidth(), 3);
        QVERIFY(!tabs->indentSpaces());
        QVERIFY(!tabs->autoIndent());
        QVERIFY(!view->property("coding").toBool());
        click("toggleCode");
        QTest::keyClick(window, Qt::Key_Tab);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(tabs->current()->text(), "\t\n");
        click("preferences");
        click("codePreferences");
        click("codeDefaults");
        click("applyCodeOptions");
        QCOMPARE(tabs->tabWidth(), 4);
        QVERIFY(tabs->indentSpaces() && tabs->autoIndent());
        QCOMPARE(tabs->current()->text(), "\t\n");
    }

    void markdownPreview()
    {
        const QByteArray data = "# Weekend on the coast\n\n"
            "Walk the **north trail** before the tide comes in. "
            "[Field guide](https://example.org/guide)\n\n"
            "- [x] Pack binoculars\n- [ ] Charge the camera\n\n"
            "| Stop | Distance | Time |\n| --- | ---: | ---: |\n"
            "| Inlet | 1.5 km | 08:15 |\n| Lighthouse | 3.2 km | 10:30 |\n\n"
            "## Trail time\n\n"
            "```python\ndef minutes(km, pace=4):\n    return round(km / pace * 60)\n```\n\n"
            "![Route map](https://example.org/blocked.png)\n";
        const auto source = file("Trail.md", data);
        open(source);
        window->resize(1090, 770);
        type("");
        click("toggleMarkdown");
        QTRY_VERIFY(item("markdownContent"));
        auto *field = item("editor0");
        auto *output = item("markdownContent");
        QVERIFY(field && output->property("readOnly").toBool());
        auto body = [&] { return item("markdownContent")->property("text").toString(); };
        QTRY_VERIFY(body().contains("Lighthouse") && !body().contains("blocked.png"));
        QVERIFY(!tabs->modified());
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            QTest::qWait(220);
            capture("markdown-" + style + ".png");
        }
        auto *doc = output->property("textDocument").value<QQuickTextDocument *>();
        QVERIFY(doc);
        const auto link = doc->textDocument()->find("Field guide");
        QVERIFY(!link.isNull());
        const int at = link.selectionStart() + 2;
        QRectF caret;
        QVERIFY(QMetaObject::invokeMethod(output, "positionToRectangle", Q_RETURN_ARG(QRectF, caret), Q_ARG(int, at)));
        QTest::mouseClick(window, Qt::LeftButton, {}, output->mapToScene(caret.center()).toPoint());
        QTRY_VERIFY(item("markdownAddress"));
        QCOMPARE(item("markdownAddress")->property("text").toString(), "https://example.org/guide");
        capture("markdown-link.png");
        click("cancelMarkdownLink");
        QTRY_VERIFY(field->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End, Qt::ControlModifier);
        type("tomorrow");
        QTRY_VERIFY(body().contains("tomorrow"));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!body().contains("tomorrow"));
        QCOMPARE(tabs->current()->text().toUtf8(), data);
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        auto *job = tabs->printing();
        QTRY_VERIFY(item("printMarkdown") && job->ready());
        QVERIFY(item("printMarkdown")->property("checked").toBool());
        const auto page = job->image();
        click("printMarkdown");
        QTRY_VERIFY(job->ready() && job->image() != page);
        click("printMarkdown");
        QTRY_VERIFY(job->ready());
        capture("markdown-print.png");
        const auto dir = qEnvironmentVariable("NOTEPADD_CAPTURES");
        if (!dir.isEmpty()) {
            job->exportPdf(QUrl::fromLocalFile(folder.filePath("Coast.pdf")));
            QTRY_VERIFY(!job->notice().isEmpty());
            QFile copy(QDir(dir).filePath("Coast.pdf"));
            QVERIFY(copy.open(QIODevice::WriteOnly));
            auto bytes = read(QUrl::fromLocalFile(folder.filePath("Coast.pdf")));
            QVERIFY(bytes.startsWith("%PDF-"));
            QCOMPARE(copy.write(bytes), bytes.size());
        }
        click("closePrintDialog");
        QTRY_VERIFY(field->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY(!item("markdownScroll"));
        type("second tab");
        click("tab0");
        QTRY_VERIFY(item("markdownContent"));
        QVERIFY(!body().contains("second tab") && body().contains("Lighthouse"));
        window->resize(420, 540);
        QTRY_VERIFY(item("markdownScroll")->mapToScene(QPointF()).y() > item("editorScroll")->mapToScene(QPointF()).y());
        capture("markdown-compact.png");
        click("closeMarkdown");
        QTRY_VERIFY(!item("markdownScroll"));
        QCOMPARE(read(source), data);
        QVERIFY(!tabs->current()->modified());
    }

    void markdownScrolling()
    {
        const auto text = QByteArray("# Field notes\n\nText **with formatting** and more.\n\n").repeated(80);
        open(file("Long.md", text));
        type("");
        QTest::keyClick(window, Qt::Key_F8);
        QTRY_VERIFY(item("markdownScroll"));
        auto *scroll = item("markdownScroll");
        auto *editor = item("editorScroll")->property("contentItem").value<QQuickItem *>();
        QVERIFY(editor);
        auto end = [](QQuickItem *view) { return view->property("contentHeight").toDouble() - view->height(); };
        QTRY_VERIFY(end(editor) > 400 && end(scroll) > 400);
        editor->setProperty("contentY", end(editor) * 0.6);
        QTRY_VERIFY(qAbs(scroll->property("contentY").toDouble() / end(scroll) - 0.6) < 0.01);
        const auto point = scroll->mapToScene(scroll->boundingRect().center()).toPoint();
        QWheelEvent wheel(point, window->mapToGlobal(point), {}, QPoint(0, -120), {}, {}, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTRY_VERIFY(scroll->property("contentY").toDouble() / end(scroll) > 0.6);
        QTRY_VERIFY(editor->property("contentY").toDouble() / end(editor) > 0.6);
        QTest::keyClick(window, Qt::Key_F8);
        QTRY_VERIFY(!item("markdownScroll"));
        QVERIFY(!tabs->modified());
    }

    void markdownLimits()
    {
        const auto text = QByteArray("word word word word\n").repeated(13200);
        open(file("Large.md", text));
        type("");
        QTest::keyClick(window, Qt::Key_F8);
        QTRY_VERIFY(item("markdownHint"));
        QVERIFY(item("markdownHint")->property("text").toString().contains("256"));
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        auto *job = tabs->printing();
        QTRY_VERIFY(item("printMarkdown") && job->error().contains("256"));
        QVERIFY(!job->ready() && !item("exportPdf")->isEnabled());
        click("closePrintDialog");
        QTest::keyClick(window, Qt::Key_F8);
        QTRY_VERIFY(!item("markdownScroll"));
        QCOMPARE(tabs->current()->text().toUtf8(), text);
        QVERIFY(!tabs->modified());
    }

    void printPreview()
    {
        const auto paragraph = QByteArray("Our route followed the river through a stand of silver birch. "
            "At the bridge we turned north and followed the ridge to a quiet stretch of open water.\n\n");
        const auto source = file("Trail journal.txt", "A morning on the trail\n\n" + paragraph.repeated(44));
        open(source);
        auto *job = tabs->printing();
        window->resize(1024, 750);
        type("");
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(item("exportPdf"));
        QVERIFY(!item("printSelection") && !item("printLineNumbers"));
        QVERIFY(item("printPageNumbers")->property("checked").toBool());
        item("printHeader")->setProperty("text", "Trail journal");
        item("printFooter")->setProperty("text", "Field notes");
        QTRY_VERIFY_WITH_TIMEOUT(job->ready() && item("printPage"), 3500);
        QVERIFY(job->count() > 1);
        QCOMPARE(job->page(), 1);
        QVERIFY(!item("previousPrintPage")->isEnabled());
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            capture("print-" + style + ".png");
        }
        click("nextPrintPage");
        QTRY_VERIFY(job->ready() && job->page() == 2);
        click("printZoomIn");
        QCOMPARE(item("printViewport")->property("zoom").toDouble(), 1.5);
        click("printZoomFit");
        QCOMPARE(item("printViewport")->property("zoom").toDouble(), 1.0);
        click("previousPrintPage");
        QTRY_VERIFY(job->ready() && job->page() == 1);
        item("printPaper")->setProperty("currentIndex", 1);
        item("printOrientation")->setProperty("currentIndex", 1);
        item("marginLeft")->setProperty("value", 32);
        click("printPageNumbers");
        QTRY_VERIFY(job->ready() && job->image().width() > job->image().height());
        capture("print-landscape.png");
        click("resetPageSetup");
        QTRY_VERIFY(job->ready() && job->image().width() < job->image().height());
        QCOMPARE(item("marginLeft")->property("value").toInt(), 15);
        QVERIFY(item("printHeader")->property("text").toString().isEmpty());
        click("choosePrinter");
        QTRY_VERIFY_WITH_TIMEOUT(item("submitPrint") && !job->discovering(), 3500);
        QVERIFY(!item("submitPrint")->isEnabled());
        QVERIFY(!job->printerError().isEmpty());
        capture("print-unavailable.png");
        click("cancelPrint");
        QTRY_VERIFY(!item("submitPrint"));
        click("closePrintDialog");
        QTRY_VERIFY_WITH_TIMEOUT(!view->property("dialogOpen").toBool() && job->image().isNull(), 1500);
        QVERIFY(!tabs->modified());
        QCOMPARE(tabs->current()->text().toUtf8(), read(source));
    }

    void printSelectionAndSave()
    {
        const QByteArray data = "# private notes\n\n"
            "def hiking_time(miles, pace=2.5):\n"
            "    minutes = round(miles / pace * 60)\n"
            "    return f'{minutes} minutes'\n\n"
            "for trail in routes:\n"
            "    print(hiking_time(trail.miles))\n\n"
            "# private schedule";
        open(file("routes.py", data));
        window->resize(1000, 756);
        click("toggleCode");
        auto *field = item("editor0");
        QVERIFY(field);
        int start = data.indexOf("def"), end = data.lastIndexOf("\n\n");
        QVERIFY(QMetaObject::invokeMethod(field, "select", Q_ARG(int, end), Q_ARG(int, start)));
        const auto selection = field->property("selectedText").toString();
        click("printDocument");
        auto *job = tabs->printing();
        QTRY_VERIFY(item("printSelection") && item("printLineNumbers"));
        QVERIFY(item("printSelection")->property("checked").toBool());
        click("printLineNumbers");
        item("printHeader")->setProperty("text", "Trail planner");
        item("printFooter")->setProperty("text", "Python");
        QTRY_VERIFY_WITH_TIMEOUT(job->ready(), 3500);
        capture("print-code.png");
        auto *picker = window->findChild<QObject *>("pdfPicker");
        QVERIFY(picker);
        const auto dest = file("excerpt.pdf", "Previous file");
        click("exportPdf");
        submitSaveDialog(picker, dest);
        QTRY_VERIFY(item("cancelPdfReplace"));
        capture("print-replace.png");
        click("cancelPdfReplace");
        QTRY_VERIFY(job->ready());
        QCOMPARE(read(dest), "Previous file");
        click("exportPdf");
        submitSaveDialog(picker, dest);
        click("confirmPdfReplace");
        QTRY_VERIFY_WITH_TIMEOUT(!job->notice().isEmpty(), 2500);
        QVERIFY(read(dest).startsWith("%PDF-"));
        const auto dir = qEnvironmentVariable("NOTEPADD_CAPTURES");
        if (!dir.isEmpty()) {
            QFile sample(QDir(dir).filePath("Selected code.pdf"));
            QVERIFY(sample.open(QIODevice::WriteOnly));
            QCOMPARE(sample.write(read(dest)), read(dest).size());
        }

        // Send the same preview to a simulated queue and compare its full payload.
        const auto socket = qgetenv("CUPS_SERVER");
        const auto listener = TestPrinter::listenAt(socket);
        QVERIFY(listener >= 0);
        const auto closeServer = qScopeGuard([&] { ::close(listener); ::unlink(socket.constData()); });
        auto listing = std::async(std::launch::async, TestPrinter::serve, listener, TestPrinter::Reply::Accept);
        click("choosePrinter");
        QTRY_VERIFY(item("submitPrint") && item("submitPrint")->isEnabled());
        QCOMPARE(listing.get().jobs, 0);
        QCOMPARE(item("printQueue")->property("currentText").toString(), "Office");
        item("printQueue")->setProperty("currentIndex", 1);
        item("printCopies")->setProperty("value", 2);
        capture("print-printer.png");
        auto sending = std::async(std::launch::async, TestPrinter::serve, listener, TestPrinter::Reply::Accept);
        click("submitPrint");
        QTRY_VERIFY(!item("submitPrint") && job->notice().contains("41") && job->notice().contains("Alpha"));
        const auto sent = sending.get();
        QCOMPARE(sent.jobs, 1);
        QCOMPARE(sent.path, "/printers/Alpha");
        QCOMPARE(sent.copies, 2);
        QCOMPARE(sent.payload, read(dest));
        click("closePrintDialog");
        QTRY_VERIFY(field->hasActiveFocus());
        QCOMPARE(field->property("selectedText").toString(), selection);
        QVERIFY(!field->property("canUndo").toBool());
        QVERIFY(!tabs->modified());
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(item("printHeader"));
        QVERIFY(item("printHeader")->property("text").toString().isEmpty());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(field->hasActiveFocus());
    }

    void compactPrint()
    {
        window->resize(420, 340);
        type("record");
        click("compactPrintDocument");
        auto *job = tabs->printing();
        QTRY_VERIFY(job->ready() && item("showPageSetup"));
        for (const auto *name : {"closePrintDialog", "choosePrinter", "exportPdf", "printZoomIn", "showPageSetup"}) {
            auto *button = item(name);
            QVERIFY2(button, name);
            QVERIFY2(QRectF({}, window->size()).contains(button->mapRectToScene(button->boundingRect())), name);
        }
        capture("print-compact.png");
        click("showPageSetup");
        QTRY_VERIFY(item("printPaper"));
        capture("print-compact-setup.png");
        click("showPrintPreview");
        QTRY_VERIFY(item("printPage"));
        click("closePrintDialog");
        QTRY_VERIFY(item("editor0")->hasActiveFocus());
        QVERIFY(tabs->modified());
        QCOMPARE(tabs->current()->text(), "record");
    }

    void editorAppearance()
    {
        const auto text = QByteArray("Morning on the trail\n\nThe river was still. We stopped to listen.\n");
        auto path = file("Trail.txt", text);
        open(path);
        auto *field = item("editor0");
        QVERIFY(field);
        auto font = [&] { return field->property("font").value<QFont>(); };
        const auto originalFont = font();
        QCOMPARE(originalFont.pixelSize(), 16);
        QVERIFY(field->property("wrapMode").toInt() != 0);
        type("x");
        QVERIFY(QMetaObject::invokeMethod(field, "select", Q_ARG(int, 8), Q_ARG(int, 1)));
        click("preferences");
        click("appearancePreferences");
        QTRY_VERIFY(item("appearancePreview"));
        auto *fonts = item("appearanceFont");
        QVERIFY(fonts && fonts->property("count").toInt() > 2);
        const auto families = QFontDatabase::families();
        int index = families.indexOf("DejaVu Serif");
        if (index < 0)
            index = 0;
        fonts->setProperty("currentIndex", index + 1);
        const auto family = fonts->property("currentText").toString();
        QVERIFY(!family.isEmpty());
        QCOMPARE(family, families.at(index));
        item("appearanceSize")->setProperty("value", 20);
        item("appearanceSpacing")->setProperty("value", 150);
        QCOMPARE(item("appearancePreview")->property("font").value<QFont>().pixelSize(), 20);
        QCOMPARE(item("appearancePreview")->property("font").value<QFont>().family(), family);
        QCOMPARE(item("appearancePreview")->property("lineHeight").toDouble(), 1.5);
        QCOMPARE(font(), originalFont);
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            capture("appearance-" + style + ".png");
        }
        click("appearanceCode");
        QCOMPARE(item("appearanceSize")->property("value").toInt(), 16);
        QVERIFY(!item("appearanceWrap")->property("checked").toBool());
        item("appearanceSize")->setProperty("value", 18);
        item("appearanceSpacing")->setProperty("value", 120);
        click("appearanceWrap");
        capture("appearance-code.png");
        click("appearanceRegular");
        QCOMPARE(item("appearanceSize")->property("value").toInt(), 20);
        click("applyAppearance");
        QTRY_COMPARE(font().pixelSize(), 20);
        QCOMPARE(font().family(), family);
        QCOMPARE(field->property("selectedText").toString(), "Morning");
        QCOMPARE(tabs->current()->text().toUtf8(), "x" + text);
        click("toggleCode");
        QCOMPARE(font().pixelSize(), 18);
        QCOMPARE(font().family(), "monospace");
        QVERIFY(field->property("wrapMode").toInt() != 0);
        QCOMPARE(field->property("selectedText").toString(), "Morning");
        click("toggleCode");
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(tabs->current()->text().toUtf8(), text);
        QVERIFY(!field->property("canUndo").toBool());
        QVERIFY(!tabs->modified());
        capture("appearance-applied.png");
        click("wrap");
        QCOMPARE(field->property("wrapMode").toInt(), 0);
        restartEditor();
        open(path);
        field = item("editor0");
        QVERIFY(field);
        QCOMPARE(font().family(), family);
        QCOMPARE(font().pixelSize(), 20);
        QCOMPARE(field->property("wrapMode").toInt(), 0);
        QCOMPARE(tabs->regularAppearance()["spacing"], 150);
        click("toggleCode");
        QCOMPARE(font().pixelSize(), 18);
        QVERIFY(field->property("wrapMode").toInt() != 0);
        QCOMPARE(tabs->codeAppearance()["spacing"], 120);
        window->resize(420, 340);
        click("preferences");
        capture("appearance-preferences.png");
        click("appearancePreferences");
        QTRY_VERIFY(item("appearanceCode")->property("checked").toBool());
        capture("appearance-compact.png");
        click("appearanceDefaults");
        click("cancelAppearance");
        QCOMPARE(font().pixelSize(), 18);
        click("preferences");
        click("appearancePreferences");
        click("appearanceDefaults");
        click("applyAppearance");
        QTRY_COMPARE(font().pixelSize(), 16);
        QCOMPARE(field->property("wrapMode").toInt(), 0);
        QCOMPARE(tabs->regularAppearance()["size"], 20);
        QVERIFY(!tabs->modified());
        QCOMPARE(read(path), text);
    }

    void spacedEditing()
    {
        const auto text = QByteArray("First line\nA short paragraph\nSome closing words.\n");
        auto path = file("Spacing.txt", text);
        open(path);
        auto *field = item("editor0");
        QVERIFY(field);
        auto rect = [field](int index) {
            QRectF caret;
            if (!QMetaObject::invokeMethod(field, "positionToRectangle", Q_RETURN_ARG(QRectF, caret), Q_ARG(int, index)))
                return QRectF();
            return caret;
        };
        const int second = text.indexOf("A short");
        const auto height = [&] { return rect(second).y() - rect(0).y(); };
        const auto baseline = height();
        QVERIFY(baseline > 8);
        auto regular = tabs->regularAppearance();
        regular["spacing"] = 175;
        QVERIFY(tabs->setAppearancePreferences(regular, tabs->codeAppearance()));
        QTRY_VERIFY_WITH_TIMEOUT(height() > baseline * 1.6 && height() < baseline * 1.9, 1300);
        QVERIFY(!field->property("canUndo").toBool());
        QVERIFY(!tabs->modified());
        QTRY_VERIFY(field->hasActiveFocus() && field->isVisible() && field->width() > 100);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(40);
        const auto point = field->mapToScene(rect(second + 2).center()).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, {}, point);
        QCOMPARE(field->property("cursorPosition").toInt(), second + 2);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(tabs->current()->text().toUtf8(), QByteArray(text).insert(second + 2, "\n"));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(tabs->current()->text().toUtf8(), text);
        QTest::keyClick(window, Qt::Key_F9);
        QTRY_VERIFY_WITH_TIMEOUT(height() <= baseline * 1.3, 1500);
        QVERIFY(field->property("canRedo").toBool());
        QTest::keyClick(window, Qt::Key_F9);
        QTRY_VERIFY(height() > baseline * 1.6);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(tabs->current()->text().toUtf8(), QByteArray(text).insert(second + 2, "\n"));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTRY_VERIFY(item("searchField"));
        item("searchField")->setProperty("text", "short");
        QTRY_COMPARE(tabs->finder()->count(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(field->hasActiveFocus());
        QVERIFY(!tabs->modified());
        QCOMPARE(read(path), text);
    }

    void appearanceZoom()
    {
        open(file("Poem.txt", "The river was still.\nThe sky was clear.\n"));
        auto *field = item("editor0");
        QVERIFY(field);
        auto zoom = [&] { return view->property("zoom").toInt(); };
        auto pixels = [&] { return field->property("font").value<QFont>().pixelSize(); };
        auto wheel = [&](int delta, Qt::KeyboardModifiers mods) {
            const QPointF point = field->mapToScene(QPointF(64, 32));
            QWheelEvent event(point, window->mapToGlobal(point.toPoint()), {}, QPoint(0, delta), {}, mods,
                              Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(window, &event);
        };
        QTRY_VERIFY(field->hasActiveFocus());
        QCOMPARE(zoom(), 100);
        QTest::keyClick(window, Qt::Key_Equal, Qt::ControlModifier);
        QCOMPARE(zoom(), 110);
        QTest::keyClick(window, Qt::Key_Plus, Qt::ControlModifier);
        QCOMPARE(zoom(), 120);
        QCOMPARE(pixels(), 19);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(zoom(), 110);
        wheel(120, {});
        QCOMPARE(zoom(), 110);
        wheel(120, Qt::ControlModifier);
        QTRY_COMPARE(zoom(), 120);
        wheel(-120, Qt::ControlModifier);
        QCOMPARE(zoom(), 110);
        click("resetZoom");
        QCOMPARE(zoom(), 100);
        for (int i = 0; i < 13; ++i)
            QTest::keyClick(window, Qt::Key_Plus, Qt::ControlModifier);
        QCOMPARE(zoom(), 200);
        QCOMPARE(pixels(), 32);
        capture("appearance-zoom.png");
        for (int i = 0; i < 18; ++i)
            QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(zoom(), 50);
        QCOMPARE(pixels(), 8);
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(zoom(), 100);
        QCOMPARE(pixels(), 16);
        QVERIFY(!field->property("canUndo").toBool());
        QVERIFY(!tabs->modified());
        QTest::keyClick(window, Qt::Key_Plus, Qt::ControlModifier);
        restartEditor();
        QCOMPARE(zoom(), 100);
    }

    void focusWriting()
    {
        const auto path = file("Field notes.txt", "First light\n\nThe river was still. A heron waited in the shallows.\n\n"
                               "We followed the trail until the trees gave way to open sky.");
        open(path);
        window->resize(1120, 620);
        click("toggleNotes");
        QTRY_VERIFY(item("notesSidebar"));
        QTest::keyClick(window, Qt::Key_F11);
        QTRY_VERIFY(item("exitWriting"));
        QVERIFY(!item("notesSidebar") && !item("newTab") && !item("preferences"));
        QCOMPARE(item("writingTitle")->property("text").toString(), "Field notes.txt");
        auto *field = item("editor0");
        QVERIFY(field);
        // Hiding the sidebar and centering the writing column take a layout pass.
        capture("appearance-focus.png");
        QTRY_COMPARE_WITH_TIMEOUT(qRound(field->width()), 774, 1500);
        QTRY_COMPARE_WITH_TIMEOUT(qRound(field->mapToScene(QPointF(field->width() / 2, 0)).x()), window->width() / 2, 1500);
        type("x");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item("searchField"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("searchField"));
        QVERIFY(item("exitWriting"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(item("notesSidebar") && item("newTab"));
        click("toggleNotes");
        click("enterWriting");
        QTRY_VERIFY(item("exitWriting"));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!tabs->modified());
        click("exitWriting");
        QTRY_VERIFY(item("preferences"));
        QVERIFY(!item("notesSidebar"));
        QCOMPARE(tabs->current()->text().toUtf8(), read(path));
        QTRY_VERIFY(item("editor0")->hasActiveFocus());
    }

    void missingEditorFont()
    {
        const auto family = QStringLiteral("Unavailable Example Font 1476");
        const auto initial = item("editor0")->property("font").value<QFont>();
        auto regular = tabs->regularAppearance();
        regular["family"] = family;
        QVERIFY(tabs->setAppearancePreferences(regular, tabs->codeAppearance()));
        restartEditor();
        QCOMPARE(item("editor0")->property("font").value<QFont>(), initial);
        click("preferences");
        click("appearancePreferences");
        QTRY_VERIFY(item("appearanceFont"));
        QVERIFY(item("appearanceFont")->property("currentText").toString().contains(family));
        click("appearanceCode");
        click("appearanceDefaults");
        click("applyAppearance");
        QCOMPARE(tabs->regularAppearance()["family"], family);
        click("wrap");
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY(item("editor1"));
        QCOMPARE(item("editor1")->property("wrapMode").toInt(), 0);
        click("toggleCode");
        click("wrap");
        QTest::keyClick(window, Qt::Key_Tab, Qt::ControlModifier);
        QTRY_VERIFY(item("editor0"));
        QCOMPARE(item("editor0")->property("wrapMode").toInt(), 0);
        click("toggleCode");
        QVERIFY(item("editor0")->property("wrapMode").toInt() != 0);
        QVERIFY(!tabs->modified());
    }

    void appearanceStorageFailure()
    {
        const auto blocked = file("cannot-store", "placeholder").toLocalFile();
        QVERIFY(qputenv("XDG_STATE_HOME", blocked.toUtf8()));
        restartEditor();
        click("wrap");
        QVERIFY(view->property("wordWrap").toBool());
        QTRY_VERIFY(item("documentMessage"));
        QVERIFY(item("documentMessage")->property("text").toString().contains("wrapping"));
        click("preferences");
        click("appearancePreferences");
        item("appearanceSize")->setProperty("value", 22);
        click("applyAppearance");
        QTRY_VERIFY(item("appearanceFailure"));
        QCOMPARE(tabs->regularAppearance()["size"], 16);
        QVERIFY(QFile::rename(blocked, blocked + ".old"));
        click("applyAppearance");
        QTRY_VERIFY(!item("appearanceFailure"));
        QCOMPARE(tabs->regularAppearance()["size"], 22);
        restartEditor();
        QCOMPARE(tabs->regularAppearance()["size"], 22);
    }

    void spellingSuggestions()
    {
        const auto text = QByteArray("Trail journal\n\nThe morning light was beautiful.\n"
            "We took the traill beside the river.\n\n"
            "Contact   fieldnotes@example.test\nMap       https://example.test/traill\n");
        open(file("Field notes.txt", text));
        auto *s = tabs->spelling();
        QTRY_VERIFY(s->ready());
        const int language = s->languages().indexOf("zz_ZZ");
        QVERIFY(language >= 0);
        QTest::keyClick(window, Qt::Key_F7);
        QTRY_VERIFY(item("spellingLanguage"));
        QVERIFY(item("checkSpelling")->property("checked").toBool());
        QVERIFY(!item("spellCodeMode")->property("checked").toBool());
        item("spellingLanguage")->setProperty("currentIndex", language + 1);
        click("applySpelling");
        QTRY_COMPARE(s->dictionary(), "zz_ZZ");
        QTRY_COMPARE(s->count(), 1);
        auto *field = item("editor0");
        QVERIFY(field);
        QVERIFY(!field->property("canUndo").toBool());
        const int index = text.indexOf("traill") + 6;
        QRectF caret;
        QVERIFY(QMetaObject::invokeMethod(field, "positionToRectangle", Q_RETURN_ARG(QRectF, caret), Q_ARG(int, index)));
        const auto point = field->mapToScene(caret.center()).toPoint() - QPoint(2, 0);
        capture("spelling-live.png");
        QTest::mouseClick(window, Qt::RightButton, {}, point);
        QTRY_COMPARE_WITH_TIMEOUT(s->word(), "traill", 1200);
        QTRY_VERIFY_WITH_TIMEOUT(item("spellingSuggestion0"), 1200);
        QCOMPARE(item("spellingSuggestion0")->property("text"), "trail");
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            QTest::qWait(70);
            capture("spelling-" + style + ".png");
        }
        click("spellingSuggestion0");
        QTRY_VERIFY(!item("spellingSuggestion0"));
        QTRY_COMPARE(s->count(), 0);
        QCOMPARE(tabs->current()->text(), QString::fromUtf8(text).replace("the traill", "the trail"));
        QTRY_VERIFY(field->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(s->count(), 1);
        QCOMPARE(tabs->current()->text(), QString::fromUtf8(text));
        QVERIFY(!tabs->current()->modified());
        field->setProperty("cursorPosition", index);
        QTest::keyClick(window, Qt::Key_F10, Qt::ShiftModifier);
        click("ignoreSpelling");
        QTRY_VERIFY(!s->checking());
        QCOMPARE(s->count(), 0);
        QCOMPARE(s->ignored(), 1);
        click("preferences");
        click("spellingPreferences");
        click("resetSpellingIgnored");
        click("cancelSpelling");
        QTRY_COMPARE(s->count(), 1);
        QVERIFY(!tabs->current()->modified());
    }

    void spellingMissingLanguage()
    {
        auto *s = tabs->spelling();
        s->load({true, false, "zz_MISSING"});
        QTest::keyClick(window, Qt::Key_F7);
        QTRY_VERIFY(s->ready());
        QTRY_VERIFY(item("spellingNotice"));
        QVERIFY(s->dictionary().isEmpty());
        QVERIFY(!s->checking());
        auto *language = item("spellingLanguage");
        QVERIFY(language);
        QCOMPARE(language->property("count").toInt(), s->languages().size() + 2);
        QVERIFY(language->property("currentText").toString().contains("zz_MISSING"));
        const int index = s->languages().indexOf("zz_ZZ");
        QVERIFY(index >= 0);
        language->setProperty("currentIndex", index + 1);
        click("applySpelling");
        QTRY_COMPARE(s->dictionary(), "zz_ZZ");
        type("helllo");
        QTRY_COMPARE(s->count(), 1);
    }

    void spellingDictionaryAndModes()
    {
        const auto path = file("Trips.py", "hello world\nridgepathh");
        open(path);
        auto *s = tabs->spelling();
        QTRY_VERIFY(s->ready());
        QVERIFY(s->configure(true, false, "zz_ZZ"));
        QTRY_COMPARE(s->count(), 1);
        click("toggleCode");
        QTRY_COMPARE(s->count(), 0);
        QVERIFY(!s->checking());
        QTest::keyClick(window, Qt::Key_F7);
        QTRY_VERIFY(item("spellCodeMode"));
        auto *language = item("spellingLanguage");
        QVERIFY(language);
        const auto current = language->property("currentIndex");
        language->setProperty("currentIndex", 0);
        capture("spelling-options.png");
        language->setProperty("currentIndex", current);
        click("spellCodeMode");
        click("applySpelling");
        QTRY_COMPARE(s->count(), 1);
        auto *field = item("editor0");
        QVERIFY(field);
        field->setProperty("cursorPosition", 15);
        QTest::keyClick(window, Qt::Key_F10, Qt::ShiftModifier);
        click("addSpelling");
        QTRY_VERIFY(item("confirmSpellingAdd"));
        capture("spelling-add.png");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("confirmSpellingAdd"));
        QCOMPARE(s->count(), 1);
        QTRY_VERIFY(field->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_F10, Qt::ShiftModifier);
        click("addSpelling");
        click("confirmSpellingAdd");
        QTRY_COMPARE(s->count(), 0);
        QTRY_VERIFY(!s->checking());
        QVERIFY(s->error().isEmpty());
        QVERIFY(!tabs->current()->modified());
        restartEditor();
        open(path);
        s = tabs->spelling();
        QTRY_COMPARE(s->dictionary(), "zz_ZZ");
        QVERIFY(s->codeMode());
        QTRY_VERIFY(!s->checking());
        QCOMPARE(s->count(), 0);
        type("traill ");
        QTRY_COMPARE(s->count(), 1);
        window->resize(420, 340);
        click("preferences");
        QTRY_VERIFY(item("spellingPreferences"));
        capture("spelling-preferences.png");
        click("spellingPreferences");
        QTRY_VERIFY(item("spellingDefaults"));
        capture("spelling-compact.png");
        click("spellingDefaults");
        click("checkSpelling");
        click("applySpelling");
        QTRY_VERIFY(s->ready() && !s->checking());
        QCOMPARE(s->count(), 0);
        QVERIFY(!s->enabled() && !s->codeMode());
        QVERIFY(s->language().isEmpty());
    }

    void documentStatistics()
    {
        const QString excerpt = "The creek runs under the bridge.\nA heron waits at the water's edge.";
        const QString text = "Trail journal\n\n" + excerpt + "\n\nOn the ridge, the first signs of winter.\n";
        open(file("Trail journal.txt", text.toUtf8()));
        type("");
        auto *stats = tabs->statistics();
        auto *field = item("editor0");
        QVERIFY(field);
        const auto label = [this](const QString &name) {
            auto *control = item(name);
            return control ? control->property("text").toString() : QString{};
        };
        QTRY_COMPARE(stats->document()["words"], 23);
        QTRY_VERIFY(label("statisticsStatus").contains("23 words"));
        QCOMPARE(stats->document()["lines"], 7);
        QCOMPARE(stats->document()["paragraphs"], 3);
        capture("statistics-status.png");
        const int start = text.indexOf(excerpt);
        QVERIFY(QMetaObject::invokeMethod(field, "select", Q_ARG(int, int(start + excerpt.size())), Q_ARG(int, start)));
        QTRY_VERIFY(label("statisticsStatus").contains("Selected"));
        QTRY_COMPARE(stats->selection()["words"], 13);
        QCOMPARE(stats->selection()["characters"], excerpt.size());
        QCOMPARE(stats->selection()["lines"], 2);
        QCOMPARE(stats->selection()["paragraphs"], 1);
        capture("statistics-selected.png");
        click("statisticsStatus");
        QTRY_COMPARE(label("document_words"), "23");
        QCOMPARE(label("selection_words"), "13");
        QCOMPARE(label("selection_characters"), QString::number(excerpt.size()));
        QCOMPARE(label("selection_lines"), "2");
        QCOMPARE(label("selection_paragraphs"), "1");
        QCOMPARE(label("document_readingTime"), "7 s");
        QCOMPARE(label("selection_readingTime"), "4 s");
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            QTest::qWait(70);
            capture("statistics-" + style + ".png");
            window->resize(420, 340);
            QTest::qWait(60);
            for (const auto *name : {"showWords", "document_words", "selection_words", "statisticsDefaults",
                                     "cancelStatistics", "applyStatistics"}) {
                auto *control = item(name);
                QVERIFY2(control, name);
                QVERIFY2(QRectF({}, window->size()).contains(control->mapRectToScene(control->boundingRect())), name);
            }
            if (style == "simple")
                capture("statistics-compact.png");
            window->resize(890, 536);
        }
        click("showLines");
        click("showParagraphs");
        click("showReadingTime");
        item("readingSpeed")->setProperty("value", 60);
        QTRY_COMPARE(label("selection_readingTime"), "13 s");
        click("applyStatistics");
        QTRY_VERIFY(!item("showWords"));
        QTRY_VERIFY(label("statisticsStatus").contains("13 s read"));
        QVERIFY(label("statisticsStatus").contains("2 lines"));
        QVERIFY(label("statisticsStatus").contains("1 paragraph"));
        QCOMPARE(field->property("selectedText"), excerpt);
        capture("statistics-all.png");
        click("toggleCode");
        QTRY_COMPARE(stats->selection()["words"], 13);
        QTest::keyClick(window, Qt::Key_End, Qt::ControlModifier);
        QTRY_VERIFY(!stats->selected());
        QCOMPARE(stats->document()["lines"], 7);
        QVERIFY(!tabs->current()->modified());
        type("snow");
        QTRY_COMPARE(stats->document()["words"], 24);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(stats->document()["words"], 23);
        QVERIFY(!tabs->current()->modified());
        restartEditor();
        QCOMPARE(tabs->statisticsPreferences()["wordsPerMinute"], 60);
        QVERIFY(tabs->statisticsPreferences()["readingTime"].toBool());
        QVERIFY(tabs->statisticsPreferences()["paragraphs"].toBool());
        QVERIFY(tabs->statisticsPreferences()["lines"].toBool());
    }

    void statisticsPreferences()
    {
        type("hello");
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(item("showWords"));
        QCOMPARE(item("selection_words")->property("text"), "—");
        click("showWords");
        click("showCharacters");
        click("cancelStatistics");
        QVERIFY(item("statisticsStatus"));
        window->resize(420, 340);
        click("preferences");
        QTRY_VERIFY(item("statisticsPreferences"));
        capture("statistics-preferences.png");
        click("statisticsPreferences");
        QTRY_VERIFY(item("showWords"));
        QVERIFY(item("showWords")->property("checked").toBool());
        click("showWords");
        click("showCharacters");
        click("applyStatistics");
        QTRY_VERIFY(!item("statisticsStatus"));
        QVERIFY(tabs->flushRecovery());
        restartEditor();
        QCOMPARE(tabs->current()->text(), "hello");
        QVERIFY(!item("statisticsStatus"));
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier | Qt::ShiftModifier);
        click("statisticsDefaults");
        click("applyStatistics");
        QTRY_VERIFY(item("statisticsStatus"));
        QTRY_VERIFY(item("statisticsStatus")->property("text").toString().contains("1 word"));
        QCOMPARE(tabs->statisticsPreferences()["wordsPerMinute"], 200);
        QVERIFY(!tabs->statisticsPreferences()["readingTime"].toBool());
        QVERIFY(!tabs->statisticsPreferences()["lines"].toBool());
        QCOMPARE(tabs->current()->text(), "hello");
    }

    void statisticsReadingTime()
    {
        open(file("Time.txt", QByteArray("word ").repeated(201)));
        auto *stats = tabs->statistics();
        QTRY_COMPARE(stats->document()["words"], 201);
        click("statisticsStatus");
        QTRY_VERIFY(item("document_readingTime"));
        QCOMPARE(item("document_readingTime")->property("text"), "1 min 1 s");
        click("readingSpeed");
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const char digit : QByteArray("201"))
            QTest::keyClick(window, digit);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(item("readingSpeed")->property("value").toInt(), 201);
        QCOMPARE(item("document_readingTime")->property("text"), "1 min");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("showWords"));
        QCOMPARE(tabs->statisticsPreferences()["wordsPerMinute"], 200);
        click("wrap");
        QCOMPARE(stats->document()["lines"], 1);
        click("wrap");
        QCOMPARE(stats->document()["lines"], 1);
        auto *editor = item("editor0");
        QVERIFY(editor);
        QVERIFY(QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 0), Q_ARG(int, 9)));
        QTRY_COMPARE(stats->selection()["words"], 2);
        click("newTab");
        QTRY_COMPARE(stats->document()["words"], 0);
        QVERIFY(!stats->selected());
        click("statisticsStatus");
        QTRY_VERIFY(item("document_readingTime"));
        QCOMPARE(item("document_readingTime")->property("text"), "0 s");
        click("cancelStatistics");
        click("tab0");
        QTRY_COMPARE(stats->selection()["words"], 2);
        QTRY_COMPARE(stats->document()["words"], 201);
    }

    void advancedFindAndReplace()
    {
        const QByteArray original = "A weekend on Cedar Ridge\r\n\r\n"
            "Follow the blue trail to the first lookout.\r\n"
            "Take the side trail beyond the old mill.\r\n"
            "Pause at the trailhead to check the map.\r\n\r\n"
            "Trail notes\r\n\r\n"
            "The lakeside trail is quiet in the evening.\r\n"
            "Return by the ridge trail before dusk.\r\n";
        const auto path = file("Cedar Ridge.txt", original);
        open(path);
        auto *f = tabs->finder();
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTRY_VERIFY(item("replaceField") && item("searchField")->hasActiveFocus());
        item("searchField")->setProperty("text", "trail");
        QTRY_COMPARE(f->count(), 5);
        click("findCase");
        QTRY_COMPARE(f->count(), 6);
        click("findWords");
        QTRY_COMPARE(f->count(), 5);
        QCOMPARE(f->current(), 1);
        QTest::keyClick(window, Qt::Key_F3, Qt::ShiftModifier);
        QTRY_COMPARE(f->current(), 5);
        QTest::keyClick(window, Qt::Key_F3);
        QTRY_COMPARE(f->current(), 1);
        item("replaceField")->setProperty("text", "path");
        click("findReplace");
        QTRY_COMPARE(f->count(), 4);
        QCOMPARE(f->current(), 1);
        const auto first = tabs->current()->text();
        QVERIFY(first.contains("blue path"));
        QVERIFY(first.contains("side trail"));
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            capture("find-" + style + ".png");
            window->resize(420, 340);
            QTest::qWait(50);
            auto *editor = item("editor0");
            QVERIFY(editor);
            auto *viewport = item("editorScroll");
            QVERIFY(viewport);
            const auto cursorVisible = [&] {
                const auto rect = editor->property("cursorRectangle").toRectF();
                return viewport->boundingRect().contains(editor->mapRectToItem(viewport, rect));
            };
            QTRY_VERIFY(cursorVisible());
            if (style == "simple")
                capture("find-compact.png");
            for (const auto *name : {"searchField", "findCase", "findRegex", "findWords", "findSelection",
                                     "findExpand", "replaceField", "findReplace", "findReplaceAll", "page"}) {
                // The editor itself scrolls beyond its visible page.
                auto *control = qstrcmp(name, "page") == 0 ? view->property("page").value<QQuickItem *>() : item(name);
                QVERIFY2(control, name);
                QVERIFY2(control->height() > 0 && control->width() > 0, name);
                QVERIFY2(QRectF({}, window->size()).contains(control->mapRectToScene(control->boundingRect())), name);
            }
            window->resize(890, 536);
        }
        click("findReplaceAll");
        QTRY_COMPARE(f->replaced(), 4);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->count(), 0);
        auto *doc = tabs->current();
        QCOMPARE(doc->text().count("path"), 5);
        QVERIFY(doc->text().contains("trailhead"));
        QTRY_VERIFY(item("editor0")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(doc->text(), first);
        QTRY_COMPARE(f->count(), 4);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(doc->text().count("path"), 5);
        QCOMPARE(read(path), original);
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        QTRY_COMPARE(read(path), QString(doc->text()).replace("\n", "\r\n").toUtf8());
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY(!view->property("finding").toBool());
        QCOMPARE(f->count(), 0);
    }

    void selectionAndRegex()
    {
        const QString block = "    walk(12)\n    rest(5)\n    walk(30)";
        const QString original = "walk(15)\n\ndef morning():\n" + block + "\n\nwalk(10)\n";
        open(file("routes.py", original.toUtf8()));
        type("");
        QTest::keyClick(window, Qt::Key_F9);
        auto *editor = item("editor0");
        QVERIFY(editor);
        const int from = original.indexOf(block);
        QVERIFY(QMetaObject::invokeMethod(editor, "select", Q_ARG(int, from), Q_ARG(int, int(from + block.size()))));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item("findSelection") && item("findSelection")->property("checked").toBool());
        click("findRegex");
        click("findExpand");
        auto *f = tabs->finder();
        item("searchField")->setProperty("text", "walk(");
        QTRY_VERIFY(!f->error().isEmpty());
        QVERIFY(!item("findReplaceAll")->isEnabled());
        capture("find-error.png");
        item("searchField")->setProperty("text", "walk\\((\\d+)\\)");
        QTRY_COMPARE(f->count(), 2);
        click("findSelection");
        QTRY_COMPARE(f->count(), 4);
        click("findSelection");
        QTRY_COMPARE(f->count(), 2);
        QTest::keyClick(window, Qt::Key_F3);
        item("replaceField")->setProperty("text", "hike($1)");
        capture("find-selection.png");
        click("findReplaceAll");
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->replaced(), 2);
        QCOMPARE(tabs->current()->text(), QString(original).replace(block, QString(block).replace("walk", "hike")));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(tabs->current()->text(), original);
        QTRY_COMPARE(f->count(), 2);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!view->property("finding").toBool());
        QVERIFY(view->property("coding").toBool());
    }

    void findAcrossPages()
    {
        const auto text = QByteArray("marker\n") + QByteArray("another line\n").repeated(2000)
            + QByteArray(180, 'x') + " marker\n";
        open(file("large.py", text));
        click("toggleCode");
        click("find");
        item("searchField")->setProperty("text", "marker");
        QTRY_COMPARE(tabs->finder()->count(), 2);
        QTest::keyClick(window, Qt::Key_F3);
        QTRY_COMPARE(tabs->finder()->current(), 2);
        QTRY_VERIFY(item("lineNumber2002"));
        auto *editor = item("editor0");
        auto *viewport = item("editorScroll");
        QVERIFY(editor && viewport);
        const auto cursorVisible = [&] {
            const auto rect = editor->property("cursorRectangle").toRectF();
            return viewport->boundingRect().contains(editor->mapRectToItem(viewport, rect));
        };
        QTRY_VERIFY(cursorVisible());
        QTest::keyClick(window, Qt::Key_F3);
        QTRY_COMPARE(tabs->finder()->current(), 1);
        QTRY_VERIFY(item("lineNumber1"));
        QTRY_VERIFY(cursorVisible());
        QVERIFY(!tabs->current()->modified());
    }

    void findInScratchPad()
    {
        ScratchPad widget;
        widget.edit("milk, tea, milk");
        QVERIFY(widget.flush());
        click("openScratchPad");
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTRY_VERIFY(item("replaceField"));
        item("searchField")->setProperty("text", "milk");
        QTRY_COMPARE(tabs->finder()->count(), 2);
        item("replaceField")->setProperty("text", "water");
        click("findReplaceAll");
        QTRY_COMPARE(widget.text(), "water, tea, water");
        QTRY_COMPARE(tabs->statistics()->document()["characters"], 17);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(widget.text(), "milk, tea, milk");
        widget.edit("updated elsewhere");
        QVERIFY(widget.flush());
        QTRY_COMPARE(tabs->current()->text(), "updated elsewhere");
        QTRY_COMPARE(tabs->statistics()->document()["words"], 2);
        QTRY_VERIFY(!view->property("finding").toBool());
        QVERIFY(!item("editor0")->property("canUndo").toBool());
    }

    void findInLocalNote()
    {
        QVERIFY(tabs->library()->open());
        const auto note = tabs->library()->create("Menu", "tea / tea / tea");
        QVERIFY(note && tabs->openNote(note->id));
        type("");
        auto *editor = item("editor0");
        QVERIFY(editor);
        QVERIFY(QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 6), Q_ARG(int, 9)));
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTRY_VERIFY(item("searchField"));
        QCOMPARE(item("searchField")->property("text"), "tea");
        QTRY_COMPARE(tabs->finder()->count(), 3);
        click("findSelection");
        QTRY_COMPARE(tabs->finder()->count(), 1);
        item("replaceField")->setProperty("text", "coffee");
        click("findReplaceAll");
        QTRY_COMPARE(tabs->current()->text(), "tea / coffee / tea");
        QTRY_COMPARE(tabs->statistics()->document()["characters"], 18);
        QTRY_VERIFY(!tabs->current()->modified());
        QCOMPARE(tabs->library()->read(note->id)->text, "tea / coffee / tea");
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!tabs->current()->modified());
        QCOMPARE(tabs->library()->read(note->id)->text, note->text);
    }

    void stylesAndFind()
    {
        open(file("Field notes.txt", "Saturday, 20 December\n\nThe first snow settled on the ridge overnight.\n"
             "Take the north trail past the lookout and follow the creek.\n\n"
             "Before leaving\n\n  Pack the field recorder\n  Bring the spare batteries\n  Mark the trail on the map\n"));
        open(file("Packing list.txt", "Water, camera, recorder"));
        type("a");
        click("tab0");
        QTRY_COMPARE(tabs->currentIndex(), 0);
        click("find");
        QTRY_VERIFY(item("searchField"));
        item("searchField")->setProperty("text", "trail");
        QVERIFY(QMetaObject::invokeMethod(view, "find", Q_ARG(QVariant, false)));
        auto *editor = item("editor0");
        QVERIFY(editor);
        QTRY_COMPARE(editor->property("selectedText").toString(), "trail");
        const auto position = editor->property("selectionStart").toInt();
        QTest::keyClick(window, Qt::Key_F3);
        QTRY_VERIFY(editor->property("selectionStart").toInt() > position);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!view->property("finding").toBool());
        click("wrap");
        QCOMPARE(view->property("wordWrap").toBool(), false);
        const QString dir = qEnvironmentVariable("NOTEPADD_CAPTURES");
        for (const QString style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", style == "structured" || style == "simple" ? "light" : "dark");
            QTest::qWait(70);
            const auto image = window->grabWindow();
            QVERIFY(!image.isNull());
            if (!dir.isEmpty())
                QVERIFY(image.save(QDir(dir).filePath(style + ".png")));
            window->resize(420, 340);
            QTest::qWait(30);
            for (const auto *name : {"save", "saveAs", "open", "find", "wrap", "newTab", "preferences", "openScratchPad", "enterWriting"}) {
                auto *button = item(name);
                QVERIFY2(button, name);
                const auto rect = button->mapRectToScene(button->boundingRect());
                QVERIFY2(QRectF({}, window->size()).contains(rect), name);
            }
            capture("appearance-small-" + style + ".png");
            window->resize(890, 536);
        }
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;
    const auto home = temp.path().toUtf8();
    qputenv("HOME", home);
    qputenv("XDG_CONFIG_HOME", home + "/config");
    qputenv("CUPS_SERVER", home + "/cups.sock");
    qputenv("CUPS_ENCRYPTION", "Never");
    qunsetenv("LPDEST");
    qunsetenv("PRINTER");
    qputenv("CUPS_SERVERROOT", home);
    qputenv("ENCHANT_CONFIG_DIR", home + "/config/enchant");
    qputenv("XDG_CACHE_HOME", home + "/cache");
    qputenv("XDG_DATA_HOME", home + "/data");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    registerNotePreviewTypes();
    NotepaddViewTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "notepadd_view_test.moc"
