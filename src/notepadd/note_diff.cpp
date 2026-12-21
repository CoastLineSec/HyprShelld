#include "note_diff.h"

#include <QCoreApplication>
#include <QHash>

#include <vector>

namespace HyprShelld::NoteDiff {
namespace {
constexpr int context = 2;
constexpr int maxMiddle = 1024;
constexpr int maxRows = 320;
constexpr int maxCharacters = 512;

// Only store offsets, even for notes containing mostly newlines.
struct Lines {
    QStringView text;
    std::vector<int> ends;

    explicit Lines(QStringView body) : text(body)
    {
        if (body.isEmpty())
            return;
        ends.reserve(1 + body.count(u'\n'));
        for (int i = 0; i < body.size(); ++i)
            if (body[i] == u'\n')
                ends.push_back(i);
        ends.push_back(body.size());
    }

    int size() const { return ends.size(); }

    QStringView operator[](int line) const
    {
        const int start = line ? ends[line - 1] + 1 : 0;
        return text.sliced(start, ends[line] - start);
    }
};

struct Match {
    int before, after, count;
};

QList<Match> matches(const Lines &a, const Lines &b, bool &limited)
{
    const int shorter = qMin(a.size(), b.size());
    int head = 0, tail = 0;
    while (head < shorter && a[head] == b[head])
        ++head;
    while (tail < shorter - head && a[a.size() - tail - 1] == b[b.size() - tail - 1])
        ++tail;
    QList<Match> runs{{0, 0, head}};
    const int n = a.size() - head - tail, m = b.size() - head - tail;
    // Bound the longest common subsequence table. Large rewrites are shown
    // as one replacement block, still anchored by the unchanged ends.
    if (n && m && qMax(n, m) > maxMiddle) {
        limited = true;
    } else if (n && m) {
        // Intern the lines once so long repeated paragraphs cost one integer
        // comparison per cell.
        QHash<QStringView, int> ids;
        auto number = [&](QStringView text) {
            auto &id = ids[text];
            if (!id)
                id = ids.size();
            return id;
        };
        std::vector<int> left(n), right(m), lengths((n + 1) * (m + 1));
        for (int i = 0; i < n; ++i)
            left[i] = number(a[head + i]);
        for (int j = 0; j < m; ++j)
            right[j] = number(b[head + j]);
        auto cell = [&](int i, int j) -> int & { return lengths[i * (m + 1) + j]; };
        for (int i = n - 1; i >= 0; --i)
            for (int j = m - 1; j >= 0; --j)
                cell(i, j) = left[i] == right[j] ? cell(i + 1, j + 1) + 1
                                                  : qMax(cell(i + 1, j), cell(i, j + 1));
        for (int i = 0, j = 0; i < n && j < m;) {
            if (left[i] == right[j]) {
                Match run{head + i, head + j, 0};
                while (i < n && j < m && left[i] == right[j]) {
                    ++run.count;
                    ++i;
                    ++j;
                }
                runs.append(run);
            } else if (cell(i + 1, j) >= cell(i, j + 1)) {
                ++i;
            } else {
                ++j;
            }
        }
    }
    runs.append({a.size() - tail, b.size() - tail, tail});
    return runs;
}

struct Preview {
    QVariantList rows;
    bool limited = false;

    void row(const QString &kind, const QString &text, int before = 0, int after = 0)
    {
        if (rows.size() < maxRows)
            rows.append(QVariantMap{{"kind", kind}, {"text", text}, {"before", before}, {"after", after}});
        else if (rows.size() == maxRows) {
            limited = true;
            rows.append(QVariantMap{{"kind", "gap"}, {"text", QCoreApplication::translate("NoteDiff", "More lines omitted")},
                                    {"before", 0}, {"after", 0}});
        }
    }

    QString excerpt(QStringView line, QStringView other = {})
    {
        if (line.size() <= maxCharacters)
            return line.toString();
        limited = true;
        // Center the first change so a long shared prefix can't hide the edit.
        int common = 0;
        while (common < qMin(line.size(), other.size()) && line[common] == other[common])
            ++common;
        int start = qBound(0, common - maxCharacters / 2, int(line.size()) - maxCharacters);
        int end = start + maxCharacters;
        if (line[start].isLowSurrogate())
            ++start;
        if (line[end - 1].isHighSurrogate())
            --end;
        return (start ? QStringLiteral("…") : QString{}) + line.sliced(start, end - start)
            + (end < line.size() ? QStringLiteral("…") : QString{});
    }

    void changes(const Lines &a, int start, int count, const Lines &b, int other, int paired, bool removed)
    {
        // Reserve room to see both sides of a large replacement.
        const int shown = qMin(count, maxRows / 3);
        for (int i = 0; i < shown; ++i) {
            const auto text = excerpt(a[start + i], i < paired ? b[other + i] : QStringView{});
            const int line = start + i + 1;
            row(removed ? "removed" : "added", text, removed ? line : 0, removed ? 0 : line);
        }
        if (shown != count) {
            limited = true;
            row("gap", QCoreApplication::translate("NoteDiff", "%1 more changed lines").arg(count - shown));
        }
    }
};
} // namespace

QVariantMap compare(const QString &previous, const QString &current)
{
    if (previous == current)
        return {{"rows", QVariantList{}}, {"added", 0}, {"removed", 0}, {"limited", false}};
    const Lines a(previous), b(current);
    Preview preview;
    int before = 0, after = 0, added = 0, removed = 0;
    for (const Match &run : matches(a, b, preview.limited)) {
        const int oldCount = run.before - before, newCount = run.after - after;
        preview.changes(a, before, oldCount, b, after, newCount, true);
        preview.changes(b, after, newCount, a, before, oldCount, false);
        removed += oldCount;
        added += newCount;
        before = run.before + run.count;
        after = run.after + run.count;

        const int first = run.before || run.after ? context : 0;
        const int last = before < a.size() || after < b.size() ? context : 0;
        const int skip = run.count - first - last;
        for (int i = 0; i < run.count;) {
            if (i == first && skip > 1) {
                preview.row("gap", QCoreApplication::translate("NoteDiff", "%1 unchanged lines").arg(skip));
                i += skip;
            } else {
                preview.row("equal", preview.excerpt(a[run.before + i]), run.before + i + 1, run.after + i + 1);
                ++i;
            }
        }
    }
    return {{"rows", preview.rows}, {"added", added}, {"removed", removed}, {"limited", preview.limited}};
}
} // namespace HyprShelld::NoteDiff
