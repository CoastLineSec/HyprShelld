#include "hyprtoolkit_file.h"

#include "config/config_values.h"
#include "config/lock_login_config.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryFile>

#include <hyprgraphics/color/Color.hpp>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr qsizetype limit = 256 * 1024;
const QByteArray beginMarker = "\n# HyprShelld theme begin ";
const QByteArray endMarker = "# HyprShelld theme end\n";
const QString conflict = QStringLiteral("The HyprShelld section in hyprtoolkit.conf was edited. Restore it or remove the section manually, then refresh.");
const QString changed = QStringLiteral("The theme or file changed. Review the preview and try again.");
const QString unavailable = QStringLiteral("Cannot safely edit hyprtoolkit.conf. Check permissions, links and file size, then refresh.");

QByteArray digest(const QByteArray &bytes) {
  return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

// Hyprtoolkit 0.8 chooses the button label from these two roles using
// OKLab lightness. Evaluate the same quantized RGB the toolkit receives.
Colors::Rgba buttonLabel(const Colors::Rgba &accent, const Colors::Rgba &background) {
  using Color = Hyprgraphics::CColor;
  const Color color(Color::SSRGB{accent.red, accent.green, accent.blue});
  return color.asOkLab().l > 0.5 ? background : Colors::Rgba{1, 1, 1, 1};
}

Colors::Rgba rounded(const Colors::Rgba &color) {
  return *Colors::parseHex(Colors::hex(color));
}

struct Document {
  QByteArray bytes;
  QByteArray prefix;
  QByteArray suffix;
  bool exists = false;
  bool enabled = false;
  bool created = false;
  QString error;

  QString token(const QString &theme) const {
    return QString::fromLatin1(digest((exists ? "file:" : "absent:") + digest(bytes) + theme.toUtf8()));
  }

  QByteArray render(const QString &theme) const {
    const QByteArray origin = created ? "new" : "keep";
    const auto body = theme.toUtf8();
    return prefix + beginMarker + origin + ' ' + digest(origin + body) + '\n' + body + endMarker + suffix;
  }
};

Document readFile(const QString &path) {
  Document doc;
  doc.error = unavailable;
  const QFileInfo parent(QFileInfo(path).absolutePath());
  if (parent.isSymLink() || (parent.exists() && !parent.isDir()))
    return doc;
  const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) {
    if (errno == ENOENT) {
      doc.created = true;
      doc.error.clear();
    }
    return doc;
  }
  QFile file;
  if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
    ::close(fd);
    return doc;
  }
  struct stat st {};
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1 ||
      st.st_uid != ::geteuid() || !(st.st_mode & S_IWUSR) || st.st_size > limit)
    return doc;
  doc.exists = true;
  doc.bytes = file.read(limit + 1);
  if (file.error() != QFileDevice::NoError || doc.bytes.size() != st.st_size ||
      doc.bytes.contains('\0') || !doc.bytes.isValidUtf8())
    return doc;

  const auto &bytes = doc.bytes;
  const auto start = bytes.indexOf(beginMarker);
  if (!bytes.contains("# HyprShelld theme begin") && !bytes.contains("# HyprShelld theme end")) {
    doc.prefix = bytes;
    doc.error.clear();
    return doc;
  }
  doc.error = conflict;
  if (start < 0 || bytes.count("# HyprShelld theme begin") != 1 ||
      bytes.count("# HyprShelld theme end") != 1)
    return doc;
  const auto header = start + beginMarker.size();
  const auto lineEnd = bytes.indexOf('\n', header);
  const auto end = bytes.indexOf(endMarker);
  if (lineEnd < 0 || end <= lineEnd)
    return doc;
  const auto parts = bytes.mid(header, lineEnd - header).split(' ');
  const auto body = bytes.mid(lineEnd + 1, end - lineEnd - 1);
  if (parts.size() != 2 || (parts[0] != "new" && parts[0] != "keep") ||
      digest(parts[0] + body) != parts[1])
    return doc;
  doc.enabled = true;
  doc.created = parts[0] == "new";
  doc.prefix = bytes.left(start);
  doc.suffix = bytes.mid(end + endMarker.size());
  doc.error.clear();
  return doc;
}
} // namespace

QString hyprtoolkitTheme(const Colors::Palette &palette, const QString &style,
                         const QString &font, const QString &icons) {
  if (!ConfigValues::isValidControlStyle(style) || !isValidSharedTypographyName(font) ||
      !isValidSharedTypographyName(icons))
    return {};
  // Only controls use these radii. Hyprland clips the outside of the Polkit
  // window with the same rounding and rounding_power as any other window.
  const auto [large, small] = style == "fluid" ? std::pair{18, 15}
      : style == "structured" ? std::pair{8, 5}
      : style == "precise" ? std::pair{5, 4} : std::pair{12, 9};
  const auto canvas = rounded(Colors::composite(palette.value("canvas"), {1, 1, 1, 1}));
  auto base = rounded(Colors::composite(palette.value("card"), canvas));
  // The toolkit has one text role for both the dialog and its fields. When
  // custom surfaces have opposing contrast, keep the window text readable.
  auto text = rounded(Colors::composite(palette.value("onBackground"), canvas));
  if (Colors::contrastRatio(text, canvas) < 4.5 || Colors::contrastRatio(text, base) < 4.5) {
    const auto fieldText = rounded(Colors::composite(palette.value("onSurface"), base));
    if (Colors::contrastRatio(fieldText, canvas) >= 4.5 && Colors::contrastRatio(fieldText, base) >= 4.5)
      text = fieldText;
    else if (Colors::contrastRatio(text, canvas) < 4.5)
      text = Colors::contrastForeground(canvas);
    if (Colors::contrastRatio(text, base) < 4.5)
      base = canvas;
  }
  const auto foreground = [&](const QString &role) {
    return rounded(Colors::composite(palette.value(role), base));
  };
  QString result;
  const auto add = [&](const QString &key, const Colors::Rgba &color) {
    result += key + " = rgb(" + Colors::hex(color).mid(1) + ")\n";
  };
  add("background", canvas);
  add("base", base);
  const auto floating = foreground("floating");
  add("alternate_base", Colors::contrastRatio(text, floating) >= 4.5 ? floating : base);
  add("text", text);
  add("bright_text", {1, 1, 1, 1});
  const auto link = foreground("accentText");
  add("link_text", Colors::contrastRatio(link, base) >= 4.5 &&
                   Colors::contrastRatio(link, canvas) >= 4.5 ? link : text);
  const auto button = [&](const Colors::Rgba &accent) {
    const auto original = Colors::toHsl(accent);
    const auto target = Colors::contrastForeground(canvas);
    for (int step = 0; step <= 100; ++step) {
      auto hsl = original;
      hsl.lightness += (target.red - hsl.lightness) * step / 100.0;
      const auto color = rounded(Colors::fromHsl(hsl));
      if (Colors::contrastRatio(color, buttonLabel(color, canvas)) >= 4.5)
        return color;
    }
    return target;
  };
  add("accent", button(foreground("primary")));
  add("accent_secondary", button(foreground("companion")));
  result += "rounding_large = " + QString::number(large) + "\nrounding_small = " + QString::number(small) + '\n';
  if (!font.isEmpty()) result += "font_family = " + font + '\n';
  if (!icons.isEmpty()) result += "icon_theme = " + icons + '\n';
  return result;
}

HyprtoolkitFile::HyprtoolkitFile(QString path) : path_(std::move(path)) {}

QVariantMap HyprtoolkitFile::status(const QString &theme) const {
  const auto doc = readFile(path_);
  const auto color = [&](const QString &key) {
    const auto rgb = theme.section(key + " = rgb(", 1, 1).left(6);
    return Colors::parseHex("#" + rgb).value_or(Colors::Rgba{});
  };
  return {{"enabled", doc.enabled}, {"error", doc.error}, {"preview", theme},
          {"personal", doc.exists && doc.error.isEmpty() &&
                       (!doc.created || !doc.prefix.isEmpty() || !doc.suffix.isEmpty())},
          {"buttonText", Colors::hex(buttonLabel(color("accent"), color("background")))},
          {"token", doc.error.isEmpty() ? doc.token(theme) : QString{}},
          {"current", doc.enabled && !theme.isEmpty() && doc.render(theme) == doc.bytes}};
}

QString HyprtoolkitFile::setEnabled(bool enabled, const QString &theme, const QString &token) const {
  const auto doc = readFile(path_);
  if (!doc.error.isEmpty()) return doc.error;
  if (token != doc.token(theme)) return changed;
  if (enabled && theme.isEmpty()) return QStringLiteral("Wait for the saved shell colors and try again.");
  if (!enabled && !doc.enabled) return {};
  const auto output = enabled ? doc.render(theme) : doc.prefix + doc.suffix;
  if (output == doc.bytes) return {};
  if (output.size() > limit || !QDir().mkpath(QFileInfo(path_).absolutePath()))
    return unavailable;
  if (!doc.exists) {
    // A different settings tool might create the file during first login.
    // Publish a complete, private file without replacing a competing writer.
    QTemporaryFile first(path_ + ".XXXXXX");
    if (!first.open() || first.write(output) != output.size() || !first.flush())
      return unavailable;
    if (!first.rename(path_)) return QFileInfo::exists(path_) ? changed : unavailable;
    first.setAutoRemove(false);
    return {};
  }
  const auto unchanged = [&] {
    const auto latest = readFile(path_);
    return latest.error.isEmpty() && latest.exists == doc.exists && latest.bytes == doc.bytes;
  };
  if (!enabled && doc.created && output.isEmpty()) {
    if (!unchanged()) return changed;
    return QFile::remove(path_) ? QString{} : unavailable;
  }
  QSaveFile file(path_);
  file.setDirectWriteFallback(false);
  if (!file.open(QIODevice::WriteOnly) || file.write(output) != output.size()) return unavailable;
  if (!unchanged()) return changed;
  return file.commit() ? QString{} : unavailable;
}

QString HyprtoolkitFile::synchronize(const QString &theme) const {
  if (theme.isEmpty()) return {};
  const auto doc = readFile(path_);
  if (!doc.error.isEmpty() || (doc.exists && !doc.enabled) || doc.render(theme) == doc.bytes)
    return doc.error;
  return setEnabled(true, theme, doc.token(theme));
}

} // namespace HyprShelld
