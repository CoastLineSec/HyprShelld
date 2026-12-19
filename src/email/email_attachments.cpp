#include "email_attachments.h"
#include "attachment_pdf.h"
#include "attachment_calendar.h"
#include "application/mail_event.h"
#include "application/mail_calendar_preferences.h"
#include "application/mail_event_history.h"
#include "application/calendar_app_preference.h"
#include "application/first_party_application_gate.h"
#include "draft_message.h"
#include "local_file.h"
#include "email_attachment.h"
#include "email_thread.h"

#include <QBuffer>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QPainter>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrentRun>
#include <QtEndian>

namespace HyprShelld {
namespace {

using namespace Qt::StringLiterals;
using namespace EmailAttachment;

struct Import {
    QVariantList files;
    QString error;
};

QVariantList copiedFiles(QVariantList files)
{
    for (auto &file : files) {
        auto item = file.toMap();
        item[u"id"_s] = QUuid::createUuid().toString(QUuid::WithoutBraces);
        file = item;
    }
    return files;
}

QUrl suggestedDestination(const QString &name)
{
    QDir folder(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    if (!folder.isAbsolute() || !folder.exists())
        folder = QDir::home();
    return QUrl::fromLocalFile(folder.filePath(name));
}

Import readFiles(const QList<QUrl> &urls, qint64 used)
{
    QVariantList files;
    for (const auto &url : urls) {
        const auto name = url.fileName();
        if (!validName(name))
            return {{}, EmailAttachments::tr("Choose local files with valid names.")};
        const qint64 remaining = maxTotalBytes - used;
        const auto file = readLocalMailFile(url, qMin<qint64>(maxFileBytes, remaining),
            remaining < maxFileBytes ? EmailAttachments::tr("The combined size would exceed 25 MiB.")
                                     : EmailAttachments::tr("Each file must be 10 MiB or smaller."));
        if (!file.error.isEmpty())
            return {{}, file.error};
        used += file.bytes.size();
        files.append(QVariantMap{{u"id"_s, QUuid::createUuid().toString(QUuid::WithoutBraces)},
                                 {u"name"_s, name}, {u"data"_s, file.bytes}});
    }
    return {files, {}};
}

QByteArray previewImageFormat(const QByteArray &data)
{
    if (data.startsWith("\x89PNG\r\n\x1a\n"))
        return "png";
    if (data.startsWith("\xff\xd8\xff"))
        return "jpeg";
    if (data.size() >= 12 && data.startsWith("RIFF") && data.sliced(8, 4) == "WEBP")
        return "webp";
    return {};
}

bool desktopLauncher(QByteArrayView header)
{
    if (!header.contains("[Desktop Entry]"))
        return false;
    if (header.startsWith("\xef\xbb\xbf"))
        header = header.sliced(3);
    bool inEntry = false;
    for (const auto &row : header.toByteArray().split('\n')) {
        const auto line = row.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        if (!inEntry) {
            if (line != "[Desktop Entry]")
                return false;
            inEntry = true;
        } else if (line.startsWith('[')) {
            break;
        } else if (line.startsWith("Exec=") || line == "Type=Application" || line == "Type=Link") {
            return true;
        }
    }
    return false;
}

// Display hints only. Inspect a bounded prefix without running a decoder or
// relying on the provider's MIME label. Unknown formats are left unclassified.
QString attachmentWarning(QStringView name, const QByteArray &data)
{
    if (data.isEmpty())
        return {};
    const auto header = QByteArrayView(data).left(8192);
    if (header.startsWith("\x7f" "ELF"))
        return EmailAttachments::tr("This appears to contain executable code.");
    if (header.startsWith("MZ") && header.size() >= 64) {
        const auto offset = qFromLittleEndian<quint32>(header.data() + 60);
        if (offset >= 64 && offset <= header.size() - 4 && header.sliced(offset, 4) == QByteArrayView("PE\0\0", 4))
            return EmailAttachments::tr("This appears to contain executable code.");
    }
    if (header.startsWith("#!")) {
        const auto first = header.left(256);
        const auto newline = first.indexOf('\n');
        const auto line = newline < 0 ? first : first.left(newline);
        if (line.sliced(2).trimmed().startsWith('/'))
            return EmailAttachments::tr("This looks like a script. It could run commands.");
    }
    if (desktopLauncher(header))
        return EmailAttachments::tr("This looks like a desktop launcher. It could start an app.");

    const auto dot = name.lastIndexOf(u'.');
    if (dot < 0)
        return {};
    const auto suffix = name.sliced(dot + 1).trimmed().toString().toLower();
    const auto image = previewImageFormat(data);
    const bool gif = header.startsWith("GIF87a") || header.startsWith("GIF89a");
    if ((suffix == u"pdf" && !header.left(1024).contains("%PDF-"))
        || (suffix == u"png" && image != "png")
        || ((suffix == u"jpg" || suffix == u"jpeg") && image != "jpeg")
        || (suffix == u"webp" && image != "webp") || (suffix == u"gif" && !gif)
        || ((suffix == u"txt" || suffix == u"ics") && (!image.isEmpty() || gif || header.startsWith("%PDF-"))))
        return EmailAttachments::tr("The file header does not match the filename.");
    return {};
}

QVariantMap makePreview(QByteArray data, int page)
{
    if (data.startsWith("%PDF-"))
        return attachmentPdfPreview(data, page);

    // Only decode supported raster formats. A preview never resolves links,
    // opens an external viewer or uses a path from the original file.
    const auto format = previewImageFormat(data);
    if (!format.isEmpty()) {
        QBuffer input(&data);
        input.open(QIODevice::ReadOnly);
        QImageReader reader(&input, format);
        reader.setAutoDetectImageFormat(false);
        reader.setAutoTransform(true);
        const auto size = reader.size();
        if (size.isEmpty() || size.width() > 16384 || size.height() > 16384
            || qint64(size.width()) * size.height() > 24'000'000)
            return {};
        const QSize bounds(1024, 768);
        if (size.width() > bounds.width() || size.height() > bounds.height())
            reader.setScaledSize(size.scaled(bounds, Qt::KeepAspectRatio));
        const QImage image = reader.read();
        if (image.isNull())
            return {};
        // Re-encode only pixels, without passing original image metadata to QML.
        const auto frameSize = image.width() > bounds.width() || image.height() > bounds.height()
            ? image.size().scaled(bounds, Qt::KeepAspectRatio) : image.size();
        if (frameSize.isEmpty())
            return {};
        QImage frame(frameSize, QImage::Format_ARGB32_Premultiplied);
        frame.fill(Qt::transparent);
        QPainter painter(&frame);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(frame.rect(), image);
        painter.end();
        QBuffer output;
        if (output.open(QIODevice::WriteOnly) && frame.save(&output, "PNG"))
            return {{u"image"_s, u"data:image/png;base64,"_s + QString::fromLatin1(output.data().toBase64())}};
        return {};
    }

    if (auto invitation = calendarPreview(data); !invitation.isEmpty()) {
        invitation.insert(u"response"_s, calendarReplyOptions(data));
        auto draft = calendarMailDraft(data);
        if (draft.isEmpty()) {
            const auto settings = mailCalendarPreferences();
            if (settings.value(u"detect"_s).toBool() && settings.value(u"changes"_s).toBool())
                draft = calendarMailChange(data);
        }
        if (validMailEvent(draft)) {
            const bool external = !calendardIsDefault();
            if (!external || !draft.contains(u"action"_s)) {
                invitation.insert(u"proposal"_s, draft);
                invitation.insert(u"external"_s, external);
                invitation.insert(u"action"_s, draft.value(u"action"_s).toString());
            }
        }
        return invitation;
    }

    const bool contact = contactEnvelope(data);
    constexpr qsizetype maxPreview = 16 * 1024;
    const bool truncated = data.size() > maxPreview;
    if (truncated) {
        qsizetype length = maxPreview;
        while (length > maxPreview - 3 && (data.at(length) & 0xc0) == 0x80)
            --length;
        data.truncate(length);
    }
    if (data.isEmpty() || !data.isValidUtf8())
        return {};
    const QString text = QString::fromUtf8(data);
    for (QChar ch : text) {
        if (ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\r' && ch != u'\t')
            return {};
    }
    QVariantMap preview{{u"text"_s, text}, {u"truncated"_s, truncated}};
    if (contact)
        preview.insert(u"kind"_s, u"vcard"_s);
    return preview;
}

} // namespace

EmailAttachments::EmailAttachments(QObject *parent) : QObject(parent) {}

int EmailAttachments::fileLimit() const { return maxFiles; }
int EmailAttachments::byteLimit() const { return maxFileBytes; }
int EmailAttachments::totalLimit() const { return maxTotalBytes; }

qint64 EmailAttachments::totalBytes() const
{
    qint64 result = 0;
    for (const auto &file : files_)
        result += file.toMap().value(u"data"_s).toByteArray().size();
    return result;
}

QVariantList EmailAttachments::items() const
{
    QVariantList result;
    for (const auto &file : files_) {
        auto item = file.toMap();
        const auto data = item.take(u"data"_s).toByteArray();
        item.insert(u"size"_s, qint64(data.size()));
        const auto warning = attachmentWarning(item.value(u"name"_s).toString(), data);
        if (!warning.isEmpty())
            item.insert(u"warning"_s, warning);
        result.append(item);
    }
    return result;
}

bool EmailAttachments::appendReceived(const QString &scope, const QString &messageId, const QVariantMap &file)
{
    if (importing_ || exporting_ || (!files_.isEmpty() && (scope_ != scope || draftId_ != messageId)))
        return false;
    auto files = files_;
    files.append(file);
    return restore(scope, messageId, files);
}

std::optional<QVariantList> EmailAttachments::selectedCopies(const QString &scope, const QString &messageId,
                                                              const QStringList &ids) const
{
    if (scope != scope_ || messageId != draftId_ || ids.size() > files_.size())
        return std::nullopt;
    QVariantList selected;
    for (const auto &file : files_) {
        if (ids.contains(file.toMap().value(u"id"_s).toString()))
            selected.append(file);
    }
    if (selected.size() != ids.size())
        return std::nullopt;
    return copiedFiles(selected);
}

bool EmailAttachments::restore(const QString &scope, const QString &draftId, const QVariantList &files,
                               const QVariantMap &thread)
{
    if (!thread.isEmpty() && !EmailThread::validFields(thread))
        return false;
    if (scope.isEmpty() || draftId.isEmpty() || files.size() > maxFiles)
        return false;
    QSet<QString> ids;
    qint64 total = 0;
    for (const auto &file : files) {
        const auto item = file.toMap();
        const auto id = item.value(u"id"_s);
        const auto name = item.value(u"name"_s);
        const auto data = item.value(u"data"_s);
        const auto uuid = QUuid::fromString(id.toString());
        if (item.size() != 3 || id.metaType().id() != QMetaType::QString || uuid.isNull()
            || uuid.toString(QUuid::WithoutBraces) != id.toString() || ids.contains(id.toString())
            || name.metaType().id() != QMetaType::QString || !validName(name.toString())
            || data.metaType().id() != QMetaType::QByteArray || data.toByteArray().size() > maxFileBytes)
            return false;
        total += data.toByteArray().size();
        if (total > maxTotalBytes)
            return false;
        ids.insert(id.toString());
    }
    ++generation_;
    calendarDate_.clear();
    calendarDraft_.clear();
    calendarId_.clear();
    importing_ = false;
    scope_ = scope;
    draftId_ = draftId;
    files_ = files;
    thread_ = thread;
    retained_ = std::move(ids);
    resetExport();
    error_.clear();
    emit changed();
    return true;
}

std::optional<QVariantList> EmailAttachments::forSave(const QString &scope, const QString &draftId) const
{
    if (scope.isEmpty() || scope != scope_ || draftId != draftId_)
        return std::nullopt;
    QVariantList result;
    for (const auto &file : files_) {
        const auto id = file.toMap().value(u"id"_s).toString();
        if (retained_.contains(id))
            result.append(QVariantMap{{u"id"_s, id}});
        else
            result.append(file);
    }
    return result;
}

std::optional<QVariantList> EmailAttachments::forCopy(const QString &scope, const QString &draftId) const
{
    if (scope.isEmpty() || scope != scope_ || draftId != draftId_ || importing_ || exporting_)
        return std::nullopt;
    // Retained IDs are only meaningful in the source draft.
    return copiedFiles(files_);
}

void EmailAttachments::saved(const QString &scope, const QString &draftId, const QVariantList &files)
{
    if (scope != scope_ || draftId != draftId_)
        return;
    retained_.clear();
    for (const auto &file : files)
        retained_.insert(file.toMap().value(u"id"_s).toString());
}

void EmailAttachments::clear()
{
    ++generation_;
    calendarDate_.clear();
    calendarDraft_.clear();
    calendarId_.clear();
    importing_ = false;
    scope_.clear();
    draftId_.clear();
    retained_.clear();
    files_.clear();
    thread_.clear();
    resetExport();
    error_.clear();
    emit changed();
}

void EmailAttachments::begin(const QString &scope, const QString &draftId)
{
    restore(scope, draftId, {});
}

bool EmailAttachments::attachContact(const QString &scope, const QString &draftId, const QByteArray &bytes)
{
    if (scope.isEmpty() || draftId.isEmpty() || scope_ != scope || draftId_ != draftId
        || importing_ || exporting_ || !files_.isEmpty() || bytes.size() > 64 * 1024 || !contactEnvelope(bytes))
        return false;
    files_.append(QVariantMap{{u"id"_s, QUuid::createUuid().toString(QUuid::WithoutBraces)},
                              {u"name"_s, u"contact.vcf"_s}, {u"data"_s, bytes}});
    emit changed();
    emit edited();
    return true;
}

void EmailAttachments::copyTo(const QString &draftId)
{
    resetExport();
    ++generation_;
    calendarDate_.clear();
    calendarDraft_.clear();
    calendarId_.clear();
    importing_ = false;
    draftId_ = draftId;
    retained_.clear();
    files_ = copiedFiles(files_);
    emit changed();
}

void EmailAttachments::addFiles(const QList<QUrl> &urls)
{
    if (scope_.isEmpty() || importing_ || exporting_ || urls.isEmpty())
        return;
    resetExport();
    if (urls.size() > maxFiles - files_.size()) {
        error_ = tr("A draft can have up to 10 files.");
        emit changed();
        return;
    }

    error_.clear();
    importing_ = true;
    const auto generation = generation_;
    auto *job = new QFutureWatcher<Import>(this);
    connect(job, &QFutureWatcher<Import>::finished, this, [this, job, generation] {
        job->deleteLater();
        if (generation != generation_)
            return;
        const auto result = job->result();
        importing_ = false;
        error_ = result.error;
        if (error_.isEmpty())
            files_.append(result.files);
        emit changed();
        if (error_.isEmpty())
            emit edited();
    });
    job->setFuture(QtConcurrent::run(readFiles, urls, totalBytes()));
    emit changed();
}

void EmailAttachments::cancelImport()
{
    ++generation_;
    calendarDate_.clear();
    calendarDraft_.clear();
    calendarId_.clear();
    importing_ = false;
    emit changed();
}

void EmailAttachments::remove(const QString &id)
{
    if (importing_ || exporting_)
        return;
    for (qsizetype i = 0; i < files_.size(); ++i) {
        if (files_.at(i).toMap().value(u"id"_s).toString() != id)
            continue;
        ++generation_;
        files_.removeAt(i);
        resetExport();
        error_.clear();
        emit changed();
        emit edited();
        return;
    }
}

void EmailAttachments::preview(const QString &id, int page)
{
    const auto request = ++previewRequest_;
    contactId_.clear();
    calendarDate_.clear();
    calendarDraft_.clear();
    calendarId_.clear();
    calendarError_.clear();
    emit calendarChanged();
    for (const auto &file : files_) {
        const auto item = file.toMap();
        if (item.value(u"id"_s).toString() != id)
            continue;
        auto *job = new QFutureWatcher<QVariantMap>(this);
        const auto generation = generation_;
        connect(job, &QFutureWatcher<QVariantMap>::finished, this, [this, job, generation, request, id] {
            job->deleteLater();
            if (generation != generation_ || request != previewRequest_)
                return;
            auto content = job->result();
            if (content.value(u"kind"_s) == u"calendar"_s) {
                calendarGeneration_ = generation;
                calendarDate_ = content.value(u"date"_s).toString();
                calendarDraft_ = content.take(u"proposal"_s).toMap();
                calendarExternal_ = content.value(u"external"_s).toBool();
                calendarId_ = id;
                const auto options = content.take(u"response"_s).toMap();
                if (!options.isEmpty() && replyIdentities_)
                    content.insert(u"replyIdentities"_s, replyIdentities_(draftId_, options));
                refreshCalendarStatus();
                content.insert(u"canAdd"_s, !calendarDraft_.isEmpty());
                content.insert(u"estimatedEnd"_s, calendarDraft_.value(u"estimatedEnd"_s).toBool());
            }
            if (content.value(u"kind"_s) == u"vcard"_s) {
                contactId_ = id;
                contactGeneration_ = generation;
            }
            emit previewReady(id, content);
        });
        job->setFuture(QtConcurrent::run(makePreview, item.value(u"data"_s).toByteArray(), page));
        return;
    }
}

bool EmailAttachments::reviewContact(const QString &id, QObject *contactBook)
{
    // Keep the original bytes out of the preview model and bind the action
    // to the exact attachment that passed this generation's preview checks.
    if (!contactBook || id.isEmpty() || id != contactId_ || generation_ != contactGeneration_ || exporting_)
        return false;
    for (const auto &file : files_) {
        const auto item = file.toMap();
        if (item.value(u"id"_s) != id)
            continue;
        const auto bytes = item.value(u"data"_s).toByteArray();
        bool queued = false;
        if (!QMetaObject::invokeMethod(contactBook, "importCard", Qt::DirectConnection,
                Q_RETURN_ARG(bool, queued), Q_ARG(QByteArray, bytes)) || !queued)
            return false;
        contactId_.clear();
        return true;
    }
    return false;
}

void EmailAttachments::openCalendarDay()
{
    // Bind the handoff to the date parsed for this exact preview. The UI
    // cannot supply an alternate destination or pass attachment contents.
    if (calendarBusy_ || calendarGeneration_ != generation_ || !isCalendardDate(calendarDate_))
        return;
    openCalendar({}, false);
}

QByteArray EmailAttachments::invitationBytes(const QString &scope, const QString &messageId, const QString &id) const
{
    if (id.isEmpty() || id != calendarId_ || calendarGeneration_ != generation_
        || messageId != draftId_ || scope != scope_ || exporting_ || importing_)
        return {};
    for (const auto &entry : files_) {
        const auto item = entry.toMap();
        if (item.value(u"id"_s) == id)
            return item.value(u"data"_s).toByteArray();
    }
    return {};
}

void EmailAttachments::addCalendarEvent(const QString &id)
{
    if (calendarBusy_ || exporting_ || calendarGeneration_ != generation_ || id != calendarId_ || calendarDraft_.isEmpty())
        return;
    const auto event = bindCalendar_ ? bindCalendar_(calendarDraft_, draftId_, calendarExternal_) : QVariantMap{};
    if (event.isEmpty()) {
        calendarError_ = tr("Reopen the original message to review this event.");
        emit calendarChanged();
        return;
    }
    openCalendar(event, calendarExternal_);
}

void EmailAttachments::refreshCalendarStatus()
{
    eventAdded_ = !calendarExternal_ && savedMailEvent(calendarDraft_.value(u"mailKey"_s).toString());
    emit calendarChanged();
}

void EmailAttachments::openCalendar(const QVariantMap &draft, bool external)
{
    calendarBusy_ = true;
    calendarError_.clear();
    const auto date = calendarDate_;
    auto *job = new QFutureWatcher<QString>(this);
    connect(job, &QFutureWatcher<QString>::finished, this,
            [this, job, generation = generation_, request = previewRequest_] {
        job->deleteLater();
        calendarBusy_ = false;
        if (generation == generation_ && request == previewRequest_)
            calendarError_ = job->result();
        emit calendarChanged();
    });
    job->setFuture(QtConcurrent::run([date, draft, external] {
        if (!draft.isEmpty())
            return reviewMailEvent(QDBusConnection::sessionBus(), draft, external);
        QString error;
        if (!launchCalendardDate(QDBusConnection::sessionBus(), date, error) && error.isEmpty())
            return tr("Could not open Calendard. You can still save the invitation.");
        return error;
    }));
    emit calendarChanged();
}

QUrl EmailAttachments::suggestedFile(const QString &id) const
{
    for (const auto &file : files_) {
        const auto item = file.toMap();
        if (item.value(u"id"_s).toString() != id)
            continue;
        return suggestedDestination(item.value(u"name"_s).toString());
    }
    return {};
}

QUrl EmailAttachments::suggestedMessage(const QString &subject) const
{
    // Keep the suggested name visible and local, even for a path-like subject.
    auto stem = subject.simplified();
    stem.replace(QRegularExpression(uR"([<>:"/\\|?*\p{Cc}\p{Cf}])"_s), u"_"_s);
    if (stem.endsWith(u".eml", Qt::CaseInsensitive))
        stem.chop(4);
    stem.remove(QRegularExpression(uR"(^[. ]+|[. ]+$)"_s));
    while (stem.toUtf8().size() > 251)
        stem.chop(stem.back().isLowSurrogate() ? 2 : 1);
    if (!validName(stem))
        stem = tr("Draft");
    return suggestedDestination(stem + u".eml"_s);
}

void EmailAttachments::saveFile(const QString &id, const QUrl &destination)
{
    for (const auto &file : files_) {
        if (file.toMap().value(u"id"_s).toString() == id) {
            startExport({file}, destination, false);
            return;
        }
    }
}

void EmailAttachments::saveAll(const QUrl &folder)
{
    startExport(files_, folder, true);
}

void EmailAttachments::saveMessage(const QString &scope, const QString &draftId,
                                   const QVariantMap &fields, const QUrl &destination)
{
    if (importing_ || exporting_)
        return;
    if (scope.isEmpty() || scope != scope_ || draftId != draftId_) {
        finishExport(tr("Draft access changed. Reopen the draft before exporting."), true);
        return;
    }
    auto message = fields;
    if (message.size() != 4 + int(message.contains(u"formatting"_s))
        || message.contains(u"inReplyTo"_s) || message.contains(u"references"_s))
        return;
    message.insert(thread_);
    startExport(files_, destination, false, message);
}

void EmailAttachments::startExport(const QVariantList &files, const QUrl &destination, bool folder,
                                   const std::optional<QVariantMap> &message)
{
    if (scope_.isEmpty() || importing_ || exporting_ || (!message && files.isEmpty()))
        return;
    const auto request = ++exportRequest_;
    showing_ = false;
    saved_ = {};
    exporting_ = true;
    messageExport_ = message.has_value();
    exportFailed_ = false;
    exportStatus_ = messageExport_ ? tr("Preparing .eml file…") : tr("Checking destination…");
    auto *job = new QFutureWatcher<AttachmentExport>(this);
    connect(job, &QFutureWatcher<AttachmentExport>::finished, this, [this, job, request] {
        job->deleteLater();
        if (request != exportRequest_)
            return;
        plan_ = job->result();
        if (!plan_->error().isEmpty()) {
            finishExport(plan_->error(), true);
            return;
        }
        const auto names = plan_->conflicts();
        if (names.isEmpty()) {
            resolveConflict(false);
            return;
        }
        exportStatus_.clear();
        emit exportChanged();
        emit confirmExport(names, plan_->canReplace());
    });
    job->setFuture(QtConcurrent::run([files, destination, folder, message] {
        if (!message)
            return AttachmentExport::plan(files, destination, folder);
        const auto bytes = DraftMessage::encode(*message, files);
        return AttachmentExport::planMessage(bytes.value_or(QByteArray{}), destination);
    }));
    emit exportChanged();
}

void EmailAttachments::resolveConflict(bool replace)
{
    if (!plan_ || (replace && !plan_->canReplace()))
        return;
    const auto request = exportRequest_;
    const auto choice = replace ? AttachmentExport::Choice::Replace : AttachmentExport::Choice::KeepBoth;
    const auto plan = std::move(*plan_);
    plan_.reset();
    writing_ = true;
    exportStatus_ = messageExport_ ? tr("Saving .eml file…") : tr("Saving attachments…");
    using Result = AttachmentExport::Result;
    auto *job = new QFutureWatcher<Result>(this);
    connect(job, &QFutureWatcher<Result>::finished, this, [this, job, request] {
        job->deleteLater();
        if (request != exportRequest_)
            return;
        const auto result = job->result();
        QString status;
        if (messageExport_ && result.saved) {
            status = result.renamed ? tr("Saved a numbered .eml copy.") : tr("Saved the .eml file.");
        } else if (result.saved) {
            status = result.saved == 1 ? tr("Saved 1 file.") : tr("Saved %1 files.").arg(result.saved);
            if (result.renamed)
                status += u" "_s + tr("Renamed %1 to avoid duplicates.").arg(result.renamed);
        }
        if (!result.error.isEmpty())
            status = status.isEmpty() ? result.error : status + u" "_s + result.error;
        finishExport(status, !result.error.isEmpty(), result);
    });
    job->setFuture(QtConcurrent::run([plan, choice] { return plan.write(choice); }));
    emit exportChanged();
}

void EmailAttachments::finishExport(const QString &status, bool failed, const AttachmentExport::Result &saved)
{
    ++exportRequest_;
    saved_ = saved;
    showing_ = false;
    plan_.reset();
    exporting_ = false;
    writing_ = false;
    exportFailed_ = failed;
    exportStatus_ = status;
    emit exportChanged();
}

void EmailAttachments::showInFolder()
{
    if (!canShowInFolder() || scope_.isEmpty())
        return;
    showing_ = true;
    const auto request = exportRequest_;
    using Target = std::pair<QStringList, QString>;
    auto *job = new QFutureWatcher<Target>(this);
    connect(job, &QFutureWatcher<Target>::finished, this, [this, job, request] {
        job->deleteLater();
        if (request != exportRequest_)
            return;
        const auto [uris, owner] = job->result();
        if (uris.isEmpty()) {
            finishExport(tr("Saved files moved or changed. Check the destination folder."), true);
            return;
        }
        const auto complete = [this, request](bool ok) {
            if (request != exportRequest_)
                return;
            if (!ok) {
                finishExport(tr("Files saved. Couldn’t show the destination folder."), true);
                return;
            }
            showing_ = false;
            emit exportChanged();
        };
        if (owner.isEmpty()) {
            // No running FileManager1. Open only the containing folder in the
            // desktop default, never hand an attachment to a file handler.
            const auto folder = QFileInfo(QUrl(uris.first()).toLocalFile()).absolutePath();
            complete(QDesktopServices::openUrl(QUrl::fromLocalFile(folder)));
            return;
        }
        auto message = QDBusMessage::createMethodCall(owner, u"/org/freedesktop/FileManager1"_s,
            u"org.freedesktop.FileManager1"_s, u"ShowItems"_s);
        message << uris << QString{};
        auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 3000), this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [call, complete] {
            call->deleteLater();
            complete(!call->isError());
        });
    });
    job->setFuture(QtConcurrent::run([saved = saved_] {
        const auto *bus = QDBusConnection::sessionBus().interface();
        const auto owner = bus ? bus->serviceOwner(u"org.freedesktop.FileManager1"_s).value() : QString{};
        return Target{saved.savedUris(), owner};
    }));
    emit exportChanged();
}

void EmailAttachments::resetExport()
{
    if (exporting_ || !exportStatus_.isEmpty())
        finishExport();
}

void EmailAttachments::cancelExport()
{
    // Once committed to a write, report its real outcome, even on account pause.
    if (!writing_)
        resetExport();
}

} // namespace HyprShelld
