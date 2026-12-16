#pragma once

#include <QObject>
#include <QSet>
#include <QUrl>
#include <QVariantList>

#include <optional>

namespace HyprShelld {

// One editor's private file copies. Only display metadata and bounded previews
// cross into QML. The engine owns persistent copies and revision checks.
class EmailAttachments final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(bool importing READ importing NOTIFY changed)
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
    [[nodiscard]] QString error() const { return error_; }

    bool restore(const QString &scope, const QString &draftId, const QVariantList &files);
    [[nodiscard]] std::optional<QVariantList> forSave(const QString &scope, const QString &draftId) const;
    void saved(const QString &scope, const QString &draftId, const QVariantList &files);

    Q_INVOKABLE void clear();
    Q_INVOKABLE void begin(const QString &scope, const QString &draftId);
    Q_INVOKABLE void copyTo(const QString &draftId);
    Q_INVOKABLE void addFiles(const QList<QUrl> &urls);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void cancelImport();
    Q_INVOKABLE void preview(const QString &id);

signals:
    void changed();
    void edited();
    void previewReady(const QString &id, const QVariantMap &content);

private:
    QString scope_;
    QString draftId_;
    QVariantList files_;
    QSet<QString> retained_;
    QString error_;
    bool importing_ = false;
    quint64 generation_ = 0;
};

} // namespace HyprShelld
