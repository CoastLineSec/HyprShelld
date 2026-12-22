#pragma once

#include "note_library.h"

#include <QJsonObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>

namespace HyprShelld {

class EditorTabs;

class NoteSync final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList collections READ collections NOTIFY collectionsChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)

public:
    explicit NoteSync(EditorTabs &tabs);
    QVariantList collections() const { return collections_; }
    bool busy() const { return busy_; }
    QString status() const;
    QString notice() const { return notice_; }
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE bool select(const QString &key);
    Q_INVOKABLE bool detach(const QString &key, bool remove);
    Q_INVOKABLE bool keepUncertain(const QString &id, const QString &revision);
    Q_INVOKABLE bool publish(const QString &id, const QString &revision);
    Q_INVOKABLE void sync();
    void start();
    void invalidate();
    void complete(quint64 token, const QByteArray &reply);

signals:
    void collectionsChanged();
    void statusChanged();
    void noticeChanged();
    void requested(quint64 token, const QString &account, const QString &generation, const QByteArray &request);

private:
    using Note = NoteLibrary::Note;
    struct Cached { QString id, remote, etag, state, revision; };
    struct Task { QString id, remote, etag, revision; };
    bool loadCollections();
    bool reconcile(const QJsonArray &accounts);
    bool snapshot();
    bool plan(const QJsonArray &notes);
    bool superseded(const Note &note);
    void revisit(const Note &note);
    bool acceptRemote(Note remote, const QByteArray &original = {});
    bool remoteMissing();
    bool store(Note &note, bool create = false, const QByteArray &original = {});
    bool fastmail() const { return fastmail_.contains(collection_); }
    bool advanceFastmail();
    void published(const QJsonObject &response);
    bool keep(Note &note, bool conflict);
    bool erase(const Note &note);
    void dispatch(const QJsonObject &request);
    void nextAccount();
    void advance();
    void schedule();
    void finish(const QString &error = {});
    void warn(const QString &text);
    void changed(const Note &note);
    EditorTabs &tabs_;
    NoteLibrary &library_;
    QVariantList collections_;
    QMap<QString, QString> accounts_, messages_;
    QSet<QString> fastmail_;
    QString publishId_, publishRevision_;
    QList<QString> remaining_;
    QList<Cached> cached_;
    QList<Task> tasks_;
    QTimer idle_, poll_;
    QString collection_, op_, notice_;
    Note sent_;
    Task task_;
    quint64 token_ = 0;
    bool started_ = false, busy_ = false, repeat_ = false;
};

} // namespace HyprShelld
