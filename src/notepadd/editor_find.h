#pragma once

#include "find_pattern.h"

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QTextCursor>
#include <QTimer>

#include <memory>

class QTextDocument;

namespace HyprShelld {
class EditorTabs;
class TextDocument;

class EditorFind final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int current READ current NOTIFY changed)
    Q_PROPERTY(int replaced READ replaced NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool replacing READ replacing NOTIFY changed)
    Q_PROPERTY(bool hasScope READ hasScope NOTIFY changed)
    Q_PROPERTY(int highlightLimit READ highlightLimit CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit EditorFind(EditorTabs &tabs);
    ~EditorFind() override;
    int count() const { return matches_.size(); }
    int current() const { return current_ + 1; }
    int replaced() const { return replaced_; }
    bool busy() const { return timer_.isActive() || job_; }
    bool replacing() const { return replacing_; }
    bool hasScope() const { return !start_.isNull(); }
    int highlightLimit() const;
    QString error() const { return error_; }

    Q_INVOKABLE bool open(QObject *source, int left, int right, const QColor &background);
    Q_INVOKABLE void setColor(const QColor &background);
    Q_INVOKABLE void close();
    Q_INVOKABLE void query(const QString &pattern, bool sensitive, bool words, bool regex, bool scoped);
    Q_INVOKABLE void navigate(bool backwards, int left, int right);
    Q_INVOKABLE void replace(const QString &replacement, bool all, int left, int right);
    Q_INVOKABLE void selectionChanged(int left, int right);

signals:
    void changed();
    void selectRange(int start, int end);
    void replacedAll();

private:
    enum class Jump { None, Forward, Backward };
    bool active() const;
    bool sameText() const;
    void cancel();
    void schedule(Jump jump);
    void search();
    void choose(int index);
    void jumpFrom(int offset, Jump jump);
    void apply(const FindPattern::Replacement &result, int index);
    void fail(const QString &reason);

    EditorTabs &tabs_;
    QPointer<TextDocument> note_;
    QPointer<QTextDocument> document_;
    QMetaObject::Connection edited_;
    QTextCursor start_, end_;
    FindPattern::Query query_;
    QList<QPoint> matches_;
    QColor color_;
    QString error_;
    QTimer timer_;
    std::shared_ptr<std::atomic_bool> job_;
    Jump jump_ = Jump::None;
    int current_ = -1, anchor_ = 0, replaced_ = 0;
    bool scoped_ = false, applying_ = false, selecting_ = false, replacing_ = false;
};
} // namespace HyprShelld
