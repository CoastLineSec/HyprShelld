#include "email_spelling.h"
#include "spelling/spelling_dictionary.h"

#include <QLocale>
#include <QSettings>

#include <optional>

namespace HyprShelld {
using namespace Qt::StringLiterals;

namespace {

QString preferredLanguage(const QStringList &languages, const QSettings &settings)
{
    if (settings.contains(u"language"_s))
        return settings.value(u"language"_s).toString();
    const auto locale = QLocale::system().name();
    if (languages.contains(locale))
        return locale;
    const auto language = locale.section(u'_', 0, 0);
    for (const auto &tag : languages) {
        if (tag.section(u'_', 0, 0) == language)
            return tag;
    }
    return {};
}

} // namespace

// Keep the broker, dictionaries and all provider calls on the same thread.
// The client creates this object only when the first editor opens.
struct EmailSpelling::Worker : QObject {
    std::optional<SpellingDictionary> dictionary;
};

EmailSpelling::EmailSpelling(QObject *parent)
    : QObject(parent), worker_(new Worker)
{
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.start();
    select({}, true);
}

EmailSpelling::~EmailSpelling()
{
    thread_.quit();
    thread_.wait();
}

void EmailSpelling::choose(const QString &language)
{
    if (!ready_ || (!language.isEmpty() && !languages_.contains(language)))
        return;
    select(language, false);
}

void EmailSpelling::select(QString language, bool initial)
{
    ready_ = false;
    error_.clear();
    emit changed();
    QMetaObject::invokeMethod(worker_, [this, language, initial]() mutable {
        if (initial)
            worker_->dictionary.emplace();
        auto &dictionary = *worker_->dictionary;
        const auto languages = dictionary.languages();
        // A dictionary is local to the editor on this device. Persist only its tag.
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, u"hyprshelld"_s, u"email-spelling"_s);
        settings.setFallbacksEnabled(false);
        if (initial)
            language = preferredLanguage(languages, settings);
        QString error;
        if (!dictionary.select(language)) {
            language.clear();
            error = tr("The selected dictionary is unavailable. Choose another language or turn spelling off.");
        } else if (!initial) {
            settings.setValue(u"language"_s, language);
            settings.sync();
            if (settings.status() != QSettings::NoError)
                error = tr("This spelling choice applies until you close Emaild. It couldn’t be saved.");
        }
        QMetaObject::invokeMethod(this, [this, languages, language, error] {
            languages_ = languages;
            language_ = language;
            error_ = error;
            ready_ = true;
            emit changed();
        });
    });
}

int EmailSpelling::check(const QString &subject, const QString &body)
{
    if (!ready_ || language_.isEmpty())
        return 0;
    const int request = ++serial_;
    QMetaObject::invokeMethod(worker_, [this, request, subject, body] {
        bool subjectPartial = false, bodyPartial = false, subjectError = false, bodyError = false;
        const auto titles = worker_->dictionary->check(subject, subjectPartial, subjectError);
        const auto messages = worker_->dictionary->check(body, bodyPartial, bodyError);
        QMetaObject::invokeMethod(this, [this, request, titles, messages,
                partial = subjectPartial || bodyPartial, failed = subjectError || bodyError] {
            emit checked(request, titles, messages, partial, failed);
        });
    });
    return request;
}

int EmailSpelling::suggest(const QString &word)
{
    if (!ready_ || language_.isEmpty())
        return 0;
    const int request = ++serial_;
    QMetaObject::invokeMethod(worker_, [this, request, word] {
        const auto choices = worker_->dictionary->suggestions(word);
        QMetaObject::invokeMethod(this, [this, request, choices] { emit suggested(request, choices); });
    });
    return request;
}

int EmailSpelling::add(const QString &word)
{
    if (!ready_ || language_.isEmpty())
        return 0;
    const int request = ++serial_;
    QMetaObject::invokeMethod(worker_, [this, request, word] {
        const bool ok = worker_->dictionary->add(word);
        QMetaObject::invokeMethod(this, [this, request, ok] { emit added(request, ok); });
    });
    return request;
}

} // namespace HyprShelld
