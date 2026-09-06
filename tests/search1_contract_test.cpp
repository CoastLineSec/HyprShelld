#include "searchd/search1_dbus_types.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QFile>
#include <QStringList>
#include <QVariant>
#include <QXmlStreamReader>
#include <QtTest>

#include <optional>

#ifndef HYPRSHELLD_SEARCH1_XML
#error "HYPRSHELLD_SEARCH1_XML must name the authoritative Search1 XML"
#endif

namespace {

const QString search1Xml = QStringLiteral(HYPRSHELLD_SEARCH1_XML);
const QString echoPath = QStringLiteral("/org/hyprshelld/Search1ContractEcho");
const QString echoInterface =
    QStringLiteral("org.hyprshelld.Search1ContractEcho");

QString attribute(const QXmlStreamReader &xml, const char16_t *name) {
  return xml.attributes().value(QStringView(name)).toString();
}

QStringList describeContract(const QString &path, QString &error) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    error = file.errorString();
    return {};
  }

  QXmlStreamReader xml(&file);
  QStringList description;
  QString memberKind;
  QString memberName;
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const auto element = xml.name();
      if (element == u"node") {
        description.append(
            QStringLiteral("node=%1").arg(attribute(xml, u"name")));
      } else if (element == u"interface") {
        description.append(
            QStringLiteral("interface=%1").arg(attribute(xml, u"name")));
      } else if (element == u"property") {
        memberKind = QStringLiteral("property");
        memberName = attribute(xml, u"name");
        description.append(QStringLiteral("property=%1:%2:%3")
                               .arg(memberName, attribute(xml, u"type"),
                                    attribute(xml, u"access")));
      } else if (element == u"method" || element == u"signal") {
        memberKind = element.toString();
        memberName = attribute(xml, u"name");
        description.append(QStringLiteral("%1=%2").arg(memberKind, memberName));
      } else if (element == u"arg") {
        description.append(
            QStringLiteral("arg=%1:%2:%3:%4:%5")
                .arg(memberKind, memberName, attribute(xml, u"name"),
                     attribute(xml, u"type"), attribute(xml, u"direction")));
      } else if (element == u"annotation") {
        description.append(QStringLiteral("annotation=%1:%2:%3:%4")
                               .arg(memberKind, memberName,
                                    attribute(xml, u"name"),
                                    attribute(xml, u"value")));
      }
    } else if (xml.isEndElement()) {
      const auto element = xml.name();
      if (element == u"property" || element == u"method" ||
          element == u"signal") {
        memberKind.clear();
        memberName.clear();
      }
    }
  }

  if (xml.hasError()) {
    error = xml.errorString();
    return {};
  }
  error.clear();
  return description;
}

QString readTextFile(const QString &path, QString &error) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    error = file.errorString();
    return {};
  }
  error.clear();
  return QString::fromUtf8(file.readAll());
}

QString methodDocumentation(const QString &path, const QString &methodName,
                            QString &error) {
  const auto document = readTextFile(path, error);
  if (!error.isEmpty())
    return {};

  const auto marker = QStringLiteral("<method name=\"%1\"").arg(methodName);
  const auto methodOffset = document.indexOf(marker);
  if (methodOffset < 0) {
    error = QStringLiteral("Method %1 was not found").arg(methodName);
    return {};
  }

  const auto commentEnd =
      document.lastIndexOf(QStringLiteral("-->"), methodOffset);
  const auto commentStart =
      document.lastIndexOf(QStringLiteral("<!--"), commentEnd);
  if (commentStart < 0 || commentEnd < commentStart) {
    error = QStringLiteral("Method %1 has no documentation").arg(methodName);
    return {};
  }

  const auto between =
      document.mid(commentEnd + 3, methodOffset - commentEnd - 3);
  if (!between.trimmed().isEmpty()) {
    error = QStringLiteral("Method %1 documentation is not adjacent")
                .arg(methodName);
    return {};
  }

  error.clear();
  return document.mid(commentStart + 4, commentEnd - commentStart - 4)
      .simplified();
}

class Search1ContractEcho final : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Search1ContractEcho")

public slots:
  HyprShelld::Search1::ApplicationRows
  EchoApplicationRows(const HyprShelld::Search1::ApplicationRows &rows) const {
    return rows;
  }

  HyprShelld::Search1::ApplicationQueryRows EchoApplicationQueryRows(
      const HyprShelld::Search1::ApplicationQueryRows &rows) const {
    return rows;
  }

  HyprShelld::Search1::ApplicationActionRows EchoApplicationActionRows(
      const HyprShelld::Search1::ApplicationActionRows &rows) const {
    return rows;
  }

  HyprShelld::Search1::FilesystemSkippedCounts EchoFilesystemSkippedCounts(
      const HyprShelld::Search1::FilesystemSkippedCounts &rows) const {
    return rows;
  }

  HyprShelld::Search1::FilesystemRootHealthRows EchoFilesystemRootHealthRows(
      const HyprShelld::Search1::FilesystemRootHealthRows &rows) const {
    return rows;
  }

  HyprShelld::Search1::FilesystemResultRows EchoFilesystemResultRows(
      const HyprShelld::Search1::FilesystemResultRows &rows) const {
    return rows;
  }

  HyprShelld::Search1::FilesystemActionRows EchoFilesystemActionRows(
      const HyprShelld::Search1::FilesystemActionRows &rows) const {
    return rows;
  }

  HyprShelld::Search1::SettingsResultRows EchoSettingsResultRows(
      const HyprShelld::Search1::SettingsResultRows &rows) const {
    return rows;
  }
};

template <typename Rows>
std::optional<Rows> roundTripRows(const QDBusConnection &bus,
                                  const QString &method, const Rows &expected,
                                  QString &error) {
  auto call = QDBusMessage::createMethodCall(bus.baseService(), echoPath,
                                             echoInterface, method);
  call.setArguments({QVariant::fromValue(expected)});
  const auto reply = bus.call(call, QDBus::BlockWithGui, 3000);
  if (reply.type() != QDBusMessage::ReplyMessage) {
    error = QStringLiteral("%1 failed: %2: %3")
                .arg(method, reply.errorName(), reply.errorMessage());
    return std::nullopt;
  }
  if (reply.arguments().size() != 1) {
    error = QStringLiteral("%1 returned %2 arguments")
                .arg(method)
                .arg(reply.arguments().size());
    return std::nullopt;
  }

  error.clear();
  return qdbus_cast<Rows>(reply.arguments().constFirst());
}

} // namespace

class Search1ContractTest final : public QObject {
  Q_OBJECT

private slots:
  void exactXmlAbi() {
    QString error;
    const auto actual = describeContract(search1Xml, error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QStringList expected{
        QStringLiteral("node=/org/hyprshelld/Search1"),
        QStringLiteral("interface=org.hyprshelld.Search1"),
        QStringLiteral("method=GetApplicationCatalogState"),
        QStringLiteral("arg=method:GetApplicationCatalogState:status:s:out"),
        QStringLiteral(
            "arg=method:GetApplicationCatalogState:generation:t:out"),
        QStringLiteral("arg=method:GetApplicationCatalogState:errorCode:s:out"),
        QStringLiteral("method=RefreshApplicationCatalog"),
        QStringLiteral("arg=method:RefreshApplicationCatalog:status:s:out"),
        QStringLiteral("arg=method:RefreshApplicationCatalog:generation:t:out"),
        QStringLiteral("arg=method:RefreshApplicationCatalog:errorCode:s:out"),
        QStringLiteral("method=ListApplications"),
        QStringLiteral("arg=method:ListApplications:expectedGeneration:t:in"),
        QStringLiteral("arg=method:ListApplications:category:s:in"),
        QStringLiteral("arg=method:ListApplications:offset:u:in"),
        QStringLiteral("arg=method:ListApplications:limit:u:in"),
        QStringLiteral(
            "arg=method:ListApplications:applications:a(sssssb):out"),
        QStringLiteral("arg=method:ListApplications:generation:t:out"),
        QStringLiteral("arg=method:ListApplications:nextOffset:u:out"),
        QStringLiteral("arg=method:ListApplications:hasMore:b:out"),
        QStringLiteral(
            "annotation=method:ListApplications:org.qtproject.QtDBus."
            "QtTypeName.Out0:HyprShelld::Search1::ApplicationRows"),
        QStringLiteral("method=QueryApplications"),
        QStringLiteral("arg=method:QueryApplications:requestId:s:in"),
        QStringLiteral("arg=method:QueryApplications:expectedGeneration:t:in"),
        QStringLiteral("arg=method:QueryApplications:query:s:in"),
        QStringLiteral("arg=method:QueryApplications:category:s:in"),
        QStringLiteral("arg=method:QueryApplications:limit:u:in"),
        QStringLiteral(
            "arg=method:QueryApplications:applications:a(sssssbss):out"),
        QStringLiteral("arg=method:QueryApplications:generation:t:out"),
        QStringLiteral(
            "annotation=method:QueryApplications:org.qtproject.QtDBus."
            "QtTypeName.Out0:HyprShelld::Search1::ApplicationQueryRows"),
        QStringLiteral("method=CancelQuery"),
        QStringLiteral("arg=method:CancelQuery:requestId:s:in"),
        QStringLiteral("method=ListApplicationActions"),
        QStringLiteral(
            "arg=method:ListApplicationActions:expectedGeneration:t:in"),
        QStringLiteral("arg=method:ListApplicationActions:desktopId:s:in"),
        QStringLiteral("arg=method:ListApplicationActions:actions:a(sss):out"),
        QStringLiteral("arg=method:ListApplicationActions:generation:t:out"),
        QStringLiteral(
            "annotation=method:ListApplicationActions:org.qtproject.QtDBus."
            "QtTypeName.Out0:HyprShelld::Search1::ApplicationActionRows"),
        QStringLiteral("method=ActivateApplication"),
        QStringLiteral(
            "arg=method:ActivateApplication:expectedGeneration:t:in"),
        QStringLiteral("arg=method:ActivateApplication:desktopId:s:in"),
        QStringLiteral("arg=method:ActivateApplication:actionId:s:in"),
        QStringLiteral("arg=method:ActivateApplication:activationToken:s:in"),
        QStringLiteral("arg=method:ActivateApplication:status:s:out"),
        QStringLiteral("method=GetFilesystemIndexState"),
        QStringLiteral("arg=method:GetFilesystemIndexState:status:s:out"),
        QStringLiteral(
            "arg=method:GetFilesystemIndexState:configRevision:t:out"),
        QStringLiteral("arg=method:GetFilesystemIndexState:generation:t:out"),
        QStringLiteral("arg=method:GetFilesystemIndexState:indexedFiles:t:out"),
        QStringLiteral(
            "arg=method:GetFilesystemIndexState:indexedFolders:t:out"),
        QStringLiteral("arg=method:GetFilesystemIndexState:"
                       "indexedContentFiles:t:out"),
        QStringLiteral("arg=method:GetFilesystemIndexState:"
                       "indexedMetadataFiles:t:out"),
        QStringLiteral(
            "arg=method:GetFilesystemIndexState:indexSizeBytes:t:out"),
        QStringLiteral("arg=method:GetFilesystemIndexState:"
                       "lastSuccessMilliseconds:x:out"),
        QStringLiteral(
            "arg=method:GetFilesystemIndexState:skippedCounts:a(st):out"),
        QStringLiteral("arg=method:GetFilesystemIndexState:"
                       "rootHealth:a(usttt):out"),
        QStringLiteral("arg=method:GetFilesystemIndexState:errorCode:s:out"),
        QStringLiteral(
            "annotation=method:GetFilesystemIndexState:org.qtproject.QtDBus."
            "QtTypeName.Out9:HyprShelld::Search1::FilesystemSkippedCounts"),
        QStringLiteral(
            "annotation=method:GetFilesystemIndexState:org.qtproject.QtDBus."
            "QtTypeName.Out10:HyprShelld::Search1::FilesystemRootHealthRows"),
        QStringLiteral("method=RescanFilesystemIndex"),
        QStringLiteral("arg=method:RescanFilesystemIndex:status:s:out"),
        QStringLiteral("method=RebuildFilesystemIndex"),
        QStringLiteral("arg=method:RebuildFilesystemIndex:status:s:out"),
        QStringLiteral("method=DeleteFilesystemIndex"),
        QStringLiteral("arg=method:DeleteFilesystemIndex:status:s:out"),
        QStringLiteral("method=QueryFilesystem"),
        QStringLiteral("arg=method:QueryFilesystem:requestId:s:in"),
        QStringLiteral("arg=method:QueryFilesystem:expectedGeneration:t:in"),
        QStringLiteral("arg=method:QueryFilesystem:kind:s:in"),
        QStringLiteral("arg=method:QueryFilesystem:query:s:in"),
        QStringLiteral("arg=method:QueryFilesystem:limit:u:in"),
        QStringLiteral("arg=method:QueryFilesystem:results:a(sssssxxss):out"),
        QStringLiteral("arg=method:QueryFilesystem:generation:t:out"),
        QStringLiteral("arg=method:QueryFilesystem:queryStatus:s:out"),
        QStringLiteral(
            "annotation=method:QueryFilesystem:org.qtproject.QtDBus."
            "QtTypeName.Out0:HyprShelld::Search1::FilesystemResultRows"),
        QStringLiteral("method=ListFilesystemActions"),
        QStringLiteral("arg=method:ListFilesystemActions:requestId:s:in"),
        QStringLiteral("arg=method:ListFilesystemActions:resultId:s:in"),
        QStringLiteral(
            "arg=method:ListFilesystemActions:expectedGeneration:t:in"),
        QStringLiteral("arg=method:ListFilesystemActions:actions:a(ss):out"),
        QStringLiteral(
            "annotation=method:ListFilesystemActions:org.qtproject.QtDBus."
            "QtTypeName.Out0:HyprShelld::Search1::FilesystemActionRows"),
        QStringLiteral("method=ActivateFilesystemResult"),
        QStringLiteral("arg=method:ActivateFilesystemResult:requestId:s:in"),
        QStringLiteral("arg=method:ActivateFilesystemResult:resultId:s:in"),
        QStringLiteral(
            "arg=method:ActivateFilesystemResult:expectedGeneration:t:in"),
        QStringLiteral("arg=method:ActivateFilesystemResult:actionId:s:in"),
        QStringLiteral("arg=method:ActivateFilesystemResult:status:s:out"),
        QStringLiteral("method=QuerySettings"),
        QStringLiteral("arg=method:QuerySettings:requestId:s:in"),
        QStringLiteral("arg=method:QuerySettings:query:s:in"),
        QStringLiteral("arg=method:QuerySettings:limit:u:in"),
        QStringLiteral("arg=method:QuerySettings:results:a(ssssss):out"),
        QStringLiteral(
            "annotation=method:QuerySettings:org.qtproject.QtDBus."
            "QtTypeName.Out0:HyprShelld::Search1::SettingsResultRows"),
        QStringLiteral("method=ActivateSettingsResult"),
        QStringLiteral("arg=method:ActivateSettingsResult:requestId:s:in"),
        QStringLiteral("arg=method:ActivateSettingsResult:resultId:s:in"),
        QStringLiteral("arg=method:ActivateSettingsResult:status:s:out"),
        QStringLiteral("method=GetWebSearchState"),
        QStringLiteral("arg=method:GetWebSearchState:status:s:out"),
        QStringLiteral("arg=method:GetWebSearchState:enabled:b:out"),
        QStringLiteral("arg=method:GetWebSearchState:engine:s:out"),
        QStringLiteral("arg=method:GetWebSearchState:configRevision:t:out"),
        QStringLiteral("method=ActivateWebSearch"),
        QStringLiteral("arg=method:ActivateWebSearch:engine:s:in"),
        QStringLiteral("arg=method:ActivateWebSearch:query:s:in"),
        QStringLiteral("arg=method:ActivateWebSearch:status:s:out"),
        QStringLiteral("signal=ApplicationCatalogChanged"),
        QStringLiteral("arg=signal:ApplicationCatalogChanged:status:s:"),
        QStringLiteral("arg=signal:ApplicationCatalogChanged:generation:t:"),
        QStringLiteral("arg=signal:ApplicationCatalogChanged:errorCode:s:"),
        QStringLiteral("signal=FilesystemIndexChanged"),
        QStringLiteral("arg=signal:FilesystemIndexChanged:status:s:"),
        QStringLiteral("arg=signal:FilesystemIndexChanged:configRevision:t:"),
        QStringLiteral("arg=signal:FilesystemIndexChanged:generation:t:"),
        QStringLiteral("arg=signal:FilesystemIndexChanged:indexedFiles:t:"),
        QStringLiteral("arg=signal:FilesystemIndexChanged:indexedFolders:t:"),
        QStringLiteral(
            "arg=signal:FilesystemIndexChanged:indexedContentFiles:t:"),
        QStringLiteral(
            "arg=signal:FilesystemIndexChanged:indexedMetadataFiles:t:"),
        QStringLiteral("arg=signal:FilesystemIndexChanged:indexSizeBytes:t:"),
        QStringLiteral("arg=signal:FilesystemIndexChanged:"
                       "lastSuccessMilliseconds:x:"),
        QStringLiteral(
            "arg=signal:FilesystemIndexChanged:skippedCounts:a(st):"),
        QStringLiteral(
            "arg=signal:FilesystemIndexChanged:rootHealth:a(usttt):"),
        QStringLiteral("arg=signal:FilesystemIndexChanged:errorCode:s:"),
        QStringLiteral(
            "annotation=signal:FilesystemIndexChanged:org.qtproject.QtDBus."
            "QtTypeName.Out9:HyprShelld::Search1::FilesystemSkippedCounts"),
        QStringLiteral(
            "annotation=signal:FilesystemIndexChanged:org.qtproject.QtDBus."
            "QtTypeName.Out10:HyprShelld::Search1::FilesystemRootHealthRows"),
        QStringLiteral("signal=WebSearchChanged"),
        QStringLiteral("arg=signal:WebSearchChanged:status:s:"),
        QStringLiteral("arg=signal:WebSearchChanged:enabled:b:"),
        QStringLiteral("arg=signal:WebSearchChanged:engine:s:"),
        QStringLiteral("arg=signal:WebSearchChanged:configRevision:t:"),
    };
    QCOMPARE(actual, expected);
  }

  void rowListTypesRoundTripAcrossDbus() {
    using namespace HyprShelld::Search1;

    const auto applicationRowType = qDBusRegisterMetaType<ApplicationRow>();
    const auto applicationRowsType = qDBusRegisterMetaType<ApplicationRows>();
    const auto queryRowType = qDBusRegisterMetaType<ApplicationQueryRow>();
    const auto queryRowsType = qDBusRegisterMetaType<ApplicationQueryRows>();
    const auto actionRowType = qDBusRegisterMetaType<ApplicationActionRow>();
    const auto actionRowsType = qDBusRegisterMetaType<ApplicationActionRows>();
    const auto skippedRowType = qDBusRegisterMetaType<FilesystemSkippedCount>();
    const auto skippedRowsType =
        qDBusRegisterMetaType<FilesystemSkippedCounts>();
    const auto rootHealthRowType =
        qDBusRegisterMetaType<FilesystemRootHealthRow>();
    const auto rootHealthRowsType =
        qDBusRegisterMetaType<FilesystemRootHealthRows>();
    const auto filesystemRowType = qDBusRegisterMetaType<FilesystemResultRow>();
    const auto filesystemRowsType =
        qDBusRegisterMetaType<FilesystemResultRows>();
    const auto filesystemActionType =
        qDBusRegisterMetaType<FilesystemActionRow>();
    const auto filesystemActionsType =
        qDBusRegisterMetaType<FilesystemActionRows>();
    const auto settingsResultType = qDBusRegisterMetaType<SettingsResultRow>();
    const auto settingsResultsType =
        qDBusRegisterMetaType<SettingsResultRows>();

    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(applicationRowType)),
             QByteArrayLiteral("(sssssb)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(applicationRowsType)),
             QByteArrayLiteral("a(sssssb)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(queryRowType)),
             QByteArrayLiteral("(sssssbss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(queryRowsType)),
             QByteArrayLiteral("a(sssssbss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(actionRowType)),
             QByteArrayLiteral("(sss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(actionRowsType)),
             QByteArrayLiteral("a(sss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(skippedRowType)),
             QByteArrayLiteral("(st)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(skippedRowsType)),
             QByteArrayLiteral("a(st)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(rootHealthRowType)),
             QByteArrayLiteral("(usttt)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(rootHealthRowsType)),
             QByteArrayLiteral("a(usttt)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(filesystemRowType)),
             QByteArrayLiteral("(sssssxxss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(filesystemRowsType)),
             QByteArrayLiteral("a(sssssxxss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(filesystemActionType)),
             QByteArrayLiteral("(ss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(filesystemActionsType)),
             QByteArrayLiteral("a(ss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(settingsResultType)),
             QByteArrayLiteral("(ssssss)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(settingsResultsType)),
             QByteArrayLiteral("a(ssssss)"));

    const ApplicationRows applicationRows{
        {
            .desktopId = QStringLiteral("org.example.Editor.desktop"),
            .name = QStringLiteral("Editor"),
            .genericName = QStringLiteral("Text Editor"),
            .comment = QStringLiteral("Edits text"),
            .iconName = QStringLiteral("org-example-editor"),
            .hasActions = true,
        },
        {
            .desktopId = QStringLiteral("org.example.Viewer.desktop"),
            .name = QStringLiteral("Viewer"),
            .genericName = {},
            .comment = {},
            .iconName = {},
            .hasActions = false,
        },
    };
    const ApplicationQueryRows queryRows{{
        .desktopId = QStringLiteral("org.example.Editor.desktop"),
        .name = QStringLiteral("Editor"),
        .genericName = QStringLiteral("Text Editor"),
        .comment = QStringLiteral("Edits text"),
        .iconName = QStringLiteral("org-example-editor"),
        .hasActions = true,
        .matchClass = QStringLiteral("name-prefix"),
        .matchField = QStringLiteral("name"),
    }};
    const ApplicationActionRows actionRows{
        {
            .id = QStringLiteral("NewWindow"),
            .name = QStringLiteral("New Window"),
            .iconName = QStringLiteral("window-new"),
        },
        {
            .id = QStringLiteral("Private"),
            .name = QStringLiteral("Private Window"),
            .iconName = {},
        },
    };
    const FilesystemSkippedCounts skippedRows{
        {QStringLiteral("hidden-entries"), 4},
        {QStringLiteral("access-failures"), 1},
    };
    const FilesystemRootHealthRows rootHealthRows{
        {.configuredRootIndex = 0,
         .status = QStringLiteral("ready"),
         .indexedFiles = 42,
         .indexedFolders = 7,
         .watchedDirectories = 8},
        {.configuredRootIndex = 1,
         .status = QStringLiteral("watch-unavailable"),
         .indexedFiles = 11,
         .indexedFolders = 3,
         .watchedDirectories = 0},
    };
    const FilesystemResultRows filesystemRows{{
        .resultId = QStringLiteral("opaque-result-id"),
        .name = QStringLiteral("notes.txt"),
        .displayLocation = QStringLiteral("/home/example/Documents/work"),
        .relativeParent = QStringLiteral("work"),
        .kind = QStringLiteral("file"),
        .sizeBytes = 42,
        .modificationTimeNanoseconds = 1234,
        .matchField = QStringLiteral("text-markup-content"),
        .excerpt = QStringLiteral("A bounded matched excerpt"),
    }};
    const FilesystemActionRows filesystemActions{
        {QStringLiteral("open"), QStringLiteral("Open")},
        {QStringLiteral("reveal"), QStringLiteral("Show in Folder")},
    };
    const SettingsResultRows settingsResults{{
        .resultId = QStringLiteral("opaque-result-id"),
        .title = QStringLiteral("Rendering Options"),
        .subtitle = QStringLiteral("Review renderer controls."),
        .iconName = QStringLiteral("video-display"),
        .matchClass = QStringLiteral("exact-title"),
        .matchField = QStringLiteral("title"),
    }};

    auto bus = QDBusConnection::sessionBus();
    QVERIFY2(bus.isConnected(), qPrintable(bus.lastError().message()));
    Search1ContractEcho echo;
    QVERIFY2(
        bus.registerObject(echoPath, &echo, QDBusConnection::ExportAllSlots),
        qPrintable(bus.lastError().message()));

    QString error;
    const auto decodedApplications = roundTripRows(
        bus, QStringLiteral("EchoApplicationRows"), applicationRows, error);
    QVERIFY2(decodedApplications.has_value(), qPrintable(error));
    QCOMPARE(*decodedApplications, applicationRows);

    const auto decodedQueries = roundTripRows(
        bus, QStringLiteral("EchoApplicationQueryRows"), queryRows, error);
    QVERIFY2(decodedQueries.has_value(), qPrintable(error));
    QCOMPARE(*decodedQueries, queryRows);

    const auto decodedActions = roundTripRows(
        bus, QStringLiteral("EchoApplicationActionRows"), actionRows, error);
    QVERIFY2(decodedActions.has_value(), qPrintable(error));
    QCOMPARE(*decodedActions, actionRows);

    const auto decodedSkipped = roundTripRows(
        bus, QStringLiteral("EchoFilesystemSkippedCounts"), skippedRows, error);
    QVERIFY2(decodedSkipped.has_value(), qPrintable(error));
    QCOMPARE(*decodedSkipped, skippedRows);

    const auto decodedRootHealth =
        roundTripRows(bus, QStringLiteral("EchoFilesystemRootHealthRows"),
                      rootHealthRows, error);
    QVERIFY2(decodedRootHealth.has_value(), qPrintable(error));
    QCOMPARE(*decodedRootHealth, rootHealthRows);

    const auto decodedFilesystem = roundTripRows(
        bus, QStringLiteral("EchoFilesystemResultRows"), filesystemRows, error);
    QVERIFY2(decodedFilesystem.has_value(), qPrintable(error));
    QCOMPARE(*decodedFilesystem, filesystemRows);

    const auto decodedFilesystemActions =
        roundTripRows(bus, QStringLiteral("EchoFilesystemActionRows"),
                      filesystemActions, error);
    QVERIFY2(decodedFilesystemActions.has_value(), qPrintable(error));
    QCOMPARE(*decodedFilesystemActions, filesystemActions);

    const auto decodedSettings = roundTripRows(
        bus, QStringLiteral("EchoSettingsResultRows"), settingsResults, error);
    QVERIFY2(decodedSettings.has_value(), qPrintable(error));
    QCOMPARE(*decodedSettings, settingsResults);
    bus.unregisterObject(echoPath);
  }

  void criticalDocumentationPromisesAreLocked() {
    const auto documentation = [](const QString &method) {
      QString error;
      const auto result = methodDocumentation(search1Xml, method, error);
      if (!error.isEmpty()) {
        QTest::qFail(qPrintable(error), __FILE__, __LINE__);
      }
      return result;
    };

    const auto require = [](const QString &document, const QString &text) {
      QVERIFY2(
          document.contains(text),
          qPrintable(QStringLiteral("Missing documentation: %1").arg(text)));
    };

    const auto state =
        documentation(QStringLiteral("GetApplicationCatalogState"));
    require(state, QStringLiteral("generation is zero"));
    require(state, QStringLiteral("degraded"));
    require(state, QStringLiteral("monitor-unavailable"));

    const auto refresh =
        documentation(QStringLiteral("RefreshApplicationCatalog"));
    require(refresh, QStringLiteral("without blocking the D-Bus thread"));
    require(refresh, QStringLiteral("Error.CatalogUnavailable"));
    require(refresh, QStringLiteral("Error.TooManyRequests"));

    const auto browse = documentation(QStringLiteral("ListApplications"));
    require(browse, QStringLiteral("offset is at most 65535"));
    require(browse, QStringLiteral("limit is 1 through 64"));
    require(browse, QStringLiteral("IDs and names are at most 512"));
    require(browse, QStringLiteral("comments at most 2048"));
    require(browse, QStringLiteral("themed-icon names at most 512"));
    require(browse, QStringLiteral("Invalid required display fields omit"));
    require(browse, QStringLiteral("invalid optional fields become empty"));
    require(browse, QStringLiteral("below 4 MiB"));
    require(browse, QStringLiteral("No Exec line"));
    require(browse, QStringLiteral("argv"));
    require(browse, QStringLiteral("working directory"));
    require(browse, QStringLiteral("Desktop Entry source path"));
    require(browse, QStringLiteral("native GIO handle"));

    const auto query = documentation(QStringLiteral("QueryApplications"));
    require(query, QStringLiteral("1-to-128-character ASCII identifier"));
    require(query, QStringLiteral("at most 256 UTF-16 code units"));
    require(query, QStringLiteral("at most 64 normalized Unicode scalars"));
    require(query, QStringLiteral("limit is 1 through 64"));
    require(query, QStringLiteral("four requests per caller"));
    require(query, QStringLiteral("eight application queries"));
    require(query, QStringLiteral("independent bounds and worker pools"));
    require(query, QStringLiteral("explicitly disables application results"));
    require(query, QStringLiteral("ListApplications"));
    require(query, QStringLiteral("configured Favorites remain available"));
    require(query, QStringLiteral("match offsets are deliberately private"));

    const auto cancel = documentation(QStringLiteral("CancelQuery"));
    require(cancel, QStringLiteral("idempotent success"));
    require(cancel, QStringLiteral("RequestCanceled"));
    require(cancel, QStringLiteral("Error.InvalidRequest"));

    const auto actions =
        documentation(QStringLiteral("ListApplicationActions"));
    require(actions, QStringLiteral("at most 64 rows"));
    require(actions, QStringLiteral("Action IDs are at most 256"));
    require(actions, QStringLiteral("safe themed-icon names are at most 512"));
    require(actions, QStringLiteral("icon field is optional"));
    require(actions, QStringLiteral("no action-icon accessor"));
    require(actions,
            QStringLiteral("does not parse Desktop Entry action groups again"));

    const auto activate = documentation(QStringLiteral("ActivateApplication"));
    require(activate, QStringLiteral("bounded to 512, 256, and 4096"));
    require(activate, QStringLiteral("well-formed"));
    require(activate, QStringLiteral("no control characters"));
    require(activate, QStringLiteral("No arbitrary command"));
    require(activate, QStringLiteral("token is never echoed or logged"));
    require(activate, QStringLiteral("accepted, catalog-unavailable"));
    require(activate, QStringLiteral("activation-context-unavailable"));
    require(activate, QStringLiteral("Only malformed inputs are D-Bus errors"));

    const auto filesystemState =
        documentation(QStringLiteral("GetFilesystemIndexState"));
    require(filesystemState,
            QStringLiteral("ready only while its complete recursive"));
    require(filesystemState,
            QStringLiteral("changes-delayed retains a queryable generation"));
    require(filesystemState,
            QStringLiteral("updating retains the previous committed"));
    require(filesystemState,
            QStringLiteral("failed with a nonzero generation"));
    require(filesystemState, QStringLiteral("nonzero generation is queryable"));
    require(filesystemState, QStringLiteral("off always has generation zero"));
    require(filesystemState, QStringLiteral("stored-index evidence"));
    require(filesystemState, QStringLiteral("After a service restart"));
    require(filesystemState, QStringLiteral("contains no path or name"));
    require(filesystemState, QStringLiteral("indexedContentFiles"));
    require(filesystemState, QStringLiteral("indexedMetadataFiles"));
    require(filesystemState, QStringLiteral("at most one path-free row"));
    require(filesystemState, QStringLiteral("configuredRootIndex"));
    require(filesystemState, QStringLiteral("watch-unavailable"));
    require(filesystemState, QStringLiteral("resource-limit"));

    const auto rescan = documentation(QStringLiteral("RescanFilesystemIndex"));
    require(rescan, QStringLiteral("full atomic scan"));
    require(rescan, QStringLiteral("ordinary refresh intent"));
    require(rescan, QStringLiteral("previous committed generation"));
    require(rescan, QStringLiteral("failed replacement"));

    const auto rebuild =
        documentation(QStringLiteral("RebuildFilesystemIndex"));
    require(rebuild, QStringLiteral("fresh serialized cancellable rebuild"));
    require(rebuild, QStringLiteral("same full atomic generation primitive"));
    require(rebuild, QStringLiteral("previous queryable generation"));

    const auto deleteIndex =
        documentation(QStringLiteral("DeleteFilesystemIndex"));
    require(deleteIndex, QStringLiteral("rollback-journal"));
    require(deleteIndex, QStringLiteral("Master-off does not delete"));

    const auto filesystemQuery =
        documentation(QStringLiteral("QueryFilesystem"));
    require(filesystemQuery, QStringLiteral("kind is file or folder"));
    require(filesystemQuery, QStringLiteral("exactly blank query"));
    require(filesystemQuery, QStringLiteral("deterministic indexed browse"));
    require(filesystemQuery, QStringLiteral("limit plus one rows"));
    require(filesystemQuery,
            QStringLiteral("fixed internal candidate ceilings"));
    require(filesystemQuery,
            QStringLiteral("independently of other providers"));
    require(filesystemQuery, QStringLiteral("displayLocation includes"));
    require(filesystemQuery, QStringLiteral("never activation authority"));
    require(filesystemQuery, QStringLiteral("expire"));
    require(filesystemQuery, QStringLiteral("cannot be replaced with a path"));
    require(filesystemQuery, QStringLiteral("media-metadata"));
    require(filesystemQuery, QStringLiteral("embedded-location"));
    require(filesystemQuery, QStringLiteral("user-extended-attribute"));

    const auto filesystemActions =
        documentation(QStringLiteral("ActivateFilesystemResult"));
    require(filesystemActions, QStringLiteral("freshly opened current"));
    require(filesystemActions, QStringLiteral("No arbitrary path"));
    require(filesystemActions, QStringLiteral("URI"));
    require(filesystemActions, QStringLiteral("argv"));

    const auto settingsQuery = documentation(QStringLiteral("QuerySettings"));
    require(settingsQuery, QStringLiteral("independent bounded worker pool"));
    require(settingsQuery, QStringLiteral("without blocking the D-Bus thread"));
    require(settingsQuery, QStringLiteral("cancel the asynchronous request"));
    require(settingsQuery, QStringLiteral("independently of other providers"));
    require(settingsQuery, QStringLiteral("blank for a deterministic browse"));
    require(settingsQuery, QStringLiteral("at most 256 UTF-16 code units"));
    require(settingsQuery, QStringLiteral("limit is 1 through 64"));
    require(settingsQuery,
            QStringLiteral("bound to the caller and request ID"));
    require(settingsQuery, QStringLiteral("expires"));
    require(settingsQuery, QStringLiteral("No route ID"));
    require(settingsQuery, QStringLiteral("anchor ID"));
    require(settingsQuery, QStringLiteral("QML filename"));
    require(settingsQuery, QStringLiteral("object path"));
    require(settingsQuery, QStringLiteral("command"));
    require(settingsQuery, QStringLiteral("URL"));
    require(settingsQuery, QStringLiteral("argv"));

    const auto settingsActivation =
        documentation(QStringLiteral("ActivateSettingsResult"));
    require(settingsActivation, QStringLiteral("live caller/request-bound"));
    require(settingsActivation,
            QStringLiteral("fixed HyprShelld Settings executable"));
    require(settingsActivation, QStringLiteral("exact authored route"));
    require(
        settingsActivation,
        QStringLiteral("accepts no caller-provided destination or command"));
    require(settingsActivation, QStringLiteral("accepted, result-unavailable"));
    require(settingsActivation, QStringLiteral("handler-unavailable"));
    require(settingsActivation, QStringLiteral("rejected"));

    const auto web = documentation(QStringLiteral("ActivateWebSearch"));
    require(web, QStringLiteral("opens nothing until this explicit method"));
    require(web, QStringLiteral("exactly equal"));
    require(web, QStringLiteral("No URL or template is accepted"));
  }
};

QTEST_MAIN(Search1ContractTest)

#include "search1_contract_test.moc"
