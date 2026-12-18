#include "notificationd/banner_protocol.h"
#include "application/session_bus_peer.h"
#include <QDBusConnectionInterface>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFile>
#include <QRegularExpression>
#include <QTextBoundaryFinder>
#include <pango/pangocairo.h>
#include <unistd.h>

namespace {
QString cleanLine(const QString &source)
{
    QString line;
    for (const char32_t ch : source.toUcs4()) {
        if (line.size() >= 256)
            break;
        if (QChar::isSpace(ch) || QChar::category(ch) == QChar::Other_Control)
            line += u' ';
        else if (QChar::category(ch) != QChar::Other_Format && QChar::isPrint(ch))
            line += QChar::fromUcs4(ch);
    }
    return line.simplified();
}

QString fitLine(PangoLayout *layout, const QString &line, int maximum)
{
    const auto fits = [&](const QString &text) {
        const auto bytes = text.toUtf8();
        pango_layout_set_text(layout, bytes.constData(), bytes.size());
        int width = 0;
        pango_layout_get_pixel_size(layout, &width, nullptr);
        return width <= maximum;
    };
    if (fits(line))
        return line;
    QList<qsizetype> ends{0};
    QTextBoundaryFinder boundary(QTextBoundaryFinder::Grapheme, line);
    for (auto end = boundary.toNextBoundary(); end >= 0; end = boundary.toNextBoundary())
        ends.append(end);
    qsizetype low = 0;
    qsizetype high = ends.size() - 1;
    while (low < high) {
        const auto middle = (low + high + 1) / 2;
        if (fits(line.first(ends[middle]) + u'…'))
            low = middle;
        else
            high = middle - 1;
    }
    return line.first(ends[low]) + u'…';
}

QString preview(const QStringList &args)
{
    if (args.size() != 5)
        return {};
    const int width = args.at(1).toInt();
    const int fontSize = args.at(2).toInt();
    static const QRegularExpression color(QStringLiteral("^[0-9A-Fa-f]{6}$"));
    if (width <= 0 || width > 32768 || fontSize <= 0 || fontSize > 256
        || args.at(3).size() > 128 || !color.match(args.at(4)).hasMatch())
        return {};

    const auto address = qEnvironmentVariable("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS");
    const auto bus = address.isEmpty() ? QDBusConnection::sessionBus()
        : QDBusConnection::connectToBus(address, QStringLiteral("lock-notification"));
    using namespace HyprShelld::BannerProtocol;
    if (!bus.interface())
        return {};
    const auto owner = bus.interface()->serviceOwner(address.isEmpty() ? shellServer : server);
    if (!owner.isValid() || (address.isEmpty() && !HyprShelld::isSessionBusPeer(
            bus, owner.value(), "hyprshelld-notificationd.service", HYPRSHELLD_NOTIFICATIOND_PATH)))
        return {};
    auto request = QDBusMessage::createMethodCall(owner.value(), controlPath, control, lockPreview);
    request.setAutoStartService(false);
    const QDBusReply<QStringList> reply = bus.call(request, QDBus::Block, 400);
    if (!reply.isValid() || reply.value().size() != 4)
        return {};
    // The private broker and the desktop preferences may have different owners.
    // A replacement notification provider cannot grant itself lock-screen visibility.
    const auto config = QStringLiteral("org.hyprshelld.Config1");
    auto consent = QDBusMessage::createMethodCall(config, QStringLiteral("/org/hyprshelld/Config1"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    consent.setAutoStartService(false);
    consent << config << QStringLiteral("HideLockScreenNotifications");
    const QDBusReply<QDBusVariant> response = QDBusConnection::sessionBus().call(consent, QDBus::Block, 200);
    const auto preference = response.isValid() ? response.value().variant() : QVariant{};
    if (preference.metaType().id() != QMetaType::Bool || preference.toBool())
        return {};

    const auto fields = reply.value();
    const int count = fields.at(0).toInt();
    if (count <= 0 || count > 256)
        return {};

    const auto sender = cleanLine(fields.at(1));
    QString header = count == 1 ? QStringLiteral("1 notification") : QStringLiteral("%1 notifications").arg(count);
    if (!sender.isEmpty())
        header += QStringLiteral(" · ") + sender;

    auto *context = pango_font_map_create_context(pango_cairo_font_map_get_default());
    auto *layout = pango_layout_new(context);
    auto *font = pango_font_description_new();
    pango_font_description_set_family(font, args.at(3).toUtf8().constData());
    pango_font_description_set_size(font, fontSize * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    QStringList lines;
    for (const auto &line : {header, cleanLine(fields.at(2)), cleanLine(fields.at(3))}) {
        if (line.isEmpty())
            continue;
        const auto text = fitLine(layout, line, width).toHtmlEscaped().replace(u'$', QStringLiteral("&#36;"));
        lines << QStringLiteral("<span background=\"#%1\">%2</span>").arg(args.at(4), text);
    }
    pango_font_description_free(font);
    g_object_unref(layout);
    g_object_unref(context);
    return lines.join(u'\n');
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto label = preview(app.arguments());
    // An invisible, nonempty glyph replaces the last texture even on empty or failed reads.
    const auto bytes = label.isEmpty() ? QByteArray("&#160;\n") : (label + u'\n').toUtf8();
    QFile output;
    return output.open(STDOUT_FILENO, QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
}
