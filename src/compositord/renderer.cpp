#include "renderer.h"
#include "wallpaper/transition_policy.h"

#include "hyprland/default_keybindings.h"
#include "hyprland/binding_action_support.h"
#include "hyprland/json_support.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace HyprShelld::Compositor {
namespace {

const QStringList modulePaths{
    QStringLiteral("modules/00-session.lua"),
    QStringLiteral("modules/10-monitors.lua"),
    QStringLiteral("modules/20-environment.lua"),
    QStringLiteral("modules/30-input.lua"),
    QStringLiteral("modules/31-gestures.lua"),
    QStringLiteral("modules/32-cursor.lua"),
    QStringLiteral("modules/40-general.lua"),
    QStringLiteral("modules/41-layouts.lua"),
    QStringLiteral("modules/42-workspaces.lua"),
    QStringLiteral("modules/43-groups.lua"),
    QStringLiteral("modules/50-decorations.lua"),
    QStringLiteral("modules/51-animations.lua"),
    QStringLiteral("modules/60-rules.lua"),
    QStringLiteral("modules/70-keybinds.lua"),
    QStringLiteral("modules/80-permissions.lua"),
    QStringLiteral("modules/90-advanced.lua"),
};

void addError(
    Hyprland::ValidationErrors &errors,
    QString path,
    QString code,
    QString message
)
{
    errors.append({
        .path = std::move(path),
        .code = std::move(code),
        .message = std::move(message),
    });
}

[[nodiscard]] QString sha256(const QByteArrayView bytes)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()
    );
}

[[nodiscard]] bool safeAbsolutePath(const QString &path)
{
    if (path.isEmpty() || !QDir::isAbsolutePath(path)
        || QDir::cleanPath(path) != path
        || path != path.normalized(QString::NormalizationForm_C)) {
        return false;
    }
    for (const auto codePoint : path.toUcs4()) {
        const auto category = QChar::category(static_cast<char32_t>(codePoint));
        if (category == QChar::Other_Control
            || category == QChar::Other_Format
            || category == QChar::Separator_Line
            || category == QChar::Separator_Paragraph) {
            return false;
        }
    }
    return path.toUtf8().size() <= 4096;
}

[[nodiscard]] QByteArray luaString(const QString &value)
{
    const auto input = value.toUtf8();
    QByteArray result{"\""};
    static constexpr char hex[] = "0123456789abcdef";
    for (const auto byte : input) {
        const auto character = static_cast<unsigned char>(byte);
        if (character == '\\' || character == '"') {
            result.append('\\');
            result.append(static_cast<char>(character));
        } else if (character == '\n') {
            result.append("\\n");
        } else if (character == '\r') {
            result.append("\\r");
        } else if (character == '\t') {
            result.append("\\t");
        } else if (character < 0x20 || character == 0x7f) {
            // A fixed-width hex escape cannot consume following hex digits.
            result.append("\\x");
            result.append(hex[character >> 4]);
            result.append(hex[character & 0x0f]);
        } else {
            result.append(static_cast<char>(character));
        }
    }
    result.append('"');
    return result;
}

[[nodiscard]] bool luaIdentifier(const QString &value)
{
    static const QRegularExpression expression(
        QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$")
    );
    static const QSet<QString> reserved{
        QStringLiteral("and"), QStringLiteral("break"),
        QStringLiteral("do"), QStringLiteral("else"),
        QStringLiteral("elseif"), QStringLiteral("end"),
        QStringLiteral("false"), QStringLiteral("for"),
        QStringLiteral("function"), QStringLiteral("goto"),
        QStringLiteral("if"), QStringLiteral("in"),
        QStringLiteral("local"), QStringLiteral("nil"),
        QStringLiteral("not"), QStringLiteral("or"),
        QStringLiteral("repeat"), QStringLiteral("return"),
        QStringLiteral("then"), QStringLiteral("true"),
        QStringLiteral("until"), QStringLiteral("while"),
    };
    return expression.match(value).hasMatch() && !reserved.contains(value);
}

[[nodiscard]] QByteArray luaNumber(const double number)
{
    if (number == 0.0) {
        return QByteArrayLiteral("0");
    }
    if (std::floor(number) == number
        && number >= static_cast<double>(std::numeric_limits<qint64>::min())
        && number <= static_cast<double>(std::numeric_limits<qint64>::max())) {
        return QByteArray::number(static_cast<qint64>(number));
    }
    auto encoded = QByteArray::number(number, 'g', 17);
    encoded.replace("e+", "e");
    return encoded;
}

[[nodiscard]] QByteArray luaValue(const QJsonValue &value);

[[nodiscard]] QByteArray luaArray(const QJsonArray &array)
{
    QByteArray result{"{"};
    for (qsizetype index = 0; index < array.size(); ++index) {
        if (index != 0) {
            result.append(", ");
        }
        result.append(luaValue(array.at(index)));
    }
    result.append('}');
    return result;
}

[[nodiscard]] QByteArray luaObject(const QJsonObject &object)
{
    QByteArray result{"{"};
    bool first = true;
    for (auto iterator = object.constBegin(); iterator != object.constEnd();
         ++iterator) {
        if (!first) {
            result.append(", ");
        }
        first = false;
        if (luaIdentifier(iterator.key())) {
            result.append(iterator.key().toUtf8());
        } else {
            result.append('[');
            result.append(luaString(iterator.key()));
            result.append(']');
        }
        result.append(" = ");
        result.append(luaValue(iterator.value()));
    }
    result.append('}');
    return result;
}

[[nodiscard]] QByteArray luaValue(const QJsonValue &value)
{
    if (value.isBool()) {
        return value.toBool() ? QByteArrayLiteral("true")
                              : QByteArrayLiteral("false");
    }
    if (value.isDouble()) {
        return luaNumber(value.toDouble());
    }
    if (value.isString()) {
        return luaString(value.toString());
    }
    if (value.isArray()) {
        return luaArray(value.toArray());
    }
    if (value.isObject()) {
        return luaObject(value.toObject());
    }
    return QByteArrayLiteral("nil");
}

[[nodiscard]] QByteArray managedHeader(const QString &customPath)
{
    return QByteArray(managedWarningLine) + '\n'
        + "-- Put custom configuration in " + customPath.toUtf8()
        + "; it is loaded last.\n\n";
}

[[nodiscard]] QByteArray sessionSelectionPrelude(
    const SessionGenerationSelection &selection,
    const QString &generationRoot,
    const QString &activationNonce
)
{
    QByteArray loader = R"lua(local function hyprshelld_session()
    if hyprshelld_is_verifier() then return nil end
    local runtime = os.getenv("XDG_RUNTIME_DIR")
    local signature = os.getenv("HYPRLAND_INSTANCE_SIGNATURE")
    if not runtime or not signature or #runtime == 0 or #runtime > 4096 then return nil end
    if string.sub(runtime, 1, 1) ~= "/" or string.find(runtime, "//", 1, true) then return nil end
    if #runtime > 1 and string.sub(runtime, -1) == "/" then return nil end
    for part in string.gmatch(runtime, "[^/]+") do
        if part == "." or part == ".." then return nil end
    end
    if #signature == 0 or #signature > 192 or signature == "." or signature == ".." then return nil end
    if string.find(signature, "[^A-Za-z0-9_.-]") then return nil end
    local stat = hyprshelld_read_bounded("/proc/self/stat")
    if not stat then return nil end
    local pid = string.match(stat, "^(%d+) %(")
    if not pid or string.sub(pid, 1, 1) == "0" then return nil end
    local directory = runtime .. "/hypr/" .. signature .. "/"
    local lock, _, lock_error = io.open(directory .. "hyprland.lock", "rb")
    local phase = "reload"
    if not lock then
        if lock_error ~= 2 then return nil end
        phase = "startup"
    else
        local bytes = lock:read(4097)
        local closed = lock:close()
        if not bytes or not closed or #bytes > 4096 or string.match(bytes, "^(%d+)\n") ~= pid then return nil end
    end
    return {signature = signature, pid = pid, directory = directory, phase = phase}
end

local hyprshelld_selected_session = hyprshelld_session()
)lua";
    if (selection.currentInstanceSignature.isEmpty()) {
        return loader;
    }
    loader += "if not hyprshelld_is_verifier() then\n";
    loader += "    local session = hyprshelld_selected_session\n";
    loader += "    local destination = nil\n";
    loader += "    if session and session.signature == ";
    loader += luaString(selection.currentInstanceSignature);
    loader += " then\n        destination = nil\n";
    loader += R"lua(    elseif session then
        local pinned_instance = os.getenv("HYPRSHELLD_SELECTED_INSTANCE")
        local pinned_nonce = os.getenv("HYPRSHELLD_SELECTED_NONCE")
        if pinned_instance == session.signature and pinned_nonce and #pinned_nonce >= 32 and #pinned_nonce <= 128 and not string.find(pinned_nonce, "[^0-9a-f]") then
)lua";
    loader += "            if pinned_nonce ~= ";
    loader += luaString(activationNonce);
    loader += " then destination = ";
    loader += luaString(QFileInfo(generationRoot).absolutePath() + QLatin1Char('/'));
    loader += " .. pinned_nonce .. \"/hyprland.lua\" end\n";
    loader += "        elseif session.phase == \"startup\" then\n            destination = ";
    loader += luaString(selection.nextLoginEntrypoint);
    loader += "\n        else\n            destination = ";
    loader += luaString(selection.priorEntrypoint);
    loader += "\n        end\n    else\n        destination = ";
    loader += luaString(selection.priorEntrypoint);
    loader += "\n    end\n    if destination then\n";
    loader += "        require(destination)\n";
    // The immutable outer entrypoint remains the publisher's rollback owner
    // even when another generation supplies this instance's selected content.
    loader += "        hl.on(\"config.reloaded\", function()\n";
    loader += "            if hyprshelld_is_verifier() or not hyprshelld_runtime_ready() then return end\n";
    loader += "            hl.dispatch(hl.dsp.event(";
    loader += luaString(QStringLiteral("hyprshelld:") + activationNonce);
    loader += "))\n        end)\n        return\n    end\nend\n\n";
    return loader;
}

[[nodiscard]] QByteArray sessionSelectionCompletion(const QString &activationNonce)
{
    QByteArray loader = "\nif hyprshelld_selected_session and not hyprshelld_is_verifier() then\n";
    loader += "    local session = hyprshelld_selected_session\n    local nonce = ";
    loader += luaString(activationNonce);
    loader += R"lua(
    local phase = session.phase
    if os.getenv("HYPRSHELLD_SELECTED_INSTANCE") == session.signature and os.getenv("HYPRSHELLD_SELECTED_NONCE") == nonce and os.getenv("HYPRSHELLD_SELECTED_PHASE") == "startup" then
        phase = "startup"
    end
    hl.env("HYPRSHELLD_SELECTED_INSTANCE", session.signature, false)
    hl.env("HYPRSHELLD_SELECTED_NONCE", nonce, false)
    hl.env("HYPRSHELLD_SELECTED_PHASE", phase, false)
    local marker = session.directory .. "hyprshelld-selection"
    local temporary = marker .. "." .. nonce .. "." .. session.pid .. ".tmp"
    local removed, _, remove_error = os.remove(temporary)
    if removed or remove_error == 2 then
        local file = io.open(temporary, "wb")
        if file then
            local written = file:write("1\n" .. session.pid .. "\n" .. nonce .. "\n" .. phase .. "\n")
            local closed = file:close()
            if written and closed then
                if not os.rename(temporary, marker) then os.remove(temporary) end
            else
                os.remove(temporary)
            end
        end
    end
end
)lua";
    return loader;
}

void appendStatement(QByteArray &body, const QByteArrayView statement)
{
    body.append(statement);
    if (!statement.endsWith('\n')) {
        body.append('\n');
    }
}

void insertNested(
    QJsonObject &object,
    const QStringList &path,
    const qsizetype index,
    const QJsonValue &value
)
{
    if (index + 1 == path.size()) {
        object.insert(path.at(index), value);
        return;
    }
    auto child = object.value(path.at(index)).toObject();
    insertNested(child, path, index + 1, value);
    object.insert(path.at(index), child);
}

[[nodiscard]] QString moduleForCatalogModule(const QString &module)
{
    if (module == QStringLiteral("input")) {
        return QStringLiteral("modules/30-input.lua");
    }
    if (module == QStringLiteral("gestures")) {
        return QStringLiteral("modules/31-gestures.lua");
    }
    if (module == QStringLiteral("cursor")) {
        return QStringLiteral("modules/32-cursor.lua");
    }
    if (module == QStringLiteral("general")) {
        return QStringLiteral("modules/40-general.lua");
    }
    if (module == QStringLiteral("dwindle")
        || module == QStringLiteral("master")
        || module == QStringLiteral("scrolling")
        || module == QStringLiteral("layout")) {
        return QStringLiteral("modules/41-layouts.lua");
    }
    if (module == QStringLiteral("group")) {
        return QStringLiteral("modules/43-groups.lua");
    }
    if (module == QStringLiteral("decoration")) {
        return QStringLiteral("modules/50-decorations.lua");
    }
    if (module == QStringLiteral("animations")) {
        return QStringLiteral("modules/51-animations.lua");
    }
    if (module == QStringLiteral("binds")) {
        return QStringLiteral("modules/70-keybinds.lua");
    }
    return QStringLiteral("modules/90-advanced.lua");
}

[[nodiscard]] int activationRank(const ActivationRequirement value)
{
    switch (value) {
    case ActivationRequirement::None: return 0;
    case ActivationRequirement::Reload: return 1;
    case ActivationRequirement::Restart: return 2;
    case ActivationRequirement::Session: return 3;
    }
    return 3;
}

void includeRequirement(
    ActivationRequirement &current,
    const Hyprland::ApplyMode applyMode
)
{
    ActivationRequirement candidate = ActivationRequirement::Reload;
    if (applyMode == Hyprland::ApplyMode::Restart) {
        candidate = ActivationRequirement::Restart;
    } else if (applyMode == Hyprland::ApplyMode::Session) {
        candidate = ActivationRequirement::Session;
    }
    if (activationRank(candidate) > activationRank(current)) {
        current = candidate;
    }
}

void includeSurfaceRequirement(
    ActivationRequirement &current,
    const Hyprland::Catalog &catalog,
    const QString &surfaceId
)
{
    const auto found = std::ranges::find_if(
        catalog.complexSurfaces,
        [&surfaceId](const Hyprland::ComplexSurfaceDefinition &surface) {
            return surface.id == surfaceId;
        }
    );
    if (found != catalog.complexSurfaces.end()) {
        includeRequirement(current, found->applyMode);
    }
}

[[nodiscard]] QJsonObject monitorObject(
    const Hyprland::MonitorConfiguration &record
)
{
    // CLuaConfigCssGap consumes named fields only. Desired state stores CSS
    // order (top, right, bottom, left); a positional Lua table would be
    // silently read as four zeroes by the tagged 0.56.x binding.
    const QJsonObject reserved{
        {QStringLiteral("top"), record.reserved.at(0)},
        {QStringLiteral("right"), record.reserved.at(1)},
        {QStringLiteral("bottom"), record.reserved.at(2)},
        {QStringLiteral("left"), record.reserved.at(3)},
    };
    QJsonObject object{
        {QStringLiteral("output"), record.selector},
        {QStringLiteral("disabled"), !record.enabled},
        {QStringLiteral("mode"), record.mode},
        {QStringLiteral("position"), record.position},
        {QStringLiteral("reserved"), reserved},
        {QStringLiteral("transform"), record.transform},
        {QStringLiteral("mirror"), record.mirror},
        {QStringLiteral("bitdepth"), record.bitdepth},
        {QStringLiteral("cm"), record.colorManagement},
        {QStringLiteral("sdr_eotf"), record.sdrEotf},
        {QStringLiteral("sdrbrightness"), record.sdrBrightness},
        {QStringLiteral("sdrsaturation"), record.sdrSaturation},
        {QStringLiteral("vrr"), record.vrr},
        {QStringLiteral("supports_wide_color"), record.supportsWideColor},
        {QStringLiteral("supports_hdr"), record.supportsHdr},
        {QStringLiteral("sdr_min_luminance"), record.sdrMinLuminance},
        {QStringLiteral("sdr_max_luminance"), record.sdrMaxLuminance},
        {QStringLiteral("min_luminance"), record.minLuminance},
        {QStringLiteral("max_luminance"), record.maxLuminance},
        {QStringLiteral("max_avg_luminance"), record.maxAvgLuminance},
    };
    // The tagged Lua monitor setter treats an empty ICC path as an attempt to
    // open a profile and rejects it. Absence is the canonical "no profile"
    // representation; a non-empty user path remains explicit.
    if (!record.icc.isEmpty()) {
        object.insert(QStringLiteral("icc"), record.icc);
    }
    if (const auto *number = std::get_if<double>(&record.scale)) {
        object.insert(QStringLiteral("scale"), *number);
    } else {
        object.insert(
            QStringLiteral("scale"), std::get<QString>(record.scale)
        );
    }
    return object;
}

[[nodiscard]] QJsonObject cssGapObject(const QJsonArray &values)
{
    Q_ASSERT(values.size() == 4);
    return {
        {QStringLiteral("top"), values.at(0)},
        {QStringLiteral("right"), values.at(1)},
        {QStringLiteral("bottom"), values.at(2)},
        {QStringLiteral("left"), values.at(3)},
    };
}

void normalizeWorkspaceCssGap(QJsonObject &object, const QString &field)
{
    if (!object.contains(field)) return;
    const auto values = object.value(field).toArray();
    // Desired state validates these fields as exact CSS-order arrays. The
    // tagged CLuaConfigCssGap parser reads named fields only; numeric Lua
    // table keys otherwise silently resolve to zero.
    object.insert(field, cssGapObject(values));
}

[[nodiscard]] QString modifierString(const QStringList &modifiers)
{
    QStringList result;
    result.reserve(modifiers.size());
    for (const auto &modifier : modifiers) {
        result.append(modifier.toUpper());
    }
    return result.join(QStringLiteral(" + "));
}

[[nodiscard]] QString bindingChord(
    const Hyprland::BindingConfiguration &record
)
{
    auto modifiers = modifierString(record.modifiers);
    if (modifiers.isEmpty()) {
        return record.key;
    }
    return modifiers + QStringLiteral(" + ") + record.key;
}

[[nodiscard]] QByteArray dispatcherExpression(
    const Hyprland::BindingConfiguration &record,
    const Hyprland::ActionCatalog &catalog,
    Hyprland::ValidationErrors &errors,
    const QString &path
)
{
    const auto *action = Hyprland::findAction(
        catalog, Hyprland::ActionKind::Dispatcher, record.action
    );
    if (!action) {
        addError(errors, path, QStringLiteral("renderer.unknown-action"),
                 QStringLiteral("The dispatcher action is not in the pinned catalog."));
        return {};
    }
    QByteArray function{"hl"};
    for (const auto &part : action->luaPath) {
        function.append('.');
        function.append(part.toUtf8());
    }
    function.append('(');
    switch (action->invocation.kind) {
    case Hyprland::InvocationKind::None:
        break;
    case Hyprland::InvocationKind::Table:
        if (catalog.reviewedVersion.minor == 57 && record.action == QStringLiteral("group.lock")) {
            auto global = record.arguments;
            global.insert(QStringLiteral("all"), true);
            function.append(luaObject(global));
        } else {
            function.append(luaObject(record.arguments));
        }
        break;
    case Hyprland::InvocationKind::Scalar:
        function.append(luaValue(
            record.arguments.value(action->invocation.scalarField)
        ));
        break;
    case Hyprland::InvocationKind::EmptyObjectNoneOtherwiseTable:
        if (!record.arguments.isEmpty()) {
            function.append(luaObject(record.arguments));
        }
        break;
    case Hyprland::InvocationKind::Broker:
    case Hyprland::InvocationKind::GestureTable:
        addError(errors, path, QStringLiteral("renderer.invalid-invocation"),
                 QStringLiteral("The action has an invocation incompatible with a dispatcher binding."));
        return {};
    }
    function.append(')');
    return function;
}

[[nodiscard]] QJsonObject bindingOptions(
    const Hyprland::BindingConfiguration &record
)
{
    QJsonObject options{
        {QStringLiteral("description"), record.description},
    };
    const std::array pairs{
        std::pair{QStringLiteral("repeating"), record.options.repeating},
        std::pair{QStringLiteral("locked"), record.options.locked},
        std::pair{QStringLiteral("release"), record.options.release},
        std::pair{QStringLiteral("non_consuming"), record.options.nonConsuming},
        std::pair{QStringLiteral("auto_consuming"), record.options.autoConsuming},
        std::pair{QStringLiteral("transparent"), record.options.transparent},
        std::pair{QStringLiteral("ignore_mods"), record.options.ignoreMods},
        std::pair{QStringLiteral("dont_inhibit"), record.options.dontInhibit},
        std::pair{QStringLiteral("long_press"), record.options.longPress},
        std::pair{QStringLiteral("submap_universal"), record.options.submapUniversal},
        std::pair{QStringLiteral("click"), record.options.click},
        std::pair{QStringLiteral("drag"), record.options.drag},
        std::pair{QStringLiteral("allow_input_capture"), record.options.allowInputCapture},
        std::pair{QStringLiteral("mouse"), record.options.mouse},
    };
    for (const auto &[name, enabled] : pairs) {
        if (enabled) {
            options.insert(name, true);
        }
    }
    if (record.options.device) {
        QJsonArray list;
        for (const auto &device : record.options.device->list) {
            list.append(device);
        }
        options.insert(
            QStringLiteral("device"),
            QJsonObject{
                {QStringLiteral("inclusive"), record.options.device->inclusive},
                {QStringLiteral("list"), list},
            }
        );
    }
    return options;
}

[[nodiscard]] QByteArray bindingStatement(
    const Hyprland::BindingConfiguration &record,
    const Hyprland::ActionCatalog &catalog,
    Hyprland::ValidationErrors &errors,
    const QString &path
)
{
    if (!record.enabled) {
        return {};
    }
    const QStringView semanticType = record.actionType == Hyprland::BindingActionType::DefaultApp
        ? u"defaultApp" : u"hyprshelld";
    QByteArray action;
    if (record.actionType == Hyprland::BindingActionType::Dispatcher) {
        action = dispatcherExpression(
            record, catalog, errors, path + QStringLiteral(".action")
        );
    } else if (const auto shortcut = Hyprland::bindingActionGlobalShortcut(
                   semanticType, record.action
               ); !shortcut.isEmpty()) {
        action = QByteArrayLiteral("hl.dsp.global(") + luaString(shortcut)
            + QByteArrayLiteral(")");
    } else {
        addError(
            errors,
            path + QStringLiteral(".action"),
            QStringLiteral("renderer.broker-unavailable"),
            Hyprland::bindingActionUnavailableReason(
                semanticType, record.action
            )
        );
        return {};
    }
    if (action.isEmpty()) {
        return {};
    }
    // Hyprland recommends dispatching display sleep and idle changes after
    // the triggering input event has finished.
    if (catalog.reviewedVersion.minor == 57
        && record.actionType == Hyprland::BindingActionType::Dispatcher
        && (record.action == QStringLiteral("dpms")
            || record.action == QStringLiteral("force_idle"))) {
        action = QByteArrayLiteral("function() hl.timer(function() hl.dispatch(")
            + action + QByteArrayLiteral(") end, {timeout = 500, type = \"oneshot\"}) end");
    }
    return QByteArrayLiteral("hl.bind(") + luaString(bindingChord(record))
        + QByteArrayLiteral(", ") + action + QByteArrayLiteral(", ")
        + luaObject(bindingOptions(record)) + QByteArrayLiteral(")");
}

[[nodiscard]] QJsonObject marshalledWindowEffects(QJsonObject effects)
{
    const auto fullscreen = effects.value(QStringLiteral("fullscreen_state"));
    if (fullscreen.isObject()) {
        const auto object = fullscreen.toObject();
        auto value = QString::number(object.value(QStringLiteral("internal")).toInt());
        if (object.contains(QStringLiteral("client"))) {
            value += QLatin1Char(' ')
                + QString::number(object.value(QStringLiteral("client")).toInt());
        }
        effects.insert(QStringLiteral("fullscreen_state"), value);
    }
    for (const auto &field : {QStringLiteral("monitor"),
                              QStringLiteral("workspace")}) {
        const auto authored = effects.value(field);
        if (!authored.isObject()) {
            continue;
        }
        const auto object = authored.toObject();
        auto value = object.value(QStringLiteral("target")).toString();
        if (object.value(QStringLiteral("silent")).toBool()) {
            value += QStringLiteral(" silent");
        }
        effects.insert(field, value);
    }
    const auto suppress = effects.value(QStringLiteral("suppress_event"));
    if (suppress.isArray()) {
        QStringList values;
        for (const auto &item : suppress.toArray()) {
            values.append(item.toString());
        }
        effects.insert(QStringLiteral("suppress_event"), values.join(QLatin1Char(' ')));
    }
    const auto opacity = effects.value(QStringLiteral("opacity"));
    if (opacity.isObject()) {
        const auto object = opacity.toObject();
        const auto active = object.value(QStringLiteral("active")).toDouble();
        const auto inactive = object.contains(QStringLiteral("inactive"))
            ? object.value(QStringLiteral("inactive")).toDouble() : active;
        const auto fullscreenValue = object.contains(QStringLiteral("fullscreen"))
            ? object.value(QStringLiteral("fullscreen")).toDouble() : active;
        QByteArray tokens = luaNumber(active);
        if (object.value(QStringLiteral("overrideActive")).toBool()) tokens += " override";
        tokens += ' ' + luaNumber(inactive);
        if (object.value(QStringLiteral("overrideInactive")).toBool()) tokens += " override";
        tokens += ' ' + luaNumber(fullscreenValue);
        if (object.value(QStringLiteral("overrideFullscreen")).toBool()) tokens += " override";
        effects.insert(QStringLiteral("opacity"), QString::fromLatin1(tokens));
    }
    return effects;
}

[[nodiscard]] QJsonObject gestureObject(
    const Hyprland::GestureConfiguration &record,
    const Hyprland::ActionCatalog &catalog,
    Hyprland::ValidationErrors &errors,
    const QString &path
)
{
    QJsonObject result{
        {QStringLiteral("fingers"), static_cast<qint64>(record.fingers)},
        {QStringLiteral("direction"), record.direction},
        {QStringLiteral("mods"), modifierString(record.modifiers).replace(QStringLiteral(" + "), QStringLiteral(" "))},
        {QStringLiteral("scale"), record.scale},
        {QStringLiteral("disable_inhibit"), record.disableInhibit},
    };
    const auto *action = Hyprland::findAction(
        catalog, Hyprland::ActionKind::Gesture, record.action.id
    );
    if (!action || action->luaPath.size() != 1
        || action->invocation.kind != Hyprland::InvocationKind::GestureTable) {
        addError(errors, path + QStringLiteral(".action"),
                 QStringLiteral("renderer.invalid-gesture-action"),
                 QStringLiteral("The gesture action has no pinned Lua marshalling."));
        return result;
    }
    result.insert(action->invocation.actionField, action->luaPath.front());
    for (const auto &parameter : action->invocation.parameters) {
        result.insert(
            parameter.field,
            record.action.payload.value(parameter.argument)
        );
    }
    return result;
}

struct SemanticLuaPayload final {
    QMap<QString, QByteArray> moduleBodies;
    ActivationRequirement activationRequirement =
        ActivationRequirement::Reload;
};

[[nodiscard]] std::optional<SemanticLuaPayload> renderSemanticLuaPayload(
    const Hyprland::DesiredState &state,
    const Hyprland::Catalog &catalog,
    const Hyprland::ActionCatalog &actionCatalog,
    const bool activeGeneration,
    Hyprland::ValidationErrors &errors
)
{
    SemanticLuaPayload payload;
    auto &moduleBodies = payload.moduleBodies;
    for (const auto &path : modulePaths) {
        moduleBodies.insert(path, {});
    }
    // Publishing a generation always requires at least a reload, including a
    // first adoption, an all-default state, and a state that only deletes old
    // managed values. None is reserved for an already-converged service view.
    ActivationRequirement required = ActivationRequirement::Reload;

    QMap<QString, QJsonObject> scalarConfig;
    for (auto iterator = state.overrides.constBegin();
         iterator != state.overrides.constEnd(); ++iterator) {
        const auto *option = Hyprland::findOption(catalog, iterator.key());
        if (!option || option->luaPath.isEmpty()) {
            addError(errors, QStringLiteral("$.overrides.") + iterator.key(),
                     QStringLiteral("renderer.missing-catalog-path"),
                     QStringLiteral("The scalar override has no pinned Lua output path."));
            continue;
        }
        const auto modulePath = moduleForCatalogModule(option->module);
        auto root = scalarConfig.value(modulePath);
        auto value = iterator.value();
        // Lua compares doubles against native float bounds before narrowing.
        // Match an exact endpoint without rounding unrelated user input.
        if (option->type == Hyprland::OptionType::Number
            && ((option->constraints.minimum && *option->constraints.minimum == value)
                || (option->constraints.maximum && *option->constraints.maximum == value))) {
            value = static_cast<double>(static_cast<float>(value.toDouble()));
        }
        // Only the authenticated CssGap type uses Hyprland's named-field
        // binding; vectors and other array-backed values stay positional.
        if (option->type == Hyprland::OptionType::CssGap) {
            value = cssGapObject(value.toArray());
        }
        insertNested(root, option->luaPath, 0, value);
        scalarConfig.insert(modulePath, root);
        includeRequirement(required, option->applyMode);
    }
    for (auto iterator = scalarConfig.constBegin();
         iterator != scalarConfig.constEnd(); ++iterator) {
        appendStatement(
            moduleBodies[iterator.key()],
            QByteArrayLiteral("hl.config(") + luaObject(iterator.value())
                + QByteArrayLiteral(")")
        );
    }

    auto &monitors = moduleBodies[QStringLiteral("modules/10-monitors.lua")];
    for (const auto &record : state.monitors) {
        appendStatement(monitors, QByteArrayLiteral("hl.monitor(")
            + luaObject(monitorObject(record)) + QByteArrayLiteral(")"));
    }
    if (!state.monitors.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("monitors"));

    auto &environment = moduleBodies[QStringLiteral("modules/20-environment.lua")];
    for (qsizetype index = 0; index < state.environment.size(); ++index) {
        const auto &record = state.environment.at(index);
        if (record.scope == Hyprland::EnvironmentScope::Uwsm) {
            addError(errors,
                     QStringLiteral("$.environment[%1].scope").arg(index),
                     QStringLiteral("renderer.uwsm-unavailable"),
                     QStringLiteral("UWSM environment integration is deferred and cannot be silently emitted as hl.env."));
            continue;
        }
        appendStatement(environment, QByteArrayLiteral("hl.env(")
            + luaString(record.name) + QByteArrayLiteral(", ")
            + luaString(record.value)
            + (record.scope == Hyprland::EnvironmentScope::HyprlandDbus
                   ? QByteArrayLiteral(", true)") : QByteArrayLiteral(")")));
    }
    if (!state.environment.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("environment"));

    auto &input = moduleBodies[QStringLiteral("modules/30-input.lua")];
    for (const auto &record : state.devices) {
        auto object = record.overrides;
        object.insert(QStringLiteral("name"), record.selector);
        object.insert(QStringLiteral("enabled"), record.enabled);
        appendStatement(input, QByteArrayLiteral("hl.device(")
            + luaObject(object) + QByteArrayLiteral(")"));
    }
    if (!state.devices.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("devices"));

    auto &gestures = moduleBodies[QStringLiteral("modules/31-gestures.lua")];
    for (qsizetype index = 0; index < state.gestures.size(); ++index) {
        const auto object = gestureObject(
            state.gestures.at(index), actionCatalog, errors,
            QStringLiteral("$.gestures[%1]").arg(index)
        );
        appendStatement(gestures, QByteArrayLiteral("hl.gesture(")
            + luaObject(object) + QByteArrayLiteral(")"));
    }
    if (!state.gestures.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("gestures"));

    auto &workspaces = moduleBodies[QStringLiteral("modules/42-workspaces.lua")];
    for (const auto &record : state.workspaceRules) {
        auto object = record.overrides;
        normalizeWorkspaceCssGap(object, QStringLiteral("gaps_in"));
        normalizeWorkspaceCssGap(object, QStringLiteral("gaps_out"));
        normalizeWorkspaceCssGap(object, QStringLiteral("float_gaps"));
        object.insert(QStringLiteral("workspace"), record.selector);
        object.insert(QStringLiteral("enabled"), record.enabled);
        const auto protectedSpacingRule = activeGeneration
            && record.id == QLatin1String(Hyprland::sharedSpacingWorkspaceRuleId);
        // The protected spacing rule must not override unrelated workspace
        // properties. In Lua, an empty layout is an explicit override that
        // selects Dwindle rather than inheriting general.layout.
        if (!protectedSpacingRule) {
            if (!activeGeneration || !record.monitor.isEmpty()) {
                object.insert(QStringLiteral("monitor"), record.monitor);
            }
            object.insert(QStringLiteral("persistent"), record.persistent);
            object.insert(QStringLiteral("default"), record.isDefault);
            if (!activeGeneration || !record.layout.isEmpty()) {
                object.insert(QStringLiteral("layout"), record.layout);
            }
        }
        appendStatement(workspaces, QByteArrayLiteral("hl.workspace_rule(")
            + luaObject(object) + QByteArrayLiteral(")"));
    }
    if (!state.workspaceRules.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("workspaceRules"));

    auto &animations = moduleBodies[QStringLiteral("modules/51-animations.lua")];
    // Hyprland retains named curve maps across Lua reloads. Re-register the
    // pinned built-ins before authored curves so deleting or changing a
    // same-named override cannot leave stale managed behavior behind.
    appendStatement(
        animations,
        QByteArrayLiteral(
            "hl.curve(\"default\", { points = { { 0, 0.75 }, { 0.15, 1 } }, type = \"bezier\" })"
        )
    );
    appendStatement(
        animations,
        catalog.hyprland.minor == 57
            ? QByteArrayLiteral("hl.curve(\"default\", { damping = 25, mass = 1, stiffness = 250, type = \"spring\" })")
            : QByteArrayLiteral("hl.curve(\"default\", { dampening = 25, mass = 1, stiffness = 250, type = \"spring\" })")
    );
    appendStatement(
        animations,
        QByteArrayLiteral(
            "hl.curve(\"linear\", { points = { { 0, 0 }, { 1, 1 } }, type = \"bezier\" })"
        )
    );
    QMap<QString, bool> springCurves;
    for (const auto &record : state.curves) {
        QJsonObject object;
        if (const auto *bezier = std::get_if<Hyprland::BezierCurveParameters>(&record.parameters)) {
            object.insert(QStringLiteral("type"), QStringLiteral("bezier"));
            QJsonArray points;
            for (const auto &point : bezier->points) {
                points.append(QJsonArray{point.at(0), point.at(1)});
            }
            object.insert(QStringLiteral("points"), points);
            springCurves.insert(record.name, false);
        } else {
            const auto &spring = std::get<Hyprland::SpringCurveParameters>(record.parameters);
            object.insert(QStringLiteral("type"), QStringLiteral("spring"));
            object.insert(QStringLiteral("stiffness"), spring.stiffness);
            object.insert(catalog.hyprland.minor == 57
                              ? QStringLiteral("damping") : QStringLiteral("dampening"),
                          spring.dampening);
            object.insert(QStringLiteral("mass"), spring.mass);
            springCurves.insert(record.name, true);
        }
        appendStatement(animations, QByteArrayLiteral("hl.curve(")
            + luaString(record.name) + QByteArrayLiteral(", ")
            + luaObject(object) + QByteArrayLiteral(")"));
    }
    for (const auto &record : state.animations) {
        QJsonObject object{
            {QStringLiteral("leaf"), record.name},
            {QStringLiteral("enabled"), record.enabled},
            {QStringLiteral("speed"), record.speed},
        };
        object.insert(
            springCurves.value(record.curve, false)
                ? QStringLiteral("spring") : QStringLiteral("bezier"),
            record.curve
        );
        if (!record.style.isEmpty()) object.insert(QStringLiteral("style"), record.style);
        appendStatement(animations, QByteArrayLiteral("hl.animation(")
            + luaObject(object) + QByteArrayLiteral(")"));
    }
    if (!state.curves.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("curves"));
    if (!state.animations.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("animations"));

    auto &rules = moduleBodies[QStringLiteral("modules/60-rules.lua")];
    for (const auto &record : state.windowRules) {
        auto object = marshalledWindowEffects(record.effects);
        object.insert(QStringLiteral("name"), record.name);
        object.insert(QStringLiteral("enabled"), record.enabled);
        object.insert(QStringLiteral("match"), record.match);
        appendStatement(rules, QByteArrayLiteral("hl.window_rule(")
            + luaObject(object) + QByteArrayLiteral(")"));
    }
    for (const auto &record : state.layerRules) {
        auto object = record.effects;
        object.insert(QStringLiteral("name"), record.name);
        object.insert(QStringLiteral("enabled"), record.enabled);
        object.insert(QStringLiteral("match"), record.match);
        appendStatement(rules, QByteArrayLiteral("hl.layer_rule(")
            + luaObject(object) + QByteArrayLiteral(")"));
    }
    if (activeGeneration) rules.append(HyprShelld::wallpaperTransitionLayerRules);
    if (!state.windowRules.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("windowRules"));
    if (!state.layerRules.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("layerRules"));

    auto &keybinds = moduleBodies[QStringLiteral("modules/70-keybinds.lua")];
    QMap<QString, QByteArray> submapBindings;
    QByteArray topLevelBindings;
    if (activeGeneration) {
        appendStatement(
            keybinds,
            QByteArrayLiteral("-- Shipped HyprShelld defaults (managed baseline)")
        );
        const auto &defaultBindings = Hyprland::shippedDefaultKeybindings();
        QSet<QString> replacedDefaultBindings;
        for (const auto &record : state.bindings) {
            if (const auto *matchedDefault =
                    Hyprland::matchedShippedDefaultKeybinding(record)) {
                replacedDefaultBindings.insert(matchedDefault->id);
            }
        }
        for (qsizetype index = 0; index < defaultBindings.size(); ++index) {
            if (replacedDefaultBindings.contains(defaultBindings.at(index).id)) {
                continue;
            }
            const auto statement = bindingStatement(
                defaultBindings.at(index), actionCatalog, errors,
                QStringLiteral("$.shippedBindings[%1]").arg(index)
            );
            if (!statement.isEmpty()) appendStatement(keybinds, statement);
        }
        appendStatement(
            keybinds,
            QByteArrayLiteral(
                "\n-- Persisted user overrides, disabled defaults, and custom shortcuts"
            )
        );
    }
    for (qsizetype index = 0; index < state.bindings.size(); ++index) {
        const auto &record = state.bindings.at(index);
        const auto statement = bindingStatement(
            record, actionCatalog, errors,
            QStringLiteral("$.bindings[%1]").arg(index)
        );
        if (statement.isEmpty()) continue;
        if (record.submap.isEmpty()) appendStatement(topLevelBindings, statement);
        else appendStatement(submapBindings[record.submap], statement);
    }
    for (const auto &submap : state.submaps) {
        if (!submap.enabled) continue;
        QByteArray statement = QByteArrayLiteral("hl.define_submap(")
            + luaString(submap.name) + QByteArrayLiteral(", ");
        if (!submap.reset.isEmpty()) {
            statement += luaString(submap.reset) + QByteArrayLiteral(", ");
        }
        statement += QByteArrayLiteral("function()\n");
        statement += submapBindings.value(submap.name);
        statement += QByteArrayLiteral("end)");
        appendStatement(keybinds, statement);
    }
    // The tagged Lua API executes a submap definition callback immediately.
    // Declare every enabled submap first, then emit the default-map binds.
    keybinds.append(topLevelBindings);
    if (!state.submaps.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("submaps"));
    if (!state.bindings.isEmpty()) {
        includeSurfaceRequirement(required, catalog, QStringLiteral("bindings"));
    }

    auto &permissions = moduleBodies[QStringLiteral("modules/80-permissions.lua")];
    for (const auto &record : state.permissions) {
        appendStatement(permissions, QByteArrayLiteral("hl.permission(")
            + luaString(record.binary) + QByteArrayLiteral(", ")
            + luaString(record.type) + QByteArrayLiteral(", ")
            + luaString(record.mode) + QByteArrayLiteral(")"));
    }
    if (!state.permissions.isEmpty()) includeSurfaceRequirement(required, catalog, QStringLiteral("permissions"));

    if (!errors.isEmpty()) {
        return std::nullopt;
    }

    payload.activationRequirement = required;
    return payload;
}

[[nodiscard]] QByteArray createdAtString(const QDateTime &value)
{
    return value.toUTC().toString(QStringLiteral("yyyy-MM-dd'T'HH:mm:ss.zzz'Z'"))
        .toLatin1();
}

} // namespace

QStringList managedModulePaths()
{
    return modulePaths;
}

RenderResult renderGeneration(
    const Hyprland::DesiredState &state,
    const Hyprland::Catalog &catalog,
    const Hyprland::ActionCatalog &actionCatalog,
    const QString &generationRoot,
    const QString &userCustomPath,
    const QString &activationNonce,
    const QDateTime &createdAtUtc,
    const SessionGenerationSelection &selection
)
{
    RenderResult result;
    static const QRegularExpression nonceExpression(
        QStringLiteral("^[0-9a-f]{32,128}$")
    );
    if (!safeAbsolutePath(generationRoot)) {
        addError(result.errors, QStringLiteral("$.generationRoot"),
                 QStringLiteral("renderer.invalid-path"),
                 QStringLiteral("The immutable generation root must be a clean absolute path."));
    }
    if (!safeAbsolutePath(userCustomPath)) {
        addError(result.errors, QStringLiteral("$.userCustomPath"),
                 QStringLiteral("renderer.invalid-path"),
                 QStringLiteral("The user custom path must be a clean absolute path."));
    }
    const auto cleanGenerationPrefix = generationRoot + QLatin1Char('/');
    if (safeAbsolutePath(generationRoot)
        && (userCustomPath == generationRoot
            || userCustomPath.startsWith(cleanGenerationPrefix))) {
        addError(result.errors, QStringLiteral("$.userCustomPath"),
                 QStringLiteral("renderer.custom-inside-generation"),
                 QStringLiteral("The user-owned custom file must remain outside the immutable generation tree."));
    }
    if (!nonceExpression.match(activationNonce).hasMatch()) {
        addError(result.errors, QStringLiteral("$.activationNonce"),
                 QStringLiteral("renderer.invalid-nonce"),
                 QStringLiteral("The activation nonce must be 32 to 128 lowercase hexadecimal characters."));
    }
    if (safeAbsolutePath(generationRoot)
        && QDir(generationRoot).dirName() != activationNonce) {
        addError(result.errors, QStringLiteral("$.generationRoot"),
                 QStringLiteral("renderer.generation-root-mismatch"),
                 QStringLiteral("The immutable generation directory must be keyed by the activation nonce."));
    }
    if (!createdAtUtc.isValid()) {
        addError(result.errors, QStringLiteral("$.createdAt"),
                 QStringLiteral("renderer.invalid-time"),
                 QStringLiteral("A valid UTC creation instant is required."));
    }

    const auto routing = !selection.currentInstanceSignature.isEmpty()
        || !selection.nextLoginNonce.isEmpty()
        || !selection.nextLoginEntrypoint.isEmpty()
        || !selection.priorEntrypoint.isEmpty();
    if (routing) {
        static const QRegularExpression signatureExpression(
            QStringLiteral("^[A-Za-z0-9_.-]{1,192}$")
        );
        const auto siblingEntrypoint = [&](const QString &path) {
            const auto parent = QFileInfo(path).absolutePath();
            return safeAbsolutePath(path)
                && QFileInfo(path).fileName() == QStringLiteral("hyprland.lua")
                && QFileInfo(parent).absolutePath()
                    == QFileInfo(generationRoot).absolutePath()
                && nonceExpression.match(QDir(parent).dirName()).hasMatch()
                && parent != generationRoot;
        };
        if (!selection.recordSessionSelection
            || !signatureExpression.match(selection.currentInstanceSignature).hasMatch()
            || selection.currentInstanceSignature == QStringLiteral(".")
            || selection.currentInstanceSignature == QStringLiteral("..")
            || !nonceExpression.match(selection.nextLoginNonce).hasMatch()
            || !siblingEntrypoint(selection.nextLoginEntrypoint)
            || !siblingEntrypoint(selection.priorEntrypoint)
            || QDir(QFileInfo(selection.nextLoginEntrypoint).absolutePath()).dirName()
                != selection.nextLoginNonce) {
            addError(result.errors, QStringLiteral("$.sessionSelection"),
                     QStringLiteral("renderer.invalid-session-selection"),
                     QStringLiteral("Session selection must bind an exact instance and distinct immutable sibling generation entrypoints."));
        }
    }

    const auto canonicalState = Hyprland::serializeDesiredState(state);
    const auto reparsed = Hyprland::parseDesiredState(
        QByteArrayView(canonicalState), catalog, actionCatalog
    );
    if (!reparsed) {
        result.errors.append(reparsed.errors);
    } else if (*reparsed.value != state) {
        addError(result.errors, QStringLiteral("$"),
                 QStringLiteral("renderer.unvalidated-state"),
                 QStringLiteral("The desired state is not the canonical strict-parser product."));
    }
    if (state.readOnly || state.opaqueFutureDocument) {
        addError(result.errors, QStringLiteral("$"),
                 QStringLiteral("renderer.read-only-state"),
                 QStringLiteral("A compatibility-preserved read-only state cannot be rendered."));
    }
    if (!result.errors.isEmpty()) {
        return result;
    }

    auto payload = renderSemanticLuaPayload(
        state,
        catalog,
        actionCatalog,
        true,
        result.errors
    );
    if (!payload) {
        return result;
    }

    RenderedGeneration rendered;
    rendered.snapshotDigest = sha256(canonicalState);
    rendered.activationNonce = activationNonce;
    rendered.createdAt = QString::fromLatin1(createdAtString(createdAtUtc));
    rendered.activationRequirement = payload->activationRequirement;
    const auto header = managedHeader(userCustomPath);
    for (auto iterator = payload->moduleBodies.constBegin();
         iterator != payload->moduleBodies.constEnd(); ++iterator) {
        GeneratedFile file{
            .path = iterator.key(),
            .contents = header + iterator.value(),
        };
        file.size = static_cast<quint64>(file.contents.size());
        file.sha256 = sha256(file.contents);
        rendered.files.insert(file.path, std::move(file));
    }

    QByteArray loader = header;
    loader += "local function hyprshelld_is_verifier()\n";
    loader += "    local cmdline = io.open(\"/proc/self/cmdline\", \"rb\")\n";
    loader += "    if not cmdline then return true end\n";
    loader += "    local arguments = cmdline:read(\"*a\")\n";
    loader += "    local closed = cmdline:close()\n";
    loader += "    if not arguments or not closed then return true end\n";
    loader += "    if #arguments == 0 or string.byte(arguments, -1) ~= 0 then return true end\n";
    loader += "    local parsed = 0\n";
    loader += "    for argument in string.gmatch(arguments, \"([^%z]+)%z\") do\n";
    loader += "        parsed = parsed + 1\n";
    loader += "        if argument == \"--verify-config\" then return true end\n";
    loader += "    end\n";
    loader += "    return parsed == 0\n";
    loader += "end\n\n";
    loader += "local function hyprshelld_read_bounded(path)\n";
    loader += "    local file = io.open(path, \"rb\")\n";
    loader += "    if not file then return nil end\n";
    loader += "    local bytes = file:read(4097)\n";
    loader += "    local closed = file:close()\n";
    loader += "    if not bytes or not closed or #bytes > 4096 then return nil end\n";
    loader += "    return bytes\n";
    loader += "end\n\n";
    loader += "local function hyprshelld_runtime_ready()\n";
    loader += "    local runtime = os.getenv(\"XDG_RUNTIME_DIR\")\n";
    loader += "    local signature = os.getenv(\"HYPRLAND_INSTANCE_SIGNATURE\")\n";
    loader += "    if not runtime or not signature or #runtime == 0 or #runtime > 4096 then return false end\n";
    loader += "    if string.sub(runtime, 1, 1) ~= \"/\" or string.find(runtime, \"//\", 1, true) then return false end\n";
    loader += "    if #runtime > 1 and string.sub(runtime, -1) == \"/\" then return false end\n";
    loader += "    for part in string.gmatch(runtime, \"[^/]+\") do\n";
    loader += "        if part == \".\" or part == \"..\" then return false end\n";
    loader += "    end\n";
    loader += "    if #signature == 0 or #signature > 192 or signature == \".\" or signature == \"..\" then return false end\n";
    loader += "    if string.find(signature, \"[^A-Za-z0-9_.-]\") then return false end\n";
    loader += "    local stat = hyprshelld_read_bounded(\"/proc/self/stat\")\n";
    loader += "    if not stat then return false end\n";
    loader += "    local pid = string.match(stat, \"^(%d+) %(\")\n";
    loader += "    if not pid or string.sub(pid, 1, 1) == \"0\" then return false end\n";
    loader += "    local lock = hyprshelld_read_bounded(runtime .. \"/hypr/\" .. signature .. \"/hyprland.lock\")\n";
    loader += "    if not lock then return false end\n";
    loader += "    local lock_pid = string.match(lock, \"^(%d+)\\n\")\n";
    loader += "    return lock_pid == pid\n";
    loader += "end\n\n";
    if (selection.recordSessionSelection) {
        loader += sessionSelectionPrelude(selection, generationRoot, activationNonce);
    }
    loader += "hl.on(\"config.reloaded\", function()\n";
    loader += "    if hyprshelld_is_verifier() or not hyprshelld_runtime_ready() then return end\n";
    loader += "    hl.dispatch(hl.dsp.event(";
    loader += luaString(QStringLiteral("hyprshelld:") + activationNonce);
    loader += "))\nend)\n\n";
    for (const auto &path : modulePaths) {
        loader += "require(";
        loader += luaString(QDir(generationRoot).filePath(path));
        loader += ")\n";
    }
    loader += "require(";
    loader += luaString(userCustomPath);
    loader += ")\n";
    if (selection.recordSessionSelection) {
        loader += sessionSelectionCompletion(activationNonce);
    }
    GeneratedFile entrypoint{
        .path = rendered.entrypoint,
        .contents = loader,
    };
    entrypoint.size = static_cast<quint64>(entrypoint.contents.size());
    entrypoint.sha256 = sha256(entrypoint.contents);
    rendered.files.insert(entrypoint.path, std::move(entrypoint));

    QJsonObject files;
    for (auto iterator = rendered.files.constBegin();
         iterator != rendered.files.constEnd(); ++iterator) {
        files.insert(iterator.key(), QJsonObject{
            {QStringLiteral("sha256"), iterator->sha256},
            {QStringLiteral("size"), static_cast<qint64>(iterator->size)},
        });
    }
    QJsonObject compatible{
        {QStringLiteral("major"), static_cast<qint64>(catalog.hyprland.major)},
        {QStringLiteral("minor"), static_cast<qint64>(catalog.hyprland.minor)},
        {QStringLiteral("reviewedVersion"), Hyprland::toString(catalog.hyprland.reviewedVersion)},
        {QStringLiteral("minimumPatch"), static_cast<qint64>(catalog.hyprland.minimumPatch)},
    };
    if (catalog.hyprland.maximumPatch) {
        compatible.insert(QStringLiteral("maximumPatch"),
                          static_cast<qint64>(*catalog.hyprland.maximumPatch));
    } else {
        compatible.insert(QStringLiteral("maximumPatch"), QJsonValue::Null);
    }
    QJsonObject manifestWithoutGeneration{
        {QStringLiteral("formatVersion"), 1},
        {QStringLiteral("contractVersion"), 1},
        {QStringLiteral("snapshotDigest"), rendered.snapshotDigest},
        {QStringLiteral("catalogDigest"), state.catalogDigest},
        {QStringLiteral("actionCatalogDigest"), state.actionCatalogDigest},
        {QStringLiteral("revision"), QString::number(state.revision)},
        {QStringLiteral("targetHyprland"), state.targetHyprland},
        {QStringLiteral("compatibleHyprland"), compatible},
        {QStringLiteral("rendererVersion"), static_cast<qint64>(currentRendererVersion)},
        {QStringLiteral("activationNonce"), activationNonce},
        {QStringLiteral("createdAt"), rendered.createdAt},
        {QStringLiteral("entrypoint"), rendered.entrypoint},
        {QStringLiteral("files"), files},
    };
    rendered.generation = sha256(
        Hyprland::JsonSupport::canonicalJson(manifestWithoutGeneration)
    );
    rendered.manifest = manifestWithoutGeneration;
    rendered.manifest.insert(QStringLiteral("generation"), rendered.generation);
    rendered.manifestBytes = Hyprland::JsonSupport::canonicalJson(rendered.manifest);
    rendered.manifestBytes.append('\n');
    result.value = std::move(rendered);
    return result;
}

DormantRenderResultV2 renderDormantGenerationV2(
    const Hyprland::DesiredStateV2 &state,
    const Hyprland::Catalog &catalogV2,
    const Hyprland::ActionCatalog &actionCatalogV2,
    const QString &generationRoot,
    const QString &userCustomPath,
    const QString &activationNonce,
    const QDateTime &createdAtUtc
)
{
    DormantRenderResultV2 result;
    if (!safeAbsolutePath(generationRoot)) {
        addError(
            result.errors,
            QStringLiteral("$.generationRoot"),
            QStringLiteral("renderer-v2.invalid-path"),
            QStringLiteral(
                "The immutable generation root must be a clean absolute path."
            )
        );
    }
    if (!safeAbsolutePath(userCustomPath)) {
        addError(
            result.errors,
            QStringLiteral("$.userCustomPath"),
            QStringLiteral("renderer-v2.invalid-path"),
            QStringLiteral("The user custom path must be a clean absolute path.")
        );
    }
    const auto cleanGenerationPrefix = generationRoot + QLatin1Char('/');
    if (safeAbsolutePath(generationRoot)
        && (userCustomPath == generationRoot
            || userCustomPath.startsWith(cleanGenerationPrefix))) {
        addError(
            result.errors,
            QStringLiteral("$.userCustomPath"),
            QStringLiteral("renderer-v2.custom-inside-generation"),
            QStringLiteral(
                "The user-owned custom file must remain outside the immutable generation tree."
            )
        );
    }
    if (!Hyprland::isCanonicalAuthorityId(activationNonce)) {
        addError(
            result.errors,
            QStringLiteral("$.activationNonce"),
            QStringLiteral("renderer-v2.invalid-nonce"),
            QStringLiteral(
                "The activation nonce must be exactly 32 lowercase hexadecimal characters and cannot be all zero."
            )
        );
    }
    if (safeAbsolutePath(generationRoot)
        && QDir(generationRoot).dirName() != activationNonce) {
        addError(
            result.errors,
            QStringLiteral("$.generationRoot"),
            QStringLiteral("renderer-v2.generation-root-mismatch"),
            QStringLiteral(
                "The immutable generation directory must be keyed by the activation nonce."
            )
        );
    }
    if (!createdAtUtc.isValid()) {
        addError(
            result.errors,
            QStringLiteral("$.createdAt"),
            QStringLiteral("renderer-v2.invalid-time"),
            QStringLiteral("A valid UTC creation instant is required.")
        );
    }

    const auto canonicalStateResult =
        Hyprland::serializeDormantDesiredStateV2(state);
    if (!canonicalStateResult) {
        result.errors.append(canonicalStateResult.errors);
    }

    Hyprland::ValidationResult<Hyprland::DesiredStateV2> reparsed;
    if (canonicalStateResult) {
        reparsed = Hyprland::parseDormantDesiredStateV2(
            QByteArrayView(*canonicalStateResult.value),
            catalogV2,
            actionCatalogV2
        );
        if (!reparsed) {
            result.errors.append(reparsed.errors);
        } else if (*reparsed.value != state) {
            addError(
                result.errors,
                QStringLiteral("$"),
                QStringLiteral("renderer-v2.unvalidated-state"),
                QStringLiteral(
                    "The dormant v2 desired state is not the canonical strict-parser product."
                )
            );
        }
    }
    if (state.semanticState.readOnly
        || state.semanticState.opaqueFutureDocument) {
        addError(
            result.errors,
            QStringLiteral("$"),
            QStringLiteral("renderer-v2.read-only-state"),
            QStringLiteral(
                "A compatibility-preserved read-only state cannot be rendered."
            )
        );
    }
    if (!result.errors.isEmpty()) {
        return result;
    }

    auto canonicalState = *canonicalStateResult.value;
    if (!canonicalState.endsWith('\n')) {
        addError(
            result.errors,
            QStringLiteral("$"),
            QStringLiteral("renderer-v2.invalid-canonical-state"),
            QStringLiteral(
                "The dormant v2 serializer must terminate canonical JSON with one newline."
            )
        );
        return result;
    }
    canonicalState.chop(1);

    auto payload = renderSemanticLuaPayload(
        reparsed.value->semanticState,
        catalogV2,
        actionCatalogV2,
        false,
        result.errors
    );
    if (!payload) {
        return result;
    }

    DormantRenderedGenerationV2 rendered;
    rendered.authorityId = state.authorityId;
    rendered.snapshotDigest = sha256(canonicalState);
    rendered.sourceManifestDigest = catalogV2.sourceManifestDigest;
    rendered.activationNonce = activationNonce;
    rendered.createdAt = QString::fromLatin1(createdAtString(createdAtUtc));
    rendered.activationRequirement = payload->activationRequirement;
    const auto header = managedHeader(userCustomPath);
    for (auto iterator = payload->moduleBodies.constBegin();
         iterator != payload->moduleBodies.constEnd(); ++iterator) {
        GeneratedFile file{
            .path = iterator.key(),
            .contents = header + iterator.value(),
        };
        file.size = static_cast<quint64>(file.contents.size());
        file.sha256 = sha256(file.contents);
        rendered.files.insert(file.path, std::move(file));
    }

    QByteArray loader = header;
    loader += "local function hyprshelld_is_verifier()\n";
    loader += "    local cmdline = io.open(\"/proc/self/cmdline\", \"rb\")\n";
    loader += "    if not cmdline then return true end\n";
    loader += "    local arguments = cmdline:read(\"*a\")\n";
    loader += "    local closed = cmdline:close()\n";
    loader += "    if not arguments or not closed then return true end\n";
    loader += "    if #arguments == 0 or string.byte(arguments, -1) ~= 0 then return true end\n";
    loader += "    local parsed = 0\n";
    loader += "    for argument in string.gmatch(arguments, \"([^%z]+)%z\") do\n";
    loader += "        parsed = parsed + 1\n";
    loader += "        if argument == \"--verify-config\" then return true end\n";
    loader += "    end\n";
    loader += "    return parsed == 0\n";
    loader += "end\n\n";
    loader += "local function hyprshelld_read_bounded(path)\n";
    loader += "    local file = io.open(path, \"rb\")\n";
    loader += "    if not file then return nil end\n";
    loader += "    local bytes = file:read(4097)\n";
    loader += "    local closed = file:close()\n";
    loader += "    if not bytes or not closed or #bytes > 4096 then return nil end\n";
    loader += "    return bytes\n";
    loader += "end\n\n";
    loader += "local function hyprshelld_runtime_ready()\n";
    loader += "    local runtime = os.getenv(\"XDG_RUNTIME_DIR\")\n";
    loader += "    local signature = os.getenv(\"HYPRLAND_INSTANCE_SIGNATURE\")\n";
    loader += "    if not runtime or not signature or #runtime == 0 or #runtime > 4096 then return false end\n";
    loader += "    if string.sub(runtime, 1, 1) ~= \"/\" or string.find(runtime, \"//\", 1, true) then return false end\n";
    loader += "    if #runtime > 1 and string.sub(runtime, -1) == \"/\" then return false end\n";
    loader += "    for part in string.gmatch(runtime, \"[^/]+\") do\n";
    loader += "        if part == \".\" or part == \"..\" then return false end\n";
    loader += "    end\n";
    loader += "    if #signature == 0 or #signature > 192 or signature == \".\" or signature == \"..\" then return false end\n";
    loader += "    if string.find(signature, \"[^A-Za-z0-9_.-]\") then return false end\n";
    loader += "    local stat = hyprshelld_read_bounded(\"/proc/self/stat\")\n";
    loader += "    if not stat then return false end\n";
    loader += "    local pid = string.match(stat, \"^(%d+) %(\")\n";
    loader += "    if not pid or string.sub(pid, 1, 1) == \"0\" then return false end\n";
    loader += "    local lock = hyprshelld_read_bounded(runtime .. \"/hypr/\" .. signature .. \"/hyprland.lock\")\n";
    loader += "    if not lock then return false end\n";
    loader += "    local lock_pid = string.match(lock, \"^(%d+)\\n\")\n";
    loader += "    return lock_pid == pid\n";
    loader += "end\n\n";
    loader += "hl.on(\"config.reloaded\", function()\n";
    loader += "    if hyprshelld_is_verifier() or not hyprshelld_runtime_ready() then return end\n";
    loader += "    hl.dispatch(hl.dsp.event(";
    loader += luaString(QStringLiteral("hyprshelld:") + activationNonce);
    loader += "))\nend)\n\n";
    for (const auto &path : modulePaths) {
        loader += "require(";
        loader += luaString(QDir(generationRoot).filePath(path));
        loader += ")\n";
    }
    loader += "require(";
    loader += luaString(userCustomPath);
    loader += ")\n";
    GeneratedFile entrypoint{
        .path = rendered.entrypoint,
        .contents = loader,
    };
    entrypoint.size = static_cast<quint64>(entrypoint.contents.size());
    entrypoint.sha256 = sha256(entrypoint.contents);
    rendered.files.insert(entrypoint.path, std::move(entrypoint));

    QJsonObject files;
    for (auto iterator = rendered.files.constBegin();
         iterator != rendered.files.constEnd(); ++iterator) {
        files.insert(
            iterator.key(),
            QJsonObject{
                {QStringLiteral("sha256"), iterator->sha256},
                {
                    QStringLiteral("size"),
                    static_cast<qint64>(iterator->size),
                },
            }
        );
    }
    const QJsonObject compatible{
        {QStringLiteral("major"), static_cast<qint64>(catalogV2.hyprland.major)},
        {QStringLiteral("minor"), static_cast<qint64>(catalogV2.hyprland.minor)},
        {
            QStringLiteral("reviewedVersion"),
            Hyprland::toString(catalogV2.hyprland.reviewedVersion),
        },
        {
            QStringLiteral("minimumPatch"),
            static_cast<qint64>(catalogV2.hyprland.minimumPatch),
        },
        {
            QStringLiteral("maximumPatch"),
            static_cast<qint64>(*catalogV2.hyprland.maximumPatch),
        },
    };
    QJsonObject manifestWithoutGeneration{
        {
            QStringLiteral("formatVersion"),
            static_cast<qint64>(dormantGenerationV2FormatVersion),
        },
        {
            QStringLiteral("contractVersion"),
            static_cast<qint64>(dormantGenerationV2ContractVersion),
        },
        {QStringLiteral("authorityId"), rendered.authorityId},
        {QStringLiteral("snapshotDigest"), rendered.snapshotDigest},
        {
            QStringLiteral("sourceManifestDigest"),
            rendered.sourceManifestDigest,
        },
        {
            QStringLiteral("catalogDigest"),
            reparsed.value->semanticState.catalogDigest,
        },
        {
            QStringLiteral("actionCatalogDigest"),
            reparsed.value->semanticState.actionCatalogDigest,
        },
        {
            QStringLiteral("revision"),
            QString::number(reparsed.value->semanticState.revision),
        },
        {
            QStringLiteral("targetHyprland"),
            reparsed.value->semanticState.targetHyprland,
        },
        {QStringLiteral("compatibleHyprland"), compatible},
        {
            QStringLiteral("rendererVersion"),
            static_cast<qint64>(dormantRendererV2Version),
        },
        {QStringLiteral("activationNonce"), activationNonce},
        {QStringLiteral("createdAt"), rendered.createdAt},
        {QStringLiteral("entrypoint"), rendered.entrypoint},
        {QStringLiteral("files"), files},
    };
    rendered.generation = sha256(
        Hyprland::JsonSupport::canonicalJson(manifestWithoutGeneration)
    );
    rendered.manifest = manifestWithoutGeneration;
    rendered.manifest.insert(
        QStringLiteral("generation"), rendered.generation
    );
    rendered.manifestBytes =
        Hyprland::JsonSupport::canonicalJson(rendered.manifest);
    rendered.manifestBytes.append('\n');
    result.value = std::move(rendered);
    return result;
}

} // namespace HyprShelld::Compositor
