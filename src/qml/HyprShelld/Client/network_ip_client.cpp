#include "network_ip_client.h"
#include "network/dns_domain.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

namespace HyprShelld {
namespace {

bool address(const QString &text, bool v6)
{
    if (text.isEmpty() || text.contains(u'%')) return false;
    QHostAddress parsed;
    if (!parsed.setAddress(text)) return false;
    if (v6) return parsed.protocol() == QAbstractSocket::IPv6Protocol;
    return parsed.protocol() == QAbstractSocket::IPv4Protocol && parsed.toString() == text;
}

bool prefix(const QString &text, bool v6, bool destination = false)
{
    const auto parts = text.split(u'/');
    if (parts.size() != 2 || !address(parts[0], v6)) return false;
    bool ok;
    const int bits = parts[1].toInt(&ok);
    if (!ok || bits < (destination ? 0 : 1) || bits > (v6 ? 128 : 32) || QString::number(bits) != parts[1]) return false;
    return !destination || QHostAddress::parseSubnet(text).first == QHostAddress(parts[0]);
}

bool route(const QString &text, bool v6)
{
    const auto words = text.simplified().split(u' ');
    if (!prefix(words.front(), v6, true)) return false;
    qsizetype i = 1;
    if (i + 1 < words.size() && words[i] == u"via" && address(words[i + 1], v6)) i += 2;
    if (i + 1 < words.size() && words[i] == u"metric") {
        bool ok;
        const auto metric = words[i + 1].toUInt(&ok);
        if (!ok || QString::number(metric) != words[i + 1]) return false;
        i += 2;
    }
    return i == words.size();
}

} // namespace

NetworkIpClient::NetworkIpClient(QObject *parent)
    : NetworkIpClient(QStringLiteral(HYPRSHELLD_NM_PROFILE), QStringLiteral(HYPRSHELLD_NETWORK_PROFILE),
                      QStringLiteral("/usr/bin/pkexec"), parent)
{}

NetworkIpClient::NetworkIpClient(QString nmHelper, QString nativeHelper, QString pkexec, QObject *parent)
    : QObject(parent), nmHelper_(std::move(nmHelper)), nativeHelper_(std::move(nativeHelper)), pkexec_(std::move(pkexec))
{
    countdown_.setInterval(250);
    connect(&countdown_, &QTimer::timeout, this, &NetworkIpClient::tick);
}

void NetworkIpClient::setPhase(const QString &phase, const QString &error)
{
    phase_ = phase;
    error_ = error;
    emit changed();
}

NetworkIpClient::~NetworkIpClient()
{
    if (!running_) return;
    // A user may close Settings immediately after Keep. Let the acknowledged
    // request reach the provider, which independently owns the rollback timer.
    auto *process = running_;
    disconnect(process, nullptr, this, nullptr);
    process->setParent(QCoreApplication::instance());
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) process->deleteLater();
    });
    if (process->state() == QProcess::NotRunning) process->deleteLater();
}

int NetworkIpClient::secondsRemaining() const
{
    if (token_.isEmpty() || !trial_.isValid()) return 0;
    return qMax(0, timeout_ - int(trial_.elapsed() / 1000));
}

void NetworkIpClient::tick()
{
    if (!secondsRemaining()) {
        countdown_.stop();
        if (!running_) {
            token_.clear();
            setPhase(QStringLiteral("expired"), tr("The confirmation period ended. Reload the connection to see its current settings."));
            return;
        }
    }
    emit changed();
}

void NetworkIpClient::load(const QString &id, const QString &name)
{
    if (running_ || !token_.isEmpty()) return;
    static const QRegularExpression validName(QStringLiteral("^[^/\\s:]{1,15}$"));
    config_.clear();
    proposed_.clear();
    revision_.clear();
    description_.clear();
    scope_.clear();
    dns_.clear();
    details_.clear();
    interface_ = name;
    if ((!id.startsWith(u"iwd:") && !id.startsWith(u"nm:")) || !validName.match(name).hasMatch()
        || name == u"." || name == u".." || name.contains(QChar::Null)) {
        setPhase(QStringLiteral("error"), tr("Select a managed Wi-Fi or Ethernet interface."));
        return;
    }
    native_ = id.startsWith(u"iwd:");
    if (native_ && !QFileInfo(QStringLiteral("/usr/bin/python3")).isExecutable()) {
        setPhase(QStringLiteral("error"), tr("Install Python 3 to edit systemd-networkd profiles."));
        return;
    }
    run(QStringLiteral("inspect"));
}

QString NetworkIpClient::validate(const QVariantMap &settings) const
{
    const auto checkDomains = [](const QVariant &value) {
        const auto entries = value.toStringList();
        QSet<QString> seen;
        for (const auto &entry : entries) {
            if (!validDnsDomain(entry) || seen.contains(entry.toLower())) return false;
            seen.insert(entry.toLower());
        }
        return entries.size() <= 64;
    };
    if (!checkDomains(settings.value("linkDomains"))) return tr("Enter unique DNS domains. Prefix a routing-only domain with ~.");
    if (settings.contains("profile")) {
        const auto profile = settings.value("profile").toMap();
        const auto name = profile.value("name").toString();
        if (name.trimmed().isEmpty() || name.toUtf8().size() > 255 || name.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f-\\x9f]"))))
            return tr("Enter a profile name of up to 255 bytes without control characters.");
    }
    for (const bool v6 : {false, true}) {
        const QString family = v6 ? QStringLiteral("IPv6") : QStringLiteral("IPv4");
        const auto ip = settings.value(family.toLower()).toMap();
        const auto mode = ip.value("method").toString();
        if (mode != u"auto" && mode != u"manual" && mode != u"disabled") return tr("Choose a configuration method for %1.").arg(family);
        const auto addresses = ip.value("addresses").toStringList();
        const auto dns = ip.value("dns").toStringList();
        const auto routes = ip.value("routes").toStringList();
        const auto gateway = ip.value("gateway").toString();
        if (!checkDomains(ip.value("domains"))) return tr("Enter unique %1 DNS domains. Prefix a routing-only domain with ~.").arg(family);
        if (mode == u"disabled" && (!addresses.isEmpty() || !gateway.isEmpty() || !dns.isEmpty() || !routes.isEmpty()))
            return tr("Remove the addresses, gateway, DNS and routes for disabled %1.").arg(family);
        if (mode == u"manual" && addresses.isEmpty()) return tr("Enter at least one %1 address with a prefix.").arg(family);
        if (addresses.size() > 64 || dns.size() > 64 || routes.size() > 64) return tr("Use at most 64 entries per field.");
        for (const auto &entry : addresses)
            if (!prefix(entry, v6)) return tr("Enter a valid %1 address and prefix length.").arg(family);
        if (!gateway.isEmpty() && !address(gateway, v6)) return tr("Enter a valid %1 gateway.").arg(family);
        for (const auto &entry : dns)
            if (!address(entry, v6)) return tr("Enter a valid %1 DNS server address.").arg(family);
        for (const auto &entry : routes)
            if (!route(entry, v6)) return tr("Check the %1 route destination, gateway and metric.").arg(family);
    }
    return {};
}

void NetworkIpClient::apply(const QVariantMap &settings)
{
    if (phase_ != u"ready" || running_) return;
    const auto message = validate(settings);
    if (!message.isEmpty()) { setPhase(phase_, message); return; }
    proposed_ = settings;
    run(QStringLiteral("apply"));
}

void NetworkIpClient::keep()
{
    if (phase_ == u"pending" && !running_ && secondsRemaining()) run(QStringLiteral("keep"));
}

void NetworkIpClient::revert()
{
    if (phase_ == u"pending" && !running_ && secondsRemaining()) run(QStringLiteral("revert"));
}

void NetworkIpClient::run(const QString &verb)
{
    auto *process = new QProcess(this);
    running_ = process;
    const bool inspect = verb == u"inspect";
    const bool authorize = !inspect;
    const QString helper = native_ ? nativeHelper_ : nmHelper_;
    process->setProgram(authorize ? pkexec_ : helper);
    process->setArguments(authorize ? QStringList{helper, verb} : QStringList{verb});
    QJsonObject request{{"interface", interface_}};
    if (!inspect) {
        request["revision"] = revision_;
        request["config"] = QJsonObject::fromVariantMap(proposed_);
        if (!token_.isEmpty()) request["token"] = token_;
    }
    connect(process, &QProcess::started, process, [process, request] {
        process->write(QJsonDocument(request).toJson(QJsonDocument::Compact));
        process->closeWriteChannel();
    });
    auto stopped = [this, process, verb, authorize](bool normal) {
        if (running_ != process) return;
        running_ = nullptr;
        const auto output = process->readAllStandardOutput();
        auto reply = normal && output.size() <= 131072 ? QJsonDocument::fromJson(output).object().toVariantMap() : QVariantMap{};
        if (normal && reply.isEmpty() && authorize && process->exitCode() == 126)
            reply.insert("error", tr("Authorization was cancelled."));
        process->deleteLater();
        finish(verb, reply);
    };
    connect(process, &QProcess::finished, this, [stopped](int, QProcess::ExitStatus status) { stopped(status == QProcess::NormalExit); });
    connect(process, &QProcess::errorOccurred, this, [stopped](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) stopped(false);
    });
    // Commands run off the GUI thread; both providers own their expiry independently.
    QTimer::singleShot(inspect ? 20000 : 150000, process, [process] {
        if (process->state() != QProcess::NotRunning) process->kill();
    });
    const auto phase = inspect ? "loading" : verb == u"apply" ? "applying" : verb == u"keep" ? "keeping" : "reverting";
    setPhase(QString::fromLatin1(phase));
    process->start();
}

void NetworkIpClient::finish(const QString &verb, const QVariantMap &reply)
{
    if (!reply.value("ok").toBool()) {
        const QString message = reply.value("error", tr("The network service could not complete the request. Check authorization and reload the connection.")).toString();
        if (!token_.isEmpty() && secondsRemaining()) setPhase(QStringLiteral("pending"), message);
        else { token_.clear(); setPhase(QStringLiteral("error"), message); }
        return;
    }
    if (verb == u"inspect") {
        config_ = reply.value("config").toMap();
        revision_ = reply.value("revision").toString();
        description_ = reply.value("description").toString();
        scope_ = reply.value("scope").toString();
        dns_ = reply.value("effectiveDns").toStringList();
        details_ = reply.value("details").toMap();
        if (revision_.isEmpty() || config_.isEmpty()) { setPhase(QStringLiteral("error"), tr("The profile could not be read.")); return; }
        setPhase(QStringLiteral("ready"));
    } else if (verb == u"apply") {
        token_ = reply.value("token").toString();
        const int timeout = reply.value("timeout").toInt();
        if (token_.isEmpty() || timeout < 1 || timeout > 300) {
            token_.clear();
            setPhase(QStringLiteral("error"), tr("The service did not confirm the trial. Reload the connection after it expires."));
            return;
        }
        timeout_ = timeout;
        trial_.start();
        countdown_.start();
        setPhase(QStringLiteral("pending"));
    } else {
        token_.clear();
        countdown_.stop();
        if (verb == u"keep") config_ = proposed_;
        setPhase(verb == u"keep" ? QStringLiteral("kept") : QStringLiteral("reverted"));
    }
}

} // namespace HyprShelld
