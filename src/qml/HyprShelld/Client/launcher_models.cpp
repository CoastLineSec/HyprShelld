#include "launcher_models.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPixmap>

#include <utility>

namespace HyprShelld {
namespace {

QString themedIconSource(const QString &iconName,
                         QHash<QString, QString> &cache) {
  if (iconName.isEmpty())
    return {};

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

QVariantMap resultMap(const LauncherResultItem &row,
                      QHash<QString, QString> &cache) {
  return {
      {QStringLiteral("desktopId"), row.desktopId},
      {QStringLiteral("name"), row.name},
      {QStringLiteral("genericName"), row.genericName},
      {QStringLiteral("comment"), row.comment},
      {QStringLiteral("iconSource"), themedIconSource(row.iconName, cache)},
      {QStringLiteral("hasActions"), row.hasActions},
      {QStringLiteral("matchClass"), row.matchClass},
      {QStringLiteral("matchField"), row.matchField},
  };
}

QVariantMap actionMap(const LauncherActionItem &row,
                      QHash<QString, QString> &cache) {
  return {
      {QStringLiteral("actionId"), row.actionId},
      {QStringLiteral("name"), row.name},
      {QStringLiteral("iconSource"), themedIconSource(row.iconName, cache)},
  };
}

} // namespace

LauncherResultModel::LauncherResultModel(QObject *parent)
    : QAbstractListModel(parent) {
  if (qApp) qApp->installEventFilter(this);
}

bool LauncherResultModel::eventFilter(QObject *watched, QEvent *event) {
  if (watched == qApp && event->type() == QEvent::ThemeChange) {
    iconSourceCache_.clear();
    if (!rows_.isEmpty()) emit dataChanged(index(0), index(rowCount() - 1), {IconSourceRole});
  }
  return QAbstractListModel::eventFilter(watched, event);
}

int LauncherResultModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant LauncherResultModel::data(const QModelIndex &index,
                                   const int role) const {
  if (!index.isValid() || index.parent().isValid() || index.row() < 0 ||
      index.row() >= rows_.size()) {
    return {};
  }

  const auto &row = rows_.at(index.row());
  switch (role) {
  case DesktopIdRole:
    return row.desktopId;
  case NameRole:
    return row.name;
  case GenericNameRole:
    return row.genericName;
  case CommentRole:
    return row.comment;
  case IconSourceRole:
    return themedIconSource(row.iconName, iconSourceCache_);
  case HasActionsRole:
    return row.hasActions;
  case MatchClassRole:
    return row.matchClass;
  case MatchFieldRole:
    return row.matchField;
  default:
    return {};
  }
}

QHash<int, QByteArray> LauncherResultModel::roleNames() const {
  return {
      {DesktopIdRole, QByteArrayLiteral("desktopId")},
      {NameRole, QByteArrayLiteral("name")},
      {GenericNameRole, QByteArrayLiteral("genericName")},
      {CommentRole, QByteArrayLiteral("comment")},
      {IconSourceRole, QByteArrayLiteral("iconSource")},
      {HasActionsRole, QByteArrayLiteral("hasActions")},
      {MatchClassRole, QByteArrayLiteral("matchClass")},
      {MatchFieldRole, QByteArrayLiteral("matchField")},
  };
}

int LauncherResultModel::count() const { return rowCount(); }

QVariantMap LauncherResultModel::get(const int index) const {
  if (index < 0 || index >= rows_.size())
    return {};
  const auto &row = rows_.at(index);
  auto result = resultMap(row, iconSourceCache_);
  // Settings resolves this name against the draft icon theme.
  result.insert(QStringLiteral("iconName"), row.iconName);
  return result;
}

int LauncherResultModel::indexOfDesktopId(const QString &desktopId) const {
  for (qsizetype index = 0; index < rows_.size(); ++index) {
    if (rows_.at(index).desktopId == desktopId) {
      return static_cast<int>(index);
    }
  }
  return -1;
}

QVariantMap
LauncherResultModel::applicationByDesktopId(const QString &desktopId) const {
  const auto index = indexOfDesktopId(desktopId);
  if (index < 0)
    return {};
  return resultMap(rows_.at(index), iconSourceCache_);
}

QString LauncherResultModel::desktopIdAt(const int index) const {
  return index >= 0 && index < rows_.size() ? rows_.at(index).desktopId
                                            : QString();
}

void LauncherResultModel::replace(QList<LauncherResultItem> rows) {
  if (rows_ == rows)
    return;
  const auto countChangedValue = rows_.size() != rows.size();
  beginResetModel();
  rows_ = std::move(rows);
  iconSourceCache_.clear();
  endResetModel();
  if (countChangedValue)
    emit countChanged();
}

void LauncherResultModel::clear() { replace({}); }

LauncherCategoryModel::LauncherCategoryModel(QObject *parent)
    : QAbstractListModel(parent),
      rows_({
          {QStringLiteral("all"), tr("All"),
           QStringLiteral("view-grid-symbolic")},
          {QStringLiteral("favorites"), tr("Favorites"),
           QStringLiteral("emblem-favorite-symbolic")},
          {QStringLiteral("development"), tr("Development"),
           QStringLiteral("applications-development")},
          {QStringLiteral("internet"), tr("Internet"),
           QStringLiteral("applications-internet")},
          {QStringLiteral("office"), tr("Office"),
           QStringLiteral("applications-office")},
          {QStringLiteral("graphics"), tr("Graphics"),
           QStringLiteral("applications-graphics")},
          {QStringLiteral("audio-video"), tr("Audio & Video"),
           QStringLiteral("applications-multimedia")},
          {QStringLiteral("games"), tr("Games"),
           QStringLiteral("applications-games")},
          {QStringLiteral("system"), tr("System"),
           QStringLiteral("applications-system")},
          {QStringLiteral("utilities"), tr("Utilities"),
           QStringLiteral("applications-utilities")},
          {QStringLiteral("other"), tr("Other"),
           QStringLiteral("application-x-executable")},
      }) {
  if (qApp) qApp->installEventFilter(this);
}

bool LauncherCategoryModel::eventFilter(QObject *watched, QEvent *event) {
  if (watched == qApp && event->type() == QEvent::ThemeChange) {
    iconSourceCache_.clear();
    if (!rows_.isEmpty()) emit dataChanged(index(0), index(rowCount() - 1), {IconSourceRole});
  }
  return QAbstractListModel::eventFilter(watched, event);
}

int LauncherCategoryModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant LauncherCategoryModel::data(const QModelIndex &index,
                                     const int role) const {
  if (!index.isValid() || index.parent().isValid() || index.row() < 0 ||
      index.row() >= rows_.size()) {
    return {};
  }
  const auto &row = rows_.at(index.row());
  switch (role) {
  case CategoryIdRole:
    return row.id;
  case NameRole:
    return row.name;
  case IconSourceRole:
    return themedIconSource(row.iconName, iconSourceCache_);
  default:
    return {};
  }
}

QHash<int, QByteArray> LauncherCategoryModel::roleNames() const {
  return {
      {CategoryIdRole, QByteArrayLiteral("categoryId")},
      {NameRole, QByteArrayLiteral("name")},
      {IconSourceRole, QByteArrayLiteral("iconSource")},
  };
}

int LauncherCategoryModel::count() const { return rowCount(); }

QVariantMap LauncherCategoryModel::get(const int index) const {
  if (index < 0 || index >= rows_.size())
    return {};
  const auto &row = rows_.at(index);
  return {
      {QStringLiteral("categoryId"), row.id},
      {QStringLiteral("name"), row.name},
      {QStringLiteral("iconSource"),
       themedIconSource(row.iconName, iconSourceCache_)},
  };
}

int LauncherCategoryModel::indexOfCategoryId(const QString &categoryId) const {
  for (qsizetype index = 0; index < rows_.size(); ++index) {
    if (rows_.at(index).id == categoryId) {
      return static_cast<int>(index);
    }
  }
  return -1;
}

LauncherActionModel::LauncherActionModel(QObject *parent)
    : QAbstractListModel(parent) {
  if (qApp) qApp->installEventFilter(this);
}

bool LauncherActionModel::eventFilter(QObject *watched, QEvent *event) {
  if (watched == qApp && event->type() == QEvent::ThemeChange) {
    iconSourceCache_.clear();
    if (!rows_.isEmpty()) emit dataChanged(index(0), index(rowCount() - 1), {IconSourceRole});
  }
  return QAbstractListModel::eventFilter(watched, event);
}

int LauncherActionModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant LauncherActionModel::data(const QModelIndex &index,
                                   const int role) const {
  if (!index.isValid() || index.parent().isValid() || index.row() < 0 ||
      index.row() >= rows_.size()) {
    return {};
  }
  const auto &row = rows_.at(index.row());
  switch (role) {
  case ActionIdRole:
    return row.actionId;
  case NameRole:
    return row.name;
  case IconSourceRole:
    return themedIconSource(row.iconName, iconSourceCache_);
  default:
    return {};
  }
}

QHash<int, QByteArray> LauncherActionModel::roleNames() const {
  return {
      {ActionIdRole, QByteArrayLiteral("actionId")},
      {NameRole, QByteArrayLiteral("name")},
      {IconSourceRole, QByteArrayLiteral("iconSource")},
  };
}

int LauncherActionModel::count() const { return rowCount(); }

QVariantMap LauncherActionModel::get(const int index) const {
  if (index < 0 || index >= rows_.size())
    return {};
  return actionMap(rows_.at(index), iconSourceCache_);
}

int LauncherActionModel::indexOfActionId(const QString &actionId) const {
  for (qsizetype index = 0; index < rows_.size(); ++index) {
    if (rows_.at(index).actionId == actionId) {
      return static_cast<int>(index);
    }
  }
  return -1;
}

void LauncherActionModel::replace(QList<LauncherActionItem> rows) {
  if (rows_ == rows)
    return;
  const auto countChangedValue = rows_.size() != rows.size();
  beginResetModel();
  rows_ = std::move(rows);
  iconSourceCache_.clear();
  endResetModel();
  if (countChangedValue)
    emit countChanged();
}

void LauncherActionModel::clear() { replace({}); }

} // namespace HyprShelld
