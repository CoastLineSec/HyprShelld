#include "network_sharing_client.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {

NetworkSharingClient::NetworkSharingClient(QObject* parent)
    : QObject(parent)
{
    refreshTimer_.setInterval(4000);
    connect(&refreshTimer_, &QTimer::timeout, this, &NetworkSharingClient::refresh);
}

NetworkSharingClient::~NetworkSharingClient()
{
    if (!process_)
        return;
    // An explicitly requested mutation can complete after its popout is closed.
    disconnect(process_, nullptr, this, nullptr);
    if (!writing_)
        process_->kill();
    process_->setParent(QCoreApplication::instance());
    connect(process_, &QProcess::finished, process_, &QObject::deleteLater);
    connect(process_, &QProcess::errorOccurred, process_, [p = process_](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            p->deleteLater();
    });
}

void NetworkSharingClient::setActive(bool enabled)
{
    if (active_ == enabled)
        return;
    active_ = enabled;
    if (enabled) {
        refreshTimer_.start();
        refresh();
    } else
        refreshTimer_.stop();
    emit changed();
}

void NetworkSharingClient::refresh()
{
    if (active_ && !process_)
        run("inspect", { }, false);
}

void NetworkSharingClient::startHotspot(
    const QVariantMap& adapter, const QString& up, const QString& ssid, const QString& password)
{
    run("start",
        { { "interface", adapter.value("name") }, { "index", adapter.value("index") },
            { "provider", adapter.value("provider") }, { "uplink", up }, { "ssid", ssid },
            { "password", password } },
        true);
}
void NetworkSharingClient::stopHotspot(const QString& id)
{
    run("stop", { { "id", id } }, true);
}
void NetworkSharingClient::tunnelAction(const QString& id, const QString& verb)
{
    if (verb == "up" || verb == "down" || verb == "forget")
        run(verb, { { "id", id } }, id.startsWith("native:"));
}

void NetworkSharingClient::importWireGuard(const QString& provider, const QString& name, const QUrl& file)
{
    if (!active_ || writing_)
        return;
    QFile input;
    const int fd = file.isLocalFile()
        ? ::open(QFile::encodeName(file.toLocalFile()).constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK)
        : -1;
    struct stat st { };
    if (fd < 0 || ::fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > 65536
        || !input.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        if (fd >= 0)
            ::close(fd);
        inspectError_ = false;
        error_ = tr("Choose a local WireGuard file up to 64 KiB.");
        emit changed();
        return;
    }
    const auto bytes = input.read(65537);
    if (input.error() != QFileDevice::NoError || bytes.size() > 65536) {
        inspectError_ = false;
        error_ = tr("Could not read the local WireGuard configuration.");
        emit changed();
        return;
    }
    run("import", { { "provider", provider }, { "name", name }, { "config", QString::fromUtf8(bytes) } },
        provider == "native");
}

void NetworkSharingClient::run(const QString& verb, const QVariantMap& input, bool auth)
{
    if (!active_ || writing_)
        return;
    if (process_) {
        if (verb == "inspect")
            return;
        // Supersede a read-only refresh; its late completion cannot publish stale state.
        process_->kill();
    }
    auto* p = new QProcess(this);
    process_ = p;
    writing_ = verb != "inspect";
    if (writing_) {
        error_.clear();
        inspectError_ = false;
    }
    constexpr auto helper = HYPRSHELLD_NETWORK_SHARING;
    p->setProgram(auth ? QStringLiteral("/usr/bin/pkexec") : QString::fromUtf8(helper));
    p->setArguments(auth ? QStringList { QString::fromUtf8(helper), verb } : QStringList { verb });
    connect(
        p, &QProcess::started, p,
        [p, payload = QJsonDocument(QJsonObject::fromVariantMap(input)).toJson(QJsonDocument::Compact)] {
            p->write(payload);
            p->closeWriteChannel();
        },
        Qt::SingleShotConnection);
    auto finish = [this, p, verb](bool normal) {
        if (process_ != p) {
            p->deleteLater();
            return;
        }
        process_ = nullptr;
        writing_ = false;
        auto data = normal ? QJsonDocument::fromJson(p->readAllStandardOutput()).object() : QJsonObject { };
        if (!data.value("ok").toBool()) {
            error_ = data.value("error").toString(p->exitCode() == 126
                    ? tr("Authorization was cancelled.")
                    : tr("The network service could not complete the request."));
            inspectError_ = verb == "inspect";
            if (inspectError_)
                snapshot_.clear();
        } else if (verb == "inspect") {
            snapshot_ = data.toVariantMap();
            if (inspectError_) {
                error_.clear();
                inspectError_ = false;
            }
        } else {
            emit completed();
        }
        p->deleteLater();
        emit changed();
        if (verb != "inspect" && active_)
            refresh();
    };
    connect(p, &QProcess::finished, this,
        [finish](int, QProcess::ExitStatus s) { finish(s == QProcess::NormalExit); });
    connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            finish(false);
    });
    QTimer::singleShot(verb == "inspect" ? 22000 : 165000, p, [p] {
        if (p->state() != QProcess::NotRunning)
            p->kill();
    });
    p->start();
    emit changed();
}

}
