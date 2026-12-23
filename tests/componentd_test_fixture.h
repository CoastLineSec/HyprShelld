#pragma once

#include "component/component_contract.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

namespace HyprShelld::Tests {

inline QString componentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::workspaceSwitcherId);
}

inline QString launcherComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::launcherComponentId);
}

inline QString timeComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::timeComponentId);
}

inline QString calendardComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::calendardComponentId);
}

inline QString emaildComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::emaildComponentId);
}

inline QString contactsdComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::contactsdComponentId);
}

inline QString filesComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::filesComponentId);
}

inline QString notepaddComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::notepaddComponentId);
}

inline QString weatherdComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::weatherdComponentId);
}

inline QString clockdComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::clockdComponentId);
}

inline QString calculatordComponentDirectory(const QString &catalogRoot)
{
    return catalogRoot + QLatin1Char('/')
        + QString::fromLatin1(Components::calculatordComponentId);
}

inline bool copyFile(
    const QString &source,
    const QString &destination,
    QString &error
)
{
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot read %1: %2")
                    .arg(source, input.errorString());
        return false;
    }

    QFile output(destination);
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        error = QStringLiteral("Cannot create %1: %2")
                    .arg(destination, output.errorString());
        return false;
    }
    if (output.write(input.readAll()) < 0 || !output.flush()) {
        error = QStringLiteral("Cannot write %1: %2")
                    .arg(destination, output.errorString());
        return false;
    }
    return true;
}

inline bool createValidCatalog(
    const QString &catalogRoot,
    const QString &sourceComponentDirectory,
    QString &error
)
{
    const auto workspaceDestination = componentDirectory(catalogRoot);
    const auto launcherDestination = launcherComponentDirectory(catalogRoot);
    const auto notificationsDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::notificationsComponentId));
    const auto trayDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::systemTrayComponentId));
    const auto networkDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::networkComponentId));
    const auto bluetoothDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::bluetoothComponentId));
    const auto activeWindowDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::activeWindowComponentId));
    const auto privacyIndicatorDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::privacyIndicatorComponentId));
    const auto keyboardLayoutDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::keyboardLayoutComponentId));
    const auto keepAwakeDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::keepAwakeComponentId));
    const auto nightLightDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::nightLightComponentId));
    const auto scratchPadDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::scratchPadComponentId));
    const auto weatherDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::weatherComponentId));
    const auto systemMonitorDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::systemMonitorComponentId));
    const auto mediaDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::mediaComponentId));
    const auto powerDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::powerComponentId));
    const auto audioDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::audioComponentId));
    const auto microphoneDestination = QDir(catalogRoot).filePath(
        QString::fromLatin1(Components::microphoneComponentId));
    const auto timeDestination = timeComponentDirectory(catalogRoot);
    const auto calendardDestination = calendardComponentDirectory(catalogRoot);
    const auto emaildDestination = emaildComponentDirectory(catalogRoot);
    const auto contactsdDestination = contactsdComponentDirectory(catalogRoot);
    const auto filesDestination = filesComponentDirectory(catalogRoot);
    const auto notepaddDestination = notepaddComponentDirectory(catalogRoot);
    const auto weatherdDestination = weatherdComponentDirectory(catalogRoot);
    const auto clockdDestination = clockdComponentDirectory(catalogRoot);
    const auto calculatordDestination = calculatordComponentDirectory(catalogRoot);
    if (!QDir().mkpath(workspaceDestination)
        || !QDir().mkpath(launcherDestination)
        || !QDir().mkpath(notificationsDestination)
        || !QDir().mkpath(trayDestination)
        || !QDir().mkpath(bluetoothDestination)
        || !QDir().mkpath(activeWindowDestination)
        || !QDir().mkpath(privacyIndicatorDestination)
        || !QDir().mkpath(keyboardLayoutDestination)
        || !QDir().mkpath(keepAwakeDestination)
        || !QDir().mkpath(nightLightDestination)
        || !QDir().mkpath(scratchPadDestination)
        || !QDir().mkpath(weatherDestination)
        || !QDir().mkpath(systemMonitorDestination)
        || !QDir().mkpath(mediaDestination)
        || !QDir().mkpath(powerDestination)
        || !QDir().mkpath(networkDestination)
        || !QDir().mkpath(audioDestination)
        || !QDir().mkpath(microphoneDestination)
        || !QDir().mkpath(timeDestination)
        || !QDir().mkpath(calendardDestination)
        || !QDir().mkpath(emaildDestination)
        || !QDir().mkpath(contactsdDestination)
        || !QDir().mkpath(filesDestination)
        || !QDir().mkpath(weatherdDestination)
        || !QDir().mkpath(clockdDestination)
        || !QDir().mkpath(calculatordDestination)
        || !QDir().mkpath(notepaddDestination)) {
        error = QStringLiteral("Cannot create fixture directory: %1")
                    .arg(catalogRoot);
        return false;
    }

    const auto sourceCatalogDirectory = QFileInfo(
        sourceComponentDirectory
    ).absolutePath();
    const auto sourceLauncherDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(
            Components::launcherComponentId
        );
    const auto sourceTimeDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::timeComponentId);
    const auto sourceCalendardDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::calendardComponentId);
    const auto sourceContactsdDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::contactsdComponentId);
    const auto sourceFilesDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::filesComponentId);
    const auto sourceNotepaddDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::notepaddComponentId);
    const auto sourceWeatherDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::weatherdComponentId);
    const auto sourceClockDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::clockdComponentId);
    const auto sourceCalculatorDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::calculatordComponentId);
    const auto sourceEmaildDirectory = sourceCatalogDirectory
        + QLatin1Char('/') + QString::fromLatin1(Components::emaildComponentId);

    return copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::notificationsComponentId)
                   + QStringLiteral("/manifest.json")),
               notificationsDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::networkComponentId)
                   + QStringLiteral("/manifest.json")),
               networkDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::networkComponentId)
                   + QStringLiteral("/settings.schema.json")),
               networkDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::bluetoothComponentId)
                   + QStringLiteral("/manifest.json")),
               bluetoothDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::bluetoothComponentId)
                   + QStringLiteral("/settings.schema.json")),
               bluetoothDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::activeWindowComponentId)
                   + QStringLiteral("/manifest.json")),
               activeWindowDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::activeWindowComponentId)
                   + QStringLiteral("/settings.schema.json")),
               activeWindowDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::keyboardLayoutComponentId)
                   + QStringLiteral("/manifest.json")),
               keyboardLayoutDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::keyboardLayoutComponentId)
                   + QStringLiteral("/settings.schema.json")),
               keyboardLayoutDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::keepAwakeComponentId)
                   + QStringLiteral("/manifest.json")),
               keepAwakeDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::keepAwakeComponentId)
                   + QStringLiteral("/settings.schema.json")),
               keepAwakeDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::nightLightComponentId)
                   + QStringLiteral("/manifest.json")),
               nightLightDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::nightLightComponentId)
                   + QStringLiteral("/settings.schema.json")),
               nightLightDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::scratchPadComponentId)
                   + QStringLiteral("/manifest.json")),
               scratchPadDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::scratchPadComponentId)
                   + QStringLiteral("/settings.schema.json")),
               scratchPadDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::privacyIndicatorComponentId)
                   + QStringLiteral("/manifest.json")),
               privacyIndicatorDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::privacyIndicatorComponentId)
                   + QStringLiteral("/settings.schema.json")),
               privacyIndicatorDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::weatherComponentId)
                   + QStringLiteral("/manifest.json")),
               weatherDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::weatherComponentId)
                   + QStringLiteral("/settings.schema.json")),
               weatherDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::systemMonitorComponentId)
                   + QStringLiteral("/manifest.json")),
               systemMonitorDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::systemMonitorComponentId)
                   + QStringLiteral("/settings.schema.json")),
               systemMonitorDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::mediaComponentId)
                   + QStringLiteral("/manifest.json")),
               mediaDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::mediaComponentId)
                   + QStringLiteral("/settings.schema.json")),
               mediaDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::powerComponentId)
                   + QStringLiteral("/manifest.json")),
               powerDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::powerComponentId)
                   + QStringLiteral("/settings.schema.json")),
               powerDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::systemTrayComponentId)
                   + QStringLiteral("/manifest.json")),
               trayDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::audioComponentId)
                   + QStringLiteral("/manifest.json")),
               audioDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::audioComponentId)
                   + QStringLiteral("/settings.schema.json")),
               audioDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::microphoneComponentId)
                   + QStringLiteral("/manifest.json")),
               microphoneDestination + QStringLiteral("/manifest.json"), error)
        && copyFile(
               QDir(sourceCatalogDirectory).filePath(QString::fromLatin1(Components::microphoneComponentId)
                   + QStringLiteral("/settings.schema.json")),
               microphoneDestination + QStringLiteral("/settings.schema.json"), error)
        && copyFile(
               sourceComponentDirectory + QStringLiteral("/manifest.json"),
               workspaceDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceComponentDirectory
                   + QStringLiteral("/settings.schema.json"),
               workspaceDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceLauncherDirectory + QStringLiteral("/manifest.json"),
               launcherDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceTimeDirectory + QStringLiteral("/manifest.json"),
               timeDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceTimeDirectory + QStringLiteral("/settings.schema.json"),
               timeDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceCalendardDirectory + QStringLiteral("/manifest.json"),
               calendardDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceCalendardDirectory + QStringLiteral("/settings.schema.json"),
               calendardDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceEmaildDirectory + QStringLiteral("/manifest.json"),
               emaildDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceEmaildDirectory + QStringLiteral("/settings.schema.json"),
               emaildDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceContactsdDirectory + QStringLiteral("/manifest.json"),
               contactsdDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceContactsdDirectory + QStringLiteral("/settings.schema.json"),
               contactsdDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceFilesDirectory + QStringLiteral("/manifest.json"),
               filesDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceFilesDirectory + QStringLiteral("/settings.schema.json"),
               filesDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceNotepaddDirectory + QStringLiteral("/manifest.json"),
               notepaddDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceNotepaddDirectory + QStringLiteral("/settings.schema.json"),
               notepaddDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceWeatherDirectory + QStringLiteral("/manifest.json"),
               weatherdDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceWeatherDirectory + QStringLiteral("/settings.schema.json"),
               weatherdDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceClockDirectory + QStringLiteral("/manifest.json"),
               clockdDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceClockDirectory + QStringLiteral("/settings.schema.json"),
               clockdDestination + QStringLiteral("/settings.schema.json"),
               error
           )
        && copyFile(
               sourceCalculatorDirectory + QStringLiteral("/manifest.json"),
               calculatordDestination + QStringLiteral("/manifest.json"),
               error
           )
        && copyFile(
               sourceCalculatorDirectory + QStringLiteral("/settings.schema.json"),
               calculatordDestination + QStringLiteral("/settings.schema.json"),
               error
           );
}

inline bool replaceFile(
    const QString &path,
    const QByteArray &contents,
    QString &error
)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = QStringLiteral("Cannot replace %1: %2")
                    .arg(path, file.errorString());
        return false;
    }
    if (file.write(contents) != contents.size() || !file.flush()) {
        error = QStringLiteral("Cannot write %1: %2")
                    .arg(path, file.errorString());
        return false;
    }
    return true;
}

inline QByteArray readFile(const QString &path, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot read %1: %2")
                    .arg(path, file.errorString());
        return {};
    }
    return file.readAll();
}

} // namespace HyprShelld::Tests
