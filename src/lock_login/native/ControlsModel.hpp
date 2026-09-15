#pragma once
#include <algorithm>
#include <array>
#include <optional>
#include <vector>

namespace HsdControls {
enum class Focus { Input, Session, Suspend, Reboot, PowerOff, Mute, Down, Up, Cancel, Confirm };
enum class Key { Tab, BackTab, Left, Right, Enter, Space, Escape, Other };
class Controller {
public:
    explicit Controller(bool login = false) : login(login) {}
    Focus focus = Focus::Input;
    std::optional<Focus> pending, action;
    std::array<bool, 6> enabled{};
    int sessionDelta = 0;
    bool busy = false;
    bool key(Key input, bool down) {
        const unsigned bit = input == Key::Enter ? 1U : input == Key::Space ? 2U : 0U;
        if (!down) { held &= ~bit; return false; }
        if (bit && (held & bit)) return focus != Focus::Input || pending.has_value();
        held |= bit;
        sessionDelta = 0;
        if (input == Key::Tab || input == Key::BackTab) {
            if (pending) focus = focus == Focus::Cancel ? Focus::Confirm : Focus::Cancel;
            else {
                std::vector<Focus> order{Focus::Input};
                if (login) order.push_back(Focus::Session);
                for (int i = 0; i < 6; ++i) order.push_back(static_cast<Focus>(i + 2));
                const auto found = std::find(order.begin(), order.end(), focus);
                const auto index = found == order.end() ? 0 : static_cast<int>(found - order.begin());
                focus = order[(index + (input == Key::Tab ? 1 : static_cast<int>(order.size()) - 1)) % order.size()];
            }
            return true;
        }
        if (pending) {
            if (input == Key::Escape) cancel();
            else if (input == Key::Left) focus = Focus::Cancel;
            else if (input == Key::Right) focus = Focus::Confirm;
            else if (input == Key::Enter || input == Key::Space) activate(focus);
            return true;
        }
        if (focus == Focus::Input) return false;
        if (input == Key::Escape) focus = Focus::Input;
        else if (focus == Focus::Session && (input == Key::Left || input == Key::Right)) sessionDelta = input == Key::Left ? -1 : 1;
        else if (input == Key::Enter || input == Key::Space) activate(focus);
        return true;
    }
    void press(std::optional<Focus> target) { pressed = target; }
    void release(std::optional<Focus> target) { const auto origin = pressed; pressed.reset(); if (origin && origin == target) activate(*target); }
    void cancel() { pending.reset(); focus = Focus::Input; pressed.reset(); }
    bool available(Focus target) const { const int i = static_cast<int>(target) - 2; return !busy && i >= 0 && i < 6 && enabled[i]; }
    void activate(Focus target) {
        if (pending) {
            if (target == Focus::Confirm) { if (available(*pending)) action = pending; cancel(); }
            else if (target == Focus::Cancel) cancel();
        } else if (target == Focus::Input || target == Focus::Session) focus = target;
        else if (available(target)) {
            if (target <= Focus::PowerOff) { pending = target; focus = Focus::Cancel; }
            else action = target;
        }
    }
private:
    bool login;
    unsigned held = 0;
    std::optional<Focus> pressed;
};
}
