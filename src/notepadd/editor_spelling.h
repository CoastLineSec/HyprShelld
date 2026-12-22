#pragma once

#include "draft_store.h"

#include <QColor>
#include <QHash>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QSet>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <memory>

class QTextDocument;

namespace HyprShelld {
class EditorTabs;
class TextDocument;

class EditorSpelling final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(bool codeMode READ codeMode NOTIFY changed)
    Q_PROPERTY(QString language READ language NOTIFY changed)
    Q_PROPERTY(QStringList languages READ languages NOTIFY changed)
    Q_PROPERTY(QString automaticLanguage READ automaticLanguage NOTIFY changed)
    Q_PROPERTY(QString dictionary READ dictionary NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    Q_PROPERTY(bool truncated READ truncated NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int ignored READ ignored NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString word READ word NOTIFY changed)
    Q_PROPERTY(bool suggesting READ suggesting NOTIFY changed)
    Q_PROPERTY(QStringList suggestions READ suggestions NOTIFY changed)

public:
    explicit EditorSpelling(EditorTabs &tabs);
    ~EditorSpelling() override;
    bool enabled() const { return prefs_.enabled; }
    bool codeMode() const { return prefs_.codeMode; }
    QString language() const { return prefs_.language; }
    QStringList languages() const { return languages_; }
    QString automaticLanguage() const { return automatic_; }
    QString dictionary() const { return dictionary_; }
    bool ready() const { return ready_; }
    bool checking() const { return timer_.isActive() || job_; }
    bool truncated() const { return truncated_; }
    int count() const { return ranges_.size(); }
    int ignored() const;
    QString error() const { return error_; }
    QString word() const { return word_; }
    bool suggesting() const { return suggesting_; }
    QStringList suggestions() const { return suggestions_; }
    bool formatting() const { return formatting_; }

    void load(const SpellingPreferences &prefs);
    Q_INVOKABLE bool configure(bool enabled, bool codeMode, const QString &language);
    Q_INVOKABLE void attach(QObject *source, bool coding, const QColor &color);
    Q_INVOKABLE bool inspect(int position);
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void correct(const QString &replacement);
    Q_INVOKABLE void ignore();
    Q_INVOKABLE void resetIgnored();
    Q_INVOKABLE void add();
    Q_INVOKABLE void clearError();

signals:
    void changed();
    void corrected(int position);

private:
    struct Worker;
    void detach();
    void selectLanguage();
    void invalidate();
    void paint();
    void check();
    bool validTarget() const;
    void fail(const QString &reason);

    EditorTabs &tabs_;
    SpellingPreferences prefs_;
    Worker *worker_ = nullptr;
    QThread thread_;
    QTimer timer_;
    QPointer<TextDocument> note_;
    QPointer<QTextDocument> document_;
    QMetaObject::Connection edited_;
    QColor color_;
    QStringList languages_, suggestions_;
    QString automatic_, dictionary_, error_, word_;
    QHash<TextDocument *, QSet<QString>> ignored_;
    QList<QPoint> ranges_;
    std::shared_ptr<std::atomic_bool> job_;
    quint64 request_ = 0, languageRequest_ = 0;
    int offset_ = -1;
    bool coding_ = false, ready_ = false, truncated_ = false, suggesting_ = false, formatting_ = false;
};
} // namespace HyprShelld
