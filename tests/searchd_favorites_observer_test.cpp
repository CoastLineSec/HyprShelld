#include "searchd/application_favorites_observer.h"
#include "searchd/application_record.h"
#include "searchd/launcher_core.h"
#include "searchd/search_service.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QVariantMap>
#include <QtTest>

#include <memory>
#include <optional>
#include <utility>

using namespace HyprShelld::Searchd;

namespace {

const QString configService = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString configInterface = QStringLiteral("org.hyprshelld.Config1");
const QString propertiesInterface =
    QStringLiteral("org.freedesktop.DBus.Properties");
const QString alphaId = QStringLiteral("org.example.Alpha.desktop");
const QString betaId = QStringLiteral("org.example.Beta.desktop");
const QString missingId = QStringLiteral("org.example.Missing.desktop");

[[nodiscard]] ApplicationRecord application(QString desktopId, QString name) {
  ApplicationRecordData data;
  data.desktopId = std::move(desktopId);
  data.name = std::move(name);
  data.freedesktopCategories = {QStringLiteral("Utility")};
  return ApplicationRecord(std::move(data));
}

class StaticCatalog final : public ApplicationCatalogSource {
public:
  StaticCatalog() {
    auto snapshot = ApplicationCatalogSnapshot::create(
        41, {
                application(alphaId, QStringLiteral("Alpha")),
                application(betaId, QStringLiteral("Beta")),
            });
    Q_ASSERT(snapshot.has_value());
    snapshot_ =
        std::make_shared<ApplicationCatalogSnapshot>(std::move(*snapshot));
  }

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override {
    return snapshot_;
  }

private:
  std::shared_ptr<const ApplicationCatalogSnapshot> snapshot_;
};

class RejectingActivation final : public ApplicationActivationBackend {
public:
  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &) override {
    return ApplicationActivationResult(
        ApplicationActivationStatus::LaunchRejected);
  }
};

class FakeConfigObject final : public QDBusVirtualObject {
public:
  explicit FakeConfigObject(QDBusConnection connection)
      : connection_(std::move(connection)) {}

  QString introspect(const QString &) const override {
    return QStringLiteral(
        "<interface name=\"org.hyprshelld.Config1\">"
        "<property name=\"LauncherFavoriteDesktopIds\" type=\"as\" "
        "access=\"read\"/>"
        "<property name=\"Revision\" type=\"t\" access=\"read\"/>"
        "</interface>");
  }

  bool handleMessage(const QDBusMessage &message,
                     const QDBusConnection &) override {
    if (message.interface() != propertiesInterface ||
        message.member() != QStringLiteral("GetAll")) {
      return false;
    }
    if (message.arguments() != QVariantList{configInterface}) {
      connection_.send(message.createErrorReply(
          QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"),
          QStringLiteral("Unknown interface")));
      return true;
    }
    ++getAllCalls;
    if (holdReplies) {
      heldReplies_.append(message);
      return true;
    }
    return sendReply(message);
  }

  void setState(QVariant favorites, const qulonglong revision) {
    favorites_ = std::move(favorites);
    revision_ = revision;
  }

  [[nodiscard]] bool announce(QVariant favorites,
                              const qulonglong revision) const {
    QDBusMessage signal = QDBusMessage::createSignal(
        configPath, propertiesInterface, QStringLiteral("PropertiesChanged"));
    signal.setArguments({
        configInterface,
        QVariantMap{
            {
                QStringLiteral("LauncherFavoriteDesktopIds"),
                std::move(favorites),
            },
            {
                QStringLiteral("Revision"),
                QVariant::fromValue<qulonglong>(revision),
            },
        },
        QStringList{},
    });
    return connection_.send(signal);
  }

  [[nodiscard]] bool announceRevision(const qulonglong revision) const {
    QDBusMessage signal = QDBusMessage::createSignal(
        configPath, propertiesInterface, QStringLiteral("PropertiesChanged"));
    signal.setArguments({
        configInterface,
        QVariantMap{
            {
                QStringLiteral("Revision"),
                QVariant::fromValue<qulonglong>(revision),
            },
        },
        QStringList{},
    });
    return connection_.send(signal);
  }

  [[nodiscard]] qsizetype heldReplyCount() const { return heldReplies_.size(); }

  [[nodiscard]] bool releaseFirstReply() {
    if (heldReplies_.isEmpty())
      return false;
    const auto message = heldReplies_.takeFirst();
    return sendReply(message);
  }

  bool holdReplies = false;
  int getAllCalls = 0;

private:
  [[nodiscard]] QVariantMap properties() const {
    return {
        {
            QStringLiteral("LauncherFavoriteDesktopIds"),
            favorites_,
        },
        {
            QStringLiteral("Revision"),
            QVariant::fromValue<qulonglong>(revision_),
        },
    };
  }

  [[nodiscard]] bool sendReply(const QDBusMessage &message) const {
    return connection_.send(message.createReply(QVariantList{properties()}));
  }

  QDBusConnection connection_;
  QVariant favorites_ = QStringList{};
  qulonglong revision_ = 0;
  QList<QDBusMessage> heldReplies_;
};

class ConfigOwner final {
public:
  explicit ConfigOwner(QString connectionName)
      : connectionName_(std::move(connectionName)),
        connection_(QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                  connectionName_)),
        object_(connection_) {}

  ~ConfigOwner() {
    if (ownsName_)
      connection_.unregisterService(configService);
    if (objectRegistered_)
      connection_.unregisterObject(configPath);
    QDBusConnection::disconnectFromBus(connectionName_);
  }

  ConfigOwner(const ConfigOwner &) = delete;
  ConfigOwner &operator=(const ConfigOwner &) = delete;

  [[nodiscard]] bool start() {
    if (!connection_.isConnected())
      return false;
    objectRegistered_ = connection_.registerVirtualObject(configPath, &object_);
    if (!objectRegistered_)
      return false;
    ownsName_ = connection_.registerService(configService);
    return ownsName_;
  }

  [[nodiscard]] bool releaseName() {
    if (!ownsName_)
      return true;
    if (!connection_.unregisterService(configService))
      return false;
    ownsName_ = false;
    return true;
  }

  [[nodiscard]] FakeConfigObject &object() { return object_; }

private:
  QString connectionName_;
  QDBusConnection connection_;
  FakeConfigObject object_;
  bool objectRegistered_ = false;
  bool ownsName_ = false;
};

[[nodiscard]] QStringList favoriteIds(SearchService &service) {
  qulonglong generation = 0;
  uint nextOffset = 0;
  bool hasMore = false;
  const auto applications = service.ListApplications(
      service.catalogGeneration(), QStringLiteral("favorites"), 0,
      maximumLauncherPageSize, generation, nextOffset, hasMore);
  QStringList result;
  result.reserve(applications.size());
  for (const auto &application : applications) {
    result.append(application.desktopId);
  }
  return result;
}

} // namespace

class SearchdFavoritesObserverTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    QVERIFY2(bus_.isConnected(), qPrintable(bus_.lastError().message()));
  }

  void initialSnapshotAndUpdatesPreserveConfiguredOrder() {
    ConfigOwner config(QStringLiteral("searchd-favorites-config-order"));
    config.object().setState(QStringList{betaId, missingId, alphaId}, 7);
    QVERIFY(config.start());

    StaticCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, bus_);
    ApplicationFavoritesObserver observer(service, bus_);
    observer.start();

    QTRY_COMPARE_WITH_TIMEOUT(favoriteIds(service),
                              QStringList({betaId, alphaId}), 3000);

    config.object().setState(QStringList{alphaId, missingId, betaId}, 8);
    QVERIFY(
        config.object().announce(QStringList{alphaId, missingId, betaId}, 8));
    QTRY_COMPARE_WITH_TIMEOUT(favoriteIds(service),
                              QStringList({alphaId, betaId}), 3000);

    QVERIFY(config.object().announceRevision(10));
    QVERIFY(config.object().announce(QStringList{betaId}, 9));
    QTest::qWait(50);
    QCOMPARE(favoriteIds(service), QStringList({alphaId, betaId}));
  }

  void malformedAuthorityAndOwnerLossFailClosed() {
    ConfigOwner config(QStringLiteral("searchd-favorites-config-invalid"));
    config.object().setState(QStringList{betaId}, 1);
    QVERIFY(config.start());

    StaticCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, bus_);
    ApplicationFavoritesObserver observer(service, bus_);
    observer.start();
    QTRY_COMPARE_WITH_TIMEOUT(favoriteIds(service), QStringList({betaId}),
                              3000);

    config.object().setState(QStringList{betaId, betaId}, 2);
    QVERIFY(config.object().announce(QStringList{betaId, betaId}, 2));
    QTRY_VERIFY_WITH_TIMEOUT(favoriteIds(service).isEmpty(), 3000);

    config.object().setState(QStringLiteral("not-an-array"), 3);
    QVERIFY(config.object().announce(QStringLiteral("not-an-array"), 3));
    QTRY_VERIFY_WITH_TIMEOUT(favoriteIds(service).isEmpty(), 3000);

    config.object().setState(QStringList{alphaId}, 4);
    QVERIFY(config.object().announce(QStringList{alphaId}, 4));
    QTRY_COMPARE_WITH_TIMEOUT(favoriteIds(service), QStringList({alphaId}),
                              3000);

    QVERIFY(config.releaseName());
    QTRY_VERIFY_WITH_TIMEOUT(favoriteIds(service).isEmpty(), 3000);
  }

  void ownerRestartRejectsDelayedPriorOwnerReply() {
    ConfigOwner oldOwner(QStringLiteral("searchd-favorites-config-old"));
    oldOwner.object().setState(QStringList{betaId}, 11);
    oldOwner.object().holdReplies = true;
    QVERIFY(oldOwner.start());

    StaticCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, bus_);
    ApplicationFavoritesObserver observer(service, bus_);
    observer.start();
    QTRY_COMPARE_WITH_TIMEOUT(oldOwner.object().heldReplyCount(), qsizetype{1},
                              3000);

    QVERIFY(oldOwner.releaseName());
    ConfigOwner newOwner(QStringLiteral("searchd-favorites-config-new"));
    newOwner.object().setState(QStringList{alphaId}, 1);
    QVERIFY(newOwner.start());
    QTRY_COMPARE_WITH_TIMEOUT(favoriteIds(service), QStringList({alphaId}),
                              3000);

    QVERIFY(oldOwner.object().releaseFirstReply());
    QTest::qWait(50);
    QCOMPARE(favoriteIds(service), QStringList({alphaId}));
  }

private:
  QDBusConnection bus_ = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(SearchdFavoritesObserverTest)

#include "searchd_favorites_observer_test.moc"
