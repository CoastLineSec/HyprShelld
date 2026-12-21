#pragma once

#include "note_versions.h"

#include <QObject>
#include <QVariantMap>

namespace HyprShelld {
class EditorTabs;

class NoteHistory final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(QVariantMap comparison READ comparison NOTIFY comparisonChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit NoteHistory(EditorTabs &tabs);
    QVariantList entries() const { return entries_; }
    QVariantMap comparison() const { return comparison_; }
    QVariantMap settings() const;
    QString error() const { return error_; }

    Q_INVOKABLE bool loadSettings();
    Q_INVOKABLE bool configure(bool enabled, int days, int mib, int count);
    Q_INVOKABLE bool open();
    Q_INVOKABLE bool select(int index);
    Q_INVOKABLE bool restore();
    Q_INVOKABLE void clear();

signals:
    void entriesChanged();
    void comparisonChanged();
    void settingsChanged();
    void errorChanged();
    void picturesReplaced();

private:
    bool fail(const QString &message);
    bool current() const;
    QString replace(NoteLibrary::Note &note);
    EditorTabs &tabs_;
    std::optional<NoteVersions::Limits> limits_;
    qint64 usage_ = 0;
    QVariantList entries_;
    QVariantMap comparison_;
    QString noteId_, revision_, selection_, error_;
};
} // namespace HyprShelld
