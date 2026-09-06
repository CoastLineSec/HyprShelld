#include "searchd/filesystem_name_index.h"
#include "searchd/web_search_provider.h"

#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QTemporaryDir>
#include <QtTest>

#include <filesystem>

using namespace HyprShelld::Searchd;

namespace {

QMutex capturedMessageMutex;
QStringList capturedMessages;

void captureMessage(QtMsgType, const QMessageLogContext &,
                    const QString &message) {
  const QMutexLocker lock(&capturedMessageMutex);
  capturedMessages.append(message);
}

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto bytes = QFile::encodeName(path);
  return std::filesystem::path(bytes.constData());
}

} // namespace

class SearchdPrivacyLoggingTest final : public QObject {
  Q_OBJECT

private slots:
  void privateFilesystemAndWebValuesNeverReachQtLogging() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    QDir outer(temporary.path());
    const QString privateRootName =
        QStringLiteral("PRIVATE-ROOT-VALUE-DO-NOT-LOG");
    const QString privateFilename =
        QStringLiteral("PRIVATE-FILENAME-VALUE-DO-NOT-LOG.txt");
    const QString privateQuery =
        QStringLiteral("PRIVATE-QUERY-VALUE-DO-NOT-LOG");
    QVERIFY(outer.mkdir(privateRootName));
    QDir root(outer.filePath(privateRootName));
    QFile file(root.filePath(privateFilename));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    QCOMPARE(file.write(privateQuery.toUtf8()), privateQuery.toUtf8().size());
    file.close();

    const FilesystemIndexPolicy policy{
        .enabled = true,
        .roots = {{.path = nativePath(root.path())}},
        .extraction =
            {
                .includeTextAndMarkupContents = true,
            },
        .showMatchedExcerpts = true,
    };
    const auto database =
        nativePath(outer.filePath(QStringLiteral("private-index.sqlite3")));

    {
      const QMutexLocker lock(&capturedMessageMutex);
      capturedMessages.clear();
    }
    const auto previousHandler = qInstallMessageHandler(&captureMessage);
    const auto build = FilesystemNameIndex::rebuild(database, policy);
    const auto byName = FilesystemNameIndex::query(
        database, policy, FilesystemEntryKind::File, privateFilename, 8);
    const auto byContent = FilesystemNameIndex::query(
        database, policy, FilesystemEntryKind::File, privateQuery, 8);
    const auto web = buildWebSearchUrl(u"duckduckgo", privateQuery);
    qInstallMessageHandler(previousHandler);

    QVERIFY(build.status == FilesystemIndexBuildStatus::Complete ||
            build.status == FilesystemIndexBuildStatus::CompleteWithSkips);
    QCOMPARE(byName.status, FilesystemIndexQueryStatus::Ready);
    QCOMPARE(byContent.status, FilesystemIndexQueryStatus::Ready);
    QCOMPARE(byName.entries.size(), 1);
    QCOMPARE(byContent.entries.size(), 1);
    QVERIFY(web.accepted());

    const QMutexLocker lock(&capturedMessageMutex);
    for (const auto &message : capturedMessages) {
      QVERIFY2(!message.contains(privateRootName), qPrintable(message));
      QVERIFY2(!message.contains(privateFilename), qPrintable(message));
      QVERIFY2(!message.contains(privateQuery), qPrintable(message));
      QVERIFY2(!message.contains(root.path()), qPrintable(message));
    }
  }
};

QTEST_GUILESS_MAIN(SearchdPrivacyLoggingTest)

#include "searchd_privacy_logging_test.moc"
