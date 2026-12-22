#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>

struct sqlite3;

namespace HyprShelld {

struct CodePreferences {
    int width = 4;
    bool spaces = true;
    bool autoIndent = true;
    bool operator==(const CodePreferences &) const = default;
};

struct StatisticsPreferences {
    static constexpr int minWordsPerMinute = 50;
    static constexpr int maxWordsPerMinute = 1000;

    bool words = true;
    bool characters = true;
    bool lines = false;
    bool paragraphs = false;
    bool readingTime = false;
    int wordsPerMinute = 200;
    bool operator==(const StatisticsPreferences &) const = default;
};

struct SpellingPreferences {
    bool enabled = true;
    bool codeMode = false;
    QString language; // Empty selects a dictionary automatically.
    bool operator==(const SpellingPreferences &) const = default;
};

struct EditorAppearance {
    static constexpr int maxFamilyLength = 128;
    static constexpr int minSize = 10, maxSize = 40;
    static constexpr int minSpacing = 100, maxSpacing = 200;

    QString family; // Empty uses the default font for this mode.
    int size = 16; // Pixels before zoom.
    int spacing = 100; // Percentage of the natural line height.
    bool wrap = true;
    bool operator==(const EditorAppearance &) const = default;
};

struct AppearancePreferences {
    EditorAppearance regular;
    EditorAppearance code{QString(), 16, 100, false};
    bool operator==(const AppearancePreferences &) const = default;
};

// One writer per local user, even if two graphical sessions are running.
class DraftStore final {
public:
    using Records = QMap<qint64, QByteArray>;
    static constexpr int maxDrafts = 24;

    DraftStore() = default;
    ~DraftStore();
    Q_DISABLE_COPY_MOVE(DraftStore)

    static QString directoryPath();
    bool open(Records &records, bool &enabled, qint64 &selected);
    bool isOpen() const { return db_ != nullptr; }
    CodePreferences codePreferences() const;
    bool setCodePreferences(CodePreferences prefs);
    StatisticsPreferences statisticsPreferences() const;
    bool setStatisticsPreferences(StatisticsPreferences prefs);
    SpellingPreferences spellingPreferences() const;
    bool setSpellingPreferences(const SpellingPreferences &prefs);
    AppearancePreferences appearancePreferences() const;
    bool setAppearancePreferences(const AppearancePreferences &prefs);
    // Empty values retire individual drafts. Disabling removes all copies
    // in the same transaction as the preference change.
    bool commit(const Records &changes, bool enabled, qint64 selected);

private:
    void close();
    sqlite3 *db_ = nullptr;
    int directory_ = -1;
};

} // namespace HyprShelld
