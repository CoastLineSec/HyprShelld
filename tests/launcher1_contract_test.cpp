#include "launchd/launcher1_dbus_types.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QFile>
#include <QStringList>
#include <QVariant>
#include <QXmlStreamReader>
#include <QtTest>

#include <optional>

#ifndef HYPRSHELLD_LAUNCHER1_XML
#error "HYPRSHELLD_LAUNCHER1_XML must name the authoritative Launcher1 XML"
#endif

namespace {

const QString launcher1Xml = QStringLiteral(HYPRSHELLD_LAUNCHER1_XML);
const QString echoPath =
    QStringLiteral("/org/hyprshelld/Launcher1ContractEcho");
const QString echoInterface =
    QStringLiteral("org.hyprshelld.Launcher1ContractEcho");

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

class Launcher1ContractEcho final : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Launcher1ContractEcho")

public slots:
  HyprShelld::Launcher1::ApplicationRows EchoApplicationRows(
      const HyprShelld::Launcher1::ApplicationRows &rows) const {
    return rows;
  }

  HyprShelld::Launcher1::QueryRows
  EchoQueryRows(const HyprShelld::Launcher1::QueryRows &rows) const {
    return rows;
  }

  HyprShelld::Launcher1::ActionRows
  EchoActionRows(const HyprShelld::Launcher1::ActionRows &rows) const {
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

class Launcher1ContractTest final : public QObject {
  Q_OBJECT

private slots:
  void exactXmlAbi() {
    QString error;
    const auto actual = describeContract(launcher1Xml, error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QStringList expected{
        QStringLiteral("node=/org/hyprshelld/Launcher1"),
        QStringLiteral("interface=org.hyprshelld.Launcher1"),
        QStringLiteral("method=GetCatalogState"),
        QStringLiteral("arg=method:GetCatalogState:status:s:out"),
        QStringLiteral("arg=method:GetCatalogState:generation:t:out"),
        QStringLiteral("arg=method:GetCatalogState:errorCode:s:out"),
        QStringLiteral("method=RefreshCatalog"),
        QStringLiteral("arg=method:RefreshCatalog:status:s:out"),
        QStringLiteral("arg=method:RefreshCatalog:generation:t:out"),
        QStringLiteral("arg=method:RefreshCatalog:errorCode:s:out"),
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
            "QtTypeName.Out0:HyprShelld::Launcher1::ApplicationRows"),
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
            "QtTypeName.Out0:HyprShelld::Launcher1::QueryRows"),
        QStringLiteral("method=CancelQuery"),
        QStringLiteral("arg=method:CancelQuery:requestId:s:in"),
        QStringLiteral("method=ListActions"),
        QStringLiteral("arg=method:ListActions:expectedGeneration:t:in"),
        QStringLiteral("arg=method:ListActions:desktopId:s:in"),
        QStringLiteral("arg=method:ListActions:actions:a(sss):out"),
        QStringLiteral("arg=method:ListActions:generation:t:out"),
        QStringLiteral("annotation=method:ListActions:org.qtproject.QtDBus."
                       "QtTypeName.Out0:HyprShelld::Launcher1::ActionRows"),
        QStringLiteral("method=Activate"),
        QStringLiteral("arg=method:Activate:expectedGeneration:t:in"),
        QStringLiteral("arg=method:Activate:desktopId:s:in"),
        QStringLiteral("arg=method:Activate:actionId:s:in"),
        QStringLiteral("arg=method:Activate:activationToken:s:in"),
        QStringLiteral("arg=method:Activate:status:s:out"),
        QStringLiteral("signal=CatalogChanged"),
        QStringLiteral("arg=signal:CatalogChanged:status:s:"),
        QStringLiteral("arg=signal:CatalogChanged:generation:t:"),
        QStringLiteral("arg=signal:CatalogChanged:errorCode:s:"),
    };
    QCOMPARE(actual, expected);
  }

  void rowListTypesRoundTripAcrossDbus() {
    using namespace HyprShelld::Launcher1;

    const auto applicationRowType = qDBusRegisterMetaType<ApplicationRow>();
    const auto applicationRowsType = qDBusRegisterMetaType<ApplicationRows>();
    const auto queryRowType = qDBusRegisterMetaType<QueryRow>();
    const auto queryRowsType = qDBusRegisterMetaType<QueryRows>();
    const auto actionRowType = qDBusRegisterMetaType<ActionRow>();
    const auto actionRowsType = qDBusRegisterMetaType<ActionRows>();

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
    const QueryRows queryRows{{
        .desktopId = QStringLiteral("org.example.Editor.desktop"),
        .name = QStringLiteral("Editor"),
        .genericName = QStringLiteral("Text Editor"),
        .comment = QStringLiteral("Edits text"),
        .iconName = QStringLiteral("org-example-editor"),
        .hasActions = true,
        .matchClass = QStringLiteral("name-prefix"),
        .matchField = QStringLiteral("name"),
    }};
    const ActionRows actionRows{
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

    auto bus = QDBusConnection::sessionBus();
    QVERIFY2(bus.isConnected(), qPrintable(bus.lastError().message()));
    Launcher1ContractEcho echo;
    QVERIFY2(
        bus.registerObject(echoPath, &echo, QDBusConnection::ExportAllSlots),
        qPrintable(bus.lastError().message()));

    QString error;
    const auto decodedApplications = roundTripRows(
        bus, QStringLiteral("EchoApplicationRows"), applicationRows, error);
    QVERIFY2(decodedApplications.has_value(), qPrintable(error));
    QCOMPARE(*decodedApplications, applicationRows);

    const auto decodedQueries =
        roundTripRows(bus, QStringLiteral("EchoQueryRows"), queryRows, error);
    QVERIFY2(decodedQueries.has_value(), qPrintable(error));
    QCOMPARE(*decodedQueries, queryRows);

    const auto decodedActions =
        roundTripRows(bus, QStringLiteral("EchoActionRows"), actionRows, error);
    QVERIFY2(decodedActions.has_value(), qPrintable(error));
    QCOMPARE(*decodedActions, actionRows);
    bus.unregisterObject(echoPath);
  }

  void criticalDocumentationPromisesAreLocked() {
    const auto documentation = [](const QString &method) {
      QString error;
      const auto result = methodDocumentation(launcher1Xml, method, error);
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

    const auto state = documentation(QStringLiteral("GetCatalogState"));
    require(state, QStringLiteral("generation is zero"));
    require(state, QStringLiteral("degraded"));
    require(state, QStringLiteral("monitor-unavailable"));

    const auto refresh = documentation(QStringLiteral("RefreshCatalog"));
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
    require(query, QStringLiteral("sixteen globally"));
    require(query, QStringLiteral("match offsets are deliberately private"));

    const auto cancel = documentation(QStringLiteral("CancelQuery"));
    require(cancel, QStringLiteral("idempotent success"));
    require(cancel, QStringLiteral("RequestCanceled"));
    require(cancel, QStringLiteral("Error.InvalidRequest"));

    const auto actions = documentation(QStringLiteral("ListActions"));
    require(actions, QStringLiteral("at most 64 rows"));
    require(actions, QStringLiteral("Action IDs are at most 256"));
    require(actions, QStringLiteral("safe themed-icon names are at most 512"));
    require(actions, QStringLiteral("icon field is optional"));
    require(actions, QStringLiteral("no action-icon accessor"));
    require(actions,
            QStringLiteral("does not parse Desktop Entry action groups again"));

    const auto activate = documentation(QStringLiteral("Activate"));
    require(activate, QStringLiteral("bounded to 512, 256, and 4096"));
    require(activate, QStringLiteral("well-formed"));
    require(activate, QStringLiteral("no control characters"));
    require(activate, QStringLiteral("No arbitrary command"));
    require(activate, QStringLiteral("token is never echoed or logged"));
    require(activate, QStringLiteral("accepted, catalog-unavailable"));
    require(activate, QStringLiteral("activation-context-unavailable"));
    require(activate, QStringLiteral("Only malformed inputs are D-Bus errors"));
  }
};

QTEST_MAIN(Launcher1ContractTest)

#include "launcher1_contract_test.moc"
