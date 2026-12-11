#include "windowslogic.h"
#include <climits>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <map>

namespace {
void require(bool passed, const char *message)
{
    if (!passed) { std::cerr << message << '\n'; std::exit(1); }
}
void expectChord(WindowsNative::Action action, std::initializer_list<std::uint16_t> keys)
{
    const auto events = WindowsNative::chord(action);
    require(events.size() == keys.size() * 2, "incorrect chord size");
    std::size_t i = 0;
    for (const auto key : keys) {
        require(events[i].key == key && !events[i].up, "incorrect key-down order");
        const auto release = events[events.size() - 1 - i];
        require(release.key == key && release.up, "incorrect key-up order");
        require(events[i].extended == release.extended, "extended key mismatch");
        ++i;
    }
    // Every possible partial SendInput result must have exactly one release
    // for each injected key still held, with no duplicate or unrelated key-up.
    for (std::size_t prefix = 0; prefix <= events.size(); ++prefix) {
        std::map<std::uint16_t, int> held;
        for (std::size_t n = 0; n < prefix; ++n) held[events[n].key] += events[n].up ? -1 : 1;
        const auto cleanup = WindowsNative::releaseAfterPartial(events, prefix);
        for (const auto release : cleanup) {
            require(release.up && held[release.key] == 1, "cleanup released unrelated key");
            require(release.extended == WindowsNative::extendedKey(release.key), "cleanup lost extended flag");
            --held[release.key];
        }
        for (const auto &key : held) require(key.second == 0, "partial chord left a key held");
    }
    require(WindowsNative::releaseAfterPartial(events, events.size() + 100).empty(), "prefix overflow");
}
}
int main()
{
    using namespace WindowsNative;
    expectChord(Action::Back, {0x12, 0x25});
    expectChord(Action::Forward, {0x12, 0x27});
    expectChord(Action::Overview, {0x5b, 0x09});
    expectChord(Action::Desktop, {0x5b, 'D'});
    expectChord(Action::NextTab, {0x11, 0x09});
    expectChord(Action::Close, {0x12, 0x73});
    expectChord(Action::Minimize, {0x5b, 0x28});
    expectChord(Action::Restore, {0x5b, 0x28});
    expectChord(Action::Maximize, {0x5b, 0x26});
    expectChord(Action::Copy, {0x11, 'C'});
    expectChord(Action::Paste, {0x11, 'V'});
    expectChord(Action::SwitchInput, {0x5b, 0x20});
    expectChord(Action::VirtualKeyboard, {0x5b, 0x11, 'O'});
    require(chord(static_cast<Action>(999)).empty(), "invalid action emits input");
    const auto minimize = actionSequence(Action::Minimize, true);
    require(minimize.size() == 8 && !minimize[0].up && minimize[0].key == 0x5b &&
            minimize[3].up && minimize[3].key == 0x5b &&
            !minimize[4].up && minimize[4].key == 0x5b &&
            minimize[7].up && minimize[7].key == 0x5b, "maximized minimize sequence");
    require(actionSequence(Action::Minimize, false).size() == 4, "normal minimize sequence");
    require(actionSequence(Action::ToggleMaximize, true)[1].key == 0x28 &&
            actionSequence(Action::ToggleMaximize, false)[1].key == 0x26, "maximize toggle state");
    for (std::size_t prefix = 0; prefix <= minimize.size(); ++prefix) {
        std::map<std::uint16_t, int> held;
        for (std::size_t n = 0; n < prefix; ++n) held[minimize[n].key] += minimize[n].up ? -1 : 1;
        for (const auto event : releaseAfterPartial(minimize, prefix)) {
            require(event.up && held[event.key] == 1, "repeated chord cleanup released unrelated key");
            --held[event.key];
        }
        for (const auto &key : held) require(key.second == 0, "repeated chord left a key held");
    }

    require(extendedKey(0x25) && extendedKey(0x27) && extendedKey(0x28) &&
            extendedKey(0x26) && extendedKey(0x5b), "navigation extended flags missing");
    require(!extendedKey(0x12) && !extendedKey(0x11) && !extendedKey('V'), "unexpected extended flag");
    const auto cleanup = releaseAfterPartial(chord(Action::VirtualKeyboard), 3);
    require(cleanup.size() == 3 && cleanup[0].key == 'O' && cleanup[1].key == 0x11 &&
            cleanup[2].key == 0x5b, "cleanup must release in reverse order");
    require(volumeScalar(INT_MIN) == 0.0f && volumeScalar(INT_MAX) == 1.0f, "volume clamp");
    int percent = -1;
    for (int n = 0; n <= 100; ++n)
        require(volumePercent(volumeScalar(n), &percent) && percent == n, "volume round trip");
    require(volumePercent(0.504f, &percent) && percent == 50, "round down");
    require(volumePercent(0.506f, &percent) && percent == 51, "round up");
    for (const float invalid : {-0.01f, 1.01f, std::numeric_limits<float>::infinity(),
                                 -std::numeric_limits<float>::infinity(),
                                 std::numeric_limits<float>::quiet_NaN()}) {
        percent = 42;
        require(!volumePercent(invalid, &percent) && percent == 42, "invalid scalar changed output");
    }
    require(!volumePercent(0.5f, nullptr), "null volume output");
    std::cout << "Windows chord and volume policy passed\n";
}
