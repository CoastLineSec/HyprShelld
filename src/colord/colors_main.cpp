#include "color/color_core.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QJsonDocument>

namespace {
int write(const QByteArray &bytes) {
    QFile output;
    return output.open(stdout, QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
}
int error(const QString &message) {
    QFile output; output.open(stderr, QIODevice::WriteOnly); output.write((message + '\n').toUtf8()); return 1;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("hyprshelld-colors"));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Print the current color snapshot or generate paired palette JSON without changing preferences."));
    parser.addHelpOption();
    parser.addOption({"seed", "Generate from an exact opaque #RRGGBB primary color.", "color"});
    parser.addOption({"preset", "Generate from a named color preset (hsd, blue, purple, pink, red, orange, yellow, green, monochrome).", "id"});
    parser.addOption({"mode", "Select the current alias for generated output: light or dark.", "mode", "dark"});
    parser.process(app);
    if (!parser.positionalArguments().isEmpty() || (parser.isSet("seed") && parser.isSet("preset"))
        || parser.values("seed").size() > 1 || parser.values("preset").size() > 1
        || parser.values("mode").size() > 1) return error("Choose one seed or preset, with no positional arguments.");
    const auto mode = parser.value("mode");
    if (mode != "light" && mode != "dark") return error("Mode must be light or dark.");
    if (parser.isSet("seed") || parser.isSet("preset")) {
        using namespace HyprShelld::Colors;
        std::optional<Rgba> seed;
        if (parser.isSet("seed")) {
            seed = parseHex(parser.value("seed"));
            if (!seed) return error("A seed must be #RRGGBB.");
        }
        const auto preset = parser.value("preset");
        if (parser.isSet("preset") && !isPreset(preset)) return error("Unknown color preset.");
        QString message;
        const auto light = generate(Mode::Light, preset, seed, {}, {}, &message);
        const auto dark = generate(Mode::Dark, preset, seed, {}, {}, &message);
        if (!light || !dark) return error(message);
        return write(QJsonDocument(exportData({*light, *dark}, mode == "light" ? Mode::Light : Mode::Dark)).toJson());
    }
    if (parser.isSet("mode")) return error("Mode applies only to generated seed or preset output.");
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return error("The session bus is unavailable.");
    auto call = QDBusMessage::createMethodCall("org.hyprshelld.Color1", "/org/hyprshelld/Color1", "org.hyprshelld.Color1", "GetSnapshot");
    auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(call, 3000), &app);
    QObject::connect(pending, &QDBusPendingCallWatcher::finished, &app, [&app](QDBusPendingCallWatcher *watcher) {
        const QDBusPendingReply<QString> reply = *watcher;
        app.exit(reply.isError() ? error("The color service is unavailable.") : write(reply.value().toUtf8() + '\n'));
        watcher->deleteLater();
    });
    return app.exec();
}
