#include "greenflame_core/color_picker.h"

using namespace greenflame::core;

namespace {

constexpr float kHueToleranceDeg = 0.5f;
constexpr float kUnitTolerance = 0.01f;

} // namespace

TEST(color_picker, ColorrefHsvAndHslRoundTripAcrossPrimariesAndNeutrals) {
    std::array<COLORREF, 9> const samples = {{
        Make_colorref(0x00, 0x00, 0x00),
        Make_colorref(0xFF, 0xFF, 0xFF),
        Make_colorref(0x80, 0x80, 0x80),
        Make_colorref(0xFF, 0x00, 0x00),
        Make_colorref(0x00, 0xFF, 0x00),
        Make_colorref(0x00, 0x00, 0xFF),
        Make_colorref(0xFF, 0xFF, 0x00),
        Make_colorref(0xFF, 0x80, 0x00),
        Make_colorref(0x3A, 0x7B, 0xD5),
    }};

    for (COLORREF const sample : samples) {
        HsvColor const hsv = Colorref_to_hsv(sample);
        EXPECT_EQ(Hsv_to_colorref(hsv), sample);

        HslColor const hsl = Colorref_to_hsl(sample);
        EXPECT_EQ(Hsl_to_colorref(hsl), sample);
    }

    constexpr float expected_orange_hue = 30.117f;
    HsvColor const orange_hsv = Colorref_to_hsv(Make_colorref(0xFF, 0x80, 0x00));
    EXPECT_NEAR(orange_hsv.hue_degrees, expected_orange_hue, kHueToleranceDeg);
    EXPECT_NEAR(orange_hsv.saturation, 1.0f, kUnitTolerance);
    EXPECT_NEAR(orange_hsv.value, 1.0f, kUnitTolerance);

    HslColor const orange_hsl = Colorref_to_hsl(Make_colorref(0xFF, 0x80, 0x00));
    EXPECT_NEAR(orange_hsl.hue_degrees, expected_orange_hue, kHueToleranceDeg);
    EXPECT_NEAR(orange_hsl.saturation, 1.0f, kUnitTolerance);
    EXPECT_NEAR(orange_hsl.lightness, 0.5f, kUnitTolerance);

    constexpr uint16_t expected_orange_hue_deg = 30;
    constexpr uint8_t expected_half_percent = 50;
    EXPECT_EQ(Hsl_to_channels(orange_hsl),
              (HslChannels{.hue = expected_orange_hue_deg,
                           .saturation = 100,
                           .lightness = expected_half_percent}));

    constexpr float cyan_hue = 180.0f;
    EXPECT_EQ(Hue_to_pure_colorref(cyan_hue), Make_colorref(0x00, 0xFF, 0xFF));
}

TEST(color_picker, FormatAndParseHexRgbAndHslRejectInvalidInputs) {
    EXPECT_EQ(Format_colorref_hex_upper(Make_colorref(0xFF, 0x80, 0x00)), L"#FF8000");
    EXPECT_EQ(Format_colorref_hex_upper(Make_colorref(0x0A, 0x0B, 0x0C)), L"#0A0B0C");

    EXPECT_EQ(Try_parse_hex_color(L"#3a7bd5"),
              std::optional<COLORREF>{Make_colorref(0x3A, 0x7B, 0xD5)});
    EXPECT_EQ(Try_parse_hex_color(L"  ff8000 \r\n"),
              std::optional<COLORREF>{Make_colorref(0xFF, 0x80, 0x00)});
    EXPECT_EQ(Try_parse_hex_color(L"#FFF"), std::nullopt);
    EXPECT_EQ(Try_parse_hex_color(L"#12345G"), std::nullopt);
    EXPECT_EQ(Try_parse_hex_color(L""), std::nullopt);
    EXPECT_EQ(Try_parse_hex_color(L"#1234567"), std::nullopt);

    EXPECT_EQ(Try_parse_rgb_color(L"rgb(255, 128, 0)"),
              std::optional<COLORREF>{Make_colorref(0xFF, 0x80, 0x00)});
    EXPECT_EQ(Try_parse_rgb_color(L"  RGB( 10 , 20 , 30 ) "),
              std::optional<COLORREF>{Make_colorref(10, 20, 30)});
    EXPECT_EQ(Try_parse_rgb_color(L"rgb(256, 0, 0)"), std::nullopt);
    EXPECT_EQ(Try_parse_rgb_color(L"rgb(10, 20)"), std::nullopt);

    std::optional<HslColor> const parsed_hsl =
        Try_parse_hsl_color(L"hsl(240\u00B0, 100%, 50%)");
    ASSERT_TRUE(parsed_hsl.has_value());
    EXPECT_EQ(Hsl_to_colorref(*parsed_hsl), Make_colorref(0x00, 0x00, 0xFF));

    std::optional<HslColor> const parsed_hsl_deg =
        Try_parse_hsl_color(L"HSL(120deg, 100, 50)");
    ASSERT_TRUE(parsed_hsl_deg.has_value());
    EXPECT_EQ(Hsl_to_colorref(*parsed_hsl_deg), Make_colorref(0x00, 0xFF, 0x00));

    EXPECT_EQ(Try_parse_hsl_color(L"hsl(361, 50%, 50%)"), std::nullopt);
    EXPECT_EQ(Try_parse_hsl_color(L"hsl(120, 101%, 50%)"), std::nullopt);
}

TEST(color_picker, ComputeLayoutCentersPanelWithNonOverlappingControls) {
    constexpr int32_t screen_w = 1920;
    constexpr int32_t screen_h = 1080;
    RectPx const monitor = RectPx::From_ltrb(0, 0, screen_w, screen_h);
    ColorPickerLayout const layout = Compute_color_picker_layout(monitor);

    EXPECT_EQ(layout.panel_rect.Width(), ColorPickerLayout::kPanelWidthPx);
    EXPECT_EQ(layout.panel_rect.Height(), ColorPickerLayout::kPanelHeightPx);
    EXPECT_EQ(layout.panel_rect.left,
              (screen_w - ColorPickerLayout::kPanelWidthPx) / 2);
    EXPECT_EQ(layout.panel_rect.top,
              (screen_h - ColorPickerLayout::kPanelHeightPx) / 2);

    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.sv_rect), layout.sv_rect);
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.hue_rect), layout.hue_rect);
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.prev_swatch_rect),
              layout.prev_swatch_rect);
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.new_swatch_rect),
              layout.new_swatch_rect);
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.eyedropper_button_rect),
              layout.eyedropper_button_rect);
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.hex_field_rect),
              layout.hex_field_rect);
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.rgb_mode_button_rect),
              layout.rgb_mode_button_rect);
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.hsl_mode_button_rect),
              layout.hsl_mode_button_rect);
    for (RectPx const channel_rect : layout.channel_field_rects) {
        EXPECT_EQ(RectPx::Intersect(layout.panel_rect, channel_rect), channel_rect);
    }
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.apply_button_rect),
              layout.apply_button_rect);
    EXPECT_EQ(RectPx::Intersect(layout.panel_rect, layout.cancel_button_rect),
              layout.cancel_button_rect);

    EXPECT_EQ(RectPx::Intersect(layout.sv_rect, layout.hue_rect), std::nullopt);
    EXPECT_EQ(RectPx::Intersect(layout.hex_field_rect, layout.rgb_mode_button_rect),
              std::nullopt);
    EXPECT_EQ(
        RectPx::Intersect(layout.rgb_mode_button_rect, layout.hsl_mode_button_rect),
        std::nullopt);
    EXPECT_EQ(
        RectPx::Intersect(layout.channel_field_rects[0], layout.channel_field_rects[1]),
        std::nullopt);
    EXPECT_EQ(
        RectPx::Intersect(layout.channel_field_rects[1], layout.channel_field_rects[2]),
        std::nullopt);
    EXPECT_EQ(RectPx::Intersect(layout.apply_button_rect, layout.cancel_button_rect),
              std::nullopt);
}

TEST(color_picker, DraggingSvAndHueUpdatesColorAndPreservesHueAtWhite) {
    constexpr int32_t screen_w = 1920;
    constexpr int32_t screen_h = 1080;
    ColorPickerLayout const layout =
        Compute_color_picker_layout(RectPx::From_ltrb(0, 0, screen_w, screen_h));
    ColorPickerState state{};
    COLORREF const initial = Make_colorref(0x00, 0xFF, 0xFF); // Hue 180°
    state.Open(initial);
    constexpr float cyan_hue = 180.0f;
    EXPECT_NEAR(state.Hsv().hue_degrees, cyan_hue, kHueToleranceDeg);
    EXPECT_EQ(state.Channel_text(0), L"0");
    EXPECT_EQ(state.Channel_text(1), L"255");
    EXPECT_EQ(state.Channel_text(2), L"255");

    // Drag to top-left of SV square -> pure white, preserving 180° hue.
    EXPECT_EQ(state.On_mouse_down({layout.sv_rect.left, layout.sv_rect.top}, layout),
              ColorPickerAction::Repaint);
    EXPECT_TRUE(state.Is_dragging());
    EXPECT_EQ(state.Current_color(), Make_colorref(0xFF, 0xFF, 0xFF));
    EXPECT_EQ(state.Hex_text(), L"#FFFFFF");
    EXPECT_EQ(state.Channel_text(0), L"255");
    EXPECT_NEAR(state.Hsv().hue_degrees, cyan_hue, kHueToleranceDeg);

    // Drag past bottom-right corner -> clamps to pure black.
    constexpr int32_t overshoot = 50;
    EXPECT_TRUE(state.On_mouse_move(
        {layout.sv_rect.right + overshoot, layout.sv_rect.bottom + overshoot}, layout));
    EXPECT_EQ(state.Current_color(), Make_colorref(0x00, 0x00, 0x00));
    EXPECT_EQ(state.Hex_text(), L"#000000");
    EXPECT_EQ(state.Channel_text(2), L"0");
    EXPECT_TRUE(state.On_mouse_up());
    EXPECT_FALSE(state.Is_dragging());

    // Click Previous swatch to revert to initial cyan.
    EXPECT_EQ(state.On_mouse_down(
                  {layout.prev_swatch_rect.left + 2, layout.prev_swatch_rect.top + 2},
                  layout),
              ColorPickerAction::Repaint);
    EXPECT_EQ(state.Current_color(), initial);

    // Drag Hue bar to top -> red hue (0°), keeping S=1, V=1.
    EXPECT_EQ(
        state.On_mouse_down({layout.hue_rect.left + 2, layout.hue_rect.top}, layout),
        ColorPickerAction::Repaint);
    EXPECT_EQ(state.Current_color(), Make_colorref(0xFF, 0x00, 0x00));
    EXPECT_TRUE(state.On_mouse_up());
}

TEST(color_picker, HexFieldEditingSelectionPasteAndActionButtonsWork) {
    constexpr int32_t screen_w = 1920;
    constexpr int32_t screen_h = 1080;
    ColorPickerLayout const layout =
        Compute_color_picker_layout(RectPx::From_ltrb(0, 0, screen_w, screen_h));
    ColorPickerState state{};
    state.Open(Make_colorref(0xFF, 0x80, 0x00));

    // Paste works even before focusing the hex field.
    EXPECT_TRUE(state.On_paste(L"#12ab34"));
    EXPECT_EQ(state.Current_color(), Make_colorref(0x12, 0xAB, 0x34));
    EXPECT_EQ(state.Hex_text(), L"#12AB34");
    EXPECT_EQ(state.Channel_text(0), L"18");
    EXPECT_EQ(state.Channel_text(1), L"171");
    EXPECT_EQ(state.Channel_text(2), L"52");
    EXPECT_EQ(state.Selected_or_full_copy_text(), L"#12AB34");
    EXPECT_FALSE(state.On_paste(L"not-a-color"));

    // Clicking hex field focuses it and selects all text.
    EXPECT_EQ(
        state.On_mouse_down(
            {layout.hex_field_rect.left + 4, layout.hex_field_rect.top + 4}, layout),
        ColorPickerAction::Repaint);
    EXPECT_TRUE(state.Hex_focused());
    EXPECT_TRUE(state.Has_edit_selection());

    // Typing replaces the selection and syncs when 6 hex digits are complete.
    constexpr std::wstring_view typed = L"aabbcc";
    for (wchar_t const ch : typed) {
        EXPECT_TRUE(state.On_char(ch));
    }
    EXPECT_EQ(state.Hex_text(), L"AABBCC");
    EXPECT_EQ(state.Current_color(), Make_colorref(0xAA, 0xBB, 0xCC));
    EXPECT_EQ(state.Channel_text(0), L"170");
    EXPECT_EQ(state.Channel_text(1), L"187");
    EXPECT_EQ(state.Channel_text(2), L"204");
    EXPECT_FALSE(state.On_char(L'Z'));

    // Backspace deletes last char, leaving color at last valid hex until re-typed.
    EXPECT_EQ(state.On_key(ColorPickerKey::Backspace), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Hex_text(), L"AABBC");
    EXPECT_EQ(state.Current_color(), Make_colorref(0xAA, 0xBB, 0xCC));
    EXPECT_TRUE(state.On_char(L'd'));
    EXPECT_EQ(state.Current_color(), Make_colorref(0xAA, 0xBB, 0xCD));

    // Shift+Left selects the last character; Selected_or_full_copy_text returns it.
    EXPECT_EQ(state.On_key(ColorPickerKey::Left, true), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Selected_or_full_copy_text(), L"D");

    // Buttons and keyboard shortcuts emit expected actions.
    EXPECT_EQ(state.On_mouse_down({layout.eyedropper_button_rect.left + 4,
                                   layout.eyedropper_button_rect.top + 4},
                                  layout),
              ColorPickerAction::StartEyedropper);
    EXPECT_EQ(state.On_mouse_down(
                  {layout.apply_button_rect.left + 4, layout.apply_button_rect.top + 4},
                  layout),
              ColorPickerAction::Apply);
    EXPECT_EQ(state.On_mouse_down({layout.cancel_button_rect.left + 4,
                                   layout.cancel_button_rect.top + 4},
                                  layout),
              ColorPickerAction::Cancel);
    EXPECT_EQ(state.On_key(ColorPickerKey::Enter), ColorPickerAction::Apply);
    EXPECT_EQ(state.On_key(ColorPickerKey::Escape), ColorPickerAction::Cancel);
}

TEST(color_picker, RgbChannelFieldsSupportManualEntryTabNudgeClampAndPaste) {
    constexpr int32_t screen_w = 1920;
    constexpr int32_t screen_h = 1080;
    ColorPickerLayout const layout =
        Compute_color_picker_layout(RectPx::From_ltrb(0, 0, screen_w, screen_h));
    ColorPickerState state{};
    state.Open(Make_colorref(10, 20, 30));

    // Click R channel box: selects all and replaces with typed digits.
    EXPECT_EQ(state.On_mouse_down({layout.channel_field_rects[0].left + 4,
                                   layout.channel_field_rects[0].top + 4},
                                  layout),
              ColorPickerAction::Repaint);
    EXPECT_EQ(state.Focused_field(), ColorPickerField::Channel0);
    EXPECT_EQ(state.Selected_or_full_copy_text(), L"10");
    EXPECT_FALSE(state.On_char(L'a'));
    EXPECT_TRUE(state.On_char(L'2'));
    EXPECT_TRUE(state.On_char(L'0'));
    EXPECT_TRUE(state.On_char(L'0'));
    EXPECT_FALSE(state.On_char(L'0')); // capped at 3 digits
    EXPECT_EQ(state.Current_color(), Make_colorref(200, 20, 30));
    EXPECT_EQ(state.Hex_text(), L"#C8141E");

    // Tab moves to G, selects all, and lets user type a value > 255 (clamped to 255).
    EXPECT_EQ(state.On_key(ColorPickerKey::Tab), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Focused_field(), ColorPickerField::Channel1);
    EXPECT_TRUE(state.On_char(L'9'));
    EXPECT_TRUE(state.On_char(L'9'));
    EXPECT_TRUE(state.On_char(L'9'));
    EXPECT_EQ(state.Current_color(), Make_colorref(200, 255, 30));

    // Tab to B normalizes G ("999" -> "255") and focuses B.
    EXPECT_EQ(state.On_key(ColorPickerKey::Tab), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Channel_text(1), L"255");
    EXPECT_EQ(state.Focused_field(), ColorPickerField::Channel2);

    // Up/Down nudging (+1 / -1 and Shift +10 / -10).
    EXPECT_EQ(state.On_key(ColorPickerKey::Up), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Channel_text(2), L"31");
    EXPECT_EQ(state.Current_color(), Make_colorref(200, 255, 31));
    EXPECT_EQ(state.On_key(ColorPickerKey::Up, true), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Channel_text(2), L"41");
    EXPECT_EQ(state.Current_color(), Make_colorref(200, 255, 41));
    EXPECT_EQ(state.On_key(ColorPickerKey::Down, true), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Channel_text(2), L"31");

    // Paste a plain integer into focused B field; non-channel rgb(...) updates all 3.
    EXPECT_TRUE(state.On_paste(L"128"));
    EXPECT_EQ(state.Current_color(), Make_colorref(200, 255, 128));
    EXPECT_TRUE(state.On_paste(L"rgb(12, 34, 56)"));
    EXPECT_EQ(state.Current_color(), Make_colorref(12, 34, 56));
    EXPECT_EQ(state.Channel_text(0), L"12");
    EXPECT_EQ(state.Channel_text(1), L"34");
    EXPECT_EQ(state.Channel_text(2), L"56");

    // Clearing a field leaves the color unchanged and restores on blur.
    EXPECT_EQ(state.On_key(ColorPickerKey::SelectAll), ColorPickerAction::Repaint);
    EXPECT_EQ(state.On_key(ColorPickerKey::Backspace), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Channel_text(2), L"");
    EXPECT_EQ(state.Current_color(), Make_colorref(12, 34, 56));
    EXPECT_EQ(state.On_mouse_down(
                  {layout.panel_rect.left + 2, layout.panel_rect.top + 2}, layout),
              ColorPickerAction::Repaint);
    EXPECT_EQ(state.Focused_field(), ColorPickerField::None);
    EXPECT_EQ(state.Channel_text(2), L"56");
}

TEST(color_picker, SwitchingBetweenRgbAndHslPreservesColorAndEditsHslCleanly) {
    constexpr int32_t screen_w = 1920;
    constexpr int32_t screen_h = 1080;
    ColorPickerLayout const layout =
        Compute_color_picker_layout(RectPx::From_ltrb(0, 0, screen_w, screen_h));
    ColorPickerState state{};
    COLORREF const initial = Make_colorref(0x3A, 0x7B, 0xD5);
    state.Open(initial);
    EXPECT_EQ(state.Color_model(), ColorPickerModel::Rgb);

    // Switch to HSL via toggle button -> exact color must not drift.
    EXPECT_EQ(state.On_mouse_down({layout.hsl_mode_button_rect.left + 4,
                                   layout.hsl_mode_button_rect.top + 4},
                                  layout),
              ColorPickerAction::Repaint);
    EXPECT_EQ(state.Color_model(), ColorPickerModel::Hsl);
    EXPECT_EQ(state.Current_color(), initial);
    EXPECT_EQ(state.Channel_text(0), L"215");
    EXPECT_EQ(state.Channel_text(1), L"65");
    EXPECT_EQ(state.Channel_text(2), L"53");

    // Edit H, S, L directly to pure green hsl(120, 100%, 50%).
    EXPECT_EQ(state.On_mouse_down({layout.channel_field_rects[0].left + 4,
                                   layout.channel_field_rects[0].top + 4},
                                  layout),
              ColorPickerAction::Repaint);
    for (wchar_t const ch : std::wstring_view{L"120"}) {
        EXPECT_TRUE(state.On_char(ch));
    }
    EXPECT_EQ(state.On_key(ColorPickerKey::Tab), ColorPickerAction::Repaint);
    for (wchar_t const ch : std::wstring_view{L"100"}) {
        EXPECT_TRUE(state.On_char(ch));
    }
    EXPECT_EQ(state.On_key(ColorPickerKey::Tab), ColorPickerAction::Repaint);
    for (wchar_t const ch : std::wstring_view{L"50"}) {
        EXPECT_TRUE(state.On_char(ch));
    }
    EXPECT_EQ(state.Current_color(), Make_colorref(0x00, 0xFF, 0x00));
    EXPECT_EQ(state.Hex_text(), L"#00FF00");

    // Setting L to 0 (black) preserves H=120 and S=100 while editing in HSL mode.
    EXPECT_EQ(state.On_key(ColorPickerKey::SelectAll), ColorPickerAction::Repaint);
    EXPECT_TRUE(state.On_char(L'0'));
    EXPECT_EQ(state.Current_color(), Make_colorref(0x00, 0x00, 0x00));
    EXPECT_EQ(state.Channel_text(0), L"120");
    EXPECT_EQ(state.Channel_text(1), L"100");
    constexpr float green_hue = 120.0f;
    EXPECT_NEAR(state.Hsv().hue_degrees, green_hue, kHueToleranceDeg);

    // Restoring L to 50 recovers pure green cleanly.
    EXPECT_EQ(state.On_key(ColorPickerKey::SelectAll), ColorPickerAction::Repaint);
    EXPECT_TRUE(state.On_char(L'5'));
    EXPECT_TRUE(state.On_char(L'0'));
    EXPECT_EQ(state.Current_color(), Make_colorref(0x00, 0xFF, 0x00));

    // Shift+Tab navigates backward to S, then H; Hue nudging wraps around 0/360.
    EXPECT_EQ(state.On_key(ColorPickerKey::Tab, true), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Focused_field(), ColorPickerField::Channel1);
    EXPECT_EQ(state.On_key(ColorPickerKey::Tab, true), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Focused_field(), ColorPickerField::Channel0);
    EXPECT_TRUE(state.On_paste(L"0\u00B0"));
    EXPECT_EQ(state.Channel_text(0), L"0");
    EXPECT_EQ(state.On_key(ColorPickerKey::Down), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Channel_text(0), L"359");
    EXPECT_EQ(state.On_key(ColorPickerKey::Up), ColorPickerAction::Repaint);
    EXPECT_EQ(state.Channel_text(0), L"0");
    EXPECT_EQ(state.Current_color(), Make_colorref(0xFF, 0x00, 0x00));

    // Paste hsl(...) string directly.
    EXPECT_TRUE(state.On_paste(L"hsl(240, 100%, 50%)"));
    EXPECT_EQ(state.Current_color(), Make_colorref(0x00, 0x00, 0xFF));

    // Switch back to RGB via toggle button -> shows 0, 0, 255.
    EXPECT_EQ(state.On_mouse_down({layout.rgb_mode_button_rect.left + 4,
                                   layout.rgb_mode_button_rect.top + 4},
                                  layout),
              ColorPickerAction::Repaint);
    EXPECT_EQ(state.Color_model(), ColorPickerModel::Rgb);
    EXPECT_EQ(state.Channel_text(0), L"0");
    EXPECT_EQ(state.Channel_text(1), L"0");
    EXPECT_EQ(state.Channel_text(2), L"255");
}
