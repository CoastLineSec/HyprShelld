#pragma once

#include <QStringList>
#include <QUrl>
#include <QVariantList>

#include <memory>

namespace HyprShelld {

class AttachmentExport {
public:
    enum class Choice { KeepBoth, Replace };
    struct Result {
        int saved = 0;
        int renamed = 0;
        QString error;
        [[nodiscard]] bool canReveal() const { return bool(receipt); }
        [[nodiscard]] QStringList savedUris() const;

    private:
        friend class AttachmentExport;
        struct Receipt;
        std::shared_ptr<const Receipt> receipt;
    };

    // Planning is read-only. Dropping the plan cancels the entire selection.
    [[nodiscard]] static AttachmentExport plan(const QVariantList &files, const QUrl &destination, bool folder);
    [[nodiscard]] static AttachmentExport planMessage(const QByteArray &message, const QUrl &destination);
    [[nodiscard]] QString error() const { return error_; }
    [[nodiscard]] QStringList conflicts() const { return conflicts_; }
    [[nodiscard]] bool canReplace() const { return replaceable_ && !conflicts_.isEmpty() && error_.isEmpty(); }
    [[nodiscard]] int renamedCount() const { return renamed_; }
    [[nodiscard]] Result write(Choice choice) const;

private:
    enum class Target { File, Folder, Message };
    static AttachmentExport prepare(const QVariantList &files, const QUrl &destination, Target target);
    struct Data;
    std::shared_ptr<const Data> data_;
    QString error_;
    QStringList conflicts_;
    bool replaceable_ = true;
    int renamed_ = 0;
};

} // namespace HyprShelld
