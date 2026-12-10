#include "system_time_locale.h"

#include "config/time_preferences.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QFutureWatcher>
#include <QProcess>
#include <QRegularExpression>
#include <QTimeZone>
#include <QtConcurrentRun>

#include <algorithm>
#include <ctime>
#include <locale.h>
#include <optional>
#include <utility>

namespace HyprShelld {
namespace {

const QString service = QStringLiteral("org.freedesktop.locale1");
const QString path = QStringLiteral("/org/freedesktop/locale1");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

QString canonical(const QString &name)
{
    // glibc lists e.g. en_US.utf8 while localed commonly stores en_US.UTF-8.
    static const QRegularExpression pattern(QStringLiteral(R"(\A(C|[a-z]{2,3}_[A-Z]{2})\.(?i:utf-?8)\z)"));
    const auto match = pattern.match(name);
    if (!match.hasMatch() || !TimePreferences::isValidLocale(match.captured(1))) return {};
    return match.captured(1) + QStringLiteral(".UTF-8");
}

QString example(const QString &name, const QLocale &region)
{
    // Use libc's actual date and clock patterns without changing the process locale.
    const QDate date(2028, 9, 23);
    const QTime time(16, 5, 0);
    if (auto locale = newlocale(LC_TIME_MASK, name.toLatin1().constData(), nullptr)) {
        const auto seconds = static_cast<time_t>(QDateTime(date, time, QTimeZone::utc()).toSecsSinceEpoch());
        std::tm sample{};
        gmtime_r(&seconds, &sample);
        char buffer[512];
        const auto size = strftime_l(buffer, sizeof(buffer), "%x  ·  %X", &sample, locale);
        freelocale(locale);
        if (size) return QString::fromUtf8(buffer, size);
    }
    return region.toString(date, QLocale::ShortFormat) + QStringLiteral("  ·  ")
        + region.toString(time, QLocale::ShortFormat);
}

QVariantList installedChoices(const QString &program)
{
    QProcess process;
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process.setProcessEnvironment(environment);
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, {QStringLiteral("-a")}, QIODevice::ReadOnly);
    if (!process.waitForFinished(3000)) {
        process.kill();
        process.waitForFinished();
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() || process.bytesAvailable() > 1024 * 1024)
        return {};

    QVariantList result;
    QSet<QString> seen;
    for (const auto &line : process.readAllStandardOutput().split('\n')) {
        const auto name = canonical(QString::fromLatin1(line));
        if (name.isEmpty() || seen.contains(name)) continue;
        seen.insert(name);
        const QLocale locale(name.section(u'.', 0, 0));
        const bool neutral = locale.language() == QLocale::C;
        const auto label = neutral ? SystemTimeLocale::tr("Standard · %1").arg(name)
            : QStringLiteral("%1 (%2) · %3").arg(locale.nativeLanguageName(), locale.nativeTerritoryName(), name);
        result.append(QVariantMap{{"value", name}, {"label", label}, {"example", example(name, locale)},
                                  {"region", neutral ? QStringLiteral("C") : locale.bcp47Name()}});
    }
    return result;
}

bool contains(const QVariantList &choices, const QString &value)
{
    return std::any_of(choices.cbegin(), choices.cend(), [&value](const QVariant &item) {
        return item.toMap().value("value").toString() == value;
    });
}

using LocaleState = QMap<QString, QString>;

std::optional<LocaleState> parseState(const QVariant &value)
{
    if (value.metaType().id() != QMetaType::QStringList) return std::nullopt;
    static const QRegularExpression assignment(QStringLiteral(R"(\A(LANG|LANGUAGE|LC_[A-Z_]+)=([A-Za-z0-9_.@:+-]+)\z)"));
    LocaleState state;
    for (const auto &entry : value.toStringList()) {
        const auto match = assignment.match(entry);
        if (!match.hasMatch() || state.contains(match.captured(1))) return std::nullopt;
        state.insert(match.captured(1), match.captured(2));
    }
    return state;
}

QString unconfirmed()
{
    return SystemTimeLocale::tr("Couldn’t confirm the system format. Refresh and check the current default before trying again.");
}

} // namespace

SystemTimeLocale::SystemTimeLocale(QObject *parent)
    : SystemTimeLocale(QDBusConnection::systemBus(), QStringLiteral("/usr/bin/locale"), parent)
{
}

SystemTimeLocale::SystemTimeLocale(QDBusConnection bus, QString localeProgram, QObject *parent)
    : QObject(parent), bus_(std::move(bus)), localeProgram_(std::move(localeProgram))
{
    bus_.connect(service, path, properties, QStringLiteral("PropertiesChanged"), this,
                 SLOT(systemChanged(QString,QVariantMap,QStringList)));
}

void SystemTimeLocale::setActive(bool active)
{
    if (active_ == active) return;
    active_ = active;
    // A dispatched system request can outlive the page. Always finish its readback.
    if (phase_ != Phase::Writing && phase_ != Phase::Verifying) {
        ++generation_;
        phase_ = Phase::Idle;
        ready_ = false;
        state_.clear();
        choices_.clear();
        error_.clear();
        if (active_) {
            refresh();
            return;
        }
    }
    emit changed();
}

bool SystemTimeLocale::isCurrent(const QString &value) const
{
    return !value.isEmpty() && canonical(currentLocale()) == value;
}

void SystemTimeLocale::systemChanged(const QString &interface, const QVariantMap &values, const QStringList &invalidated)
{
    if (!active_ || interface != service || (!values.contains("Locale") && !invalidated.contains("Locale"))) return;
    if (!busy()) refresh();
    else if (phase_ != Phase::Writing) invalidated_ = true;
}

void SystemTimeLocale::refresh()
{
    if (active_ && !busy()) load(Phase::Loading);
}

void SystemTimeLocale::apply(const QString &value)
{
    if (!ready() || busy() || isCurrent(value) || !contains(choices_, value)) return;
    target_ = value;
    load(Phase::Checking);
}

void SystemTimeLocale::load(Phase phase)
{
    phase_ = phase;
    invalidated_ = false;
    error_.clear();
    const auto generation = ++generation_;
    auto *watcher = new QFutureWatcher<QVariantList>(this);
    connect(watcher, &QFutureWatcher<QVariantList>::finished, this, [this, watcher, generation] {
        watcher->deleteLater();
        if (generation != generation_) return;
        choices_ = watcher->result();
        if (choices_.isEmpty()) {
            ready_ = false;
            state_.clear();
            finish(tr("No supported installed formats were found. Check the installed UTF-8 locales and refresh."));
            return;
        }
        read();
    });
    watcher->setFuture(QtConcurrent::run(installedChoices, localeProgram_));
    emit changed();
}

void SystemTimeLocale::read()
{
    const auto generation = generation_;
    auto message = QDBusMessage::createMethodCall(service, path, properties, QStringLiteral("Get"));
    message << service << QStringLiteral("Locale");
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(message, 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
        const QDBusPendingReply<QDBusVariant> reply = *call;
        call->deleteLater();
        if (generation != generation_) return;
        const auto observed = reply.isError() ? std::nullopt : parseState(reply.value().variant());
        if (!observed) {
            ready_ = false;
            state_.clear();
            finish(phase_ == Phase::Verifying ? unconfirmed()
                : tr("Couldn’t read the system’s regional settings. Check the locale service and refresh."));
            return;
        }
        // A property signal may arrive between the request and its reply,
        // including a notification for our own change. Confirm the newest state.
        if (phase_ != Phase::Checking && std::exchange(invalidated_, false)) {
            read();
            return;
        }
        ready_ = true;
        auto previous = std::exchange(state_, *observed);
        if (phase_ == Phase::Checking) {
            if (invalidated_ || previous != state_ || !contains(choices_, target_)) {
                finish(tr("The regional settings or installed formats changed. Review the selection and try again."));
                return;
            }
            write();
            return;
        }
        if (phase_ == Phase::Verifying) {
            // localed can omit LC_TIME when the selected value equals LANG.
            previous.remove("LC_TIME");
            auto others = state_;
            others.remove("LC_TIME");
            if (!error_.isEmpty()) finish(error_);
            else if (previous != others || !isCurrent(target_)) finish(unconfirmed());
            else {
                finish();
                emit applied();
            }
            return;
        }
        finish();
    });
}

void SystemTimeLocale::write()
{
    phase_ = Phase::Writing;
    // Only submit LC_TIME. Replaying LANG could change LANGUAGE or overwrite
    // unrelated edits made by another client while authorization is pending.
    const auto lang = state_.value("LANG");
    const auto value = canonical(lang) == target_ ? lang : target_;
    auto message = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("SetLocale"));
    message.setInteractiveAuthorizationAllowed(true);
    message << QStringList{QStringLiteral("LC_TIME=") + value} << true;
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(message, 120000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call] {
        const QDBusPendingReply<> reply = *call;
        call->deleteLater();
        if (reply.isError()) {
            const auto error = reply.error();
            if (error.type() == QDBusError::AccessDenied || error.name().endsWith(".InteractiveAuthorizationRequired"))
                error_ = tr("The system format change wasn’t authorized. Check your desktop authentication agent and try again.");
            else if (error.type() == QDBusError::InvalidArgs)
                error_ = tr("The system rejected this format. Refresh the installed formats and try again.");
            else
                error_ = unconfirmed();
        }
        phase_ = Phase::Verifying;
        read();
    });
}

void SystemTimeLocale::finish(const QString &error)
{
    phase_ = Phase::Idle;
    target_.clear();
    error_ = error;
    emit changed();
}

} // namespace HyprShelld
