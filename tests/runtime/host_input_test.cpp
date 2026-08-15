#include "host_input.h"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace {

using gbarecomp::GbaButton;
using gbarecomp::GbaGamepadInput;
using gbarecomp::HostControllerSnapshot;
using gbarecomp::HostGamepadSample;
using gbarecomp::HostInputBinding;
using gbarecomp::HostInputBindingKind;
using gbarecomp::HostInputEdgeLatch;
using gbarecomp::StickDirection;
using gbarecomp::gba_button_mask;
using gbarecomp::kGbaKeyinputReleased;
using gbarecomp::kDefaultTurboGamepadBinding;

void check(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "host_input_tests: %s\n", message);
    std::exit(1);
}

std::uint16_t expected_pressed(GbaButton button) {
    return static_cast<std::uint16_t>(
        kGbaKeyinputReleased & ~gba_button_mask(button));
}

HostGamepadSample connected(std::uint16_t buttons = 0,
                            std::int16_t x = 0,
                            std::int16_t y = 0) {
    return {true, buttons, x, y};
}

HostInputBinding parse_binding(const char* text) {
    HostInputBinding binding;
    check(gbarecomp::parse_host_input_binding(text, &binding),
          "valid controller binding did not parse");
    return binding;
}

void test_binding_parser_round_trip() {
    const std::array<const char*, 8> canonical = {
        "none", "button:0", "button:20", "button:31",
        "axis:0:+", "axis:0:-", "axis:5:+", "axis:7:-",
    };
    for (const char* text : canonical) {
        const HostInputBinding binding = parse_binding(text);
        check(gbarecomp::format_host_input_binding(binding) == text,
              "canonical controller field did not round trip");
    }

    check(parse_binding(" A ") == HostInputBinding{
              HostInputBindingKind::Button, 0},
          "SDL button name alias did not parse");
    check(parse_binding("button:rightshoulder") == HostInputBinding{
              HostInputBindingKind::Button, 10},
          "named button field did not parse");
    check(parse_binding("leftx-") == HostInputBinding{
              HostInputBindingKind::AxisNegative, 0},
          "signed axis alias did not parse");
    check(parse_binding("axis:righttrigger:+") == HostInputBinding{
              HostInputBindingKind::AxisPositive, 5},
          "named trigger field did not parse");
    check(parse_binding("axis:triggerleft:+") == HostInputBinding{
              HostInputBindingKind::AxisPositive, 4},
          "reverse trigger-name alias did not parse");

    HostInputBinding sentinel{HostInputBindingKind::Button, 7};
    const std::array<const char*, 8> invalid = {
        "button:", "button:32", "button:nope", "axis:8:+",
        "axis:1", "axis:1:*", "leftx", "garbage",
    };
    for (const char* text : invalid) {
        HostInputBinding out = sentinel;
        check(!gbarecomp::parse_host_input_binding(text, &out),
              "malformed controller field parsed successfully");
        check(out == sentinel,
              "failed controller parse modified the destination");
    }
}

void test_binding_evaluation_and_edges() {
    HostControllerSnapshot sample;
    sample.connected = true;
    sample.pressed_buttons = (std::uint32_t{1} << 10);
    sample.axes[4] = 15999;
    sample.axes[5] = 20000;
    sample.axes[0] = -20000;

    check(gbarecomp::host_input_binding_active(
              parse_binding("button:10"), sample),
          "pressed controller button did not activate its binding");
    check(!gbarecomp::host_input_binding_active(
              parse_binding("button:9"), sample),
          "released controller button activated its binding");
    check(gbarecomp::host_input_binding_active(
              parse_binding("axis:5:+"), sample),
          "positive trigger did not activate its binding");
    check(kDefaultTurboGamepadBinding == parse_binding("righttrigger+") &&
              gbarecomp::host_input_binding_active(
                  kDefaultTurboGamepadBinding, sample),
          "shipping Turbo default is not the held right trigger");
    check(gbarecomp::host_input_binding_active(
              parse_binding("axis:0:-"), sample),
          "negative stick axis did not activate its binding");
    check(!gbarecomp::host_input_binding_active(
              parse_binding("axis:4:+"), sample),
          "axis activated below the default threshold");

    sample.connected = false;
    check(!gbarecomp::host_input_binding_active(
              parse_binding("button:10"), sample),
          "disconnected controller retained a button binding");

    HostInputEdgeLatch latch;
    check(latch.update(0x5u) == 0x5u,
          "first hotkey press did not produce rising edges");
    check(latch.update(0x5u) == 0,
          "held hotkeys repeated edge-triggered actions");
    check(latch.update(0x4u) == 0,
          "releasing one hotkey produced a press edge");
    check(latch.update(0x5u) == 0x1u,
          "re-press did not produce a new edge");
    latch.reset();
    check(latch.previous_mask() == 0,
          "hotplug reset retained stale hotkey state");
}

void test_all_buttons() {
    constexpr std::array<GbaButton, 10> buttons = {
        GbaButton::A, GbaButton::B, GbaButton::Select, GbaButton::Start,
        GbaButton::Right, GbaButton::Left, GbaButton::Up, GbaButton::Down,
        GbaButton::R, GbaButton::L,
    };
    for (GbaButton button : buttons) {
        GbaGamepadInput input;
        check(input.update(connected(gba_button_mask(button))) ==
                  expected_pressed(button),
              "a controller button did not clear its exact KEYINPUT bit");
    }

    GbaGamepadInput input;
    check(input.update(connected(0xFC00u)) == kGbaKeyinputReleased,
          "button bits above the GBA ten-bit register leaked into KEYINPUT");
}

void test_thresholds_and_hysteresis() {
    GbaGamepadInput input;

    // Exactly 50% does not engage; the policy says strictly past 50%.
    check(input.update(connected(0, 16384, 0)) == kGbaKeyinputReleased,
          "stick engaged at the 50% boundary");
    check(input.update(connected(0, 16385, 0)) ==
              expected_pressed(GbaButton::Right),
          "stick did not engage past 50%");

    // 9831/32768 is just above 30% and must retain the latched direction.
    check(input.update(connected(0, 9831, 0)) ==
              expected_pressed(GbaButton::Right),
          "stick released above the 30% off threshold");
    // 9830/32768 is just below 30% and releases.
    check(input.update(connected(0, 9830, 0)) == kGbaKeyinputReleased,
          "stick did not release below the 30% off threshold");

    check(input.update(connected(0, -16385, 0)) ==
              expected_pressed(GbaButton::Left),
          "negative X did not engage left");
    check(input.update(connected(0, 0, -16385)) ==
              expected_pressed(GbaButton::Up),
          "negative Y did not engage up");
    check(input.update(connected(0, 0, 16385)) ==
              expected_pressed(GbaButton::Down),
          "positive Y did not engage down");

    input.set_deadzone_percent(40);
    check(input.stick_on_percent() == 40 && input.stick_off_percent() == 24,
          "configured deadzone did not retain the 60% release ratio");
    check(input.update(connected(0, 13107, 0)) == kGbaKeyinputReleased,
          "configured stick engaged below 40%");
    check(input.update(connected(0, 13108, 0)) ==
              expected_pressed(GbaButton::Right),
          "configured stick did not engage past 40%");
    check(input.update(connected(0, 7865, 0)) ==
              expected_pressed(GbaButton::Right),
          "configured stick released above its 24% off threshold");
    check(input.update(connected(0, 7864, 0)) == kGbaKeyinputReleased,
          "configured stick did not release below its 24% off threshold");

    input.set_deadzone_percent(-10);
    check(input.stick_on_percent() == 0 && input.stick_off_percent() == 0,
          "negative deadzone was not clamped");
    check(input.update(connected(0, 1, 0)) ==
              expected_pressed(GbaButton::Right),
          "zero deadzone did not engage on a nonzero sample");
    check(input.update(connected()) == kGbaKeyinputReleased,
          "zero deadzone could not release at the centered sample");

    input.set_deadzone_percent(101);
    check(input.stick_on_percent() == 100 && input.stick_off_percent() == 60,
          "deadzone above 100 was not clamped");
}

void test_dominant_axis_and_direction_changes() {
    GbaGamepadInput input;

    check(input.update(connected(0, 24000, 22000)) ==
              expected_pressed(GbaButton::Right),
          "dominant horizontal axis did not win");
    check(input.update(connected(0, 22000, -24000)) ==
              expected_pressed(GbaButton::Up),
          "dominant vertical axis did not replace the prior direction");
    check(input.update(connected(0, -24000, -24000)) ==
              expected_pressed(GbaButton::Left),
          "equal-magnitude axes did not prefer horizontal");
    check(input.update(connected(0, 24000, 0)) ==
              expected_pressed(GbaButton::Right),
          "direct opposite-direction change stayed latched");

    // The hysteresis band preserves the last direction until both axes have
    // returned below the off threshold.
    check(input.update(connected(0, 12000, 11000)) ==
              expected_pressed(GbaButton::Right),
          "direction did not persist inside the hysteresis band");
    check(input.update(connected(0, 9000, 11000)) ==
              expected_pressed(GbaButton::Right),
          "one centered axis incorrectly released the stick");
    check(input.update(connected(0, 9000, 9000)) == kGbaKeyinputReleased,
          "both centered axes did not release the stick");
}

void test_buttons_stick_disconnect_and_keyboard_merge() {
    GbaGamepadInput input;
    const std::uint16_t a_and_up = static_cast<std::uint16_t>(
        gba_button_mask(GbaButton::A) | gba_button_mask(GbaButton::Up));
    const std::uint16_t pad = input.update(connected(
        gba_button_mask(GbaButton::A), 0, -24000));
    check(pad == static_cast<std::uint16_t>(
                     kGbaKeyinputReleased & ~a_and_up),
          "physical buttons and stick direction were not additive");

    const std::uint16_t keyboard = expected_pressed(GbaButton::Left);
    const std::uint16_t merged =
        gbarecomp::merge_gba_keyinput(keyboard, pad);
    const std::uint16_t expected = static_cast<std::uint16_t>(
        kGbaKeyinputReleased &
        ~(a_and_up | gba_button_mask(GbaButton::Left)));
    check(merged == expected,
          "keyboard and controller KEYINPUT values were not additive");

    check(input.update({}) == kGbaKeyinputReleased,
          "disconnect did not release controller input");
    check(input.stick_direction() == StickDirection::None,
          "disconnect did not clear the remembered stick direction");
    check(input.update(connected(0, 12000, 0)) == kGbaKeyinputReleased,
          "a stale direction returned after reconnecting inside hysteresis");
}

}  // namespace

int main() {
    test_binding_parser_round_trip();
    test_binding_evaluation_and_edges();
    test_all_buttons();
    test_thresholds_and_hysteresis();
    test_dominant_axis_and_direction_changes();
    test_buttons_stick_disconnect_and_keyboard_merge();
    std::puts("host_input_tests: all cases passed");
    return 0;
}
