#include "greenflame_core/color_picker.h"

namespace greenflame::core {

namespace {

constexpr COLORREF kColorrefMask = 0x00FFFFFFu;
constexpr float kChannelMaxF = 255.0f;
constexpr int32_t kRgbChannelMax = 255;
constexpr int32_t kHslPercentMax = 100;
constexpr int32_t kHueFullCircleInt = 360;
constexpr float kHueSectorDegrees = 60.0f;
constexpr float kHueFullCircleDegrees = 360.0f;
constexpr float kHueGreenOffset = 2.0f;
constexpr float kHueCyanSector = 3.0f;
constexpr float kHueBlueOffset = 4.0f;
constexpr float kHueMagentaSector = 5.0f;
constexpr float kHueSectorCount = 6.0f;
constexpr int32_t kHexDigitsCount = 6;
constexpr int32_t kHexBase = 16;
constexpr int32_t kDecimalBase = 10;
constexpr uint8_t kHexDigitDecimalBase = 10;
constexpr uint8_t kHexHighNibbleShift = 4;
constexpr uint8_t kHexLowNibbleMask = 0x0Fu;
constexpr int32_t kChannelNudgeLargeStep = 10;

constexpr int32_t kContentTopOffsetPx = 58;
constexpr int32_t kHueGapFromSvPx = 12;
constexpr int32_t kRightColumnGapFromHuePx = 16;
constexpr int32_t kSwatchTopOffsetPx = 72;
constexpr int32_t kEyedropperTopOffsetPx = 116;
constexpr int32_t kHexFieldTopOffsetPx = 176;
constexpr int32_t kModeToggleGapFromHexPx = 10;
constexpr int32_t kChannelFieldTopOffsetPx = 230;
constexpr int32_t kActionRowTopOffsetPx = 272;
constexpr int32_t kActionButtonGapPx = 10;

struct FloatRgb final {
    float red = 0.0f;
    float green = 0.0f;
    float blue = 0.0f;
};

[[nodiscard]] float Wrap_hue_degrees(float hue_degrees) noexcept {
    if (!std::isfinite(hue_degrees)) {
        return 0.0f;
    }
    float wrapped = std::fmod(hue_degrees, kHueFullCircleDegrees);
    if (wrapped < 0.0f) {
        wrapped += kHueFullCircleDegrees;
    }
    if (wrapped >= kHueFullCircleDegrees) {
        wrapped = 0.0f;
    }
    return wrapped;
}

[[nodiscard]] float Compute_hue_degrees(RgbChannels rgb, uint8_t max_byte,
                                        uint8_t min_byte) noexcept {
    if (max_byte <= min_byte) {
        return 0.0f;
    }
    float const r = static_cast<float>(rgb.red) / kChannelMaxF;
    float const g = static_cast<float>(rgb.green) / kChannelMaxF;
    float const b = static_cast<float>(rgb.blue) / kChannelMaxF;
    float const delta = static_cast<float>(max_byte - min_byte) / kChannelMaxF;

    float hue = 0.0f;
    if (max_byte == rgb.red) {
        hue = kHueSectorDegrees * std::fmod((g - b) / delta, kHueSectorCount);
    } else if (max_byte == rgb.green) {
        hue = kHueSectorDegrees * (((b - r) / delta) + kHueGreenOffset);
    } else {
        hue = kHueSectorDegrees * (((r - g) / delta) + kHueBlueOffset);
    }
    return Wrap_hue_degrees(hue);
}

[[nodiscard]] FloatRgb Hue_sector_rgb(float hue_degrees, float chroma) noexcept {
    float const hue = Wrap_hue_degrees(hue_degrees);
    float const sector = hue / kHueSectorDegrees;
    float const second = chroma * (1.0f - std::fabs(std::fmod(sector, 2.0f) - 1.0f));

    if (sector < 1.0f) {
        return FloatRgb{.red = chroma, .green = second, .blue = 0.0f};
    }
    if (sector < 2.0f) {
        return FloatRgb{.red = second, .green = chroma, .blue = 0.0f};
    }
    if (sector < kHueCyanSector) {
        return FloatRgb{.red = 0.0f, .green = chroma, .blue = second};
    }
    if (sector < kHueBlueOffset) {
        return FloatRgb{.red = 0.0f, .green = second, .blue = chroma};
    }
    if (sector < kHueMagentaSector) {
        return FloatRgb{.red = second, .green = 0.0f, .blue = chroma};
    }
    return FloatRgb{.red = chroma, .green = 0.0f, .blue = second};
}

[[nodiscard]] COLORREF Float_rgb_to_colorref(FloatRgb rgb, float match) noexcept {
    auto const to_byte = [](float channel) noexcept -> uint8_t {
        float const scaled = std::clamp(channel, 0.0f, 1.0f) * kChannelMaxF;
        return static_cast<uint8_t>(std::lround(scaled));
    };
    return Make_colorref(to_byte(rgb.red + match), to_byte(rgb.green + match),
                         to_byte(rgb.blue + match));
}

[[nodiscard]] std::optional<uint8_t> Hex_nibble(wchar_t ch) noexcept {
    if (ch >= L'0' && ch <= L'9') {
        return static_cast<uint8_t>(ch - L'0');
    }
    if (ch >= L'a' && ch <= L'f') {
        return static_cast<uint8_t>(kHexDigitDecimalBase + (ch - L'a'));
    }
    if (ch >= L'A' && ch <= L'F') {
        return static_cast<uint8_t>(kHexDigitDecimalBase + (ch - L'A'));
    }
    return std::nullopt;
}

[[nodiscard]] bool Is_ascii_space(wchar_t ch) noexcept {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
}

[[nodiscard]] bool Is_ascii_digit(wchar_t ch) noexcept {
    return ch >= L'0' && ch <= L'9';
}

[[nodiscard]] bool Is_hex_char(wchar_t ch) noexcept {
    return Hex_nibble(ch).has_value();
}

[[nodiscard]] std::wstring_view Trim_ascii(std::wstring_view text) noexcept {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && Is_ascii_space(text[begin])) {
        ++begin;
    }
    while (end > begin && Is_ascii_space(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

[[nodiscard]] wchar_t To_ascii_lower(wchar_t ch) noexcept {
    if (ch >= L'A' && ch <= L'Z') {
        return static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return ch;
}

[[nodiscard]] bool Starts_with_ascii_icase(std::wstring_view text,
                                           std::wstring_view prefix) noexcept {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (To_ascii_lower(text[i]) != To_ascii_lower(prefix[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool Ends_with_ascii_icase(std::wstring_view text,
                                         std::wstring_view suffix) noexcept {
    if (text.size() < suffix.size()) {
        return false;
    }
    size_t const offset = text.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        if (To_ascii_lower(text[offset + i]) != To_ascii_lower(suffix[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::optional<int32_t> Try_parse_nonneg_int(std::wstring_view text,
                                                          size_t max_digits) noexcept {
    if (text.empty() || text.size() > max_digits) {
        return std::nullopt;
    }
    int32_t value = 0;
    for (wchar_t const ch : text) {
        if (!Is_ascii_digit(ch)) {
            return std::nullopt;
        }
        value = (value * kDecimalBase) + static_cast<int32_t>(ch - L'0');
    }
    return value;
}

[[nodiscard]] std::optional<std::array<std::wstring_view, 3>>
Try_split_function_args(std::wstring_view text, std::wstring_view func_name) noexcept {
    std::wstring_view const trimmed = Trim_ascii(text);
    if (!Starts_with_ascii_icase(trimmed, func_name)) {
        return std::nullopt;
    }
    std::wstring_view const rest = Trim_ascii(trimmed.substr(func_name.size()));
    if (rest.size() < 2 || rest.front() != L'(' || rest.back() != L')') {
        return std::nullopt;
    }
    std::wstring_view const inner = rest.substr(1, rest.size() - 2);
    size_t const first_comma = inner.find(L',');
    if (first_comma == std::wstring_view::npos) {
        return std::nullopt;
    }
    size_t const second_comma = inner.find(L',', first_comma + 1);
    if (second_comma == std::wstring_view::npos) {
        return std::nullopt;
    }
    if (inner.find(L',', second_comma + 1) != std::wstring_view::npos) {
        return std::nullopt;
    }
    return std::array<std::wstring_view, 3>{{
        Trim_ascii(inner.substr(0, first_comma)),
        Trim_ascii(inner.substr(first_comma + 1, second_comma - first_comma - 1)),
        Trim_ascii(inner.substr(second_comma + 1)),
    }};
}

[[nodiscard]] std::optional<size_t> Channel_index_for(ColorPickerField field) noexcept {
    switch (field) {
    case ColorPickerField::Channel0:
        return 0;
    case ColorPickerField::Channel1:
        return 1;
    case ColorPickerField::Channel2:
        return 2;
    case ColorPickerField::None:
    case ColorPickerField::Hex:
        return std::nullopt;
    }
    return std::nullopt;
}

[[nodiscard]] ColorPickerField Channel_field_for(size_t index) noexcept {
    switch (index) {
    case 0:
        return ColorPickerField::Channel0;
    case 1:
        return ColorPickerField::Channel1;
    case 2:
        return ColorPickerField::Channel2;
    default:
        return ColorPickerField::None;
    }
}

[[nodiscard]] ColorPickerField Next_focus_field(ColorPickerField current,
                                                bool reverse) noexcept {
    constexpr std::array<ColorPickerField, 4> order = {{
        ColorPickerField::Hex,
        ColorPickerField::Channel0,
        ColorPickerField::Channel1,
        ColorPickerField::Channel2,
    }};
    if (current == ColorPickerField::None) {
        return reverse ? order.back() : order.front();
    }
    for (size_t i = 0; i < order.size(); ++i) {
        if (order[i] == current) {
            size_t const next_index = reverse ? ((i + order.size() - 1) % order.size())
                                              : ((i + 1) % order.size());
            return order[next_index];
        }
    }
    return order.front();
}

} // namespace

HsvColor Colorref_to_hsv(COLORREF color) noexcept {
    RgbChannels const rgb = Colorref_to_rgb(color);
    uint8_t const max_byte = std::max({rgb.red, rgb.green, rgb.blue});
    uint8_t const min_byte = std::min({rgb.red, rgb.green, rgb.blue});
    float const max_c = static_cast<float>(max_byte) / kChannelMaxF;
    float const delta = static_cast<float>(max_byte - min_byte) / kChannelMaxF;
    float const hue = Compute_hue_degrees(rgb, max_byte, min_byte);
    float const sat = (max_byte > 0) ? (delta / max_c) : 0.0f;
    return HsvColor{.hue_degrees = hue, .saturation = sat, .value = max_c};
}

COLORREF Hsv_to_colorref(HsvColor hsv) noexcept {
    float const sat = std::clamp(hsv.saturation, 0.0f, 1.0f);
    float const val = std::clamp(hsv.value, 0.0f, 1.0f);
    float const chroma = val * sat;
    float const match = val - chroma;
    return Float_rgb_to_colorref(Hue_sector_rgb(hsv.hue_degrees, chroma), match);
}

HslColor Colorref_to_hsl(COLORREF color) noexcept {
    RgbChannels const rgb = Colorref_to_rgb(color);
    uint8_t const max_byte = std::max({rgb.red, rgb.green, rgb.blue});
    uint8_t const min_byte = std::min({rgb.red, rgb.green, rgb.blue});
    float const max_c = static_cast<float>(max_byte) / kChannelMaxF;
    float const min_c = static_cast<float>(min_byte) / kChannelMaxF;
    float const lightness = (max_c + min_c) * 0.5f;

    if (max_byte == min_byte) {
        return HslColor{
            .hue_degrees = 0.0f,
            .saturation = 0.0f,
            .lightness = lightness,
        };
    }

    float const delta = static_cast<float>(max_byte - min_byte) / kChannelMaxF;
    float const denom = 1.0f - std::fabs((2.0f * lightness) - 1.0f);
    float const sat = (denom > 0.0f) ? std::clamp(delta / denom, 0.0f, 1.0f) : 0.0f;
    float const hue = Compute_hue_degrees(rgb, max_byte, min_byte);
    return HslColor{
        .hue_degrees = hue,
        .saturation = sat,
        .lightness = lightness,
    };
}

COLORREF Hsl_to_colorref(HslColor hsl) noexcept {
    float const sat = std::clamp(hsl.saturation, 0.0f, 1.0f);
    float const light = std::clamp(hsl.lightness, 0.0f, 1.0f);
    float const chroma = (1.0f - std::fabs((2.0f * light) - 1.0f)) * sat;
    float const match = light - (chroma * 0.5f);
    return Float_rgb_to_colorref(Hue_sector_rgb(hsl.hue_degrees, chroma), match);
}

HslChannels Hsl_to_channels(HslColor hsl) noexcept {
    int32_t const rounded_hue =
        static_cast<int32_t>(std::lround(Wrap_hue_degrees(hsl.hue_degrees)));
    int32_t const wrapped_hue =
        ((rounded_hue % kHueFullCircleInt) + kHueFullCircleInt) % kHueFullCircleInt;
    uint8_t const sat = static_cast<uint8_t>(
        std::lround(std::clamp(hsl.saturation, 0.0f, 1.0f) * 100.0f));
    uint8_t const light = static_cast<uint8_t>(
        std::lround(std::clamp(hsl.lightness, 0.0f, 1.0f) * 100.0f));
    return HslChannels{
        .hue = static_cast<uint16_t>(wrapped_hue),
        .saturation = sat,
        .lightness = light,
    };
}

COLORREF Hue_to_pure_colorref(float hue_degrees) noexcept {
    return Hsv_to_colorref(
        HsvColor{.hue_degrees = hue_degrees, .saturation = 1.0f, .value = 1.0f});
}

std::wstring Format_colorref_hex_upper(COLORREF color) {
    constexpr std::wstring_view digits = L"0123456789ABCDEF";
    RgbChannels const rgb = Colorref_to_rgb(color);
    std::wstring out;
    out.reserve(ColorPickerState::kMaxHexChars);
    out.push_back(L'#');
    out.push_back(digits[static_cast<size_t>(rgb.red >> kHexHighNibbleShift)]);
    out.push_back(digits[static_cast<size_t>(rgb.red & kHexLowNibbleMask)]);
    out.push_back(digits[static_cast<size_t>(rgb.green >> kHexHighNibbleShift)]);
    out.push_back(digits[static_cast<size_t>(rgb.green & kHexLowNibbleMask)]);
    out.push_back(digits[static_cast<size_t>(rgb.blue >> kHexHighNibbleShift)]);
    out.push_back(digits[static_cast<size_t>(rgb.blue & kHexLowNibbleMask)]);
    return out;
}

std::optional<COLORREF> Try_parse_hex_color(std::wstring_view text) noexcept {
    std::wstring_view digits = Trim_ascii(text);
    if (!digits.empty() && digits.front() == L'#') {
        digits.remove_prefix(1);
    }
    if (digits.size() != static_cast<size_t>(kHexDigitsCount)) {
        return std::nullopt;
    }

    std::array<uint8_t, 3> channels{};
    for (size_t i = 0; i < channels.size(); ++i) {
        std::optional<uint8_t> const hi = Hex_nibble(digits[i * 2]);
        std::optional<uint8_t> const lo = Hex_nibble(digits[(i * 2) + 1]);
        if (!hi.has_value() || !lo.has_value()) {
            return std::nullopt;
        }
        channels[i] = static_cast<uint8_t>((*hi * kHexBase) + *lo);
    }
    return Make_colorref(channels[0], channels[1], channels[2]);
}

std::optional<COLORREF> Try_parse_rgb_color(std::wstring_view text) noexcept {
    std::optional<std::array<std::wstring_view, 3>> const args =
        Try_split_function_args(text, L"rgb");
    if (!args.has_value()) {
        return std::nullopt;
    }
    std::array<uint8_t, 3> channels{};
    for (size_t i = 0; i < channels.size(); ++i) {
        std::optional<int32_t> const parsed =
            Try_parse_nonneg_int((*args)[i], ColorPickerState::kMaxChannelChars);
        if (!parsed.has_value() || *parsed > kRgbChannelMax) {
            return std::nullopt;
        }
        channels[i] = static_cast<uint8_t>(*parsed);
    }
    return Make_colorref(channels[0], channels[1], channels[2]);
}

std::optional<HslColor> Try_parse_hsl_color(std::wstring_view text) noexcept {
    std::optional<std::array<std::wstring_view, 3>> const args =
        Try_split_function_args(text, L"hsl");
    if (!args.has_value()) {
        return std::nullopt;
    }
    std::wstring_view hue_part = (*args)[0];
    if (!hue_part.empty() && hue_part.back() == L'\u00B0') {
        hue_part.remove_suffix(1);
        hue_part = Trim_ascii(hue_part);
    } else if (Ends_with_ascii_icase(hue_part, L"deg")) {
        hue_part.remove_suffix(3);
        hue_part = Trim_ascii(hue_part);
    }
    std::optional<int32_t> const parsed_h =
        Try_parse_nonneg_int(hue_part, ColorPickerState::kMaxChannelChars);
    if (!parsed_h.has_value() || *parsed_h > kHueFullCircleInt) {
        return std::nullopt;
    }

    auto const parse_percent =
        [](std::wstring_view part) noexcept -> std::optional<int32_t> {
        if (!part.empty() && part.back() == L'%') {
            part.remove_suffix(1);
            part = Trim_ascii(part);
        }
        std::optional<int32_t> const val =
            Try_parse_nonneg_int(part, ColorPickerState::kMaxChannelChars);
        if (!val.has_value() || *val > kHslPercentMax) {
            return std::nullopt;
        }
        return val;
    };

    std::optional<int32_t> const parsed_s = parse_percent((*args)[1]);
    std::optional<int32_t> const parsed_l = parse_percent((*args)[2]);
    if (!parsed_s.has_value() || !parsed_l.has_value()) {
        return std::nullopt;
    }
    return HslColor{
        .hue_degrees = Wrap_hue_degrees(static_cast<float>(*parsed_h)),
        .saturation = static_cast<float>(*parsed_s) / 100.0f,
        .lightness = static_cast<float>(*parsed_l) / 100.0f,
    };
}

ColorPickerLayout Compute_color_picker_layout(RectPx available_rect) noexcept {
    RectPx const avail = available_rect.Normalized();
    int32_t const panel_w = ColorPickerLayout::kPanelWidthPx;
    int32_t const panel_h = ColorPickerLayout::kPanelHeightPx;
    int32_t const panel_left = avail.left + std::max(0, (avail.Width() - panel_w) / 2);
    int32_t const panel_top = avail.top + std::max(0, (avail.Height() - panel_h) / 2);

    ColorPickerLayout layout{};
    layout.panel_rect = RectPx::From_ltrb(panel_left, panel_top, panel_left + panel_w,
                                          panel_top + panel_h);

    int32_t const sv_left = panel_left + ColorPickerLayout::kPaddingPx;
    int32_t const sv_top = panel_top + kContentTopOffsetPx;
    layout.sv_rect =
        RectPx::From_ltrb(sv_left, sv_top, sv_left + ColorPickerLayout::kSvSizePx,
                          sv_top + ColorPickerLayout::kSvSizePx);

    int32_t const hue_left = layout.sv_rect.right + kHueGapFromSvPx;
    layout.hue_rect =
        RectPx::From_ltrb(hue_left, sv_top, hue_left + ColorPickerLayout::kHueWidthPx,
                          sv_top + ColorPickerLayout::kSvSizePx);

    int32_t const right_left = layout.hue_rect.right + kRightColumnGapFromHuePx;
    int32_t const swatch_top = panel_top + kSwatchTopOffsetPx;
    layout.prev_swatch_rect = RectPx::From_ltrb(
        right_left, swatch_top, right_left + ColorPickerLayout::kSwatchWidthPx,
        swatch_top + ColorPickerLayout::kSwatchHeightPx);
    layout.new_swatch_rect = RectPx::From_ltrb(
        layout.prev_swatch_rect.right, swatch_top,
        layout.prev_swatch_rect.right + ColorPickerLayout::kSwatchWidthPx,
        swatch_top + ColorPickerLayout::kSwatchHeightPx);

    int32_t const eye_top = panel_top + kEyedropperTopOffsetPx;
    layout.eyedropper_button_rect = RectPx::From_ltrb(
        right_left, eye_top, right_left + ColorPickerLayout::kRightColumnWidthPx,
        eye_top + ColorPickerLayout::kButtonHeightPx);

    int32_t const hex_top = panel_top + kHexFieldTopOffsetPx;
    layout.hex_field_rect = RectPx::From_ltrb(
        right_left, hex_top, right_left + ColorPickerLayout::kHexFieldWidthPx,
        hex_top + ColorPickerLayout::kFieldHeightPx);

    int32_t const mode_left = layout.hex_field_rect.right + kModeToggleGapFromHexPx;
    layout.rgb_mode_button_rect = RectPx::From_ltrb(
        mode_left, hex_top, mode_left + ColorPickerLayout::kModeSegmentWidthPx,
        hex_top + ColorPickerLayout::kFieldHeightPx);
    layout.hsl_mode_button_rect = RectPx::From_ltrb(
        layout.rgb_mode_button_rect.right, hex_top,
        layout.rgb_mode_button_rect.right + ColorPickerLayout::kModeSegmentWidthPx,
        hex_top + ColorPickerLayout::kFieldHeightPx);

    int32_t const channel_top = panel_top + kChannelFieldTopOffsetPx;
    for (size_t i = 0; i < layout.channel_field_rects.size(); ++i) {
        int32_t const field_left =
            right_left +
            static_cast<int32_t>(i) * (ColorPickerLayout::kChannelFieldWidthPx +
                                       ColorPickerLayout::kChannelFieldGapPx);
        layout.channel_field_rects[i] =
            RectPx::From_ltrb(field_left, channel_top,
                              field_left + ColorPickerLayout::kChannelFieldWidthPx,
                              channel_top + ColorPickerLayout::kFieldHeightPx);
    }

    int32_t const action_top = panel_top + kActionRowTopOffsetPx;
    layout.apply_button_rect = RectPx::From_ltrb(
        right_left, action_top, right_left + ColorPickerLayout::kActionButtonWidthPx,
        action_top + ColorPickerLayout::kButtonHeightPx);
    int32_t const cancel_left = layout.apply_button_rect.right + kActionButtonGapPx;
    layout.cancel_button_rect = RectPx::From_ltrb(
        cancel_left, action_top, cancel_left + ColorPickerLayout::kActionButtonWidthPx,
        action_top + ColorPickerLayout::kButtonHeightPx);
    return layout;
}

void ColorPickerState::Open(COLORREF initial_color) {
    initial_color_ = static_cast<COLORREF>(initial_color & kColorrefMask);
    current_color_ = initial_color_;
    hsv_ = Colorref_to_hsv(initial_color_);
    hsl_ = Colorref_to_hsl(initial_color_);
    focused_field_ = ColorPickerField::None;
    edit_caret_ = 0;
    edit_anchor_ = 0;
    drag_target_ = ColorPickerDragTarget::None;
    Sync_text_fields_from_color(ColorPickerField::None);
}

void ColorPickerState::Set_color(COLORREF color) {
    COLORREF const masked = static_cast<COLORREF>(color & kColorrefMask);
    HsvColor next_hsv = Colorref_to_hsv(masked);
    HslColor next_hsl = Colorref_to_hsl(masked);
    if (next_hsv.saturation <= 0.0f) {
        next_hsv.hue_degrees = hsv_.hue_degrees;
    }
    if (next_hsl.saturation <= 0.0f) {
        next_hsl.hue_degrees = hsl_.hue_degrees;
    }
    current_color_ = masked;
    hsv_ = next_hsv;
    hsl_ = next_hsl;
    Sync_text_fields_from_color(ColorPickerField::None);
    if (std::wstring const *const active = Active_field_text(); active != nullptr) {
        edit_caret_ = active->size();
        edit_anchor_ = edit_caret_;
    }
}

void ColorPickerState::Set_color_model(ColorPickerModel model) {
    Commit_and_blur_focused_field();
    color_model_ = model;
    Sync_text_fields_from_color(ColorPickerField::None);
}

ColorPickerAction ColorPickerState::On_mouse_down(PointPx point,
                                                  ColorPickerLayout const &layout) {
    drag_target_ = ColorPickerDragTarget::None;

    if (layout.sv_rect.Contains(point)) {
        Commit_and_blur_focused_field();
        drag_target_ = ColorPickerDragTarget::SvSquare;
        Apply_sv_point(point, layout.sv_rect);
        return ColorPickerAction::Repaint;
    }
    if (layout.hue_rect.Contains(point)) {
        Commit_and_blur_focused_field();
        drag_target_ = ColorPickerDragTarget::HueBar;
        Apply_hue_point(point, layout.hue_rect);
        return ColorPickerAction::Repaint;
    }
    if (layout.prev_swatch_rect.Contains(point)) {
        Commit_and_blur_focused_field();
        Set_color(initial_color_);
        return ColorPickerAction::Repaint;
    }
    if (layout.rgb_mode_button_rect.Contains(point)) {
        Set_color_model(ColorPickerModel::Rgb);
        return ColorPickerAction::Repaint;
    }
    if (layout.hsl_mode_button_rect.Contains(point)) {
        Set_color_model(ColorPickerModel::Hsl);
        return ColorPickerAction::Repaint;
    }
    if (layout.hex_field_rect.Contains(point)) {
        bool const already_focused = (focused_field_ == ColorPickerField::Hex);
        Focus_field(ColorPickerField::Hex, !already_focused);
        return ColorPickerAction::Repaint;
    }
    for (size_t i = 0; i < layout.channel_field_rects.size(); ++i) {
        if (layout.channel_field_rects[i].Contains(point)) {
            ColorPickerField const field = Channel_field_for(i);
            bool const already_focused = (focused_field_ == field);
            Focus_field(field, !already_focused);
            return ColorPickerAction::Repaint;
        }
    }
    if (layout.eyedropper_button_rect.Contains(point)) {
        Commit_and_blur_focused_field();
        return ColorPickerAction::StartEyedropper;
    }
    if (layout.apply_button_rect.Contains(point)) {
        Commit_and_blur_focused_field();
        return ColorPickerAction::Apply;
    }
    if (layout.cancel_button_rect.Contains(point)) {
        Commit_and_blur_focused_field();
        return ColorPickerAction::Cancel;
    }

    if (focused_field_ != ColorPickerField::None) {
        Commit_and_blur_focused_field();
        return ColorPickerAction::Repaint;
    }
    return ColorPickerAction::None;
}

bool ColorPickerState::On_mouse_move(PointPx point, ColorPickerLayout const &layout) {
    if (drag_target_ == ColorPickerDragTarget::SvSquare) {
        Apply_sv_point(point, layout.sv_rect);
        return true;
    }
    if (drag_target_ == ColorPickerDragTarget::HueBar) {
        Apply_hue_point(point, layout.hue_rect);
        return true;
    }
    return false;
}

bool ColorPickerState::On_mouse_up() noexcept {
    if (drag_target_ == ColorPickerDragTarget::None) {
        return false;
    }
    drag_target_ = ColorPickerDragTarget::None;
    return true;
}

ColorPickerAction ColorPickerState::On_key(ColorPickerKey key, bool shift_down) {
    if (key == ColorPickerKey::Escape) {
        return ColorPickerAction::Cancel;
    }
    if (key == ColorPickerKey::Enter) {
        Commit_and_blur_focused_field();
        return ColorPickerAction::Apply;
    }
    if (key == ColorPickerKey::Tab) {
        Focus_field(Next_focus_field(focused_field_, shift_down), true);
        return ColorPickerAction::Repaint;
    }

    std::wstring *const text = Active_field_text();
    if (text == nullptr) {
        return ColorPickerAction::None;
    }

    if (key == ColorPickerKey::Up || key == ColorPickerKey::Down) {
        if (!Channel_index_for(focused_field_).has_value()) {
            return ColorPickerAction::None;
        }
        int32_t const step = shift_down ? kChannelNudgeLargeStep : 1;
        Nudge_focused_channel((key == ColorPickerKey::Up) ? step : -step);
        return ColorPickerAction::Repaint;
    }

    auto const sync_after_edit = [&]() {
        if (focused_field_ == ColorPickerField::Hex) {
            Try_sync_color_from_hex();
        } else if (std::optional<size_t> const idx = Channel_index_for(focused_field_);
                   idx.has_value()) {
            Try_sync_color_from_channel(*idx);
        }
    };

    switch (key) {
    case ColorPickerKey::SelectAll:
        edit_anchor_ = 0;
        edit_caret_ = text->size();
        return ColorPickerAction::Repaint;
    case ColorPickerKey::Left:
        if (!shift_down && Has_edit_selection()) {
            edit_caret_ = Edit_selection_start();
            edit_anchor_ = edit_caret_;
        } else {
            if (edit_caret_ > 0) {
                --edit_caret_;
            }
            if (!shift_down) {
                edit_anchor_ = edit_caret_;
            }
        }
        return ColorPickerAction::Repaint;
    case ColorPickerKey::Right:
        if (!shift_down && Has_edit_selection()) {
            edit_caret_ = Edit_selection_end();
            edit_anchor_ = edit_caret_;
        } else {
            if (edit_caret_ < text->size()) {
                ++edit_caret_;
            }
            if (!shift_down) {
                edit_anchor_ = edit_caret_;
            }
        }
        return ColorPickerAction::Repaint;
    case ColorPickerKey::Home:
        edit_caret_ = 0;
        if (!shift_down) {
            edit_anchor_ = edit_caret_;
        }
        return ColorPickerAction::Repaint;
    case ColorPickerKey::End:
        edit_caret_ = text->size();
        if (!shift_down) {
            edit_anchor_ = edit_caret_;
        }
        return ColorPickerAction::Repaint;
    case ColorPickerKey::Backspace:
        if (Has_edit_selection()) {
            Delete_edit_selection();
            sync_after_edit();
            return ColorPickerAction::Repaint;
        }
        if (edit_caret_ > 0) {
            text->erase(edit_caret_ - 1, 1);
            --edit_caret_;
            edit_anchor_ = edit_caret_;
            sync_after_edit();
            return ColorPickerAction::Repaint;
        }
        return ColorPickerAction::None;
    case ColorPickerKey::Delete:
        if (Has_edit_selection()) {
            Delete_edit_selection();
            sync_after_edit();
            return ColorPickerAction::Repaint;
        }
        if (edit_caret_ < text->size()) {
            text->erase(edit_caret_, 1);
            sync_after_edit();
            return ColorPickerAction::Repaint;
        }
        return ColorPickerAction::None;
    case ColorPickerKey::Enter:
    case ColorPickerKey::Escape:
    case ColorPickerKey::Tab:
    case ColorPickerKey::Up:
    case ColorPickerKey::Down:
        break;
    }
    return ColorPickerAction::None;
}

bool ColorPickerState::On_char(wchar_t ch) {
    if (focused_field_ == ColorPickerField::None) {
        return false;
    }

    if (focused_field_ == ColorPickerField::Hex) {
        bool const is_hash = (ch == L'#');
        if (!is_hash && !Is_hex_char(ch)) {
            return false;
        }
        if (is_hash) {
            size_t const insert_pos = Edit_selection_start();
            if (insert_pos != 0) {
                return false;
            }
            if (!Has_edit_selection() && !hex_text_.empty() &&
                hex_text_.front() == L'#') {
                return false;
            }
        }

        Delete_edit_selection();
        size_t const max_len =
            (!hex_text_.empty() && hex_text_.front() == L'#') || is_hash
                ? kMaxHexChars
                : static_cast<size_t>(kHexDigitsCount);
        if (hex_text_.size() >= max_len) {
            return false;
        }

        wchar_t const normalized =
            (ch >= L'a' && ch <= L'f') ? static_cast<wchar_t>(ch - L'a' + L'A') : ch;
        hex_text_.insert(edit_caret_, 1, normalized);
        ++edit_caret_;
        edit_anchor_ = edit_caret_;
        Try_sync_color_from_hex();
        return true;
    }

    std::optional<size_t> const idx = Channel_index_for(focused_field_);
    if (!idx.has_value() || !Is_ascii_digit(ch)) {
        return false;
    }

    Delete_edit_selection();
    std::wstring &field_text = channel_texts_[*idx];
    if (field_text.size() >= kMaxChannelChars) {
        return false;
    }
    field_text.insert(edit_caret_, 1, ch);
    ++edit_caret_;
    edit_anchor_ = edit_caret_;
    Try_sync_color_from_channel(*idx);
    return true;
}

bool ColorPickerState::On_paste(std::wstring_view text) {
    if (std::optional<size_t> const idx = Channel_index_for(focused_field_);
        idx.has_value()) {
        std::wstring_view candidate = Trim_ascii(text);
        if (color_model_ == ColorPickerModel::Hsl) {
            wchar_t const unit_suffix = (*idx == 0) ? L'\u00B0' : L'%';
            if (!candidate.empty() && candidate.back() == unit_suffix) {
                candidate.remove_suffix(1);
                candidate = Trim_ascii(candidate);
            }
        }
        if (std::optional<int32_t> const parsed =
                Try_parse_nonneg_int(candidate, kMaxChannelChars);
            parsed.has_value()) {
            int32_t const clamped = std::clamp(*parsed, 0, Channel_max_value(*idx));
            channel_texts_[*idx] = std::to_wstring(clamped);
            edit_caret_ = channel_texts_[*idx].size();
            edit_anchor_ = edit_caret_;
            Try_sync_color_from_channel(*idx);
            return true;
        }
    }

    if (std::optional<COLORREF> const parsed = Try_parse_hex_color(text);
        parsed.has_value()) {
        Set_color(*parsed);
        return true;
    }
    if (std::optional<COLORREF> const parsed = Try_parse_rgb_color(text);
        parsed.has_value()) {
        Set_color(*parsed);
        return true;
    }
    if (std::optional<HslColor> const parsed = Try_parse_hsl_color(text);
        parsed.has_value()) {
        hsl_ = *parsed;
        current_color_ = Hsl_to_colorref(hsl_);
        HsvColor next_hsv = Colorref_to_hsv(current_color_);
        if (next_hsv.saturation <= 0.0f) {
            next_hsv.hue_degrees = hsl_.hue_degrees;
        }
        hsv_ = next_hsv;
        Sync_text_fields_from_color(ColorPickerField::None);
        if (std::wstring const *const active = Active_field_text(); active != nullptr) {
            edit_caret_ = active->size();
            edit_anchor_ = edit_caret_;
        }
        return true;
    }
    return false;
}

std::wstring ColorPickerState::Selected_or_full_copy_text() const {
    if (std::wstring const *const active = Active_field_text();
        active != nullptr && Has_edit_selection()) {
        size_t const start = Edit_selection_start();
        size_t const count = Edit_selection_end() - start;
        return active->substr(start, count);
    }
    return Format_colorref_hex_upper(current_color_);
}

std::wstring *ColorPickerState::Active_field_text() noexcept {
    switch (focused_field_) {
    case ColorPickerField::Hex:
        return &hex_text_;
    case ColorPickerField::Channel0:
        return &channel_texts_[0];
    case ColorPickerField::Channel1:
        return &channel_texts_[1];
    case ColorPickerField::Channel2:
        return &channel_texts_[2];
    case ColorPickerField::None:
        return nullptr;
    }
    return nullptr;
}

std::wstring const *ColorPickerState::Active_field_text() const noexcept {
    switch (focused_field_) {
    case ColorPickerField::Hex:
        return &hex_text_;
    case ColorPickerField::Channel0:
        return &channel_texts_[0];
    case ColorPickerField::Channel1:
        return &channel_texts_[1];
    case ColorPickerField::Channel2:
        return &channel_texts_[2];
    case ColorPickerField::None:
        return nullptr;
    }
    return nullptr;
}

int32_t ColorPickerState::Channel_max_value(size_t index) const noexcept {
    if (color_model_ == ColorPickerModel::Rgb) {
        return kRgbChannelMax;
    }
    return (index == 0) ? kHueFullCircleInt : kHslPercentMax;
}

void ColorPickerState::Sync_text_fields_from_color(ColorPickerField preserve_field) {
    if (preserve_field != ColorPickerField::Hex) {
        hex_text_ = Format_colorref_hex_upper(current_color_);
    }

    std::array<int32_t, 3> values{};
    if (color_model_ == ColorPickerModel::Rgb) {
        RgbChannels const rgb = Colorref_to_rgb(current_color_);
        values = {{static_cast<int32_t>(rgb.red), static_cast<int32_t>(rgb.green),
                   static_cast<int32_t>(rgb.blue)}};
    } else {
        HslChannels const hsl_ch = Hsl_to_channels(hsl_);
        values = {{static_cast<int32_t>(hsl_ch.hue),
                   static_cast<int32_t>(hsl_ch.saturation),
                   static_cast<int32_t>(hsl_ch.lightness)}};
    }

    for (size_t i = 0; i < channel_texts_.size(); ++i) {
        if (preserve_field != Channel_field_for(i)) {
            channel_texts_[i] = std::to_wstring(values[i]);
        }
    }
}

void ColorPickerState::Focus_field(ColorPickerField field, bool select_all) {
    if (focused_field_ != field) {
        Commit_and_blur_focused_field();
        focused_field_ = field;
    }
    if (std::wstring const *const active = Active_field_text(); active != nullptr) {
        if (select_all) {
            edit_anchor_ = 0;
            edit_caret_ = active->size();
        } else {
            edit_caret_ = active->size();
            edit_anchor_ = edit_caret_;
        }
    }
}

void ColorPickerState::Commit_and_blur_focused_field() {
    if (focused_field_ == ColorPickerField::Hex) {
        Try_sync_color_from_hex();
    } else if (std::optional<size_t> const idx = Channel_index_for(focused_field_);
               idx.has_value()) {
        Try_sync_color_from_channel(*idx);
    }
    focused_field_ = ColorPickerField::None;
    edit_caret_ = 0;
    edit_anchor_ = 0;
    Sync_text_fields_from_color(ColorPickerField::None);
}

void ColorPickerState::Apply_sv_point(PointPx point, RectPx sv_rect) {
    int32_t const max_x = std::max(1, sv_rect.Width() - 1);
    int32_t const max_y = std::max(1, sv_rect.Height() - 1);
    float const sat = std::clamp(static_cast<float>(point.x - sv_rect.left) /
                                     static_cast<float>(max_x),
                                 0.0f, 1.0f);
    float const val = std::clamp(
        1.0f - (static_cast<float>(point.y - sv_rect.top) / static_cast<float>(max_y)),
        0.0f, 1.0f);
    hsv_.saturation = sat;
    hsv_.value = val;
    current_color_ = Hsv_to_colorref(hsv_);
    HslColor next_hsl = Colorref_to_hsl(current_color_);
    if (next_hsl.saturation <= 0.0f) {
        next_hsl.hue_degrees = hsv_.hue_degrees;
    }
    hsl_ = next_hsl;
    Sync_text_fields_from_color(ColorPickerField::None);
}

void ColorPickerState::Apply_hue_point(PointPx point, RectPx hue_rect) {
    int32_t const max_y = std::max(1, hue_rect.Height() - 1);
    float const t = std::clamp(static_cast<float>(point.y - hue_rect.top) /
                                   static_cast<float>(max_y),
                               0.0f, 1.0f);
    // Keep t=1 at max hue just below 360 so red-at-bottom doesn't wrap handle to top.
    constexpr float max_hue_degrees = 359.9f;
    hsv_.hue_degrees = std::min(t * kHueFullCircleDegrees, max_hue_degrees);
    current_color_ = Hsv_to_colorref(hsv_);
    HslColor next_hsl = Colorref_to_hsl(current_color_);
    if (next_hsl.saturation <= 0.0f) {
        next_hsl.hue_degrees = hsv_.hue_degrees;
    }
    hsl_ = next_hsl;
    Sync_text_fields_from_color(ColorPickerField::None);
}

void ColorPickerState::Delete_edit_selection() {
    std::wstring *const text = Active_field_text();
    if (text == nullptr || !Has_edit_selection()) {
        return;
    }
    size_t const start = Edit_selection_start();
    size_t const count = Edit_selection_end() - start;
    text->erase(start, count);
    edit_caret_ = start;
    edit_anchor_ = start;
}

void ColorPickerState::Try_sync_color_from_hex() {
    if (std::optional<COLORREF> const parsed = Try_parse_hex_color(hex_text_);
        parsed.has_value()) {
        COLORREF const masked = static_cast<COLORREF>(*parsed & kColorrefMask);
        HsvColor next_hsv = Colorref_to_hsv(masked);
        HslColor next_hsl = Colorref_to_hsl(masked);
        if (next_hsv.saturation <= 0.0f) {
            next_hsv.hue_degrees = hsv_.hue_degrees;
        }
        if (next_hsl.saturation <= 0.0f) {
            next_hsl.hue_degrees = hsl_.hue_degrees;
        }
        current_color_ = masked;
        hsv_ = next_hsv;
        hsl_ = next_hsl;
        Sync_text_fields_from_color(ColorPickerField::Hex);
    }
}

void ColorPickerState::Try_sync_color_from_channel(size_t index) {
    if (index >= channel_texts_.size()) {
        return;
    }
    std::optional<int32_t> const parsed =
        Try_parse_nonneg_int(channel_texts_[index], kMaxChannelChars);
    if (!parsed.has_value()) {
        return;
    }
    int32_t const clamped = std::clamp(*parsed, 0, Channel_max_value(index));

    if (color_model_ == ColorPickerModel::Rgb) {
        RgbChannels rgb = Colorref_to_rgb(current_color_);
        if (index == 0) {
            rgb.red = static_cast<uint8_t>(clamped);
        } else if (index == 1) {
            rgb.green = static_cast<uint8_t>(clamped);
        } else {
            rgb.blue = static_cast<uint8_t>(clamped);
        }
        current_color_ = Make_colorref(rgb.red, rgb.green, rgb.blue);
        HsvColor next_hsv = Colorref_to_hsv(current_color_);
        HslColor next_hsl = Colorref_to_hsl(current_color_);
        if (next_hsv.saturation <= 0.0f) {
            next_hsv.hue_degrees = hsv_.hue_degrees;
        }
        if (next_hsl.saturation <= 0.0f) {
            next_hsl.hue_degrees = hsl_.hue_degrees;
        }
        hsv_ = next_hsv;
        hsl_ = next_hsl;
        Sync_text_fields_from_color(Channel_field_for(index));
        return;
    }

    if (index == 0) {
        hsl_.hue_degrees = Wrap_hue_degrees(static_cast<float>(clamped));
    } else if (index == 1) {
        hsl_.saturation = static_cast<float>(clamped) / 100.0f;
    } else {
        hsl_.lightness = static_cast<float>(clamped) / 100.0f;
    }
    current_color_ = Hsl_to_colorref(hsl_);
    HsvColor next_hsv = Colorref_to_hsv(current_color_);
    if (next_hsv.saturation <= 0.0f) {
        next_hsv.hue_degrees = hsl_.hue_degrees;
    }
    hsv_ = next_hsv;
    Sync_text_fields_from_color(Channel_field_for(index));
}

void ColorPickerState::Nudge_focused_channel(int32_t delta) {
    std::optional<size_t> const idx = Channel_index_for(focused_field_);
    if (!idx.has_value()) {
        return;
    }
    int32_t const max_val = Channel_max_value(*idx);
    int32_t current_val = 0;
    if (std::optional<int32_t> const parsed =
            Try_parse_nonneg_int(channel_texts_[*idx], kMaxChannelChars);
        parsed.has_value()) {
        current_val = std::clamp(*parsed, 0, max_val);
    } else if (color_model_ == ColorPickerModel::Rgb) {
        RgbChannels const rgb = Colorref_to_rgb(current_color_);
        if (*idx == 0) {
            current_val = static_cast<int32_t>(rgb.red);
        } else if (*idx == 1) {
            current_val = static_cast<int32_t>(rgb.green);
        } else {
            current_val = static_cast<int32_t>(rgb.blue);
        }
    } else {
        HslChannels const hsl_ch = Hsl_to_channels(hsl_);
        if (*idx == 0) {
            current_val = static_cast<int32_t>(hsl_ch.hue);
        } else if (*idx == 1) {
            current_val = static_cast<int32_t>(hsl_ch.saturation);
        } else {
            current_val = static_cast<int32_t>(hsl_ch.lightness);
        }
    }

    int32_t next_val = 0;
    if (color_model_ == ColorPickerModel::Hsl && *idx == 0) {
        next_val = (((current_val + delta) % kHueFullCircleInt) + kHueFullCircleInt) %
                   kHueFullCircleInt;
    } else {
        next_val = std::clamp(current_val + delta, 0, max_val);
    }

    channel_texts_[*idx] = std::to_wstring(next_val);
    edit_caret_ = channel_texts_[*idx].size();
    edit_anchor_ = edit_caret_;
    Try_sync_color_from_channel(*idx);
}

} // namespace greenflame::core
