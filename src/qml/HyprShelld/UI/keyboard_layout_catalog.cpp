#include "keyboard_layout_catalog.h"

#include <QLocale>
#include <QStringList>

#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbregistry.h>

#include <limits>
#include <memory>

namespace HyprShelld {
namespace {

QString languages(rxkb_layout *layout)
{
    QStringList terms;
    for (auto *item = rxkb_layout_get_iso639_first(layout); item; item = rxkb_iso639_code_next(item)) {
        const auto code = QString::fromUtf8(rxkb_iso639_code_get_code(item));
        terms << code;
        const auto language = QLocale::codeToLanguage(code);
        if (language != QLocale::AnyLanguage && language != QLocale::C)
            terms << QLocale::languageToString(language);
    }
    return terms.join(' ');
}

QString legend(xkb_state *state, xkb_keycode_t code)
{
    if (code == XKB_KEYCODE_INVALID)
        return {};

    const xkb_keysym_t *symbols = nullptr;
    const int count = xkb_state_key_get_syms(state, code, &symbols);
    QString result;
    for (int i = 0; i < count; ++i) {
        const char32_t character = xkb_keysym_to_utf32(symbols[i]);
        if (QChar::isPrint(character)) {
            result += QString::fromUcs4(&character, 1);
        } else if (symbols[i] >= XKB_KEY_dead_grave && symbols[i] <= XKB_KEY_dead_ogonek) {
            // These consecutive dead keysyms have no direct Unicode output.
            constexpr auto accents = u"`´^~¯˘˙¨˚˝ˇ¸˛";
            result += accents[symbols[i] - XKB_KEY_dead_grave];
        }
    }
    return result;
}

QVariantMap keyLegends(xkb_keymap *keymap)
{
    const auto shift = xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_SHIFT);
    if (shift >= std::numeric_limits<xkb_mod_mask_t>::digits)
        return {};

    using State = std::unique_ptr<xkb_state, decltype(&xkb_state_unref)>;
    State base(xkb_state_new(keymap), xkb_state_unref);
    State shifted(xkb_state_new(keymap), xkb_state_unref);
    if (!base || !shifted)
        return {};
    xkb_state_update_mask(shifted.get(), xkb_mod_mask_t{1} << shift, 0, 0, 0, 0, 0);

    static constexpr const char *positions[] = {
        "TLDE", "AE01", "AE02", "AE03", "AE04", "AE05", "AE06", "AE07", "AE08", "AE09", "AE10", "AE11", "AE12",
        "AD01", "AD02", "AD03", "AD04", "AD05", "AD06", "AD07", "AD08", "AD09", "AD10", "AD11", "AD12", "BKSL",
        "AC01", "AC02", "AC03", "AC04", "AC05", "AC06", "AC07", "AC08", "AC09", "AC10", "AC11",
        "LSGT", "AB01", "AB02", "AB03", "AB04", "AB05", "AB06", "AB07", "AB08", "AB09", "AB10", "SPCE"
    };
    QVariantMap keys;
    for (const auto *position : positions) {
        const auto code = xkb_keymap_key_by_name(keymap, position);
        keys.insert(QString::fromLatin1(position), QVariantMap {
            {"base", legend(base.get(), code)}, {"shift", legend(shifted.get(), code)}
        });
    }
    return keys;
}

} // namespace

KeyboardLayoutCatalog::KeyboardLayoutCatalog(QObject *parent) : QObject(parent)
{
    // Only the packaged registry and symbols belong in the system layout chooser.
    const auto flags = static_cast<rxkb_context_flags>(RXKB_CONTEXT_NO_DEFAULT_INCLUDES
                                                       | RXKB_CONTEXT_LOAD_EXOTIC_RULES);
    std::unique_ptr<rxkb_context, decltype(&rxkb_context_unref)> registry(
        rxkb_context_new(flags), rxkb_context_unref);
    if (!registry || !rxkb_context_include_path_append(registry.get(), HYPRSHELLD_XKB_BASE)
        || !rxkb_context_parse(registry.get(), "evdev"))
        return;

    for (auto *model = rxkb_model_first(registry.get()); model; model = rxkb_model_next(model))
        models_.insert(QString::fromUtf8(rxkb_model_get_name(model)));

    for (auto *item = rxkb_layout_first(registry.get()); item; item = rxkb_layout_next(item)) {
        const auto code = QString::fromUtf8(rxkb_layout_get_name(item));
        const auto variant = QString::fromUtf8(rxkb_layout_get_variant(item));
        const auto name = QString::fromUtf8(rxkb_layout_get_description(item));
        // The registry includes a placeholder for a user-supplied symbols file.
        if (code.isEmpty() || code == "custom" || name.isEmpty() || names_.contains({code, variant}))
            continue;
        names_.insert({code, variant}, name);
        layouts_.append(QVariantMap{{"code", code}, {"variant", variant}, {"name", name},
                                    {"language", languages(item)}});
    }

    for (auto *group = rxkb_option_group_first(registry.get()); group; group = rxkb_option_group_next(group)) {
        for (auto *item = rxkb_option_first(group); item; item = rxkb_option_next(item)) {
            const auto id = QString::fromUtf8(rxkb_option_get_name(item));
            if (id.isEmpty() || options_.contains(id))
                continue;
            options_.insert(id);
            if (id.startsWith("grp:"))
                shortcuts_.append(QVariantMap{{"id", id}, {"name", QString::fromUtf8(rxkb_option_get_description(item))}});
        }
    }
}

QVariantMap KeyboardLayoutCatalog::preview(const QString &code, const QString &variant,
                                           const QString &model, const QString &options) const
{
    QVariantMap keys;
    const auto error = compile(code, variant, model, options, &keys, nullptr);
    return {{"name", names_.value({code, variant})}, {"keys", keys}, {"error", error}};
}

QVariantMap KeyboardLayoutCatalog::inspect(const QString &codes, const QString &variants,
                                           const QString &model, const QString &options) const
{
    QStringList names;
    const auto error = compile(codes, variants, model, options, nullptr, &names);
    return {{"names", names}, {"error", error}};
}

QString KeyboardLayoutCatalog::compile(const QString &codes, const QString &variants, const QString &model,
                                       const QString &options, QVariantMap *keys, QStringList *names) const
{
    if (codes.size() > 4096 || variants.size() > 4096 || options.size() > 4096)
        return tr("The keyboard settings exceed the size limit.");

    const auto groups = codes.split(',');
    const auto variantsByGroup = variants.split(',');
    if (groups.size() > 4 || (keys && groups.size() != 1))
        return tr("Choose one layout to preview and up to four to save.");
    if (variantsByGroup.size() > groups.size())
        return tr("A keyboard variant has no matching layout.");
    for (qsizetype i = 0; i < groups.size(); ++i) {
        if (!names_.contains({groups[i], variantsByGroup.value(i)}))
            return tr("A layout or variant is missing from the system keyboard catalog.");
    }
    if (!model.isEmpty() && !models_.contains(model))
        return tr("The system keyboard catalog does not include this model.");

    auto selected = options.split(',', Qt::SkipEmptyParts);
    for (auto &option : selected) {
        option = option.trimmed();
        if (!options_.contains(option))
            return tr("The system keyboard catalog does not include one or more options.");
    }

    const auto flags = static_cast<xkb_context_flags>(XKB_CONTEXT_NO_DEFAULT_INCLUDES
                                                      | XKB_CONTEXT_NO_ENVIRONMENT_NAMES);
    std::unique_ptr<xkb_context, decltype(&xkb_context_unref)> context(xkb_context_new(flags), xkb_context_unref);
    if (!context || !xkb_context_include_path_append(context.get(), HYPRSHELLD_XKB_BASE))
        return tr("System keyboard definitions are unavailable.");

    const auto modelName = model.isEmpty() ? QByteArray("pc105") : model.toUtf8();
    const auto layoutNames = codes.toUtf8();
    const auto variantNames = variants.toUtf8();
    const auto optionNames = selected.join(',').toUtf8();
    const xkb_rule_names rules{"evdev", modelName.constData(), layoutNames.constData(),
                               variantNames.constData(), optionNames.constData()};
    std::unique_ptr<xkb_keymap, decltype(&xkb_keymap_unref)> keymap(
        xkb_keymap_new_from_names(context.get(), &rules, XKB_KEYMAP_COMPILE_NO_FLAGS), xkb_keymap_unref);
    if (!keymap || xkb_keymap_num_layouts(keymap.get()) != groups.size())
        return tr("The system could not load all selected keyboard layouts together.");
    if (names) {
        for (xkb_layout_index_t i = 0; i < xkb_keymap_num_layouts(keymap.get()); ++i)
            names->append(QString::fromUtf8(xkb_keymap_layout_get_name(keymap.get(), i)));
    }
    if (keys) {
        *keys = keyLegends(keymap.get());
        if (keys->isEmpty())
            return tr("Could not preview this combination of keyboard settings.");
    }
    return {};
}

} // namespace HyprShelld
