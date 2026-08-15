#include "host_input.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <limits>

namespace gbarecomp {

namespace {

std::string trim_lower(std::string_view text) {
    while (!text.empty() &&
           std::isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
    while (!text.empty() &&
           std::isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool parse_index(std::string_view text, std::size_t limit,
                 std::uint8_t* out) {
    if (!out || text.empty()) return false;
    unsigned value = 0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    if (result.ec != std::errc{} || result.ptr != last || value >= limit)
        return false;
    *out = static_cast<std::uint8_t>(value);
    return true;
}

struct NamedField {
    std::string_view name;
    std::uint8_t index;
};

// SDL_GameControllerGetStringForButton/Axis spellings. Keep aliases for the
// trigger enum's reverse word order because both appear in ecosystem configs.
constexpr std::array<NamedField, 21> kButtonNames{{
    {"a", 0}, {"b", 1}, {"x", 2}, {"y", 3}, {"back", 4},
    {"guide", 5}, {"start", 6}, {"leftstick", 7}, {"rightstick", 8},
    {"leftshoulder", 9}, {"rightshoulder", 10}, {"dpup", 11},
    {"dpdown", 12}, {"dpleft", 13}, {"dpright", 14}, {"misc1", 15},
    {"paddle1", 16}, {"paddle2", 17}, {"paddle3", 18}, {"paddle4", 19},
    {"touchpad", 20},
}};
constexpr std::array<NamedField, 8> kAxisNames{{
    {"leftx", 0}, {"lefty", 1}, {"rightx", 2}, {"righty", 3},
    {"lefttrigger", 4}, {"righttrigger", 5},
    {"triggerleft", 4}, {"triggerright", 5},
}};

template <std::size_t N>
bool named_index(std::string_view text,
                 const std::array<NamedField, N>& names,
                 std::uint8_t* out) {
    for (const auto& field : names) {
        if (text == field.name) {
            *out = field.index;
            return true;
        }
    }
    return false;
}

bool parse_button_index(std::string_view text, std::uint8_t* out) {
    return parse_index(text, kHostControllerButtonCount, out) ||
           named_index(text, kButtonNames, out);
}

bool parse_axis_index(std::string_view text, std::uint8_t* out) {
    return parse_index(text, kHostControllerAxisCount, out) ||
           named_index(text, kAxisNames, out);
}

int axis_magnitude(std::int16_t value) {
    const int wide = static_cast<int>(value);
    return wide < 0 ? -wide : wide;
}

std::uint16_t direction_mask(StickDirection direction) {
    switch (direction) {
        case StickDirection::Right: return gba_button_mask(GbaButton::Right);
        case StickDirection::Left:  return gba_button_mask(GbaButton::Left);
        case StickDirection::Up:    return gba_button_mask(GbaButton::Up);
        case StickDirection::Down:  return gba_button_mask(GbaButton::Down);
        case StickDirection::None:  return 0;
    }
    return 0;
}

}  // namespace

bool parse_host_input_binding(std::string_view text, HostInputBinding* out) {
    if (!out) return false;
    const std::string value = trim_lower(text);
    HostInputBinding parsed;
    if (value.empty() || value == "none" || value == "unbound") {
        *out = parsed;
        return true;
    }

    if (value.rfind("button:", 0) == 0) {
        parsed.kind = HostInputBindingKind::Button;
        if (!parse_button_index(std::string_view(value).substr(7),
                                &parsed.index))
            return false;
        *out = parsed;
        return true;
    }

    if (value.rfind("axis:", 0) == 0) {
        const std::string_view rest(value.data() + 5, value.size() - 5);
        const std::size_t separator = rest.rfind(':');
        if (separator == std::string_view::npos ||
            separator + 2 != rest.size())
            return false;
        const char direction = rest[separator + 1];
        if (direction != '+' && direction != '-') return false;
        if (!parse_axis_index(rest.substr(0, separator), &parsed.index))
            return false;
        parsed.kind = direction == '+' ? HostInputBindingKind::AxisPositive
                                        : HostInputBindingKind::AxisNegative;
        *out = parsed;
        return true;
    }

    // Friendly direct names: a, rightshoulder, leftx-, righttrigger+.
    if (named_index(value, kButtonNames, &parsed.index)) {
        parsed.kind = HostInputBindingKind::Button;
        *out = parsed;
        return true;
    }
    if (value.size() > 1 &&
        (value.back() == '+' || value.back() == '-')) {
        const char direction = value.back();
        if (named_index(std::string_view(value).substr(0, value.size() - 1),
                        kAxisNames, &parsed.index)) {
            parsed.kind = direction == '+' ? HostInputBindingKind::AxisPositive
                                            : HostInputBindingKind::AxisNegative;
            *out = parsed;
            return true;
        }
    }
    return false;
}

std::string format_host_input_binding(const HostInputBinding& binding) {
    switch (binding.kind) {
        case HostInputBindingKind::None:
            return "none";
        case HostInputBindingKind::Button:
            if (binding.index < kHostControllerButtonCount)
                return "button:" + std::to_string(binding.index);
            break;
        case HostInputBindingKind::AxisPositive:
        case HostInputBindingKind::AxisNegative:
            if (binding.index < kHostControllerAxisCount) {
                return "axis:" + std::to_string(binding.index) + ":" +
                       (binding.kind == HostInputBindingKind::AxisPositive
                            ? "+" : "-");
            }
            break;
    }
    return "none";
}

bool host_input_binding_active(const HostInputBinding& binding,
                               const HostControllerSnapshot& sample,
                               std::int16_t axis_threshold) {
    if (!sample.connected) return false;
    int threshold = static_cast<int>(axis_threshold);
    if (threshold < 0) threshold = -threshold;
    threshold = std::clamp(threshold, 1,
                           static_cast<int>(std::numeric_limits<
                               std::int16_t>::max()));
    switch (binding.kind) {
        case HostInputBindingKind::None:
            return false;
        case HostInputBindingKind::Button:
            return binding.index < kHostControllerButtonCount &&
                   (sample.pressed_buttons &
                    (std::uint32_t{1} << binding.index)) != 0;
        case HostInputBindingKind::AxisPositive:
            return binding.index < sample.axes.size() &&
                   static_cast<int>(sample.axes[binding.index]) >= threshold;
        case HostInputBindingKind::AxisNegative:
            return binding.index < sample.axes.size() &&
                   static_cast<int>(sample.axes[binding.index]) <= -threshold;
    }
    return false;
}

std::uint16_t GbaGamepadInput::update(const HostGamepadSample& sample) {
    if (!sample.connected) {
        reset();
        return kGbaKeyinputReleased;
    }

    const int x_magnitude = axis_magnitude(sample.left_x);
    const int y_magnitude = axis_magnitude(sample.left_y);

    // Compare as integer ratios rather than rounded int16 thresholds.  The
    // default is >50% to engage and <30% on both axes to release; a host may
    // configure the press percentage while preserving the 60% release ratio.
    if (x_magnitude * 100 > stick_on_percent_ * kAxisFullScale ||
        y_magnitude * 100 > stick_on_percent_ * kAxisFullScale) {
        // Four-way movement: the dominant axis wins.  Ties deliberately favor
        // horizontal, matching Gen1Recomp's `ax >= ay` policy.
        if (x_magnitude >= y_magnitude) {
            stick_direction_ = sample.left_x > 0
                ? StickDirection::Right : StickDirection::Left;
        } else {
            stick_direction_ = sample.left_y > 0
                ? StickDirection::Down : StickDirection::Up;
        }
    } else if ((stick_off_percent_ == 0
                    ? x_magnitude == 0
                    : x_magnitude * 100 <
                          stick_off_percent_ * kAxisFullScale) &&
               (stick_off_percent_ == 0
                    ? y_magnitude == 0
                    : y_magnitude * 100 <
                          stick_off_percent_ * kAxisFullScale)) {
        stick_direction_ = StickDirection::None;
    }

    const std::uint16_t pressed = static_cast<std::uint16_t>(
        (sample.pressed_buttons & kGbaKeyinputReleased) |
        direction_mask(stick_direction_));
    return static_cast<std::uint16_t>(kGbaKeyinputReleased & ~pressed);
}

void GbaGamepadInput::reset() {
    stick_direction_ = StickDirection::None;
}

void GbaGamepadInput::set_deadzone_percent(int press_percent) {
    if (press_percent < 0) press_percent = 0;
    if (press_percent > 100) press_percent = 100;
    stick_on_percent_ = press_percent;
    // Rounded to the nearest whole percent: 60% of the engage threshold.
    stick_off_percent_ = (press_percent * 3 + 2) / 5;
    reset();
}

}  // namespace gbarecomp
