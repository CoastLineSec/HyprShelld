#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <unistd.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments() != QStringList{app.applicationFilePath(), QStringLiteral("-j"), QStringLiteral("monitors")}) return 1;
    QJsonObject monitor{{"id", 1}, {"name", "DP-1"}, {"description", "Synthetic display"},
        {"make", "Test"}, {"model", "Test"}, {"serial", ""}, {"colorManagementPreset", "srgb"},
        {"currentFormat", "XRGB8888"}, {"width", 960}, {"height", 540}, {"physicalWidth", 500},
        {"physicalHeight", 300}, {"refreshRate", 60}, {"x", 0}, {"y", 0}, {"reserved", QJsonArray{0, 0, 0, 0}},
        {"scale", 1}, {"transform", 0}, {"sdrBrightness", 1}, {"sdrSaturation", 1},
        {"sdrMinLuminance", 0}, {"sdrMaxLuminance", 200}, {"focused", true}, {"dpmsStatus", true},
        {"vrr", false}, {"disabled", false}, {"mirrorOf", "none"}, {"availableModes", QJsonArray{"960x540@60.00Hz"}}};
    if (qEnvironmentVariableIsSet("HSD_TEST_LOCK_SCALE")) {
        monitor["scale"] = qEnvironmentVariable("HSD_TEST_LOCK_SCALE").toDouble();
        monitor["width"] = 1280; monitor["height"] = 960;
        monitor["transform"] = qEnvironmentVariableIntValue("HSD_TEST_LOCK_TRANSFORM");
        monitor["availableModes"] = QJsonArray{"1280x960@60.00Hz"};
    }
    const auto bytes = QJsonDocument(QJsonArray{monitor}).toJson(QJsonDocument::Compact);
    QFile output;
    return output.open(STDOUT_FILENO, QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
}
