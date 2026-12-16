#include "configd/hyprtoolkit_file.h"
#include "hyprtoolkit_client.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld;

namespace {
QByteArray contents(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  return file.readAll();
}
bool save(const QString &path, const QByteArray &data) {
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
QString token(const HyprtoolkitFile &file, const QString &theme) {
  return file.status(theme).value("token").toString();
}
}

class HyprtoolkitSyncTest final : public QObject {
  Q_OBJECT
  const Colors::PalettePair colors_ = Colors::defaults();
  const QString dark_ = hyprtoolkitTheme(colors_.dark, "simple", "Noto Sans", "Papirus-Dark");
  const QString light_ = hyprtoolkitTheme(colors_.light, "fluid", {}, {});
  QProcess settings_, colorsService_;
  QTemporaryDir home_;

private slots:
  void stylesAndContrast() {
    const QMap<QString, QPair<int, int>> styles{{"simple", {12, 9}}, {"fluid", {18, 15}},
      {"structured", {8, 5}}, {"precise", {5, 4}}};
    const HyprtoolkitFile file(home_.filePath("example"));
    for (auto it = styles.cbegin(); it != styles.cend(); ++it) {
      for (auto palette : {colors_.light, colors_.dark}) {
        for (const auto &accent : {QString{}, QString("#AFAFAF"), QString("#333333"), QString("#0000FF")}) {
          if (!accent.isEmpty()) palette["primary"] = *Colors::parseHex(accent);
          const auto theme = hyprtoolkitTheme(palette, it.key(), {}, {});
          QVERIFY(theme.contains("rounding_large = " + QString::number(it->first) + '\n'));
          QVERIFY(theme.contains("rounding_small = " + QString::number(it->second) + '\n'));
          QVERIFY(!theme.contains("font_family") && !theme.contains("icon_theme"));
          const auto text = Colors::parseHex(file.status(theme).value("buttonText").toString());
          const auto button = Colors::parseHex("#" + theme.section("accent = rgb(", 1, 1).left(6));
          QVERIFY(text && button);
          QVERIFY(Colors::contrastRatio(*text, *button) >= 4.5);
        }
      }
    }
    QVERIFY(dark_.contains("font_family = Noto Sans\nicon_theme = Papirus-Dark\n"));
    QVERIFY(hyprtoolkitTheme(colors_.dark, "unrecognized", {}, {}).isEmpty());
    QVERIFY(hyprtoolkitTheme(colors_.dark, "fluid", "Bad\nsource = elsewhere", {}).isEmpty());
    QVERIFY(hyprtoolkitTheme(colors_.dark, "fluid", {}, "$CONFIG").isEmpty());
  }

  void customDialogText() {
    auto palette = colors_.dark;
    palette["onBackground"] = *Colors::parseHex("#aaddff");
    palette["onSurface"] = *Colors::parseHex("#ffeecc");
    const auto theme = hyprtoolkitTheme(palette, "fluid", {}, {});
    QVERIFY(theme.contains("\ntext = rgb(aaddff)\n"));
    palette["card"] = *Colors::parseHex("#ffffff");
    palette["floating"] = *Colors::parseHex("#fafafa");
    const auto mixed = hyprtoolkitTheme(palette, "simple", {}, {});
    const auto color = [&](const QString &role) {
      return *Colors::parseHex("#" + mixed.section("\n" + role + " = rgb(", 1, 1).left(6));
    };
    QVERIFY(Colors::contrastRatio(color("text"), color("base")) >= 4.5);
    QVERIFY(Colors::contrastRatio(color("text"), color("alternate_base")) >= 4.5);
  }

  void automaticCreationAndPersonalFiles() {
    const auto path = home_.filePath("nested/hyprtoolkit.conf");
    const HyprtoolkitFile file(path);
    QVERIFY(file.synchronize({}).isEmpty());
    QVERIFY(!QFileInfo::exists(path));
    QVERIFY(file.synchronize(dark_).isEmpty());
    QVERIFY(contents(path).contains(dark_.toUtf8()));
    QVERIFY(file.status(dark_).value("current").toBool());
    QVERIFY(!file.status(dark_).value("personal").toBool());
    QVERIFY(!(QFileInfo(path).permissions() & (QFile::ReadGroup | QFile::ReadOther)));
    const auto before = contents(path);
    QVERIFY(file.synchronize({}).isEmpty());
    QCOMPARE(contents(path), before);
    QVERIFY(file.synchronize(light_).isEmpty());
    QVERIFY(contents(path).contains(light_.toUtf8()));
    QVERIFY(!contents(path).contains("Papirus"));
    QVERIFY(file.setEnabled(false, {}, token(file, {})).isEmpty());
    QVERIFY(!QFileInfo::exists(path));
    for (const QByteArray &custom : {QByteArray{}, QByteArray("accent = rgb(123456)\n"),
                                     QByteArray("# comment\r\nfont_size = 11")}) {
      QVERIFY(save(path, custom));
      QVERIFY(file.synchronize(dark_).isEmpty());
      QCOMPARE(contents(path), custom);
      QVERIFY(file.status(dark_).value("personal").toBool());
      QVERIFY(!file.status(dark_).value("enabled").toBool());
      QVERIFY(file.setEnabled(true, dark_, token(file, dark_)).isEmpty());
      QVERIFY(file.status(dark_).value("personal").toBool());
      QVERIFY(file.synchronize(light_).isEmpty());
      QCOMPARE(contents(path).count("# HyprShelld theme begin"), 1);
      QVERIFY(file.setEnabled(false, light_, token(file, light_)).isEmpty());
      QVERIFY(QFileInfo::exists(path));
      QCOMPARE(contents(path), custom);
      QVERIFY(HyprtoolkitFile(path).synchronize(dark_).isEmpty());
      QCOMPARE(contents(path), custom);
    }
  }

  void externalEdits() {
    const auto path = home_.filePath("edits");
    const HyprtoolkitFile file(path);
    const auto stale = token(file, dark_);
    QVERIFY(save(path, "# newly edited\n"));
    QVERIFY(!file.setEnabled(true, dark_, stale).isEmpty());
    QCOMPARE(contents(path), "# newly edited\n");
    QVERIFY(!file.setEnabled(true, light_, token(file, dark_)).isEmpty());
    QVERIFY(file.setEnabled(true, dark_, token(file, dark_)).isEmpty());
    QVERIFY(save(path, "# added before\n" + contents(path) + "# added after\n"));
    QVERIFY(file.synchronize(light_).isEmpty());
    QVERIFY(file.setEnabled(false, light_, token(file, light_)).isEmpty());
    QCOMPARE(contents(path), "# added before\n# newly edited\n# added after\n");
    QVERIFY(file.setEnabled(true, dark_, token(file, dark_)).isEmpty());
    auto edited = contents(path);
    edited.replace("Noto Sans", "user selection");
    QVERIFY(save(path, edited));
    QVERIFY(!file.synchronize(light_).isEmpty());
    QVERIFY(token(file, light_).isEmpty());
    QVERIFY(!file.setEnabled(false, light_, {}).isEmpty());
    QCOMPARE(contents(path), edited);
  }

  void unsafeFiles() {
    const auto target = home_.filePath("personal");
    const auto path = home_.filePath("unsafe");
    const HyprtoolkitFile file(path);
    QVERIFY(save(target, "unrelated"));
    QVERIFY(QFile::link(target, path));
    QVERIFY(!file.synchronize(dark_).isEmpty());
    QVERIFY(!file.setEnabled(true, dark_, token(file, dark_)).isEmpty());
    QVERIFY(QFile::remove(path));
    QCOMPARE(::link(QFile::encodeName(target), QFile::encodeName(path)), 0);
    QVERIFY(token(file, dark_).isEmpty());
    QVERIFY(QFile::remove(path));
    QCOMPARE(::mkfifo(QFile::encodeName(path), 0600), 0);
    QVERIFY(token(file, dark_).isEmpty());
    QVERIFY(QFile::remove(path));
    QVERIFY(save(path, QByteArray(270000, 'a')));
    QVERIFY(token(file, dark_).isEmpty());
    QCOMPARE(contents(target), "unrelated");
  }

  void livePreferencesAndRestart() {
    const auto bus = QDBusConnection::sessionBus();
    QCOMPARE(bus.interface()->activatableServiceNames().value(), QStringList{"org.freedesktop.DBus"});
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto *key : {"HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME",
                             "XDG_DATA_HOME", "XDG_RUNTIME_DIR"})
      environment.insert(key, home_.path());
    environment.insert("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent");
    environment.insert("XDG_CURRENT_DESKTOP", "Hyprland");
    for (const auto *key : {"DISPLAY", "WAYLAND_DISPLAY", "HYPRLAND_INSTANCE_SIGNATURE",
                             "HYPRSHELLD_NOTIFICATION_BUS_ADDRESS"})
      environment.remove(key);
    settings_.setProcessEnvironment(environment);
    colorsService_.setProcessEnvironment(environment);
    settings_.start(QStringLiteral(CONFIGD_EXECUTABLE), {});
    colorsService_.start(QStringLiteral(COLORD_EXECUTABLE), {});
    const auto path = home_.filePath("hypr/hyprtoolkit.conf");
    // No Settings client or enable request is needed at first login.
    QTRY_VERIFY_WITH_TIMEOUT(contents(path).contains("rounding_large = 12"), 10000);
    HyprtoolkitClient client(bus, nullptr);
    client.setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy() && !client.status().value("preview").toString().isEmpty(), 10000);
    QTRY_VERIFY(!client.busy() && client.status().value("current").toBool());
    const auto change = [&](const QString &method, const QVariantList &args) {
      auto request = QDBusMessage::createMethodCall("org.hyprshelld.Config1", "/org/hyprshelld/Config1",
                                                   "org.hyprshelld.Config1", method);
      request.setArguments(args);
      return QDBusReply<qulonglong>(bus.call(request, QDBus::Block, 3000));
    };
    client.setActive(false);
    QVERIFY(change("SetControlStyle", {QString("fluid")}).isValid());
    QTRY_VERIFY(contents(path).contains("rounding_large = 18"));
    const auto revision = change("SetAppearanceMode", {QString("light")});
    QVERIFY(revision.isValid());
    QTRY_VERIFY(contents(path).contains(light_.toUtf8()));
    QVERIFY(change("SetSharedTypography", {QString("Noto Sans"), QString("Papirus"),
                                         QVariant::fromValue(revision.value())}).isValid());
    QTRY_VERIFY(contents(path).contains("icon_theme = Papirus"));
    const auto saved = contents(path);
    colorsService_.terminate();
    QVERIFY(colorsService_.waitForFinished(3000));
    QVERIFY(change("SetControlStyle", {QString("precise")}).isValid());
    QCOMPARE(contents(path), saved);
    colorsService_.start(QStringLiteral(COLORD_EXECUTABLE), {});
    QTRY_VERIFY(contents(path).contains("rounding_large = 5"));
    settings_.terminate();
    QVERIFY(settings_.waitForFinished(3000));
    settings_.start(QStringLiteral(CONFIGD_EXECUTABLE), {});
    client.setActive(true);
    QTRY_VERIFY(!client.busy() && client.status().value("current").toBool());
    QVERIFY(change("SetControlStyle", {QString("structured")}).isValid());
    QTRY_VERIFY(contents(path).contains("rounding_large = 8"));
    QTRY_VERIFY(!client.busy() && client.status().value("preview").toString().contains("rounding_large = 8"));
    const QByteArray personal = "# personal theme\n";
    QVERIFY(save(path, personal));
    client.refresh();
    QTRY_VERIFY(!client.busy() && client.status().value("personal").toBool());
    QVERIFY(!client.status().value("enabled").toBool());
    client.setEnabled(true);
    QTRY_VERIFY(!client.busy() && client.status().value("current").toBool());
    QVERIFY(contents(path).startsWith(personal));
    client.setEnabled(false);
    QTRY_VERIFY(!client.busy() && !client.status().value("enabled").toBool());
    QCOMPARE(contents(path), personal);
    QVERIFY(change("SetControlStyle", {QString("simple")}).isValid());
    QTRY_VERIFY(!client.busy() && client.status().value("preview").toString().contains("rounding_large = 12"));
    QCOMPARE(contents(path), personal);
  }

  void cleanupTestCase() {
    for (auto *process : {&settings_, &colorsService_}) {
      if (process->state() != QProcess::NotRunning) {
        process->terminate();
        process->waitForFinished(3000);
      }
    }
  }
};

QTEST_GUILESS_MAIN(HyprtoolkitSyncTest)
#include "hyprtoolkit_sync_test.moc"
