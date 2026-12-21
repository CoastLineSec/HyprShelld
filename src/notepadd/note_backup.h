#pragma once

#include "note_backup_archive.h"

#include <QObject>
#include <QSet>

#include <functional>

namespace HyprShelld {
class EditorTabs;

class NoteBackup final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool reviewing READ reviewing NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString filename READ filename NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QStringList emptyFolders READ emptyFolders NOTIFY changed)

public:
    explicit NoteBackup(EditorTabs &tabs);
    bool busy() const { return busy_; }
    bool reviewing() const { return preview_.has_value(); }
    QString error() const { return error_; }
    QString filename() const { return filename_; }
    QString message() const { return message_; }
    QVariantList entries() const { return preview_ ? preview_->entries : QVariantList{}; }
    QStringList emptyFolders() const { return preview_ ? preview_->emptyFolders : QStringList{}; }
    Q_INVOKABLE bool save(const QUrl &folder);
    Q_INVOKABLE bool inspect(const QUrl &file);
    Q_INVOKABLE bool restore(const QStringList &ids, bool includeEmptyFolders);
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    struct Preview {
        NoteBackupArchive::Backup data;
        QVariantList entries;
        QStringList emptyFolders;
    };
    struct Result {
        QString error, filename, message;
        std::optional<Preview> preview;
        bool restored = false;
    };
    bool start(std::function<Result()> operation);
    bool fail(const QString &error);
    static Result exportNotes(const QUrl &folder);
    static Result inspectFile(const QUrl &file);
    static Result recover(const Preview &preview, const QSet<QString> &ids, bool includeEmptyFolders);
    static QString validate(const NoteBackupArchive::Backup &backup);

    EditorTabs &tabs_;
    bool busy_ = false;
    QString error_, filename_, message_;
    std::optional<Preview> preview_;
};
} // namespace HyprShelld
