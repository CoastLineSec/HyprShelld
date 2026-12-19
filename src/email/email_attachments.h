#pragma once

#include "attachment_export.h"

#include <QObject>
#include <QSet>
#include <QUrl>
#include <QVariantList>

#include <functional>
#include <optional>

namespace HyprShelld {

// One editor's private file copies. Only display metadata and bounded previews
// cross into QML. The engine owns persistent copies and revision checks.
class EmailAttachments final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(bool importing READ importing NOTIFY changed)
    Q_PROPERTY(bool canShowInFolder READ canShowInFolder NOTIFY exportChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportChanged)
    Q_PROPERTY(bool calendarBusy READ calendarBusy NOTIFY calendarChanged)
    Q_PROPERTY(QString calendarError READ calendarError NOTIFY calendarChanged)
    Q_PROPERTY(QString exportStatus READ exportStatus NOTIFY exportChanged)
    Q_PROPERTY(bool exportFailed READ exportFailed NOTIFY exportChanged)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(qint64 totalBytes READ totalBytes NOTIFY changed)
    Q_PROPERTY(int fileLimit READ fileLimit CONSTANT)
    Q_PROPERTY(int byteLimit READ byteLimit CONSTANT)
    Q_PROPERTY(int totalLimit READ totalLimit CONSTANT)

public:
    explicit EmailAttachments(QObject *parent = nullptr);
    [[nodiscard]] QVariantList items() const;
    [[nodiscard]] qint64 totalBytes() const;
    [[nodiscard]] int fileLimit() const;
    [[nodiscard]] int byteLimit() const;
    [[nodiscard]] int totalLimit() const;
    [[nodiscard]] bool importing() const { return importing_; }
    [[nodiscard]] bool canShowInFolder() const { return saved_.canReveal() && !showing_; }
    [[nodiscard]] bool exporting() const { return exporting_; }
    [[nodiscard]] QString exportStatus() const { return exportStatus_; }
    [[nodiscard]] bool exportFailed() const { return exportFailed_; }
    [[nodiscard]] QString error() const { return error_; }

    bool appendReceived(const QString &scope, const QString &messageId, const QVariantMap &file);
    bool restore(const QString &scope, const QString &draftId, const QVariantList &files,
                 const QVariantMap &thread = {});
    [[nodiscard]] QVariantMap thread() const { return thread_; }
    [[nodiscard]] std::optional<QVariantList> selectedCopies(const QString &scope, const QString &messageId,
                                                             const QStringList &ids) const;
    [[nodiscard]] std::optional<QVariantList> forSave(const QString &scope, const QString &draftId) const;
    [[nodiscard]] std::optional<QVariantList> forCopy(const QString &scope, const QString &draftId) const;
    void saved(const QString &scope, const QString &draftId, const QVariantList &files);

    Q_INVOKABLE void clear();
    Q_INVOKABLE void begin(const QString &scope, const QString &draftId);
    Q_INVOKABLE bool attachContact(const QString &scope, const QString &draftId, const QByteArray &bytes);
    Q_INVOKABLE bool reviewContact(const QString &id, QObject *contactBook);
    Q_INVOKABLE void copyTo(const QString &draftId);
    Q_INVOKABLE void addFiles(const QList<QUrl> &urls);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void cancelImport();
    Q_INVOKABLE void preview(const QString &id, int page = 0);
    [[nodiscard]] bool calendarBusy() const { return calendarBusy_; }
    [[nodiscard]] QString calendarError() const { return calendarError_; }
    Q_INVOKABLE void openCalendarDay();
    using ReplyIdentities = std::function<QVariantList(const QString &, const QVariantMap &)>;
    void setReplyIdentities(ReplyIdentities lookup) { replyIdentities_ = std::move(lookup); }
    QByteArray invitationBytes(const QString &scope, const QString &messageId, const QString &id) const;
    using CalendarBinding = std::function<QVariantMap(const QVariantMap &, const QString &, bool)>;
    void setCalendarBinding(CalendarBinding bind) { bindCalendar_ = std::move(bind); }
    Q_PROPERTY(bool eventAdded READ eventAdded NOTIFY calendarChanged)
    bool eventAdded() const { return eventAdded_; }
    void refreshCalendarStatus();
    Q_INVOKABLE void addCalendarEvent(const QString &id);
    Q_INVOKABLE QUrl suggestedFile(const QString &id) const;
    Q_INVOKABLE QUrl suggestedMessage(const QString &subject) const;
    Q_INVOKABLE void saveFile(const QString &id, const QUrl &destination);
    Q_INVOKABLE void saveAll(const QUrl &folder);
    Q_INVOKABLE void saveMessage(const QString &scope, const QString &draftId,
                                 const QVariantMap &fields, const QUrl &destination);
    Q_INVOKABLE void resolveConflict(bool replace);
    Q_INVOKABLE void cancelExport();
    Q_INVOKABLE void showInFolder();

signals:
    void changed();
    void edited();
    void previewReady(const QString &id, const QVariantMap &content);
    void exportChanged();
    void calendarChanged();
    void confirmExport(const QStringList &names, bool canReplace);

private:
    void startExport(const QVariantList &files, const QUrl &destination, bool folder,
                     const std::optional<QVariantMap> &message = std::nullopt);
    void finishExport(const QString &status = {}, bool failed = false,
                      const AttachmentExport::Result &saved = {});
    void resetExport();

    QString scope_;
    QString draftId_;
    QVariantList files_;
    QVariantMap thread_;
    QSet<QString> retained_;
    QString error_;
    bool importing_ = false;
    quint64 generation_ = 0;
    quint64 previewRequest_ = 0;
    QString contactId_;
    quint64 contactGeneration_ = 0;
    quint64 calendarGeneration_ = 0;
    void openCalendar(const QVariantMap &draft, bool external);
    QString calendarDate_;
    ReplyIdentities replyIdentities_;
    CalendarBinding bindCalendar_;
    bool eventAdded_ = false;
    QString calendarId_;
    QVariantMap calendarDraft_;
    bool calendarExternal_ = false;
    QString calendarError_;
    bool calendarBusy_ = false;
    quint64 exportRequest_ = 0;
    std::optional<AttachmentExport> plan_;
    AttachmentExport::Result saved_;
    bool showing_ = false;
    bool exporting_ = false;
    bool messageExport_ = false;
    bool writing_ = false;
    bool exportFailed_ = false;
    QString exportStatus_;
};

} // namespace HyprShelld
