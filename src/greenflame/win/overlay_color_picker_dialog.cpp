#include "win/overlay_color_picker_dialog.h"

#include "win/overlay_panel_chrome.h"
#include "win/ui_palette.h"

namespace {

constexpr float kPickerTitleFontSizePt = 15.f;
constexpr float kPickerLabelFontSizePt = 10.f;
constexpr float kPickerButtonFontSizePt = 13.f;
constexpr float kPickerMonoFontSizePt = 12.f;
constexpr float kPickerHintFontSizePt = 11.f;

constexpr float kPickerTitleTopOffsetPx = 14.f;
constexpr float kPickerTitleHeightPx = 24.f;
constexpr float kPickerRuleTopOffsetPx = 42.f;
constexpr float kPickerSwatchLabelTopOffsetPx = 56.f;
constexpr float kPickerSwatchLabelHeightPx = 14.f;
constexpr float kPickerHexLabelTopOffsetPx = 160.f;
constexpr float kPickerChannelLabelTopOffsetPx = 214.f;
constexpr float kPickerFieldLabelHeightPx = 14.f;
constexpr float kPickerHintTopOffsetPx = 316.f;
constexpr float kPickerHintHeightPx = 20.f;
constexpr float kPickerSvReticleOuterRadiusPx = 7.f;
constexpr float kPickerSvReticleInnerRadiusPx = 6.f;
constexpr float kPickerSvReticleOuterStrokePx = 3.f;
constexpr float kPickerSvReticleInnerStrokePx = 1.5f;
constexpr float kPickerHueHandleOutsetPx = 3.f;
constexpr float kPickerHueHandleHalfHeightPx = 3.f;
constexpr float kPickerHueFullCircleDeg = 360.f;
constexpr float kPickerRuleAlpha = 0.22f;
constexpr float kPickerHintAlpha = 0.85f;
constexpr float kPickerFieldTextPadPx = 8.f;
constexpr float kPickerFieldCaretHalfHeightPx = 7.f;
constexpr float kPickerFieldHoverBorderAlpha = 0.55f;
constexpr float kPickerButtonEyedropperIconSizePx = 14.f;
constexpr float kPickerButtonEyedropperIconInsetPx = 24.f;
constexpr float kPickerButtonEyedropperTextLeftPx = 42.f;
constexpr float kPickerPrimaryButtonOutlineRed = 92.f;
constexpr float kPickerPrimaryButtonOutlineGreen = 160.f;
constexpr float kPickerPrimaryButtonHoverRed = 137.f;
constexpr float kPickerPrimaryButtonHoverGreen = 222.f;
constexpr float kPickerPrimaryButtonHoverBlue = 20.f;
constexpr float kPickerFieldFillRed = 17.f;
constexpr float kPickerFieldFillGreen = 18.f;
constexpr float kPickerFieldFillBlue = 15.f;
constexpr float kPickerSegmentHoverFillRed = 38.f;
constexpr float kPickerSegmentHoverFillGreen = 40.f;
constexpr float kPickerSegmentHoverFillBlue = 34.f;
constexpr float kPickerFieldSelectionAlpha = 0.35f;
constexpr size_t kPickerHueStopCount = 7;

[[nodiscard]] D2D1_RECT_F To_d2d_rect(greenflame::core::RectPx rect) noexcept {
    return D2D1::RectF(static_cast<float>(rect.left), static_cast<float>(rect.top),
                       static_cast<float>(rect.right), static_cast<float>(rect.bottom));
}

[[nodiscard]] D2D1_COLOR_F Colorref_to_d2d_opaque(COLORREF color) noexcept {
    greenflame::core::RgbChannels const rgb = greenflame::core::Colorref_to_rgb(color);
    return greenflame::Make_d2d_color(rgb.red, rgb.green, rgb.blue, 1.f);
}

void Draw_button_eyedropper_glyph(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush,
                                  D2D1_POINT_2F center, float size_px,
                                  D2D1_COLOR_F color) noexcept {
    if (rt == nullptr || brush == nullptr || size_px <= 0.f) {
        return;
    }

    float const left = center.x - size_px / 2.f;
    float const top = center.y - size_px / 2.f;
    auto const pt = [&](float nx, float ny) noexcept {
        return D2D1::Point2F(left + nx * size_px, top + ny * size_px);
    };

    constexpr float tip_x = 0.10f;
    constexpr float tip_y = 0.90f;
    constexpr float neck_l_x = 0.18f;
    constexpr float neck_l_y = 0.68f;
    constexpr float neck_r_x = 0.32f;
    constexpr float neck_r_y = 0.82f;
    constexpr float body_l_x = 0.58f;
    constexpr float body_l_y = 0.28f;
    constexpr float body_r_x = 0.72f;
    constexpr float body_r_y = 0.42f;
    constexpr float collar_l_x = 0.50f;
    constexpr float collar_l_y = 0.20f;
    constexpr float collar_r_x = 0.80f;
    constexpr float collar_r_y = 0.50f;
    constexpr float bulb_start_x = 0.68f;
    constexpr float bulb_start_y = 0.32f;
    constexpr float bulb_end_x = 0.86f;
    constexpr float bulb_end_y = 0.14f;
    constexpr float outline_stroke = 1.5f;
    constexpr float collar_stroke = 1.8f;
    constexpr float bulb_stroke = 3.2f;

    brush->SetColor(color);
    rt->DrawLine(pt(tip_x, tip_y), pt(neck_l_x, neck_l_y), brush, outline_stroke);
    rt->DrawLine(pt(neck_l_x, neck_l_y), pt(body_l_x, body_l_y), brush, outline_stroke);
    rt->DrawLine(pt(body_r_x, body_r_y), pt(neck_r_x, neck_r_y), brush, outline_stroke);
    rt->DrawLine(pt(neck_r_x, neck_r_y), pt(tip_x, tip_y), brush, outline_stroke);
    rt->DrawLine(pt(collar_l_x, collar_l_y), pt(collar_r_x, collar_r_y), brush,
                 collar_stroke);
    rt->DrawLine(pt(bulb_start_x, bulb_start_y), pt(bulb_end_x, bulb_end_y), brush,
                 bulb_stroke);
}

[[nodiscard]] greenflame::core::ColorPickerField
Channel_field_at_index(size_t index) noexcept {
    switch (index) {
    case 0:
        return greenflame::core::ColorPickerField::Channel0;
    case 1:
        return greenflame::core::ColorPickerField::Channel1;
    case 2:
        return greenflame::core::ColorPickerField::Channel2;
    default:
        return greenflame::core::ColorPickerField::None;
    }
}

} // namespace

namespace greenflame {

bool OverlayColorPickerDialog::Is_visible() const noexcept { return visible_; }

void OverlayColorPickerDialog::Reset_device_resources() noexcept {
    cached_rt_ = nullptr;
    sv_white_brush_.Reset();
    sv_black_brush_.Reset();
    hue_bar_brush_.Reset();
}

void OverlayColorPickerDialog::Hide() noexcept {
    visible_ = false;
    eyedropper_button_.On_mouse_leave();
    apply_button_.On_mouse_leave();
    cancel_button_.On_mouse_leave();
    hovered_field_ = core::ColorPickerField::None;
    hovered_rgb_mode_ = false;
    hovered_hsl_mode_ = false;
    (void)state_.On_mouse_up();
}

void OverlayColorPickerDialog::Layout_buttons() noexcept {
    eyedropper_button_.Set_position(
        {layout_.eyedropper_button_rect.left, layout_.eyedropper_button_rect.top});
    eyedropper_button_.Set_size(layout_.eyedropper_button_rect.Width(),
                                layout_.eyedropper_button_rect.Height());
    apply_button_.Set_position(
        {layout_.apply_button_rect.left, layout_.apply_button_rect.top});
    apply_button_.Set_size(layout_.apply_button_rect.Width(),
                           layout_.apply_button_rect.Height());
    cancel_button_.Set_position(
        {layout_.cancel_button_rect.left, layout_.cancel_button_rect.top});
    cancel_button_.Set_size(layout_.cancel_button_rect.Width(),
                            layout_.cancel_button_rect.Height());
}

void OverlayColorPickerDialog::Show_at_cursor(
    COLORREF initial_color, core::PointPx cursor_screen,
    std::span<const core::MonitorWithBounds> monitors,
    core::RectPx overlay_rect_screen) {
    state_.Open(initial_color);
    monitor_rect_client_ =
        Monitor_rect_in_client(cursor_screen, monitors, overlay_rect_screen);
    overlay_size_ = D2D1::SizeF(static_cast<float>(overlay_rect_screen.Width()),
                                static_cast<float>(overlay_rect_screen.Height()));
    core::RectPx const available_rect =
        monitor_rect_client_.value_or(core::RectPx::From_ltrb(
            0, 0, overlay_rect_screen.Width(), overlay_rect_screen.Height()));
    layout_ = core::Compute_color_picker_layout(available_rect);
    Layout_buttons();
    eyedropper_button_.On_mouse_leave();
    apply_button_.On_mouse_leave();
    cancel_button_.On_mouse_leave();
    hovered_field_ = core::ColorPickerField::None;
    hovered_rgb_mode_ = false;
    hovered_hsl_mode_ = false;
    visible_ = true;
}

void OverlayColorPickerDialog::Show_existing_layout() {
    eyedropper_button_.On_mouse_leave();
    apply_button_.On_mouse_leave();
    cancel_button_.On_mouse_leave();
    hovered_field_ = core::ColorPickerField::None;
    hovered_rgb_mode_ = false;
    hovered_hsl_mode_ = false;
    visible_ = true;
}

void OverlayColorPickerDialog::Set_color(COLORREF color) { state_.Set_color(color); }

bool OverlayColorPickerDialog::Update_hover(core::PointPx cursor_client) noexcept {
    bool const old_eye = eyedropper_button_.Is_hovered();
    bool const old_apply = apply_button_.Is_hovered();
    bool const old_cancel = cancel_button_.Is_hovered();
    bool const old_rgb = hovered_rgb_mode_;
    bool const old_hsl = hovered_hsl_mode_;
    core::ColorPickerField const old_field = hovered_field_;

    if (eyedropper_button_.Hit_test(cursor_client)) {
        eyedropper_button_.On_mouse_enter();
        apply_button_.On_mouse_leave();
        cancel_button_.On_mouse_leave();
    } else if (apply_button_.Hit_test(cursor_client)) {
        eyedropper_button_.On_mouse_leave();
        apply_button_.On_mouse_enter();
        cancel_button_.On_mouse_leave();
    } else if (cancel_button_.Hit_test(cursor_client)) {
        eyedropper_button_.On_mouse_leave();
        apply_button_.On_mouse_leave();
        cancel_button_.On_mouse_enter();
    } else {
        eyedropper_button_.On_mouse_leave();
        apply_button_.On_mouse_leave();
        cancel_button_.On_mouse_leave();
    }

    hovered_rgb_mode_ = layout_.rgb_mode_button_rect.Contains(cursor_client);
    hovered_hsl_mode_ = layout_.hsl_mode_button_rect.Contains(cursor_client);

    hovered_field_ = core::ColorPickerField::None;
    if (layout_.hex_field_rect.Contains(cursor_client)) {
        hovered_field_ = core::ColorPickerField::Hex;
    } else {
        for (size_t i = 0; i < layout_.channel_field_rects.size(); ++i) {
            if (layout_.channel_field_rects[i].Contains(cursor_client)) {
                hovered_field_ = Channel_field_at_index(i);
                break;
            }
        }
    }

    return old_eye != eyedropper_button_.Is_hovered() ||
           old_apply != apply_button_.Is_hovered() ||
           old_cancel != cancel_button_.Is_hovered() || old_rgb != hovered_rgb_mode_ ||
           old_hsl != hovered_hsl_mode_ || old_field != hovered_field_;
}

core::ColorPickerAction
OverlayColorPickerDialog::On_mouse_down(core::PointPx cursor_client) {
    eyedropper_button_.On_mouse_down(cursor_client);
    apply_button_.On_mouse_down(cursor_client);
    cancel_button_.On_mouse_down(cursor_client);
    return state_.On_mouse_down(cursor_client, layout_);
}

bool OverlayColorPickerDialog::On_mouse_move(core::PointPx cursor_client) {
    if (state_.Is_dragging()) {
        return state_.On_mouse_move(cursor_client, layout_);
    }
    return Update_hover(cursor_client);
}

bool OverlayColorPickerDialog::On_mouse_up(core::PointPx cursor_client) noexcept {
    eyedropper_button_.On_mouse_up(cursor_client);
    apply_button_.On_mouse_up(cursor_client);
    cancel_button_.On_mouse_up(cursor_client);
    return state_.On_mouse_up();
}

core::ColorPickerAction OverlayColorPickerDialog::On_key(core::ColorPickerKey key,
                                                         bool shift_down) {
    return state_.On_key(key, shift_down);
}

bool OverlayColorPickerDialog::On_char(wchar_t ch) { return state_.On_char(ch); }

bool OverlayColorPickerDialog::On_paste(std::wstring_view text) {
    return state_.On_paste(text);
}

bool OverlayColorPickerDialog::Ensure_dwrite_formats(IDWriteFactory *dwrite) noexcept {
    if (dwrite == nullptr) {
        return false;
    }
    if (dwrite_title_ && dwrite_label_ && dwrite_button_ && dwrite_mono_ &&
        dwrite_hint_) {
        return true;
    }

    if (!dwrite_title_ &&
        FAILED(dwrite->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            kPickerTitleFontSizePt, L"", dwrite_title_.ReleaseAndGetAddressOf()))) {
        return false;
    }
    if (!dwrite_label_ &&
        FAILED(dwrite->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            kPickerLabelFontSizePt, L"", dwrite_label_.ReleaseAndGetAddressOf()))) {
        return false;
    }
    if (!dwrite_button_ &&
        FAILED(dwrite->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            kPickerButtonFontSizePt, L"", dwrite_button_.ReleaseAndGetAddressOf()))) {
        return false;
    }
    if (!dwrite_mono_ &&
        FAILED(dwrite->CreateTextFormat(
            L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, kPickerMonoFontSizePt, L"",
            dwrite_mono_.ReleaseAndGetAddressOf()))) {
        return false;
    }
    if (!dwrite_hint_ &&
        FAILED(dwrite->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, kPickerHintFontSizePt, L"",
            dwrite_hint_.ReleaseAndGetAddressOf()))) {
        return false;
    }
    return true;
}

bool OverlayColorPickerDialog::Ensure_gradient_brushes(ID2D1RenderTarget *rt) noexcept {
    if (rt == nullptr) {
        return false;
    }
    if (cached_rt_ != rt) {
        Reset_device_resources();
        cached_rt_ = rt;
    }
    if (sv_white_brush_ && sv_black_brush_ && hue_bar_brush_) {
        return true;
    }

    {
        std::array<D2D1_GRADIENT_STOP, 2> const white_stops = {{
            {.position = 0.f, .color = D2D1::ColorF(1.f, 1.f, 1.f, 1.f)},
            {.position = 1.f, .color = D2D1::ColorF(1.f, 1.f, 1.f, 0.f)},
        }};
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> coll;
        if (FAILED(rt->CreateGradientStopCollection(
                white_stops.data(), static_cast<UINT32>(white_stops.size()),
                coll.GetAddressOf())) ||
            FAILED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.f, 0.f),
                                                    D2D1::Point2F(1.f, 0.f)),
                coll.Get(), sv_white_brush_.ReleaseAndGetAddressOf()))) {
            return false;
        }
    }
    {
        std::array<D2D1_GRADIENT_STOP, 2> const black_stops = {{
            {.position = 0.f, .color = D2D1::ColorF(0.f, 0.f, 0.f, 0.f)},
            {.position = 1.f, .color = D2D1::ColorF(0.f, 0.f, 0.f, 1.f)},
        }};
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> coll;
        if (FAILED(rt->CreateGradientStopCollection(
                black_stops.data(), static_cast<UINT32>(black_stops.size()),
                coll.GetAddressOf())) ||
            FAILED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.f, 0.f),
                                                    D2D1::Point2F(0.f, 1.f)),
                coll.Get(), sv_black_brush_.ReleaseAndGetAddressOf()))) {
            return false;
        }
    }
    {
        std::array<D2D1_COLOR_F, kPickerHueStopCount> const hue_colors = {{
            D2D1::ColorF(1.f, 0.f, 0.f, 1.f),
            D2D1::ColorF(1.f, 1.f, 0.f, 1.f),
            D2D1::ColorF(0.f, 1.f, 0.f, 1.f),
            D2D1::ColorF(0.f, 1.f, 1.f, 1.f),
            D2D1::ColorF(0.f, 0.f, 1.f, 1.f),
            D2D1::ColorF(1.f, 0.f, 1.f, 1.f),
            D2D1::ColorF(1.f, 0.f, 0.f, 1.f),
        }};
        std::array<D2D1_GRADIENT_STOP, kPickerHueStopCount> hue_stops{};
        constexpr float divisor = static_cast<float>(kPickerHueStopCount - 1u);
        for (size_t i = 0; i < kPickerHueStopCount; ++i) {
            hue_stops[i].position = static_cast<float>(i) / divisor;
            hue_stops[i].color = hue_colors[i];
        }
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> coll;
        if (FAILED(rt->CreateGradientStopCollection(
                hue_stops.data(), static_cast<UINT32>(hue_stops.size()),
                coll.GetAddressOf())) ||
            FAILED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.f, 0.f),
                                                    D2D1::Point2F(0.f, 1.f)),
                coll.Get(), hue_bar_brush_.ReleaseAndGetAddressOf()))) {
            return false;
        }
    }
    return true;
}

bool OverlayColorPickerDialog::Paint_d2d(ID2D1RenderTarget *rt, IDWriteFactory *dwrite,
                                         ID2D1SolidColorBrush *brush) noexcept {
    if (!visible_ || rt == nullptr || dwrite == nullptr || brush == nullptr ||
        layout_.panel_rect.Is_empty()) {
        return false;
    }
    if (!Ensure_dwrite_formats(dwrite) || !Ensure_gradient_brushes(rt)) {
        return false;
    }

    D2D1_RECT_F const overlay_bounds =
        Overlay_panel_bounds(overlay_size_, monitor_rect_client_);
    D2D1_RECT_F const panel_bounds = To_d2d_rect(layout_.panel_rect);
    Paint_overlay_panel_chrome(rt, brush, overlay_bounds, panel_bounds);

    auto draw_text = [&](IDWriteTextFormat *format, std::wstring_view text,
                         D2D1_RECT_F bounds, D2D1_COLOR_F color,
                         DWRITE_TEXT_ALIGNMENT alignment,
                         DWRITE_PARAGRAPH_ALIGNMENT paragraph_alignment =
                             DWRITE_PARAGRAPH_ALIGNMENT_NEAR) {
        if (format == nullptr || text.empty()) {
            return;
        }
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (FAILED(dwrite->CreateTextLayout(
                text.data(), static_cast<UINT32>(text.size()), format,
                std::max(1.f, bounds.right - bounds.left),
                std::max(1.f, bounds.bottom - bounds.top), layout.GetAddressOf()))) {
            return;
        }
        layout->SetTextAlignment(alignment);
        layout->SetParagraphAlignment(paragraph_alignment);
        brush->SetColor(color);
        rt->DrawTextLayout(D2D1::Point2F(bounds.left, bounds.top), layout.Get(), brush);
    };

    D2D1_COLOR_F const field_fill =
        D2D1::ColorF(kPickerFieldFillRed / kOverlayPanelColorChannelMaxF,
                     kPickerFieldFillGreen / kOverlayPanelColorChannelMaxF,
                     kPickerFieldFillBlue / kOverlayPanelColorChannelMaxF, 1.f);

    auto draw_editable_field = [&](core::RectPx rect, std::wstring_view text,
                                   bool focused, bool hovered) {
        D2D1_RECT_F const rf = To_d2d_rect(rect);
        brush->SetColor(field_fill);
        rt->FillRectangle(rf, brush);

        D2D1_COLOR_F border_color = kOverlayPanelBorderColor;
        if (focused) {
            border_color = kBrandGreen;
        } else if (hovered) {
            border_color = D2D1::ColorF(kBrandPaper.r, kBrandPaper.g, kBrandPaper.b,
                                        kPickerFieldHoverBorderAlpha);
        }
        brush->SetColor(border_color);
        rt->DrawRectangle(D2D1::RectF(rf.left + 0.5f, rf.top + 0.5f, rf.right - 0.5f,
                                      rf.bottom - 0.5f),
                          brush, 1.f);

        float const text_left = rf.left + kPickerFieldTextPadPx;
        float const text_w =
            std::max(1.f, (rf.right - rf.left) - 2.f * kPickerFieldTextPadPx);
        float const text_h = std::max(1.f, rf.bottom - rf.top);
        wchar_t const *const text_ptr = text.empty() ? L"" : text.data();
        Microsoft::WRL::ComPtr<IDWriteTextLayout> field_layout;
        if (SUCCEEDED(dwrite->CreateTextLayout(
                text_ptr, static_cast<UINT32>(text.size()), dwrite_mono_.Get(), text_w,
                text_h, field_layout.GetAddressOf()))) {
            field_layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            field_layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            if (focused && state_.Has_edit_selection()) {
                FLOAT sel_x0 = 0.f;
                FLOAT sel_y0 = 0.f;
                DWRITE_HIT_TEST_METRICS m0{};
                FLOAT sel_x1 = 0.f;
                FLOAT sel_y1 = 0.f;
                DWRITE_HIT_TEST_METRICS m1{};
                if (SUCCEEDED(field_layout->HitTestTextPosition(
                        static_cast<UINT32>(state_.Edit_selection_start()), FALSE,
                        &sel_x0, &sel_y0, &m0)) &&
                    SUCCEEDED(field_layout->HitTestTextPosition(
                        static_cast<UINT32>(state_.Edit_selection_end()), FALSE,
                        &sel_x1, &sel_y1, &m1))) {
                    float const cy_mid = (rf.top + rf.bottom) / 2.f;
                    brush->SetColor(D2D1::ColorF(kBrandGreen.r, kBrandGreen.g,
                                                 kBrandGreen.b,
                                                 kPickerFieldSelectionAlpha));
                    rt->FillRectangle(
                        D2D1::RectF(
                            text_left + sel_x0, cy_mid - kPickerFieldCaretHalfHeightPx,
                            text_left + sel_x1, cy_mid + kPickerFieldCaretHalfHeightPx),
                        brush);
                }
            }

            if (!text.empty()) {
                brush->SetColor(kBrandPaper);
                rt->DrawTextLayout(D2D1::Point2F(text_left, rf.top), field_layout.Get(),
                                   brush);
            }

            if (focused) {
                FLOAT caret_x = 0.f;
                FLOAT caret_y = 0.f;
                DWRITE_HIT_TEST_METRICS caret_metrics{};
                if (SUCCEEDED(field_layout->HitTestTextPosition(
                        static_cast<UINT32>(state_.Edit_caret()), FALSE, &caret_x,
                        &caret_y, &caret_metrics))) {
                    float const cx = text_left + caret_x;
                    float const cy_mid = (rf.top + rf.bottom) / 2.f;
                    brush->SetColor(kBrandPaper);
                    rt->DrawLine(
                        D2D1::Point2F(cx, cy_mid - kPickerFieldCaretHalfHeightPx),
                        D2D1::Point2F(cx, cy_mid + kPickerFieldCaretHalfHeightPx),
                        brush, 1.f);
                }
            }
        }
    };

    float const pad = static_cast<float>(core::ColorPickerLayout::kPaddingPx);
    float const panel_l = panel_bounds.left;
    float const panel_t = panel_bounds.top;
    float const panel_r = panel_bounds.right;

    // Header title + divider rule.
    draw_text(
        dwrite_title_.Get(), L"Custom Annotation Color",
        D2D1::RectF(panel_l + pad, panel_t + kPickerTitleTopOffsetPx, panel_r - pad,
                    panel_t + kPickerTitleTopOffsetPx + kPickerTitleHeightPx),
        kBrandPaper, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    brush->SetColor(
        D2D1::ColorF(kBrandRule.r, kBrandRule.g, kBrandRule.b, kPickerRuleAlpha));
    rt->FillRectangle(D2D1::RectF(panel_l + pad, panel_t + kPickerRuleTopOffsetPx,
                                  panel_r - pad,
                                  panel_t + kPickerRuleTopOffsetPx + 1.f),
                      brush);

    // SV gradient square.
    core::HsvColor const hsv = state_.Hsv();
    D2D1_RECT_F const sv_rf = To_d2d_rect(layout_.sv_rect);
    COLORREF const pure_hue = core::Hue_to_pure_colorref(hsv.hue_degrees);
    brush->SetColor(Colorref_to_d2d_opaque(pure_hue));
    rt->FillRectangle(sv_rf, brush);

    sv_white_brush_->SetStartPoint(D2D1::Point2F(sv_rf.left, sv_rf.top));
    sv_white_brush_->SetEndPoint(D2D1::Point2F(sv_rf.right, sv_rf.top));
    rt->FillRectangle(sv_rf, sv_white_brush_.Get());

    sv_black_brush_->SetStartPoint(D2D1::Point2F(sv_rf.left, sv_rf.top));
    sv_black_brush_->SetEndPoint(D2D1::Point2F(sv_rf.left, sv_rf.bottom));
    rt->FillRectangle(sv_rf, sv_black_brush_.Get());

    brush->SetColor(kOverlayPanelBorderColor);
    rt->DrawRectangle(D2D1::RectF(sv_rf.left + 0.5f, sv_rf.top + 0.5f,
                                  sv_rf.right - 0.5f, sv_rf.bottom - 0.5f),
                      brush, 1.f);

    // SV reticle (clipped to SV square).
    float const reticle_x =
        sv_rf.left + hsv.saturation * std::max(1.f, sv_rf.right - sv_rf.left - 1.f);
    float const reticle_y =
        sv_rf.top + (1.f - hsv.value) * std::max(1.f, sv_rf.bottom - sv_rf.top - 1.f);
    D2D1_POINT_2F const reticle_center = D2D1::Point2F(reticle_x, reticle_y);
    rt->PushAxisAlignedClip(sv_rf, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f, 1.f));
    rt->DrawEllipse(D2D1::Ellipse(reticle_center, kPickerSvReticleOuterRadiusPx,
                                  kPickerSvReticleOuterRadiusPx),
                    brush, kPickerSvReticleOuterStrokePx);
    brush->SetColor(D2D1::ColorF(1.f, 1.f, 1.f, 1.f));
    rt->DrawEllipse(D2D1::Ellipse(reticle_center, kPickerSvReticleInnerRadiusPx,
                                  kPickerSvReticleInnerRadiusPx),
                    brush, kPickerSvReticleInnerStrokePx);
    rt->PopAxisAlignedClip();

    // Vertical Hue bar + handle.
    D2D1_RECT_F const hue_rf = To_d2d_rect(layout_.hue_rect);
    hue_bar_brush_->SetStartPoint(D2D1::Point2F(hue_rf.left, hue_rf.top));
    hue_bar_brush_->SetEndPoint(D2D1::Point2F(hue_rf.left, hue_rf.bottom));
    rt->FillRectangle(hue_rf, hue_bar_brush_.Get());
    brush->SetColor(kOverlayPanelBorderColor);
    rt->DrawRectangle(D2D1::RectF(hue_rf.left + 0.5f, hue_rf.top + 0.5f,
                                  hue_rf.right - 0.5f, hue_rf.bottom - 0.5f),
                      brush, 1.f);

    float const hue_y =
        hue_rf.top + (hsv.hue_degrees / kPickerHueFullCircleDeg) *
                         std::max(1.f, hue_rf.bottom - hue_rf.top - 1.f);
    D2D1_RECT_F const hue_handle = D2D1::RectF(
        hue_rf.left - kPickerHueHandleOutsetPx, hue_y - kPickerHueHandleHalfHeightPx,
        hue_rf.right + kPickerHueHandleOutsetPx, hue_y + kPickerHueHandleHalfHeightPx);
    brush->SetColor(kBrandPaper);
    rt->FillRectangle(hue_handle, brush);
    brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f, 1.f));
    rt->DrawRectangle(D2D1::RectF(hue_handle.left + 0.5f, hue_handle.top + 0.5f,
                                  hue_handle.right - 0.5f, hue_handle.bottom - 0.5f),
                      brush, 1.f);

    // Previous vs. New color swatches.
    D2D1_RECT_F const prev_rf = To_d2d_rect(layout_.prev_swatch_rect);
    D2D1_RECT_F const new_rf = To_d2d_rect(layout_.new_swatch_rect);
    draw_text(dwrite_label_.Get(), L"PREVIOUS",
              D2D1::RectF(
                  prev_rf.left, panel_t + kPickerSwatchLabelTopOffsetPx, prev_rf.right,
                  panel_t + kPickerSwatchLabelTopOffsetPx + kPickerSwatchLabelHeightPx),
              kBrandRule, DWRITE_TEXT_ALIGNMENT_LEADING);
    draw_text(dwrite_label_.Get(), L"NEW",
              D2D1::RectF(
                  new_rf.left, panel_t + kPickerSwatchLabelTopOffsetPx, new_rf.right,
                  panel_t + kPickerSwatchLabelTopOffsetPx + kPickerSwatchLabelHeightPx),
              kBrandRule, DWRITE_TEXT_ALIGNMENT_TRAILING);

    brush->SetColor(Colorref_to_d2d_opaque(state_.Initial_color()));
    rt->FillRectangle(prev_rf, brush);
    brush->SetColor(Colorref_to_d2d_opaque(state_.Current_color()));
    rt->FillRectangle(new_rf, brush);
    brush->SetColor(kOverlayPanelBorderColor);
    rt->DrawRectangle(D2D1::RectF(prev_rf.left + 0.5f, prev_rf.top + 0.5f,
                                  new_rf.right - 0.5f, new_rf.bottom - 0.5f),
                      brush, 1.f);

    // Eyedropper button.
    D2D1_RECT_F const eye_rf = To_d2d_rect(layout_.eyedropper_button_rect);
    ButtonDrawContext eye_ctx{};
    if (eyedropper_button_.Is_hovered() && !eyedropper_button_.Is_pressed()) {
        eye_ctx.fill_color = kBrandCallout;
    }
    eyedropper_button_.Draw_d2d(rt, brush, eye_ctx);
    Draw_button_eyedropper_glyph(
        rt, brush,
        D2D1::Point2F(eye_rf.left + kPickerButtonEyedropperIconInsetPx +
                          kPickerButtonEyedropperIconSizePx / 2.f,
                      (eye_rf.top + eye_rf.bottom) / 2.f),
        kPickerButtonEyedropperIconSizePx, kBrandInk);
    draw_text(dwrite_button_.Get(), L"Pick from screen",
              D2D1::RectF(eye_rf.left + kPickerButtonEyedropperTextLeftPx, eye_rf.top,
                          eye_rf.right - kPickerFieldTextPadPx, eye_rf.bottom),
              kBrandInk, DWRITE_TEXT_ALIGNMENT_CENTER,
              DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Hex field + RGB/HSL mode toggle.
    D2D1_RECT_F const hex_rf = To_d2d_rect(layout_.hex_field_rect);
    D2D1_RECT_F const rgb_mode_rf = To_d2d_rect(layout_.rgb_mode_button_rect);
    D2D1_RECT_F const hsl_mode_rf = To_d2d_rect(layout_.hsl_mode_button_rect);

    draw_text(
        dwrite_label_.Get(), L"HEX",
        D2D1::RectF(hex_rf.left, panel_t + kPickerHexLabelTopOffsetPx, hex_rf.right,
                    panel_t + kPickerHexLabelTopOffsetPx + kPickerFieldLabelHeightPx),
        state_.Hex_focused() ? kBrandPaper : kBrandRule, DWRITE_TEXT_ALIGNMENT_LEADING);
    draw_text(
        dwrite_label_.Get(), L"MODE",
        D2D1::RectF(rgb_mode_rf.left, panel_t + kPickerHexLabelTopOffsetPx,
                    hsl_mode_rf.right,
                    panel_t + kPickerHexLabelTopOffsetPx + kPickerFieldLabelHeightPx),
        kBrandRule, DWRITE_TEXT_ALIGNMENT_LEADING);

    draw_editable_field(layout_.hex_field_rect, state_.Hex_text(), state_.Hex_focused(),
                        hovered_field_ == core::ColorPickerField::Hex);

    bool const is_rgb = (state_.Color_model() == core::ColorPickerModel::Rgb);
    D2D1_COLOR_F const segment_hover_fill =
        D2D1::ColorF(kPickerSegmentHoverFillRed / kOverlayPanelColorChannelMaxF,
                     kPickerSegmentHoverFillGreen / kOverlayPanelColorChannelMaxF,
                     kPickerSegmentHoverFillBlue / kOverlayPanelColorChannelMaxF, 1.f);

    auto draw_mode_segment = [&](D2D1_RECT_F seg_rf, std::wstring_view label,
                                 bool active, bool hovered) {
        D2D1_COLOR_F const bg =
            active ? kBrandPaper : (hovered ? segment_hover_fill : field_fill);
        D2D1_COLOR_F const fg =
            active ? kBrandInk : (hovered ? kBrandPaper : kBrandRule);
        brush->SetColor(bg);
        rt->FillRectangle(seg_rf, brush);
        draw_text(dwrite_button_.Get(), label, seg_rf, fg, DWRITE_TEXT_ALIGNMENT_CENTER,
                  DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    };

    draw_mode_segment(rgb_mode_rf, L"RGB", is_rgb, hovered_rgb_mode_);
    draw_mode_segment(hsl_mode_rf, L"HSL", !is_rgb, hovered_hsl_mode_);
    brush->SetColor(kOverlayPanelBorderColor);
    rt->DrawRectangle(D2D1::RectF(rgb_mode_rf.left + 0.5f, rgb_mode_rf.top + 0.5f,
                                  hsl_mode_rf.right - 0.5f, hsl_mode_rf.bottom - 0.5f),
                      brush, 1.f);
    rt->DrawLine(D2D1::Point2F(rgb_mode_rf.right, rgb_mode_rf.top + 0.5f),
                 D2D1::Point2F(rgb_mode_rf.right, rgb_mode_rf.bottom - 0.5f), brush,
                 1.f);

    // Editable R/G/B or H/S/L channel fields.
    std::array<std::wstring_view, 3> const channel_labels =
        is_rgb ? std::array<std::wstring_view, 3>{{L"R", L"G", L"B"}}
               : std::array<std::wstring_view, 3>{{L"H (\u00B0)", L"S (%)", L"L (%)"}};
    for (size_t i = 0; i < layout_.channel_field_rects.size(); ++i) {
        core::ColorPickerField const field = Channel_field_at_index(i);
        bool const focused = (state_.Focused_field() == field);
        D2D1_RECT_F const ch_rf = To_d2d_rect(layout_.channel_field_rects[i]);
        draw_text(dwrite_label_.Get(), channel_labels[i],
                  D2D1::RectF(ch_rf.left, panel_t + kPickerChannelLabelTopOffsetPx,
                              ch_rf.right,
                              panel_t + kPickerChannelLabelTopOffsetPx +
                                  kPickerFieldLabelHeightPx),
                  focused ? kBrandPaper : kBrandRule, DWRITE_TEXT_ALIGNMENT_LEADING);
        draw_editable_field(layout_.channel_field_rects[i], state_.Channel_text(i),
                            focused, hovered_field_ == field);
    }

    // Apply (primary green) and Cancel (secondary paper) buttons.
    D2D1_RECT_F const apply_rf = To_d2d_rect(layout_.apply_button_rect);
    D2D1_COLOR_F const apply_fill =
        (apply_button_.Is_hovered() && !apply_button_.Is_pressed())
            ? D2D1::ColorF(
                  kPickerPrimaryButtonHoverRed / kOverlayPanelColorChannelMaxF,
                  kPickerPrimaryButtonHoverGreen / kOverlayPanelColorChannelMaxF,
                  kPickerPrimaryButtonHoverBlue / kOverlayPanelColorChannelMaxF, 1.f)
            : kBrandGreen;
    ButtonDrawContext const apply_ctx{
        .fill_color = apply_fill,
        .outline_color = D2D1::ColorF(
            kPickerPrimaryButtonOutlineRed / kOverlayPanelColorChannelMaxF,
            kPickerPrimaryButtonOutlineGreen / kOverlayPanelColorChannelMaxF, 0.f, 1.f),
    };
    apply_button_.Draw_d2d(rt, brush, apply_ctx);
    draw_text(dwrite_button_.Get(), L"Apply", apply_rf, kBrandInk,
              DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    D2D1_RECT_F const cancel_rf = To_d2d_rect(layout_.cancel_button_rect);
    ButtonDrawContext cancel_ctx{};
    if (cancel_button_.Is_hovered() && !cancel_button_.Is_pressed()) {
        cancel_ctx.fill_color = kBrandCallout;
    }
    cancel_button_.Draw_d2d(rt, brush, cancel_ctx);
    draw_text(dwrite_button_.Get(), L"Cancel", cancel_rf, kBrandInk,
              DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Footer keyboard hint.
    draw_text(
        dwrite_hint_.Get(),
        L"Tab fields \u00B7 \u2191\u2193 adjust \u00B7 Enter apply \u00B7 Esc cancel "
        L"\u00B7 Ctrl+V paste",
        D2D1::RectF(panel_l + pad, panel_t + kPickerHintTopOffsetPx, panel_r - pad,
                    panel_t + kPickerHintTopOffsetPx + kPickerHintHeightPx),
        D2D1::ColorF(kBrandRule.r, kBrandRule.g, kBrandRule.b, kPickerHintAlpha),
        DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    return true;
}

} // namespace greenflame
