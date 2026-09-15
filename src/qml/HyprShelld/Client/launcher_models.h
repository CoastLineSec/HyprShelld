#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class LauncherControllerPrivate;

struct LauncherResultItem final {
  QString desktopId;
  QString name;
  QString genericName;
  QString comment;
  QString iconName;
  bool hasActions = false;
  QString matchClass;
  QString matchField;

  friend bool operator==(const LauncherResultItem &,
                         const LauncherResultItem &) = default;
};

struct LauncherActionItem final {
  QString actionId;
  QString name;
  QString iconName;

  friend bool operator==(const LauncherActionItem &,
                         const LauncherActionItem &) = default;
};

class LauncherResultModel : public QAbstractListModel {
  Q_OBJECT
  QML_NAMED_ELEMENT(LauncherResultModel)
  QML_UNCREATABLE("LauncherResultModel is provided by LauncherController")
  Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
  enum Role {
    DesktopIdRole = Qt::UserRole + 1,
    NameRole,
    GenericNameRole,
    CommentRole,
    IconSourceRole,
    HasActionsRole,
    MatchClassRole,
    MatchFieldRole,
  };
  Q_ENUM(Role)

  explicit LauncherResultModel(QObject *parent = nullptr);

  [[nodiscard]] int
  rowCount(const QModelIndex &parent = QModelIndex()) const override;
  [[nodiscard]] QVariant data(const QModelIndex &index,
                              int role) const override;
  [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
  [[nodiscard]] int count() const;

  Q_INVOKABLE [[nodiscard]] QVariantMap get(int index) const;
  Q_INVOKABLE [[nodiscard]] int
  indexOfDesktopId(const QString &desktopId) const;
  Q_INVOKABLE [[nodiscard]] QVariantMap
  applicationByDesktopId(const QString &desktopId) const;
  Q_INVOKABLE [[nodiscard]] QString desktopIdAt(int index) const;

signals:
  void countChanged();

private:
  bool eventFilter(QObject *watched, QEvent *event) override;
  friend class LauncherController;
  friend class LauncherControllerPrivate;

  void replace(QList<LauncherResultItem> rows);
  void clear();

  QList<LauncherResultItem> rows_;
  mutable QHash<QString, QString> iconSourceCache_;
};

class LauncherCategoryModel : public QAbstractListModel {
  Q_OBJECT
  QML_NAMED_ELEMENT(LauncherCategoryModel)
  QML_UNCREATABLE("LauncherCategoryModel is provided by LauncherController")
  Q_PROPERTY(int count READ count CONSTANT)

public:
  enum Role {
    CategoryIdRole = Qt::UserRole + 1,
    NameRole,
    IconSourceRole,
  };
  Q_ENUM(Role)

  explicit LauncherCategoryModel(QObject *parent = nullptr);

  [[nodiscard]] int
  rowCount(const QModelIndex &parent = QModelIndex()) const override;
  [[nodiscard]] QVariant data(const QModelIndex &index,
                              int role) const override;
  [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
  [[nodiscard]] int count() const;

  Q_INVOKABLE [[nodiscard]] QVariantMap get(int index) const;
  Q_INVOKABLE [[nodiscard]] int
  indexOfCategoryId(const QString &categoryId) const;

private:
  bool eventFilter(QObject *watched, QEvent *event) override;
  struct Category final {
    QString id;
    QString name;
    QString iconName;
  };

  QList<Category> rows_;
  mutable QHash<QString, QString> iconSourceCache_;
};

class LauncherActionModel : public QAbstractListModel {
  Q_OBJECT
  QML_NAMED_ELEMENT(LauncherActionModel)
  QML_UNCREATABLE("LauncherActionModel is provided by LauncherController")
  Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
  enum Role {
    ActionIdRole = Qt::UserRole + 1,
    NameRole,
    IconSourceRole,
  };
  Q_ENUM(Role)

  explicit LauncherActionModel(QObject *parent = nullptr);

  [[nodiscard]] int
  rowCount(const QModelIndex &parent = QModelIndex()) const override;
  [[nodiscard]] QVariant data(const QModelIndex &index,
                              int role) const override;
  [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
  [[nodiscard]] int count() const;

  Q_INVOKABLE [[nodiscard]] QVariantMap get(int index) const;
  Q_INVOKABLE [[nodiscard]] int indexOfActionId(const QString &actionId) const;

signals:
  void countChanged();

private:
  bool eventFilter(QObject *watched, QEvent *event) override;
  friend class LauncherController;
  friend class LauncherControllerPrivate;

  void replace(QList<LauncherActionItem> rows);
  void clear();

  QList<LauncherActionItem> rows_;
  mutable QHash<QString, QString> iconSourceCache_;
};

} // namespace HyprShelld
