#pragma once

#include <QObject>
#include <QThread>
#include <QVariantList>

namespace HyprShelld {

class EmailSpelling final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList languages READ languages NOTIFY changed)
    Q_PROPERTY(QString language READ language NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit EmailSpelling(QObject *parent = nullptr);
    ~EmailSpelling() override;

    QStringList languages() const { return languages_; }
    QString language() const { return language_; }
    bool ready() const { return ready_; }
    QString error() const { return error_; }

    Q_INVOKABLE void choose(const QString &language);
    Q_INVOKABLE int check(const QString &subject, const QString &body);
    Q_INVOKABLE int suggest(const QString &word);
    Q_INVOKABLE int add(const QString &word);

signals:
    void changed();
    void checked(int request, QVariantList subjectIssues, QVariantList bodyIssues, bool partial, bool failed);
    void suggested(int request, QStringList suggestions);
    void added(int request, bool ok);

private:
    struct Worker;
    Worker *worker_;
    QThread thread_;
    QStringList languages_;
    QString language_;
    QString error_;
    bool ready_ = false;
    int serial_ = 0;

    void select(QString language, bool initial);
};

} // namespace HyprShelld
