#pragma once

#include "email_attachments.h"

namespace HyprShelld {

// A local preview has no account binding. Only an explicit import copies the
// full message into the selected profile through the draft service.
class EmailMessagePreview final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *store READ store CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QVariantMap fields READ fields NOTIFY changed)
    Q_PROPERTY(QString previewId READ draftId NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString warning READ warning NOTIFY changed)

public:
    explicit EmailMessagePreview(QObject *parent = nullptr);
    QObject *store() { return &store_; }
    [[nodiscard]] bool loading() const { return loading_; }
    [[nodiscard]] QVariantMap fields() const;
    [[nodiscard]] QString error() const { return error_; }
    [[nodiscard]] QString warning() const { return warning_; }
    // Retry a lost reply with revision zero and the same ID. A committed
    // import will conflict instead of creating a second draft.
    [[nodiscard]] QString draftId() const { return previewId_; }
    [[nodiscard]] std::optional<QVariantMap> draft() const;

    Q_INVOKABLE void openMessage(const QUrl &url);
    Q_INVOKABLE bool openMessageLink(const QString &previewId, int index, const QString &expectedUrl) const;
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    EmailAttachments store_{this};
    QVariantMap fields_;
    QString error_;
    QString warning_;
    QString previewId_;
    bool loading_ = false;
    quint64 generation_ = 0;
};

} // namespace HyprShelld
