#pragma once

#include <QPoint>
#include <QSet>
#include <QStringList>
#include <QVariantList>

#include <atomic>

typedef struct _EnchantBroker EnchantBroker;
typedef struct _EnchantDict EnchantDict;

namespace HyprShelld {

class SpellingDictionary final {
public:
    SpellingDictionary();
    ~SpellingDictionary();
    Q_DISABLE_COPY_MOVE(SpellingDictionary)

    [[nodiscard]] QStringList languages() const { return languages_; }
    [[nodiscard]] bool select(const QString &tag);
    [[nodiscard]] QVariantList check(const QString &text, bool &truncated, bool &failed) const;
    [[nodiscard]] QList<QPoint> checkDocument(const QString &text, const QSet<QString> &ignored,
                                             const std::atomic_bool &cancel, bool &truncated, bool &failed) const;
    [[nodiscard]] QStringList suggestions(const QString &word) const;
    [[nodiscard]] bool add(const QString &word);

private:
    EnchantBroker *broker_ = nullptr;
    EnchantDict *dictionary_ = nullptr;
    QStringList languages_;
    QString selected_;
};

} // namespace HyprShelld
