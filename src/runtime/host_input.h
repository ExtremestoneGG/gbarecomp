// host_input.h — pure host-controller to GBA KEYINPUT conversion.
//
// This layer deliberately has no SDL dependency.  The window backend samples
// SDL and translates its standard button vocabulary into `pressed_buttons`;
// the stateful stick policy and active-low GBA register packing live here so
// they can be covered by a small deterministic unit test.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace gbarecomp {

constexpr std::uint16_t kGbaKeyinputReleased = 0x03FFu;

// SDL's standard GameController vocabulary is deliberately represented here
// without including SDL headers.  Its button/axis enum values are stable and
// are exactly what recomp-ui persists as `button:N` / `axis:N:+|-`.
constexpr std::size_t kHostControllerButtonCount = 32;
constexpr std::size_t kHostControllerAxisCount = 8;
constexpr std::int16_t kDefaultAxisPressThreshold = 16000;

enum class HostInputBindingKind : std::uint8_t {
    None,
    Button,
    AxisPositive,
    AxisNegative,
};

struct HostInputBinding {
    HostInputBindingKind kind = HostInputBindingKind::None;
    std::uint8_t index = 0;

    friend constexpr bool operator==(const HostInputBinding&,
                                     const HostInputBinding&) = default;
};

// Shipping GBA convenience: hold the standard SDL right trigger to engage
// Turbo, release it to return to normal speed. SDL GameController axis 5 is
// righttrigger for Xbox-style and the verified 8BitDo mapping.
inline constexpr HostInputBinding kDefaultTurboGamepadBinding{
    HostInputBindingKind::AxisPositive, 5u};

struct HostControllerSnapshot {
    bool connected = false;
    // Active-high SDL standard button bits (button enum value = bit index).
    std::uint32_t pressed_buttons = 0;
    // SDL standard axes: leftx, lefty, rightx, righty, lefttrigger,
    // righttrigger. Two spare entries keep malformed/newer fields bounded.
    std::array<std::int16_t, kHostControllerAxisCount> axes{};
};

// Parse recomp-ui's portable controller field. Canonical persisted forms are:
//   none | button:N | axis:N:+ | axis:N:-
// For hand-edited files we also accept SDL names (`a`, `leftshoulder`,
// `leftx-`, `righttrigger+`) and `button:<name>` / `axis:<name>:+|-`.
// Returns false for malformed or out-of-range fields and leaves `out`
// unchanged. `format_host_input_binding` always returns the canonical numeric
// form, so UI/runtime round trips never depend on localized display strings.
bool parse_host_input_binding(std::string_view text, HostInputBinding* out);
std::string format_host_input_binding(const HostInputBinding& binding);

bool host_input_binding_active(
    const HostInputBinding& binding,
    const HostControllerSnapshot& sample,
    std::int16_t axis_threshold = kDefaultAxisPressThreshold);

// Edge detector shared by every gamepad system action. Call update() once per
// input pump with an active-high bit mask; the return value contains only new
// presses. Level-triggered actions such as fast-forward inspect the active
// mask directly. Disconnect/hot-plug calls reset() so no stale edge survives.
class HostInputEdgeLatch {
public:
    std::uint32_t update(std::uint32_t active_mask) {
        const std::uint32_t rising = active_mask & ~previous_mask_;
        previous_mask_ = active_mask;
        return rising;
    }
    void reset() { previous_mask_ = 0; }
    std::uint32_t previous_mask() const { return previous_mask_; }

private:
    std::uint32_t previous_mask_ = 0;
};

// Hardware KEYINPUT bit order.  Values are bit indices, not masks.
enum class GbaButton : std::uint8_t {
    A = 0,
    B = 1,
    Select = 2,
    Start = 3,
    Right = 4,
    Left = 5,
    Up = 6,
    Down = 7,
    R = 8,
    L = 9,
};

constexpr std::uint16_t gba_button_mask(GbaButton button) {
    return static_cast<std::uint16_t>(
        std::uint16_t{1} << static_cast<std::uint8_t>(button));
}

enum class StickDirection : std::uint8_t {
    None,
    Right,
    Left,
    Up,
    Down,
};

struct HostGamepadSample {
    bool connected = false;
    // Active-high mask in GBA KEYINPUT bit order.  Bits above 9 are ignored.
    std::uint16_t pressed_buttons = 0;
    // SDL-compatible signed axis range: -32768..32767.
    std::int16_t left_x = 0;
    std::int16_t left_y = 0;
};

class GbaGamepadInput {
public:
    // Match Gen1Recomp's stick policy: engage beyond 50%, disengage only once
    // both axes are back below 30%.  The gap is intentional hysteresis.
    static constexpr int kAxisFullScale = 32768;
    static constexpr int kDefaultStickOnPercent = 50;
    static constexpr int kDefaultStickOffPercent = 30;

    // Returns an active-low, low-ten-bit GBA KEYINPUT value for this gamepad.
    // A disconnected sample also clears the remembered stick direction.
    std::uint16_t update(const HostGamepadSample& sample);
    void reset();
    // `press_percent` is clamped to 0..100.  Release is derived at 60% of
    // that value (50 -> 30), retaining the Gen1 hysteresis ratio.
    void set_deadzone_percent(int press_percent);

    StickDirection stick_direction() const { return stick_direction_; }
    int stick_on_percent() const { return stick_on_percent_; }
    int stick_off_percent() const { return stick_off_percent_; }

private:
    StickDirection stick_direction_ = StickDirection::None;
    int stick_on_percent_ = kDefaultStickOnPercent;
    int stick_off_percent_ = kDefaultStickOffPercent;
};

// Keyboard, gamepad, and any future source are additive in the native host:
// a key is pressed when any source clears its active-low bit.
constexpr std::uint16_t merge_gba_keyinput(std::uint16_t lhs,
                                           std::uint16_t rhs) {
    return static_cast<std::uint16_t>((lhs & rhs) & kGbaKeyinputReleased);
}

}  // namespace gbarecomp
