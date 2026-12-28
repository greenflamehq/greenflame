#pragma once

#include "greenflame_core/color_picker.h"
#include "greenflame_core/monitor_rules.h"
#include "greenflame_core/rect_px.h"
#include "win/overlay_button.h"
#include "win/overlay_top_layer.h"

namespace greenflame {

class OverlayColorPickerDialog final : public IOverlayTopLayer {
  public:
    void Show_at_cursor(COLORREF initial_color, core::PointPx cursor_screen,
                        std::span<const core::MonitorWithBounds> monitors,
                        core::RectPx overlay_rect_screen);
    void Show_existing_layout();
    void Hide() noexcept;
    void Reset_device_resources() noexcept;

    [[nodiscard]] bool Is_visible() const noexcept override;
    [[nodiscard]] bool Is_dragging() const noexcept { return state_.Is_dragging(); }
    [[nodiscard]] COLORREF Current_color() const noexcept {
        return state_.Current_color();
    }
    [[nodiscard]] std::wstring Selected_or_full_copy_text() const {
        return state_.Selected_or_full_copy_text();
    }

    void Set_color(COLORREF color);
    [[nodiscard]] bool Update_hover(core::PointPx cursor_client) noexcept;
    [[nodiscard]] core::ColorPickerAction On_mouse_down(core::PointPx cursor_client);
    [[nodiscard]] bool On_mouse_move(core::PointPx cursor_client);
    [[nodiscard]] bool On_mouse_up(core::PointPx cursor_client) noexcept;
    [[nodiscard]] core::ColorPickerAction On_key(core::ColorPickerKey key,
                                                 bool shift_down = false);
    [[nodiscard]] bool On_char(wchar_t ch);
    [[nodiscard]] bool On_paste(std::wstring_view text);

    [[nodiscard]] bool Paint_d2d(ID2D1RenderTarget *rt, IDWriteFactory *dwrite,
                                 ID2D1SolidColorBrush *brush) noexcept override;

  private:
    void Layout_buttons() noexcept;
    [[nodiscard]] bool Ensure_dwrite_formats(IDWriteFactory *dwrite) noexcept;
    [[nodiscard]] bool Ensure_gradient_brushes(ID2D1RenderTarget *rt) noexcept;

    core::ColorPickerState state_ = {};
    core::ColorPickerLayout layout_ = {};
    std::optional<core::RectPx> monitor_rect_client_ = std::nullopt;
    D2D1_SIZE_F overlay_size_ = {};
    OverlayRectButton eyedropper_button_ = {};
    OverlayRectButton apply_button_ = {};
    OverlayRectButton cancel_button_ = {};
    ID2D1RenderTarget *cached_rt_ = nullptr;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> dwrite_title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> dwrite_label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> dwrite_button_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> dwrite_mono_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> dwrite_hint_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sv_white_brush_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sv_black_brush_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> hue_bar_brush_;
    core::ColorPickerField hovered_field_ = core::ColorPickerField::None;
    bool hovered_rgb_mode_ = false;
    bool hovered_hsl_mode_ = false;
    bool visible_ = false;
};

} // namespace greenflame
