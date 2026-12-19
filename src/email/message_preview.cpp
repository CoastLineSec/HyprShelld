#include "message_preview.h"

#include "draft_message.h"
#include "local_file.h"
#include "message_import.h"
#include "message_link.h"

#include <QFutureWatcher>
#include <QUuid>
#include <QtConcurrentRun>

namespace HyprShelld {
namespace {
using namespace Qt::StringLiterals;

MessageImport::Result readMessage(const QUrl &url)
{
    MessageImport::Result result;
    if (!url.fileName().endsWith(u".eml", Qt::CaseInsensitive)) {
        result.error = EmailMessagePreview::tr("Choose a single .eml message.");
        return result;
    }
    const auto input = readLocalMailFile(url, DraftMessage::maxBytes,
        EmailMessagePreview::tr("Choose a message of 40 MiB or less."));
    if (!input.error.isEmpty()) {
        result.error = input.error;
        return result;
    }
    return MessageImport::decode(input.bytes);
}
} // namespace

EmailMessagePreview::EmailMessagePreview(QObject *parent) : QObject(parent) {}

void EmailMessagePreview::clear()
{
    ++generation_;
    loading_ = false;
    fields_.clear();
    previewId_.clear();
    error_.clear();
    warning_.clear();
    store_.clear();
    emit changed();
}

void EmailMessagePreview::openMessage(const QUrl &url)
{
    clear();
    loading_ = true;
    auto *job = new QFutureWatcher<MessageImport::Result>(this);
    connect(job, &QFutureWatcher<MessageImport::Result>::finished, this, [this, job, generation = generation_] {
        job->deleteLater();
        if (generation != generation_)
            return;
        loading_ = false;
        auto result = job->result();
        error_ = result.error;
        if (error_.isEmpty()) {
            for (auto &file : result.files) {
                auto item = file.toMap();
                item.insert(u"id"_s, QUuid::createUuid().toString(QUuid::WithoutBraces));
                file = item;
            }
            previewId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
            if (store_.restore(previewId_, previewId_, result.files)) {
                fields_ = result.fields;
                warning_ = result.warning;
            } else {
                error_ = tr("The message contains an unsupported attachment.");
            }
        }
        emit changed();
    });
    job->setFuture(QtConcurrent::run(readMessage, url));
    emit changed();
}

bool EmailMessagePreview::openMessageLink(const QString &previewId, int index, const QString &expectedUrl) const
{
    return !previewId.isEmpty() && previewId == previewId_ && !loading_ && error_.isEmpty()
        && openReviewedLink(fields_.value(u"links"_s).toList(), index, expectedUrl);
}

QVariantMap EmailMessagePreview::fields() const
{
    auto result = fields_;
    const auto body = result.value(u"plainBody"_s).toString();
    constexpr qsizetype limit = 16384;
    if (body.size() > limit) {
        result[u"plainBody"_s] = body.left(limit - int(body.at(limit).isLowSurrogate()));
        result[u"truncated"_s] = true;
    }
    return result;
}

std::optional<QVariantMap> EmailMessagePreview::draft() const
{
    if (loading_ || fields_.isEmpty() || !error_.isEmpty())
        return std::nullopt;
    const auto files = store_.forCopy(previewId_, previewId_);
    if (!files)
        return std::nullopt;
    QVariantMap result{{u"bcc"_s, QString{}}, {u"interrupted"_s, false}, {u"attachments"_s, *files}};
    for (const auto key : {u"to"_s, u"cc"_s, u"subject"_s, u"plainBody"_s})
        result.insert(key, fields_.value(key).toString());
    return result;
}

} // namespace HyprShelld
