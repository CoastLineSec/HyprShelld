#include "presentation.h"
#include "qml/HyprShelld/UI/time_formatter.h"
#include <QCoreApplication>
#include <QFile>
#include <unistd.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 3 || args[1] != QStringLiteral("--data")) return 1;
    const auto time = HyprShelld::LockLogin::decodeTimeDisplay(args[2].toLatin1());
    if (!time) return 1;
    HyprShelld::TimeFormatter formatter;
    formatter.setHourCycle(time->hourCycle);
    formatter.setLocaleName(time->locale);
    formatter.setLeadingZero(time->leadingZero);
    formatter.setShowPeriod(time->showPeriod);
    const auto bytes = (HyprShelld::LockLogin::escapeMarkup(
        formatter.formatTime(QDateTime::currentDateTime(), time->showSeconds)) + u'\n').toUtf8();
    QFile output;
    return output.open(STDOUT_FILENO, QIODevice::WriteOnly)
        && output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
}
