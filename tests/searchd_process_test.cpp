#include "searchd/search1_dbus_types.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

namespace {

const QString busName = QStringLiteral("org.hyprshelld.Search1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Search1");
const QString interfaceName = QStringLiteral("org.hyprshelld.Search1");
const QString configBusName = QStringLiteral("org.hyprshelld.Config1");
const QString configObjectPath = QStringLiteral("/org/hyprshelld/Config1");
const QString desktopId = QStringLiteral("org.example.HyprShelldSmoke.desktop");
const QString applicationName = QStringLiteral("HyprShelld Isolated Smoke");

QString attribute(const QXmlStreamReader &xml, const char16_t *name) {
  return xml.attributes().value(QStringView(name)).toString();
}

QStringList describeInterface(QXmlStreamReader &xml, QString &error) {
  QStringList description;
  QString memberKind;
  QString memberName;
  bool insideTarget = false;

  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const auto element = xml.name();
      if (element == u"interface") {
        insideTarget = attribute(xml, u"name") == interfaceName;
        if (insideTarget) {
          description.append(QStringLiteral("interface=") + interfaceName);
        }
      } else if (insideTarget &&
                 (element == u"method" || element == u"signal")) {
        memberKind = element.toString();
        memberName = attribute(xml, u"name");
        description.append(QStringLiteral("%1=%2").arg(memberKind, memberName));
      } else if (insideTarget && element == u"arg") {
        description.append(
            QStringLiteral("arg=%1:%2:%3:%4:%5")
                .arg(memberKind, memberName, attribute(xml, u"name"),
                     attribute(xml, u"type"), attribute(xml, u"direction")));
      } else if (insideTarget && element == u"annotation") {
        description.append(QStringLiteral("annotation=%1:%2:%3:%4")
                               .arg(memberKind, memberName,
                                    attribute(xml, u"name"),
                                    attribute(xml, u"value")));
      }
    } else if (xml.isEndElement()) {
      const auto element = xml.name();
      if (insideTarget && (element == u"method" || element == u"signal")) {
        memberKind.clear();
        memberName.clear();
      } else if (insideTarget && element == u"interface") {
        insideTarget = false;
      }
    }
  }

  if (xml.hasError()) {
    error = xml.errorString();
    return {};
  }
  description.sort();
  return description;
}

QStringList describeInterface(const QString &text, QString &error) {
  QXmlStreamReader xml(text);
  return describeInterface(xml, error);
}

QStringList describeInterfaceFile(const QString &path, QString &error) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    error = file.errorString();
    return {};
  }
  QXmlStreamReader xml(&file);
  return describeInterface(xml, error);
}

bool writeFile(const QString &path, const QByteArray &contents) {
  if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    return false;
  QFile file(path);
  return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
         file.write(contents) == contents.size();
}

QDBusMessage searchCall(const QDBusConnection &bus, const QString &method,
                        const QVariantList &arguments = {},
                        const int timeout = 5000) {
  auto message = QDBusMessage::createMethodCall(busName, objectPath,
                                                interfaceName, method);
  message.setArguments(arguments);
  return bus.call(message, QDBus::Block, timeout);
}

bool usableState(const QDBusMessage &reply) {
  if (reply.type() != QDBusMessage::ReplyMessage ||
      reply.arguments().size() != 3) {
    return false;
  }
  const auto status = reply.arguments().at(0).toString();
  return (status == QStringLiteral("ready") ||
          status == QStringLiteral("degraded")) &&
         reply.arguments().at(1).toULongLong() != 0;
}

class ProcessConfigFixture final : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Config1")
  Q_PROPERTY(QStringList LauncherFavoriteDesktopIds READ
                 launcherFavoriteDesktopIds CONSTANT)
  Q_PROPERTY(qulonglong Revision READ revision CONSTANT)

public:
  [[nodiscard]] QStringList launcherFavoriteDesktopIds() const {
    return {
        QStringLiteral("org.example.PreservedMissing.desktop"),
        desktopId,
    };
  }

  [[nodiscard]] qulonglong revision() const { return 1; }
};

} // namespace

class SearchdProcessTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    executable_ = qEnvironmentVariable("HYPRSHELLD_SEARCHD_EXECUTABLE");
    contractPath_ = qEnvironmentVariable("HYPRSHELLD_SEARCH1_XML");
    QVERIFY2(!executable_.isEmpty(),
             "HYPRSHELLD_SEARCHD_EXECUTABLE is required");
    QVERIFY2(!contractPath_.isEmpty(), "HYPRSHELLD_SEARCH1_XML is required");
    QVERIFY2(QFileInfo::exists(executable_), qPrintable(executable_));
    QVERIFY2(QFileInfo::exists(contractPath_), qPrintable(contractPath_));
    QVERIFY2(bus_.isConnected(), qPrintable(bus_.lastError().message()));

    qDBusRegisterMetaType<HyprShelld::Search1::ApplicationRow>();
    qDBusRegisterMetaType<HyprShelld::Search1::ApplicationRows>();
    qDBusRegisterMetaType<HyprShelld::Search1::ApplicationQueryRow>();
    qDBusRegisterMetaType<HyprShelld::Search1::ApplicationQueryRows>();
  }

  void cleanup() {
    stopService();
    bus_.unregisterService(configBusName);
    bus_.unregisterObject(configObjectPath);
  }

  void temporaryDatabaseCleanup_data() {
    QTest::addColumn<bool>("atStart");
    QTest::newRow("startup-without-settings") << true;
    QTest::newRow("confirmed-delete") << false;
  }

  void temporaryDatabaseCleanup() {
    QFETCH(bool, atStart);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    if (!atStart)
      QVERIFY2(startService(root.path()), qPrintable(processError_));
    const auto db = root.filePath(
        QStringLiteral("cache/hyprshelld/searchd/filesystem.sqlite3"));
    const auto prefix = db + QStringLiteral(".new.");
    const QStringList leftovers{prefix + "1", prefix + "00023-journal",
                                prefix + "456-shm", prefix + "7-wal"};
    const QStringList keep{prefix,
                           prefix + "a",
                           prefix + "-1",
                           prefix + "3-wal-old",
                           prefix + "5-journal.bak",
                           prefix + "4/child",
                           prefix + "4/filesystem.sqlite3.new.9",
                           db + "-keep",
                           db + ".other.new.8",
                           root.filePath("unrelated")};
    for (const auto &file : leftovers + keep + QStringList{db})
      QVERIFY(writeFile(file, QByteArrayLiteral("synthetic")));
    const auto link = prefix + QStringLiteral("42");
    QVERIFY(QFile::link(keep.last(), link));
    if (atStart) {
      QVERIFY2(startService(root.path()), qPrintable(processError_));
    } else {
      const auto reply =
          searchCall(bus_, QStringLiteral("DeleteFilesystemIndex"));
      QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
      QCOMPARE(reply.arguments().first().toString(),
               QStringLiteral("accepted"));
      QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(db), 2000);
    }
    QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(leftovers.first()), 2000);
    QVERIFY2(stopService(), qPrintable(processError_));
    QCOMPARE(QFileInfo::exists(db), atStart);
    for (const auto &file : leftovers)
      QVERIFY(!QFileInfo::exists(file));
    for (const auto &file : keep)
      QVERIFY(QFileInfo::exists(file));
    QVERIFY(QFileInfo(link).isSymLink());
    QCOMPARE(QFileInfo(link).symLinkTarget(), keep.last());
  }

  void cleanupRefusesSymlinkedParent() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto other = root.filePath(QStringLiteral("elsewhere"));
    const auto member = other + QStringLiteral("/filesystem.sqlite3.new.1");
    QVERIFY(writeFile(member, QByteArrayLiteral("synthetic")));
    const auto parent = root.filePath(QStringLiteral("cache/hyprshelld"));
    QVERIFY(QDir().mkpath(parent));
    QVERIFY(QFile::link(other, parent + QStringLiteral("/searchd")));
    QVERIFY2(startService(root.path()), qPrintable(processError_));
    const auto reply =
        searchCall(bus_, QStringLiteral("DeleteFilesystemIndex"));
    QCOMPARE(reply.arguments().first().toString(), QStringLiteral("accepted"));
    const auto status = [&] {
      return searchCall(bus_, QStringLiteral("GetFilesystemIndexState"))
          .arguments()
          .value(0)
          .toString();
    };
    QTRY_COMPARE_WITH_TIMEOUT(status(), QStringLiteral("failed"), 3000);
    QVERIFY(QFileInfo::exists(member));
    QVERIFY2(stopService(), qPrintable(processError_));
  }

  void isolatedProductionProcessServesCatalog() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY2(bus_.registerObject(configObjectPath, &configFixture_,
                                 QDBusConnection::ExportAllProperties),
             qPrintable(bus_.lastError().message()));
    QVERIFY2(bus_.registerService(configBusName),
             qPrintable(bus_.lastError().message()));
    QVERIFY2(startService(root.path()), qPrintable(processError_));

    QDBusMessage state;
    bool favoritesObserved = false;
    QElapsedTimer readyTimer;
    readyTimer.start();
    while (readyTimer.elapsed() < 10000) {
      state = searchCall(bus_, QStringLiteral("GetApplicationCatalogState"));
      if (usableState(state)) {
        const auto generation = state.arguments().at(1).toULongLong();
        const auto favorites =
            searchCall(bus_, QStringLiteral("ListApplications"),
                       {
                           QVariant::fromValue<qulonglong>(generation),
                           QStringLiteral("favorites"),
                           0U,
                           64U,
                       });
        if (favorites.type() == QDBusMessage::ReplyMessage &&
            favorites.arguments().size() == 4) {
          const auto rows = qdbus_cast<HyprShelld::Search1::ApplicationRows>(
              favorites.arguments().at(0));
          if (rows.size() == 1 && rows.first().desktopId == desktopId) {
            favoritesObserved = true;
            break;
          }
        }
      }
      if (process_.state() == QProcess::NotRunning)
        break;
      QTest::qWait(20);
    }
    QVERIFY2(usableState(state) && favoritesObserved,
             qPrintable(QStringLiteral("Catalog did not become usable: %1\n%2")
                            .arg(state.type() == QDBusMessage::ErrorMessage
                                     ? state.errorName()
                                     : QStringLiteral("bad state"),
                                 QString::fromUtf8(process_.readAll()))));
    const auto initialStatus = state.arguments().at(0).toString();
    const auto initialGeneration = state.arguments().at(1).toULongLong();
    const auto initialError = state.arguments().at(2).toString();
    if (initialStatus == QStringLiteral("ready")) {
      QCOMPARE(initialError, QStringLiteral("none"));
    } else {
      QCOMPARE(initialError, QStringLiteral("monitor-unavailable"));
    }

    // Config1 deliberately exports no Search tuple in this fixture. Searchd
    // must fail the opt-in providers closed without touching its private
    // index location, while the existing installed-application primitives
    // below remain usable for Favorites management and launcher composition.
    const auto filesystemState =
        searchCall(bus_, QStringLiteral("GetFilesystemIndexState"));
    QCOMPARE(filesystemState.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(filesystemState.arguments().size(), 12);
    QCOMPARE(filesystemState.arguments().at(0).toString(),
             QStringLiteral("off"));
    QCOMPARE(filesystemState.arguments().at(1).toULongLong(), 0ULL);
    QCOMPARE(filesystemState.arguments().at(2).toULongLong(), 0ULL);
    QCOMPARE(filesystemState.arguments().at(5).toULongLong(), 0ULL);
    QCOMPARE(filesystemState.arguments().at(6).toULongLong(), 0ULL);
    const auto rootHealth =
        qdbus_cast<HyprShelld::Search1::FilesystemRootHealthRows>(
            filesystemState.arguments().at(10));
    QVERIFY(rootHealth.isEmpty());
    QCOMPARE(filesystemState.arguments().at(11).toString(),
             QStringLiteral("configuration-unavailable"));
    QVERIFY(!QFileInfo::exists(root.path() +
                               QStringLiteral("/cache/hyprshelld/searchd")));

    const auto webState = searchCall(bus_, QStringLiteral("GetWebSearchState"));
    QCOMPARE(webState.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(webState.arguments().size(), 4);
    QCOMPARE(webState.arguments().at(0).toString(),
             QStringLiteral("unavailable"));
    QVERIFY(!webState.arguments().at(1).toBool());
    QVERIFY(webState.arguments().at(2).toString().isEmpty());
    QCOMPARE(webState.arguments().at(3).toULongLong(), 0ULL);

    const auto browse =
        searchCall(bus_, QStringLiteral("ListApplications"),
                   {
                       QVariant::fromValue<qulonglong>(initialGeneration),
                       QStringLiteral("all"),
                       0U,
                       64U,
                   });
    QVERIFY2(browse.type() == QDBusMessage::ReplyMessage,
             qPrintable(browse.errorName()));
    QCOMPARE(browse.arguments().size(), 4);
    const auto applications = qdbus_cast<HyprShelld::Search1::ApplicationRows>(
        browse.arguments().at(0));
    QCOMPARE(applications.size(), 1);
    QCOMPARE(applications.first().desktopId, desktopId);
    QCOMPARE(applications.first().name, applicationName);
    QCOMPARE(applications.first().genericName,
             QStringLiteral("Isolated Test Application"));
    QCOMPARE(applications.first().comment,
             QStringLiteral("Private XDG catalog fixture"));
    QCOMPARE(applications.first().iconName,
             QStringLiteral("utilities-terminal"));
    QVERIFY(!applications.first().hasActions);
    QCOMPARE(browse.arguments().at(1).toULongLong(), initialGeneration);
    QCOMPARE(browse.arguments().at(2).toUInt(), 1U);
    QVERIFY(!browse.arguments().at(3).toBool());

    const auto query =
        searchCall(bus_, QStringLiteral("QueryApplications"),
                   {
                       QStringLiteral("production-process-smoke"),
                       QVariant::fromValue<qulonglong>(initialGeneration),
                       QStringLiteral("HyprShelld"),
                       QStringLiteral("all"),
                       64U,
                   },
                   10000);
    QVERIFY2(query.type() == QDBusMessage::ReplyMessage,
             qPrintable(query.errorName()));
    QCOMPARE(query.arguments().size(), 2);
    const auto results = qdbus_cast<HyprShelld::Search1::ApplicationQueryRows>(
        query.arguments().at(0));
    QCOMPARE(results.size(), 1);
    QCOMPARE(results.first().desktopId, desktopId);
    QCOMPARE(results.first().name, applicationName);
    QCOMPARE(results.first().matchClass, QStringLiteral("name-prefix"));
    QCOMPARE(results.first().matchField, QStringLiteral("name"));
    QCOMPARE(query.arguments().at(1).toULongLong(), initialGeneration);

    const auto refreshed = searchCall(
        bus_, QStringLiteral("RefreshApplicationCatalog"), {}, 10000);
    QVERIFY2(usableState(refreshed),
             qPrintable(refreshed.type() == QDBusMessage::ErrorMessage
                            ? refreshed.errorName()
                            : QStringLiteral("bad refresh")));
    QVERIFY(refreshed.arguments().at(1).toULongLong() > initialGeneration);

    QDBusInterface introspection(
        busName, objectPath,
        QStringLiteral("org.freedesktop.DBus.Introspectable"), bus_);
    const QDBusReply<QString> liveXml =
        introspection.call(QStringLiteral("Introspect"));
    QVERIFY2(liveXml.isValid(), qPrintable(liveXml.error().message()));
    QString sourceError;
    QString liveError;
    const auto sourceDescription =
        describeInterfaceFile(contractPath_, sourceError);
    const auto liveDescription = describeInterface(liveXml.value(), liveError);
    QVERIFY2(sourceError.isEmpty(), qPrintable(sourceError));
    QVERIFY2(liveError.isEmpty(), qPrintable(liveError));
    QVERIFY(!sourceDescription.isEmpty());
    QCOMPARE(liveDescription, sourceDescription);

    QVERIFY2(stopService(), qPrintable(processError_));
  }

private:
  bool startService(const QString &root) {
    stopService();
    processError_.clear();

    const auto home = root + QStringLiteral("/home");
    const auto dataHome = root + QStringLiteral("/data");
    const auto dataDirs = root + QStringLiteral("/system-data");
    const auto configHome = root + QStringLiteral("/config");
    const auto configDirs = root + QStringLiteral("/system-config");
    const auto cacheHome = root + QStringLiteral("/cache");
    const auto stateHome = root + QStringLiteral("/state");
    const auto runtimeDir = root + QStringLiteral("/runtime");
    const auto emptyPath = root + QStringLiteral("/bin");
    for (const auto &directory : {
             home,
             dataHome,
             dataDirs,
             configHome,
             configDirs,
             cacheHome,
             stateHome,
             runtimeDir,
             emptyPath,
         }) {
      if (!QDir().mkpath(directory)) {
        processError_ = QStringLiteral("Cannot create %1").arg(directory);
        return false;
      }
    }
    if (!QFile::setPermissions(runtimeDir, QFileDevice::ReadOwner |
                                               QFileDevice::WriteOwner |
                                               QFileDevice::ExeOwner)) {
      processError_ = QStringLiteral("Cannot secure runtime dir");
      return false;
    }

    const auto desktopPath =
        dataHome + QStringLiteral("/applications/") + desktopId;
    static const QByteArray desktopEntry =
        QByteArrayLiteral("[Desktop Entry]\n"
                          "Type=Application\n"
                          "Name=HyprShelld Isolated Smoke\n"
                          "GenericName=Isolated Test Application\n"
                          "Comment=Private XDG catalog fixture\n"
                          "Keywords=hyprshelld;isolated;smoke;\n"
                          "Categories=Utility;\n"
                          "Icon=utilities-terminal\n"
                          "Exec=/usr/bin/true --hyprshelld-not-invoked\n"
                          "NoDisplay=false\n"
                          "Terminal=false\n");
    if (!writeFile(desktopPath, desktopEntry)) {
      processError_ = QStringLiteral("Cannot write isolated Desktop Entry");
      return false;
    }

    QProcessEnvironment environment;
    const auto sessionBus = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
    if (sessionBus.isEmpty()) {
      processError_ =
          QStringLiteral("A surrounding private session bus is required");
      return false;
    }
    environment.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), sessionBus);
    environment.insert(QStringLiteral("HOME"), home);
    environment.insert(QStringLiteral("XDG_DATA_HOME"), dataHome);
    environment.insert(QStringLiteral("XDG_DATA_DIRS"), dataDirs);
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"), configHome);
    environment.insert(QStringLiteral("XDG_CONFIG_DIRS"), configDirs);
    environment.insert(QStringLiteral("XDG_CACHE_HOME"), cacheHome);
    environment.insert(QStringLiteral("XDG_STATE_HOME"), stateHome);
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtimeDir);
    environment.insert(QStringLiteral("XDG_CURRENT_DESKTOP"),
                       QStringLiteral("Hyprland"));
    environment.insert(QStringLiteral("PATH"), emptyPath);
    environment.insert(QStringLiteral("GIO_USE_VFS"), QStringLiteral("local"));
    environment.insert(QStringLiteral("GSETTINGS_BACKEND"),
                       QStringLiteral("memory"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LANGUAGE"), QStringLiteral("C"));

    process_.setProcessEnvironment(environment);
    process_.setProgram(executable_);
    process_.setProcessChannelMode(QProcess::MergedChannels);
    process_.start();
    if (!process_.waitForStarted(3000)) {
      processError_ = process_.errorString();
      return false;
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
      if (process_.state() == QProcess::NotRunning) {
        processError_ = QString::fromUtf8(process_.readAll());
        return false;
      }
      const auto registered = bus_.interface()->isServiceRegistered(busName);
      if (registered.isValid() && registered.value())
        return true;
      QTest::qWait(20);
    }
    processError_ = QStringLiteral("Timed out waiting for Search1 service: %1")
                        .arg(QString::fromUtf8(process_.readAll()));
    return false;
  }

  bool stopService() {
    if (process_.state() != QProcess::NotRunning) {
      process_.terminate();
      if (!process_.waitForFinished(3000)) {
        process_.kill();
        process_.waitForFinished(3000);
        processError_ = QStringLiteral("Search1 required a forced kill: %1")
                            .arg(QString::fromUtf8(process_.readAll()));
        return false;
      }
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 1000) {
      const auto registered = bus_.interface()->isServiceRegistered(busName);
      if (!registered.isValid() || !registered.value())
        return true;
      QTest::qWait(10);
    }
    processError_ = QStringLiteral(
        "Search1 bus name remained registered after termination");
    return false;
  }

  QString executable_;
  QString contractPath_;
  QString processError_;
  QDBusConnection bus_ = QDBusConnection::sessionBus();
  ProcessConfigFixture configFixture_;
  QProcess process_;
};

QTEST_GUILESS_MAIN(SearchdProcessTest)

#include "searchd_process_test.moc"
