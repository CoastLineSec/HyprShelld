#include "application/first_party_application_lifecycle.h"

#include "calculation.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>

namespace HyprShelld {

constexpr auto calculatorApp = FirstPartyApplication::Calculatord;

class CalculatorWindow final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.CalculatorApp1")
public:
    explicit CalculatorWindow(ApplicationAvailabilityObserver *gate)
        : FirstPartyApplicationLifecycle(calculatorApp, gate) {}
};

static int openCalculator(int argc, char **argv)
{
    if (argc != 1) {
        QTextStream(stdout) << "Usage: hyprshelld-calculatord\n";
        return argc == 2 && QByteArrayView(argv[1]) == "--help" ? 0 : 2;
    }
    QCoreApplication application(argc, argv);
    QString error;
    if (!launchFirstPartyApplication(calculatorApp, QDBusConnection::sessionBus(), error)) {
        QTextStream(stderr) << error << Qt::endl;
        return 1;
    }
    return 0;
}

} // namespace HyprShelld

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    if (argc != 2 || QByteArrayView(argv[1]) != "--run-service")
        return openCalculator(argc, argv);

    QGuiApplication application(argc, argv);
    application.setApplicationName("io.github.CoastLineSec.HyprShelld.Calculator");
    application.setDesktopFileName(application.applicationName());
    application.setApplicationDisplayName("Calculator");
    application.setOrganizationName("CoastLineSec");
    QQuickStyle::setStyle("Basic");

    auto bus = QDBusConnection::sessionBus();
    ApplicationAvailabilityObserver authority(calculatorApp, bus);
    CalculatorWindow lifecycle(&authority);
    if (!bus.registerObject(calculatordPath, &lifecycle, QDBusConnection::ExportAllSlots)
        || !bus.registerService(calculatordBus))
        return 1;

    const auto state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    Calculator::Calculation model(state.isEmpty() ? QString{} : state + "/hyprshelld/calculatord");
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"calculator", QVariant::fromValue(&model)}});
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &application, [&] {
        if (!engine.rootObjects().isEmpty() || !authority.state().available)
            return;
        if (!authority.state().enabled) {
            application.exit(1);
            return;
        }
        engine.loadFromModule("HyprShelld.Calculator", "Main");
        if (engine.rootObjects().isEmpty()) {
            application.exit(1);
            return;
        }
        lifecycle.setWindow(engine.rootObjects().first());
    });
    QTimer::singleShot(15000, &application, [&] {
        if (engine.rootObjects().isEmpty())
            application.exit(1);
    });
    authority.start();
    return application.exec();
}

#include "main.moc"
