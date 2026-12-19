#include "searchd/filesystem_name_index.h"
#include <QCoreApplication>

#include <QByteArray>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <sqlite3.h>

#include <fcntl.h>
#include <linux/stat.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace HyprShelld::Searchd;

namespace {

#define REQUIRE(condition)                                                     \
  do {                                                                         \
    if (!(condition))                                                          \
      throw std::runtime_error(#condition);                                    \
  } while (false)

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  return std::filesystem::path(QFile::encodeName(path).toStdString());
}

void createDirectory(const QString &path) { REQUIRE(QDir().mkpath(path)); }

void writeFile(const QString &path, const QByteArray &contents = "data") {
  QFile file(path);
  REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  REQUIRE(file.write(contents) == contents.size());
  file.close();
}

[[nodiscard]] QByteArray makePdf() {
  const QByteArray pageText =
      "BT /F1 12 Tf 72 720 Td (PDF searchable body) Tj ET";
  const QVector<QByteArray> objects = {
      "<< /Type /Catalog /Pages 2 0 R >>",
      "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
      "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>",
      "<< /Length " + QByteArray::number(pageText.size()) + " >>\nstream\n" +
          pageText + "\nendstream",
      "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
      "<< /Title (PDF title) /Author (PDF author) /Subject (PDF subject) "
      "/Keywords (one; two) >>",
  };

  QByteArray pdf("%PDF-1.4\n");
  QVector<qsizetype> offsets;
  for (qsizetype index = 0; index < objects.size(); ++index) {
    offsets.append(pdf.size());
    pdf += QByteArray::number(index + 1) + " 0 obj\n" + objects.at(index) +
           "\nendobj\n";
  }
  const auto xrefOffset = pdf.size();
  pdf += "xref\n0 " + QByteArray::number(objects.size() + 1) +
         "\n0000000000 65535 f \n";
  for (const auto offset : offsets)
    pdf += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
  pdf += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) +
         " /Root 1 0 R /Info 6 0 R >>\nstartxref\n" +
         QByteArray::number(xrefOffset) + "\n%%EOF\n";
  return pdf;
}

void appendBigEndian32(QByteArray &bytes, const quint32 value) {
  bytes.append(static_cast<char>((value >> 24) & 0xff));
  bytes.append(static_cast<char>((value >> 16) & 0xff));
  bytes.append(static_cast<char>((value >> 8) & 0xff));
  bytes.append(static_cast<char>(value & 0xff));
}

[[nodiscard]] QByteArray makeTaggedMp3(const QByteArray &title) {
  QByteArray frame("TIT2", 4);
  appendBigEndian32(frame, static_cast<quint32>(title.size() + 1));
  frame.append("\0\0", 2);
  frame.append(char{3});
  frame.append(title);
  const auto tagSize = frame.size();
  QByteArray result("ID3\x03\0\0", 6);
  result.append(static_cast<char>((tagSize >> 21) & 0x7f));
  result.append(static_cast<char>((tagSize >> 14) & 0x7f));
  result.append(static_cast<char>((tagSize >> 7) & 0x7f));
  result.append(static_cast<char>(tagSize & 0x7f));
  result.append(frame);
  QByteArray mpegFrame(417, '\0');
  mpegFrame[0] = static_cast<char>(0xff);
  mpegFrame[1] = static_cast<char>(0xfb);
  mpegFrame[2] = static_cast<char>(0x90);
  mpegFrame[3] = static_cast<char>(0x64);
  result.append(mpegFrame);
  return result;
}

void setUserExtendedAttribute(const QString &path, const QByteArray &name,
                              const QByteArray &value) {
  const auto encodedPath = QFile::encodeName(path);
  REQUIRE(::setxattr(encodedPath.constData(), name.constData(),
                     value.constData(), static_cast<std::size_t>(value.size()),
                     0) == 0);
}

[[nodiscard]] FilesystemIndexPolicy
policyFor(const QString &root, const bool includeHidden = false) {
  return FilesystemIndexPolicy{
      .enabled = true,
      .roots = {FilesystemIndexRoot{
          .path = nativePath(root),
          .excludedRelativePathPrefixes = {},
      }},
      .includeHidden = includeHidden,
      .followSymlinks = false,
      .includeNestedMounts = false,
      .allowRemoteFilesystems = false,
  };
}

[[nodiscard]] std::filesystem::path
databasePath(const QTemporaryDir &temporary) {
  const auto directory = temporary.filePath(QStringLiteral("index"));
  createDirectory(directory);
  return nativePath(directory + QStringLiteral("/names.sqlite"));
}

[[nodiscard]] FilesystemIndexQueryReport
query(const std::filesystem::path &database,
      const FilesystemIndexPolicy &policy, const FilesystemEntryKind kind,
      const QString &text, const qsizetype limit = 32) {
  return FilesystemNameIndex::query(database, policy, kind, text, limit);
}

void disabledAndNoAcceptedRootCreateNoDatabase() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  writeFile(root + QStringLiteral("/untouched.txt"));

  const auto unopenedDatabase =
      nativePath(temporary.filePath(QStringLiteral("absent/index.sqlite")));
  auto policy = policyFor(root);
  policy.enabled = false;
  auto report = FilesystemNameIndex::rebuild(unopenedDatabase, policy);
  REQUIRE(report.status == FilesystemIndexBuildStatus::Disabled);
  REQUIRE(query(unopenedDatabase, policy, FilesystemEntryKind::File,
                QStringLiteral("untouched"))
              .status == FilesystemIndexQueryStatus::Disabled);
  REQUIRE(!QFile::exists(QString::fromStdString(unopenedDatabase.string())));
  REQUIRE(!QDir(temporary.filePath(QStringLiteral("absent"))).exists());

  policy.enabled = true;
  policy.roots.clear();
  report = FilesystemNameIndex::rebuild(unopenedDatabase, policy);
  REQUIRE(report.status == FilesystemIndexBuildStatus::NoAcceptedRoots);
  REQUIRE(query(unopenedDatabase, policy, FilesystemEntryKind::File,
                QStringLiteral("untouched"))
              .status == FilesystemIndexQueryStatus::NoAcceptedRoots);
  REQUIRE(!QDir(temporary.filePath(QStringLiteral("absent"))).exists());

  policy.roots = {FilesystemIndexRoot{
      .path = nativePath(temporary.filePath(QStringLiteral("missing-root"))),
      .excludedRelativePathPrefixes = {},
  }};
  report = FilesystemNameIndex::rebuild(unopenedDatabase, policy);
  REQUIRE(report.status == FilesystemIndexBuildStatus::NoAcceptedRoots);
  REQUIRE(report.skipped.invalidRoots == 1);
  REQUIRE(!QDir(temporary.filePath(QStringLiteral("absent"))).exists());
}

void excludesPrivateMountsAndAliases() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto runtime = qgetenv("XDG_RUNTIME_DIR");
  const auto reset = qScopeGuard([&] {
    if (runtime.isNull())
      qunsetenv("XDG_RUNTIME_DIR");
    else
      qputenv("XDG_RUNTIME_DIR", runtime);
  });
  qputenv("XDG_RUNTIME_DIR", QFile::encodeName(temporary.path()));
  const auto root = temporary.filePath(QStringLiteral("root"));
  const auto mount = root + QStringLiteral("/personal");
  const auto item = mount + QStringLiteral("/private-receipt.txt");
  createDirectory(mount);
  writeFile(item);
  writeFile(root + QStringLiteral("/normal.txt"));
  writeFile(temporary.filePath(QStringLiteral("hyprshelld-secret-mount")),
            mount.toUtf8());
  REQUIRE(::symlink("personal/private-receipt.txt",
                    QFile::encodeName(root + QStringLiteral("/document-alias")).constData()) == 0);
  REQUIRE(::symlink("personal",
                    QFile::encodeName(root + QStringLiteral("/folder-alias")).constData()) == 0);
  const auto database = databasePath(temporary);
  auto policy = policyFor(root);
  policy.includeHidden = true;
  policy.includeNestedMounts = true;
  for (const auto follow : {false, true}) {
    policy.followSymlinks = follow;
    const auto report = FilesystemNameIndex::rebuild(database, policy);
    REQUIRE(report.status == FilesystemIndexBuildStatus::CompleteWithSkips);
    REQUIRE(report.indexedFiles == 1);
    REQUIRE(report.indexedFolders == 0);
    const auto files = query(database, policy, FilesystemEntryKind::File, QString{});
    REQUIRE(files.entries.size() == 1);
    REQUIRE(files.entries.first().basename == QStringLiteral("normal.txt"));
  }
  REQUIRE(FilesystemNameIndex::rebuild(database, policyFor(mount)).status ==
          FilesystemIndexBuildStatus::NoAcceptedRoots);
}

void indexesAndQueriesKindsDeterministically() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root + QStringLiteral("/docs"));
  createDirectory(root + QStringLiteral("/Images"));
  writeFile(root + QStringLiteral("/Alpha.txt"), "alpha");
  writeFile(root + QStringLiteral("/alphabet.md"), "alphabet");
  writeFile(root + QStringLiteral("/docs/Alpha Notes.txt"), "notes");

  const auto database = databasePath(temporary);
  const auto policy = policyFor(root);
  const auto build = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(build.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(build.generation == 1);
  REQUIRE(build.policyDigest.size() == 64);
  REQUIRE(build.indexedFiles == 3);
  REQUIRE(build.indexedFolders == 2);

  const auto files = query(database, policy, FilesystemEntryKind::File,
                           QStringLiteral("alpha"));
  REQUIRE(files.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(files.generation == 1);
  REQUIRE(files.policyDigest == build.policyDigest);
  REQUIRE(files.entries.size() == 3);
  REQUIRE(files.entries.at(0).basename == QStringLiteral("Alpha Notes.txt"));
  REQUIRE(files.entries.at(1).basename == QStringLiteral("Alpha.txt"));
  REQUIRE(files.entries.at(2).basename == QStringLiteral("alphabet.md"));
  REQUIRE(files.entries.at(0).relativeParent == QStringLiteral("docs"));
  REQUIRE(files.entries.at(1).sizeBytes == 5);
  REQUIRE(files.entries.at(1).rootIdentity.startsWith(QStringLiteral("r1-")));
  REQUIRE(!files.entries.at(1).rootIdentity.contains(temporary.path()));

  const auto folders = query(database, policy, FilesystemEntryKind::Folder,
                             QStringLiteral("doc"));
  REQUIRE(folders.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(folders.entries.size() == 1);
  REQUIRE(folders.entries.first().basename == QStringLiteral("docs"));
  REQUIRE(folders.entries.first().kind == FilesystemEntryKind::Folder);

  const auto wrongKind = query(database, policy, FilesystemEntryKind::Folder,
                               QStringLiteral("alpha"));
  REQUIRE(wrongKind.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(wrongKind.entries.isEmpty());

  const auto fileBrowse =
      query(database, policy, FilesystemEntryKind::File, QString{}, 2);
  REQUIRE(fileBrowse.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(fileBrowse.entries.size() == 2);
  REQUIRE(fileBrowse.entries.at(0).basename ==
          QStringLiteral("Alpha Notes.txt"));
  REQUIRE(fileBrowse.entries.at(1).basename == QStringLiteral("Alpha.txt"));
  REQUIRE(fileBrowse.browseResultsTruncated);
  REQUIRE(fileBrowse.examinedSubstringCandidates == 0);
  REQUIRE(fileBrowse.examinedSubsequenceEntries == 0);
  REQUIRE(fileBrowse.examinedExtractedCandidates == 0);
  for (const auto &entry : fileBrowse.entries)
    REQUIRE(entry.matchField == FilesystemMatchField::Basename);

  const auto folderBrowse =
      query(database, policy, FilesystemEntryKind::Folder, QString{}, 1);
  REQUIRE(folderBrowse.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(folderBrowse.entries.size() == 1);
  REQUIRE(folderBrowse.entries.first().basename == QStringLiteral("docs"));
  REQUIRE(folderBrowse.browseResultsTruncated);

  const auto completeBrowse =
      query(database, policy, FilesystemEntryKind::Folder, QString{}, 2);
  REQUIRE(completeBrowse.entries.size() == 2);
  REQUIRE(!completeBrowse.browseResultsTruncated);

  const auto whitespaceBrowse = query(
      database, policy, FilesystemEntryKind::File, QStringLiteral("   "), 2);
  REQUIRE(whitespaceBrowse.status == FilesystemIndexQueryStatus::InvalidQuery);
}

void normalizesAndSafelyEscapesIndexedQueries() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root + QStringLiteral("/R\u00e9sum\u00e9"));
  writeFile(root + QStringLiteral("/CAF\u00c9.txt"));
  writeFile(root + QStringLiteral("/\u00c5"));
  writeFile(root + QStringLiteral("/a\"b-notes.txt"));
  writeFile(root + QStringLiteral("/R\u00e9sum\u00e9/profile.txt"));

  const auto database = databasePath(temporary);
  const auto policy = policyFor(root);
  REQUIRE(FilesystemNameIndex::rebuild(database, policy).status ==
          FilesystemIndexBuildStatus::Complete);

  const auto decomposedCafe = QStringLiteral("cafe\u0301");
  const auto cafe =
      query(database, policy, FilesystemEntryKind::File, decomposedCafe);
  REQUIRE(cafe.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(cafe.entries.size() == 1);
  REQUIRE(cafe.entries.first().basename == QStringLiteral("CAF\u00c9.txt"));

  const auto shortUnicode = query(database, policy, FilesystemEntryKind::File,
                                  QStringLiteral("\u00e5"));
  REQUIRE(shortUnicode.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(shortUnicode.entries.size() == 1);
  REQUIRE(shortUnicode.entries.first().basename == QStringLiteral("\u00c5"));

  const auto quoted = query(database, policy, FilesystemEntryKind::File,
                            QStringLiteral("a\"b"));
  REQUIRE(quoted.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(quoted.entries.size() == 1);
  REQUIRE(quoted.entries.first().basename == QStringLiteral("a\"b-notes.txt"));

  const auto parent = query(database, policy, FilesystemEntryKind::File,
                            QStringLiteral("r\u00e9sum"));
  REQUIRE(parent.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(parent.entries.size() == 1);
  REQUIRE(parent.entries.first().relativeParent ==
          QStringLiteral("R\u00e9sum\u00e9"));
}

void excludesHiddenEntriesUntilThePolicyOptsIn() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root + QStringLiteral("/.hidden-folder"));
  writeFile(root + QStringLiteral("/.secret.txt"));
  writeFile(root + QStringLiteral("/.hidden-folder/note.txt"));
  writeFile(root + QStringLiteral("/visible.txt"));

  const auto database = databasePath(temporary);
  const auto privatePolicy = policyFor(root);
  const auto first = FilesystemNameIndex::rebuild(database, privatePolicy);
  REQUIRE(first.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(first.skipped.hiddenEntries == 2);
  REQUIRE(query(database, privatePolicy, FilesystemEntryKind::File,
                QStringLiteral("secret"))
              .entries.isEmpty());

  const auto inclusivePolicy = policyFor(root, true);
  const auto second = FilesystemNameIndex::rebuild(database, inclusivePolicy);
  REQUIRE(second.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(second.generation == 2);
  REQUIRE(second.policyDigest != first.policyDigest);
  const auto secret =
      query(database, inclusivePolicy, FilesystemEntryKind::File,
            QStringLiteral("secret"));
  REQUIRE(secret.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(secret.entries.size() == 1);
  const auto nested = query(database, inclusivePolicy,
                            FilesystemEntryKind::File, QStringLiteral("note"));
  REQUIRE(nested.entries.size() == 1);
  REQUIRE(nested.entries.first().relativeParent ==
          QStringLiteral(".hidden-folder"));
}

void rejectsSymlinkEscapesLoopsAndSymlinkRoots() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  const auto outside = temporary.filePath(QStringLiteral("outside"));
  createDirectory(root);
  createDirectory(outside);
  writeFile(root + QStringLiteral("/safe.txt"));
  writeFile(outside + QStringLiteral("/secret.txt"));

  const auto encodedRoot = QFile::encodeName(root);
  const auto encodedOutside = QFile::encodeName(outside);
  REQUIRE(::symlink(encodedOutside.constData(),
                    QFile::encodeName(root + QStringLiteral("/escape"))
                        .constData()) == 0);
  REQUIRE(::symlink(
              encodedRoot.constData(),
              QFile::encodeName(root + QStringLiteral("/loop")).constData()) ==
          0);

  const auto database = databasePath(temporary);
  const auto policy = policyFor(root);
  const auto build = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(build.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(build.skipped.symbolicLinks == 2);
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("secret"))
              .entries.isEmpty());
  REQUIRE(query(database, policy, FilesystemEntryKind::Folder,
                QStringLiteral("escape"))
              .entries.isEmpty());

  const auto linkedRoot = temporary.filePath(QStringLiteral("linked-root"));
  REQUIRE(::symlink(encodedRoot.constData(),
                    QFile::encodeName(linkedRoot).constData()) == 0);
  const auto linkedDatabase = nativePath(
      temporary.filePath(QStringLiteral("index/linked-root.sqlite")));
  const auto linkedBuild =
      FilesystemNameIndex::rebuild(linkedDatabase, policyFor(linkedRoot));
  REQUIRE(linkedBuild.status == FilesystemIndexBuildStatus::NoAcceptedRoots);
  REQUIRE(linkedBuild.skipped.invalidRoots == 1);
  REQUIRE(!QFile::exists(QString::fromStdString(linkedDatabase.string())));
  REQUIRE(FilesystemNameIndex::identifyRoot(nativePath(linkedRoot)).status ==
          FilesystemRootIdentityStatus::InvalidRoot);
}

void followsContainedSymlinksWithoutEscapingOrLooping() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  const auto outside = temporary.filePath(QStringLiteral("outside"));
  createDirectory(root + QStringLiteral("/target-folder"));
  createDirectory(outside);
  writeFile(root + QStringLiteral("/target-file.txt"), "target");
  writeFile(root + QStringLiteral("/target-folder/inside.txt"), "inside");
  writeFile(outside + QStringLiteral("/outside-secret.txt"),
            "outside forbidden-content-marker");

  REQUIRE(::symlink("target-file.txt",
                    QFile::encodeName(root + QStringLiteral("/alias-file.txt"))
                        .constData()) == 0);
  REQUIRE(::symlink("target-folder",
                    QFile::encodeName(root + QStringLiteral("/alias-folder"))
                        .constData()) == 0);
  REQUIRE(::symlink(".", QFile::encodeName(root + QStringLiteral("/loop"))
                             .constData()) == 0);
  REQUIRE(::symlink("../outside",
                    QFile::encodeName(root + QStringLiteral("/escape"))
                        .constData()) == 0);

  auto policy = policyFor(root);
  policy.followSymlinks = true;
  policy.extraction.includeTextAndMarkupContents = true;
  const auto database = databasePath(temporary);
  const auto build = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(build.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(build.skipped.loops >= 1);
  REQUIRE(build.skipped.rejectedSymlinkTargets +
              build.skipped.mountBoundaries >=
          1);

  const auto aliasFile = query(database, policy, FilesystemEntryKind::File,
                               QStringLiteral("alias-file"));
  REQUIRE(aliasFile.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(aliasFile.entries.size() == 1);
  REQUIRE(aliasFile.entries.first().sizeBytes == 6);
  const auto inside = query(database, policy, FilesystemEntryKind::File,
                            QStringLiteral("inside"));
  REQUIRE(inside.entries.size() == 1);
  REQUIRE(inside.entries.first().relativeParent ==
          QStringLiteral("alias-folder"));
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("outside-secret"))
              .entries.isEmpty());
  REQUIRE(query(database, policy, FilesystemEntryKind::Folder,
                QStringLiteral("loop"))
              .entries.isEmpty());
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("forbidden-content-marker"))
              .entries.isEmpty());
}

void symlinksRespectHiddenAndExcludedTargets() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root + QStringLiteral("/.hidden"));
  createDirectory(root + QStringLiteral("/excluded"));
  writeFile(root + QStringLiteral("/.hidden/hidden-note.txt"),
            "hidden_unique_content");
  writeFile(root + QStringLiteral("/excluded/excluded-note.txt"),
            "excluded_unique_content");
  REQUIRE(::symlink(".hidden",
                    QFile::encodeName(root + QStringLiteral("/a-hidden-alias"))
                        .constData()) == 0);
  REQUIRE(::symlink("excluded", QFile::encodeName(
                                    root + QStringLiteral("/b-excluded-alias"))
                                    .constData()) == 0);
  REQUIRE(::symlink(".hidden/hidden-note.txt",
                    QFile::encodeName(root + QStringLiteral("/c-hidden.txt"))
                        .constData()) == 0);
  REQUIRE(::symlink("excluded/excluded-note.txt",
                    QFile::encodeName(root + QStringLiteral("/d-excluded.txt"))
                        .constData()) == 0);
  auto policy = policyFor(root);
  policy.followSymlinks = true;
  policy.extraction.includeTextAndMarkupContents = true;
  policy.roots.front().excludedRelativePathPrefixes = {
      QStringLiteral("excluded")};
  const auto database = databasePath(temporary);
  const auto build = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(build.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(build.indexedFiles == 0);
  REQUIRE(build.indexedFolders == 0);
  REQUIRE(build.skipped.rejectedSymlinkTargets == 4);
  for (const auto &marker : {QStringLiteral("hidden_unique_content"),
                             QStringLiteral("excluded_unique_content")})
    REQUIRE(query(database, policy, FilesystemEntryKind::File, marker)
                .entries.isEmpty());

  policy.includeHidden = true;
  REQUIRE(FilesystemNameIndex::rebuild(database, policy).indexedFiles > 0);
  REQUIRE(!query(database, policy, FilesystemEntryKind::File,
                 QStringLiteral("hidden_unique_content"))
               .entries.isEmpty());
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("excluded_unique_content"))
              .entries.isEmpty());

  createDirectory(root + QStringLiteral("/visible"));
  writeFile(root + QStringLiteral("/visible/private-note-name.txt"));
  writeFile(root + QStringLiteral("/visible/public-note-name.txt"));
  REQUIRE(::symlink("visible",
                    QFile::encodeName(root + QStringLiteral("/a-visible-alias"))
                        .constData()) == 0);
  policy.includeHidden = false;
  policy.extraction.includeTextAndMarkupContents = false;
  policy.roots.front().excludedRelativePathPrefixes.push_back(
      QStringLiteral("visible/private-note-name.txt"));
  REQUIRE(FilesystemNameIndex::rebuild(database, policy).indexedFiles > 0);
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("private-note-name"))
              .entries.isEmpty());
  REQUIRE(!query(database, policy, FilesystemEntryKind::File,
                 QStringLiteral("public-note-name"))
               .entries.isEmpty());
}

void excludesCanonicalRootRelativePrefixes() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root + QStringLiteral("/cache/session/deeper"));
  createDirectory(root + QStringLiteral("/literal*prefix"));
  createDirectory(root + QStringLiteral("/literalXprefix"));
  writeFile(root + QStringLiteral("/cache/session/token.txt"));
  writeFile(root + QStringLiteral("/cache/session/deeper/nested.txt"));
  writeFile(root + QStringLiteral("/cache/keep.txt"));
  writeFile(root + QStringLiteral("/private.txt"));
  writeFile(root + QStringLiteral("/private.txt-visible"));
  writeFile(root + QStringLiteral("/literal*prefix/star-skipped.txt"));
  writeFile(root + QStringLiteral("/literalXprefix/star-visible.txt"));

  auto policy = policyFor(root);
  policy.roots.front().excludedRelativePathPrefixes = {
      QStringLiteral("private.txt"), QStringLiteral("cache/session/deeper"),
      QStringLiteral("cache/session"), QStringLiteral("literal*prefix")};
  const auto database = databasePath(temporary);
  const auto first = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(first.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(first.skipped.excludedEntries == 3);
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("token"))
              .entries.isEmpty());
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("nested"))
              .entries.isEmpty());
  REQUIRE(query(database, policy, FilesystemEntryKind::Folder,
                QStringLiteral("session"))
              .entries.isEmpty());
  REQUIRE(
      query(database, policy, FilesystemEntryKind::File, QStringLiteral("keep"))
          .entries.size() == 1);
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("private.txt-visible"))
              .entries.size() == 1);
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("star-skipped"))
              .entries.isEmpty());
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("star-visible"))
              .entries.size() == 1);

  sqlite3 *handle = nullptr;
  REQUIRE(sqlite3_open_v2(database.c_str(), &handle, SQLITE_OPEN_READONLY,
                          nullptr) == SQLITE_OK);
  sqlite3_stmt *statement = nullptr;
  REQUIRE(
      sqlite3_prepare_v2(handle,
                         "SELECT count(*) FROM entries WHERE basename IN "
                         "('token.txt', 'nested.txt', 'star-skipped.txt') OR "
                         "relative_parent = 'cache/session' OR "
                         "relative_parent = 'literal*prefix'",
                         -1, &statement, nullptr) == SQLITE_OK);
  REQUIRE(sqlite3_step(statement) == SQLITE_ROW);
  REQUIRE(sqlite3_column_int64(statement, 0) == 0);
  sqlite3_finalize(statement);
  sqlite3_close(handle);

  auto reordered = policy;
  reordered.roots.front().excludedRelativePathPrefixes = {
      QStringLiteral("literal*prefix"), QStringLiteral("cache/session"),
      QStringLiteral("private.txt")};
  const auto second = FilesystemNameIndex::rebuild(database, reordered);
  REQUIRE(second.generation == 2);
  REQUIRE(second.policyDigest == first.policyDigest);
}

void rejectsVirtualOrRemoteRoots() {
  if (!QDir(QStringLiteral("/proc")).exists())
    return;
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto database = databasePath(temporary);
  const auto build = FilesystemNameIndex::rebuild(
      database, policyFor(QStringLiteral("/proc")));
  REQUIRE(build.status == FilesystemIndexBuildStatus::NoAcceptedRoots);
  REQUIRE(build.skipped.unsupportedFilesystemRoots == 1);
  REQUIRE(!QFile::exists(QString::fromStdString(database.string())));

  const auto processRoot = QStringLiteral("/proc/%1/fdinfo")
                               .arg(static_cast<qulonglong>(::getpid()));
  if (!QDir(processRoot).exists())
    return;
  auto allowedPolicy = policyFor(processRoot);
  allowedPolicy.allowRemoteFilesystems = true;
  const auto allowed = FilesystemNameIndex::rebuild(database, allowedPolicy);
  REQUIRE(allowed.status == FilesystemIndexBuildStatus::Complete ||
          allowed.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(allowed.acceptedRoots == 1);
  REQUIRE(QFile::exists(QString::fromStdString(database.string())));
}

void crossesNestedMountsOnlyWhenEnabled() {
  const QString rootPath = QStringLiteral("/dev");
  struct statx rootAttributes{};
  if (::statx(AT_FDCWD, "/dev", AT_SYMLINK_NOFOLLOW, STATX_TYPE | STATX_MNT_ID,
              &rootAttributes) != 0 ||
      (rootAttributes.stx_mask & (STATX_TYPE | STATX_MNT_ID)) !=
          (STATX_TYPE | STATX_MNT_ID)) {
    return;
  }

  const auto names = QDir(rootPath).entryList(
      QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
      QDir::Name);
  if (names.size() > maximumFilesystemExclusionsPerRoot + 1)
    return;
  QString nestedMount;
  for (const auto &name : names) {
    const auto path = QFile::encodeName(rootPath + QLatin1Char('/') + name);
    struct statx attributes{};
    if (::statx(AT_FDCWD, path.constData(), AT_SYMLINK_NOFOLLOW,
                STATX_TYPE | STATX_MNT_ID, &attributes) == 0 &&
        (attributes.stx_mask & (STATX_TYPE | STATX_MNT_ID)) ==
            (STATX_TYPE | STATX_MNT_ID) &&
        (attributes.stx_mode & S_IFMT) == S_IFDIR &&
        attributes.stx_mnt_id != rootAttributes.stx_mnt_id) {
      nestedMount = name;
      break;
    }
  }
  if (nestedMount.isEmpty())
    return;

  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  auto policy = policyFor(rootPath);
  policy.allowRemoteFilesystems = true;
  for (const auto &name : names) {
    if (name != nestedMount)
      policy.roots.front().excludedRelativePathPrefixes.push_back(name);
  }
  const auto database = databasePath(temporary);
  const auto closed = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(closed.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(closed.skipped.mountBoundaries >= 1);
  REQUIRE(query(database, policy, FilesystemEntryKind::Folder, nestedMount)
              .entries.isEmpty());

  policy.includeNestedMounts = true;
  const auto open = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(open.status == FilesystemIndexBuildStatus::Complete ||
          open.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  const auto result =
      query(database, policy, FilesystemEntryKind::Folder, nestedMount);
  REQUIRE(result.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(result.entries.size() == 1);
  REQUIRE(result.entries.first().basename == nestedMount);
}

void preservesStableIdentityAndAdvancesGenerations() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto originalRoot = temporary.filePath(QStringLiteral("root"));
  const auto renamedRoot = temporary.filePath(QStringLiteral("renamed-root"));
  createDirectory(originalRoot);
  writeFile(originalRoot + QStringLiteral("/stable.txt"));
  const auto database = databasePath(temporary);

  const auto firstPolicy = policyFor(originalRoot);
  const auto identifiedBefore =
      FilesystemNameIndex::identifyRoot(nativePath(originalRoot));
  REQUIRE(identifiedBefore.status == FilesystemRootIdentityStatus::Ready);
  const auto first = FilesystemNameIndex::rebuild(database, firstPolicy);
  REQUIRE(first.status == FilesystemIndexBuildStatus::Complete);
  const auto firstQuery =
      query(database, firstPolicy, FilesystemEntryKind::File,
            QStringLiteral("stable"));
  REQUIRE(firstQuery.entries.size() == 1);
  const auto identity = firstQuery.entries.first().rootIdentity;
  REQUIRE(identifiedBefore.rootIdentity == identity);

  REQUIRE(QDir().rename(originalRoot, renamedRoot));
  const auto secondPolicy = policyFor(renamedRoot);
  const auto identifiedAfter =
      FilesystemNameIndex::identifyRoot(nativePath(renamedRoot));
  REQUIRE(identifiedAfter.status == FilesystemRootIdentityStatus::Ready);
  REQUIRE(identifiedAfter.rootIdentity == identity);
  REQUIRE(FilesystemNameIndex::identifyRoot(nativePath(originalRoot)).status ==
          FilesystemRootIdentityStatus::InvalidRoot);
  const auto movedQuery =
      query(database, secondPolicy, FilesystemEntryKind::File,
            QStringLiteral("stable"));
  REQUIRE(movedQuery.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(movedQuery.generation == 1);
  REQUIRE(movedQuery.entries.size() == 1);
  REQUIRE(movedQuery.entries.first().rootIdentity ==
          identifiedAfter.rootIdentity);
  const auto second = FilesystemNameIndex::rebuild(database, secondPolicy);
  REQUIRE(second.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(second.generation == 2);
  REQUIRE(second.policyDigest == first.policyDigest);
  const auto secondQuery =
      query(database, secondPolicy, FilesystemEntryKind::File,
            QStringLiteral("stable"));
  REQUIRE(secondQuery.entries.size() == 1);
  REQUIRE(secondQuery.entries.first().rootIdentity == identity);
}

void cancellationNeverPromotesAPartialReplacement() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  writeFile(root + QStringLiteral("/old.txt"));
  const auto database = databasePath(temporary);
  const auto policy = policyFor(root);

  const auto first = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(first.status == FilesystemIndexBuildStatus::Complete);
  for (auto index = 0; index < 20'000; ++index) {
    writeFile(
        root +
            QStringLiteral("/new-%1.txt").arg(index, 5, 10, QLatin1Char('0')),
        {});
  }

  std::stop_source cancellation;
  std::atomic_bool finished = false;
  FilesystemIndexBuildReport cancelled;
  std::thread rebuildThread([&] {
    cancelled = FilesystemNameIndex::rebuild(database, policy,
                                             cancellation.get_token());
    finished.store(true, std::memory_order_release);
  });

  const QDir databaseDirectory(
      QString::fromStdString(database.parent_path().string()));
  bool observedTemporaryGeneration = false;
  QElapsedTimer wait;
  wait.start();
  while (!finished.load(std::memory_order_acquire) && wait.elapsed() < 5'000) {
    if (!databaseDirectory
             .entryList({QStringLiteral("names.sqlite.new.*")}, QDir::Files)
             .isEmpty()) {
      observedTemporaryGeneration = true;
      cancellation.request_stop();
      break;
    }
    std::this_thread::yield();
  }
  if (!observedTemporaryGeneration)
    cancellation.request_stop();
  rebuildThread.join();

  REQUIRE(observedTemporaryGeneration);
  REQUIRE(cancelled.status == FilesystemIndexBuildStatus::Cancelled);
  REQUIRE(cancelled.error == FilesystemIndexError::Cancelled);
  REQUIRE(databaseDirectory
              .entryList({QStringLiteral("names.sqlite.new.*")}, QDir::Files)
              .isEmpty());

  const auto oldResult =
      query(database, policy, FilesystemEntryKind::File, QStringLiteral("old"));
  REQUIRE(oldResult.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(oldResult.generation == 1);
  REQUIRE(oldResult.entries.size() == 1);
  const auto newResult = query(database, policy, FilesystemEntryKind::File,
                               QStringLiteral("new-00000"));
  REQUIRE(newResult.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(newResult.entries.isEmpty());

  const auto cancelledQuery = FilesystemNameIndex::query(
      database, policy, FilesystemEntryKind::File, QStringLiteral("old"), 32,
      cancellation.get_token());
  REQUIRE(cancelledQuery.status == FilesystemIndexQueryStatus::Cancelled);
  REQUIRE(cancelledQuery.entries.isEmpty());
}

void promotionVetoKeepsTheCommittedDatabase() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  writeFile(root + QStringLiteral("/committed.txt"));
  const auto database = databasePath(temporary);
  const auto policy = policyFor(root);

  const auto first = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(first.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(first.generation == 1);
  writeFile(root + QStringLiteral("/replacement-only.txt"));

  bool promotionReached = false;
  const auto vetoed = FilesystemNameIndex::rebuild(database, policy, {}, [&] {
    promotionReached = true;
    const auto stillCommitted =
        query(database, policy, FilesystemEntryKind::File,
              QStringLiteral("committed"));
    REQUIRE(stillCommitted.status == FilesystemIndexQueryStatus::Ready);
    REQUIRE(stillCommitted.generation == 1);
    REQUIRE(stillCommitted.entries.size() == 1);
    REQUIRE(query(database, policy, FilesystemEntryKind::File,
                  QStringLiteral("replacement-only"))
                .entries.isEmpty());
    return false;
  });
  REQUIRE(promotionReached);
  REQUIRE(vetoed.status == FilesystemIndexBuildStatus::Cancelled);
  REQUIRE(vetoed.error == FilesystemIndexError::Cancelled);
  REQUIRE(!vetoed.promoted);

  const auto afterVeto = query(database, policy, FilesystemEntryKind::File,
                               QStringLiteral("committed"));
  REQUIRE(afterVeto.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(afterVeto.generation == 1);
  REQUIRE(afterVeto.entries.size() == 1);
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("replacement-only"))
              .entries.isEmpty());
  const QDir databaseDirectory(
      QString::fromStdString(database.parent_path().string()));
  REQUIRE(databaseDirectory
              .entryList({QStringLiteral("names.sqlite.new.*")}, QDir::Files)
              .isEmpty());
}

void enforcesPrivateDatabaseModes() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  writeFile(root + QStringLiteral("/entry.txt"));
  const auto database = databasePath(temporary);

  const auto build = FilesystemNameIndex::rebuild(database, policyFor(root));
  REQUIRE(build.status == FilesystemIndexBuildStatus::Complete);

  struct stat directoryAttributes{};
  struct stat fileAttributes{};
  REQUIRE(::stat(database.parent_path().c_str(), &directoryAttributes) == 0);
  REQUIRE(::stat(database.c_str(), &fileAttributes) == 0);
  REQUIRE((directoryAttributes.st_mode & 0777) == 0700);
  REQUIRE((fileAttributes.st_mode & 0777) == 0600);
}

void rebuildsACorruptGeneration() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  writeFile(root + QStringLiteral("/recovered.txt"));
  const auto database = databasePath(temporary);
  const auto policy = policyFor(root);
  REQUIRE(FilesystemNameIndex::rebuild(database, policy).status ==
          FilesystemIndexBuildStatus::Complete);

  QFile corrupt(QString::fromStdString(database.string()));
  REQUIRE(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate));
  REQUIRE(corrupt.write("not a database") == 14);
  corrupt.close();

  const auto rebuilt = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(rebuilt.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(rebuilt.replacedCorruptIndex);
  REQUIRE(rebuilt.generation == 1);
  const auto result = query(database, policy, FilesystemEntryKind::File,
                            QStringLiteral("recovered"));
  REQUIRE(result.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(result.entries.size() == 1);
}

void rejectsPolicyDriftAndQueryBounds() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  writeFile(root + QStringLiteral("/entry.txt"));
  const auto database = databasePath(temporary);
  const auto policy = policyFor(root);
  REQUIRE(FilesystemNameIndex::rebuild(database, policy).status ==
          FilesystemIndexBuildStatus::Complete);

  auto changedPolicy = policy;
  changedPolicy.includeHidden = true;
  REQUIRE(query(database, changedPolicy, FilesystemEntryKind::File,
                QStringLiteral("entry"))
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  changedPolicy = policy;
  changedPolicy.followSymlinks = true;
  REQUIRE(query(database, changedPolicy, FilesystemEntryKind::File,
                QStringLiteral("entry"))
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  changedPolicy = policy;
  changedPolicy.includeNestedMounts = true;
  REQUIRE(query(database, changedPolicy, FilesystemEntryKind::File,
                QStringLiteral("entry"))
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  changedPolicy = policy;
  changedPolicy.allowRemoteFilesystems = true;
  REQUIRE(query(database, changedPolicy, FilesystemEntryKind::File,
                QStringLiteral("entry"))
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  changedPolicy = policy;
  changedPolicy.extraction.includeTextAndMarkupContents = true;
  REQUIRE(query(database, changedPolicy, FilesystemEntryKind::File,
                QStringLiteral("entry"))
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  changedPolicy = policy;
  changedPolicy.extraction.maximumInputSize = DocumentInputSizeLimit::MiB25;
  REQUIRE(query(database, changedPolicy, FilesystemEntryKind::File,
                QStringLiteral("entry"))
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  const auto browse =
      query(database, policy, FilesystemEntryKind::File, QString{});
  REQUIRE(browse.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(browse.entries.size() == 1);
  REQUIRE(browse.entries.first().basename == QStringLiteral("entry.txt"));
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QString(maximumFilesystemQueryCodeUnits + 1, QLatin1Char('x')))
              .status == FilesystemIndexQueryStatus::InvalidQuery);
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("entry"), 0)
              .status == FilesystemIndexQueryStatus::InvalidLimit);
  REQUIRE(query(database, policy, FilesystemEntryKind::File,
                QStringLiteral("entry"), maximumFilesystemQueryResults + 1)
              .status == FilesystemIndexQueryStatus::InvalidLimit);

  auto excessiveRoots = policy;
  excessiveRoots.roots.assign(
      static_cast<std::size_t>(maximumFilesystemRoots + 1),
      FilesystemIndexRoot{.path = nativePath(root),
                          .excludedRelativePathPrefixes = {}});
  const auto otherDatabase =
      nativePath(temporary.filePath(QStringLiteral("index/excessive.sqlite")));
  const auto rejected =
      FilesystemNameIndex::rebuild(otherDatabase, excessiveRoots);
  REQUIRE(rejected.status == FilesystemIndexBuildStatus::Failed);
  REQUIRE(rejected.error == FilesystemIndexError::InvalidPolicy);
  REQUIRE(!QFile::exists(QString::fromStdString(otherDatabase.string())));

  auto invalidExclusion = policy;
  invalidExclusion.roots.front().excludedRelativePathPrefixes = {
      QStringLiteral("parent/../escape")};
  const auto invalidExclusionDatabase = nativePath(
      temporary.filePath(QStringLiteral("index/invalid-exclusion.sqlite")));
  const auto invalid =
      FilesystemNameIndex::rebuild(invalidExclusionDatabase, invalidExclusion);
  REQUIRE(invalid.status == FilesystemIndexBuildStatus::Failed);
  REQUIRE(invalid.error == FilesystemIndexError::InvalidPolicy);
  REQUIRE(!QFile::exists(
      QString::fromStdString(invalidExclusionDatabase.string())));

  auto invalidSize = policy;
  invalidSize.extraction.maximumInputSize =
      static_cast<DocumentInputSizeLimit>(2);
  const auto invalidSizeDatabase = nativePath(
      temporary.filePath(QStringLiteral("index/invalid-size.sqlite")));
  const auto rejectedSize =
      FilesystemNameIndex::rebuild(invalidSizeDatabase, invalidSize);
  REQUIRE(rejectedSize.status == FilesystemIndexBuildStatus::Failed);
  REQUIRE(rejectedSize.error == FilesystemIndexError::InvalidPolicy);
  REQUIRE(!QFile::exists(QString::fromStdString(invalidSizeDatabase.string())));

  auto invalidExcerpt = policy;
  invalidExcerpt.showMatchedExcerpts = true;
  const auto invalidExcerptDatabase = nativePath(
      temporary.filePath(QStringLiteral("index/invalid-excerpt.sqlite")));
  const auto rejectedExcerpt =
      FilesystemNameIndex::rebuild(invalidExcerptDatabase, invalidExcerpt);
  REQUIRE(rejectedExcerpt.status == FilesystemIndexBuildStatus::Failed);
  REQUIRE(rejectedExcerpt.error == FilesystemIndexError::InvalidPolicy);
  REQUIRE(
      !QFile::exists(QString::fromStdString(invalidExcerptDatabase.string())));
}

void storesBaselineFieldsAndOperationalDerivativesOnly() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  constexpr auto privateMarker = "default-off-content-must-not-be-stored";
  writeFile(root + QStringLiteral("/entry.txt"), privateMarker);
  const auto database = databasePath(temporary);
  REQUIRE(FilesystemNameIndex::rebuild(database, policyFor(root)).status ==
          FilesystemIndexBuildStatus::Complete);

  sqlite3 *handle = nullptr;
  REQUIRE(sqlite3_open_v2(database.c_str(), &handle, SQLITE_OPEN_READONLY,
                          nullptr) == SQLITE_OK);
  sqlite3_stmt *statement = nullptr;
  REQUIRE(sqlite3_prepare_v2(handle, "PRAGMA table_info(entries)", -1,
                             &statement, nullptr) == SQLITE_OK);
  std::vector<std::string> columns;
  while (sqlite3_step(statement) == SQLITE_ROW) {
    const auto *name = sqlite3_column_text(statement, 1);
    REQUIRE(name != nullptr);
    columns.emplace_back(reinterpret_cast<const char *>(name));
  }
  sqlite3_finalize(statement);

  REQUIRE(sqlite3_prepare_v2(
              handle,
              "SELECT count(*) FROM sqlite_master WHERE type = 'table' AND "
              "name = 'entry_search'",
              -1, &statement, nullptr) == SQLITE_OK);
  REQUIRE(sqlite3_step(statement) == SQLITE_ROW);
  REQUIRE(sqlite3_column_int(statement, 0) == 1);
  sqlite3_finalize(statement);

  REQUIRE(sqlite3_prepare_v2(
              handle,
              "SELECT count(*) FROM sqlite_master WHERE type = 'table' AND "
              "name = 'entry_search_content'",
              -1, &statement, nullptr) == SQLITE_OK);
  REQUIRE(sqlite3_step(statement) == SQLITE_ROW);
  REQUIRE(sqlite3_column_int(statement, 0) == 0);
  sqlite3_finalize(statement);

  REQUIRE(sqlite3_prepare_v2(
              handle,
              "SELECT source_family, length(extracted_text), "
              "length(normalized_extracted_text), length(document_title), "
              "length(normalized_document_title), length(document_author), "
              "length(normalized_document_author), length(document_subject), "
              "length(normalized_document_subject), length(document_keywords), "
              "length(normalized_document_keywords), length(media_metadata), "
              "length(normalized_media_metadata), length(embedded_location), "
              "length(normalized_embedded_location), "
              "length(user_extended_attributes), "
              "length(normalized_user_extended_attributes) FROM entries",
              -1, &statement, nullptr) == SQLITE_OK);
  REQUIRE(sqlite3_step(statement) == SQLITE_ROW);
  for (auto column = 0; column < 17; ++column)
    REQUIRE(sqlite3_column_int(statement, column) == 0);
  REQUIRE(sqlite3_step(statement) == SQLITE_DONE);
  sqlite3_finalize(statement);
  sqlite3_close(handle);
  REQUIRE(columns ==
          std::vector<std::string>({"entry_id",
                                    "root_identity",
                                    "relative_parent",
                                    "basename",
                                    "normalized_parent",
                                    "normalized_basename",
                                    "kind",
                                    "size_bytes",
                                    "mtime_ns",
                                    "source_family",
                                    "extracted_text",
                                    "normalized_extracted_text",
                                    "document_title",
                                    "normalized_document_title",
                                    "document_author",
                                    "normalized_document_author",
                                    "document_subject",
                                    "normalized_document_subject",
                                    "document_keywords",
                                    "normalized_document_keywords",
                                    "media_metadata",
                                    "normalized_media_metadata",
                                    "embedded_location",
                                    "normalized_embedded_location",
                                    "user_extended_attributes",
                                    "normalized_user_extended_attributes"}));

  QFile bytes(QString::fromStdString(database.string()));
  REQUIRE(bytes.open(QIODevice::ReadOnly));
  const auto databaseBytes = bytes.readAll();
  REQUIRE(!databaseBytes.contains(QFile::encodeName(temporary.path())));
  REQUIRE(!databaseBytes.contains(privateMarker));
}

void indexesOnlyEnabledExtractionFamiliesWithClosedProvenance() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  writeFile(root + QStringLiteral("/plain.txt"),
            "alpha velvetquartz content\nsecond line");
  writeFile(root + QStringLiteral("/source.cpp"), "int sourceonlytoken = 7;");
  writeFile(root + QStringLiteral("/document.pdf"), makePdf());
  const auto database = databasePath(temporary);

  auto text = policyFor(root);
  text.extraction.includeTextAndMarkupContents = true;
  const auto textBuild = FilesystemNameIndex::rebuild(database, text);
  REQUIRE(textBuild.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(textBuild.skipped.extractionSourceDisabled == 2);
  const auto textResult = query(database, text, FilesystemEntryKind::File,
                                QStringLiteral("velvetquartz"));
  REQUIRE(textResult.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(textResult.entries.size() == 1);
  REQUIRE(textResult.entries.first().basename == QStringLiteral("plain.txt"));
  REQUIRE(textResult.entries.first().matchField ==
          FilesystemMatchField::TextAndMarkupContent);
  REQUIRE(textResult.entries.first().excerpt.isEmpty());
  REQUIRE(query(database, text, FilesystemEntryKind::File,
                QStringLiteral("sourceonlytoken"))
              .entries.isEmpty());
  REQUIRE(query(database, text, FilesystemEntryKind::File,
                QStringLiteral("searchable"))
              .entries.isEmpty());

  auto source = policyFor(root);
  source.extraction.includeSourceCodeContents = true;
  const auto sourceBuild = FilesystemNameIndex::rebuild(database, source);
  REQUIRE(sourceBuild.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(sourceBuild.generation == 2);
  REQUIRE(sourceBuild.policyDigest != textBuild.policyDigest);
  const auto sourceResult = query(database, source, FilesystemEntryKind::File,
                                  QStringLiteral("sourceonlytoken"));
  REQUIRE(sourceResult.entries.size() == 1);
  REQUIRE(sourceResult.entries.first().matchField ==
          FilesystemMatchField::SourceCodeContent);
  REQUIRE(query(database, source, FilesystemEntryKind::File,
                QStringLiteral("velvetquartz"))
              .entries.isEmpty());

  auto documents = policyFor(root);
  documents.extraction.includeDocumentContents = true;
  documents.extraction.includeDocumentMetadata = true;
  const auto documentBuild = FilesystemNameIndex::rebuild(database, documents);
  REQUIRE(documentBuild.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(documentBuild.generation == 3);
  REQUIRE(documentBuild.policyDigest != sourceBuild.policyDigest);
  const auto documentContent =
      query(database, documents, FilesystemEntryKind::File,
            QStringLiteral("searchable body"));
  REQUIRE(documentContent.entries.size() == 1);
  REQUIRE(documentContent.entries.first().matchField ==
          FilesystemMatchField::DocumentContent);
  const std::vector<std::pair<QString, FilesystemMatchField>> metadataQueries{
      {QStringLiteral("PDF title"), FilesystemMatchField::DocumentTitle},
      {QStringLiteral("PDF author"), FilesystemMatchField::DocumentAuthor},
      {QStringLiteral("PDF subject"), FilesystemMatchField::DocumentSubject},
      {QStringLiteral("one; two"), FilesystemMatchField::DocumentKeywords},
  };
  for (const auto &[needle, expectedField] : metadataQueries) {
    const auto result =
        query(database, documents, FilesystemEntryKind::File, needle);
    REQUIRE(result.entries.size() == 1);
    REQUIRE(result.entries.first().matchField == expectedField);
    REQUIRE(result.entries.first().excerpt.isEmpty());
  }

  auto excerpts = documents;
  excerpts.showMatchedExcerpts = true;
  REQUIRE(query(database, excerpts, FilesystemEntryKind::File,
                QStringLiteral("searchable"))
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  const auto excerptBuild = FilesystemNameIndex::rebuild(database, excerpts);
  REQUIRE(excerptBuild.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(excerptBuild.generation == 4);
  REQUIRE(excerptBuild.policyDigest != documentBuild.policyDigest);
  const auto excerptResult =
      query(database, excerpts, FilesystemEntryKind::File,
            QStringLiteral("searchable body"));
  REQUIRE(excerptResult.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(excerptResult.entries.size() == 1);
  const auto excerpt = excerptResult.entries.first().excerpt;
  REQUIRE(!excerpt.isEmpty());
  REQUIRE(excerpt.size() <= maximumFilesystemExcerptCodeUnits);
  REQUIRE(!excerpt.contains(QLatin1Char('\n')));
  REQUIRE(!excerpt.contains(QLatin1Char('\r')));
  for (const auto character : excerpt)
    REQUIRE(QChar::category(character.unicode()) != QChar::Other_Control);

  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::Basename) ==
          QStringLiteral("basename"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::RelativeParent) ==
          QStringLiteral("relative-parent"));
  REQUIRE(
      filesystemMatchFieldName(FilesystemMatchField::TextAndMarkupContent) ==
      QStringLiteral("text-markup-content"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::SourceCodeContent) ==
          QStringLiteral("source-code-content"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::DocumentContent) ==
          QStringLiteral("document-content"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::DocumentTitle) ==
          QStringLiteral("document-title"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::DocumentAuthor) ==
          QStringLiteral("document-author"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::DocumentSubject) ==
          QStringLiteral("document-subject"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::DocumentKeywords) ==
          QStringLiteral("document-keywords"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::MediaMetadata) ==
          QStringLiteral("media-metadata"));
  REQUIRE(filesystemMatchFieldName(FilesystemMatchField::EmbeddedLocation) ==
          QStringLiteral("embedded-location"));
  REQUIRE(
      filesystemMatchFieldName(FilesystemMatchField::UserExtendedAttribute) ==
      QStringLiteral("user-extended-attribute"));
}

void indexesMediaAndUserAttributesWithOnePerFileCountsAndPurgesThem() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  constexpr auto mediaMarker = "curatedmediametadatamarker";
  constexpr auto xattrMarker = "boundeduserxattrmarker";
  const auto mediaNeedle = QString::fromLatin1(mediaMarker);
  const auto xattrNeedle = QString::fromLatin1(xattrMarker);
  const auto mediaPath = root + QStringLiteral("/track.mp3");
  writeFile(mediaPath, makeTaggedMp3(QByteArray(mediaMarker)));
  setUserExtendedAttribute(mediaPath, QByteArrayLiteral("user.search.tags"),
                           QByteArray(xattrMarker));
  const auto database = databasePath(temporary);

  auto policy = policyFor(root);
  policy.mediaMetadata.includeDescriptiveMetadata = true;
  policy.includeUserExtendedAttributes = true;
  policy.showMatchedExcerpts = true;
  const auto build = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(build.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(build.indexedFiles == 1);
  REQUIRE(build.indexedContentFiles == 0);
  REQUIRE(build.indexedMetadataFiles == 1);

  const auto byMedia =
      query(database, policy, FilesystemEntryKind::File, mediaNeedle);
  REQUIRE(byMedia.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(byMedia.entries.size() == 1);
  REQUIRE(byMedia.entries.first().matchField ==
          FilesystemMatchField::MediaMetadata);
  REQUIRE(byMedia.entries.first().excerpt.contains(mediaNeedle));
  REQUIRE(byMedia.entries.first().excerpt.size() <=
          maximumFilesystemExcerptCodeUnits);

  const auto byXattr =
      query(database, policy, FilesystemEntryKind::File, xattrNeedle);
  REQUIRE(byXattr.status == FilesystemIndexQueryStatus::Ready);
  REQUIRE(byXattr.entries.size() == 1);
  REQUIRE(byXattr.entries.first().matchField ==
          FilesystemMatchField::UserExtendedAttribute);
  REQUIRE(byXattr.entries.first().excerpt.contains(xattrNeedle));

  const auto baseline = policyFor(root);
  REQUIRE(query(database, baseline, FilesystemEntryKind::File, mediaNeedle)
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  const auto purged = FilesystemNameIndex::rebuild(database, baseline);
  REQUIRE(purged.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(purged.indexedContentFiles == 0);
  REQUIRE(purged.indexedMetadataFiles == 0);
  REQUIRE(query(database, baseline, FilesystemEntryKind::File, mediaNeedle)
              .entries.isEmpty());
  REQUIRE(query(database, baseline, FilesystemEntryKind::File, xattrNeedle)
              .entries.isEmpty());

  QFile bytes(QString::fromStdString(database.string()));
  REQUIRE(bytes.open(QIODevice::ReadOnly));
  const auto contents = bytes.readAll();
  REQUIRE(!contents.contains(mediaMarker));
  REQUIRE(!contents.contains(xattrMarker));
}

void reportsConfiguredRootHealthInOrderWithoutDuplicateCredit() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto first = temporary.filePath(QStringLiteral("first"));
  const auto second = temporary.filePath(QStringLiteral("second"));
  createDirectory(first + QStringLiteral("/folder"));
  createDirectory(second);
  writeFile(first + QStringLiteral("/one.txt"));
  writeFile(second + QStringLiteral("/two.txt"));

  auto policy = policyFor(first);
  policy.roots.push_back(FilesystemIndexRoot{
      .path = nativePath(temporary.filePath(QStringLiteral("missing"))),
  });
  policy.roots.push_back(FilesystemIndexRoot{.path = nativePath(first)});
  policy.roots.push_back(FilesystemIndexRoot{.path = nativePath(second)});
  const auto build =
      FilesystemNameIndex::rebuild(databasePath(temporary), policy);
  REQUIRE(build.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(build.acceptedRoots == 2);
  REQUIRE(build.indexedFiles == 2);
  REQUIRE(build.indexedFolders == 1);
  REQUIRE(build.rootHealth.size() == 4);
  REQUIRE(build.rootHealth.at(0).configuredRootIndex == 0);
  REQUIRE(build.rootHealth.at(0).status ==
          FilesystemIndexRootBuildStatus::Ready);
  REQUIRE(build.rootHealth.at(0).indexedFiles == 1);
  REQUIRE(build.rootHealth.at(0).indexedFolders == 1);
  REQUIRE(build.rootHealth.at(1).configuredRootIndex == 1);
  REQUIRE(build.rootHealth.at(1).status ==
          FilesystemIndexRootBuildStatus::InvalidRoot);
  REQUIRE(build.rootHealth.at(1).indexedFiles == 0);
  REQUIRE(build.rootHealth.at(1).indexedFolders == 0);
  REQUIRE(build.rootHealth.at(2).configuredRootIndex == 2);
  REQUIRE(build.rootHealth.at(2).status ==
          FilesystemIndexRootBuildStatus::DuplicateRoot);
  REQUIRE(build.rootHealth.at(2).indexedFiles == 0);
  REQUIRE(build.rootHealth.at(2).indexedFolders == 0);
  REQUIRE(build.rootHealth.at(3).configuredRootIndex == 3);
  REQUIRE(build.rootHealth.at(3).status ==
          FilesystemIndexRootBuildStatus::Ready);
  REQUIRE(build.rootHealth.at(3).indexedFiles == 1);
  REQUIRE(build.rootHealth.at(3).indexedFolders == 0);
}

void enforcesExtractionSizeAndPurgesDisabledMaterial() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  constexpr auto privateMarker = "purge-this-sensitive-content-marker";
  const auto privateNeedle = QString::fromLatin1(privateMarker);
  QByteArray large(privateMarker);
  large.append(' ');
  large.append(QByteArray(1'048'576, 'x'));
  writeFile(root + QStringLiteral("/opaque.txt"), large);
  const auto database = databasePath(temporary);

  auto oneMiB = policyFor(root);
  oneMiB.extraction.includeTextAndMarkupContents = true;
  oneMiB.extraction.maximumInputSize = DocumentInputSizeLimit::MiB1;
  const auto smallBuild = FilesystemNameIndex::rebuild(database, oneMiB);
  REQUIRE(smallBuild.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(smallBuild.skipped.extractionSizeLimitExceeded == 1);
  REQUIRE(query(database, oneMiB, FilesystemEntryKind::File, privateNeedle)
              .entries.isEmpty());

  auto fiveMiB = oneMiB;
  fiveMiB.extraction.maximumInputSize = DocumentInputSizeLimit::MiB5;
  REQUIRE(query(database, fiveMiB, FilesystemEntryKind::File, privateNeedle)
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  const auto largeBuild = FilesystemNameIndex::rebuild(database, fiveMiB);
  REQUIRE(largeBuild.status == FilesystemIndexBuildStatus::CompleteWithSkips);
  REQUIRE(largeBuild.skipped.extractionResourceLimits == 1);
  REQUIRE(largeBuild.generation == 2);
  REQUIRE(largeBuild.policyDigest != smallBuild.policyDigest);
  const auto indexed =
      query(database, fiveMiB, FilesystemEntryKind::File, privateNeedle);
  REQUIRE(indexed.entries.size() == 1);
  REQUIRE(indexed.entries.first().matchField ==
          FilesystemMatchField::TextAndMarkupContent);
  REQUIRE(indexed.entries.first().excerpt.isEmpty());

  const auto baseline = policyFor(root);
  REQUIRE(query(database, baseline, FilesystemEntryKind::File, privateNeedle)
              .status == FilesystemIndexQueryStatus::PolicyMismatch);
  const auto purged = FilesystemNameIndex::rebuild(database, baseline);
  REQUIRE(purged.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(purged.generation == 3);
  REQUIRE(query(database, baseline, FilesystemEntryKind::File, privateNeedle)
              .entries.isEmpty());

  sqlite3 *handle = nullptr;
  REQUIRE(sqlite3_open_v2(database.c_str(), &handle, SQLITE_OPEN_READONLY,
                          nullptr) == SQLITE_OK);
  sqlite3_stmt *statement = nullptr;
  REQUIRE(sqlite3_prepare_v2(
              handle,
              "SELECT count(*) FROM entries WHERE source_family != 0 OR "
              "extracted_text != '' OR normalized_extracted_text != '' OR "
              "document_title != '' OR normalized_document_title != '' OR "
              "document_author != '' OR normalized_document_author != '' OR "
              "document_subject != '' OR normalized_document_subject != '' "
              "OR document_keywords != '' OR "
              "normalized_document_keywords != '' OR media_metadata != '' OR "
              "normalized_media_metadata != '' OR embedded_location != '' OR "
              "normalized_embedded_location != '' OR "
              "user_extended_attributes != '' OR "
              "normalized_user_extended_attributes != ''",
              -1, &statement, nullptr) == SQLITE_OK);
  REQUIRE(sqlite3_step(statement) == SQLITE_ROW);
  REQUIRE(sqlite3_column_int64(statement, 0) == 0);
  REQUIRE(sqlite3_step(statement) == SQLITE_DONE);
  sqlite3_finalize(statement);
  sqlite3_close(handle);

  QFile bytes(QString::fromStdString(database.string()));
  REQUIRE(bytes.open(QIODevice::ReadOnly));
  REQUIRE(!bytes.readAll().contains(privateMarker));
}

void measuresRepresentativeLargeNameQueries() {
  constexpr auto entryCount = 20'000;
  constexpr auto repetitions = 20;
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("root"));
  createDirectory(root);
  for (auto index = 0; index < entryCount - 1; ++index) {
    writeFile(root + QStringLiteral("/document-%1.txt")
                         .arg(index, 5, 10, QLatin1Char('0')),
              {});
  }
  writeFile(root + QStringLiteral("/needle-document.txt"), {});
  const auto database = databasePath(temporary);
  const auto policy = policyFor(root);
  const auto build = FilesystemNameIndex::rebuild(database, policy);
  REQUIRE(build.status == FilesystemIndexBuildStatus::Complete);
  REQUIRE(build.indexedFiles == entryCount);

  const auto measure = [&](const QString &text, const qsizetype expected,
                           const bool substringTruncated,
                           const bool subsequenceTruncated) {
    std::vector<double> milliseconds;
    milliseconds.reserve(repetitions);
    for (auto repetition = 0; repetition < repetitions; ++repetition) {
      QElapsedTimer timer;
      timer.start();
      const auto result =
          query(database, policy, FilesystemEntryKind::File, text);
      milliseconds.push_back(static_cast<double>(timer.nsecsElapsed()) /
                             1'000'000.0);
      REQUIRE(result.status == FilesystemIndexQueryStatus::Ready);
      REQUIRE(result.entries.size() == expected);
      REQUIRE(result.substringCandidatesTruncated == substringTruncated);
      REQUIRE(result.subsequenceScanTruncated == subsequenceTruncated);
      if (substringTruncated) {
        REQUIRE(result.examinedSubstringCandidates ==
                maximumFilesystemSubstringCandidates);
      }
      if (subsequenceTruncated) {
        REQUIRE(result.examinedSubsequenceEntries ==
                maximumFilesystemSubsequenceScanEntries);
      }
    }
    std::sort(milliseconds.begin(), milliseconds.end());
    return milliseconds.at(18);
  };
  const auto prefixP95 = measure(QStringLiteral("document"), 32, false, false);
  const auto substringP95 = measure(QStringLiteral("ment-"), 32, true, false);
  const auto sparseP95 = measure(QStringLiteral("needle"), 1, false, true);
  std::cout << entryCount << "-entry selected-kind prefix query p95 "
            << prefixP95 << " ms; bounded trigram substring p95 "
            << substringP95 << " ms; bounded sparse/fuzzy fallback p95 "
            << sparseP95 << " ms\n";
}

} // namespace

int main(int argc, char **argv) {
  QCoreApplication application(argc, argv);
  const std::vector<std::pair<std::string, std::function<void()>>> cases{
      {"off-and-no-root", disabledAndNoAcceptedRootCreateNoDatabase},
      {"kinds-and-order", indexesAndQueriesKindsDeterministically},
      {"private-mounts", excludesPrivateMountsAndAliases},
      {"normalization-and-query-escaping",
       normalizesAndSafelyEscapesIndexedQueries},
      {"hidden-policy", excludesHiddenEntriesUntilThePolicyOptsIn},
      {"symlink-containment", rejectsSymlinkEscapesLoopsAndSymlinkRoots},
      {"symlink-following", followsContainedSymlinksWithoutEscapingOrLooping},
      {"symlink-target-privacy", symlinksRespectHiddenAndExcludedTargets},
      {"path-exclusions", excludesCanonicalRootRelativePrefixes},
      {"filesystem-policy", rejectsVirtualOrRemoteRoots},
      {"nested-mount-policy", crossesNestedMountsOnlyWhenEnabled},
      {"generation-and-identity",
       preservesStableIdentityAndAdvancesGenerations},
      {"atomic-cancellation", cancellationNeverPromotesAPartialReplacement},
      {"promotion-veto", promotionVetoKeepsTheCommittedDatabase},
      {"private-modes", enforcesPrivateDatabaseModes},
      {"corruption-rebuild", rebuildsACorruptGeneration},
      {"bounds-and-policy-drift", rejectsPolicyDriftAndQueryBounds},
      {"baseline-fields", storesBaselineFieldsAndOperationalDerivativesOnly},
      {"enabled-extraction-and-provenance",
       indexesOnlyEnabledExtractionFamiliesWithClosedProvenance},
      {"media-xattr-query-counts-purge",
       indexesMediaAndUserAttributesWithOnePerFileCountsAndPurgesThem},
      {"configured-root-health",
       reportsConfiguredRootHealthInOrderWithoutDuplicateCredit},
      {"extraction-size-and-purge",
       enforcesExtractionSizeAndPurgesDisabledMaterial},
      {"representative-query-measurement",
       measuresRepresentativeLargeNameQueries},
  };

  for (const auto &[name, run] : cases) {
    try {
      run();
    } catch (const std::exception &error) {
      std::cerr << name << ": " << error.what() << '\n';
      return 1;
    }
  }
  std::cout << cases.size() << " filesystem index cases passed\n";
  return 0;
}
