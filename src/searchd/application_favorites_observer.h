#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QtTypes>

class QDBusServiceWatcher;

namespace HyprShelld::Searchd {

class SearchService;

class ApplicationFavoritesObserver final : public QObject,
                                           protected QDBusContext {
  Q_OBJECT

public:
  explicit ApplicationFavoritesObserver(SearchService &service,
                                        QDBusConnection connection,
                                        QObject *parent = nullptr);

  void start();

private slots:
  void serviceOwnerChanged(const QString &name, const QString &oldOwner,
                           const QString &newOwner);
  void propertiesChanged(const QString &interfaceName,
                         const QVariantMap &changed,
                         const QStringList &invalidated);

private:
  void resolveOwner();
  void refresh();
  void invalidateAndRefresh();
  void clearProjection(bool resetRevision);
  [[nodiscard]] bool applyProjection(const QStringList &desktopIds,
                                     qulonglong revision);

  SearchService &service_;
  QDBusConnection connection_;
  QDBusServiceWatcher *serviceWatcher_ = nullptr;
  QString owner_;
  QStringList desktopIds_;
  qulonglong revision_ = 0;
  quint64 generation_ = 0;
  bool revisionKnown_ = false;
  bool projectionEstablished_ = false;
  bool started_ = false;
};

} // namespace HyprShelld::Searchd
