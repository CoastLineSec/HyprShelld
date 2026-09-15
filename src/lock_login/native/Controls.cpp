#include "Controls.hpp"
#include "ControlsModel.hpp"
#include "src/config/ConfigManager.hpp"
#include "src/config/ConfigDataValues.hpp"
#include "src/core/Output.hpp"
#include "src/core/Seat.hpp"
#include "src/core/hyprlock.hpp"
#include "src/renderer/Renderer.hpp"
#include "src/renderer/widgets/Label.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <map>
#include <linux/input-event-codes.h>
#include <fcntl.h>
#include <spawn.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef HSD_CONTROL_HELPER
#define HSD_CONTROL_HELPER "/usr/libexec/hyprshelld/hyprshelld-lock-control"
#endif
extern char **environ;
namespace HsdControls {
#ifdef HYPRLOGIN_VERSION
static Controller controller(true);
static constexpr const char* target = "login";
#else
static Controller controller(false);
static constexpr const char* target = "lock";
#endif
struct Item { Focus focus; CBox box; ASP<CLabel> label; };
struct View {
    Vector2D viewport;
    CBox statusBox;
    std::vector<Item> row, confirmation;
    ASP<CLabel> heading, hint, status, secondaryStatus;
    Hyprlang::INT foreground = 0xffeceff4, background = 0xff1d2b38, primary = 0xff00cfe6;
    std::string family = "sans-serif", stamp;
    int fontSize = 11;
    bool enabled = false;
};
static std::map<OUTPUTID, View> views;
static ASP<CTimer> timer;
static pid_t child = -1;
static int pipeFd = -1;
static std::string reply;
static auto deadline = std::chrono::steady_clock::now();
static auto nextProbe = std::chrono::steady_clock::now();
static std::string audio = "Audio unavailable";
static std::string result;

static ASP<CLabel> label(const SP<COutput>& output, const std::string& text, Vector2D position, const View& view, int size = 0, Vector2D maximum = {}) {
    const double scale = output->m_sessionLockSurface ? output->m_sessionLockSurface->fractionalScale : 1.0;
    CLayoutValueData layout;
    layout.m_vValues = position;
    std::unordered_map<std::string, std::any> props{
        {"position", static_cast<void*>(&layout)}, {"text", Hyprlang::STRING{text.c_str()}},
        {"font_family", Hyprlang::STRING{view.family.c_str()}}, {"font_size", Hyprlang::INT{static_cast<int>(std::lround((size ? size : view.fontSize) * scale))}},
        {"color", view.foreground}, {"halign", Hyprlang::STRING{"center"}}, {"valign", Hyprlang::STRING{"center"}},
        {"rotate", Hyprlang::FLOAT{0}}, {"text_align", Hyprlang::STRING{"center"}}, {"onclick", Hyprlang::STRING{""}},
        {"hide_when_empty", Hyprlang::INT{0}}, {"shadow_size", Hyprlang::INT{0}}, {"shadow_passes", Hyprlang::INT{0}},
        {"shadow_color", Hyprlang::INT{0}}, {"shadow_boost", Hyprlang::FLOAT{1}}};
    if (maximum.x > 0 && maximum.y > 0) props.emplace("hsd_max_size", maximum);
    auto item = makeAtomicShared<CLabel>();
    item->registerSelf(item);
    item->configure(props, output);
    return item;
}
static std::string escape(std::string text) {
    std::string safe;
    for (const unsigned char c : text) {
        if (c == '&') safe += "&amp;";
        else if (c == '<') safe += "&lt;";
        else if (c == '>') safe += "&gt;";
        else if (c >= 32 && c != 127) safe += static_cast<char>(c);
    }
    return safe;
}
static std::string statusText() {
    std::string layout = "Keyboard unavailable";
    if (g_pSeatManager->m_pXKBKeymap && g_pSeatManager->m_pXKBState) {
        const auto current = xkb_state_serialize_layout(g_pSeatManager->m_pXKBState, XKB_STATE_LAYOUT_EFFECTIVE);
        const char* name = xkb_keymap_layout_get_name(g_pSeatManager->m_pXKBKeymap, current);
        if (name) layout = escape(std::string(name).substr(0, 80));
        if (xkb_state_mod_name_is_active(g_pSeatManager->m_pXKBState, XKB_MOD_NAME_CAPS, XKB_STATE_MODS_LOCKED)) layout = "CAPS LOCK · " + layout;
    }
#ifdef HYPRLOGIN_VERSION
    return layout + "\nAudio unavailable before sign-in";
#else
    return layout + "\n" + audio;
#endif
}
static void stopChild() {
    if (child > 0) { kill(-child, SIGKILL); while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {} }
    child = -1;
    if (pipeFd >= 0) close(pipeFd);
    pipeFd = -1;
    controller.busy = false;
}
static void start(const char* action) {
    if (child > 0) return;
    int pipes[2];
    if (pipe2(pipes, O_CLOEXEC | O_NONBLOCK) != 0) return;
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, pipes[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&files, pipes[0]);
    posix_spawn_file_actions_addclose(&files, pipes[1]);
    posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);
    char* arguments[]{const_cast<char*>(HSD_CONTROL_HELPER), const_cast<char*>(target), const_cast<char*>(action), nullptr};
    const int error = posix_spawn(&child, HSD_CONTROL_HELPER, &files, &attributes, arguments, environ);
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&attributes);
    close(pipes[1]);
    if (error != 0) { close(pipes[0]); child = -1; controller.enabled.fill(false); result = "Controls unavailable"; return; }
    pipeFd = pipes[0];
    reply.clear();
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    controller.busy = std::string_view(action) != "status";
}
static void poll() {
    if (child < 0) return;
    char buffer[128];
    ssize_t length;
    while ((length = read(pipeFd, buffer, sizeof(buffer))) > 0) {
        reply.append(buffer, static_cast<size_t>(length));
        if (reply.size() > 128) { stopChild(); controller.enabled.fill(false); return; }
    }
    int status = 0;
    const pid_t done = waitpid(child, &status, WNOHANG);
    if (done == child) {
        close(pipeFd); pipeFd = -1; child = -1; controller.busy = false;
        char powers[4]{};
        int sound = 0, volume = 0, muted = 0, outcome = 0, count = 0;
        const bool valid = WIFEXITED(status) && WEXITSTATUS(status) == 0
            && std::sscanf(reply.c_str(), "HSD1 %3[01] %d %d %d %d\n%n", powers, &sound, &volume, &muted, &outcome, &count) == 5
            && count == static_cast<int>(reply.size()) && std::strlen(powers) == 3
            && sound >= 0 && sound <= 1 && volume >= 0 && volume <= 2000 && muted >= 0 && muted <= 1 && outcome >= 0 && outcome <= 2;
        controller.enabled.fill(false);
        if (valid) {
            for (int i = 0; i < 3; ++i) controller.enabled[i] = powers[i] == '1';
#ifndef HYPRLOGIN_VERSION
            for (int i = 3; i < 6; ++i) controller.enabled[i] = sound;
#endif
            audio = sound ? muted ? "Muted" : "Volume " + std::to_string(volume) + "%" : "Audio unavailable";
            if (outcome == 1) result = "Request sent";
            if (outcome == 2) result = "Unavailable or denied\nNo authorization prompt";
        } else { audio = "Audio unavailable"; result = "Controls unavailable"; }
        nextProbe = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    } else if (std::chrono::steady_clock::now() >= deadline) {
        stopChild(); controller.enabled.fill(false); result = "Controls unavailable";
        nextProbe = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    }
}
static void tick() {
    poll();
    if (child < 0 && std::chrono::steady_clock::now() >= nextProbe) { result.clear(); start("status"); }
    g_pHyprlock->renderAllOutputs();
    timer = g_pHyprlock->addTimer(std::chrono::milliseconds(500), [](ASP<CTimer>, void*) { tick(); }, nullptr);
}
static void dispatch() {
    if (!controller.action) return;
    const char* actions[]{"suspend", "reboot", "poweroff", "mute", "volume-down", "volume-up"};
    const int index = static_cast<int>(*controller.action) - 2;
    controller.action.reset();
    if (child > 0 && !controller.busy) stopChild();
    if (index >= 0 && index < 6 && child < 0) { result = "Working…"; start(actions[index]); }
}
static View& viewFor(const SP<COutput>& output) {
    const auto viewport = output->getViewport();
    std::string stamp = statusText() + result + std::to_string(static_cast<int>(controller.focus))
        + (controller.pending ? std::to_string(static_cast<int>(*controller.pending)) : "none");
    for (const bool available : controller.enabled) stamp += available ? '1' : '0';
    stamp += controller.busy ? '1' : '0';
    if (views.contains(output->m_ID) && views.at(output->m_ID).viewport == viewport && views.at(output->m_ID).stamp == stamp) return views.at(output->m_ID);
    views.erase(output->m_ID);
    auto& view = views[output->m_ID]; view.viewport = viewport; view.stamp = stamp;
    std::optional<CConfigManager::SWidgetConfig> config;
    for (const auto& item : g_pConfigManager->getHsdControls()) {
        if (item.monitor == output->stringPort) { config = item; break; }
        if (item.monitor.empty()) config = item;
    }
    if (!config) return view;
    view.enabled = true;
    const auto& values = config->values;
    view.foreground = std::any_cast<Hyprlang::INT>(values.at("foreground"));
    view.background = std::any_cast<Hyprlang::INT>(values.at("background"));
    view.primary = std::any_cast<Hyprlang::INT>(values.at("primary"));
    view.family = std::any_cast<Hyprlang::STRING>(values.at("font_family"));
    view.fontSize = std::clamp(static_cast<int>(std::any_cast<Hyprlang::INT>(values.at("font_size"))), 8, 16);
    const auto size = static_cast<CLayoutValueData*>(std::any_cast<void*>(values.at("size")))->m_vValues;
    const auto position = static_cast<CLayoutValueData*>(std::any_cast<void*>(values.at("position")))->m_vValues;
    const std::string halign = std::any_cast<Hyprlang::STRING>(values.at("halign"));
    const std::string valign = std::any_cast<Hyprlang::STRING>(values.at("valign"));
    const double scale = output->m_sessionLockSurface ? output->m_sessionLockSurface->fractionalScale : 1.0;
    const double width = std::clamp(size.x * scale, 192.0 * scale, std::max(192.0 * scale, viewport.x - 16 * scale));
    const int columns = width < 384 * scale ? 3 : 6;
    const double height = (columns == 3 ? 132 : 84) * scale;
    double x = halign == "left" ? position.x * scale : halign == "right" ? viewport.x - width + position.x * scale : (viewport.x - width) / 2 + position.x * scale;
    double y = valign == "bottom" ? position.y * scale : valign == "top" ? viewport.y - height + position.y * scale : (viewport.y - height) / 2 + position.y * scale;
    x = std::clamp(x, 8 * scale, std::max(8 * scale, viewport.x - width - 8 * scale));
    y = std::clamp(y, 8 * scale, std::max(8 * scale, viewport.y - height - 8 * scale));
    const char* labels[]{"Sleep", "Restart", "Off", "Mute", "−", "+"};
    for (int i = 0; i < 6; ++i) {
        const double cell = width / columns;
        const CBox box{x + (i % columns) * cell + 4 * scale, y + height - 32 * scale - (i / columns + 1) * 48 * scale, cell - 8 * scale, 44 * scale};
        view.row.push_back({static_cast<Focus>(i + 2), box, label(output, labels[i], {box.x + box.w / 2 - viewport.x / 2, box.y + box.h / 2 - viewport.y / 2}, view, 0, {box.w - 8 * scale, box.h})});
    }
    std::string status = statusText();
    if (!result.empty()) status = result;
    else if (controller.focus >= Focus::Suspend && controller.focus <= Focus::Up && !controller.available(controller.focus))
        status = "Unavailable\nService, policy, or inhibitor";
    else if (controller.focus == Focus::Session) status = "Session selection\nUse Left and Right arrows";
    const auto separator = status.find('\n');
    view.status = label(output, status.substr(0, separator),
        {x + width / 2 - viewport.x / 2, y + height - 8 * scale - viewport.y / 2},
        view, 8, {width - 16 * scale, 16 * scale});
    if (separator != std::string::npos)
        view.secondaryStatus = label(output, status.substr(separator + 1),
            {x + width / 2 - viewport.x / 2, y + height - 24 * scale - viewport.y / 2},
            view, 8, {width - 16 * scale, 16 * scale});
    view.statusBox = {x, y + height - 32 * scale, width, 32 * scale};
    const double dialogWidth = std::min(460 * scale, viewport.x - 24 * scale);
    const double buttonWidth = (dialogWidth - 32 * scale) / 2;
    for (int i = 0; i < 2; ++i) {
        const CBox box{viewport.x / 2 - dialogWidth / 2 + 8 * scale + i * (buttonWidth + 16 * scale), viewport.y / 2 - 72 * scale, buttonWidth, 44 * scale};
        view.confirmation.push_back({i == 0 ? Focus::Cancel : Focus::Confirm, box, label(output, i == 0 ? "Cancel" : "Confirm", {box.x + box.w / 2 - viewport.x / 2, -50 * scale}, view, 0, {buttonWidth - 8 * scale, 44 * scale})});
    }
    const char* heading = controller.pending == Focus::Suspend ? "Sleep this computer?" : controller.pending == Focus::Reboot ? "Restart this computer?" : "Power off this computer?";
    view.heading = label(output, heading, {0.0, 52 * scale}, view, viewport.x < 400 * scale ? 12 : 18, {dialogWidth - 16 * scale, 48 * scale});
    view.hint = label(output, "Cancel is selected first.\nTab changes focus. Escape cancels.", {0.0, 2 * scale}, view, 10, {dialogWidth - 16 * scale, 44 * scale});
    if (!timer) {
        start("status");
        timer = g_pHyprlock->addTimer(std::chrono::milliseconds(500), [](ASP<CTimer>, void*) { tick(); }, nullptr);
    }
    return view;
}
static bool drawItem(const Item& item, const View& view, const IWidget::SRenderData& data) {
    const bool selected = controller.focus == item.focus;
    const bool available = item.focus == Focus::Session || item.focus == Focus::Cancel || item.focus == Focus::Confirm || controller.available(item.focus);
    auto body = item.box;
    g_pRenderer->renderRect(body, CHyprColor(view.background), 8);
    if (selected) { auto outer = body; outer.x -= 2; outer.y -= 2; outer.w += 4; outer.h += 4;
        g_pRenderer->renderBorder(outer, CGradientValueData(CHyprColor(view.primary)), 2, 10, data.opacity); }
    auto labelData = data; if (!available) labelData.opacity *= 0.55;
    return item.label->draw(labelData);
}
bool draw(const SP<COutput>& output, const IWidget::SRenderData& data) {
    if (!output) return false;
    auto& view = viewFor(output);
    if (!view.enabled) return false;
    g_pRenderer->renderRect(view.statusBox, CHyprColor(view.background), 8);
    bool pending = view.status->draw(data);
    if (view.secondaryStatus) pending = view.secondaryStatus->draw(data) || pending;
    for (const auto& item : view.row) pending = drawItem(item, view, data) || pending;
    if (controller.pending) {
        g_pRenderer->renderRect({0, 0, view.viewport.x, view.viewport.y}, CHyprColor(0xc0000000));
        const double scale = output->m_sessionLockSurface ? output->m_sessionLockSurface->fractionalScale : 1.0;
        const double width = std::min(480.0 * scale, view.viewport.x - 16 * scale);
        g_pRenderer->renderRect({view.viewport.x / 2 - width / 2, view.viewport.y / 2 - 96 * scale, width, 200 * scale}, CHyprColor(view.background), 16);
        pending = view.heading->draw(data) || pending; pending = view.hint->draw(data) || pending;
        for (const auto& item : view.confirmation) pending = drawItem(item, view, data) || pending;
    }
    return pending;
}
bool key(xkb_keysym_t sym, bool shift) {
    if (g_pConfigManager->getHsdControls().empty()) return false;
    Key input = Key::Other;
    if (sym == XKB_KEY_Tab) input = shift ? Key::BackTab : Key::Tab;
    else if (sym == XKB_KEY_ISO_Left_Tab) input = Key::BackTab;
    else if (sym == XKB_KEY_Left) input = Key::Left;
    else if (sym == XKB_KEY_Right) input = Key::Right;
    else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) input = Key::Enter;
    else if (sym == XKB_KEY_space) input = Key::Space;
    else if (sym == XKB_KEY_Escape) input = Key::Escape;
    const bool consumed = controller.key(input, true);
#ifdef HYPRLOGIN_VERSION
    if (controller.sessionDelta) g_pHyprlock->cycleSession(controller.sessionDelta);
#endif
    dispatch();
    return consumed;
}
void release(xkb_keysym_t sym) {
    if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) controller.key(Key::Enter, false);
    if (sym == XKB_KEY_space) controller.key(Key::Space, false);
}
bool click(const SP<COutput>& output, uint32_t button, bool down, const Vector2D& position) {
    if (!output) return controller.pending.has_value();
    auto& view = viewFor(output);
    if (!view.enabled) return false;
    const auto point = Vector2D{position.x, view.viewport.y - position.y};
    std::optional<Focus> hit;
    for (const auto& item : controller.pending ? view.confirmation : view.row) if (item.box.containsPoint(point)) { hit = item.focus; break; }
    const bool consumed = controller.pending.has_value() || hit.has_value();
    if (button != BTN_LEFT) return consumed;
    if (down) { controller.press(hit); if (hit) controller.focus = *hit; else if (!controller.pending) controller.focus = Focus::Input; }
    else controller.release(hit);
    dispatch();
    g_pHyprlock->renderAllOutputs();
    return consumed;
}
void remove(OUTPUTID id) { views.erase(id); controller.cancel(); }
void clear() { if (timer) timer->cancel(); timer.reset(); stopChild(); views.clear(); }
}
