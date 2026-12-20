#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

namespace HyprShelld {

// Each process keeps one working copy. Readers receive only complete revisions.
class ScratchPad : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text NOTIFY textChanged FINAL)
    Q_PROPERTY(bool hasText READ hasText NOTIFY textChanged FINAL)
    Q_PROPERTY(QString revision READ revision NOTIFY revisionChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(bool pending READ pending NOTIFY pendingChanged FINAL)
    Q_PROPERTY(bool conflict READ conflict NOTIFY conflictChanged FINAL)

public:
    explicit ScratchPad(QObject *parent = nullptr);
    ~ScratchPad() override;
    QString text() const { return text_; }
    QString revision() const { return revision_; }
    bool hasText() const { return !text_.isEmpty(); }
    bool pending() const { return pending_; }
    bool conflict() const { return conflict_; }
    QString error() const { return error_; }

    Q_INVOKABLE void edit(const QString &text);
    Q_INVOKABLE bool flush();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool clear(const QString &expectedRevision);
    Q_INVOKABLE void reload();

signals:
    void textChanged();
    void revisionChanged();
    void errorChanged();
    void pendingChanged();
    void conflictChanged();

protected:
    void setError(const QString &message);

private:
    enum class Action { Refresh, Write, Clear, Reload };
    bool sync(Action action);
    void setConflict(bool value);
    void setPending(bool value);

    const QString directory_;
    QFileSystemWatcher watcher_;
    QTimer idle_, deadline_;
    QString text_, revision_, error_;
    bool pending_ = false;
    bool conflict_ = false;
};

} // namespace HyprShelld
