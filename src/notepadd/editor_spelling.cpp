#include "editor_spelling.h"

#include "code_highlighter.h"
#include "editor_tabs.h"
#include "scratch_pad.h"
#include "spelling/spelling_dictionary.h"

#include <QLocale>
#include <QQuickTextDocument>
#include <QScopedValueRollback>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>
#include <optional>

namespace HyprShelld {
namespace {
QString systemDictionary(const QStringList &languages)
{
    const auto locale = QLocale::system();
    const auto name = locale.language() == QLocale::C ? QStringLiteral("en_US") : locale.name();
    if (languages.contains(name))
        return name;
    for (const auto &tag : languages) {
        if (tag.section(u'_', 0, 0) == name.section(u'_', 0, 0))
            return tag;
    }
    return {};
}
} // namespace

// The Enchant broker and its dictionaries stay on one thread. The UI only
// exchanges immutable text snapshots, word ranges and explicit user actions.
struct EditorSpelling::Worker : QObject {
    std::optional<SpellingDictionary> dictionary;
};

EditorSpelling::EditorSpelling(EditorTabs &tabs) : tabs_(tabs)
{
    timer_.setSingleShot(true);
    timer_.setInterval(230);
    connect(&timer_, &QTimer::timeout, this, &EditorSpelling::check);
    connect(&tabs_, &EditorTabs::currentChanged, this, &EditorSpelling::detach);
}

EditorSpelling::~EditorSpelling()
{
    if (job_)
        job_->store(true);
    thread_.quit();
    thread_.wait();
}

void EditorSpelling::attach(QObject *source, bool coding, const QColor &color)
{
    auto *quick = qobject_cast<QQuickTextDocument *>(source);
    auto *doc = quick ? quick->textDocument() : qobject_cast<QTextDocument *>(source);
    if (!doc || !tabs_.current())
        return detach();
    color_ = color;
    if (document_ == doc && note_ == tabs_.current() && coding_ == coding)
        return paint();
    detach();
    document_ = doc;
    note_ = tabs_.current();
    coding_ = coding;
    edited_ = connect(note_, &TextDocument::textChanged, this, &EditorSpelling::invalidate);
    if (!worker_) {
        worker_ = new Worker;
        worker_->moveToThread(&thread_);
        connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
        thread_.start();
        selectLanguage();
    } else {
        invalidate();
    }
}

void EditorSpelling::detach()
{
    disconnect(edited_);
    note_.clear();
    invalidate();
    paint();
    document_.clear();
}

void EditorSpelling::load(const SpellingPreferences &prefs)
{
    if (prefs_.language != prefs.language)
        ignored_.clear();
    prefs_ = prefs;
    if (worker_)
        selectLanguage();
}

bool EditorSpelling::configure(bool enabled, bool codeMode, const QString &language)
{
    const SpellingPreferences prefs{enabled, codeMode, language};
    if (!ready_ || (!language.isEmpty() && !languages_.contains(language) && prefs_.language != language))
        return false;
    if (prefs_ == prefs)
        return true;
    if (!tabs_.openStore() || !tabs_.store_.setSpellingPreferences(prefs))
        return false;
    load(prefs);
    return true;
}

void EditorSpelling::selectLanguage()
{
    ready_ = false;
    dictionary_.clear();
    error_.clear();
    invalidate();
    paint();
    const auto generation = ++languageRequest_;
    QMetaObject::invokeMethod(worker_, [this, generation, prefs = prefs_] {
        if (!worker_->dictionary)
            worker_->dictionary.emplace();
        auto &broker = *worker_->dictionary;
        const auto tags = broker.languages();
        const auto automatic = systemDictionary(tags);
        QString choice = prefs.language.isEmpty() ? automatic : prefs.language;
        if (!prefs.enabled)
            choice.clear();
        if (!broker.select(choice))
            choice.clear();
        QMetaObject::invokeMethod(this, [this, generation, tags, automatic, choice] {
            if (generation != languageRequest_)
                return;
            ready_ = true;
            languages_ = tags;
            automatic_ = automatic;
            dictionary_ = choice;
            invalidate();
        });
    });
}

void EditorSpelling::invalidate()
{
    timer_.stop();
    if (job_)
        job_->store(true);
    job_.reset();
    ranges_.clear();
    truncated_ = false;
    if (note_ && document_ && !dictionary_.isEmpty() && (!coding_ || prefs_.codeMode))
        timer_.start();
    dismiss();
}

void EditorSpelling::paint()
{
    // Formatting may emit TextArea.textChanged while a remote note is
    // changing baselines. It must never enter draft recovery or sync.
    QScopedValueRollback guard(formatting_, true);
    CodeHighlighter::showSpelling(document_, ranges_, color_);
}

void EditorSpelling::check()
{
    if (!note_ || !document_)
        return;
    if (note_->text().isEmpty()) {
        paint();
        emit changed();
        return;
    }
    const auto token = job_ = std::make_shared<std::atomic_bool>(false);
    QMetaObject::invokeMethod(worker_, [this, token, text = note_->text(), skipped = ignored_.value(note_)] {
        if (token->load())
            return;
        bool partial = false, failed = false;
        const auto issues = worker_->dictionary->checkDocument(text, skipped, *token, partial, failed);
        QMetaObject::invokeMethod(this, [this, token, issues, partial, failed] {
            if (job_ != token)
                return;
            job_.reset();
            if (!document_ || !note_)
                return;
            ranges_ = issues;
            truncated_ = partial;
            paint();
            if (failed)
                return fail(tr("Could not check spelling. Check the installed dictionary."));
            emit changed();
        });
    });
}

void EditorSpelling::dismiss()
{
    ++request_;
    suggesting_ = false;
    suggestions_.clear();
    word_.clear();
    offset_ = -1;
    emit changed();
}

bool EditorSpelling::inspect(int position)
{
    dismiss();
    if (!document_ || !note_ || position < 0)
        return false;
    const auto it = std::lower_bound(ranges_.cbegin(), ranges_.cend(), position,
        [](const QPoint &hit, int pos) { return hit.y() <= pos; });
    if (it == ranges_.cend() || position < it->x())
        return false;
    offset_ = it->x();
    word_ = note_->text().mid(offset_, it->y() - offset_);
    suggesting_ = true;
    emit changed();
    QMetaObject::invokeMethod(worker_, [this, request = request_, word = word_] {
        const auto choices = worker_->dictionary->suggestions(word);
        QMetaObject::invokeMethod(this, [this, request, choices] {
            if (request != request_)
                return;
            suggestions_ = choices;
            suggesting_ = false;
            emit changed();
        });
    });
    return true;
}

bool EditorSpelling::validTarget() const
{
    if (!note_ || !document_ || note_ != tabs_.current() || word_.isEmpty() || offset_ < 0
        || note_->text().mid(offset_, word_.size()) != word_)
        return false;
    auto raw = document_->toRawText();
    return raw.replace(QChar::ParagraphSeparator, u'\n') == note_->text();
}

void EditorSpelling::correct(const QString &replacement)
{
    if (!validTarget() || !suggestions_.contains(replacement) || note_->lockedNote())
        return;
    if (auto *pad = qobject_cast<ScratchPad *>(note_->pad()); pad && pad->conflict())
        return fail(tr("Resolve the Scratch Pad conflict before correcting text."));
    auto result = note_->text();
    result.replace(offset_, word_.size(), replacement);
    if (const auto error = note_->replacementError(result); !error.isEmpty())
        return fail(error);
    QTextCursor cursor(document_);
    cursor.setPosition(offset_);
    cursor.setPosition(offset_ + word_.size(), QTextCursor::KeepAnchor);
    cursor.beginEditBlock();
    cursor.insertText(replacement);
    cursor.endEditBlock();
    emit corrected(cursor.position());
}

int EditorSpelling::ignored() const
{
    return ignored_.value(note_).size();
}

void EditorSpelling::ignore()
{
    if (!validTarget())
        return;
    auto *tab = note_.data();
    if (!ignored_.contains(tab))
        connect(tab, &QObject::destroyed, this, [this, tab] { ignored_.remove(tab); });
    ignored_[tab].insert(word_);
    invalidate();
    paint();
}

void EditorSpelling::resetIgnored()
{
    ignored_.remove(note_);
    invalidate();
}

void EditorSpelling::add()
{
    if (!validTarget())
        return;
    const auto word = word_;
    dismiss();
    QMetaObject::invokeMethod(worker_, [this, word] {
        const bool ok = worker_->dictionary->add(word);
        QMetaObject::invokeMethod(this, [this, ok] {
            if (!ok)
                return fail(tr("Could not save this word to the personal dictionary."));
            invalidate();
            paint();
        });
    });
}

void EditorSpelling::fail(const QString &reason)
{
    error_ = reason;
    emit changed();
}

void EditorSpelling::clearError()
{
    error_.clear();
    emit changed();
}
} // namespace HyprShelld
