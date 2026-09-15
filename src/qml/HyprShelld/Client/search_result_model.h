#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class SearchdController;
class SearchdControllerPrivate;

// A presentation-only projection. resultId is an opaque, request-bound
// capability; this type deliberately has no path, URL, argv, or command field.
struct SearchResultItem final {
  QString resultId;
  QString resultKind;
  QString title;
  QString subtitle;
  QString excerptText;
  QString iconName;
  QString primaryActionId;
  QString primaryActionLabel;
  QString secondaryActionId;
  QString secondaryActionLabel;
  QString badgeText;

  friend bool operator==(const SearchResultItem &,
                         const SearchResultItem &) = default;
};

class SearchResultModel : public QAbstractListModel {
  Q_OBJECT
  QML_NAMED_ELEMENT(SearchResultModel)
  QML_UNCREATABLE("SearchResultModel is provided by SearchdController")
  Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
  enum Role {
    ResultIdRole = Qt::UserRole + 1,
    ResultKindRole,
    TitleRole,
    SubtitleRole,
    ExcerptTextRole,
    IconSourceRole,
    PrimaryActionIdRole,
    PrimaryActionLabelRole,
    SecondaryActionIdRole,
    SecondaryActionLabelRole,
    BadgeTextRole,
  };
  Q_ENUM(Role)

  explicit SearchResultModel(QObject *parent = nullptr);

  [[nodiscard]] int
  rowCount(const QModelIndex &parent = QModelIndex()) const override;
  [[nodiscard]] QVariant data(const QModelIndex &index,
                              int role) const override;
  [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
  [[nodiscard]] int count() const;

  Q_INVOKABLE [[nodiscard]] QVariantMap get(int index) const;
  Q_INVOKABLE [[nodiscard]] int indexOfResultId(const QString &resultId) const;
  Q_INVOKABLE [[nodiscard]] QString resultIdAt(int index) const;

signals:
  void countChanged();

private:
  bool eventFilter(QObject *watched, QEvent *event) override;
  friend class SearchdController;
  friend class SearchdControllerPrivate;

  void replace(QList<SearchResultItem> rows);
  void clear();

  QList<SearchResultItem> rows_;
  mutable QHash<QString, QString> iconSourceCache_;
};

} // namespace HyprShelld
