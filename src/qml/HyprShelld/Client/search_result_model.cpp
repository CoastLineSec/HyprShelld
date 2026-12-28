#include "search_result_model.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QFile>
#include <QImage>
#include <QPixmap>

#include <utility>

namespace HyprShelld {
namespace {

[[nodiscard]] QString themedIconSource(const QString &iconName,
                                       QHash<QString, QString> &cache) {
  if (iconName.isEmpty())
    return {};

  // Keep the theme choice in QML so an open search follows appearance changes.
  constexpr auto prefix = u"io.github.CoastLineSec.HyprShelld.";
  if (iconName.startsWith(prefix)) {
    auto app = iconName.mid(QStringView(prefix).size());
    if (app == u"Email" || app == u"Contacts")
      app += QLatin1Char('d');
    const auto resource = QStringLiteral(":/hyprshelld/icons/light/%1-light.png").arg(app);
    if (!app.contains(QLatin1Char('/')) && QFile::exists(resource))
      return QStringLiteral("qrc") + resource;
  }
  const auto cached = cache.constFind(iconName);
  if (cached != cache.cend())
    return *cached;

  QString source;
  if (qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
    const auto icon = QIcon::fromTheme(iconName);
    if (!icon.isNull()) {
      const auto image = icon.pixmap(QSize(64, 64)).toImage();
      QByteArray encoded;
      QBuffer buffer(&encoded);
      if (!image.isNull() && buffer.open(QIODevice::WriteOnly) &&
          image.save(&buffer, "PNG")) {
        source = QStringLiteral("data:image/png;base64,") +
                 QString::fromLatin1(encoded.toBase64());
      }
    }
  }
  cache.insert(iconName, source);
  return source;
}

[[nodiscard]] QVariantMap resultMap(const SearchResultItem &row,
                                    QHash<QString, QString> &cache) {
  return {
      {QStringLiteral("resultId"), row.resultId},
      {QStringLiteral("resultKind"), row.resultKind},
      {QStringLiteral("title"), row.title},
      {QStringLiteral("subtitle"), row.subtitle},
      {QStringLiteral("excerptText"), row.excerptText},
      {QStringLiteral("iconSource"), themedIconSource(row.iconName, cache)},
      {QStringLiteral("primaryActionId"), row.primaryActionId},
      {QStringLiteral("primaryActionLabel"), row.primaryActionLabel},
      {QStringLiteral("secondaryActionId"), row.secondaryActionId},
      {QStringLiteral("secondaryActionLabel"), row.secondaryActionLabel},
      {QStringLiteral("badgeText"), row.badgeText},
  };
}

} // namespace

SearchResultModel::SearchResultModel(QObject *parent)
    : QAbstractListModel(parent) {
  if (qApp) qApp->installEventFilter(this);
}

bool SearchResultModel::eventFilter(QObject *watched, QEvent *event) {
  if (watched == qApp && event->type() == QEvent::ThemeChange) {
    iconSourceCache_.clear();
    if (!rows_.isEmpty()) emit dataChanged(index(0), index(rowCount() - 1), {IconSourceRole});
  }
  return QAbstractListModel::eventFilter(watched, event);
}

int SearchResultModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant SearchResultModel::data(const QModelIndex &index,
                                 const int role) const {
  if (!index.isValid() || index.parent().isValid() || index.row() < 0 ||
      index.row() >= rows_.size()) {
    return {};
  }

  const auto &row = rows_.at(index.row());
  switch (role) {
  case ResultIdRole:
    return row.resultId;
  case ResultKindRole:
    return row.resultKind;
  case TitleRole:
    return row.title;
  case SubtitleRole:
    return row.subtitle;
  case ExcerptTextRole:
    return row.excerptText;
  case IconSourceRole:
    return themedIconSource(row.iconName, iconSourceCache_);
  case PrimaryActionIdRole:
    return row.primaryActionId;
  case PrimaryActionLabelRole:
    return row.primaryActionLabel;
  case SecondaryActionIdRole:
    return row.secondaryActionId;
  case SecondaryActionLabelRole:
    return row.secondaryActionLabel;
  case BadgeTextRole:
    return row.badgeText;
  default:
    return {};
  }
}

QHash<int, QByteArray> SearchResultModel::roleNames() const {
  return {
      {ResultIdRole, QByteArrayLiteral("resultId")},
      {ResultKindRole, QByteArrayLiteral("resultKind")},
      {TitleRole, QByteArrayLiteral("title")},
      {SubtitleRole, QByteArrayLiteral("subtitle")},
      {ExcerptTextRole, QByteArrayLiteral("excerptText")},
      {IconSourceRole, QByteArrayLiteral("iconSource")},
      {PrimaryActionIdRole, QByteArrayLiteral("primaryActionId")},
      {PrimaryActionLabelRole, QByteArrayLiteral("primaryActionLabel")},
      {SecondaryActionIdRole, QByteArrayLiteral("secondaryActionId")},
      {SecondaryActionLabelRole, QByteArrayLiteral("secondaryActionLabel")},
      {BadgeTextRole, QByteArrayLiteral("badgeText")},
  };
}

int SearchResultModel::count() const { return rowCount(); }

QVariantMap SearchResultModel::get(const int index) const {
  if (index < 0 || index >= rows_.size())
    return {};
  return resultMap(rows_.at(index), iconSourceCache_);
}

int SearchResultModel::indexOfResultId(const QString &resultId) const {
  for (qsizetype index = 0; index < rows_.size(); ++index) {
    if (rows_.at(index).resultId == resultId)
      return static_cast<int>(index);
  }
  return -1;
}

QString SearchResultModel::resultIdAt(const int index) const {
  return index >= 0 && index < rows_.size() ? rows_.at(index).resultId
                                            : QString();
}

void SearchResultModel::replace(QList<SearchResultItem> rows) {
  if (rows_ == rows)
    return;
  const auto rowCountChanged = rows_.size() != rows.size();
  beginResetModel();
  rows_ = std::move(rows);
  iconSourceCache_.clear();
  endResetModel();
  if (rowCountChanged)
    emit countChanged();
}

void SearchResultModel::clear() { replace({}); }

} // namespace HyprShelld
