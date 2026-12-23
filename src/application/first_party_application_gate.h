#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QVariantMap>

#include <span>

namespace HyprShelld {

inline constexpr auto calendardId = "io.github.coastlinesec.hyprshelld.calendard";
inline constexpr auto calendardBus = "org.hyprshelld.Calendard1";
inline constexpr auto calendardPath = "/org/hyprshelld/Calendard1";
inline constexpr auto emaildId = "io.github.coastlinesec.hyprshelld.emaild";
inline constexpr auto emaildBus = "org.hyprshelld.EmailApp1";
inline constexpr auto emaildPath = "/org/hyprshelld/EmailApp1";
inline constexpr auto contactsdId = "io.github.coastlinesec.hyprshelld.contactsd";
inline constexpr auto contactsdBus = "org.hyprshelld.ContactsApp1";
inline constexpr auto contactsdPath = "/org/hyprshelld/ContactsApp1";
inline constexpr auto filesId = "io.github.coastlinesec.hyprshelld.files";
inline constexpr auto filesEngineBus = "org.hyprshelld.Files1";
inline constexpr auto filesEnginePath = "/org/hyprshelld/Files1";
inline constexpr auto filesBus = "org.hyprshelld.FilesApp1";
inline constexpr auto filesPath = "/org/hyprshelld/FilesApp1";

inline constexpr auto notepaddId = "io.github.coastlinesec.hyprshelld.notepadd";
inline constexpr auto notepaddBus = "org.hyprshelld.Notepadd1";
inline constexpr auto notepaddPath = "/org/hyprshelld/Notepadd1";

inline constexpr auto weatherdId = "io.github.coastlinesec.hyprshelld.weatherd";
inline constexpr auto weatherdBus = "org.hyprshelld.WeatherApp1";
inline constexpr auto weatherdPath = "/org/hyprshelld/WeatherApp1";

inline constexpr auto clockdId = "io.github.coastlinesec.hyprshelld.clockd";
inline constexpr auto clockdBus = "org.hyprshelld.ClockApp1";
inline constexpr auto clockdPath = "/org/hyprshelld/ClockApp1";

inline constexpr auto calculatordId = "io.github.coastlinesec.hyprshelld.calculatord";
inline constexpr auto calculatordBus = "org.hyprshelld.CalculatorApp1";
inline constexpr auto calculatordPath = "/org/hyprshelld/CalculatorApp1";

enum class FirstPartyApplication {
    Calendard,
    Emaild,
    Contactsd,
    Files,
    Notepadd,
    Weather,
    Clock,
    Calculatord,
};

enum class FirstPartyDisableProtocol {
    ApplicationBooleanV1,
    EmailEngineRetainedWorkV1,
};

struct FirstPartyApplicationEndpoint final {
    const char *bus;
    const char *path;
    const char *interfaceName;
    const char *displayName;
    FirstPartyDisableProtocol disableProtocol;
};

struct FirstPartyApplicationDescriptor final {
    FirstPartyApplication application;
    const char *componentId;
    const char *displayName;
    const char *entrypoint;
    const char *systemdUnit;
    const char *bus;
    const char *path;
    const char *desktopId;
};

[[nodiscard]] const FirstPartyApplicationDescriptor &firstPartyApplicationDescriptor(
    FirstPartyApplication application);
[[nodiscard]] std::span<const FirstPartyApplication> firstPartyApplications();
[[nodiscard]] std::span<const FirstPartyApplicationEndpoint>
firstPartyApplicationDisableEndpoints(FirstPartyApplication application);

struct ApplicationAvailability {
    bool available = false;
    bool enabled = false;
    quint64 revision = 0;
    QString error;
    QString packageDigest;
    QVariantMap settings;
};

// Closed first-party entry points only. No author-controlled command is executed.
ApplicationAvailability decodeApplicationAvailability(FirstPartyApplication application,
    const QVariantMap &properties, const QDBusMessage &snapshot, const QDBusMessage &component);
ApplicationAvailability readApplicationAvailability(FirstPartyApplication application,
    const QDBusConnection &connection);
bool launchFirstPartyApplication(FirstPartyApplication application,
    const QDBusConnection &connection, QString &error);

// Compatibility wrappers retained for Calendard callers.
ApplicationAvailability decodeCalendardAvailability(const QVariantMap &properties,
    const QDBusMessage &snapshot, const QDBusMessage &component);
ApplicationAvailability readCalendardAvailability(const QDBusConnection &connection);
bool launchCalendard(const QDBusConnection &connection, QString &error);
bool isCalendardDate(const QString &date);
// May wait for the user unit to acquire its bus name. Call outside the UI thread.
bool launchCalendardDate(const QDBusConnection &connection, const QString &date, QString &error);

// Nonblocking projection for GUI/catalog consumers. Invalidate immediately on
// authority changes; authorize launches using a fresh read, never this cache.
class ApplicationAvailabilityObserver final : public QObject {
    Q_OBJECT
public:
    explicit ApplicationAvailabilityObserver(QDBusConnection connection, QObject *parent = nullptr);
    ApplicationAvailabilityObserver(FirstPartyApplication application,
        QDBusConnection connection, QObject *parent = nullptr);
    [[nodiscard]] FirstPartyApplication application() const { return application_; }
    const ApplicationAvailability &state() const { return state_; }
    void start();
public slots:
    void refresh();
signals:
    void changed();
private:
    void publish(ApplicationAvailability state);
    FirstPartyApplication application_ = FirstPartyApplication::Calendard;
    QDBusConnection connection_;
    ApplicationAvailability state_;
    quint64 generation_ = 0;
    bool started_ = false;
};
}
