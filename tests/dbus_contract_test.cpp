#include "compositord/compositor2_dbus_types.h"

#include <QDBusMetaType>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QXmlStreamReader>
#include <QtTest>

namespace {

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

  return description;
}

void compareContract(const QString &path, const QStringList &expected) {
  QString error;
  const auto actual = describeContract(path, error);

  QVERIFY2(error.isEmpty(), qPrintable(error));
  QCOMPARE(actual, expected);
}

QString readTextFile(const QString &path, QString &error) {
  error.clear();
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    error = file.errorString();
    return {};
  }

  return QString::fromUtf8(file.readAll());
}

QString methodDocumentation(const QString &path, const QString &methodName,
                            QString &error) {
  const auto document = readTextFile(path, error);
  if (!error.isEmpty()) {
    return {};
  }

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

  return document.mid(commentStart + 4, commentEnd - commentStart - 4)
      .simplified();
}

} // namespace

class DbusContractTest final : public QObject {
  Q_OBJECT

private slots:
  void audioContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_AUDIO_XML),
        {
            QStringLiteral("node=/org/hyprshelld/Audio1"),
            QStringLiteral("interface=org.hyprshelld.Audio1"),
            QStringLiteral("method=GetState"),
            QStringLiteral("arg=method:GetState:available:b:out"),
            QStringLiteral("arg=method:GetState:volume:u:out"),
            QStringLiteral("arg=method:GetState:muted:b:out"),
            QStringLiteral("method=GetDecibels"),
            QStringLiteral("arg=method:GetDecibels:supported:b:out"),
            QStringLiteral("arg=method:GetDecibels:gain:d:out"),
            QStringLiteral("signal=DecibelsChanged"),
            QStringLiteral("arg=signal:DecibelsChanged:supported:b:out"),
            QStringLiteral("arg=signal:DecibelsChanged:gain:d:out"),
            QStringLiteral("method=GetDeviceSettings"),
            QStringLiteral("arg=method:GetDeviceSettings:devices:aa{sv}:out"),
            QStringLiteral("annotation=method:GetDeviceSettings:org.qtproject.QtDBus.QtTypeName.Out0:QList<QVariantMap>"),
            QStringLiteral("method=SetDeviceAlias"),
            QStringLiteral("arg=method:SetDeviceAlias:token:s:in"),
            QStringLiteral("arg=method:SetDeviceAlias:alias:s:in"),
            QStringLiteral("method=SetDeviceHidden"),
            QStringLiteral("arg=method:SetDeviceHidden:token:s:in"),
            QStringLiteral("arg=method:SetDeviceHidden:hidden:b:in"),
            QStringLiteral("method=GetServerName"),
            QStringLiteral("arg=method:GetServerName:serverName:s:out"),
            QStringLiteral("method=GetOutputMaximum"),
            QStringLiteral("arg=method:GetOutputMaximum:maximum:u:out"),
            QStringLiteral("method=SetOutputMaximum"),
            QStringLiteral("arg=method:SetOutputMaximum:token:s:in"),
            QStringLiteral("arg=method:SetOutputMaximum:maximum:u:in"),
            QStringLiteral("method=GetShowVirtualDevices"),
            QStringLiteral("arg=method:GetShowVirtualDevices:show:b:out"),
            QStringLiteral("method=SetShowVirtualDevices"),
            QStringLiteral("arg=method:SetShowVirtualDevices:show:b:in"),
            QStringLiteral("method=GetCards"),
            QStringLiteral("arg=method:GetCards:cards:aa{sv}:out"),
            QStringLiteral("annotation=method:GetCards:org.qtproject.QtDBus.QtTypeName.Out0:QList<QVariantMap>"),
            QStringLiteral("method=SetCardEnabled"),
            QStringLiteral("arg=method:SetCardEnabled:token:s:in"),
            QStringLiteral("arg=method:SetCardEnabled:enabled:b:in"),
            QStringLiteral("method=GetMono"),
            QStringLiteral("arg=method:GetMono:supported:b:out"),
            QStringLiteral("arg=method:GetMono:enabled:b:out"),
            QStringLiteral("method=SetMono"),
            QStringLiteral("arg=method:SetMono:enabled:b:in"),
            QStringLiteral("signal=DeviceSettingsChanged"),
            QStringLiteral("signal=CardsChanged"),
            QStringLiteral("signal=MonoChanged"),
            QStringLiteral("method=GetOutputs"),
            QStringLiteral("arg=method:GetOutputs:tokens:as:out"),
            QStringLiteral("arg=method:GetOutputs:labels:as:out"),
            QStringLiteral("arg=method:GetOutputs:selected:s:out"),
            QStringLiteral("method=GetPlaybackApplications"),
            QStringLiteral("arg=method:GetPlaybackApplications:tokens:as:out"),
            QStringLiteral("arg=method:GetPlaybackApplications:labels:as:out"),
            QStringLiteral("arg=method:GetPlaybackApplications:volumes:au:out"),
            QStringLiteral("arg=method:GetPlaybackApplications:muted:ab:out"),
            QStringLiteral("annotation=method:GetPlaybackApplications:org.qtproject.QtDBus.QtTypeName.Out2:QList<uint>"),
            QStringLiteral("annotation=method:GetPlaybackApplications:org.qtproject.QtDBus.QtTypeName.Out3:QList<bool>"),
            QStringLiteral("method=SetApplicationVolume"),
            QStringLiteral("arg=method:SetApplicationVolume:token:s:in"),
            QStringLiteral("arg=method:SetApplicationVolume:level:u:in"),
            QStringLiteral("method=SetApplicationMuted"),
            QStringLiteral("arg=method:SetApplicationMuted:token:s:in"),
            QStringLiteral("arg=method:SetApplicationMuted:muted:b:in"),
            QStringLiteral("signal=PlaybackApplicationsChanged"),
            QStringLiteral("method=SetDefaultOutput"),
            QStringLiteral("arg=method:SetDefaultOutput:token:s:in"),
            QStringLiteral("method=SetVolume"),
            QStringLiteral("arg=method:SetVolume:volume:u:in"),
            QStringLiteral("method=AdjustVolume"),
            QStringLiteral("arg=method:AdjustVolume:delta:i:in"),
            QStringLiteral("method=SetMuted"),
            QStringLiteral("arg=method:SetMuted:muted:b:in"),
            QStringLiteral("method=ToggleMute"),
            QStringLiteral("signal=OutputsChanged"),
            QStringLiteral("signal=StateChanged"),
            QStringLiteral("arg=signal:StateChanged:available:b:out"),
            QStringLiteral("arg=signal:StateChanged:volume:u:out"),
            QStringLiteral("arg=signal:StateChanged:muted:b:out"),
            QStringLiteral("arg=signal:StateChanged:feedback:b:out"),
        });
  }

  void microphoneContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_MICROPHONE_XML),
        {
            QStringLiteral("node=/org/hyprshelld/Microphone1"),
            QStringLiteral("interface=org.hyprshelld.Microphone1"),
            QStringLiteral("method=GetState"),
            QStringLiteral("arg=method:GetState:available:b:out"),
            QStringLiteral("arg=method:GetState:gain:u:out"),
            QStringLiteral("arg=method:GetState:muted:b:out"),
            QStringLiteral("method=GetDecibels"),
            QStringLiteral("arg=method:GetDecibels:supported:b:out"),
            QStringLiteral("arg=method:GetDecibels:gain:d:out"),
            QStringLiteral("signal=DecibelsChanged"),
            QStringLiteral("arg=signal:DecibelsChanged:supported:b:out"),
            QStringLiteral("arg=signal:DecibelsChanged:gain:d:out"),
            QStringLiteral("method=GetDeviceSettings"),
            QStringLiteral("arg=method:GetDeviceSettings:devices:aa{sv}:out"),
            QStringLiteral("annotation=method:GetDeviceSettings:org.qtproject.QtDBus.QtTypeName.Out0:QList<QVariantMap>"),
            QStringLiteral("method=SetDeviceAlias"),
            QStringLiteral("arg=method:SetDeviceAlias:token:s:in"),
            QStringLiteral("arg=method:SetDeviceAlias:alias:s:in"),
            QStringLiteral("method=SetDeviceHidden"),
            QStringLiteral("arg=method:SetDeviceHidden:token:s:in"),
            QStringLiteral("arg=method:SetDeviceHidden:hidden:b:in"),
            QStringLiteral("signal=DeviceSettingsChanged"),
            QStringLiteral("method=GetInputs"),
            QStringLiteral("arg=method:GetInputs:tokens:as:out"),
            QStringLiteral("arg=method:GetInputs:labels:as:out"),
            QStringLiteral("arg=method:GetInputs:selected:s:out"),
            QStringLiteral("method=SetDefaultInput"),
            QStringLiteral("arg=method:SetDefaultInput:token:s:in"),
            QStringLiteral("method=SetGain"),
            QStringLiteral("arg=method:SetGain:gain:u:in"),
            QStringLiteral("method=AdjustGain"),
            QStringLiteral("arg=method:AdjustGain:delta:i:in"),
            QStringLiteral("method=SetMuted"),
            QStringLiteral("arg=method:SetMuted:muted:b:in"),
            QStringLiteral("method=ToggleMute"),
            QStringLiteral("signal=InputsChanged"),
            QStringLiteral("signal=StateChanged"),
            QStringLiteral("arg=signal:StateChanged:available:b:out"),
            QStringLiteral("arg=signal:StateChanged:gain:u:out"),
            QStringLiteral("arg=signal:StateChanged:muted:b:out"),
            QStringLiteral("arg=signal:StateChanged:feedback:b:out"),
        });
  }

  void trayContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_TRAY_XML),
        {
            QStringLiteral("node=/org/hyprshelld/Tray1"),
            QStringLiteral("interface=org.hyprshelld.Tray1"),
            QStringLiteral("method=GetItems"),
            QStringLiteral("arg=method:GetItems:items:a{sv}:out"),
            QStringLiteral("annotation=method:GetItems:org.qtproject.QtDBus.QtTypeName.Out0:QVariantMap"),
            QStringLiteral("method=Activate"),
            QStringLiteral("arg=method:Activate:token:s:in"),
            QStringLiteral("arg=method:Activate:x:i:in"),
            QStringLiteral("arg=method:Activate:y:i:in"),
            QStringLiteral("method=ContextMenu"),
            QStringLiteral("arg=method:ContextMenu:token:s:in"),
            QStringLiteral("arg=method:ContextMenu:x:i:in"),
            QStringLiteral("arg=method:ContextMenu:y:i:in"),
            QStringLiteral("method=GetMenu"),
            QStringLiteral("arg=method:GetMenu:token:s:in"),
            QStringLiteral("arg=method:GetMenu:parentId:i:in"),
            QStringLiteral("arg=method:GetMenu:page:a{sv}:out"),
            QStringLiteral("annotation=method:GetMenu:org.qtproject.QtDBus.QtTypeName.Out0:QVariantMap"),
            QStringLiteral("method=ActivateMenuItem"),
            QStringLiteral("arg=method:ActivateMenuItem:token:s:in"),
            QStringLiteral("arg=method:ActivateMenuItem:revision:s:in"),
            QStringLiteral("arg=method:ActivateMenuItem:id:i:in"),
            QStringLiteral("signal=ItemsChanged"),
            QStringLiteral("signal=MenuChanged"),
            QStringLiteral("arg=signal:MenuChanged:token:s:out"),
        });
  }

  void coordinatorContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_COORDINATOR_XML),
        {
            QStringLiteral("node=/org/hyprshelld/Coordinator1"),
            QStringLiteral("interface=org.hyprshelld.Coordinator1"),
            QStringLiteral("property=Healthy:b:read"),
            QStringLiteral("annotation=property:Healthy:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=FailedUnits:as:read"),
            QStringLiteral("annotation=property:FailedUnits:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=FailureSummary:s:read"),
            QStringLiteral("annotation=property:FailureSummary:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ComponentStates:a{sv}:read"),
            QStringLiteral("annotation=property:ComponentStates:org.qtproject.QtDBus.QtTypeName:QVariantMap"),
            QStringLiteral("annotation=property:ComponentStates:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("method=ControlComponent"),
            QStringLiteral("arg=method:ControlComponent:unitName:s:in"),
            QStringLiteral("arg=method:ControlComponent:action:s:in"),
            QStringLiteral("method=RestartComponent"),
            QStringLiteral("arg=method:RestartComponent:unitName:s:in"),
        });
  }

  void configContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_CONFIG_XML),
        {
            QStringLiteral("node=/org/hyprshelld/Config1"),
            QStringLiteral("interface=org.hyprshelld.Config1"),
            QStringLiteral("property=FontFamily:s:read"),
            QStringLiteral("annotation=property:FontFamily:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=IconTheme:s:read"),
            QStringLiteral("annotation=property:IconTheme:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=LockLoginSettingsJson:s:read"),
            QStringLiteral("annotation=property:LockLoginSettingsJson:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=IdleLockSettingsJson:s:read"),
            QStringLiteral("annotation=property:IdleLockSettingsJson:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TimeShowSeconds:b:read"),
            QStringLiteral("annotation=property:TimeShowSeconds:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("method=SetTimeShowSeconds"),
            QStringLiteral("arg=method:SetTimeShowSeconds:showSeconds:b:in"),
            QStringLiteral("arg=method:SetTimeShowSeconds:revision:t:out"),
            QStringLiteral("method=SetSharedTypography"),
            QStringLiteral("arg=method:SetSharedTypography:fontFamily:s:in"),
            QStringLiteral("arg=method:SetSharedTypography:iconTheme:s:in"),
            QStringLiteral("arg=method:SetSharedTypography:expectedRevision:t:in"),
            QStringLiteral("arg=method:SetSharedTypography:revision:t:out"),
            QStringLiteral("method=ResetSharedTypography"),
            QStringLiteral("arg=method:ResetSharedTypography:expectedRevision:t:in"),
            QStringLiteral("arg=method:ResetSharedTypography:revision:t:out"),
            QStringLiteral("method=SetLockLoginSettings"),
            QStringLiteral("arg=method:SetLockLoginSettings:json:s:in"),
            QStringLiteral("arg=method:SetLockLoginSettings:expectedRevision:t:in"),
            QStringLiteral("arg=method:SetLockLoginSettings:revision:t:out"),
            QStringLiteral("method=ResetLockLoginSettings"),
            QStringLiteral("arg=method:ResetLockLoginSettings:expectedRevision:t:in"),
            QStringLiteral("arg=method:ResetLockLoginSettings:revision:t:out"),
            QStringLiteral("method=SetIdleLockSettings"),
            QStringLiteral("arg=method:SetIdleLockSettings:json:s:in"),
            QStringLiteral("arg=method:SetIdleLockSettings:expectedRevision:t:in"),
            QStringLiteral("arg=method:SetIdleLockSettings:revision:t:out"),
            QStringLiteral("method=ResetIdleLockSettings"),
            QStringLiteral("arg=method:ResetIdleLockSettings:expectedRevision:t:in"),
            QStringLiteral("arg=method:ResetIdleLockSettings:revision:t:out"),
            QStringLiteral("property=ColorsJson:s:read"),
            QStringLiteral("annotation=property:ColorsJson:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=RecentColorsJson:s:read"),
            QStringLiteral("annotation=property:RecentColorsJson:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("method=SetColors"),
            QStringLiteral("arg=method:SetColors:json:s:in"),
            QStringLiteral("arg=method:SetColors:expectedRevision:t:in"),
            QStringLiteral("arg=method:SetColors:revision:t:out"),
            QStringLiteral("method=ResetColors"),
            QStringLiteral("arg=method:ResetColors:expectedRevision:t:in"),
            QStringLiteral("arg=method:ResetColors:revision:t:out"),
            QStringLiteral("method=RecordRecentColor"),
            QStringLiteral("arg=method:RecordRecentColor:valueJson:s:in"),
            QStringLiteral("arg=method:RecordRecentColor:expectedRevision:t:in"),
            QStringLiteral("arg=method:RecordRecentColor:revision:t:out"),
            QStringLiteral("property=WallpaperJson:s:read"),
            QStringLiteral("annotation=property:WallpaperJson:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("method=SetWallpaper"),
            QStringLiteral("arg=method:SetWallpaper:json:s:in"),
            QStringLiteral("arg=method:SetWallpaper:expectedRevision:t:in"),
            QStringLiteral("arg=method:SetWallpaper:revision:t:out"),
            QStringLiteral("method=ResetWallpaper"),
            QStringLiteral("arg=method:ResetWallpaper:expectedRevision:t:in"),
            QStringLiteral("arg=method:ResetWallpaper:revision:t:out"),
            QStringLiteral("property=DockEnabled:b:read"),
            QStringLiteral("annotation=property:DockEnabled:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DockIconSize:u:read"),
            QStringLiteral("annotation=property:DockIconSize:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DockItemSpacing:u:read"),
            QStringLiteral("annotation=property:DockItemSpacing:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TrayVisibleLimit:u:read"),
            QStringLiteral("annotation=property:TrayVisibleLimit:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TrayIconSpacing:u:read"),
            QStringLiteral("annotation=property:TrayIconSpacing:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TrayExpansion:s:read"),
            QStringLiteral("annotation=property:TrayExpansion:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TrayTint:s:read"),
            QStringLiteral("annotation=property:TrayTint:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TrayTintStrength:u:read"),
            QStringLiteral("annotation=property:TrayTintStrength:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TrayOrder:as:read"),
            QStringLiteral("annotation=property:TrayOrder:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TrayHidden:as:read"),
            QStringLiteral("annotation=property:TrayHidden:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NotificationHistoryEnabled:b:read"),
            QStringLiteral("annotation=property:NotificationHistoryEnabled:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=BatteryWarningsEnabled:b:read"),
            QStringLiteral("annotation=property:BatteryWarningsEnabled:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=PreferredBluetoothAdapter:s:read"),
            QStringLiteral("annotation=property:PreferredBluetoothAdapter:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=HideLockScreenNotifications:b:read"),
            QStringLiteral("annotation=property:HideLockScreenNotifications:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ConnectedFrameEnabled:b:read"),
            QStringLiteral("annotation=property:ConnectedFrameEnabled:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=FrameRailThickness:u:read"),
            QStringLiteral("annotation=property:FrameRailThickness:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=FrameInnerRadius:u:read"),
            QStringLiteral("annotation=property:FrameInnerRadius:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DockPinDropSupported:b:read"),
            QStringLiteral("annotation=property:DockPinDropSupported:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:const"),
            QStringLiteral("property=MaximumDockPins:u:read"),
            QStringLiteral("annotation=property:MaximumDockPins:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:const"),
            QStringLiteral("property=DockPins:as:read"),
            QStringLiteral("annotation=property:DockPins:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DockPinnedDesktopIds:as:read"),
            QStringLiteral("annotation=property:DockPinnedDesktopIds:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DockPinnedDesktopId:s:read"),
            QStringLiteral("annotation=property:DockPinnedDesktopId:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=StandaloneBarOutput:s:read"),
            QStringLiteral("annotation=property:StandaloneBarOutput:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=StandaloneBarAutoHide:b:read"),
            QStringLiteral("annotation=property:StandaloneBarAutoHide:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=StandaloneBarVisibilityMode:s:read"),
            QStringLiteral("annotation=property:StandaloneBarVisibilityMode:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=StandaloneDockOutput:s:read"),
            QStringLiteral("annotation=property:StandaloneDockOutput:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=StandaloneDockEdge:s:read"),
            QStringLiteral("annotation=property:StandaloneDockEdge:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=StandaloneBarEdge:s:read"),
            QStringLiteral("annotation=property:StandaloneBarEdge:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ConnectedFrameBarEdge:s:read"),
            QStringLiteral("annotation=property:ConnectedFrameBarEdge:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ConnectedFrameDockEdge:s:read"),
            QStringLiteral("annotation=property:ConnectedFrameDockEdge:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DockVisibilityMode:s:read"),
            QStringLiteral("annotation=property:DockVisibilityMode:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ConnectedFrameOutput:s:read"),
            QStringLiteral("annotation=property:ConnectedFrameOutput:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=BarAttachmentMode:s:read"),
            QStringLiteral("annotation=property:BarAttachmentMode:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=BarHeight:u:read"),
            QStringLiteral("annotation=property:BarHeight:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ShellBorderEnabled:b:read"),
            QStringLiteral("annotation=property:ShellBorderEnabled:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ShellBorderWidth:u:read"),
            QStringLiteral("annotation=property:ShellBorderWidth:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ShellBorderRadius:u:read"),
            QStringLiteral("annotation=property:ShellBorderRadius:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SyncHyprlandWindowBorders:b:read"),
            QStringLiteral("annotation=property:SyncHyprlandWindowBorders:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ShellInnerSpacing:u:read"),
            QStringLiteral("annotation=property:ShellInnerSpacing:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ShellOuterSpacing:u:read"),
            QStringLiteral("annotation=property:ShellOuterSpacing:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SyncHyprlandWindowSpacing:b:read"),
            QStringLiteral("annotation=property:SyncHyprlandWindowSpacing:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TimeHourCycle:s:read"),
            QStringLiteral("annotation=property:TimeHourCycle:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TimeLocale:s:read"),
            QStringLiteral("annotation=property:TimeLocale:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TimeLeadingZero:b:read"),
            QStringLiteral("annotation=property:TimeLeadingZero:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=TimeShowPeriod:b:read"),
            QStringLiteral("annotation=property:TimeShowPeriod:org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("method=SetTimePreferences"),
            QStringLiteral("arg=method:SetTimePreferences:hourCycle:s:in"),
            QStringLiteral("arg=method:SetTimePreferences:localeName:s:in"),
            QStringLiteral("arg=method:SetTimePreferences:leadingZero:b:in"),
            QStringLiteral("arg=method:SetTimePreferences:showPeriod:b:in"),
            QStringLiteral("arg=method:SetTimePreferences:revision:t:out"),
            QStringLiteral("method=ResetTimePreferences"),
            QStringLiteral("arg=method:ResetTimePreferences:revision:t:out"),
            QStringLiteral("method=GetTimeZoneStatus"),
            QStringLiteral("arg=method:GetTimeZoneStatus:status:a{sv}:out"),
            QStringLiteral("annotation=method:GetTimeZoneStatus:org.qtproject.QtDBus.QtTypeName.Out0:QVariantMap"),
            QStringLiteral("method=SetAutomaticTimeZone"),
            QStringLiteral("arg=method:SetAutomaticTimeZone:enabled:b:in"),
            QStringLiteral("arg=method:SetAutomaticTimeZone:revision:t:out"),
            QStringLiteral("method=RetryAutomaticTimeZone"),
            QStringLiteral("arg=method:RetryAutomaticTimeZone:revision:t:out"),
            QStringLiteral("signal=TimeZoneStatusChanged"),
            QStringLiteral("method=GetTimeFormatSharingStatus"),
            QStringLiteral("arg=method:GetTimeFormatSharingStatus:status:a{sv}:out"),
            QStringLiteral("annotation=method:GetTimeFormatSharingStatus:org.qtproject.QtDBus.QtTypeName.Out0:QVariantMap"),
            QStringLiteral("method=SetTimeFormatSharing"),
            QStringLiteral("arg=method:SetTimeFormatSharing:enabled:b:in"),
            QStringLiteral("arg=method:SetTimeFormatSharing:revision:t:out"),
            QStringLiteral("method=RetryTimeFormatSharing"),
            QStringLiteral("arg=method:RetryTimeFormatSharing:revision:t:out"),
            QStringLiteral("signal=TimeFormatSharingStatusChanged"),
            QStringLiteral("method=GetHyprtoolkitStatus"),
            QStringLiteral("arg=method:GetHyprtoolkitStatus:status:a{sv}:out"),
            QStringLiteral("annotation=method:GetHyprtoolkitStatus:org.qtproject.QtDBus.QtTypeName.Out0:QVariantMap"),
            QStringLiteral("method=SetHyprtoolkitSync"),
            QStringLiteral("arg=method:SetHyprtoolkitSync:enabled:b:in"),
            QStringLiteral("arg=method:SetHyprtoolkitSync:token:s:in"),
            QStringLiteral("arg=method:SetHyprtoolkitSync:error:s:out"),
            QStringLiteral("signal=HyprtoolkitStatusChanged"),
            QStringLiteral("property=AppearanceMode:s:read"),
            QStringLiteral("annotation=property:AppearanceMode:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ApplicationThemesEnabled:b:read"),
            QStringLiteral("annotation=property:ApplicationThemesEnabled:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ControlStyle:s:read"),
            QStringLiteral("annotation=property:ControlStyle:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=MapProvider:s:read"),
            QStringLiteral("annotation=property:MapProvider:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceAutomationSource:s:read"),
            QStringLiteral("annotation=property:AppearanceAutomationSource:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceScheduleMode:s:read"),
            QStringLiteral("annotation=property:AppearanceScheduleMode:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceDarkStartMinute:u:read"),
            QStringLiteral("annotation=property:AppearanceDarkStartMinute:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceLightStartMinute:u:read"),
            QStringLiteral("annotation=property:AppearanceLightStartMinute:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceLocationSource:s:read"),
            QStringLiteral("annotation=property:AppearanceLocationSource:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceHasLocation:b:read"),
            QStringLiteral("annotation=property:AppearanceHasLocation:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceLatitude:d:read"),
            QStringLiteral("annotation=property:AppearanceLatitude:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceLongitude:d:read"),
            QStringLiteral("annotation=property:AppearanceLongitude:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=EffectiveAppearanceMode:s:read"),
            QStringLiteral("annotation=property:EffectiveAppearanceMode:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ScheduledAppearanceMode:s:read"),
            QStringLiteral("annotation=property:ScheduledAppearanceMode:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceNextTransition:s:read"),
            QStringLiteral("annotation=property:AppearanceNextTransition:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceSunrise:s:read"),
            QStringLiteral("annotation=property:AppearanceSunrise:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceSunset:s:read"),
            QStringLiteral("annotation=property:AppearanceSunset:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppearanceAutomationStatus:s:read"),
            QStringLiteral("annotation=property:AppearanceAutomationStatus:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightEnabled:b:read"),
            QStringLiteral("annotation=property:NightLightEnabled:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightAutomatic:b:read"),
            QStringLiteral("annotation=property:NightLightAutomatic:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightScheduleMode:s:read"),
            QStringLiteral("annotation=property:NightLightScheduleMode:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightDarkStartMinute:u:read"),
            QStringLiteral("annotation=property:NightLightDarkStartMinute:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightLightStartMinute:u:read"),
            QStringLiteral("annotation=property:NightLightLightStartMinute:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightLocationSource:s:read"),
            QStringLiteral("annotation=property:NightLightLocationSource:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightHasLocation:b:read"),
            QStringLiteral("annotation=property:NightLightHasLocation:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightLatitude:d:read"),
            QStringLiteral("annotation=property:NightLightLatitude:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightLongitude:d:read"),
            QStringLiteral("annotation=property:NightLightLongitude:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightTemperature:u:read"),
            QStringLiteral("annotation=property:NightLightTemperature:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightDayTemperature:u:read"),
            QStringLiteral("annotation=property:NightLightDayTemperature:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightGradual:b:read"),
            QStringLiteral("annotation=property:NightLightGradual:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightBrightness:u:read"),
            QStringLiteral("annotation=property:NightLightBrightness:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightTwilight:b:read"),
            QStringLiteral("annotation=property:NightLightTwilight:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=LauncherFavoriteDesktopIds:as:read"),
            QStringLiteral("annotation=property:LauncherFavoriteDesktopIds:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SearchDefaultSurfaceMode:s:read"),
            QStringLiteral("annotation=property:SearchDefaultSurfaceMode:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SearchApplicationResultsEnabled:b:read"),
            QStringLiteral(
                "annotation=property:SearchApplicationResultsEnabled:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SearchWebResultsEnabled:b:read"),
            QStringLiteral("annotation=property:SearchWebResultsEnabled:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SearchWebEngine:s:read"),
            QStringLiteral("annotation=property:SearchWebEngine:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SearchFilesystemRoots:a(sas):read"),
            QStringLiteral("annotation=property:SearchFilesystemRoots:org."
                           "qtproject.QtDBus.QtTypeName:HyprShelld::"
                           "SearchFilesystemRoots"),
            QStringLiteral("annotation=property:SearchFilesystemRoots:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SearchFilesystemEnabled:b:read"),
            QStringLiteral("annotation=property:SearchFilesystemEnabled:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SearchFilesystemIncludeHidden:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemIncludeHidden:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SearchFilesystemFollowSymlinks:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemFollowSymlinks:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemIncludeNestedMounts:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemIncludeNestedMounts:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemAllowRemoteFilesystems:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemAllowRemoteFilesystems:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemSearchTextAndMarkupContents:b:read"),
            QStringLiteral(
                "annotation=property:"
                "SearchFilesystemSearchTextAndMarkupContents:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemSearchSourceCodeContents:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemSearchSourceCodeContents:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemSearchDocumentContents:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemSearchDocumentContents:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemSearchDocumentProperties:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemSearchDocumentProperties:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemSearchMediaMetadata:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemSearchMediaMetadata:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemSearchEmbeddedGpsLocation:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemSearchEmbeddedGpsLocation:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemSearchUserExtendedAttributes:b:read"),
            QStringLiteral(
                "annotation=property:"
                "SearchFilesystemSearchUserExtendedAttributes:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemMaximumExtractedInputSizeMiB:u:read"),
            QStringLiteral(
                "annotation=property:"
                "SearchFilesystemMaximumExtractedInputSizeMiB:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral(
                "property=SearchFilesystemShowMatchedExcerpts:b:read"),
            QStringLiteral(
                "annotation=property:SearchFilesystemShowMatchedExcerpts:"
                "org.freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=HyprsunsetAvailable:b:read"),
            QStringLiteral("annotation=property:HyprsunsetAvailable:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightRuntimeState:s:read"),
            QStringLiteral("annotation=property:NightLightRuntimeState:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightCurrentTemperature:u:read"),
            QStringLiteral(
                "annotation=property:NightLightCurrentTemperature:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightCurrentBrightness:u:read"),
            QStringLiteral("annotation=property:NightLightCurrentBrightness:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightOverride:s:read"),
            QStringLiteral("annotation=property:NightLightOverride:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightNextTransition:s:read"),
            QStringLiteral("annotation=property:NightLightNextTransition:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightSunrise:s:read"),
            QStringLiteral("annotation=property:NightLightSunrise:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightSunset:s:read"),
            QStringLiteral("annotation=property:NightLightSunset:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=NightLightStatus:s:read"),
            QStringLiteral("annotation=property:NightLightStatus:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=Revision:t:read"),
            QStringLiteral("annotation=property:Revision:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=RecoveryState:s:read"),
            QStringLiteral("annotation=property:RecoveryState:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:const"),
            QStringLiteral("method=SetDockEnabled"),
            QStringLiteral("arg=method:SetDockEnabled:enabled:b:in"),
            QStringLiteral("arg=method:SetDockEnabled:revision:t:out"),
            QStringLiteral("method=ResetDockEnabled"),
            QStringLiteral("arg=method:ResetDockEnabled:revision:t:out"),
            QStringLiteral("method=SetDockIconSize"),
            QStringLiteral("arg=method:SetDockIconSize:size:u:in"),
            QStringLiteral("arg=method:SetDockIconSize:revision:t:out"),
            QStringLiteral("method=ResetDockIconSize"),
            QStringLiteral("arg=method:ResetDockIconSize:revision:t:out"),
            QStringLiteral("method=SetDockItemSpacing"),
            QStringLiteral("arg=method:SetDockItemSpacing:spacing:u:in"),
            QStringLiteral("arg=method:SetDockItemSpacing:revision:t:out"),
            QStringLiteral("method=ResetDockItemSpacing"),
            QStringLiteral("arg=method:ResetDockItemSpacing:revision:t:out"),
            QStringLiteral("method=SetTrayAppearance"),
            QStringLiteral("arg=method:SetTrayAppearance:limit:u:in"),
            QStringLiteral("arg=method:SetTrayAppearance:spacing:u:in"),
            QStringLiteral("arg=method:SetTrayAppearance:expansion:s:in"),
            QStringLiteral("arg=method:SetTrayAppearance:tint:s:in"),
            QStringLiteral("arg=method:SetTrayAppearance:strength:u:in"),
            QStringLiteral("arg=method:SetTrayAppearance:revision:t:out"),
            QStringLiteral("method=SetTrayOrganization"),
            QStringLiteral("arg=method:SetTrayOrganization:order:as:in"),
            QStringLiteral("arg=method:SetTrayOrganization:hidden:as:in"),
            QStringLiteral("arg=method:SetTrayOrganization:expectedOrder:as:in"),
            QStringLiteral("arg=method:SetTrayOrganization:expectedHidden:as:in"),
            QStringLiteral("arg=method:SetTrayOrganization:revision:t:out"),
            QStringLiteral("method=ResetTrayPreferences"),
            QStringLiteral("arg=method:ResetTrayPreferences:revision:t:out"),
            QStringLiteral("method=SetNotificationHistoryEnabled"),
            QStringLiteral("arg=method:SetNotificationHistoryEnabled:enabled:b:in"),
            QStringLiteral("arg=method:SetNotificationHistoryEnabled:revision:t:out"),
            QStringLiteral("method=ResetNotificationHistoryEnabled"),
            QStringLiteral("arg=method:ResetNotificationHistoryEnabled:revision:t:out"),
            QStringLiteral("method=SetBatteryWarningsEnabled"),
            QStringLiteral("arg=method:SetBatteryWarningsEnabled:enabled:b:in"),
            QStringLiteral("arg=method:SetBatteryWarningsEnabled:revision:t:out"),
            QStringLiteral("method=ResetBatteryWarningsEnabled"),
            QStringLiteral("arg=method:ResetBatteryWarningsEnabled:revision:t:out"),
            QStringLiteral("method=SetPreferredBluetoothAdapter"),
            QStringLiteral("arg=method:SetPreferredBluetoothAdapter:address:s:in"),
            QStringLiteral("arg=method:SetPreferredBluetoothAdapter:revision:t:out"),
            QStringLiteral("method=SetHideLockScreenNotifications"),
            QStringLiteral("arg=method:SetHideLockScreenNotifications:enabled:b:in"),
            QStringLiteral("arg=method:SetHideLockScreenNotifications:revision:t:out"),
            QStringLiteral("method=ResetHideLockScreenNotifications"),
            QStringLiteral("arg=method:ResetHideLockScreenNotifications:revision:t:out"),
            QStringLiteral("method=SetConnectedFrameEnabled"),
            QStringLiteral("arg=method:SetConnectedFrameEnabled:enabled:b:in"),
            QStringLiteral("arg=method:SetConnectedFrameEnabled:revision:t:out"),
            QStringLiteral("method=ResetConnectedFrameEnabled"),
            QStringLiteral("arg=method:ResetConnectedFrameEnabled:revision:t:out"),
            QStringLiteral("method=SetFrameRailThickness"),
            QStringLiteral("arg=method:SetFrameRailThickness:thickness:u:in"),
            QStringLiteral("arg=method:SetFrameRailThickness:revision:t:out"),
            QStringLiteral("method=ResetFrameRailThickness"),
            QStringLiteral("arg=method:ResetFrameRailThickness:revision:t:out"),
            QStringLiteral("method=SetFrameInnerRadius"),
            QStringLiteral("arg=method:SetFrameInnerRadius:radius:u:in"),
            QStringLiteral("arg=method:SetFrameInnerRadius:revision:t:out"),
            QStringLiteral("method=ResetFrameInnerRadius"),
            QStringLiteral("arg=method:ResetFrameInnerRadius:revision:t:out"),
            QStringLiteral("method=AddDockPin"),
            QStringLiteral("arg=method:AddDockPin:desktopId:s:in"),
            QStringLiteral("arg=method:AddDockPin:revision:t:out"),
            QStringLiteral("method=RemoveDockPin"),
            QStringLiteral("arg=method:RemoveDockPin:desktopId:s:in"),
            QStringLiteral("arg=method:RemoveDockPin:revision:t:out"),
            QStringLiteral("method=ReplaceDockPin"),
            QStringLiteral("arg=method:ReplaceDockPin:oldId:s:in"),
            QStringLiteral("arg=method:ReplaceDockPin:newId:s:in"),
            QStringLiteral("arg=method:ReplaceDockPin:revision:t:out"),
            QStringLiteral("method=MoveDockPinBefore"),
            QStringLiteral("arg=method:MoveDockPinBefore:desktopId:s:in"),
            QStringLiteral("arg=method:MoveDockPinBefore:beforeId:s:in"),
            QStringLiteral("arg=method:MoveDockPinBefore:revision:t:out"),
            QStringLiteral("method=MoveDockPinTo"),
            QStringLiteral("arg=method:MoveDockPinTo:desktopId:s:in"),
            QStringLiteral("arg=method:MoveDockPinTo:targetId:s:in"),
            QStringLiteral("arg=method:MoveDockPinTo:expectedPins:as:in"),
            QStringLiteral("arg=method:MoveDockPinTo:revision:t:out"),
            QStringLiteral("method=SetDockPinnedDesktopId"),
            QStringLiteral("arg=method:SetDockPinnedDesktopId:desktopId:s:in"),
            QStringLiteral("arg=method:SetDockPinnedDesktopId:revision:t:out"),
            QStringLiteral("method=SetStandaloneBarOutput"),
            QStringLiteral("arg=method:SetStandaloneBarOutput:output:s:in"),
            QStringLiteral("arg=method:SetStandaloneBarOutput:revision:t:out"),
            QStringLiteral("method=SetStandaloneBarAutoHide"),
            QStringLiteral("arg=method:SetStandaloneBarAutoHide:enabled:b:in"),
            QStringLiteral("arg=method:SetStandaloneBarAutoHide:revision:t:out"),
            QStringLiteral("method=SetStandaloneBarVisibilityMode"),
            QStringLiteral("arg=method:SetStandaloneBarVisibilityMode:mode:s:in"),
            QStringLiteral("arg=method:SetStandaloneBarVisibilityMode:revision:t:out"),
            QStringLiteral("method=SetStandaloneDockOutput"),
            QStringLiteral("arg=method:SetStandaloneDockOutput:output:s:in"),
            QStringLiteral("arg=method:SetStandaloneDockOutput:revision:t:out"),
            QStringLiteral("method=SetStandaloneDockEdge"),
            QStringLiteral("arg=method:SetStandaloneDockEdge:edge:s:in"),
            QStringLiteral("arg=method:SetStandaloneDockEdge:revision:t:out"),
            QStringLiteral("method=SetStandaloneBarEdge"),
            QStringLiteral("arg=method:SetStandaloneBarEdge:edge:s:in"),
            QStringLiteral("arg=method:SetStandaloneBarEdge:revision:t:out"),
            QStringLiteral("method=SetConnectedFrameBarEdge"),
            QStringLiteral("arg=method:SetConnectedFrameBarEdge:edge:s:in"),
            QStringLiteral("arg=method:SetConnectedFrameBarEdge:revision:t:out"),
            QStringLiteral("method=SetConnectedFrameDockEdge"),
            QStringLiteral("arg=method:SetConnectedFrameDockEdge:edge:s:in"),
            QStringLiteral("arg=method:SetConnectedFrameDockEdge:revision:t:out"),
            QStringLiteral("method=SetDockVisibilityMode"),
            QStringLiteral("arg=method:SetDockVisibilityMode:mode:s:in"),
            QStringLiteral("arg=method:SetDockVisibilityMode:revision:t:out"),
            QStringLiteral("method=SetConnectedFrameOutput"),
            QStringLiteral("arg=method:SetConnectedFrameOutput:output:s:in"),
            QStringLiteral("arg=method:SetConnectedFrameOutput:revision:t:out"),
            QStringLiteral("method=SetBarAttachmentMode"),
            QStringLiteral("arg=method:SetBarAttachmentMode:mode:s:in"),
            QStringLiteral("arg=method:SetBarAttachmentMode:revision:t:out"),
            QStringLiteral("method=ResetBarAttachmentMode"),
            QStringLiteral("arg=method:ResetBarAttachmentMode:revision:t:out"),
            QStringLiteral("method=SetBarHeight"),
            QStringLiteral("arg=method:SetBarHeight:height:u:in"),
            QStringLiteral("arg=method:SetBarHeight:revision:t:out"),
            QStringLiteral("method=ResetBarHeight"),
            QStringLiteral("arg=method:ResetBarHeight:revision:t:out"),
            QStringLiteral("method=SetSharedBorder"),
            QStringLiteral("arg=method:SetSharedBorder:enabled:b:in"),
            QStringLiteral("arg=method:SetSharedBorder:width:u:in"),
            QStringLiteral("arg=method:SetSharedBorder:radius:u:in"),
            QStringLiteral(
                "arg=method:SetSharedBorder:syncHyprlandWindowBorders:b:in"),
            QStringLiteral("arg=method:SetSharedBorder:revision:t:out"),
            QStringLiteral("method=ResetSharedBorder"),
            QStringLiteral("arg=method:ResetSharedBorder:revision:t:out"),
            QStringLiteral("method=SetSharedSpacing"),
            QStringLiteral("arg=method:SetSharedSpacing:inner:u:in"),
            QStringLiteral("arg=method:SetSharedSpacing:outer:u:in"),
            QStringLiteral(
                "arg=method:SetSharedSpacing:syncHyprlandWindowSpacing:b:in"),
            QStringLiteral("arg=method:SetSharedSpacing:revision:t:out"),
            QStringLiteral("method=ResetSharedSpacing"),
            QStringLiteral("arg=method:ResetSharedSpacing:revision:t:out"),
            QStringLiteral("method=SetAppearanceMode"),
            QStringLiteral("arg=method:SetAppearanceMode:mode:s:in"),
            QStringLiteral("arg=method:SetAppearanceMode:revision:t:out"),
            QStringLiteral("method=ResetAppearanceMode"),
            QStringLiteral("arg=method:ResetAppearanceMode:revision:t:out"),
            QStringLiteral("method=SetApplicationThemesEnabled"),
            QStringLiteral("arg=method:SetApplicationThemesEnabled:enabled:b:in"),
            QStringLiteral("arg=method:SetApplicationThemesEnabled:expectedRevision:t:in"),
            QStringLiteral("arg=method:SetApplicationThemesEnabled:revision:t:out"),
            QStringLiteral("method=SetControlStyle"),
            QStringLiteral("arg=method:SetControlStyle:style:s:in"),
            QStringLiteral("arg=method:SetControlStyle:revision:t:out"),
            QStringLiteral("method=ResetControlStyle"),
            QStringLiteral("arg=method:ResetControlStyle:revision:t:out"),
            QStringLiteral("method=SetMapProvider"),
            QStringLiteral("arg=method:SetMapProvider:provider:s:in"),
            QStringLiteral("arg=method:SetMapProvider:expectedRevision:t:in"),
            QStringLiteral("arg=method:SetMapProvider:revision:t:out"),
            QStringLiteral("method=ResetMapProvider"),
            QStringLiteral("arg=method:ResetMapProvider:expectedRevision:t:in"),
            QStringLiteral("arg=method:ResetMapProvider:revision:t:out"),
            QStringLiteral("method=SetAppearanceAutomation"),
            QStringLiteral("arg=method:SetAppearanceAutomation:source:s:in"),
            QStringLiteral(
                "arg=method:SetAppearanceAutomation:scheduleMode:s:in"),
            QStringLiteral(
                "arg=method:SetAppearanceAutomation:darkStartMinute:u:in"),
            QStringLiteral(
                "arg=method:SetAppearanceAutomation:lightStartMinute:u:in"),
            QStringLiteral(
                "arg=method:SetAppearanceAutomation:locationSource:s:in"),
            QStringLiteral(
                "arg=method:SetAppearanceAutomation:hasLocation:b:in"),
            QStringLiteral("arg=method:SetAppearanceAutomation:latitude:d:in"),
            QStringLiteral("arg=method:SetAppearanceAutomation:longitude:d:in"),
            QStringLiteral("arg=method:SetAppearanceAutomation:revision:t:out"),
            QStringLiteral("method=ResetAppearanceAutomation"),
            QStringLiteral(
                "arg=method:ResetAppearanceAutomation:revision:t:out"),
            QStringLiteral("method=SetNightLightSettings"),
            QStringLiteral("arg=method:SetNightLightSettings:enabled:b:in"),
            QStringLiteral("arg=method:SetNightLightSettings:automatic:b:in"),
            QStringLiteral(
                "arg=method:SetNightLightSettings:scheduleMode:s:in"),
            QStringLiteral(
                "arg=method:SetNightLightSettings:darkStartMinute:u:in"),
            QStringLiteral(
                "arg=method:SetNightLightSettings:lightStartMinute:u:in"),
            QStringLiteral(
                "arg=method:SetNightLightSettings:locationSource:s:in"),
            QStringLiteral("arg=method:SetNightLightSettings:hasLocation:b:in"),
            QStringLiteral("arg=method:SetNightLightSettings:latitude:d:in"),
            QStringLiteral("arg=method:SetNightLightSettings:longitude:d:in"),
            QStringLiteral(
                "arg=method:SetNightLightSettings:nightTemperature:u:in"),
            QStringLiteral(
                "arg=method:SetNightLightSettings:dayTemperature:u:in"),
            QStringLiteral("arg=method:SetNightLightSettings:gradual:b:in"),
            QStringLiteral("arg=method:SetNightLightSettings:revision:t:out"),
            QStringLiteral("method=SetNightLightDimming"),
            QStringLiteral("arg=method:SetNightLightDimming:brightness:u:in"),
            QStringLiteral("arg=method:SetNightLightDimming:revision:t:out"),
            QStringLiteral("method=SetNightLightTwilight"),
            QStringLiteral("arg=method:SetNightLightTwilight:twilight:b:in"),
            QStringLiteral("arg=method:SetNightLightTwilight:revision:t:out"),
            QStringLiteral("method=ApplySunsetRoutine"),
            QStringLiteral("arg=method:ApplySunsetRoutine:revision:t:out"),
            QStringLiteral("method=SetNightLightOverride"),
            QStringLiteral("arg=method:SetNightLightOverride:mode:s:in"),
            QStringLiteral("arg=method:SetNightLightOverride:revision:t:out"),
            QStringLiteral("method=SetNightLightEnabled"),
            QStringLiteral("arg=method:SetNightLightEnabled:enabled:b:in"),
            QStringLiteral("arg=method:SetNightLightEnabled:revision:t:out"),
            QStringLiteral("method=SetNightLightTemperature"),
            QStringLiteral("arg=method:SetNightLightTemperature:temperature:u:in"),
            QStringLiteral("arg=method:SetNightLightTemperature:revision:t:out"),
            QStringLiteral("method=RetryLocation"),
            QStringLiteral("arg=method:RetryLocation:revision:t:out"),
            QStringLiteral("method=ResetNightLightSettings"),
            QStringLiteral("arg=method:ResetNightLightSettings:revision:t:out"),
            QStringLiteral("method=SetLauncherFavoriteDesktopIds"),
            QStringLiteral(
                "arg=method:SetLauncherFavoriteDesktopIds:desktopIds:as:in"),
            QStringLiteral(
                "arg=method:SetLauncherFavoriteDesktopIds:revision:t:out"),
            QStringLiteral("method=ResetLauncherFavoriteDesktopIds"),
            QStringLiteral(
                "arg=method:ResetLauncherFavoriteDesktopIds:revision:t:out"),
            QStringLiteral("method=SetSearchExperience"),
            QStringLiteral(
                "arg=method:SetSearchExperience:defaultSurfaceMode:s:in"),
            QStringLiteral("arg=method:SetSearchExperience:"
                           "applicationResultsEnabled:b:in"),
            QStringLiteral(
                "arg=method:SetSearchExperience:webResultsEnabled:b:in"),
            QStringLiteral("arg=method:SetSearchExperience:webEngine:s:in"),
            QStringLiteral("arg=method:SetSearchExperience:revision:t:out"),
            QStringLiteral("method=ResetSearchExperience"),
            QStringLiteral("arg=method:ResetSearchExperience:revision:t:out"),
            QStringLiteral("method=SetSearchFilesystem"),
            QStringLiteral("arg=method:SetSearchFilesystem:enabled:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystem:roots:a(sas):in"),
            QStringLiteral("arg=method:SetSearchFilesystem:includeHidden:b:in"),
            QStringLiteral(
                "arg=method:SetSearchFilesystem:followSymlinks:b:in"),
            QStringLiteral(
                "arg=method:SetSearchFilesystem:includeNestedMounts:b:in"),
            QStringLiteral(
                "arg=method:SetSearchFilesystem:allowRemoteFilesystems:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystem:revision:t:out"),
            QStringLiteral("annotation=method:SetSearchFilesystem:org."
                           "qtproject.QtDBus.QtTypeName.In1:HyprShelld::"
                           "SearchFilesystemRoots"),
            QStringLiteral("method=SetSearchFilesystemIndexing"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "searchTextAndMarkupContents:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "searchSourceCodeContents:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "searchDocumentContents:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "searchDocumentProperties:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "searchMediaMetadata:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "searchEmbeddedGpsLocation:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "searchUserExtendedAttributes:b:in"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "maximumExtractedInputSizeMiB:u:in"),
            QStringLiteral("arg=method:SetSearchFilesystemIndexing:"
                           "showMatchedExcerpts:b:in"),
            QStringLiteral(
                "arg=method:SetSearchFilesystemIndexing:revision:t:out"),
            QStringLiteral("method=ResetSearchFilesystem"),
            QStringLiteral("arg=method:ResetSearchFilesystem:revision:t:out"),
        });
  }

  void wallpaperContract() {
    compareContract(QStringLiteral(HYPRSHELLD_WALLPAPER_XML), {
        QStringLiteral("node=/org/hyprshelld/Coordinator1/Wallpaper"),
        QStringLiteral("interface=org.hyprshelld.Wallpaper1"),
        QStringLiteral("property=SnapshotJson:s:read"),
        QStringLiteral("annotation=property:SnapshotJson:org.freedesktop.DBus.Property.EmitsChangedSignal:false"),
        QStringLiteral("method=Retry"), QStringLiteral("method=RefreshDisplays"),
        QStringLiteral("method=StepRotation"),
        QStringLiteral("arg=method:StepRotation:assignment:s:in"),
        QStringLiteral("arg=method:StepRotation:direction:i:in"),
        QStringLiteral("arg=method:StepRotation:expectedRevision:s:in"),
        QStringLiteral("arg=method:StepRotation:accepted:b:out"),
        QStringLiteral("signal=SnapshotChanged"),
        QStringLiteral("arg=signal:SnapshotChanged:json:s:"),
    });
  }

  void componentManagerContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_COMPONENT_MANAGER_XML),
        {
            QStringLiteral("node=/org/hyprshelld/ComponentManager1"),
            QStringLiteral("interface=org.hyprshelld.ComponentManager1"),
            QStringLiteral("property=CatalogDigest:s:read"),
            QStringLiteral("annotation=property:CatalogDigest:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("method=ListComponents"),
            QStringLiteral("arg=method:ListComponents:componentIds:as:out"),
            QStringLiteral("arg=method:ListComponents:catalogDigest:s:out"),
            QStringLiteral("method=GetComponent"),
            QStringLiteral("arg=method:GetComponent:componentId:s:in"),
            QStringLiteral(
                "arg=method:GetComponent:expectedCatalogDigest:s:in"),
            QStringLiteral("arg=method:GetComponent:manifestVersion:u:out"),
            QStringLiteral("arg=method:GetComponent:componentType:s:out"),
            QStringLiteral("arg=method:GetComponent:version:s:out"),
            QStringLiteral("arg=method:GetComponent:name:s:out"),
            QStringLiteral("arg=method:GetComponent:description:s:out"),
            QStringLiteral("arg=method:GetComponent:authorNames:as:out"),
            QStringLiteral("arg=method:GetComponent:authorEmails:as:out"),
            QStringLiteral("arg=method:GetComponent:authorHomepages:as:out"),
            QStringLiteral("arg=method:GetComponent:license:s:out"),
            QStringLiteral("arg=method:GetComponent:homepage:s:out"),
            QStringLiteral("arg=method:GetComponent:source:s:out"),
            QStringLiteral("arg=method:GetComponent:issues:s:out"),
            QStringLiteral("arg=method:GetComponent:componentApiVersion:s:out"),
            QStringLiteral("arg=method:GetComponent:runtimeKind:s:out"),
            QStringLiteral("arg=method:GetComponent:runtimeFactory:s:out"),
            QStringLiteral("arg=method:GetComponent:runtimeEntryPoint:s:out"),
            QStringLiteral("arg=method:GetComponent:runtimeArguments:as:out"),
            QStringLiteral("arg=method:GetComponent:settingsSchema:ay:out"),
            QStringLiteral("arg=method:GetComponent:capabilityIds:as:out"),
            QStringLiteral("arg=method:GetComponent:capabilityReasons:as:out"),
            QStringLiteral("arg=method:GetComponent:dependencyIds:as:out"),
            QStringLiteral(
                "arg=method:GetComponent:dependencyVersionRequirements:as:out"),
            QStringLiteral("arg=method:GetComponent:packageDigest:s:out"),
            QStringLiteral("arg=method:GetComponent:origin:s:out"),
            QStringLiteral("arg=method:GetComponent:removable:b:out"),
            QStringLiteral("method=GetDeclarativeRuntime"),
            QStringLiteral("arg=method:GetDeclarativeRuntime:componentId:s:in"),
            QStringLiteral(
                "arg=method:GetDeclarativeRuntime:expectedPackageDigest:s:in"),
            QStringLiteral(
                "arg=method:GetDeclarativeRuntime:expectedCatalogDigest:s:in"),
            QStringLiteral(
                "arg=method:GetDeclarativeRuntime:definition:ay:out"),
            QStringLiteral("method=RefreshPluginFolders"),
            QStringLiteral("arg=method:RefreshPluginFolders:includeHidden:b:in"),
            QStringLiteral("arg=method:RefreshPluginFolders:result:ay:out"),
            QStringLiteral("method=BeginPluginFolderInspection"),
            QStringLiteral("arg=method:BeginPluginFolderInspection:folder:s:in"),
            QStringLiteral("arg=method:BeginPluginFolderInspection:expectedPackageDigest:s:in"),
            QStringLiteral("arg=method:BeginPluginFolderInspection:inspectionToken:s:out"),
            QStringLiteral("method=DismissPluginFolder"),
            QStringLiteral("arg=method:DismissPluginFolder:folder:s:in"),
            QStringLiteral("arg=method:DismissPluginFolder:expectedPackageDigest:s:in"),
            QStringLiteral("method=BeginPackageInspection"),
            QStringLiteral(
                "arg=method:BeginPackageInspection:packageFile:h:in"),
            QStringLiteral(
                "arg=method:BeginPackageInspection:inspectionToken:s:out"),
            QStringLiteral("method=CancelPackageInspection"),
            QStringLiteral(
                "arg=method:CancelPackageInspection:inspectionToken:s:in"),
            QStringLiteral("method=InstallInspectedPackage"),
            QStringLiteral(
                "arg=method:InstallInspectedPackage:inspectionToken:s:in"),
            QStringLiteral("arg=method:InstallInspectedPackage:"
                           "expectedArchiveDigest:s:in"),
            QStringLiteral("arg=method:InstallInspectedPackage:"
                           "expectedCatalogDigest:s:in"),
            QStringLiteral(
                "arg=method:InstallInspectedPackage:componentId:s:out"),
            QStringLiteral(
                "arg=method:InstallInspectedPackage:packageDigest:s:out"),
            QStringLiteral(
                "arg=method:InstallInspectedPackage:catalogDigest:s:out"),
            QStringLiteral("method=RemovePackage"),
            QStringLiteral("arg=method:RemovePackage:componentId:s:in"),
            QStringLiteral(
                "arg=method:RemovePackage:expectedPackageDigest:s:in"),
            QStringLiteral(
                "arg=method:RemovePackage:expectedCatalogDigest:s:in"),
            QStringLiteral("arg=method:RemovePackage:catalogDigest:s:out"),
            QStringLiteral("signal=PackageInspectionFinished"),
            QStringLiteral(
                "arg=signal:PackageInspectionFinished:inspectionToken:s:"),
            QStringLiteral("arg=signal:PackageInspectionFinished:review:ay:"),
            QStringLiteral("arg=signal:PackageInspectionFinished:errorCode:s:"),
            QStringLiteral(
                "arg=signal:PackageInspectionFinished:errorMessage:s:"),
        });
  }

  void componentConfigContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_COMPONENT_CONFIG_XML),
        {
            QStringLiteral("node=/org/hyprshelld/Config1/Components"),
            QStringLiteral("interface=org.hyprshelld.ComponentConfig1"),
            QStringLiteral("property=Available:b:read"),
            QStringLiteral("annotation=property:Available:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=CatalogAvailable:b:read"),
            QStringLiteral("annotation=property:CatalogAvailable:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=Revision:t:read"),
            QStringLiteral("annotation=property:Revision:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=CatalogDigest:s:read"),
            QStringLiteral("annotation=property:CatalogDigest:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=LoadState:s:read"),
            QStringLiteral("annotation=property:LoadState:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("method=GetSnapshot"),
            QStringLiteral("arg=method:GetSnapshot:snapshot:ay:out"),
            QStringLiteral("arg=method:GetSnapshot:revision:t:out"),
            QStringLiteral("arg=method:GetSnapshot:catalogDigest:s:out"),
            QStringLiteral("method=GetPluginDecision"),
            QStringLiteral("arg=method:GetPluginDecision:componentId:s:in"),
            QStringLiteral("arg=method:GetPluginDecision:digest:s:in"),
            QStringLiteral("arg=method:GetPluginDecision:operation:s:in"),
            QStringLiteral("arg=method:GetPluginDecision:decision:s:out"),
            QStringLiteral("method=GetActivePluginDecision"),
            QStringLiteral("arg=method:GetActivePluginDecision:componentId:s:in"),
            QStringLiteral("arg=method:GetActivePluginDecision:digest:s:in"),
            QStringLiteral("arg=method:GetActivePluginDecision:operation:s:in"),
            QStringLiteral("arg=method:GetActivePluginDecision:instanceId:s:in"),
            QStringLiteral("arg=method:GetActivePluginDecision:expectedConfigurationRevision:t:in"),
            QStringLiteral("arg=method:GetActivePluginDecision:decision:s:out"),
            QStringLiteral("method=SetPluginDecision"),
            QStringLiteral("arg=method:SetPluginDecision:componentId:s:in"),
            QStringLiteral("arg=method:SetPluginDecision:digest:s:in"),
            QStringLiteral("arg=method:SetPluginDecision:operation:s:in"),
            QStringLiteral("arg=method:SetPluginDecision:expectedDecision:s:in"),
            QStringLiteral("arg=method:SetPluginDecision:decision:s:in"),
            QStringLiteral("arg=method:SetPluginDecision:instanceId:s:in"),
            QStringLiteral("arg=method:SetPluginDecision:expectedConfigurationRevision:t:in"),
            QStringLiteral("arg=method:SetPluginDecision:saved:b:out"),
            QStringLiteral("method=GetManualArea"),
            QStringLiteral("arg=method:GetManualArea:componentId:s:in"),
            QStringLiteral("arg=method:GetManualArea:digest:s:in"),
            QStringLiteral("arg=method:GetManualArea:instanceId:s:in"),
            QStringLiteral("arg=method:GetManualArea:expectedConfigurationRevision:t:in"),
            QStringLiteral("arg=method:GetManualArea:city:s:out"),
            QStringLiteral("method=SetManualArea"),
            QStringLiteral("arg=method:SetManualArea:componentId:s:in"),
            QStringLiteral("arg=method:SetManualArea:digest:s:in"),
            QStringLiteral("arg=method:SetManualArea:instanceId:s:in"),
            QStringLiteral("arg=method:SetManualArea:expectedConfigurationRevision:t:in"),
            QStringLiteral("arg=method:SetManualArea:label:s:in"),
            QStringLiteral("arg=method:SetManualArea:saved:b:out"),
            QStringLiteral("method=ClearPackageActivation"),
            QStringLiteral("arg=method:ClearPackageActivation:componentId:s:in"),
            QStringLiteral("arg=method:ClearPackageActivation:matchingDesiredDigest:s:in"),
            QStringLiteral("arg=method:ClearPackageActivation:expectedCatalogDigest:s:in"),
            QStringLiteral("arg=method:ClearPackageActivation:cleared:b:out"),
            QStringLiteral("method=ReplaceSnapshot"),
            QStringLiteral("arg=method:ReplaceSnapshot:expectedRevision:t:in"),
            QStringLiteral(
                "arg=method:ReplaceSnapshot:expectedCatalogDigest:s:in"),
            QStringLiteral(
                "arg=method:ReplaceSnapshot:candidateSnapshot:ay:in"),
            QStringLiteral("arg=method:ReplaceSnapshot:revision:t:out"),
        });
  }

  void unitConverterContract() {
    compareContract(QStringLiteral(HYPRSHELLD_UNIT_CONVERTER_XML), {
        QStringLiteral("node=/org/hyprshelld/Coordinator1/UnitConverter"),
        QStringLiteral("interface=org.hyprshelld.UnitConverter1"),
        QStringLiteral("method=Convert"),
        QStringLiteral("arg=method:Convert:instanceId:s:in"),
        QStringLiteral("arg=method:Convert:surfacePlanDigest:s:in"),
        QStringLiteral("arg=method:Convert:requestId:s:in"),
        QStringLiteral("arg=method:Convert:direction:s:in"),
        QStringLiteral("arg=method:Convert:milliValue:i:in"),
        QStringLiteral("arg=method:Convert:result:a{sv}:out"),
        QStringLiteral("annotation=method:Convert:org.qtproject.QtDBus.QtTypeName.Out0:QVariantMap"),
        QStringLiteral("method=Close"),
        QStringLiteral("arg=method:Close:requestId:s:in"),
    });
  }

  void componentRuntimeContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_COMPONENT_RUNTIME_XML),
        {
            QStringLiteral("node=/org/hyprshelld/Coordinator1/Components"),
            QStringLiteral("interface=org.hyprshelld.ComponentRuntime1"),
            QStringLiteral("property=SurfacePlanRevision:t:read"),
            QStringLiteral("annotation=property:SurfacePlanRevision:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SurfacePlanDigest:s:read"),
            QStringLiteral("annotation=property:SurfacePlanDigest:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SurfacePlanState:s:read"),
            QStringLiteral("annotation=property:SurfacePlanState:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=RuntimeHealthRevision:t:read"),
            QStringLiteral("annotation=property:RuntimeHealthRevision:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ThirdPartySafeMode:b:read"),
            QStringLiteral("annotation=property:ThirdPartySafeMode:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("method=GetSurfacePlan"),
            QStringLiteral(
                "arg=method:GetSurfacePlan:expectedSurfacePlanRevision:t:in"),
            QStringLiteral("arg=method:GetSurfacePlan:surfacePlan:ay:out"),
            QStringLiteral("arg=method:GetSurfacePlan:surfacePlanDigest:s:out"),
            QStringLiteral("method=ListComponentRuntimeStates"),
            QStringLiteral("arg=method:ListComponentRuntimeStates:"
                           "expectedRuntimeHealthRevision:t:in"),
            QStringLiteral(
                "arg=method:ListComponentRuntimeStates:componentIds:as:out"),
            QStringLiteral(
                "arg=method:ListComponentRuntimeStates:packageDigests:as:out"),
            QStringLiteral(
                "arg=method:ListComponentRuntimeStates:states:as:out"),
            QStringLiteral(
                "arg=method:ListComponentRuntimeStates:reasons:as:out"),
            QStringLiteral(
                "arg=method:ListComponentRuntimeStates:failureCounts:au:out"),
            QStringLiteral("annotation=method:ListComponentRuntimeStates:org."
                           "qtproject.QtDBus.QtTypeName.Out4:QList<uint>"),
            QStringLiteral("method=RetryComponent"),
            QStringLiteral("arg=method:RetryComponent:componentId:s:in"),
            QStringLiteral(
                "arg=method:RetryComponent:expectedPackageDigest:s:in"),
            QStringLiteral(
                "arg=method:RetryComponent:expectedRuntimeHealthRevision:t:in"),
            QStringLiteral(
                "arg=method:RetryComponent:runtimeHealthRevision:t:out"),
            QStringLiteral("method=ActivationStable"),
            QStringLiteral("arg=method:ActivationStable:instanceId:s:in"),
            QStringLiteral("arg=method:ActivationStable:componentId:s:in"),
            QStringLiteral("arg=method:ActivationStable:packageDigest:s:in"),
            QStringLiteral(
                "arg=method:ActivationStable:surfacePlanRevision:t:in"),
            QStringLiteral("method=AuthorizeSurfacePlan"),
            QStringLiteral(
                "arg=method:AuthorizeSurfacePlan:surfacePlanRevision:t:in"),
            QStringLiteral("arg=method:AuthorizeSurfacePlan:accepted:b:out"),
            QStringLiteral("method=CancelSurfacePlanAuthorization"),
            QStringLiteral("arg=method:CancelSurfacePlanAuthorization:"
                           "surfacePlanRevision:t:in"),
            QStringLiteral(
                "arg=method:CancelSurfacePlanAuthorization:cancelled:b:out"),
            QStringLiteral("method=ActivationFailed"),
            QStringLiteral("arg=method:ActivationFailed:instanceId:s:in"),
            QStringLiteral("arg=method:ActivationFailed:componentId:s:in"),
            QStringLiteral("arg=method:ActivationFailed:packageDigest:s:in"),
            QStringLiteral(
                "arg=method:ActivationFailed:surfacePlanRevision:t:in"),
            QStringLiteral("arg=method:ActivationFailed:reason:s:in"),
        });
  }

  void compositorContract() {
    compareContract(
        QStringLiteral(HYPRSHELLD_COMPOSITOR_XML),
        {
            QStringLiteral("node=/org/hyprshelld/Compositor1"),
            QStringLiteral("interface=org.hyprshelld.Compositor1"),
            QStringLiteral("property=Available:b:read"),
            QStringLiteral("annotation=property:Available:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=UnavailableReasonCode:s:read"),
            QStringLiteral("annotation=property:UnavailableReasonCode:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=UnavailableReason:s:read"),
            QStringLiteral("annotation=property:UnavailableReason:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=Writable:b:read"),
            QStringLiteral("annotation=property:Writable:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=Revision:t:read"),
            QStringLiteral("annotation=property:Revision:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=LoadState:s:read"),
            QStringLiteral("annotation=property:LoadState:org.freedesktop.DBus."
                           "Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ManagementState:s:read"),
            QStringLiteral("annotation=property:ManagementState:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=EntrypointDigest:s:read"),
            QStringLiteral("annotation=property:EntrypointDigest:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=CatalogDigest:s:read"),
            QStringLiteral("annotation=property:CatalogDigest:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ActionCatalogDigest:s:read"),
            QStringLiteral("annotation=property:ActionCatalogDigest:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=AppliedRevision:t:read"),
            QStringLiteral("annotation=property:AppliedRevision:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=ApplyState:s:read"),
            QStringLiteral("annotation=property:ApplyState:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=RequiredActivation:s:read"),
            QStringLiteral("annotation=property:RequiredActivation:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=GenerationDigest:s:read"),
            QStringLiteral("annotation=property:GenerationDigest:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=StagedRevision:t:read"),
            QStringLiteral("annotation=property:StagedRevision:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=StagedGenerationDigest:s:read"),
            QStringLiteral("annotation=property:StagedGenerationDigest:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SessionConfigurationState:s:read"),
            QStringLiteral("annotation=property:SessionConfigurationState:org.freedesktop."
                           "DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=WallpaperTransitionRulesReady:b:read"),
            QStringLiteral("annotation=property:WallpaperTransitionRulesReady:org.freedesktop.DBus.Property.EmitsChangedSignal:false"),
            QStringLiteral("property=DisplayConfirmationState:s:read"),
            QStringLiteral("annotation=property:DisplayConfirmationState:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DisplayConfirmationRevision:t:read"),
            QStringLiteral(
                "annotation=property:DisplayConfirmationRevision:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DisplayConfirmationDeadlineMs:t:read"),
            QStringLiteral(
                "annotation=property:DisplayConfirmationDeadlineMs:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=DisplayConfirmationGeneration:s:read"),
            QStringLiteral(
                "annotation=property:DisplayConfirmationGeneration:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SharedBorderSyncState:s:read"),
            QStringLiteral("annotation=property:SharedBorderSyncState:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SharedBorderSourceRevision:t:read"),
            QStringLiteral("annotation=property:SharedBorderSourceRevision:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SharedBorderSyncError:s:read"),
            QStringLiteral("annotation=property:SharedBorderSyncError:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SharedSpacingSyncState:s:read"),
            QStringLiteral("annotation=property:SharedSpacingSyncState:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SharedSpacingSourceRevision:t:read"),
            QStringLiteral(
                "annotation=property:SharedSpacingSourceRevision:org."
                "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("property=SharedSpacingSyncError:s:read"),
            QStringLiteral("annotation=property:SharedSpacingSyncError:org."
                           "freedesktop.DBus.Property.EmitsChangedSignal:true"),
            QStringLiteral("method=GetSnapshot"),
            QStringLiteral("arg=method:GetSnapshot:snapshot:ay:out"),
            QStringLiteral("arg=method:GetSnapshot:revision:t:out"),
            QStringLiteral("arg=method:GetSnapshot:catalogDigest:s:out"),
            QStringLiteral("arg=method:GetSnapshot:actionCatalogDigest:s:out"),
            QStringLiteral("method=GetOptionCatalog"),
            QStringLiteral("arg=method:GetOptionCatalog:optionCatalog:ay:out"),
            QStringLiteral("arg=method:GetOptionCatalog:catalogDigest:s:out"),
            QStringLiteral("method=GetActionCatalog"),
            QStringLiteral("arg=method:GetActionCatalog:actionCatalog:ay:out"),
            QStringLiteral(
                "arg=method:GetActionCatalog:actionCatalogDigest:s:out"),
            QStringLiteral("arg=method:GetActionCatalog:configSchema:ay:out"),
            QStringLiteral(
                "arg=method:GetActionCatalog:configSchemaDigest:s:out"),
            QStringLiteral("method=ReplaceSnapshot"),
            QStringLiteral("arg=method:ReplaceSnapshot:expectedRevision:t:in"),
            QStringLiteral(
                "arg=method:ReplaceSnapshot:expectedCatalogDigest:s:in"),
            QStringLiteral(
                "arg=method:ReplaceSnapshot:expectedActionCatalogDigest:s:in"),
            QStringLiteral(
                "arg=method:ReplaceSnapshot:candidateSnapshot:ay:in"),
            QStringLiteral("arg=method:ReplaceSnapshot:revision:t:out"),
            QStringLiteral("method=Apply"),
            QStringLiteral("arg=method:Apply:expectedRevision:t:in"),
            QStringLiteral("arg=method:Apply:expectedCatalogDigest:s:in"),
            QStringLiteral("arg=method:Apply:expectedActionCatalogDigest:s:in"),
            QStringLiteral("arg=method:Apply:appliedRevision:t:out"),
            QStringLiteral("arg=method:Apply:generationDigest:s:out"),
            QStringLiteral("method=Recover"),
            QStringLiteral("arg=method:Recover:expectedRevision:t:in"),
            QStringLiteral("arg=method:Recover:expectedCatalogDigest:s:in"),
            QStringLiteral(
                "arg=method:Recover:expectedActionCatalogDigest:s:in"),
            QStringLiteral("arg=method:Recover:revision:t:out"),
            QStringLiteral("arg=method:Recover:appliedRevision:t:out"),
            QStringLiteral("arg=method:Recover:generationDigest:s:out"),
            QStringLiteral("method=ResolveMissingConfiguration"),
            QStringLiteral("arg=method:ResolveMissingConfiguration:expectedRevision:t:in"),
            QStringLiteral("arg=method:ResolveMissingConfiguration:restoreLastGood:b:in"),
            QStringLiteral("arg=method:ResolveMissingConfiguration:revision:t:out"),
            QStringLiteral("method=AdoptManagedConfiguration"),
            QStringLiteral(
                "arg=method:AdoptManagedConfiguration:expectedRevision:t:in"),
            QStringLiteral("arg=method:AdoptManagedConfiguration:"
                           "expectedCatalogDigest:s:in"),
            QStringLiteral("arg=method:AdoptManagedConfiguration:"
                           "expectedActionCatalogDigest:s:in"),
            QStringLiteral("arg=method:AdoptManagedConfiguration:"
                           "expectedEntrypointDigest:s:in"),
            QStringLiteral(
                "arg=method:AdoptManagedConfiguration:appliedRevision:t:out"),
            QStringLiteral(
                "arg=method:AdoptManagedConfiguration:generationDigest:s:out"),
            QStringLiteral(
                "arg=method:AdoptManagedConfiguration:entrypointDigest:s:out"),
            QStringLiteral("method=GetConnectedDisplays"),
            QStringLiteral("arg=method:GetConnectedDisplays:topology:ay:out"),
            QStringLiteral(
                "arg=method:GetConnectedDisplays:observedAtMs:t:out"),
            QStringLiteral("method=GetConnectedInputDevices"),
            QStringLiteral(
                "arg=method:GetConnectedInputDevices:inventory:ay:out"),
            QStringLiteral(
                "arg=method:GetConnectedInputDevices:observedAtMs:t:out"),
            QStringLiteral("method=PreviewDisplayConfiguration"),
            QStringLiteral(
                "arg=method:PreviewDisplayConfiguration:expectedRevision:t:in"),
            QStringLiteral("arg=method:PreviewDisplayConfiguration:"
                           "expectedCatalogDigest:s:in"),
            QStringLiteral("arg=method:PreviewDisplayConfiguration:"
                           "expectedActionCatalogDigest:s:in"),
            QStringLiteral(
                "arg=method:PreviewDisplayConfiguration:profile:ay:in"),
            QStringLiteral(
                "arg=method:PreviewDisplayConfiguration:timeoutSeconds:u:in"),
            QStringLiteral(
                "arg=method:PreviewDisplayConfiguration:previewRevision:t:out"),
            QStringLiteral("arg=method:PreviewDisplayConfiguration:"
                           "confirmationToken:s:out"),
            QStringLiteral(
                "arg=method:PreviewDisplayConfiguration:deadlineMs:t:out"),
            QStringLiteral("arg=method:PreviewDisplayConfiguration:"
                           "generationDigest:s:out"),
            QStringLiteral("method=GetPendingDisplayConfirmation"),
            QStringLiteral("arg=method:GetPendingDisplayConfirmation:"
                           "confirmationToken:s:out"),
            QStringLiteral("arg=method:GetPendingDisplayConfirmation:"
                           "previewRevision:t:out"),
            QStringLiteral(
                "arg=method:GetPendingDisplayConfirmation:deadlineMs:t:out"),
            QStringLiteral("arg=method:GetPendingDisplayConfirmation:"
                           "generationDigest:s:out"),
            QStringLiteral("method=ConfirmDisplayConfiguration"),
            QStringLiteral("arg=method:ConfirmDisplayConfiguration:"
                           "confirmationToken:s:in"),
            QStringLiteral(
                "arg=method:ConfirmDisplayConfiguration:revision:t:out"),
            QStringLiteral("arg=method:ConfirmDisplayConfiguration:"
                           "generationDigest:s:out"),
            QStringLiteral("method=RevertDisplayConfiguration"),
            QStringLiteral(
                "arg=method:RevertDisplayConfiguration:confirmationToken:s:in"),
            QStringLiteral(
                "arg=method:RevertDisplayConfiguration:revision:t:out"),
            QStringLiteral("method=RetrySharedBorderSync"),
            QStringLiteral("method=RetrySharedSpacingSync"),
        });
  }

  void compositor2AuthorityContract() {
    const auto path =
        QFileInfo(QStringLiteral(HYPRSHELLD_COMPOSITOR_XML))
            .dir()
            .filePath(QStringLiteral("org.hyprshelld.Compositor2.xml"));
    const auto expected = QString::fromLatin1(R"dbus(
node=/org/hyprshelld/Compositor2
interface=org.hyprshelld.Compositor2
property=Available:b:read
annotation=property:Available:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=Writable:b:read
annotation=property:Writable:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=AuthorityId:s:read
annotation=property:AuthorityId:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=Revision:t:read
annotation=property:Revision:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=LoadState:s:read
annotation=property:LoadState:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=ManagementState:s:read
annotation=property:ManagementState:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=EntrypointDigest:s:read
annotation=property:EntrypointDigest:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=CatalogDigest:s:read
annotation=property:CatalogDigest:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=ActionCatalogDigest:s:read
annotation=property:ActionCatalogDigest:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=AppliedRevision:t:read
annotation=property:AppliedRevision:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=ApplyState:s:read
annotation=property:ApplyState:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=RequiredActivation:s:read
annotation=property:RequiredActivation:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=GenerationDigest:s:read
annotation=property:GenerationDigest:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=DisplayConfirmationState:s:read
annotation=property:DisplayConfirmationState:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=DisplayConfirmationRevision:t:read
annotation=property:DisplayConfirmationRevision:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=DisplayConfirmationDeadlineMs:t:read
annotation=property:DisplayConfirmationDeadlineMs:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=DisplayConfirmationGeneration:s:read
annotation=property:DisplayConfirmationGeneration:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=SharedBorderSyncState:s:read
annotation=property:SharedBorderSyncState:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=SharedBorderSourceRevision:t:read
annotation=property:SharedBorderSourceRevision:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=SharedBorderSyncError:s:read
annotation=property:SharedBorderSyncError:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=SharedSpacingSyncState:s:read
annotation=property:SharedSpacingSyncState:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=SharedSpacingSourceRevision:t:read
annotation=property:SharedSpacingSourceRevision:org.freedesktop.DBus.Property.EmitsChangedSignal:true
property=SharedSpacingSyncError:s:read
annotation=property:SharedSpacingSyncError:org.freedesktop.DBus.Property.EmitsChangedSignal:true
method=GetSnapshot
arg=method:GetSnapshot:snapshot:ay:out
arg=method:GetSnapshot:authorityId:s:out
arg=method:GetSnapshot:revision:t:out
arg=method:GetSnapshot:catalogDigest:s:out
arg=method:GetSnapshot:actionCatalogDigest:s:out
method=GetOptionCatalog
arg=method:GetOptionCatalog:optionCatalog:ay:out
arg=method:GetOptionCatalog:authorityId:s:out
arg=method:GetOptionCatalog:revision:t:out
arg=method:GetOptionCatalog:catalogDigest:s:out
arg=method:GetOptionCatalog:actionCatalogDigest:s:out
method=GetActionCatalog
arg=method:GetActionCatalog:actionCatalog:ay:out
arg=method:GetActionCatalog:configSchema:ay:out
arg=method:GetActionCatalog:authorityId:s:out
arg=method:GetActionCatalog:revision:t:out
arg=method:GetActionCatalog:catalogDigest:s:out
arg=method:GetActionCatalog:actionCatalogDigest:s:out
arg=method:GetActionCatalog:configSchemaDigest:s:out
method=ReplaceSnapshot
arg=method:ReplaceSnapshot:expectedAuthorityId:s:in
arg=method:ReplaceSnapshot:expectedRevision:t:in
arg=method:ReplaceSnapshot:expectedCatalogDigest:s:in
arg=method:ReplaceSnapshot:expectedActionCatalogDigest:s:in
arg=method:ReplaceSnapshot:candidateSnapshot:ay:in
arg=method:ReplaceSnapshot:revision:t:out
method=Apply
arg=method:Apply:expectedAuthorityId:s:in
arg=method:Apply:expectedRevision:t:in
arg=method:Apply:expectedCatalogDigest:s:in
arg=method:Apply:expectedActionCatalogDigest:s:in
arg=method:Apply:appliedRevision:t:out
arg=method:Apply:generationDigest:s:out
method=Recover
arg=method:Recover:expectedAuthorityId:s:in
arg=method:Recover:expectedRevision:t:in
arg=method:Recover:expectedCatalogDigest:s:in
arg=method:Recover:expectedActionCatalogDigest:s:in
arg=method:Recover:revision:t:out
arg=method:Recover:appliedRevision:t:out
arg=method:Recover:generationDigest:s:out
method=AdoptManagedConfiguration
arg=method:AdoptManagedConfiguration:expectedAuthorityId:s:in
arg=method:AdoptManagedConfiguration:expectedRevision:t:in
arg=method:AdoptManagedConfiguration:expectedCatalogDigest:s:in
arg=method:AdoptManagedConfiguration:expectedActionCatalogDigest:s:in
arg=method:AdoptManagedConfiguration:expectedEntrypointDigest:s:in
arg=method:AdoptManagedConfiguration:appliedRevision:t:out
arg=method:AdoptManagedConfiguration:generationDigest:s:out
arg=method:AdoptManagedConfiguration:entrypointDigest:s:out
method=GetConnectedDisplays
arg=method:GetConnectedDisplays:topology:ay:out
arg=method:GetConnectedDisplays:observedAtMs:t:out
method=GetConnectedInputDevices
arg=method:GetConnectedInputDevices:inventory:ay:out
arg=method:GetConnectedInputDevices:observedAtMs:t:out
method=PreviewDisplayConfiguration
arg=method:PreviewDisplayConfiguration:expectedAuthorityId:s:in
arg=method:PreviewDisplayConfiguration:expectedRevision:t:in
arg=method:PreviewDisplayConfiguration:expectedCatalogDigest:s:in
arg=method:PreviewDisplayConfiguration:expectedActionCatalogDigest:s:in
arg=method:PreviewDisplayConfiguration:profile:ay:in
arg=method:PreviewDisplayConfiguration:timeoutSeconds:u:in
arg=method:PreviewDisplayConfiguration:previewRevision:t:out
arg=method:PreviewDisplayConfiguration:confirmationToken:s:out
arg=method:PreviewDisplayConfiguration:deadlineMs:t:out
arg=method:PreviewDisplayConfiguration:generationDigest:s:out
method=GetPendingDisplayConfirmation
arg=method:GetPendingDisplayConfirmation:authorityId:s:out
arg=method:GetPendingDisplayConfirmation:confirmationToken:s:out
arg=method:GetPendingDisplayConfirmation:previewRevision:t:out
arg=method:GetPendingDisplayConfirmation:deadlineMs:t:out
arg=method:GetPendingDisplayConfirmation:generationDigest:s:out
method=ConfirmDisplayConfiguration
arg=method:ConfirmDisplayConfiguration:expectedAuthorityId:s:in
arg=method:ConfirmDisplayConfiguration:expectedPreviewRevision:t:in
arg=method:ConfirmDisplayConfiguration:confirmationToken:s:in
arg=method:ConfirmDisplayConfiguration:revision:t:out
arg=method:ConfirmDisplayConfiguration:generationDigest:s:out
method=RevertDisplayConfiguration
arg=method:RevertDisplayConfiguration:expectedAuthorityId:s:in
arg=method:RevertDisplayConfiguration:expectedPreviewRevision:t:in
arg=method:RevertDisplayConfiguration:confirmationToken:s:in
arg=method:RevertDisplayConfiguration:revision:t:out
method=RetrySharedBorderSync
arg=method:RetrySharedBorderSync:expectedAuthorityId:s:in
arg=method:RetrySharedBorderSync:expectedRevision:t:in
arg=method:RetrySharedBorderSync:expectedCatalogDigest:s:in
arg=method:RetrySharedBorderSync:expectedActionCatalogDigest:s:in
method=RetrySharedSpacingSync
arg=method:RetrySharedSpacingSync:expectedAuthorityId:s:in
arg=method:RetrySharedSpacingSync:expectedRevision:t:in
arg=method:RetrySharedSpacingSync:expectedCatalogDigest:s:in
arg=method:RetrySharedSpacingSync:expectedActionCatalogDigest:s:in
method=GetRestartPlan
arg=method:GetRestartPlan:expectedAuthorityId:s:in
arg=method:GetRestartPlan:expectedRevision:t:in
arg=method:GetRestartPlan:expectedCatalogDigest:s:in
arg=method:GetRestartPlan:expectedActionCatalogDigest:s:in
arg=method:GetRestartPlan:operationKind:s:in
arg=method:GetRestartPlan:requestId:s:in
arg=method:GetRestartPlan:plan:ay:out
arg=method:GetRestartPlan:planId:s:out
arg=method:GetRestartPlan:planDigest:s:out
arg=method:GetRestartPlan:disclosureVersion:u:out
method=AuthorizeRestart
arg=method:AuthorizeRestart:expectedAuthorityId:s:in
arg=method:AuthorizeRestart:expectedRevision:t:in
arg=method:AuthorizeRestart:expectedCatalogDigest:s:in
arg=method:AuthorizeRestart:expectedActionCatalogDigest:s:in
arg=method:AuthorizeRestart:requestId:s:in
arg=method:AuthorizeRestart:planId:s:in
arg=method:AuthorizeRestart:planDigest:s:in
arg=method:AuthorizeRestart:disclosureVersion:u:in
arg=method:AuthorizeRestart:operationId:s:out
arg=method:AuthorizeRestart:status:ay:out
method=GetActiveRestart
arg=method:GetActiveRestart:active:b:out
arg=method:GetActiveRestart:authorityId:s:out
arg=method:GetActiveRestart:revision:t:out
arg=method:GetActiveRestart:operationId:s:out
arg=method:GetActiveRestart:status:ay:out
method=GetRestartOperation
arg=method:GetRestartOperation:operationId:s:in
arg=method:GetRestartOperation:found:b:out
arg=method:GetRestartOperation:availability:s:out
arg=method:GetRestartOperation:authorityId:s:out
arg=method:GetRestartOperation:revision:t:out
arg=method:GetRestartOperation:payloadDigest:s:out
arg=method:GetRestartOperation:payload:ay:out
method=LookupRestartRequest
arg=method:LookupRestartRequest:requestId:s:in
arg=method:LookupRestartRequest:found:b:out
arg=method:LookupRestartRequest:availability:s:out
arg=method:LookupRestartRequest:operationId:s:out
arg=method:LookupRestartRequest:authorityId:s:out
arg=method:LookupRestartRequest:revision:t:out
arg=method:LookupRestartRequest:payloadDigest:s:out
arg=method:LookupRestartRequest:payload:ay:out
method=GetRestartResults
arg=method:GetRestartResults:afterResultSequence:t:in
arg=method:GetRestartResults:limit:u:in
arg=method:GetRestartResults:unreadResults:a(tstssay):out
arg=method:GetRestartResults:nextResultSequence:t:out
arg=method:GetRestartResults:hasMore:b:out
arg=method:GetRestartResults:hasLatestAcknowledged:b:out
arg=method:GetRestartResults:latestSequence:t:out
arg=method:GetRestartResults:latestAuthorityId:s:out
arg=method:GetRestartResults:latestRevision:t:out
arg=method:GetRestartResults:latestOperationId:s:out
arg=method:GetRestartResults:latestResultDigest:s:out
arg=method:GetRestartResults:latestStatus:ay:out
annotation=method:GetRestartResults:org.qtproject.QtDBus.QtTypeName.Out0:HyprShelld::Compositor2::RestartResultRows
method=AcknowledgeRestartResult
arg=method:AcknowledgeRestartResult:authorityId:s:in
arg=method:AcknowledgeRestartResult:revision:t:in
arg=method:AcknowledgeRestartResult:operationId:s:in
arg=method:AcknowledgeRestartResult:resultDigest:s:in
method=GetRepairStatus
arg=method:GetRepairStatus:status:ay:out
arg=method:GetRepairStatus:repairId:s:out
arg=method:GetRepairStatus:observedAuthorityKind:s:out
arg=method:GetRepairStatus:observedAuthorityId:s:out
arg=method:GetRepairStatus:observedRevision:t:out
arg=method:GetRepairStatus:statusDigest:s:out
method=GetExactPriorRestorePlan
arg=method:GetExactPriorRestorePlan:expectedRepairId:s:in
arg=method:GetExactPriorRestorePlan:expectedAuthorityKind:s:in
arg=method:GetExactPriorRestorePlan:expectedAuthorityId:s:in
arg=method:GetExactPriorRestorePlan:expectedRevision:t:in
arg=method:GetExactPriorRestorePlan:expectedStatusDigest:s:in
arg=method:GetExactPriorRestorePlan:requestId:s:in
arg=method:GetExactPriorRestorePlan:plan:ay:out
arg=method:GetExactPriorRestorePlan:planId:s:out
arg=method:GetExactPriorRestorePlan:planDigest:s:out
arg=method:GetExactPriorRestorePlan:disclosureVersion:u:out
method=RestoreExactPrior
arg=method:RestoreExactPrior:expectedRepairId:s:in
arg=method:RestoreExactPrior:expectedAuthorityKind:s:in
arg=method:RestoreExactPrior:expectedAuthorityId:s:in
arg=method:RestoreExactPrior:expectedRevision:t:in
arg=method:RestoreExactPrior:expectedStatusDigest:s:in
arg=method:RestoreExactPrior:requestId:s:in
arg=method:RestoreExactPrior:planId:s:in
arg=method:RestoreExactPrior:planDigest:s:in
arg=method:RestoreExactPrior:disclosureVersion:u:in
arg=method:RestoreExactPrior:restoredAuthorityKind:s:out
arg=method:RestoreExactPrior:restoredAuthorityId:s:out
arg=method:RestoreExactPrior:restoredRevision:t:out
arg=method:RestoreExactPrior:repairResultId:s:out
arg=method:RestoreExactPrior:repairResultDigest:s:out
method=GetResetPlan
arg=method:GetResetPlan:expectedRepairId:s:in
arg=method:GetResetPlan:expectedAuthorityKind:s:in
arg=method:GetResetPlan:expectedAuthorityId:s:in
arg=method:GetResetPlan:expectedRevision:t:in
arg=method:GetResetPlan:expectedStatusDigest:s:in
arg=method:GetResetPlan:requestId:s:in
arg=method:GetResetPlan:plan:ay:out
arg=method:GetResetPlan:planId:s:out
arg=method:GetResetPlan:planDigest:s:out
arg=method:GetResetPlan:disclosureVersion:u:out
method=ResetAuthorityToDefaults
arg=method:ResetAuthorityToDefaults:expectedRepairId:s:in
arg=method:ResetAuthorityToDefaults:expectedAuthorityKind:s:in
arg=method:ResetAuthorityToDefaults:expectedAuthorityId:s:in
arg=method:ResetAuthorityToDefaults:expectedRevision:t:in
arg=method:ResetAuthorityToDefaults:expectedStatusDigest:s:in
arg=method:ResetAuthorityToDefaults:requestId:s:in
arg=method:ResetAuthorityToDefaults:planId:s:in
arg=method:ResetAuthorityToDefaults:planDigest:s:in
arg=method:ResetAuthorityToDefaults:disclosureVersion:u:in
arg=method:ResetAuthorityToDefaults:newAuthorityKind:s:out
arg=method:ResetAuthorityToDefaults:newAuthorityId:s:out
arg=method:ResetAuthorityToDefaults:newRevision:t:out
arg=method:ResetAuthorityToDefaults:backupId:s:out
arg=method:ResetAuthorityToDefaults:repairResultId:s:out
arg=method:ResetAuthorityToDefaults:repairResultDigest:s:out
method=LookupRepairRequest
arg=method:LookupRepairRequest:requestId:s:in
arg=method:LookupRepairRequest:found:b:out
arg=method:LookupRepairRequest:availability:s:out
arg=method:LookupRepairRequest:repairId:s:out
arg=method:LookupRepairRequest:repairResultId:s:out
arg=method:LookupRepairRequest:outcome:s:out
arg=method:LookupRepairRequest:authorityKind:s:out
arg=method:LookupRepairRequest:authorityId:s:out
arg=method:LookupRepairRequest:revision:t:out
arg=method:LookupRepairRequest:payloadDigest:s:out
arg=method:LookupRepairRequest:payload:ay:out
method=GetRepairResults
arg=method:GetRepairResults:afterResultSequence:t:in
arg=method:GetRepairResults:limit:u:in
arg=method:GetRepairResults:unreadResults:a(tsssssstsay):out
arg=method:GetRepairResults:nextResultSequence:t:out
arg=method:GetRepairResults:hasMore:b:out
arg=method:GetRepairResults:hasLatestAcknowledged:b:out
arg=method:GetRepairResults:latestSequence:t:out
arg=method:GetRepairResults:latestRepairResultId:s:out
arg=method:GetRepairResults:latestRepairId:s:out
arg=method:GetRepairResults:latestRequestId:s:out
arg=method:GetRepairResults:latestOutcome:s:out
arg=method:GetRepairResults:latestAuthorityKind:s:out
arg=method:GetRepairResults:latestAuthorityId:s:out
arg=method:GetRepairResults:latestRevision:t:out
arg=method:GetRepairResults:latestResultDigest:s:out
arg=method:GetRepairResults:latestResult:ay:out
annotation=method:GetRepairResults:org.qtproject.QtDBus.QtTypeName.Out0:HyprShelld::Compositor2::RepairResultRows
method=AcknowledgeRepairResult
arg=method:AcknowledgeRepairResult:repairId:s:in
arg=method:AcknowledgeRepairResult:repairResultId:s:in
arg=method:AcknowledgeRepairResult:authorityKind:s:in
arg=method:AcknowledgeRepairResult:authorityId:s:in
arg=method:AcknowledgeRepairResult:revision:t:in
arg=method:AcknowledgeRepairResult:resultDigest:s:in
)dbus")
                              .trimmed()
                              .split(u'\n');
    compareContract(path, expected);
  }

  void compositor2ResultRowMarshallingContract() {
    using namespace HyprShelld::Compositor2;

    const auto restartRowType = qDBusRegisterMetaType<RestartResultRow>();
    const auto restartRowsType = qDBusRegisterMetaType<RestartResultRows>();
    const auto repairRowType = qDBusRegisterMetaType<RepairResultRow>();
    const auto repairRowsType = qDBusRegisterMetaType<RepairResultRows>();

    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(restartRowType)),
             QByteArrayLiteral("(tstssay)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(restartRowsType)),
             QByteArrayLiteral("a(tstssay)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(repairRowType)),
             QByteArrayLiteral("(tsssssstsay)"));
    QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(repairRowsType)),
             QByteArrayLiteral("a(tsssssstsay)"));

    const RestartResultRows restartRows{{
        .sequence = 7,
        .authorityId = QStringLiteral("0123456789abcdef0123456789abcdef"),
        .revision = 11,
        .operationId = QStringLiteral("11111111111111111111111111111111"),
        .resultDigest = QString(64, QLatin1Char('a')),
        .status = QByteArrayLiteral("{\"outcome\":\"complete\"}\n"),
    }};
    const RepairResultRows repairRows{{
        .sequence = 13,
        .repairResultId = QStringLiteral("22222222222222222222222222222222"),
        .repairId = QStringLiteral("33333333333333333333333333333333"),
        .requestId = QStringLiteral("44444444444444444444444444444444"),
        .outcome = QStringLiteral("restored"),
        .authorityKind = QStringLiteral("v2"),
        .authorityId = QStringLiteral("55555555555555555555555555555555"),
        .revision = 17,
        .resultDigest = QString(64, QLatin1Char('b')),
        .result = QByteArrayLiteral("{\"outcome\":\"restored\"}\n"),
    }};

    const auto restartVariant = QVariant::fromValue(restartRows);
    const auto repairVariant = QVariant::fromValue(repairRows);
    QCOMPARE(restartVariant.metaType(), restartRowsType);
    QCOMPARE(repairVariant.metaType(), repairRowsType);
    QVERIFY(qvariant_cast<RestartResultRows>(restartVariant) == restartRows);
    QVERIFY(qvariant_cast<RepairResultRows>(repairVariant) == repairRows);
  }

  void compositor2AuthorityDocumentationContract() {
    const auto compositor1Path = QStringLiteral(HYPRSHELLD_COMPOSITOR_XML);
    const auto compositor2Path =
        QFileInfo(compositor1Path)
            .dir()
            .filePath(QStringLiteral("org.hyprshelld.Compositor2.xml"));
    QString error;

    const auto compositor1 = readTextFile(compositor1Path, error).simplified();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(compositor1.contains(
        QStringLiteral("never opens a revision-only mutation window")));
    QVERIFY(compositor1.contains(
        QStringLiteral("Available and Writable remain permanently false")));
    QVERIFY(compositor1.contains(QStringLiteral(
        "no legacy desired-state property tuple is authoritative")));
    QVERIFY(compositor1.contains(
        QStringLiteral("Legacy sentinel value: permanently false once "
                       "Compositor2 is present")));
    QVERIFY(compositor1.contains(
        QStringLiteral("exact readable-method allowlist is "
                       "GetConnectedDisplays and GetConnectedInputDevices")));
    QVERIFY(compositor1.contains(QStringLiteral(
        "Every other method, including all desired-state reads, catalog reads, "
        "confirmation-capability reads, and every mutation, permanently "
        "returns org.hyprshelld.Compositor1.Error.UpgradeRequired")));
    QVERIFY(compositor1.contains(
        QStringLiteral("org.hyprshelld.Compositor1.Error.UpgradeRequired")));
    QVERIFY(
        !compositor1.contains(QStringLiteral("runtime observations such as")));
    QVERIFY(!compositor1.contains(
        QStringLiteral("GetConnectedInputDevices may remain readable")));
    QVERIFY(compositor1.contains(
        QStringLiteral("must not fall back to this interface")));
    QVERIFY(compositor1.contains(
        QStringLiteral("does not widen this exhaustive allowlist")));

    const auto compositor2 = readTextFile(compositor2Path, error).simplified();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(compositor2.contains(
        QStringLiteral("This dormant interface is served by the existing "
                       "org.hyprshelld.Compositor1 bus owner")));
    QVERIFY(compositor2.contains(
        QStringLiteral("store lease, writer, or D-Bus activation name")));

    const auto replace = methodDocumentation(
        compositor2Path, QStringLiteral("ReplaceSnapshot"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(replace.contains(
        QStringLiteral("candidate must embed exactly expectedAuthorityId and "
                       "expectedRevision")));
    QVERIFY(
        replace.contains(QStringLiteral("AuthorityId is checked before either "
                                        "catalog digest and before revision")));
    QVERIFY(replace.contains(
        QStringLiteral("current verified Config1 projection")));
    QVERIFY(replace.contains(
        QStringLiteral("exact unique final protected maximized-window rule")));

    const auto optionCatalog = methodDocumentation(
        compositor2Path, QStringLiteral("GetOptionCatalog"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(optionCatalog.contains(
        QStringLiteral("one coherent retained authority tuple")));
    QVERIFY(optionCatalog.contains(QStringLiteral(
        "authorityId, revision, catalogDigest, and actionCatalogDigest")));

    const auto actionCatalog = methodDocumentation(
        compositor2Path, QStringLiteral("GetActionCatalog"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(actionCatalog.contains(QStringLiteral(
        "action catalog is bounded to 1 MiB and the schema to 2 MiB")));
    QVERIFY(actionCatalog.contains(
        QStringLiteral("never reopens their source paths")));
    QVERIFY(actionCatalog.contains(
        QStringLiteral("one coherent retained authority tuple")));

    const auto inputDevices = methodDocumentation(
        compositor2Path, QStringLiteral("GetConnectedInputDevices"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(inputDevices.contains(
        QStringLiteral("fresh authenticated `j/devices` query")));
    QVERIFY(inputDevices.contains(
        QStringLiteral("old observations are not cached as current")));

    for (const auto &methodName :
         {QStringLiteral("ConfirmDisplayConfiguration"),
          QStringLiteral("RevertDisplayConfiguration")}) {
      const auto documentation =
          methodDocumentation(compositor2Path, methodName, error);
      QVERIFY2(error.isEmpty(), qPrintable(error));
      QVERIFY2(documentation.contains(QStringLiteral("expectedAuthorityId")),
               qPrintable(methodName));
      QVERIFY2(
          documentation.contains(QStringLiteral("expectedPreviewRevision")),
          qPrintable(methodName));
      QVERIFY2(documentation.contains(QStringLiteral(
                   "org.hyprshelld.Compositor2.Error.StaleAuthority")),
               qPrintable(methodName));
      QVERIFY2(documentation.contains(QStringLiteral(
                   "org.hyprshelld.Compositor2.Error.StaleRevision")),
               qPrintable(methodName));
      QVERIFY2(documentation.contains(
                   QStringLiteral("catalog digest, and action-catalog digest")),
               qPrintable(methodName));
      QVERIFY2(documentation.contains(QStringLiteral(
                   "rechecked immediately before any Desired write")),
               qPrintable(methodName));
    }

    const auto restartPlan = methodDocumentation(
        compositor2Path, QStringLiteral("GetRestartPlan"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(restartPlan.contains(
        QStringLiteral("operationKind apply or recovery")));
    QVERIFY(restartPlan.contains(
        QStringLiteral("at most 64 unexpired plans and 4 MiB")));
    QVERIFY(restartPlan.contains(QStringLiteral("PlanCapacity")));

    const auto authorizeRestart = methodDocumentation(
        compositor2Path, QStringLiteral("AuthorizeRestart"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(authorizeRestart.contains(QStringLiteral("prepared-authorized")));
    QVERIFY(authorizeRestart.contains(QStringLiteral("StalePlan")));
    QVERIFY(authorizeRestart.contains(
        QStringLiteral("request lookup precedes current-authority CAS")));

    for (const auto &methodName : {QStringLiteral("GetRestartOperation"),
                                   QStringLiteral("LookupRestartRequest")}) {
      const auto documentation =
          methodDocumentation(compositor2Path, methodName, error);
      QVERIFY2(error.isEmpty(), qPrintable(error));
      QVERIFY2(documentation.contains(QStringLiteral(
                   "active, unread-result, latest-acknowledged")),
               qPrintable(methodName));
      QVERIFY2(documentation.contains(QStringLiteral("tombstone-only")),
               qPrintable(methodName));
      QVERIFY2(documentation.contains(QStringLiteral("payloadDigest")),
               qPrintable(methodName));
      QVERIFY2(documentation.contains(QStringLiteral("found is false")),
               qPrintable(methodName));
    }

    const auto restartResults = methodDocumentation(
        compositor2Path, QStringLiteral("GetRestartResults"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(restartResults.contains(QStringLiteral("limit is 1 through 64")));
    QVERIFY(restartResults.contains(QStringLiteral("at most 4 MiB")));
    QVERIFY(restartResults.contains(
        QStringLiteral("latest acknowledged result is returned explicitly")));

    const auto acknowledgeRestart = methodDocumentation(
        compositor2Path, QStringLiteral("AcknowledgeRestartResult"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(acknowledgeRestart.contains(QStringLiteral("idempotent")));
    QVERIFY(acknowledgeRestart.contains(
        QStringLiteral("retains that result as the explicitly queryable latest "
                       "acknowledged")));

    for (const auto &methodName : {QStringLiteral("RetrySharedBorderSync"),
                                   QStringLiteral("RetrySharedSpacingSync")}) {
      const auto documentation =
          methodDocumentation(compositor2Path, methodName, error);
      QVERIFY2(error.isEmpty(), qPrintable(error));
      QVERIFY2(documentation.contains(QStringLiteral("CAS errors")),
               qPrintable(methodName));
      QVERIFY2(documentation.contains(QStringLiteral(
                   "org.hyprshelld.Compositor2.Error.StaleAuthority")),
               qPrintable(methodName));
      QVERIFY2(documentation.contains(QStringLiteral(
                   "org.hyprshelld.Compositor2.Error.StaleRevision")),
               qPrintable(methodName));
    }

    const auto status = methodDocumentation(
        compositor2Path, QStringLiteral("GetRepairStatus"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(status.contains(QStringLiteral(
        "observedAuthorityKind is exactly v1, v2, absent, or unreadable")));
    QVERIFY(
        status.contains(QStringLiteral("V1 carries its exact observed revision "
                                       "without an invented authority ID")));
    QVERIFY(status.contains(
        QStringLiteral("V2 carries its exact authority ID and revision")));
    QVERIFY(status.contains(QStringLiteral(
        "absent and unreadable carry an empty ID and zero revision")));
    QVERIFY(status.contains(QStringLiteral("degraded repair-only mode")));

    const auto restorePlan = methodDocumentation(
        compositor2Path, QStringLiteral("GetExactPriorRestorePlan"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(restorePlan.contains(
        QStringLiteral("complete prior authority is provably recoverable")));
    QVERIFY(restorePlan.contains(
        QStringLiteral("client-generated request ID before confirmation")));
    QVERIFY(restorePlan.contains(
        QStringLiteral("does not restore or mutate any state")));

    const auto restore = methodDocumentation(
        compositor2Path, QStringLiteral("RestoreExactPrior"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(restore.contains(QStringLiteral("complete exact prior authority")));
    QVERIFY(restore.contains(QStringLiteral("permanent request tombstone")));
    QVERIFY(restore.contains(QStringLiteral(
        "request ID, plan ID, plan digest, and disclosure version")));
    QVERIFY(restore.contains(
        QStringLiteral("restored authority kind, ID, and revision")));
    QVERIFY(restore.contains(QStringLiteral("repair-result ID and digest")));
    QVERIFY(restore.contains(QStringLiteral("never starts Hyprland")));

    const auto resetPlan = methodDocumentation(
        compositor2Path, QStringLiteral("GetResetPlan"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(resetPlan.contains(QStringLiteral(
        "only when no complete exact prior authority is provably restorable")));
    QVERIFY(resetPlan.contains(
        QStringLiteral("client-generated request ID before confirmation")));
    QVERIFY(resetPlan.contains(
        QStringLiteral("org.hyprshelld.Compositor2.Error.ExactPriorRequired")));

    const auto reset = methodDocumentation(
        compositor2Path, QStringLiteral("ResetAuthorityToDefaults"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(reset.contains(
        QStringLiteral("complete descriptor-relative, fsynced archive")));
    QVERIFY(reset.contains(QStringLiteral(
        "authority and revision, exact status and plan digests")));
    QVERIFY(reset.contains(QStringLiteral(
        "request ID is supplied exactly once and precedes the plan tuple")));
    QVERIFY(reset.contains(
        QStringLiteral("expectedAuthorityKind v1, absent, or unreadable")));
    QVERIFY(reset.contains(QStringLiteral("no Applied or LastGood claim")));
    QVERIFY(reset.contains(QStringLiteral("repair-result ID and digest")));
    QVERIFY(reset.contains(QStringLiteral("never starts Hyprland")));

    const auto lookupRepair = methodDocumentation(
        compositor2Path, QStringLiteral("LookupRepairRequest"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(lookupRepair.contains(
        QStringLiteral("active, unread-result, latest-acknowledged")));
    QVERIFY(lookupRepair.contains(QStringLiteral("tombstone-only")));
    QVERIFY(lookupRepair.contains(
        QStringLiteral("repairResultId is already reserved")));
    QVERIFY(lookupRepair.contains(QStringLiteral(
        "never occupies an immutable result body or unread slot")));
    QVERIFY(lookupRepair.contains(QStringLiteral("found is false")));

    const auto repairResults = methodDocumentation(
        compositor2Path, QStringLiteral("GetRepairResults"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(repairResults.contains(QStringLiteral("limit is 1 through 64")));
    QVERIFY(repairResults.contains(QStringLiteral("at most 4 MiB")));
    QVERIFY(repairResults.contains(
        QStringLiteral("latest acknowledged result is returned explicitly")));

    const auto acknowledgeRepair = methodDocumentation(
        compositor2Path, QStringLiteral("AcknowledgeRepairResult"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(acknowledgeRepair.contains(QStringLiteral("idempotent")));
    QVERIFY(acknowledgeRepair.contains(
        QStringLiteral("retains that result as the explicitly queryable latest "
                       "acknowledged")));

    const auto contract = describeContract(compositor2Path, error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(contract.count(QStringLiteral(
                 "arg=method:ResetAuthorityToDefaults:requestId:s:in")),
             1);
    QVERIFY(contract.contains(QStringLiteral("method=GetRestartPlan")));
    QVERIFY(contract.contains(QStringLiteral("method=AuthorizeRestart")));
    QVERIFY(contract.contains(QStringLiteral("method=GetRestartResults")));
    QVERIFY(contract.contains(QStringLiteral("method=GetRepairResults")));
    for (const auto &forbidden : {QStringLiteral("method=AdvanceRestartPhase"),
                                  QStringLiteral("method=CancelRestart"),
                                  QStringLiteral("method=RestartUnit")}) {
      QVERIFY2(!contract.contains(forbidden), qPrintable(forbidden));
    }

    const auto readmePath =
        QFileInfo(compositor2Path).dir().filePath(QStringLiteral("README.md"));
    const auto readme = readTextFile(readmePath, error).simplified();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(readme.contains(
        QStringLiteral("`org.hyprshelld.Compositor1` destination at "
                       "`/org/hyprshelld/Compositor2` with interface "
                       "`org.hyprshelld.Compositor2`")));
    QVERIFY(readme.contains(
        QStringLiteral("one activation name, one compositord process, one "
                       "store lease, and one writer")));
    QVERIFY(readme.contains(QStringLiteral(
        "must not fall back to Compositor1 after `UpgradeRequired`")));
    QVERIFY(readme.contains(QStringLiteral(
        "`Available` and `Writable` properties remain permanently false")));
    QVERIFY(readme.contains(QStringLiteral(
        "no legacy desired-state property tuple is authoritative")));
    QVERIFY(readme.contains(QStringLiteral(
        "exact readable-method allowlist is `GetConnectedDisplays` and "
        "`GetConnectedInputDevices`")));
    QVERIFY(readme.contains(QStringLiteral(
        "Every other method, including all desired-state reads, catalog reads, "
        "confirmation-capability reads, and every mutation, permanently "
        "returns `org.hyprshelld.Compositor1.Error.UpgradeRequired`")));
    QVERIFY(!readme.contains(
        QStringLiteral("runtime observations may remain readable")));
    QVERIFY(readme.contains(QStringLiteral(
        "reviewed Restart methods are part of that dormant ABI")));
    QVERIFY(readme.contains(QStringLiteral(
        "no public phase-advance, Cancel, or RestartUnit method exists")));
    QVERIFY(!readme.contains(
        QStringLiteral("Restart authorization methods remain absent")));
    QVERIFY(readme.contains(QStringLiteral(
        "`GetOptionCatalog` returns five values in this exact order")));
    QVERIFY(readme.contains(QStringLiteral(
        "`GetActionCatalog` returns seven values in this exact order")));
    QVERIFY(
        readme.contains(QStringLiteral("Each getter returns one coherent "
                                       "retained in-memory authority tuple")));
    QVERIFY(readme.contains(
        QStringLiteral("`availability` is exactly `active`, `unread-result`, "
                       "`latest-acknowledged`, or `tombstone-only`")));
    QVERIFY(readme.contains(QStringLiteral(
        "`limit` is 1 through 64 and the complete reply is at most 4 MiB")));
    QVERIFY(readme.contains(
        QStringLiteral("latest acknowledged result is returned explicitly even "
                       "when no unread result remains")));
    QVERIFY(readme.contains(
        QStringLiteral("`AcknowledgeRepairResult` binds the exact "
                       "repair/repair-result/authority-kind")));
    QVERIFY(readme.contains(
        QStringLiteral("`observedAuthorityKind`, `observedAuthorityId`, "
                       "`observedRevision`, and `statusDigest")));
    QVERIFY(readme.contains(QStringLiteral(
        "kind is exactly `v1`, `v2`, `absent`, or `unreadable`")));
    QVERIFY(readme.contains(
        QStringLiteral("`GetExactPriorRestorePlan` has priority")));
    QVERIFY(readme.contains(QStringLiteral(
        "request ID appears exactly once and precedes the plan fields")));
    QVERIFY(readme.contains(
        QStringLiteral("complete descriptor-relative, fsynced archive")));
    QVERIFY(readme.contains(
        QStringLiteral("No second repair daemon or writer exists")));
  }

  void compositorSharedVisualDocumentationContract() {
    const auto path = QStringLiteral(HYPRSHELLD_COMPOSITOR_XML);
    QString error;

    const auto xml = readTextFile(path, error).simplified();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(xml.contains(
        QStringLiteral("zero while the Config1 source is unavailable")));

    const auto replace =
        methodDocumentation(path, QStringLiteral("ReplaceSnapshot"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(replace.contains(QStringLiteral("ControlledByHyprShelld")));
    QVERIFY(replace.contains(
        QStringLiteral("current verified Config1 projection")));
    QVERIFY(
        replace.contains(QStringLiteral("retained last verified projection")));
    QVERIFY(
        replace.contains(QStringLiteral("current desired resolved values")));
    QVERIFY(replace.contains(
        QStringLiteral("exact unique final protected maximized-window rule")));

    const auto apply =
        methodDocumentation(path, QStringLiteral("Apply"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(apply.contains(QStringLiteral("ControlledByHyprShelld")));
    QVERIFY(apply.contains(QStringLiteral(
        "currently verified, available Config1 shared-visual authority")));
    QVERIFY(
        apply.contains(QStringLiteral("even when the last verified border or "
                                      "spacing policy was an override")));
    QVERIFY(apply.contains(
        QStringLiteral("exact protected maximized-window rule")));

    const auto adopt = methodDocumentation(
        path, QStringLiteral("AdoptManagedConfiguration"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(adopt.contains(QStringLiteral("ControlledByHyprShelld")));
    QVERIFY(adopt.contains(
        QStringLiteral("currently verified, available Config1 authority")));
    QVERIFY(
        adopt.contains(QStringLiteral("even when the last verified border or "
                                      "spacing policy was an override")));
    QVERIFY(adopt.contains(
        QStringLiteral("exact protected maximized-window rule")));

    const auto recover =
        methodDocumentation(path, QStringLiteral("Recover"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(recover.contains(
        QStringLiteral("exempt from the shared-visual ownership gate")));
    QVERIFY(recover.contains(
        QStringLiteral("shared-border and shared-spacing policies")));
    QVERIFY(recover.contains(
        QStringLiteral("exact protected maximized-window rule")));
    QVERIFY(!recover.contains(QStringLiteral("ControlledByHyprShelld")));

    const auto retry = methodDocumentation(
        path, QStringLiteral("RetrySharedBorderSync"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(retry.contains(QStringLiteral("Explicitly retries")));
    QVERIFY(retry.contains(
        QStringLiteral("effective Config1 shared policy or derived compositor "
                       "border values change")));
    QVERIFY(retry.contains(QStringLiteral("Revision-only change")));
    QVERIFY(retry.contains(QStringLiteral("does not retry")));

    const auto spacingRetry = methodDocumentation(
        path, QStringLiteral("RetrySharedSpacingSync"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(spacingRetry.contains(QStringLiteral("Explicitly retries")));
    QVERIFY(spacingRetry.contains(
        QStringLiteral("protected maximized-window rule")));
    QVERIFY(
        spacingRetry.contains(QStringLiteral("Revision-only source update")));
    QVERIFY(spacingRetry.contains(QStringLiteral("without retrying")));

    const auto readmePath =
        QFileInfo(path).dir().filePath(QStringLiteral("README.md"));
    const auto readme = readTextFile(readmePath, error).simplified();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(readme.contains(
        QStringLiteral("requires a currently verified, available Config1 "
                       "shared-visual authority")));
    QVERIFY(
        readme.contains(QStringLiteral("even when the last verified border or "
                                       "spacing policy was an override")));
    QVERIFY(
        readme.contains(QStringLiteral("Recover is intentionally exempt from "
                                       "the shared-visual ownership gate")));
    QVERIFY(readme.contains(QStringLiteral(
        "current verified Config1 projection, then the retained last verified "
        "projection, then the current desired resolved values")));
    QVERIFY(readme.contains(
        QStringLiteral("exact unique final protected maximized-window rule")));
    QVERIFY(readme.contains(QStringLiteral(
        "SharedSpacingSyncError`, and `RetrySharedSpacingSync`")));
    QVERIFY(readme.contains(
        QStringLiteral("Config1 projection Revision-only change")));
    QVERIFY(readme.contains(QStringLiteral("does not retry")));
  }

  void compositorInputDeviceDiscoveryContract() {
    const auto path = QStringLiteral(HYPRSHELLD_COMPOSITOR_XML);
    QString error;
    const auto method = methodDocumentation(
        path, QStringLiteral("GetConnectedInputDevices"), error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(method.contains(
        QStringLiteral("fresh authenticated `j/devices` query")));
    QVERIFY(method.contains(
        QStringLiteral("Raw runtime addresses are retained only in the private "
                       "opaque inventory fingerprint and never cross D-Bus")));
    QVERIFY(method.contains(QStringLiteral(
        "independent of desired-state and managed-filesystem authority")));
    QVERIFY(method.contains(
        QStringLiteral("unavailable while a display confirmation capability "
                       "still exists or its durable commit is active")));
    QVERIFY(method.contains(
        QStringLiteral("old observations are not cached as current")));
    for (const auto &name :
         {QStringLiteral("Unavailable"), QStringLiteral("RuntimeUnavailable"),
          QStringLiteral("UnsupportedVersion"),
          QStringLiteral("VerificationFailed")}) {
      QVERIFY2(method.contains(
                   QStringLiteral("org.hyprshelld.Compositor1.Error.") + name),
               qPrintable(name));
    }

    const auto readmePath =
        QFileInfo(path).dir().filePath(QStringLiteral("README.md"));
    const auto readme = readTextFile(readmePath, error).simplified();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(readme.contains(
        QStringLiteral("separate authenticated read-only authority")));
    QVERIFY(readme.contains(
        QStringLiteral("configured reviewed Hyprland 0.56.x policy")));
    QVERIFY(readme.contains(
        QStringLiteral("canonical v1 inventory plus its observation time")));
    QVERIFY(
        readme.contains(QStringLiteral("random compositord-process epoch")));
    QVERIFY(readme.contains(
        QStringLiteral("does not require an available desired snapshot, "
                       "managed entrypoint ownership, activation filesystem "
                       "binding, or successful activation finalization")));
    QVERIFY(readme.contains(
        QStringLiteral("display confirmation capability still exists or its "
                       "durable commit is active")));
    QVERIFY(readme.contains(
        QStringLiteral("terminal failed state without a retained capability "
                       "does not permanently block later discovery")));
    QVERIFY(readme.contains(QStringLiteral(
        "No old device inventory is cached or returned as current")));
  }
};

QTEST_APPLESS_MAIN(DbusContractTest)

#include "dbus_contract_test.moc"
