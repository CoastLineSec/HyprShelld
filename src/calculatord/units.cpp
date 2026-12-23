#include "units.h"
#include "expression.h"

#include <QLocale>
#include <QRegularExpression>

namespace HyprShelld::Calculator {
namespace {

// One reference unit per category. Factors and offsets stay exact until the
// evaluator rounds the final answer. The temperature reference is kelvin.
struct Unit {
    const char *label;
    const char *factor;
    const char *offset = "0";
};

struct Group {
    const char *name;
    QList<Unit> units;
    bool absoluteTemperature = false;
};

const QList<Group> groups{
    {"Length", {
        {"Metres (m)", "1"},
        {"Feet (ft)", "0.3048"},
        {"Kilometres (km)", "1000"},
        {"Miles (mi)", "1609.344"},
        {"Centimetres (cm)", "0.01"},
        {"Millimetres (mm)", "0.001"},
        {"Inches (in)", "0.0254"},
        {"Yards (yd)", "0.9144"},
        {"Nautical miles (nmi)", "1852"},
        {"Micrometres (µm)", "1e-6"},
        {"Nanometres (nm)", "1e-9"},
    }},
    {"Temperature", {
        {"Celsius (°C)", "1", "273.15"},
        {"Fahrenheit (°F)", "5/9", "459.67"},
        {"Kelvin (K)", "1", "0"},
        {"Rankine (°R)", "5/9", "0"},
    }, true},
    {"Mass", {
        {"Kilograms (kg)", "1"},
        {"Pounds (lb)", "0.45359237"},
        {"Grams (g)", "0.001"},
        {"Milligrams (mg)", "1e-6"},
        {"Ounces (oz)", "0.45359237/16"},
        {"Stones (st)", "14*0.45359237"},
        {"Metric tonnes (t)", "1000"},
        {"US short tons", "2000*0.45359237"},
        {"Imperial long tons", "2240*0.45359237"},
    }},
    {"Area", {
        {"Square metres (m²)", "1"},
        {"Square feet (ft²)", "0.3048^2"},
        {"Square kilometres (km²)", "1e6"},
        {"Square miles (mi²)", "1609.344^2"},
        {"Square centimetres (cm²)", "0.01^2"},
        {"Square inches (in²)", "0.0254^2"},
        {"Square yards (yd²)", "0.9144^2"},
        {"Hectares (ha)", "10000"},
        {"Acres (ac)", "43560*0.3048^2"},
    }},
    {"Volume", {
        {"Litres (L)", "1"},
        {"US gallons", "3.785411784"},
        {"Imperial gallons", "4.54609"},
        {"Millilitres (mL)", "0.001"},
        {"Cubic metres (m³)", "1000"},
        {"Cubic centimetres (cm³)", "0.001"},
        {"Cubic feet (ft³)", "1000*0.3048^3"},
        {"US liquid quarts", "3.785411784/4"},
        {"US liquid pints", "3.785411784/8"},
        {"US customary cups", "3.785411784/16"},
        {"US fluid ounces", "3.785411784/128"},
        {"US tablespoons", "3.785411784/256"},
        {"US teaspoons", "3.785411784/768"},
        {"Imperial pints", "4.54609/8"},
        {"Imperial fluid ounces", "4.54609/160"},
        {"Metric cups", "0.25"},
    }},
    {"Speed", {
        {"Kilometres per hour (km/h)", "1"},
        {"Miles per hour (mph)", "1.609344"},
        {"Metres per second (m/s)", "3.6"},
        {"Feet per second (ft/s)", "3.6*0.3048"},
        {"Knots (kn)", "1.852"},
    }},
    {"Time", {
        {"Hours (h)", "3600"},
        {"Minutes (min)", "60"},
        {"Seconds (s)", "1"},
        {"Milliseconds (ms)", "1e-3"},
        {"Microseconds (µs)", "1e-6"},
        {"Days (24 h)", "86400"},
        {"Weeks (7 days)", "604800"},
    }},
    {"Energy", {
        {"Kilowatt-hours (kWh)", "3600000"},
        {"Joules (J)", "1"},
        {"Kilojoules (kJ)", "1000"},
        {"Megajoules (MJ)", "1e6"},
        {"Watt-hours (Wh)", "3600"},
        {"Thermochemical calories (cal)", "4.184"},
        {"Kilocalories (kcal)", "4184"},
        {"British thermal units (IT)", "1055.05585262"},
    }},
    {"Power", {
        {"Watts (W)", "1"},
        {"Kilowatts (kW)", "1000"},
        {"Megawatts (MW)", "1e6"},
        {"Milliwatts (mW)", "0.001"},
        {"Mechanical horsepower (hp)", "550*0.3048*0.45359237*9.80665"},
        {"Metric horsepower (PS)", "75*9.80665"},
    }},
    {"Pressure", {
        {"Kilopascals (kPa)", "1000"},
        {"Pounds per square inch (psi)", "0.45359237*9.80665/0.0254^2"},
        {"Pascals (Pa)", "1"},
        {"Hectopascals (hPa)", "100"},
        {"Bar", "1e5"},
        {"Standard atmospheres (atm)", "101325"},
        {"Torr", "101325/760"},
    }},
    {"Data", {
        {"Gigabytes (GB)", "1e9"},
        {"Gibibytes (GiB)", "1024^3"},
        {"Bits (b)", "1/8"},
        {"Bytes (B)", "1"},
        {"Kilobytes (kB)", "1e3"},
        {"Kibibytes (KiB)", "1024"},
        {"Megabytes (MB)", "1e6"},
        {"Mebibytes (MiB)", "1024^2"},
        {"Terabytes (TB)", "1e12"},
        {"Tebibytes (TiB)", "1024^4"},
    }},
    {"Angle", {
        {"Degrees (°)", "1"},
        {"Radians (rad)", "180/pi"},
        {"Turns", "360"},
        {"Gradians (gon)", "0.9"},
        {"Arcminutes (′)", "1/60"},
        {"Arcseconds (″)", "1/3600"},
    }}
};

QVariantMap response(const Result &result)
{
    auto text = result.value;
    if (QLocale().decimalPoint() == ",")
        text.replace('.', ',');
    return {{"value", text}, {"error", result.error}, {"approximate", result.approximate}};
}

} // namespace

QStringList UnitConverter::categories() const
{
    QStringList names;
    for (const auto &group : groups)
        names.append(tr(group.name));
    return names;
}

QStringList UnitConverter::units(int category) const
{
    QStringList names;
    if (category >= 0 && category < groups.size()) {
        for (const auto &unit : groups.at(category).units)
            names.append(tr(unit.label));
    }
    return names;
}

QVariantMap UnitConverter::convert(int category, int from, int to, const QString &input, int precision) const
{
    if (category < 0 || category >= groups.size())
        return response({{}, tr("Choose a category.")});
    const auto &list = groups.at(category).units;
    if (from < 0 || to < 0 || from >= list.size() || to >= list.size())
        return response({{}, tr("Choose both units.")});
    if (input.size() > 256)
        return response({{}, tr("Enter a number up to 256 characters long.")});

    QString number = input.trimmed();
    if (QLocale().decimalPoint() == ",")
        number.replace(',', '.');
    static const QRegularExpression literal(
        QStringLiteral(R"(\A[+−-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+−-]?[0-9]+)?\z)"));
    if (!literal.match(number).hasMatch())
        return response({{}, tr("Enter one number without units or grouping separators.")});

    const auto &source = list.at(from);
    const auto &target = list.at(to);
    const auto shifted = QStringLiteral("(%1+%2)").arg(number, source.offset);
    if (groups.at(category).absoluteTemperature) {
        const auto absolute = evaluate(shifted, precision);
        if (!absolute.error.isEmpty())
            return response(absolute);
        if (absolute.value.startsWith('-'))
            return response({{}, tr("Temperature cannot be below absolute zero.")});
    }
    if (from == to)
        return response(evaluate(number, precision));
    const auto formula =
        QStringLiteral("%1*(%2)/(%3)-%4").arg(shifted, source.factor, target.factor, target.offset);
    return response(evaluate(formula, precision));
}

} // namespace HyprShelld::Calculator
