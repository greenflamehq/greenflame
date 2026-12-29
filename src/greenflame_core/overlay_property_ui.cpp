#include "greenflame_core/overlay_property_ui.h"

namespace greenflame::core {

namespace {

constexpr int32_t kMonitorEdgeMarginPx = 6;
constexpr int32_t kMinScrollbarThumbHeightPx = 18;
constexpr size_t kMaxFontFilterChars = 64;

[[nodiscard]] std::wstring To_lower_copy(std::wstring_view text) {
    std::wstring out;
    out.reserve(text.size());
    for (wchar_t const ch : text) {
        out.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    return out;
}

[[nodiscard]] bool Equals_case_insensitive(std::wstring_view a,
                                           std::wstring_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] RectPx Pick_monitor_for_point(PointPx point,
                                            std::span<const RectPx> monitors) noexcept {
    if (monitors.empty()) {
        return {};
    }
    for (RectPx const &mon : monitors) {
        RectPx const norm = mon.Normalized();
        if (norm.Contains(point)) {
            return norm;
        }
    }

    RectPx best = monitors.front().Normalized();
    int64_t best_dist_sq = std::numeric_limits<int64_t>::max();
    for (RectPx const &mon : monitors) {
        RectPx const norm = mon.Normalized();
        if (norm.Is_empty()) {
            continue;
        }
        int32_t const cx = std::clamp(point.x, norm.left, norm.right - 1);
        int32_t const cy = std::clamp(point.y, norm.top, norm.bottom - 1);
        int64_t const dx = static_cast<int64_t>(point.x) - static_cast<int64_t>(cx);
        int64_t const dy = static_cast<int64_t>(point.y) - static_cast<int64_t>(cy);
        int64_t const dist_sq = dx * dx + dy * dy;
        if (dist_sq < best_dist_sq) {
            best_dist_sq = dist_sq;
            best = norm;
        }
    }
    return best;
}

[[nodiscard]] RectPx Pick_monitor_for_rect(RectPx rect,
                                           std::span<const RectPx> monitors) noexcept {
    RectPx const norm = rect.Normalized();
    PointPx const center{(norm.left + norm.right) / 2, (norm.top + norm.bottom) / 2};
    if (monitors.empty()) {
        return {};
    }
    RectPx best = {};
    int64_t best_area = -1;
    for (RectPx const &mon : monitors) {
        RectPx const mon_norm = mon.Normalized();
        std::optional<RectPx> const inter = RectPx::Intersect(norm, mon_norm);
        if (!inter.has_value()) {
            continue;
        }
        int64_t const area = static_cast<int64_t>(inter->Width()) *
                             static_cast<int64_t>(inter->Height());
        if (area > best_area) {
            best_area = area;
            best = mon_norm;
        }
    }
    if (best_area > 0) {
        return best;
    }
    return Pick_monitor_for_point(center, monitors);
}

[[nodiscard]] int32_t Clamp_x_to_monitor(int32_t left, int32_t width,
                                         RectPx monitor) noexcept {
    if (monitor.Is_empty()) {
        return left;
    }
    int32_t const min_left = monitor.left + kMonitorEdgeMarginPx;
    int32_t const max_left = monitor.right - kMonitorEdgeMarginPx - width;
    if (min_left > max_left) {
        return monitor.left + (monitor.Width() - width) / 2;
    }
    return std::clamp(left, min_left, max_left);
}

[[nodiscard]] int32_t Clamp_y_to_monitor(int32_t top, int32_t height,
                                         RectPx monitor) noexcept {
    if (monitor.Is_empty()) {
        return top;
    }
    int32_t const min_top = monitor.top + kMonitorEdgeMarginPx;
    int32_t const max_top = monitor.bottom - kMonitorEdgeMarginPx - height;
    if (min_top > max_top) {
        return monitor.top + (monitor.Height() - height) / 2;
    }
    return std::clamp(top, min_top, max_top);
}

[[nodiscard]] bool Fits_vertically_in_monitor(int32_t top, int32_t height,
                                              RectPx monitor) noexcept {
    if (monitor.Is_empty()) {
        return true;
    }
    return top >= monitor.top + kMonitorEdgeMarginPx &&
           top + height <= monitor.bottom - kMonitorEdgeMarginPx;
}

[[nodiscard]] bool Overlaps_optional_rect(RectPx rect,
                                          std::optional<RectPx> const &other) noexcept {
    if (!other.has_value() || other->Is_empty()) {
        return false;
    }
    return RectPx::Intersect(rect, other->Normalized()).has_value();
}

[[nodiscard]] std::wstring Format_size_label(int32_t value, bool points) {
    return std::to_wstring(value) + (points ? L" pt" : L" px");
}

void Append_pill_item(std::vector<PillControlItem> &items, int32_t &cursor_x,
                      bool divider_before, PillControlKind kind, int32_t width,
                      std::wstring label, COLORREF color, int32_t value, bool active) {
    int32_t divider_x = 0;
    if (!items.empty()) {
        if (divider_before) {
            divider_x = cursor_x + (kPropertyPillDividerWidthPx / 2);
            cursor_x += kPropertyPillDividerWidthPx;
        } else {
            cursor_x += kPropertyPillItemGapPx;
        }
    }
    int32_t const top = (kPropertyPillHeightPx - kPropertyPillControlHeightPx) / 2;
    items.push_back(PillControlItem{
        .kind = kind,
        .bounds = RectPx::From_ltrb(cursor_x, top, cursor_x + width,
                                    top + kPropertyPillControlHeightPx),
        .label = std::move(label),
        .color = color,
        .value = value,
        .divider_x = divider_x,
        .active = active,
        .divider_before = divider_before && !items.empty(),
    });
    cursor_x += width;
}

void Append_size_stepper(std::vector<PillControlItem> &items, int32_t &cursor_x,
                         int32_t display_value, bool points) {
    Append_pill_item(items, cursor_x, /*divider_before=*/true,
                     PillControlKind::SizeDecrement, kPropertyPillSizeStepButtonWidthPx,
                     L"\u2212", 0, -1, false);
    Append_pill_item(items, cursor_x, /*divider_before=*/false,
                     PillControlKind::SizeValue, kPropertyPillSizeValueWidthPx,
                     Format_size_label(display_value, points), 0, display_value, false);
    Append_pill_item(items, cursor_x, /*divider_before=*/false,
                     PillControlKind::SizeIncrement, kPropertyPillSizeStepButtonWidthPx,
                     L"+", 0, 1, false);
}

void Append_highlighter_opacity_chips(std::vector<PillControlItem> &items,
                                      int32_t &cursor_x, int32_t current_opacity) {
    size_t const active_idx = Closest_highlighter_opacity_preset_index(current_opacity);
    for (size_t i = 0; i < kHighlighterOpacityPresets.size(); ++i) {
        int32_t const preset = kHighlighterOpacityPresets[i];
        Append_pill_item(items, cursor_x, /*divider_before=*/(i == 0),
                         PillControlKind::HighlighterOpacity,
                         kPropertyPillOpacityChipWidthPx,
                         std::to_wstring(preset) + L"%", 0, preset, i == active_idx);
    }
}

void Append_font_combo(std::vector<PillControlItem> &items, int32_t &cursor_x,
                       PillBuildParams const &params) {
    std::wstring const display =
        (params.font_dropdown_open && !params.font_filter_text.empty())
            ? params.font_filter_text
            : params.font_family_label;
    Append_pill_item(items, cursor_x, /*divider_before=*/true,
                     PillControlKind::FontCombo, kPropertyPillFontComboWidthPx, display,
                     0, 0, params.font_dropdown_open);
}

} // namespace

// ---------------------------------------------------------------------------
// PillLayout
// ---------------------------------------------------------------------------

std::optional<size_t> PillLayout::Hit_test(PointPx pt) const noexcept {
    if (!visible || !bounds.Contains(pt)) {
        return std::nullopt;
    }
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].bounds.Contains(pt)) {
            return i;
        }
    }
    return std::nullopt;
}

PillControlItem const *PillLayout::Find_control(PillControlKind kind) const noexcept {
    for (PillControlItem const &item : items) {
        if (item.kind == kind) {
            return &item;
        }
    }
    return nullptr;
}

PillLayout Compute_pill_layout(PillBuildParams const &params) {
    PillLayout layout{};
    RectPx const selection = params.selection.Normalized();
    if (params.subject == PropertyPillSubjectKind::None || selection.Is_empty()) {
        return layout;
    }

    int32_t cursor_x = kPropertyPillHorizontalPadPx;
    if (params.subject == PropertyPillSubjectKind::LiveTextEdit) {
        layout.is_live_text_edit = true;
        Append_pill_item(layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                         kPropertyPillColorDotButtonWidthPx, L"", params.active_color,
                         0, false);
        Append_font_combo(layout.items, cursor_x, params);
        Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                            /*points=*/true);
        Append_pill_item(layout.items, cursor_x, /*divider_before=*/true,
                         PillControlKind::TextBold, kPropertyPillStyleToggleWidthPx,
                         L"B", 0, 0, params.live_text_style_flags.bold);
        Append_pill_item(layout.items, cursor_x, false, PillControlKind::TextItalic,
                         kPropertyPillStyleToggleWidthPx, L"I", 0, 0,
                         params.live_text_style_flags.italic);
        Append_pill_item(layout.items, cursor_x, false, PillControlKind::TextUnderline,
                         kPropertyPillStyleToggleWidthPx, L"U", 0, 0,
                         params.live_text_style_flags.underline);
        Append_pill_item(layout.items, cursor_x, false,
                         PillControlKind::TextStrikethrough,
                         kPropertyPillStyleToggleWidthPx, L"S", 0, 0,
                         params.live_text_style_flags.strikethrough);
    } else if (params.subject == PropertyPillSubjectKind::SelectedAnnotation) {
        if (params.selected_kind == AnnotationKind::Bubble) {
            return layout;
        }
        layout.is_selection_edit = true;
        layout.is_highlighter = params.selected_kind == AnnotationKind::Freehand &&
                                params.selected_is_highlighter;
        switch (params.selected_kind) {
        case AnnotationKind::Freehand:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            if (params.selected_is_highlighter) {
                Append_highlighter_opacity_chips(layout.items, cursor_x,
                                                 params.highlighter_opacity_percent);
            }
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                false);
            break;
        case AnnotationKind::Line:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            Append_pill_item(layout.items, cursor_x, /*divider_before=*/true,
                             PillControlKind::LineArrowNone,
                             kPropertyPillArrowButtonWidthPx, L"\u2500", 0, 0,
                             params.selected_line_arrow_mode == LineArrowMode::None);
            Append_pill_item(layout.items, cursor_x, false,
                             PillControlKind::LineArrowEnd,
                             kPropertyPillArrowButtonWidthPx, L"\u2192", 0, 0,
                             params.selected_line_arrow_mode == LineArrowMode::End);
            Append_pill_item(layout.items, cursor_x, false,
                             PillControlKind::LineArrowStart,
                             kPropertyPillArrowButtonWidthPx, L"\u2190", 0, 0,
                             params.selected_line_arrow_mode == LineArrowMode::Start);
            Append_pill_item(layout.items, cursor_x, false,
                             PillControlKind::LineArrowBoth,
                             kPropertyPillArrowButtonWidthPx, L"\u2194", 0, 0,
                             params.selected_line_arrow_mode == LineArrowMode::Both);
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                false);
            break;
        case AnnotationKind::Rectangle:
        case AnnotationKind::Ellipse:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            Append_pill_item(layout.items, cursor_x, /*divider_before=*/true,
                             PillControlKind::ShapeOutlined,
                             kPropertyPillToggleChipWidthPx, L"Outline", 0, 0,
                             !params.selected_shape_filled);
            Append_pill_item(layout.items, cursor_x, false,
                             PillControlKind::ShapeFilled,
                             kPropertyPillToggleChipWidthPx, L"Filled", 0, 1,
                             params.selected_shape_filled);
            if (!params.selected_shape_filled) {
                Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                    false);
            }
            break;
        case AnnotationKind::Obfuscate:
            Append_pill_item(layout.items, cursor_x, false,
                             PillControlKind::ObfuscateBlur,
                             kPropertyPillObfuscateBlurWidthPx, L"Blur", 0, 1,
                             params.obfuscate_blur_mode);
            Append_pill_item(layout.items, cursor_x, false,
                             PillControlKind::ObfuscatePixelate,
                             kPropertyPillObfuscatePixelateWidthPx, L"Pixelate", 0, 0,
                             !params.obfuscate_blur_mode);
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                false);
            break;
        case AnnotationKind::Text:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            Append_font_combo(layout.items, cursor_x, params);
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                /*points=*/true);
            break;
        case AnnotationKind::Bubble:
            return layout;
        }
    } else if (params.subject == PropertyPillSubjectKind::CreationTool) {
        layout.is_highlighter = params.creation_tool == AnnotationToolId::Highlighter;
        switch (params.creation_tool) {
        case AnnotationToolId::Freehand:
        case AnnotationToolId::Line:
        case AnnotationToolId::Rectangle:
        case AnnotationToolId::Ellipse:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                false);
            break;
        case AnnotationToolId::FilledRectangle:
        case AnnotationToolId::FilledEllipse:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            break;
        case AnnotationToolId::Highlighter:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            Append_highlighter_opacity_chips(layout.items, cursor_x,
                                             params.highlighter_opacity_percent);
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                false);
            break;
        case AnnotationToolId::Obfuscate:
            Append_pill_item(layout.items, cursor_x, false,
                             PillControlKind::ObfuscateBlur,
                             kPropertyPillObfuscateBlurWidthPx, L"Blur", 0, 1,
                             params.obfuscate_blur_mode);
            Append_pill_item(layout.items, cursor_x, false,
                             PillControlKind::ObfuscatePixelate,
                             kPropertyPillObfuscatePixelateWidthPx, L"Pixelate", 0, 0,
                             !params.obfuscate_blur_mode);
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                false);
            break;
        case AnnotationToolId::Text:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            Append_font_combo(layout.items, cursor_x, params);
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                /*points=*/true);
            break;
        case AnnotationToolId::Bubble:
            Append_pill_item(
                layout.items, cursor_x, false, PillControlKind::ColorSwatch,
                kPropertyPillColorDotButtonWidthPx, L"", params.active_color, 0, false);
            Append_font_combo(layout.items, cursor_x, params);
            Append_size_stepper(layout.items, cursor_x, params.display_size_value,
                                false);
            break;
        }
    }

    if (layout.items.empty()) {
        return layout;
    }

    int32_t const pill_width = cursor_x + kPropertyPillHorizontalPadPx;
    int32_t const pill_height = kPropertyPillHeightPx;

    bool const is_edit_pill =
        params.subject == PropertyPillSubjectKind::SelectedAnnotation ||
        params.subject == PropertyPillSubjectKind::LiveTextEdit;
    bool const force_dock = params.subject == PropertyPillSubjectKind::CreationTool ||
                            selection.Width() < kPropertyPillNarrowCaptureWidthPx ||
                            params.target_bounds.Normalized().Is_empty();

    RectPx const target = params.target_bounds.Normalized();
    RectPx const selection_monitor =
        Pick_monitor_for_rect(selection, params.available_monitors);

    auto const make_centered_candidate = [&](int32_t center_x, int32_t top,
                                             RectPx monitor) noexcept -> RectPx {
        int32_t const left =
            Clamp_x_to_monitor(center_x - pill_width / 2, pill_width, monitor);
        return RectPx::From_ltrb(left, top, left + pill_width, top + pill_height);
    };
    auto const make_left_candidate = [&](int32_t anchor_left, int32_t top,
                                         RectPx monitor) noexcept -> RectPx {
        int32_t const left = Clamp_x_to_monitor(anchor_left, pill_width, monitor);
        return RectPx::From_ltrb(left, top, left + pill_width, top + pill_height);
    };
    auto const make_dock_candidate = [&](int32_t top,
                                         RectPx monitor) noexcept -> RectPx {
        if (is_edit_pill) {
            return make_left_candidate(selection.left, top, monitor);
        }
        int32_t const sel_cx = (selection.left + selection.right) / 2;
        return make_centered_candidate(sel_cx, top, monitor);
    };

    bool placed = false;
    if (is_edit_pill && params.locked_anchor.has_value()) {
        RectPx const anchor_monitor = Pick_monitor_for_point(
            PointPx{params.locked_anchor->left, params.locked_anchor->top},
            params.available_monitors);
        int32_t const left =
            Clamp_x_to_monitor(params.locked_anchor->left, pill_width, anchor_monitor);
        int32_t top = params.locked_anchor->top;
        if (params.subject == PropertyPillSubjectKind::LiveTextEdit &&
            params.locked_anchor->placement == PillPlacementMode::FloatingBelow &&
            !target.Is_empty()) {
            int32_t const min_below_top = target.bottom + kPropertyPillFloatGapPx;
            if (top < min_below_top) {
                top = min_below_top;
            }
        }
        top = Clamp_y_to_monitor(top, pill_height, anchor_monitor);
        layout.bounds =
            RectPx::From_ltrb(left, top, left + pill_width, top + pill_height);
        layout.placement = params.locked_anchor->placement;
        placed = true;
    }

    if (!placed && !force_dock) {
        RectPx const target_monitor =
            Pick_monitor_for_rect(target, params.available_monitors);

        int32_t const above_top = target.top - kPropertyPillFloatGapPx - pill_height;
        RectPx const above_rect =
            make_left_candidate(target.left, above_top, target_monitor);
        if (Fits_vertically_in_monitor(above_top, pill_height, target_monitor) &&
            !Overlaps_optional_rect(above_rect, params.toolbar_bounds)) {
            layout.bounds = above_rect;
            layout.placement = PillPlacementMode::FloatingAbove;
            placed = true;
        }

        if (!placed) {
            int32_t const below_top = target.bottom + kPropertyPillFloatGapPx;
            RectPx const below_rect =
                make_left_candidate(target.left, below_top, target_monitor);
            if (Fits_vertically_in_monitor(below_top, pill_height, target_monitor) &&
                !Overlaps_optional_rect(below_rect, params.toolbar_bounds)) {
                layout.bounds = below_rect;
                layout.placement = PillPlacementMode::FloatingBelow;
                placed = true;
            }
        }
    }

    if (!placed) {
        // 1. Dock outside top border (opposite the bottom-preferring toolbar).
        int32_t const dock_top_y = selection.top - kPropertyPillDockGapPx - pill_height;
        RectPx const dock_top_rect = make_dock_candidate(dock_top_y, selection_monitor);
        if (Fits_vertically_in_monitor(dock_top_y, pill_height, selection_monitor) &&
            !Overlaps_optional_rect(dock_top_rect, params.toolbar_bounds)) {
            layout.bounds = dock_top_rect;
            layout.placement = PillPlacementMode::DockedTop;
            placed = true;
        }

        // 2. Dock outside bottom border.
        if (!placed) {
            int32_t const dock_bot_y = selection.bottom + kPropertyPillDockGapPx;
            RectPx const dock_bot_rect =
                make_dock_candidate(dock_bot_y, selection_monitor);
            if (Fits_vertically_in_monitor(dock_bot_y, pill_height,
                                           selection_monitor) &&
                !Overlaps_optional_rect(dock_bot_rect, params.toolbar_bounds)) {
                layout.bounds = dock_bot_rect;
                layout.placement = PillPlacementMode::DockedBottom;
                placed = true;
            }
        }

        // 3. Stack just outside the toolbar if the toolbar occupied both top/bottom.
        if (!placed && params.toolbar_bounds.has_value() &&
            !params.toolbar_bounds->Is_empty()) {
            RectPx const tb = params.toolbar_bounds->Normalized();
            int32_t const above_tb_y = tb.top - kPropertyPillDockGapPx - pill_height;
            if (Fits_vertically_in_monitor(above_tb_y, pill_height,
                                           selection_monitor)) {
                layout.bounds = make_dock_candidate(above_tb_y, selection_monitor);
                layout.placement = PillPlacementMode::DockedTop;
                placed = true;
            } else {
                int32_t const below_tb_y = tb.bottom + kPropertyPillDockGapPx;
                if (Fits_vertically_in_monitor(below_tb_y, pill_height,
                                               selection_monitor)) {
                    layout.bounds = make_dock_candidate(below_tb_y, selection_monitor);
                    layout.placement = PillPlacementMode::DockedBottom;
                    placed = true;
                }
            }
        }

        // 4. Inside top fallback when selection fills the entire monitor.
        if (!placed) {
            int32_t const inside_y = Clamp_y_to_monitor(
                selection.top + kPropertyPillDockGapPx, pill_height, selection_monitor);
            layout.bounds = make_dock_candidate(inside_y, selection_monitor);
            layout.placement = PillPlacementMode::InsideTopFallback;
        }
    }

    for (PillControlItem &item : layout.items) {
        item.bounds = RectPx::From_ltrb(layout.bounds.left + item.bounds.left,
                                        layout.bounds.top + item.bounds.top,
                                        layout.bounds.left + item.bounds.right,
                                        layout.bounds.top + item.bounds.bottom);
        if (item.divider_before) {
            item.divider_x += layout.bounds.left;
        }
    }

    layout.visible = true;
    return layout;
}

// ---------------------------------------------------------------------------
// SwatchStripLayout
// ---------------------------------------------------------------------------

std::optional<size_t> SwatchStripLayout::Hit_test(PointPx pt) const noexcept {
    if (!visible || !bounds.Contains(pt)) {
        return std::nullopt;
    }
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].bounds.Contains(pt)) {
            return i;
        }
    }
    return std::nullopt;
}

size_t SwatchStripLayout::Swatch_count() const noexcept {
    size_t count = 0;
    for (SwatchStripItem const &item : items) {
        if (item.kind == SwatchStripItemKind::PresetColor ||
            item.kind == SwatchStripItemKind::CustomColor) {
            ++count;
        }
    }
    return count;
}

SwatchStripLayout Compute_swatch_strip_layout(SwatchStripBuildParams const &params) {
    SwatchStripLayout layout{};
    layout.is_highlighter = params.is_highlighter;

    int32_t cursor_x = kSwatchStripPadPx;
    int32_t const dot_top = (kSwatchStripHeightPx - kSwatchDotSizePx) / 2;
    int32_t const action_top = (kSwatchStripHeightPx - kSwatchActionButtonSizePx) / 2;

    if (params.is_highlighter) {
        for (size_t i = 0; i < kHighlighterColorSlotCount; ++i) {
            if (i > 0) {
                cursor_x += kSwatchDotGapPx;
            }
            bool const selected =
                params.active_preset_index.has_value()
                    ? (*params.active_preset_index == i)
                    : (params.highlighter_colors[i] == params.active_color);
            layout.items.push_back(SwatchStripItem{
                .kind = SwatchStripItemKind::PresetColor,
                .bounds =
                    RectPx::From_ltrb(cursor_x, dot_top, cursor_x + kSwatchDotSizePx,
                                      dot_top + kSwatchDotSizePx),
                .color = params.highlighter_colors[i],
                .slot_index = i,
                .selected = selected,
            });
            cursor_x += kSwatchDotSizePx;
        }
    } else {
        bool any_preset_matched = false;
        for (size_t i = 0; i < kAnnotationColorSlotCount; ++i) {
            if (i > 0) {
                cursor_x += kSwatchDotGapPx;
            }
            bool const selected =
                params.active_preset_index.has_value()
                    ? (!params.active_is_custom && *params.active_preset_index == i)
                    : (params.annotation_colors[i] == params.active_color);
            any_preset_matched = any_preset_matched || selected;
            layout.items.push_back(SwatchStripItem{
                .kind = SwatchStripItemKind::PresetColor,
                .bounds =
                    RectPx::From_ltrb(cursor_x, dot_top, cursor_x + kSwatchDotSizePx,
                                      dot_top + kSwatchDotSizePx),
                .color = params.annotation_colors[i],
                .slot_index = i,
                .selected = selected,
            });
            cursor_x += kSwatchDotSizePx;
        }

        // Divider + Custom color slot.
        int32_t const custom_div_x = cursor_x + (kSwatchStripDividerWidthPx / 2);
        cursor_x += kSwatchStripDividerWidthPx;
        bool const custom_selected =
            params.active_is_custom ||
            (!any_preset_matched && params.custom_color == params.active_color);
        layout.items.push_back(SwatchStripItem{
            .kind = SwatchStripItemKind::CustomColor,
            .bounds = RectPx::From_ltrb(cursor_x, dot_top, cursor_x + kSwatchDotSizePx,
                                        dot_top + kSwatchDotSizePx),
            .color = params.custom_color,
            .slot_index = kAnnotationColorSlotCount,
            .divider_x = custom_div_x,
            .selected = custom_selected,
            .divider_before = true,
        });
        cursor_x += kSwatchDotSizePx;

        // Divider + Color Picker + Eyedropper action buttons.
        int32_t const action_div_x = cursor_x + (kSwatchStripDividerWidthPx / 2);
        cursor_x += kSwatchStripDividerWidthPx;
        layout.items.push_back(SwatchStripItem{
            .kind = SwatchStripItemKind::ColorPicker,
            .bounds = RectPx::From_ltrb(cursor_x, action_top,
                                        cursor_x + kSwatchActionButtonSizePx,
                                        action_top + kSwatchActionButtonSizePx),
            .color = 0,
            .slot_index = 0,
            .divider_x = action_div_x,
            .selected = false,
            .divider_before = true,
        });
        cursor_x += kSwatchActionButtonSizePx + kSwatchDotGapPx;
        layout.items.push_back(SwatchStripItem{
            .kind = SwatchStripItemKind::Eyedropper,
            .bounds = RectPx::From_ltrb(cursor_x, action_top,
                                        cursor_x + kSwatchActionButtonSizePx,
                                        action_top + kSwatchActionButtonSizePx),
            .color = 0,
            .slot_index = 0,
            .selected = false,
        });
        cursor_x += kSwatchActionButtonSizePx;
    }

    int32_t const strip_width = cursor_x + kSwatchStripPadPx;
    int32_t const strip_height = kSwatchStripHeightPx;

    int32_t left = 0;
    int32_t top = 0;
    RectPx monitor = {};
    if (params.anchor_pill_bounds.has_value() &&
        !params.anchor_pill_bounds->Is_empty()) {
        RectPx const pill = params.anchor_pill_bounds->Normalized();
        monitor = Pick_monitor_for_rect(pill, params.available_monitors);
        int32_t const raw_left =
            params.anchor_button_bounds.has_value()
                ? params.anchor_button_bounds->left - kSwatchStripPadPx
                : pill.left;
        left = Clamp_x_to_monitor(raw_left, strip_width, monitor);

        int32_t const above_y = pill.top - kSwatchStripAnchorGapPx - strip_height;
        int32_t const below_y = pill.bottom + kSwatchStripAnchorGapPx;
        if (params.prefer_above_anchor) {
            if (Fits_vertically_in_monitor(above_y, strip_height, monitor)) {
                top = above_y;
            } else if (Fits_vertically_in_monitor(below_y, strip_height, monitor)) {
                top = below_y;
            } else {
                top = Clamp_y_to_monitor(above_y, strip_height, monitor);
            }
        } else {
            if (Fits_vertically_in_monitor(below_y, strip_height, monitor)) {
                top = below_y;
            } else if (Fits_vertically_in_monitor(above_y, strip_height, monitor)) {
                top = above_y;
            } else {
                top = Clamp_y_to_monitor(below_y, strip_height, monitor);
            }
        }
    } else {
        monitor =
            Pick_monitor_for_point(params.anchor_cursor, params.available_monitors);
        left = Clamp_x_to_monitor(params.anchor_cursor.x - strip_width / 2, strip_width,
                                  monitor);
        top = Clamp_y_to_monitor(params.anchor_cursor.y - strip_height / 2,
                                 strip_height, monitor);
    }

    layout.bounds =
        RectPx::From_ltrb(left, top, left + strip_width, top + strip_height);
    for (SwatchStripItem &item : layout.items) {
        item.bounds =
            RectPx::From_ltrb(left + item.bounds.left, top + item.bounds.top,
                              left + item.bounds.right, top + item.bounds.bottom);
        if (item.divider_before) {
            item.divider_x += left;
        }
    }
    layout.visible = true;
    return layout;
}

std::optional<size_t> Navigate_swatch_strip(size_t item_count,
                                            std::optional<size_t> current,
                                            int delta) noexcept {
    if (item_count == 0) {
        return std::nullopt;
    }
    if (delta == 0) {
        return current.has_value()
                   ? std::optional<size_t>{std::min(*current, item_count - 1)}
                   : std::optional<size_t>{0};
    }
    int64_t const n = static_cast<int64_t>(item_count);
    int64_t const start =
        current.has_value() ? static_cast<int64_t>(*current) : (delta > 0 ? -1 : 0);
    int64_t const next = ((start + delta) % n + n) % n;
    return static_cast<size_t>(next);
}

std::optional<size_t> Swatch_strip_index_for_digit_key(SwatchStripLayout const &layout,
                                                       wchar_t digit_char) noexcept {
    if (!layout.visible || digit_char < L'1' || digit_char > L'9') {
        return std::nullopt;
    }
    size_t const slot = static_cast<size_t>(digit_char - L'1');
    if (layout.is_highlighter) {
        if (slot < kHighlighterColorSlotCount && slot < layout.items.size()) {
            return slot;
        }
        return std::nullopt;
    }
    if (slot <= kAnnotationColorSlotCount && slot < layout.items.size()) {
        return slot;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// FontComboModel & FontDropdownLayout
// ---------------------------------------------------------------------------

void FontComboModel::Set_fonts(std::array<std::wstring_view, 4> configured_defaults,
                               std::span<const std::wstring> system_families) {
    constexpr std::array<TextFontChoice, 4> choices = {{
        TextFontChoice::Sans,
        TextFontChoice::Serif,
        TextFontChoice::Mono,
        TextFontChoice::Art,
    }};

    pinned_defaults_.clear();
    for (size_t i = 0; i < configured_defaults.size(); ++i) {
        std::wstring_view const name = configured_defaults[i].empty()
                                           ? kDefaultTextFontFamilies[i]
                                           : configured_defaults[i];
        bool duplicate = false;
        for (FontDropdownEntry const &existing : pinned_defaults_) {
            if (Equals_case_insensitive(existing.family, name)) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            pinned_defaults_.push_back(FontDropdownEntry{
                .family = std::wstring(name),
                .preset_choice = choices[i],
                .is_pinned_default = true,
                .divider_before = false,
            });
        }
    }

    system_entries_.clear();
    system_entries_.reserve(system_families.size());
    for (std::wstring const &fam : system_families) {
        if (fam.empty()) {
            continue;
        }
        system_entries_.push_back(FontDropdownEntry{
            .family = fam,
            .preset_choice = std::nullopt,
            .is_pinned_default = false,
            .divider_before = false,
        });
    }
    std::ranges::sort(system_entries_,
                      [](FontDropdownEntry const &a, FontDropdownEntry const &b) {
                          return To_lower_copy(a.family) < To_lower_copy(b.family);
                      });
    // Deduplicate case-insensitively.
    std::vector<FontDropdownEntry> unique_system;
    unique_system.reserve(system_entries_.size());
    for (FontDropdownEntry &entry : system_entries_) {
        if (!unique_system.empty() &&
            Equals_case_insensitive(unique_system.back().family, entry.family)) {
            continue;
        }
        unique_system.push_back(std::move(entry));
    }
    system_entries_ = std::move(unique_system);

    if (open_) {
        Rebuild_filtered();
    }
}

void FontComboModel::Open(std::wstring_view active_family) {
    open_ = true;
    active_family_.assign(active_family);
    filter_.clear();
    scroll_offset_ = 0;
    Rebuild_filtered();

    highlighted_index_ = std::nullopt;
    for (size_t i = 0; i < filtered_.size(); ++i) {
        if (Equals_case_insensitive(filtered_[i].family, active_family_)) {
            highlighted_index_ = i;
            break;
        }
    }
    if (!highlighted_index_.has_value() && !filtered_.empty()) {
        highlighted_index_ = 0;
    }
    Ensure_highlighted_visible();
}

void FontComboModel::Close() noexcept {
    open_ = false;
    filter_.clear();
    highlighted_index_ = std::nullopt;
    scroll_offset_ = 0;
}

void FontComboModel::Set_filter(std::wstring_view filter) {
    filter_.assign(filter.substr(0, std::min(filter.size(), kMaxFontFilterChars)));
    scroll_offset_ = 0;
    Rebuild_filtered();
    highlighted_index_ = filtered_.empty() ? std::nullopt : std::optional<size_t>{0};
    Ensure_highlighted_visible();
}

bool FontComboModel::Append_filter_char(wchar_t ch) {
    if (!open_ || filter_.size() >= kMaxFontFilterChars) {
        return false;
    }
    filter_.push_back(ch);
    scroll_offset_ = 0;
    Rebuild_filtered();
    highlighted_index_ = filtered_.empty() ? std::nullopt : std::optional<size_t>{0};
    Ensure_highlighted_visible();
    return true;
}

bool FontComboModel::Backspace_filter() {
    if (!open_ || filter_.empty()) {
        return false;
    }
    filter_.pop_back();
    scroll_offset_ = 0;
    Rebuild_filtered();
    if (!filtered_.empty()) {
        highlighted_index_ = 0;
        for (size_t i = 0; i < filtered_.size(); ++i) {
            if (Equals_case_insensitive(filtered_[i].family, active_family_)) {
                highlighted_index_ = i;
                break;
            }
        }
    } else {
        highlighted_index_ = std::nullopt;
    }
    Ensure_highlighted_visible();
    return true;
}

size_t FontComboModel::Visible_row_count() const noexcept {
    return std::min(filtered_.size(), kFontDropdownMaxVisibleRows);
}

FontDropdownEntry const *FontComboModel::Highlighted_entry() const noexcept {
    if (!highlighted_index_.has_value() || *highlighted_index_ >= filtered_.size()) {
        return nullptr;
    }
    return &filtered_[*highlighted_index_];
}

bool FontComboModel::Set_highlighted_index(std::optional<size_t> index) noexcept {
    if (index.has_value() && *index >= filtered_.size()) {
        return false;
    }
    if (highlighted_index_ == index) {
        return false;
    }
    highlighted_index_ = index;
    return true;
}

bool FontComboModel::Move_highlight(int delta) noexcept {
    if (filtered_.empty() || delta == 0) {
        return false;
    }
    int64_t const current = highlighted_index_.has_value()
                                ? static_cast<int64_t>(*highlighted_index_)
                                : (delta > 0 ? -1 : 0);
    int64_t const next = std::clamp(current + delta, int64_t{0},
                                    static_cast<int64_t>(filtered_.size()) - 1);
    size_t const next_index = static_cast<size_t>(next);
    if (highlighted_index_.has_value() && *highlighted_index_ == next_index) {
        return false;
    }
    highlighted_index_ = next_index;
    Ensure_highlighted_visible();
    return true;
}

bool FontComboModel::Scroll_by(int delta_rows) noexcept {
    size_t const visible = Visible_row_count();
    if (filtered_.size() <= visible || delta_rows == 0) {
        return false;
    }
    size_t const max_scroll = filtered_.size() - visible;
    int64_t const next = std::clamp(static_cast<int64_t>(scroll_offset_) + delta_rows,
                                    int64_t{0}, static_cast<int64_t>(max_scroll));
    size_t const next_scroll = static_cast<size_t>(next);
    if (next_scroll == scroll_offset_) {
        return false;
    }
    scroll_offset_ = next_scroll;
    return true;
}

void FontComboModel::Rebuild_filtered() {
    filtered_.clear();
    if (filter_.empty()) {
        filtered_.reserve(pinned_defaults_.size() + system_entries_.size());
        for (FontDropdownEntry const &pinned : pinned_defaults_) {
            filtered_.push_back(pinned);
        }
        bool first_system = true;
        for (FontDropdownEntry const &sys : system_entries_) {
            FontDropdownEntry copy = sys;
            if (first_system && !pinned_defaults_.empty()) {
                copy.divider_before = true;
                first_system = false;
            }
            filtered_.push_back(std::move(copy));
        }
        return;
    }

    std::wstring const needle = To_lower_copy(filter_);
    std::vector<FontDropdownEntry> prefix_matches;
    std::vector<FontDropdownEntry> substring_matches;
    auto const try_add = [&](FontDropdownEntry const &entry) {
        std::wstring const hay = To_lower_copy(entry.family);
        size_t const pos = hay.find(needle);
        if (pos == std::wstring::npos) {
            return;
        }
        auto const already_seen = [&](std::vector<FontDropdownEntry> const &list) {
            for (FontDropdownEntry const &existing : list) {
                if (Equals_case_insensitive(existing.family, entry.family)) {
                    return true;
                }
            }
            return false;
        };
        if (already_seen(prefix_matches) || already_seen(substring_matches)) {
            return;
        }
        FontDropdownEntry clean = entry;
        clean.divider_before = false;
        if (pos == 0) {
            prefix_matches.push_back(std::move(clean));
        } else {
            substring_matches.push_back(std::move(clean));
        }
    };

    for (FontDropdownEntry const &pinned : pinned_defaults_) {
        try_add(pinned);
    }
    for (FontDropdownEntry const &sys : system_entries_) {
        try_add(sys);
    }

    filtered_.reserve(prefix_matches.size() + substring_matches.size());
    for (FontDropdownEntry &entry : prefix_matches) {
        filtered_.push_back(std::move(entry));
    }
    for (FontDropdownEntry &entry : substring_matches) {
        filtered_.push_back(std::move(entry));
    }
}

void FontComboModel::Ensure_highlighted_visible() noexcept {
    if (!highlighted_index_.has_value()) {
        return;
    }
    size_t const visible = Visible_row_count();
    if (visible == 0) {
        scroll_offset_ = 0;
        return;
    }
    if (*highlighted_index_ < scroll_offset_) {
        scroll_offset_ = *highlighted_index_;
    } else if (*highlighted_index_ >= scroll_offset_ + visible) {
        scroll_offset_ = *highlighted_index_ - visible + 1;
    }
    size_t const max_scroll =
        filtered_.size() > visible ? (filtered_.size() - visible) : 0;
    scroll_offset_ = std::min(scroll_offset_, max_scroll);
}

std::optional<size_t> FontDropdownLayout::Hit_test_row(PointPx pt) const noexcept {
    if (!visible || !bounds.Contains(pt)) {
        return std::nullopt;
    }
    for (FontDropdownRowView const &row : rows) {
        if (row.bounds.Contains(pt)) {
            return row.entry_index;
        }
    }
    return std::nullopt;
}

FontDropdownLayout Compute_font_dropdown_layout(FontDropdownBuildParams const &params) {
    FontDropdownLayout layout{};
    if (params.model == nullptr || !params.model->Is_open()) {
        return layout;
    }

    std::span<const FontDropdownEntry> const entries = params.model->Filtered_entries();
    size_t const visible_count = params.model->Visible_row_count();
    size_t const scroll =
        entries.size() > visible_count
            ? std::min(params.model->Scroll_offset(), entries.size() - visible_count)
            : 0;
    bool const needs_scrollbar = entries.size() > visible_count;

    int32_t content_height = kFontDropdownPadPx * 2;
    if (visible_count == 0) {
        content_height += kFontDropdownRowHeightPx;
    } else {
        for (size_t i = 0; i < visible_count; ++i) {
            size_t const entry_idx = scroll + i;
            if (i > 0 && entries[entry_idx].divider_before) {
                content_height += kFontDropdownDividerHeightPx;
            }
            content_height += kFontDropdownRowHeightPx;
        }
    }

    int32_t const width =
        std::max(kFontDropdownWidthPx, params.combo_button_bounds.Width());
    int32_t const height = content_height;

    RectPx const pill = params.pill_bounds.Normalized();
    RectPx const monitor = Pick_monitor_for_rect(pill, params.available_monitors);
    int32_t const left =
        Clamp_x_to_monitor(params.combo_button_bounds.left, width, monitor);

    // Open AWAY from text: upward when pill floats above text (or docked bottom),
    // downward when pill floats below text or is docked at top.
    bool const prefer_upward =
        params.pill_placement == PillPlacementMode::FloatingAbove ||
        params.pill_placement == PillPlacementMode::DockedBottom;
    int32_t const upward_top = pill.top - kFontDropdownAnchorGapPx - height;
    int32_t const downward_top = pill.bottom + kFontDropdownAnchorGapPx;

    int32_t const top = [&]() noexcept {
        if (prefer_upward) {
            if (Fits_vertically_in_monitor(upward_top, height, monitor)) {
                layout.opens_upward = true;
                return upward_top;
            }
            if (Fits_vertically_in_monitor(downward_top, height, monitor)) {
                layout.opens_upward = false;
                return downward_top;
            }
            layout.opens_upward = true;
            return Clamp_y_to_monitor(upward_top, height, monitor);
        }
        if (Fits_vertically_in_monitor(downward_top, height, monitor)) {
            layout.opens_upward = false;
            return downward_top;
        }
        if (Fits_vertically_in_monitor(upward_top, height, monitor)) {
            layout.opens_upward = true;
            return upward_top;
        }
        layout.opens_upward = false;
        return Clamp_y_to_monitor(downward_top, height, monitor);
    }();

    layout.bounds = RectPx::From_ltrb(left, top, left + width, top + height);
    int32_t const row_left = left + kFontDropdownPadPx;
    int32_t const row_right =
        left + width - kFontDropdownPadPx -
        (needs_scrollbar ? (kFontDropdownScrollbarWidthPx + kFontDropdownPadPx) : 0);

    int32_t y = top + kFontDropdownPadPx;
    std::optional<size_t> const highlighted = params.model->Highlighted_index();
    std::wstring_view const active_family = params.model->Active_family();
    layout.rows.reserve(visible_count);
    for (size_t i = 0; i < visible_count; ++i) {
        size_t const entry_idx = scroll + i;
        FontDropdownEntry const &entry = entries[entry_idx];
        bool const draw_divider = i > 0 && entry.divider_before;
        int32_t divider_y = 0;
        if (draw_divider) {
            divider_y = y + (kFontDropdownDividerHeightPx / 2);
            y += kFontDropdownDividerHeightPx;
        }
        layout.rows.push_back(FontDropdownRowView{
            .entry_index = entry_idx,
            .bounds =
                RectPx::From_ltrb(row_left, y, row_right, y + kFontDropdownRowHeightPx),
            .family = entry.family,
            .divider_y = divider_y,
            .active = Equals_case_insensitive(entry.family, active_family),
            .highlighted = highlighted.has_value() && *highlighted == entry_idx,
            .divider_before = draw_divider,
        });
        y += kFontDropdownRowHeightPx;
    }

    if (needs_scrollbar) {
        int32_t const track_left =
            left + width - kFontDropdownPadPx - kFontDropdownScrollbarWidthPx;
        int32_t const track_top = top + kFontDropdownPadPx;
        int32_t const track_bottom = top + height - kFontDropdownPadPx;
        int32_t const track_h = std::max(1, track_bottom - track_top);
        layout.scrollbar_track =
            RectPx::From_ltrb(track_left, track_top,
                              track_left + kFontDropdownScrollbarWidthPx, track_bottom);

        int32_t const thumb_h =
            std::clamp(static_cast<int32_t>((static_cast<int64_t>(track_h) *
                                             static_cast<int64_t>(visible_count)) /
                                            static_cast<int64_t>(entries.size())),
                       kMinScrollbarThumbHeightPx, track_h);
        size_t const max_scroll = entries.size() - visible_count;
        int32_t const thumb_travel = std::max(0, track_h - thumb_h);
        int32_t const thumb_offset =
            max_scroll > 0 ? static_cast<int32_t>((static_cast<int64_t>(thumb_travel) *
                                                   static_cast<int64_t>(scroll)) /
                                                  static_cast<int64_t>(max_scroll))
                           : 0;
        layout.scrollbar_thumb =
            RectPx::From_ltrb(track_left + 1, track_top + thumb_offset,
                              track_left + kFontDropdownScrollbarWidthPx - 1,
                              track_top + thumb_offset + thumb_h);
    }

    layout.visible = true;
    return layout;
}

} // namespace greenflame::core
