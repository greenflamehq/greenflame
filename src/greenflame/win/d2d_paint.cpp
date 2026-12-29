#include "greenflame/win/d2d_paint.h"

#include "greenflame/win/d2d_annotation_draw.h"
#include "greenflame/win/d2d_draw_helpers.h"
#include "greenflame/win/d2d_overlay_resources.h"
#include "greenflame/win/overlay_button.h"
#include "greenflame/win/overlay_top_layer.h"
#include "greenflame_core/annotation_hit_test.h"
#include "greenflame_core/annotation_palette.h"
#include "greenflame_core/annotation_tool.h"
#include "greenflame_core/color_picker.h"
#include "greenflame_core/overlay_property_ui.h"
#include "greenflame_core/profiling.h"
#include "greenflame_core/selection_handles.h"
#include "greenflame_core/selection_wheel.h"
#include "win/ui_palette.h"

namespace greenflame {

namespace {

constexpr float kTextMeasureMaxExtent = 8192.f;
constexpr float kMagnifierBorderInset = 0.75f;
constexpr float kMagnifierBorderStrokeWidth = 1.5f;
constexpr float kOverlayDimAlpha = 0.5f;
constexpr float kDraftTextSelectionAlpha = 0.7f;
constexpr float kDraftTextOverwriteCaretAlpha = 0.65f;
constexpr std::wstring_view kOffscreenCaptureNoteText = L"Includes off-screen pixels";
constexpr D2D1_COLOR_F kSelectedAnnotationMarqueeBlack = Make_d2d_color(0, 0, 0);
constexpr D2D1_COLOR_F kSelectedAnnotationMarqueeGray = Make_d2d_color(187, 187, 187);
constexpr D2D1_COLOR_F kSelectedAnnotationMarqueeWhite = Make_d2d_color(255, 255, 255);
constexpr D2D1_COLOR_F kSpellSquiggleColor = Make_d2d_color(255, 0, 0);
constexpr float kSpellSquiggleAmplitudePx = 2.0f;
constexpr float kSpellSquiggleHalfPeriodPx = 2.0f;
constexpr float kSpellSquiggleStrokeWidthPx = 1.0f;
constexpr UINT32 kSpellSquiggleHitTestInitialCapacity = 8u;
constexpr int32_t kEditDirtyBoundsMarginPx = 4;
constexpr int32_t kSelectionChromeDirtyMarginPx = 256;
constexpr int32_t kCursorGuideDirtyRadiusPx = 320;
constexpr int32_t kToolbarTooltipDirtyHalfWidthPx = 320;
constexpr int32_t kToolbarTooltipDirtyHeightPx = 64;
constexpr int32_t kDraftTextDirtyPaddingPx = 64;
constexpr int32_t kHandleHighlightDirtyMarginPx = 16;
constexpr int32_t kPropertyUiDirtyMarginPx = 8;
constexpr float kPropertyUiShadowAlpha = 0.22f;
constexpr float kPropertyUiShadowOffsetYPx = 2.f;
constexpr float kPropertyUiBorderWidthPx = 1.5f;
constexpr float kPropertyUiDividerInsetPx = 6.f;
constexpr float kPropertyUiDividerWidthPx = 1.f;
constexpr float kPropertyPillRadiusPx = 16.f;
constexpr float kPropertyPillControlRadiusPx = 12.f;
constexpr float kPropertyPillComboRadiusPx = 6.f;
constexpr float kPropertyPillColorDotRadiusPx = 9.f;
constexpr float kPropertyPillColorDotHoverOutsetPx = 1.5f;
constexpr float kPropertyPillActiveRingWidthPx = 2.f;
constexpr float kPropertyPillChevronHalfW = 3.5f;
constexpr float kPropertyPillChevronHalfH = 2.f;
constexpr float kPropertyPillChevronRightPadPx = 10.f;
constexpr float kPropertyPillTextInsetPx = 7.f;
constexpr float kPropertyPillLineGlyphHalfLenPx = 7.f;
constexpr float kPropertyPillLineGlyphHeadPx = 3.5f;
constexpr float kSwatchStripRadiusPx = 17.f;
constexpr float kSwatchDotRadiusPx = 9.f;
constexpr float kSwatchDotHoverRadiusPx = 10.f;
constexpr float kSwatchPickerRadiusPx = 8.f;
constexpr float kSwatchEyedropperGlyphSizePx = 13.f;
constexpr float kFontDropdownRadiusPx = 8.f;
constexpr float kFontDropdownRowRadiusPx = 5.f;
constexpr float kFontDropdownPreviewPointSize = 13.f;
constexpr float kFontDropdownTextPadPx = 8.f;
constexpr float kFontDropdownCheckReservePx = 22.f;
constexpr float kFontDropdownCheckLeftOffsetPx = 4.f;
constexpr float kFontDropdownCheckRightOffsetPx = 5.f;
constexpr float kFontDropdownCheckVerticalOffsetPx = 3.f;
constexpr float kFontDropdownScrollbarRadiusPx = 3.f;
constexpr float kPropertyUiCullMarginPx = 4.f;
constexpr float kPropertyUiCullBottomMarginPx = 6.f;
constexpr float kPropertyPillStyledLabelFontSizePx = 12.f;
constexpr float kLineArrowCapRadiusPx = 11.f;
constexpr float kLineArrowCapShadowOffsetPx = 1.5f;
constexpr float kLineArrowCapCullBottomMarginPx = 4.f;
constexpr float kLineArrowCapBorderWidthPx = 1.5f;
constexpr float kLineArrowCapGlyphTipPx = 4.5f;
constexpr float kLineArrowCapGlyphBackPx = 3.5f;
constexpr float kLineArrowCapGlyphWingPx = 4.f;
constexpr float kEyedropperTooltipSwatchSizePx = 12.f;
constexpr float kEyedropperTooltipSwatchGapPx = 6.f;
constexpr float kEyedropperTooltipPadPx = 4.f;
constexpr float kEyedropperTooltipMarginPx = 4.f;
constexpr float kInlineGroupRailPadPx = 4.f;
constexpr float kInlineGroupRailAlpha = 0.92f;
constexpr float kInlineGroupRailBorderWidthPx = 1.f;
constexpr float kInlineGroupActiveRingWidthPx = 2.f;
constexpr float kInlineGroupActiveRingOutsetPx = 1.f;
constexpr int32_t kToolbarButtonDirtyMarginPx = 10;
constexpr float kArrowCursorStubRatio = 0.25f;
constexpr float kArrowCursorWhiteWidthPx = 3.f;
constexpr float kArrowCursorBlackWidthPx = 1.f;
constexpr double kDegreesToRadians = 3.14159265358979323846 / 180.0;
constexpr float kWheelAngleHalfCircleDeg = 180.f;
constexpr float kWheelDirtyExtraMarginPx = 6.f;
constexpr float kWheelCustomTabEyedropperGlyphSizePx = 11.f;
constexpr uint64_t kFnv1aOffsetBasis = 14695981039346656037ull;
constexpr uint64_t kFnv1aPrime = 1099511628211ull;

[[nodiscard]] uint64_t Hash_color_span(std::span<const COLORREF> colors) noexcept {
    uint64_t hash = kFnv1aOffsetBasis;
    for (COLORREF const c : colors) {
        hash ^= static_cast<uint64_t>(c);
        hash *= kFnv1aPrime;
    }
    return hash;
}

[[nodiscard]] constexpr bool Float_equal(float a, float b) noexcept {
    return !(a < b) && !(a > b);
}

[[nodiscard]] core::RectPx Grow_rect_px(core::RectPx rect, int32_t margin_px) noexcept {
    if (rect.Is_empty()) {
        return {};
    }
    core::RectPx const norm = rect.Normalized();
    return core::RectPx::From_ltrb(norm.left - margin_px, norm.top - margin_px,
                                   norm.right + margin_px, norm.bottom + margin_px);
}

[[nodiscard]] bool Rect_contains_rect(core::RectPx outer, core::RectPx inner) noexcept {
    return !outer.Is_empty() && !inner.Is_empty() && inner.left >= outer.left &&
           inner.top >= outer.top && inner.right <= outer.right &&
           inner.bottom <= outer.bottom;
}

[[nodiscard]] D2D1::Matrix3x2F
Compose_translation_before(D2D1_MATRIX_3X2_F const &existing, float tx,
                           float ty) noexcept {
    D2D1::Matrix3x2F const translation = D2D1::Matrix3x2F::Translation(tx, ty);
    D2D1::Matrix3x2F combined;
    D2D1::Matrix3x2F::ReinterpretBaseType(&combined)->SetProduct(
        *D2D1::Matrix3x2F::ReinterpretBaseType(&translation),
        *D2D1::Matrix3x2F::ReinterpretBaseType(&existing));
    return combined;
}

// The desktop pixels outside selection, as up to four non-overlapping bands (empty
// bands are empty rects). With no visible selection, the first band is the whole
// desktop.
[[nodiscard]] std::array<core::RectPx, 4>
Dim_bands(core::RectPx selection, int vd_width, int vd_height) noexcept {
    core::RectPx const bounds = core::RectPx::From_ltrb(0, 0, vd_width, vd_height);
    std::optional<core::RectPx> const visible = core::RectPx::Clip(selection, bounds);
    if (!visible.has_value()) {
        return {bounds, core::RectPx{}, core::RectPx{}, core::RectPx{}};
    }
    core::RectPx const &inside = *visible;
    return {core::RectPx::From_ltrb(0, 0, vd_width, inside.top),
            core::RectPx::From_ltrb(0, inside.bottom, vd_width, vd_height),
            core::RectPx::From_ltrb(0, inside.top, inside.left, inside.bottom),
            core::RectPx::From_ltrb(inside.right, inside.top, vd_width, inside.bottom)};
}

void Draw_selection_dim(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush,
                        core::RectPx selection, int vd_width, int vd_height) {
    brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f, kOverlayDimAlpha));
    // Non-overlapping physical-pixel bands leave the selection untouched. This
    // avoids dimming and then recompositing its annotations.
    for (core::RectPx const &band : Dim_bands(selection, vd_width, vd_height)) {
        if (!band.Is_empty()) {
            rt->FillRectangle(Rect(band), brush);
        }
    }
}

// The selection the frame keeps undimmed: live_rect while dragging, else
// final_selection.
[[nodiscard]] core::RectPx Restore_rect(D2DPaintInput const &input) noexcept {
    return !input.live_rect.Is_empty() ? input.live_rect : input.final_selection;
}

// Copies the desktop-sized bitmap's pixels inside rect, 1:1 and nearest-neighbor, so
// they land unchanged at any desktop width.
void Draw_bitmap_pixels_1to1(ID2D1RenderTarget *rt, ID2D1Bitmap *bitmap,
                             core::RectPx restore_rect, int vd_width, int vd_height) {
    if (rt == nullptr || bitmap == nullptr || restore_rect.Is_empty()) {
        return;
    }

    std::optional<core::RectPx> const clipped = core::RectPx::Clip(
        restore_rect, core::RectPx::From_ltrb(0, 0, vd_width, vd_height));
    if (!clipped.has_value()) {
        return;
    }

    D2D1_RECT_F const visible_f = Rect(*clipped);
    rt->DrawBitmap(bitmap, visible_f, 1.f,
                   D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, visible_f);
}

// Copies a whole bitmap 1:1, nearest-neighbor. A default (linear) DrawBitmap of a
// desktop-sized bitmap shifts channel values by 1 on wide desktops.
void Draw_full_bitmap_1to1(ID2D1RenderTarget *rt, ID2D1Bitmap *bitmap) {
    if (rt == nullptr || bitmap == nullptr) {
        return;
    }
    D2D1_SIZE_F const size = bitmap->GetSize();
    D2D1_RECT_F const rect = D2D1::RectF(0.f, 0.f, size.width, size.height);
    rt->DrawBitmap(bitmap, rect, 1.f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                   rect);
}

void Draw_bitmap_rect(ID2D1RenderTarget *rt, ID2D1Bitmap *bitmap,
                      core::RectPx dest_rect, core::RectPx source_rect) {
    if (rt == nullptr || bitmap == nullptr || dest_rect.Is_empty() ||
        source_rect.Is_empty()) {
        return;
    }

    D2D1_SIZE_U const bitmap_size = bitmap->GetPixelSize();
    if (bitmap_size.width == 0 || bitmap_size.height == 0) {
        return;
    }

    core::RectPx const bitmap_bounds =
        core::RectPx::From_ltrb(0, 0, static_cast<int32_t>(bitmap_size.width),
                                static_cast<int32_t>(bitmap_size.height));
    std::optional<core::RectPx> const clipped_source =
        core::RectPx::Intersect(source_rect.Normalized(), bitmap_bounds);
    if (!clipped_source.has_value()) {
        return;
    }

    dest_rect.left += clipped_source->left - source_rect.left;
    dest_rect.top += clipped_source->top - source_rect.top;
    dest_rect.right -= source_rect.right - clipped_source->right;
    dest_rect.bottom -= source_rect.bottom - clipped_source->bottom;
    if (dest_rect.Is_empty()) {
        return;
    }
    source_rect = *clipped_source;

    rt->DrawBitmap(bitmap, Rect(dest_rect), 1.f,
                   D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, Rect(source_rect));
}

[[nodiscard]] constexpr D2D1_COLOR_F With_alpha(D2D1_COLOR_F color,
                                                float alpha) noexcept {
    return {color.r, color.g, color.b, alpha};
}

enum class SelectedAnnotationMarqueeColor : uint8_t { Black, Gray, White };

[[nodiscard]] constexpr int32_t Positive_mod(int32_t value, int32_t modulus) noexcept {
    int32_t const remainder = value % modulus;
    return remainder < 0 ? remainder + modulus : remainder;
}

// Color at each position in the repeating 8-pixel pattern (Black–Gray–White–Gray).
constexpr std::array<SelectedAnnotationMarqueeColor,
                     kSelectedAnnotationMarqueePatternLengthPx>
    kMarqueePattern = {{
        SelectedAnnotationMarqueeColor::Black,
        SelectedAnnotationMarqueeColor::Black,
        SelectedAnnotationMarqueeColor::Black,
        SelectedAnnotationMarqueeColor::Gray,
        SelectedAnnotationMarqueeColor::White,
        SelectedAnnotationMarqueeColor::White,
        SelectedAnnotationMarqueeColor::White,
        SelectedAnnotationMarqueeColor::Gray,
    }};

// D2D color for each SelectedAnnotationMarqueeColor ordinal.
constexpr std::array<D2D1_COLOR_F, 3> kMarqueeColors = {{
    kSelectedAnnotationMarqueeBlack, // Black
    kSelectedAnnotationMarqueeGray,  // Gray
    kSelectedAnnotationMarqueeWhite, // White
}};

[[nodiscard]] std::wstring_view
Resolve_text_font_family(core::TextAnnotationBaseStyle const &style,
                         std::array<std::wstring_view, 4> const &families) noexcept {
    if (!style.font_family.empty()) {
        return style.font_family;
    }

    size_t const index = core::Text_font_choice_index(style.font_choice);
    if (families[index].empty()) {
        return core::kDefaultTextFontFamilies[index];
    }
    return families[index];
}

// ---------------------------------------------------------------------------
// Annotation drawing helpers
// ---------------------------------------------------------------------------

[[nodiscard]] D2DAnnotationDrawContext
Build_annotation_draw_context(D2DOverlayResources &res) noexcept {
    return D2DAnnotationDrawContext{
        .factory = res.factory.Get(),
        .solid_brush = res.solid_brush.Get(),
        .round_cap_style = res.round_cap_style.Get(),
        .flat_cap_style = res.flat_cap_style.Get(),
        .obfuscate_bitmaps = &res.obfuscate_bitmaps,
        .text_bitmaps = &res.text_bitmaps,
        .bubble_bitmaps = &res.bubble_bitmaps,
        .freehand_geometries = &res.freehand_geometries,
        .obfuscate_uploads = &res.obfuscate_uploads,
        .obfuscate_draw_failed = &res.obfuscate_draw_failed,
    };
}

// False when the stroke could not be drawn whole (see Draw_d2d_freehand_points).
bool Draw_freehand_points(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                          std::span<const core::PointPx> points,
                          core::StrokeStyle style, core::FreehandTipShape tip_shape) {
    return Draw_d2d_freehand_points(rt, Build_annotation_draw_context(res), points,
                                    style, tip_shape);
}

void Draw_annotation(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                     core::Annotation const &ann) {
    // On-screen drops are accepted by design: only Save and Copy fail on a false.
    (void)Draw_d2d_annotation(rt, Build_annotation_draw_context(res), ann);
}

// ---------------------------------------------------------------------------
// Selection border
// ---------------------------------------------------------------------------

// The world-space rect rt's target shows, or nullopt when the transform is more than
// a translation (no cheap answer then).
[[nodiscard]] std::optional<D2D1_RECT_F> Target_view(ID2D1RenderTarget *rt) noexcept {
    // Exact comparison without == on floats (-Wfloat-equal).
    auto const is = [](float value, float wanted) noexcept {
        return !(value < wanted) && !(value > wanted);
    };
    D2D1_MATRIX_3X2_F transform{};
    rt->GetTransform(&transform);
    if (!is(transform._11, 1.f) || !is(transform._22, 1.f) || !is(transform._12, 0.f) ||
        !is(transform._21, 0.f)) {
        return std::nullopt;
    }
    D2D1_SIZE_F const size = rt->GetSize();
    float const view_left = -transform._31;
    float const view_top = -transform._32;
    return D2D1::RectF(view_left, view_top, view_left + size.width,
                       view_top + size.height);
}

// One dash period of the selection border's dashed style, in pixels at width 1.
constexpr float kBorderDashPeriodPx = kBorderDashOnPx + kBorderDashOffPx;

// Draws the dashed segment [from, to] of a border line along one axis, cut to the
// part [view_from, view_to] can show. The cut start moves back to a whole dash
// period from `from`, so every dash lands on the pixels the uncut line gives it;
// the cut end lies past the view, where nothing shows. Returns false when no part
// can show.
[[nodiscard]] bool Cut_dashed_span(float from, float to, float view_from, float view_to,
                                   float &cut_from, float &cut_to) noexcept {
    // One pixel of slack for antialiased dash ends.
    constexpr float slack = 1.f;
    float const lo = view_from - slack;
    float const hi = view_to + slack;
    if (to < lo || from > hi) {
        return false;
    }
    cut_from = from;
    if (lo > from) {
        cut_from =
            from + std::floor((lo - from) / kBorderDashPeriodPx) * kBorderDashPeriodPx;
    }
    cut_to = std::min(to, hi + kBorderDashPeriodPx);
    return cut_to >= cut_from;
}

void Draw_dashed_border(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                        core::RectPx sel) {
    D2D1_RECT_F const rf = Rect(sel);
    float const l = rf.left + kHalfPixel;
    float const r = rf.right - kHalfPixel;
    float const t = rf.top + kHalfPixel;
    float const b = rf.bottom - kHalfPixel;
    // Without a cheap view (not a translation), draw every line whole.
    D2D1_RECT_F const view =
        Target_view(rt).value_or(D2D1::RectF(l - 1.f, t - 1.f, r + 1.f, b + 1.f));
    // Four distinct lines (no marquee): horizontals both left-to-right, verticals
    // both top-to-bottom. A per-monitor target draws only the dashes it can show:
    // tessellating thousands of dashes per target per frame is most of a drag's CPU.
    auto const draw = [&](D2D1_POINT_2F a, D2D1_POINT_2F z) {
        rt->DrawLine(a, z, res.solid_brush.Get(), 1.f, res.dashed_style.Get());
    };
    float from = 0.f;
    float to = 0.f;
    for (float const y : {t, b}) {
        if (y + 1.f > view.top && y - 1.f < view.bottom &&
            Cut_dashed_span(l, r, view.left, view.right, from, to)) {
            draw(D2D1::Point2F(from, y), D2D1::Point2F(to, y));
        }
    }
    for (float const x : {l, r}) {
        if (x + 1.f > view.left && x - 1.f < view.right &&
            Cut_dashed_span(t, b, view.top, view.bottom, from, to)) {
            draw(D2D1::Point2F(x, from), D2D1::Point2F(x, to));
        }
    }
}

void Draw_selection_border(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                           core::RectPx sel, bool dashed) {
    if (sel.Is_empty()) {
        return;
    }
    res.solid_brush->SetColor(kBorderColor);
    if (dashed) {
        Draw_dashed_border(rt, res, sel);
        return;
    }

    core::RectPx const bounds = sel.Normalized();
    float const l = static_cast<float>(bounds.left);
    float const t = static_cast<float>(bounds.top);
    float const r = static_cast<float>(bounds.right);
    float const b = static_cast<float>(bounds.bottom);
    // Committed selection chrome sits fully outside the clipped capture so it
    // remains visually distinct from the restored screenshot region.
    float const outside =
        static_cast<float>(core::kCommittedSelectionBorderOutsideThicknessPx);
    rt->FillRectangle(D2D1::RectF(l - outside, t - outside, r + outside, t),
                      res.solid_brush.Get());
    rt->FillRectangle(D2D1::RectF(l - outside, b, r + outside, b + outside),
                      res.solid_brush.Get());
    rt->FillRectangle(D2D1::RectF(l - outside, t, l, b), res.solid_brush.Get());
    rt->FillRectangle(D2D1::RectF(r, t, r + outside, b), res.solid_brush.Get());
}

// ---------------------------------------------------------------------------
// Text box helper: semi-transparent background, dark border, centered text.
// Returns the text layout metrics for the caller (may be needed for clipping).
// ---------------------------------------------------------------------------

struct TextBoxResult {
    float box_left = 0.f;
    float box_top = 0.f;
    float box_w = 0.f;
    float box_h = 0.f;
};

[[nodiscard]] bool Is_session_text_format(D2DOverlayResources const &res,
                                          IDWriteTextFormat const *fmt) noexcept {
    return fmt != nullptr &&
           (fmt == res.text_dim.Get() || fmt == res.text_center.Get() ||
            fmt == res.text_hint.Get());
}

// Measure text and return layout metrics. Returns empty metrics on failure.
[[nodiscard]] bool Measure_text(D2DOverlayResources &res, IDWriteTextFormat *fmt,
                                std::wstring_view text, float &out_w, float &out_h) {
    if (!res.dwrite_factory || !fmt || text.empty()) {
        return false;
    }
    // Only the session's own label formats: a caller's temporary format could be
    // freed and another one made at the same address.
    bool const memo = Is_session_text_format(res, fmt);
    if (memo) {
        for (D2DOverlayResources::MeasuredText &known : res.measured_text) {
            if (known.format == fmt && known.text == text) {
                known.last_used = ++res.measured_text_use_counter;
                out_w = known.width;
                out_h = known.height;
                return true;
            }
        }
    }
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    HRESULT const hr = res.dwrite_factory->CreateTextLayout(
        text.data(), static_cast<UINT32>(text.size()), fmt, kTextMeasureMaxExtent,
        kTextMeasureMaxExtent, layout.GetAddressOf());
    if (FAILED(hr) || !layout) {
        return false;
    }
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) {
        return false;
    }
    out_w = metrics.width;
    out_h = metrics.height;
    if (memo) {
        size_t victim = 0;
        for (size_t i = 0; i < res.measured_text.size(); ++i) {
            if (res.measured_text[i].format == nullptr) {
                victim = i;
                break;
            }
            if (res.measured_text[i].last_used < res.measured_text[victim].last_used) {
                victim = i;
            }
        }
        res.measured_text[victim] = {
            .format = fmt,
            .text = std::wstring(text),
            .last_used = ++res.measured_text_use_counter,
            .width = out_w,
            .height = out_h,
        };
    }
    return true;
}

[[nodiscard]] Microsoft::WRL::ComPtr<IDWriteTextLayout>
Find_or_create_text_box_layout(D2DOverlayResources &res, IDWriteTextFormat *fmt,
                               std::wstring_view text, float max_w, float max_h,
                               DWRITE_TEXT_ALIGNMENT text_align) {
    if (!res.dwrite_factory || !fmt || text.empty()) {
        return nullptr;
    }
    auto const float_exact = [](float a, float b) noexcept {
        return !(a < b) && !(a > b);
    };
    bool const memo = Is_session_text_format(res, fmt);
    if (memo) {
        for (D2DOverlayResources::CachedTextBoxLayout &known : res.text_box_layouts) {
            if (known.format == fmt && known.layout && known.text_align == text_align &&
                float_exact(known.max_width, max_w) &&
                float_exact(known.max_height, max_h) && known.text == text) {
                known.last_used = ++res.text_box_layout_use_counter;
                return known.layout;
            }
        }
    }

    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(res.dwrite_factory->CreateTextLayout(
            text.data(), static_cast<UINT32>(text.size()), fmt, max_w, max_h,
            layout.GetAddressOf())) ||
        !layout) {
        return nullptr;
    }
    layout->SetTextAlignment(text_align);
    layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    if (memo) {
        size_t victim = 0;
        for (size_t i = 0; i < res.text_box_layouts.size(); ++i) {
            if (res.text_box_layouts[i].format == nullptr) {
                victim = i;
                break;
            }
            if (res.text_box_layouts[i].last_used <
                res.text_box_layouts[victim].last_used) {
                victim = i;
            }
        }
        res.text_box_layouts[victim] = {
            .format = fmt,
            .layout = layout,
            .text = std::wstring(text),
            .last_used = ++res.text_box_layout_use_counter,
            .max_width = max_w,
            .max_height = max_h,
            .text_align = text_align,
        };
    }
    return layout;
}

// False when the world-space box [left, top, right, bottom] cannot touch any pixel
// of rt's target. A per-monitor target sees only its monitor, so its draws of
// another monitor's widgets are skipped. Draws when the transform is more than a
// translation (no cheap answer then).
[[nodiscard]] bool Box_reaches_target(ID2D1RenderTarget *rt, float left, float top,
                                      float right, float bottom) noexcept {
    std::optional<D2D1_RECT_F> const view = Target_view(rt);
    if (!view.has_value()) {
        return true;
    }
    // One pixel of slack for antialiased edges.
    constexpr float slack = 1.f;
    return right + slack > view->left && left - slack < view->right &&
           bottom + slack > view->top && top - slack < view->bottom;
}

void Draw_text_box(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                   IDWriteTextFormat *fmt, std::wstring_view text, float box_left,
                   float box_top, float box_w, float box_h, float margin,
                   DWRITE_TEXT_ALIGNMENT text_align = DWRITE_TEXT_ALIGNMENT_CENTER) {
    if (!rt || !fmt || text.empty() ||
        !Box_reaches_target(rt, box_left, box_top, box_left + box_w, box_top + box_h)) {
        return;
    }
    // Background
    res.solid_brush->SetColor(With_alpha(kCoordTooltipBg, kCoordTooltipAlpha));
    rt->FillRectangle(D2D1::RectF(box_left, box_top, box_left + box_w, box_top + box_h),
                      res.solid_brush.Get());

    // Border
    res.solid_brush->SetColor(kCoordTooltipText);
    rt->DrawRectangle(D2D1::RectF(box_left + kHalfPixel, box_top + kHalfPixel,
                                  box_left + box_w - kHalfPixel,
                                  box_top + box_h - kHalfPixel),
                      res.solid_brush.Get(), 1.f, res.flat_cap_style.Get());

    // Text
    Microsoft::WRL::ComPtr<IDWriteTextLayout> const layout =
        Find_or_create_text_box_layout(res, fmt, text, box_w - 2.f * margin,
                                       box_h - 2.f * margin, text_align);
    if (!layout) {
        return;
    }
    res.solid_brush->SetColor(kCoordTooltipText);
    rt->DrawTextLayout(D2D1::Point2F(box_left + margin, box_top + margin), layout.Get(),
                       res.solid_brush.Get());
}

struct StyledTextRange final {
    DWRITE_TEXT_RANGE range = {};
    core::TextStyleFlags flags = {};
};

struct DraftTextLayoutData final {
    std::wstring text = {};
    std::vector<StyledTextRange> styled_ranges = {};
};

[[nodiscard]] DraftTextLayoutData
Build_text_layout_data(std::span<const core::TextRun> runs) {
    DraftTextLayoutData data{};
    UINT32 position = 0;
    for (core::TextRun const &run : runs) {
        data.text += run.text;
        UINT32 const length = static_cast<UINT32>(run.text.size());
        if (length == 0) {
            continue;
        }
        data.styled_ranges.push_back(
            StyledTextRange{DWRITE_TEXT_RANGE{position, length}, run.flags});
        position += length;
    }
    return data;
}

[[nodiscard]] DWRITE_FONT_WEIGHT
Font_weight(core::TextStyleFlags const &flags) noexcept {
    return flags.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
}

[[nodiscard]] DWRITE_FONT_STYLE Font_style(core::TextStyleFlags const &flags) noexcept {
    return flags.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
}

[[nodiscard]] Microsoft::WRL::ComPtr<IDWriteTextFormat>
Create_text_format(IDWriteFactory *factory, std::wstring_view family,
                   float point_size) {
    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    if (factory == nullptr || family.empty()) {
        return format;
    }

    std::wstring const family_name(family);
    HRESULT const hr = factory->CreateTextFormat(
        family_name.c_str(), nullptr, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, point_size, L"",
        format.GetAddressOf());
    if (FAILED(hr) || !format) {
        return {};
    }

    (void)format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    (void)format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    (void)format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return format;
}

[[nodiscard]] Microsoft::WRL::ComPtr<IDWriteTextLayout>
Create_text_layout(IDWriteFactory *factory, IDWriteTextFormat *format,
                   std::wstring_view text, float max_width = kTextMeasureMaxExtent,
                   float max_height = kTextMeasureMaxExtent) {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (factory == nullptr || format == nullptr || text.empty()) {
        return layout;
    }

    HRESULT const hr =
        factory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format,
                                  max_width, max_height, layout.GetAddressOf());
    if (FAILED(hr) || !layout) {
        return {};
    }
    return layout;
}

void Apply_styled_ranges(IDWriteTextLayout *layout,
                         std::span<const StyledTextRange> styled_ranges) {
    if (layout == nullptr) {
        return;
    }

    for (StyledTextRange const &styled_range : styled_ranges) {
        if (styled_range.range.length == 0) {
            continue;
        }
        (void)layout->SetFontWeight(Font_weight(styled_range.flags),
                                    styled_range.range);
        (void)layout->SetFontStyle(Font_style(styled_range.flags), styled_range.range);
        (void)layout->SetUnderline(styled_range.flags.underline, styled_range.range);
        (void)layout->SetStrikethrough(styled_range.flags.strikethrough,
                                       styled_range.range);
    }
}

[[nodiscard]] bool
Ensure_draft_text_cache(D2DOverlayResources &res,
                        core::TextAnnotation const &annotation,
                        std::array<std::wstring_view, 4> const &font_families,
                        std::span<const core::SpellError> spell_errors) {
    if (!res.dwrite_factory) {
        return false;
    }

    D2DOverlayResources::DraftTextPaintCache &cache = res.draft_text_cache;
    std::wstring_view const family =
        Resolve_text_font_family(annotation.base_style, font_families);
    bool const layout_matches = cache.layout_valid && cache.layout != nullptr &&
                                cache.font_family == family &&
                                cache.point_size == annotation.base_style.point_size &&
                                cache.runs == annotation.runs;

    if (!layout_matches) {
        cache.layout_valid = false;
        cache.squiggle_valid = false;
        cache.squiggle_geometry.Reset();
        cache.layout.Reset();
        cache.format.Reset();
        cache.layout_width = 0.f;
        cache.layout_height = 0.f;

        DraftTextLayoutData const layout_data = Build_text_layout_data(annotation.runs);
        if (layout_data.text.empty()) {
            cache.font_family.assign(family);
            cache.point_size = annotation.base_style.point_size;
            cache.runs = annotation.runs;
            cache.layout_valid = true;
            return false;
        }

        Microsoft::WRL::ComPtr<IDWriteTextFormat> format =
            Create_text_format(res.dwrite_factory.Get(), family,
                               static_cast<float>(annotation.base_style.point_size));
        if (!format) {
            return false;
        }
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout = Create_text_layout(
            res.dwrite_factory.Get(), format.Get(), layout_data.text);
        if (!layout) {
            return false;
        }
        Apply_styled_ranges(layout.Get(), layout_data.styled_ranges);

        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(layout->GetMetrics(&metrics))) {
            cache.layout_width = metrics.widthIncludingTrailingWhitespace;
            cache.layout_height = metrics.height;
        }
        cache.font_family.assign(family);
        cache.point_size = annotation.base_style.point_size;
        cache.runs = annotation.runs;
        cache.format = std::move(format);
        cache.layout = std::move(layout);
        cache.layout_valid = true;
    }

    if (!cache.layout) {
        return false;
    }

    bool const squiggle_matches = cache.squiggle_valid &&
                                  cache.squiggle_origin == annotation.origin &&
                                  std::ranges::equal(cache.spell_errors, spell_errors);
    if (!squiggle_matches) {
        cache.squiggle_geometry.Reset();
        cache.spell_errors.assign(spell_errors.begin(), spell_errors.end());
        cache.squiggle_origin = annotation.origin;
        cache.squiggle_valid = true;

        if (!spell_errors.empty() && res.factory) {
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(res.factory->CreatePathGeometry(path.GetAddressOf())) &&
                SUCCEEDED(path->Open(sink.GetAddressOf()))) {
                float const origin_x = static_cast<float>(annotation.origin.x);
                float const origin_y = static_cast<float>(annotation.origin.y);
                size_t total_text_length = 0;
                for (core::TextRun const &run : cache.runs) {
                    total_text_length += run.text.size();
                }
                int32_t const text_length = static_cast<int32_t>(std::min<size_t>(
                    total_text_length,
                    static_cast<size_t>(std::numeric_limits<int32_t>::max())));
                std::vector<DWRITE_HIT_TEST_METRICS> metrics(
                    kSpellSquiggleHitTestInitialCapacity);
                bool any_figure = false;
                for (core::SpellError const &error : spell_errors) {
                    if (error.length_utf16 <= 0 || error.start_utf16 >= text_length) {
                        continue;
                    }
                    int32_t const clamped_start =
                        std::clamp(error.start_utf16, 0, text_length);
                    int64_t const raw_end = static_cast<int64_t>(error.start_utf16) +
                                            static_cast<int64_t>(error.length_utf16);
                    int32_t const clamped_end = static_cast<int32_t>(
                        std::clamp<int64_t>(raw_end, clamped_start, text_length));
                    int32_t const clamped_length = clamped_end - clamped_start;
                    if (clamped_length <= 0) {
                        continue;
                    }
                    auto const err_start = static_cast<UINT32>(clamped_start);
                    auto const err_length = static_cast<UINT32>(clamped_length);
                    UINT32 actual_count = 0;
                    HRESULT hr = cache.layout->HitTestTextRange(
                        err_start, err_length, origin_x, origin_y, metrics.data(),
                        static_cast<UINT32>(metrics.size()), &actual_count);
                    if (hr == E_NOT_SUFFICIENT_BUFFER && actual_count > 0) {
                        if (actual_count > metrics.size()) {
                            metrics.resize(actual_count);
                        }
                        hr = cache.layout->HitTestTextRange(
                            err_start, err_length, origin_x, origin_y, metrics.data(),
                            static_cast<UINT32>(metrics.size()), &actual_count);
                    }
                    if (FAILED(hr)) {
                        continue;
                    }
                    size_t const metric_count =
                        std::min<size_t>(actual_count, metrics.size());
                    for (size_t i = 0; i < metric_count; ++i) {
                        DWRITE_HIT_TEST_METRICS const &m = metrics[i];
                        float const y_base = m.top + m.height;
                        float const x_end = m.left + m.width;
                        float x = m.left;
                        if (x >= x_end) {
                            continue;
                        }
                        sink->BeginFigure(D2D1::Point2F(x, y_base),
                                          D2D1_FIGURE_BEGIN_HOLLOW);
                        bool going_up = true;
                        while (x < x_end) {
                            float const x_next =
                                std::min(x + kSpellSquiggleHalfPeriodPx, x_end);
                            float const y_to =
                                going_up ? y_base - kSpellSquiggleAmplitudePx : y_base;
                            sink->AddLine(D2D1::Point2F(x_next, y_to));
                            x = x_next;
                            going_up = !going_up;
                        }
                        sink->EndFigure(D2D1_FIGURE_END_OPEN);
                        any_figure = true;
                    }
                }
                if (SUCCEEDED(sink->Close()) && any_figure) {
                    cache.squiggle_geometry = std::move(path);
                }
            }
        }
    }

    return true;
}

void Draw_draft_text(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                     D2DPaintInput const &input) {
    core::TextAnnotation const *const annotation = input.draft_text_annotation;
    if (rt == nullptr || annotation == nullptr) {
        return;
    }

    res.solid_brush->SetColor(
        With_alpha(kOverlayButtonFillColor, kDraftTextSelectionAlpha));
    for (core::RectPx const &selection_rect : input.draft_text_selection_rects) {
        if (!selection_rect.Is_empty()) {
            D2D1_RECT_F const sel_rf = Rect(selection_rect);
            if (Box_reaches_target(rt, sel_rf.left, sel_rf.top, sel_rf.right,
                                   sel_rf.bottom)) {
                rt->FillRectangle(sel_rf, res.solid_brush.Get());
            }
        }
    }

    if (Ensure_draft_text_cache(res, *annotation, input.preset_font_families,
                                input.draft_text_spell_errors)) {
        D2DOverlayResources::DraftTextPaintCache const &cache = res.draft_text_cache;
        float const origin_x = static_cast<float>(annotation->origin.x);
        float const origin_y = static_cast<float>(annotation->origin.y);
        float const pad = static_cast<float>(kDraftTextDirtyPaddingPx);
        bool const text_reaches =
            cache.layout_width <= 0.f || cache.layout_height <= 0.f ||
            Box_reaches_target(rt, origin_x - pad, origin_y - pad,
                               origin_x + cache.layout_width + pad,
                               origin_y + cache.layout_height + pad);
        if (text_reaches) {
            res.solid_brush->SetColor(Colorref_to_d2d(annotation->base_style.color));
            rt->DrawTextLayout(Pt(annotation->origin), cache.layout.Get(),
                               res.solid_brush.Get());

            if (cache.squiggle_geometry) {
                res.solid_brush->SetColor(kSpellSquiggleColor);
                rt->DrawGeometry(cache.squiggle_geometry.Get(), res.solid_brush.Get(),
                                 kSpellSquiggleStrokeWidthPx);
            }
        }
    }

    if (!input.draft_text_blink_visible || input.draft_text_caret_rect.Is_empty()) {
        return;
    }

    D2D1_RECT_F const caret_rf = Rect(input.draft_text_caret_rect);
    if (!Box_reaches_target(rt, caret_rf.left, caret_rf.top, caret_rf.right,
                            caret_rf.bottom)) {
        return;
    }

    float const caret_alpha =
        input.draft_text_insert_mode ? 1.f : kDraftTextOverwriteCaretAlpha;
    res.solid_brush->SetColor(
        Colorref_to_d2d(annotation->base_style.color, caret_alpha));
    rt->FillRectangle(caret_rf, res.solid_brush.Get());
}

// ---------------------------------------------------------------------------
// Crosshair + cursor guides before the selection is committed.
// Crosshair hides during the initial drag, but magnifier/coords stay visible
// until mouse-up so the drag endpoint can still be placed precisely.
// ---------------------------------------------------------------------------

void Draw_crosshair(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                    core::PointPx cursor, int vd_width, int vd_height) {
    if (!res.crosshair_stipple_brush) {
        return;
    }
    // Two 1-pixel-wide rectangles sampled with the wrapping 2x2 stipple brush
    // produce the same 1-on/1-off pixel pattern the prior dashed-stroke path
    // emitted, with no per-frame dash tessellation. The brush bitmap has
    // kBorderColor on the diagonal so either column-parity samples to an
    // alternating opaque/transparent pattern.
    float const cx = static_cast<float>(cursor.x);
    float const cy = static_cast<float>(cursor.y);
    D2D1_RECT_F const v_rect =
        D2D1::RectF(cx, 0.f, cx + 1.f, static_cast<float>(vd_height));
    D2D1_RECT_F const h_rect =
        D2D1::RectF(0.f, cy, static_cast<float>(vd_width), cy + 1.f);
    rt->FillRectangle(v_rect, res.crosshair_stipple_brush.Get());
    rt->FillRectangle(h_rect, res.crosshair_stipple_brush.Get());
}

void Draw_coord_tooltip(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                        core::PointPx cursor,
                        std::span<const core::RectPx> monitor_rects_client,
                        int vd_width, int vd_height) {
    GREENFLAME_PROFILE_FUNCTION();

    if (!res.text_dim) {
        return;
    }
    std::wstring const coord_str =
        std::to_wstring(cursor.x) + L" x " + std::to_wstring(cursor.y);

    float tw = 0.f, th = 0.f;
    if (!Measure_text(res, res.text_dim.Get(), coord_str, tw, th)) {
        return;
    }

    constexpr float k_pad = 4.f;
    constexpr float k_margin = 4.f;
    float const box_w = tw + 2.f * k_margin;
    float const box_h = th + 2.f * k_margin;

    // Monitor bounds for tooltip placement.
    float mon_l = 0.f, mon_t = 0.f;
    float mon_r = static_cast<float>(vd_width);
    float mon_b = static_cast<float>(vd_height);
    for (auto const &m : monitor_rects_client) {
        if (m.Contains(cursor)) {
            mon_l = static_cast<float>(m.left);
            mon_t = static_cast<float>(m.top);
            mon_r = static_cast<float>(m.right);
            mon_b = static_cast<float>(m.bottom);
            break;
        }
    }

    float const cx = static_cast<float>(cursor.x);
    float const cy = static_cast<float>(cursor.y);
    float tt_left = cx + k_pad;
    float tt_top = cy + k_pad;
    if (tt_left + box_w > mon_r) {
        tt_left = cx - k_pad - box_w;
    }
    if (tt_top + box_h > mon_b) {
        tt_top = cy - k_pad - box_h;
    }
    if (tt_left < mon_l) {
        tt_left = mon_l;
    }
    if (tt_top < mon_t) {
        tt_top = mon_t;
    }

    Draw_text_box(rt, res, res.text_dim.Get(), coord_str, tt_left, tt_top, box_w, box_h,
                  k_margin);
}

void Draw_eyedropper_glyph(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *brush,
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
    constexpr float outline_stroke_ratio = 0.12f;
    constexpr float collar_stroke_ratio = 0.15f;
    constexpr float bulb_stroke_ratio = 0.28f;
    constexpr float min_outline_w = 1.2f;
    constexpr float min_collar_w = 1.5f;
    constexpr float min_bulb_w = 2.6f;

    float const outline_w = std::max(min_outline_w, size_px * outline_stroke_ratio);
    float const collar_w = std::max(min_collar_w, size_px * collar_stroke_ratio);
    float const bulb_w = std::max(min_bulb_w, size_px * bulb_stroke_ratio);

    brush->SetColor(color);
    rt->DrawLine(pt(tip_x, tip_y), pt(neck_l_x, neck_l_y), brush, outline_w);
    rt->DrawLine(pt(neck_l_x, neck_l_y), pt(body_l_x, body_l_y), brush, outline_w);
    rt->DrawLine(pt(body_r_x, body_r_y), pt(neck_r_x, neck_r_y), brush, outline_w);
    rt->DrawLine(pt(neck_r_x, neck_r_y), pt(tip_x, tip_y), brush, outline_w);
    rt->DrawLine(pt(collar_l_x, collar_l_y), pt(collar_r_x, collar_r_y), brush,
                 collar_w);
    rt->DrawLine(pt(bulb_start_x, bulb_start_y), pt(bulb_end_x, bulb_end_y), brush,
                 bulb_w);
}

void Draw_eyedropper_tooltip(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                             core::PointPx cursor, COLORREF sampled_color,
                             std::span<const core::RectPx> monitor_rects_client,
                             int vd_width, int vd_height) {
    GREENFLAME_PROFILE_FUNCTION();

    if (!res.text_dim || !res.solid_brush) {
        return;
    }

    std::wstring const hex_text = core::Format_colorref_hex_upper(sampled_color);
    float tw = 0.f;
    float th = 0.f;
    if (!Measure_text(res, res.text_dim.Get(), hex_text, tw, th)) {
        return;
    }

    float const content_h = std::max(th, kEyedropperTooltipSwatchSizePx);
    float const box_w = 2.f * kEyedropperTooltipMarginPx +
                        kEyedropperTooltipSwatchSizePx + kEyedropperTooltipSwatchGapPx +
                        tw;
    float const box_h = 2.f * kEyedropperTooltipMarginPx + content_h;

    float mon_l = 0.f;
    float mon_t = 0.f;
    float mon_r = static_cast<float>(vd_width);
    float mon_b = static_cast<float>(vd_height);
    for (auto const &m : monitor_rects_client) {
        if (m.Contains(cursor)) {
            mon_l = static_cast<float>(m.left);
            mon_t = static_cast<float>(m.top);
            mon_r = static_cast<float>(m.right);
            mon_b = static_cast<float>(m.bottom);
            break;
        }
    }

    float const cx = static_cast<float>(cursor.x);
    float const cy = static_cast<float>(cursor.y);
    float tt_left = cx + kEyedropperTooltipPadPx;
    float tt_top = cy + kEyedropperTooltipPadPx;
    if (tt_left + box_w > mon_r) {
        tt_left = cx - kEyedropperTooltipPadPx - box_w;
    }
    if (tt_top + box_h > mon_b) {
        tt_top = cy - kEyedropperTooltipPadPx - box_h;
    }
    if (tt_left < mon_l) {
        tt_left = mon_l;
    }
    if (tt_top < mon_t) {
        tt_top = mon_t;
    }

    D2D1_RECT_F const box =
        D2D1::RectF(tt_left, tt_top, tt_left + box_w, tt_top + box_h);
    res.solid_brush->SetColor(With_alpha(kCoordTooltipBg, kCoordTooltipAlpha));
    rt->FillRectangle(box, res.solid_brush.Get());
    res.solid_brush->SetColor(kCoordTooltipText);
    rt->DrawRectangle(D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f,
                                  box.bottom - 0.5f),
                      res.solid_brush.Get(), 1.f);

    float const swatch_l = tt_left + kEyedropperTooltipMarginPx;
    float const swatch_t = tt_top + (box_h - kEyedropperTooltipSwatchSizePx) / 2.f;
    D2D1_RECT_F const swatch_r =
        D2D1::RectF(swatch_l, swatch_t, swatch_l + kEyedropperTooltipSwatchSizePx,
                    swatch_t + kEyedropperTooltipSwatchSizePx);
    res.solid_brush->SetColor(Colorref_to_d2d(sampled_color, 1.0f));
    rt->FillRectangle(swatch_r, res.solid_brush.Get());
    res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f));
    rt->DrawRectangle(D2D1::RectF(swatch_r.left + 0.5f, swatch_r.top + 0.5f,
                                  swatch_r.right - 0.5f, swatch_r.bottom - 0.5f),
                      res.solid_brush.Get(), 1.f);

    float const text_l = swatch_r.right + kEyedropperTooltipSwatchGapPx;
    float const text_t = tt_top + (box_h - th) / 2.f;
    res.solid_brush->SetColor(kCoordTooltipText);
    rt->DrawText(
        hex_text.c_str(), static_cast<UINT32>(hex_text.size()), res.text_dim.Get(),
        D2D1::RectF(text_l, text_t, box.right - kEyedropperTooltipMarginPx, box.bottom),
        res.solid_brush.Get());
}

// ---------------------------------------------------------------------------
// Magnifier
// ---------------------------------------------------------------------------

constexpr int kMagnifierSize = 256;
constexpr int kMagnifierZoom = 8;
constexpr int kMagnifierSource = kMagnifierSize / kMagnifierZoom; // 32
constexpr int kMagnifierPadding = 8;
constexpr int kMagnifierCrosshairThickness = 8;
constexpr int kMagnifierCrosshairGap = 20;
constexpr int kMagnifierCrosshairMargin = 8;
constexpr float kMagnifierCrosshairAlphaF = 168.f / 255.f;

void Draw_magnifier(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                    core::PointPx cursor,
                    std::span<const core::RectPx> monitor_rects_client, int vd_width,
                    int vd_height, bool include_annotations = false,
                    ID2D1Bitmap *lifted_window_bitmap = nullptr,
                    core::RectPx lifted_window_dest_rect = {},
                    core::RectPx lifted_window_source_rect = {}) {
    GREENFLAME_PROFILE_FUNCTION();

    if (!res.screenshot || !res.factory) {
        return;
    }

    int const cx = cursor.x;
    int const cy = cursor.y;
    int const src_x = cx - kMagnifierSource / 2;
    int const src_y = cy - kMagnifierSource / 2;
    int const src_right = src_x + kMagnifierSource + 1;
    int const src_bottom = src_y + kMagnifierSource + 1;

    // Clamped source rect.
    int const sample_l = std::max(src_x, 0);
    int const sample_t = std::max(src_y, 0);
    int const sample_r = std::min(src_right, vd_width);
    int const sample_b = std::min(src_bottom, vd_height);

    // Monitor bounds for placement.
    int mon_l = 0, mon_t = 0, mon_r = vd_width, mon_b = vd_height;
    for (auto const &m : monitor_rects_client) {
        if (m.Contains(cursor)) {
            mon_l = m.left;
            mon_t = m.top;
            mon_r = m.right;
            mon_b = m.bottom;
            break;
        }
    }

    // Quadrant placement.
    constexpr int half_zoom = kMagnifierZoom / 2;
    int mag_l = 0, mag_t = 0;
    struct {
        int dx, dy;
    } constexpr quadrants[] = {
        {+kMagnifierPadding, +kMagnifierPadding},
        {-kMagnifierPadding - kMagnifierSize, +kMagnifierPadding},
        {+kMagnifierPadding, -kMagnifierPadding - kMagnifierSize},
        {-kMagnifierPadding - kMagnifierSize, -kMagnifierPadding - kMagnifierSize},
    };
    bool placed = false;
    for (auto const &q : quadrants) {
        int const ml = cx + q.dx;
        int const mt = cy + q.dy;
        if (ml >= mon_l && mt >= mon_t && ml + kMagnifierSize <= mon_r &&
            mt + kMagnifierSize <= mon_b) {
            mag_l = ml;
            mag_t = mt;
            placed = true;
            break;
        }
    }
    if (!placed) {
        int const max_l = std::max(mon_l, mon_r - kMagnifierSize);
        int const max_t = std::max(mon_t, mon_b - kMagnifierSize);
        mag_l = std::clamp(cx + kMagnifierPadding, mon_l, max_l);
        mag_t = std::clamp(cy + kMagnifierPadding, mon_t, max_t);
    }

    float const mag_lf = static_cast<float>(mag_l);
    float const mag_tf = static_cast<float>(mag_t);
    float const mag_sz = static_cast<float>(kMagnifierSize);
    if (!Box_reaches_target(rt, mag_lf, mag_tf, mag_lf + mag_sz, mag_tf + mag_sz)) {
        return;
    }
    float const radius = mag_sz / 2.f;
    D2D1_POINT_2F const center = D2D1::Point2F(mag_lf + radius, mag_tf + radius);

    // Reuse the cached device-independent clip ellipse at (radius, radius).
    if (!res.magnifier_clip_geometry &&
        FAILED(res.factory->CreateEllipseGeometry(
            D2D1::Ellipse(D2D1::Point2F(radius, radius), radius, radius),
            res.magnifier_clip_geometry.ReleaseAndGetAddressOf()))) {
        return;
    }

    // Push a tight clip layer bounded to the magnifier box (no per-frame CreateLayer
    // on ID2D1DeviceContext).
    D2D1_RECT_F const mag_bounds =
        D2D1::RectF(mag_lf, mag_tf, mag_lf + mag_sz, mag_tf + mag_sz);
    D2D1_MATRIX_3X2_F const mask_transform =
        D2D1::Matrix3x2F::Translation(mag_lf, mag_tf);
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> dc;
    Microsoft::WRL::ComPtr<ID2D1Layer> fallback_layer;
    if (SUCCEEDED(rt->QueryInterface(IID_PPV_ARGS(&dc)))) {
        dc->PushLayer(
            D2D1::LayerParameters1(mag_bounds, res.magnifier_clip_geometry.Get(),
                                   D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, mask_transform),
            nullptr);
    } else {
        if (FAILED(rt->CreateLayer(D2D1::SizeF(mag_sz, mag_sz),
                                   fallback_layer.GetAddressOf()))) {
            return;
        }
        D2D1_LAYER_PARAMETERS const layer_params =
            D2D1::LayerParameters(mag_bounds, res.magnifier_clip_geometry.Get(),
                                  D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, mask_transform);
        rt->PushLayer(layer_params, fallback_layer.Get());
    }

    // Checkerboard background: skipped completely when the opaque zoomed screenshot
    // covers the entire magnifier; otherwise drawn in one FillRectangle with the
    // wrapping checkerboard brush.
    bool const full_sample_coverage = sample_l <= src_x && sample_t <= src_y &&
                                      sample_r >= src_right && sample_b >= src_bottom;
    if (!full_sample_coverage) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Draw_magnifier::Checkerboard");
        constexpr int tile = 16; // kMagnifierCheckerTile
        int const tile_sx0 = src_x & ~1;
        int const tile_sy0 = src_y & ~1;
        int const mx0 = (tile_sx0 - src_x) * kMagnifierZoom - half_zoom;
        int const my0 = (tile_sy0 - src_y) * kMagnifierZoom - half_zoom;
        int const base_tx = tile_sx0 / 2;
        int const base_ty = tile_sy0 / 2;
        if (res.magnifier_checker_brush) {
            int const parity_shift = (((base_tx + base_ty) & 1) != 0) ? tile : 0;
            res.magnifier_checker_brush->SetTransform(D2D1::Matrix3x2F::Translation(
                mag_lf + static_cast<float>(mx0 - parity_shift),
                mag_tf + static_cast<float>(my0)));
            rt->FillRectangle(mag_bounds, res.magnifier_checker_brush.Get());
        } else {
            for (int ty = 0;; ++ty) {
                int const my = my0 + ty * tile;
                if (my >= kMagnifierSize) {
                    break;
                }
                int const cy0 = std::max(0, my);
                int const cy1 = std::min(kMagnifierSize, my + tile);
                if (cy1 <= cy0) {
                    continue;
                }
                for (int tx = 0;; ++tx) {
                    int const mx = mx0 + tx * tile;
                    if (mx >= kMagnifierSize) {
                        break;
                    }
                    int const cx0 = std::max(0, mx);
                    int const cx1 = std::min(kMagnifierSize, mx + tile);
                    if (cx1 <= cx0) {
                        continue;
                    }
                    bool const dark = ((base_tx + tx + base_ty + ty) & 1) != 0;
                    res.solid_brush->SetColor(dark ? kMagnifierCheckerDark
                                                   : kMagnifierCheckerLight);
                    rt->FillRectangle(D2D1::RectF(mag_lf + static_cast<float>(cx0),
                                                  mag_tf + static_cast<float>(cy0),
                                                  mag_lf + static_cast<float>(cx1),
                                                  mag_tf + static_cast<float>(cy1)),
                                      res.solid_brush.Get());
                }
            }
        }
    }

    // Zoomed screenshot — only cover sampled area.
    if (sample_l < sample_r && sample_t < sample_b) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Draw_magnifier::Draw_zoomed_screenshot");
        float const dst_l =
            mag_lf +
            static_cast<float>((sample_l - src_x) * kMagnifierZoom - half_zoom);
        float const dst_t =
            mag_tf +
            static_cast<float>((sample_t - src_y) * kMagnifierZoom - half_zoom);
        float const dst_w = static_cast<float>((sample_r - sample_l) * kMagnifierZoom);
        float const dst_h = static_cast<float>((sample_b - sample_t) * kMagnifierZoom);
        D2D1_RECT_F const dst_f =
            D2D1::RectF(dst_l, dst_t, dst_l + dst_w, dst_t + dst_h);
        D2D1_RECT_F const src_f =
            D2D1::RectF(static_cast<float>(sample_l), static_cast<float>(sample_t),
                        static_cast<float>(sample_r), static_cast<float>(sample_b));
        rt->DrawBitmap(res.screenshot.Get(), dst_f, 1.f,
                       D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, src_f);
        if (include_annotations && lifted_window_bitmap != nullptr &&
            !lifted_window_dest_rect.Is_empty() &&
            !lifted_window_source_rect.Is_empty()) {
            core::RectPx const sample_rect =
                core::RectPx::From_ltrb(sample_l, sample_t, sample_r, sample_b);
            if (std::optional<core::RectPx> const overlap = core::RectPx::Intersect(
                    sample_rect, lifted_window_dest_rect.Normalized());
                overlap.has_value() && !overlap->Is_empty()) {
                core::RectPx const norm_dest = lifted_window_dest_rect.Normalized();
                core::RectPx const norm_src = lifted_window_source_rect.Normalized();
                int32_t const src_off_x = norm_src.left - norm_dest.left;
                int32_t const src_off_y = norm_src.top - norm_dest.top;
                float const lift_dst_l =
                    mag_lf + static_cast<float>(
                                 (overlap->left - src_x) * kMagnifierZoom - half_zoom);
                float const lift_dst_t =
                    mag_tf + static_cast<float>(
                                 (overlap->top - src_y) * kMagnifierZoom - half_zoom);
                float const lift_dst_w =
                    static_cast<float>(overlap->Width() * kMagnifierZoom);
                float const lift_dst_h =
                    static_cast<float>(overlap->Height() * kMagnifierZoom);
                D2D1_RECT_F const lift_dst_f =
                    D2D1::RectF(lift_dst_l, lift_dst_t, lift_dst_l + lift_dst_w,
                                lift_dst_t + lift_dst_h);
                D2D1_RECT_F const lift_src_f =
                    D2D1::RectF(static_cast<float>(overlap->left + src_off_x),
                                static_cast<float>(overlap->top + src_off_y),
                                static_cast<float>(overlap->right + src_off_x),
                                static_cast<float>(overlap->bottom + src_off_y));
                rt->DrawBitmap(lifted_window_bitmap, lift_dst_f, 1.f,
                               D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                               lift_src_f);
            }
        }
        if (include_annotations && res.annotations_bitmap && !res.annotations_empty) {
            rt->DrawBitmap(res.annotations_bitmap.Get(), dst_f, 1.f,
                           D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, src_f);
        }
    }

    // Crosshair arms (semi-transparent black body, white contour).
    {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Draw_magnifier::Crosshair_overlay");
        int const crosshair_left = (cx - src_x) * kMagnifierZoom - half_zoom;
        int const crosshair_top = (cy - src_y) * kMagnifierZoom - half_zoom;
        int const arm_left = std::clamp(crosshair_left, 0,
                                        kMagnifierSize - kMagnifierCrosshairThickness);
        int const arm_top =
            std::clamp(crosshair_top, 0, kMagnifierSize - kMagnifierCrosshairThickness);
        int const center_x = arm_left + kMagnifierCrosshairThickness / 2;
        int const center_y = arm_top + kMagnifierCrosshairThickness / 2;

        struct Arm {
            int x0, y0, x1, y1;
        };
        Arm const arms[4] = {
            {arm_left, kMagnifierCrosshairMargin,
             arm_left + kMagnifierCrosshairThickness,
             center_y - kMagnifierCrosshairGap},
            {arm_left, center_y + kMagnifierCrosshairGap,
             arm_left + kMagnifierCrosshairThickness,
             kMagnifierSize - kMagnifierCrosshairMargin},
            {kMagnifierCrosshairMargin, arm_top, center_x - kMagnifierCrosshairGap,
             arm_top + kMagnifierCrosshairThickness},
            {center_x + kMagnifierCrosshairGap, arm_top,
             kMagnifierSize - kMagnifierCrosshairMargin,
             arm_top + kMagnifierCrosshairThickness},
        };

        // White contour (1px halo around each arm).
        res.solid_brush->SetColor(
            D2D1::ColorF(1.f, 1.f, 1.f, kMagnifierCrosshairAlphaF));
        for (auto const &arm : arms) {
            if (arm.x1 <= arm.x0 || arm.y1 <= arm.y0) {
                continue;
            }
            rt->FillRectangle(D2D1::RectF(mag_lf + static_cast<float>(arm.x0 - 1),
                                          mag_tf + static_cast<float>(arm.y0 - 1),
                                          mag_lf + static_cast<float>(arm.x1 + 1),
                                          mag_tf + static_cast<float>(arm.y1 + 1)),
                              res.solid_brush.Get());
        }
        // Black arm body.
        res.solid_brush->SetColor(
            D2D1::ColorF(0.f, 0.f, 0.f, kMagnifierCrosshairAlphaF));
        for (auto const &arm : arms) {
            if (arm.x1 <= arm.x0 || arm.y1 <= arm.y0) {
                continue;
            }
            rt->FillRectangle(D2D1::RectF(mag_lf + static_cast<float>(arm.x0),
                                          mag_tf + static_cast<float>(arm.y0),
                                          mag_lf + static_cast<float>(arm.x1),
                                          mag_tf + static_cast<float>(arm.y1)),
                              res.solid_brush.Get());
        }
    }

    rt->PopLayer();

    // Magnifier border ellipse.
    res.solid_brush->SetColor(kBorderColor);
    rt->DrawEllipse(D2D1::Ellipse(center, radius - kMagnifierBorderInset,
                                  radius - kMagnifierBorderInset),
                    res.solid_brush.Get(), kMagnifierBorderStrokeWidth);
}

// ---------------------------------------------------------------------------
// Dimension labels
// ---------------------------------------------------------------------------

constexpr float kDimMarginF = 4.f;
constexpr float kDimGapF = 4.f;
constexpr float kCenterMinPad = 24.f;

// Clamp a box position so it stays within [lo, hi].
void Clamp_box(float &left, float w, float lo, float hi) {
    if (left + w > hi) {
        left = hi - w;
    }
    if (left < lo) {
        left = lo;
    }
}

void Draw_dimension_labels(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                           core::RectPx sel,
                           std::optional<core::SizePx> selection_size_override,
                           int vd_w, int vd_h, bool show_side, bool show_center,
                           bool show_offscreen_capture_note) {
    GREENFLAME_PROFILE_FUNCTION();

    if (!rt || !res.text_dim || !res.text_center || sel.Is_empty()) {
        return;
    }
    if (!show_side && !show_center) {
        return;
    }

    int const label_w =
        selection_size_override.has_value() ? selection_size_override->w : sel.Width();
    int const label_h =
        selection_size_override.has_value() ? selection_size_override->h : sel.Height();
    int const visible_w = sel.Width();
    int const visible_h = sel.Height();
    std::wstring const w_str = std::to_wstring(label_w);
    std::wstring const h_str = std::to_wstring(label_h);
    std::wstring const c_str = w_str + L" x " + h_str;

    float const sel_l = static_cast<float>(sel.left);
    float const sel_t = static_cast<float>(sel.top);
    float const sel_r = static_cast<float>(sel.right);
    float const sel_b = static_cast<float>(sel.bottom);
    float const cx = (sel_l + sel_r) / 2.f;
    float const cy = (sel_t + sel_b) / 2.f;
    float const fw = static_cast<float>(vd_w);
    float const fh = static_cast<float>(vd_h);

    if (show_side) {
        float tw = 0.f, th = 0.f;
        float hw = 0.f, hh = 0.f;
        if (!Measure_text(res, res.text_dim.Get(), w_str, tw, th)) {
            return;
        }
        if (!Measure_text(res, res.text_dim.Get(), h_str, hw, hh)) {
            return;
        }

        // Width label: centered above/below selection.
        float wbox_w = tw + 2.f * kDimMarginF;
        float wbox_h = th + 2.f * kDimMarginF;
        float wbox_l = cx - wbox_w / 2.f;
        float wbox_t = sel_t - kDimGapF - wbox_h;
        if (wbox_t < 0.f) {
            wbox_t = sel_b + kDimGapF;
        }
        Clamp_box(wbox_l, wbox_w, 0.f, fw);
        Clamp_box(wbox_t, wbox_h, 0.f, fh);
        Draw_text_box(rt, res, res.text_dim.Get(), w_str, wbox_l, wbox_t, wbox_w,
                      wbox_h, kDimMarginF);

        // Height label: centered left/right of selection.
        float hbox_w = hw + 2.f * kDimMarginF;
        float hbox_h = hh + 2.f * kDimMarginF;
        float hbox_t = cy - hbox_h / 2.f;
        float hbox_l = sel_l - kDimGapF - hbox_w;
        if (hbox_l < 0.f) {
            hbox_l = sel_r + kDimGapF;
        }
        Clamp_box(hbox_l, hbox_w, 0.f, fw);
        Clamp_box(hbox_t, hbox_h, 0.f, fh);
        Draw_text_box(rt, res, res.text_dim.Get(), h_str, hbox_l, hbox_t, hbox_w,
                      hbox_h, kDimMarginF);
    }

    if (show_center) {
        float cw = 0.f, ch_f = 0.f;
        if (!Measure_text(res, res.text_center.Get(), c_str, cw, ch_f)) {
            return;
        }
        float note_w = 0.f;
        float note_h = 0.f;
        if (show_offscreen_capture_note &&
            !Measure_text(res, res.text_dim.Get(), kOffscreenCaptureNoteText, note_w,
                          note_h)) {
            show_offscreen_capture_note = false;
        }

        float const cbox_w = std::max(cw, show_offscreen_capture_note ? note_w : 0.f) +
                             2.f * kDimMarginF;
        float const cbox_h =
            ch_f + (show_offscreen_capture_note ? kDimMarginF + note_h : 0.f) +
            2.f * kDimMarginF;
        // Only draw if selection is large enough.
        if (static_cast<float>(visible_w) < cbox_w + 2.f * kCenterMinPad) {
            return;
        }
        if (static_cast<float>(visible_h) < cbox_h + 2.f * kCenterMinPad) {
            return;
        }
        float cbox_l = cx - cbox_w / 2.f;
        float cbox_t = cy - cbox_h / 2.f;
        if (!show_offscreen_capture_note) {
            Draw_text_box(rt, res, res.text_center.Get(), c_str, cbox_l, cbox_t, cbox_w,
                          cbox_h, kDimMarginF);
            return;
        }

        D2D1_RECT_F const box_rect =
            D2D1::RectF(cbox_l, cbox_t, cbox_l + cbox_w, cbox_t + cbox_h);
        res.solid_brush->SetColor(With_alpha(kCoordTooltipBg, kCoordTooltipAlpha));
        rt->FillRectangle(box_rect, res.solid_brush.Get());

        res.solid_brush->SetColor(kCoordTooltipText);
        rt->DrawRectangle(D2D1::RectF(cbox_l + kHalfPixel, cbox_t + kHalfPixel,
                                      cbox_l + cbox_w - kHalfPixel,
                                      cbox_t + cbox_h - kHalfPixel),
                          res.solid_brush.Get(), 1.f, res.flat_cap_style.Get());

        float const inner_w = cbox_w - 2.f * kDimMarginF;
        float const size_text_top = cbox_t + kDimMarginF;
        float const note_text_top = size_text_top + ch_f + kDimMarginF;

        Microsoft::WRL::ComPtr<IDWriteTextLayout> size_layout;
        HRESULT const size_hr = res.dwrite_factory->CreateTextLayout(
            c_str.data(), static_cast<UINT32>(c_str.size()), res.text_center.Get(),
            inner_w, ch_f, size_layout.GetAddressOf());
        if (FAILED(size_hr) || !size_layout) {
            return;
        }
        size_layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        size_layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);

        Microsoft::WRL::ComPtr<IDWriteTextLayout> note_layout;
        HRESULT const note_hr = res.dwrite_factory->CreateTextLayout(
            kOffscreenCaptureNoteText.data(),
            static_cast<UINT32>(kOffscreenCaptureNoteText.size()), res.text_dim.Get(),
            inner_w, note_h, note_layout.GetAddressOf());
        if (FAILED(note_hr) || !note_layout) {
            return;
        }
        note_layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        note_layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);

        res.solid_brush->SetColor(kCoordTooltipText);
        rt->DrawTextLayout(D2D1::Point2F(cbox_l + kDimMarginF, size_text_top),
                           size_layout.Get(), res.solid_brush.Get());
        rt->DrawTextLayout(D2D1::Point2F(cbox_l + kDimMarginF, note_text_top),
                           note_layout.Get(), res.solid_brush.Get());
    }
}

// ---------------------------------------------------------------------------
// Selection border highlight (hovered handle edge)
// ---------------------------------------------------------------------------

void Draw_border_highlight(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                           core::RectPx sel, core::SelectionHandle handle) {
    if (sel.Is_empty()) {
        return;
    }
    res.solid_brush->SetColor(kBorderColor);
    core::SelectionHandleHighlightRects const rects =
        core::Border_highlight_rects(sel, handle);
    if (!rects.primary.Is_empty()) {
        rt->FillRectangle(Rect(rects.primary), res.solid_brush.Get());
    }
    if (rects.has_secondary && !rects.secondary.Is_empty()) {
        rt->FillRectangle(Rect(rects.secondary), res.solid_brush.Get());
    }
}

// ---------------------------------------------------------------------------
// Annotation handles
// ---------------------------------------------------------------------------

void Draw_square_outline_d2d(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                             core::RectPx bounds, COLORREF color) {
    if (bounds.Is_empty()) {
        return;
    }
    core::RectPx const r = bounds.Normalized();
    res.solid_brush->SetColor(Colorref_to_d2d(color));
    // 1px wide outline as a 1px hollow rect.
    D2D1_RECT_F const rf = Rect(r);
    rt->DrawRectangle(D2D1::RectF(rf.left + kHalfPixel, rf.top + kHalfPixel,
                                  rf.right - kHalfPixel, rf.bottom - kHalfPixel),
                      res.solid_brush.Get(), 1.f, res.flat_cap_style.Get());
}

void Draw_endpoint_handle(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                          core::PointPx center) {
    int32_t const body = core::kAnnotationHandleBodySizePx;   // 10
    int32_t const halo = core::kAnnotationHandleHaloSizePx;   // 1
    int32_t const outer = core::kAnnotationHandleOuterSizePx; // 12
    auto square = [&](int32_t sz) -> core::RectPx {
        int32_t const h = sz / 2;
        return core::RectPx::From_ltrb(center.x - h, center.y - h, center.x - h + sz,
                                       center.y - h + sz);
    };
    Draw_square_outline_d2d(rt, res, square(outer), RGB(255, 255, 255));
    Draw_square_outline_d2d(rt, res, square(body), RGB(0, 0, 0));
    Draw_square_outline_d2d(rt, res, square(body - halo * 2), RGB(255, 255, 255));
}

void Draw_spline_control_point_handle(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                      core::PointPx center, bool highlighted) {
    constexpr float normal_outer_radius_px = 5.5f;
    constexpr float active_outer_radius_px = 6.5f;
    constexpr float normal_body_radius_px = 4.3f;
    constexpr float active_body_radius_px = 5.0f;
    constexpr float normal_halo_stroke_px = 1.25f;
    constexpr float active_halo_stroke_px = 1.5f;
    constexpr float ring_stroke_px = 1.5f;

    D2D1_POINT_2F const c = Pt(center);
    float const outer_r = highlighted ? active_outer_radius_px : normal_outer_radius_px;
    float const body_r = highlighted ? active_body_radius_px : normal_body_radius_px;
    float const halo_stroke =
        highlighted ? active_halo_stroke_px : normal_halo_stroke_px;

    res.solid_brush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
    rt->DrawEllipse(D2D1::Ellipse(c, outer_r, outer_r), res.solid_brush.Get(),
                    halo_stroke);

    res.solid_brush->SetColor(highlighted ? kBrandGreen : kBrandPaper);
    rt->FillEllipse(D2D1::Ellipse(c, body_r, body_r), res.solid_brush.Get());

    res.solid_brush->SetColor(kBrandInk);
    rt->DrawEllipse(D2D1::Ellipse(c, body_r, body_r), res.solid_brush.Get(),
                    ring_stroke_px);
}

void Draw_spline_rail_preview(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                              core::PointPx center) {
    constexpr float glow_radius_px = 10.0f;
    constexpr float glow_alpha = 0.24f;
    constexpr float badge_radius_px = 5.5f;
    constexpr float badge_stroke_px = 1.4f;
    constexpr float plus_arm_px = 2.5f;
    constexpr float plus_stroke_px = 1.3f;

    D2D1_POINT_2F const c = Pt(center);
    D2D1_COLOR_F glow = kBrandGreen;
    glow.a = glow_alpha;
    res.solid_brush->SetColor(glow);
    rt->FillEllipse(D2D1::Ellipse(c, glow_radius_px, glow_radius_px),
                    res.solid_brush.Get());

    res.solid_brush->SetColor(kBrandGreen);
    rt->FillEllipse(D2D1::Ellipse(c, badge_radius_px, badge_radius_px),
                    res.solid_brush.Get());

    res.solid_brush->SetColor(kBrandInk);
    rt->DrawEllipse(D2D1::Ellipse(c, badge_radius_px, badge_radius_px),
                    res.solid_brush.Get(), badge_stroke_px);
    rt->DrawLine(D2D1::Point2F(c.x - plus_arm_px, c.y),
                 D2D1::Point2F(c.x + plus_arm_px, c.y), res.solid_brush.Get(),
                 plus_stroke_px, res.round_cap_style.Get());
    rt->DrawLine(D2D1::Point2F(c.x, c.y - plus_arm_px),
                 D2D1::Point2F(c.x, c.y + plus_arm_px), res.solid_brush.Get(),
                 plus_stroke_px, res.round_cap_style.Get());
}

void Fill_horizontal_marquee_run(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                 int32_t start_x, int32_t end_x, int32_t y,
                                 SelectedAnnotationMarqueeColor color) {
    if (start_x > end_x) {
        return;
    }

    res.solid_brush->SetColor(kMarqueeColors[static_cast<size_t>(color)]);
    rt->FillRectangle(D2D1::RectF(static_cast<float>(start_x), static_cast<float>(y),
                                  static_cast<float>(end_x + 1),
                                  static_cast<float>(y + 1)),
                      res.solid_brush.Get());
}

void Fill_vertical_marquee_run(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                               int32_t x, int32_t start_y, int32_t end_y,
                               SelectedAnnotationMarqueeColor color) {
    if (start_y > end_y) {
        return;
    }

    res.solid_brush->SetColor(kMarqueeColors[static_cast<size_t>(color)]);
    rt->FillRectangle(D2D1::RectF(static_cast<float>(x), static_cast<float>(start_y),
                                  static_cast<float>(x + 1),
                                  static_cast<float>(end_y + 1)),
                      res.solid_brush.Get());
}

void Draw_horizontal_marquee_edge(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                  int32_t start_x, int32_t y, int32_t length,
                                  int32_t path_start, int32_t phase_px, bool reverse) {
    if (length <= 0) {
        return;
    }

    if (res.marquee_h_brush) {
        // kMarqueePattern is palindromic: pat[(2 - k) mod 8] == pat[k], so both
        // forward and reverse edges map cleanly to a single translated bitmap fill.
        int32_t const tx =
            reverse ? Positive_mod(start_x + path_start - phase_px - 2,
                                   kSelectedAnnotationMarqueePatternLengthPx)
                    : Positive_mod(start_x - path_start + phase_px,
                                   kSelectedAnnotationMarqueePatternLengthPx);
        int32_t const left = reverse ? start_x - length + 1 : start_x;
        int32_t const right = reverse ? start_x + 1 : start_x + length;
        res.marquee_h_brush->SetTransform(
            D2D1::Matrix3x2F::Translation(static_cast<float>(tx), 0.f));
        rt->FillRectangle(D2D1::RectF(static_cast<float>(left), static_cast<float>(y),
                                      static_cast<float>(right),
                                      static_cast<float>(y + 1)),
                          res.marquee_h_brush.Get());
        return;
    }

    int32_t run_start = 0;
    while (run_start < length) {
        SelectedAnnotationMarqueeColor const color =
            kMarqueePattern[static_cast<size_t>(
                Positive_mod(path_start + run_start - phase_px,
                             kSelectedAnnotationMarqueePatternLengthPx))];
        int32_t run_end = run_start;
        while (run_end + 1 < length) {
            SelectedAnnotationMarqueeColor const next_color =
                kMarqueePattern[static_cast<size_t>(
                    Positive_mod(path_start + run_end + 1 - phase_px,
                                 kSelectedAnnotationMarqueePatternLengthPx))];
            if (next_color != color) {
                break;
            }
            ++run_end;
        }

        int32_t const edge_start_x = reverse ? start_x - run_end : start_x + run_start;
        int32_t const edge_end_x = reverse ? start_x - run_start : start_x + run_end;
        Fill_horizontal_marquee_run(rt, res, edge_start_x, edge_end_x, y, color);
        run_start = run_end + 1;
    }
}

void Draw_vertical_marquee_edge(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                int32_t x, int32_t start_y, int32_t length,
                                int32_t path_start, int32_t phase_px, bool reverse) {
    if (length <= 0) {
        return;
    }

    if (res.marquee_v_brush) {
        int32_t const ty =
            reverse ? Positive_mod(start_y + path_start - phase_px - 2,
                                   kSelectedAnnotationMarqueePatternLengthPx)
                    : Positive_mod(start_y - path_start + phase_px,
                                   kSelectedAnnotationMarqueePatternLengthPx);
        int32_t const top = reverse ? start_y - length + 1 : start_y;
        int32_t const bottom = reverse ? start_y + 1 : start_y + length;
        res.marquee_v_brush->SetTransform(
            D2D1::Matrix3x2F::Translation(0.f, static_cast<float>(ty)));
        rt->FillRectangle(D2D1::RectF(static_cast<float>(x), static_cast<float>(top),
                                      static_cast<float>(x + 1),
                                      static_cast<float>(bottom)),
                          res.marquee_v_brush.Get());
        return;
    }

    int32_t run_start = 0;
    while (run_start < length) {
        SelectedAnnotationMarqueeColor const color =
            kMarqueePattern[static_cast<size_t>(
                Positive_mod(path_start + run_start - phase_px,
                             kSelectedAnnotationMarqueePatternLengthPx))];
        int32_t run_end = run_start;
        while (run_end + 1 < length) {
            SelectedAnnotationMarqueeColor const next_color =
                kMarqueePattern[static_cast<size_t>(
                    Positive_mod(path_start + run_end + 1 - phase_px,
                                 kSelectedAnnotationMarqueePatternLengthPx))];
            if (next_color != color) {
                break;
            }
            ++run_end;
        }

        int32_t const edge_start_y = reverse ? start_y - run_end : start_y + run_start;
        int32_t const edge_end_y = reverse ? start_y - run_start : start_y + run_end;
        Fill_vertical_marquee_run(rt, res, x, edge_start_y, edge_end_y, color);
        run_start = run_end + 1;
    }
}

void Draw_selected_annotation_marquee(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                      std::optional<core::RectPx> selection_bounds,
                                      int32_t phase_px) {
    if (!selection_bounds.has_value()) {
        return;
    }

    core::RectPx const bounds = selection_bounds->Normalized();
    if (bounds.Is_empty() || !Box_reaches_target(rt, static_cast<float>(bounds.left),
                                                 static_cast<float>(bounds.top),
                                                 static_cast<float>(bounds.right),
                                                 static_cast<float>(bounds.bottom))) {
        return;
    }

    int32_t const width = bounds.Width();
    int32_t const height = bounds.Height();
    if (width == 1) {
        Draw_vertical_marquee_edge(rt, res, bounds.left, bounds.top, height, 0,
                                   phase_px, false);
        return;
    }
    if (height == 1) {
        Draw_horizontal_marquee_edge(rt, res, bounds.left, bounds.top, width, 0,
                                     phase_px, false);
        return;
    }

    // Clockwise perimeter traversal with unique corner ownership:
    // top row owns both top corners, right edge owns bottom-right, bottom row owns
    // bottom-left, and left edge excludes both corners.
    int32_t const top_length = width;
    int32_t const right_length = height - 1;
    int32_t const bottom_length = width - 1;
    int32_t const left_length = height - 2;
    Draw_horizontal_marquee_edge(rt, res, bounds.left, bounds.top, top_length, 0,
                                 phase_px, false);
    Draw_vertical_marquee_edge(rt, res, bounds.right - 1, bounds.top + 1, right_length,
                               top_length, phase_px, false);
    Draw_horizontal_marquee_edge(rt, res, bounds.right - 2, bounds.bottom - 1,
                                 bottom_length, top_length + right_length, phase_px,
                                 true);
    Draw_vertical_marquee_edge(rt, res, bounds.left, bounds.bottom - 2, left_length,
                               top_length + right_length + bottom_length, phase_px,
                               true);
}

void Draw_line_arrow_caps(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                          core::LineAnnotation const &line, core::RectPx clamp_bounds,
                          std::optional<core::AnnotationLineEndpoint> hovered_cap) {
    if (!res.factory) {
        return;
    }
    constexpr std::array<core::AnnotationLineEndpoint, 2> endpoints = {
        {core::AnnotationLineEndpoint::Start, core::AnnotationLineEndpoint::End}};
    for (core::AnnotationLineEndpoint const endpoint : endpoints) {
        core::LineArrowCapGeometry const cap =
            core::Compute_line_arrow_cap(line, endpoint, clamp_bounds);
        float const cx = static_cast<float>(cap.center.x);
        float const cy = static_cast<float>(cap.center.y);
        float const r = kLineArrowCapRadiusPx;
        if (!Box_reaches_target(rt, cx - r - 2.f, cy - r - 2.f, cx + r + 2.f,
                                cy + r + kLineArrowCapCullBottomMarginPx)) {
            continue;
        }

        bool const is_hovered = hovered_cap.has_value() && *hovered_cap == endpoint;

        // Soft shadow.
        res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f, kPropertyUiShadowAlpha));
        rt->FillEllipse(
            D2D1::Ellipse(D2D1::Point2F(cx, cy + kLineArrowCapShadowOffsetPx), r, r),
            res.solid_brush.Get());

        // Badge fill & border.
        D2D1_ELLIPSE const circle = D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r);
        res.solid_brush->SetColor(
            cap.has_arrow ? kBrandInk : (is_hovered ? kBrandCallout : kBrandPaper));
        rt->FillEllipse(circle, res.solid_brush.Get());

        res.solid_brush->SetColor((cap.has_arrow || is_hovered) ? kBrandGreen
                                                                : kBrandInk);
        rt->DrawEllipse(
            D2D1::Ellipse(D2D1::Point2F(cx, cy), r - kHalfPixel, r - kHalfPixel),
            res.solid_brush.Get(), kLineArrowCapBorderWidthPx);

        // Directional outward arrowhead chevron.
        float const ux = cap.dir_x;
        float const uy = cap.dir_y;
        float const vx = -uy;
        float const vy = ux;
        D2D1_POINT_2F const tip = D2D1::Point2F(cx + ux * kLineArrowCapGlyphTipPx,
                                                cy + uy * kLineArrowCapGlyphTipPx);
        D2D1_POINT_2F const wing_a = D2D1::Point2F(
            cx - ux * kLineArrowCapGlyphBackPx + vx * kLineArrowCapGlyphWingPx,
            cy - uy * kLineArrowCapGlyphBackPx + vy * kLineArrowCapGlyphWingPx);
        D2D1_POINT_2F const wing_b = D2D1::Point2F(
            cx - ux * kLineArrowCapGlyphBackPx - vx * kLineArrowCapGlyphWingPx,
            cy - uy * kLineArrowCapGlyphBackPx - vy * kLineArrowCapGlyphWingPx);

        if (cap.has_arrow) {
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> tri;
            if (SUCCEEDED(res.factory->CreatePathGeometry(tri.GetAddressOf()))) {
                Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(tri->Open(sink.GetAddressOf()))) {
                    sink->BeginFigure(tip, D2D1_FIGURE_BEGIN_FILLED);
                    sink->AddLine(wing_a);
                    sink->AddLine(wing_b);
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    if (SUCCEEDED(sink->Close())) {
                        res.solid_brush->SetColor(kBrandPaper);
                        rt->FillGeometry(tri.Get(), res.solid_brush.Get());
                    }
                }
            }
        } else {
            res.solid_brush->SetColor(is_hovered ? kBrandInk : kBrandInkSoft);
            rt->DrawLine(wing_a, tip, res.solid_brush.Get(), kLineArrowCapBorderWidthPx,
                         res.round_cap_style.Get());
            rt->DrawLine(wing_b, tip, res.solid_brush.Get(), kLineArrowCapBorderWidthPx,
                         res.round_cap_style.Get());
        }
    }
}

void Draw_annotation_handles(
    ID2D1RenderTarget *rt, D2DOverlayResources &res, core::Annotation const *ann,
    std::optional<size_t> highlighted_line_control_point_index,
    bool show_line_arrow_caps, core::RectPx clamp_bounds,
    std::optional<core::AnnotationLineEndpoint> hovered_line_arrow_cap) {
    if (!ann) {
        return;
    }

    // Type-specific interactive handles.
    if (core::LineAnnotation const *const line =
            std::get_if<core::LineAnnotation>(&ann->data)) {
        Draw_endpoint_handle(rt, res, line->start);
        Draw_endpoint_handle(rt, res, line->end);
        for (size_t i = 0; i < line->control_points.size(); ++i) {
            Draw_spline_control_point_handle(
                rt, res, line->control_points[i],
                highlighted_line_control_point_index.has_value() &&
                    *highlighted_line_control_point_index == i);
        }
        if (show_line_arrow_caps) {
            Draw_line_arrow_caps(rt, res, *line, clamp_bounds, hovered_line_arrow_cap);
        }
    } else if (core::FreehandStrokeAnnotation const *const fh =
                   std::get_if<core::FreehandStrokeAnnotation>(&ann->data);
               fh != nullptr &&
               fh->freehand_tip_shape == core::FreehandTipShape::Square &&
               fh->points.size() == 2) {
        Draw_endpoint_handle(rt, res, fh->points[0]);
        Draw_endpoint_handle(rt, res, fh->points[1]);
    } else if (core::RectangleAnnotation const *const rect =
                   std::get_if<core::RectangleAnnotation>(&ann->data)) {
        std::array<bool, 8> const visible =
            core::Visible_rectangle_resize_handles(rect->outer_bounds);
        for (size_t i = 0; i < visible.size(); ++i) {
            if (visible[i]) {
                Draw_endpoint_handle(
                    rt, res,
                    core::Rectangle_resize_handle_center(
                        rect->outer_bounds, static_cast<core::SelectionHandle>(i)));
            }
        }
    } else if (core::EllipseAnnotation const *const ellipse =
                   std::get_if<core::EllipseAnnotation>(&ann->data)) {
        std::array<bool, 8> const visible =
            core::Visible_rectangle_resize_handles(ellipse->outer_bounds);
        for (size_t i = 0; i < visible.size(); ++i) {
            if (visible[i]) {
                Draw_endpoint_handle(
                    rt, res,
                    core::Rectangle_resize_handle_center(
                        ellipse->outer_bounds, static_cast<core::SelectionHandle>(i)));
            }
        }
    } else if (core::ObfuscateAnnotation const *const obfuscate =
                   std::get_if<core::ObfuscateAnnotation>(&ann->data)) {
        std::array<bool, 8> const visible =
            core::Visible_rectangle_resize_handles(obfuscate->bounds);
        for (size_t i = 0; i < visible.size(); ++i) {
            if (visible[i]) {
                Draw_endpoint_handle(
                    rt, res,
                    core::Rectangle_resize_handle_center(
                        obfuscate->bounds, static_cast<core::SelectionHandle>(i)));
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Cursor preview (clipped to selection)
// ---------------------------------------------------------------------------

void Draw_brush_cursor_preview(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                               core::PointPx cursor, int32_t width_px) {
    float const inner_d =
        static_cast<float>(std::max<int32_t>(core::StrokeStyle::kMinWidthPx, width_px));
    constexpr float white_w = 3.f;
    constexpr float black_w = 1.f;
    float const preview_d = inner_d + white_w;
    float const cx = static_cast<float>(cursor.x);
    float const cy = static_cast<float>(cursor.y);
    D2D1_ELLIPSE const ell =
        D2D1::Ellipse(D2D1::Point2F(cx, cy), preview_d / 2.f, preview_d / 2.f);
    res.solid_brush->SetColor(D2D1::ColorF(1.f, 1.f, 1.f));
    rt->DrawEllipse(ell, res.solid_brush.Get(), white_w, res.flat_cap_style.Get());
    res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f));
    rt->DrawEllipse(ell, res.solid_brush.Get(), black_w, res.flat_cap_style.Get());
}

// Minimal IDWriteTextRenderer that collects glyph run outlines as
// ID2D1TransformedGeometry objects (y-flipped, at layout origin 0,0).
// Stack-lifetime only — AddRef/Release are no-ops.
class GlyphOutlineRenderer final : public IDWriteTextRenderer {
  public:
    GlyphOutlineRenderer(
        ID2D1Factory *factory,
        std::vector<Microsoft::WRL::ComPtr<ID2D1TransformedGeometry>> &out)
        : factory_(factory), geometries_(out) {}
    GlyphOutlineRenderer(GlyphOutlineRenderer const &) = delete;
    GlyphOutlineRenderer(GlyphOutlineRenderer &&) = delete;
    GlyphOutlineRenderer &operator=(GlyphOutlineRenderer const &) = delete;
    GlyphOutlineRenderer &operator=(GlyphOutlineRenderer &&) = delete;

    // IUnknown (stack lifetime — no ref counting)
    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return 1; }
    ULONG STDMETHODCALLTYPE Release() noexcept override { return 1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **) noexcept override {
        return E_NOINTERFACE;
    }

    // IDWritePixelSnapping
    HRESULT STDMETHODCALLTYPE
    IsPixelSnappingDisabled(void *, BOOL *disabled) noexcept override {
        *disabled = TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void *,
                                                  DWRITE_MATRIX *t) noexcept override {
        *t = {1.f, 0.f, 0.f, 1.f, 0.f, 0.f};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void *, float *ppd) noexcept override {
        *ppd = 1.f;
        return S_OK;
    }

    // IDWriteTextRenderer
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void *, float bx, float by,
                                           DWRITE_MEASURING_MODE,
                                           DWRITE_GLYPH_RUN const *run,
                                           DWRITE_GLYPH_RUN_DESCRIPTION const *,
                                           IUnknown *) noexcept override {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
        if (FAILED(factory_->CreatePathGeometry(path.GetAddressOf()))) {
            return S_OK;
        }
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(path->Open(sink.GetAddressOf()))) {
            return S_OK;
        }
        (void)run->fontFace->GetGlyphRunOutline(
            run->fontEmSize, run->glyphIndices, run->glyphAdvances, run->glyphOffsets,
            run->glyphCount, run->isSideways, run->bidiLevel % 2 != 0, sink.Get());
        sink->Close();

        // Glyph outlines are already in D2D's y-down coordinate system (DirectWrite
        // uses the same orientation). Translate to the baseline origin.
        D2D1::Matrix3x2F const xform = D2D1::Matrix3x2F::Translation(bx, by);
        Microsoft::WRL::ComPtr<ID2D1TransformedGeometry> tgeom;
        if (FAILED(factory_->CreateTransformedGeometry(path.Get(), xform,
                                                       tgeom.GetAddressOf()))) {
            return S_OK;
        }
        geometries_.push_back(std::move(tgeom));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void *, float, float,
                                            DWRITE_UNDERLINE const *,
                                            IUnknown *) noexcept override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void *, float, float,
                                                DWRITE_STRIKETHROUGH const *,
                                                IUnknown *) noexcept override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void *, float, float,
                                               IDWriteInlineObject *, BOOL, BOOL,
                                               IUnknown *) noexcept override {
        return S_OK;
    }

  private:
    ID2D1Factory *factory_;
    std::vector<Microsoft::WRL::ComPtr<ID2D1TransformedGeometry>> &geometries_;
};

void Draw_text_cursor_preview(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                              core::PointPx cursor,
                              core::TextAnnotationBaseStyle const &style,
                              std::array<std::wstring_view, 4> const &font_families) {
    if (res.dwrite_factory == nullptr || res.factory == nullptr) {
        return;
    }

    // Rebuild the cached glyph outline if font or size changed.
    bool const cache_valid =
        res.text_cursor_preview_cache.has_value() &&
        res.text_cursor_preview_cache->font_choice == style.font_choice &&
        res.text_cursor_preview_cache->font_family == style.font_family &&
        res.text_cursor_preview_cache->point_size == style.point_size;
    if (!cache_valid) {
        std::wstring_view const family = Resolve_text_font_family(style, font_families);
        Microsoft::WRL::ComPtr<IDWriteTextFormat> format = Create_text_format(
            res.dwrite_factory.Get(), family, static_cast<float>(style.point_size));
        if (format == nullptr) {
            return;
        }
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout =
            Create_text_layout(res.dwrite_factory.Get(), format.Get(), L"A");
        if (layout == nullptr) {
            return;
        }
        // Offset by -baseline so the cached geometry has its baseline at y=0.
        // At draw time the cursor translation will then place the baseline at the
        // cursor tip (rather than the top-left of the layout box).
        DWRITE_LINE_METRICS line_metrics{};
        UINT32 line_count = 1;
        (void)layout->GetLineMetrics(&line_metrics, 1, &line_count);
        float const baseline_offset = -(line_count > 0 ? line_metrics.baseline : 0.f);

        D2DOverlayResources::TextCursorPreviewCache cache;
        cache.font_choice = style.font_choice;
        cache.font_family = style.font_family;
        cache.point_size = style.point_size;
        GlyphOutlineRenderer renderer(res.factory.Get(), cache.geometries);
        (void)layout->Draw(nullptr, &renderer, 0.f, baseline_offset);
        res.text_cursor_preview_cache = std::move(cache);
    }

    if (res.text_cursor_preview_cache->geometries.empty()) {
        return;
    }

    // Translate to the cursor position for this frame, with a small visual offset:
    // right a few pixels so the cursor tip sits to the left of the letter, and
    // up a few pixels so the baseline aligns with the visible bottom of the cursor
    // arrow rather than the hotspot (which is at the tip, above the arrow tail).
    // These constants must match kTextPreviewXOffsetPx/kTextPreviewYOffsetPx in
    // annotation_controller.cpp so preview and placement stay in sync.
    constexpr float x_offset = 11.f;
    constexpr float y_offset = 10.f;
    D2D1_MATRIX_3X2_F old_transform{};
    rt->GetTransform(&old_transform);
    D2D1::Matrix3x2F const translation =
        D2D1::Matrix3x2F::Translation(static_cast<float>(cursor.x) + x_offset,
                                      static_cast<float>(cursor.y) + y_offset);
    D2D1::Matrix3x2F combined;
    D2D1::Matrix3x2F::ReinterpretBaseType(&combined)->SetProduct(
        *D2D1::Matrix3x2F::ReinterpretBaseType(&old_transform),
        *D2D1::Matrix3x2F::ReinterpretBaseType(&translation));
    rt->SetTransform(combined);

    constexpr float white_w = 3.f;
    constexpr float black_w = 1.f;
    for (auto const &geom : res.text_cursor_preview_cache->geometries) {
        res.solid_brush->SetColor(D2D1::ColorF(1.f, 1.f, 1.f));
        rt->DrawGeometry(geom.Get(), res.solid_brush.Get(), white_w, nullptr);
        res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f));
        rt->DrawGeometry(geom.Get(), res.solid_brush.Get(), black_w, nullptr);
    }

    rt->SetTransform(old_transform);
}

void Draw_arrow_cursor_preview(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                               core::PointPx cursor,
                               ArrowCursorPreview const &preview) {
    if (preview.mode == core::LineArrowMode::None) {
        return;
    }
    int32_t const clamped_width =
        std::max<int32_t>(core::StrokeStyle::kMinWidthPx, preview.width_px);
    if (!res.arrow_cursor_preview_cache.geometry ||
        res.arrow_cursor_preview_cache.width_px != clamped_width ||
        res.arrow_cursor_preview_cache.mode != preview.mode) {
        float const w = static_cast<float>(clamped_width);
        float const head_length =
            kArrowBaseLength + w * (kArrowLengthPerStroke - kArrowOverlapPerStroke);
        float const head_half = (kArrowBaseWidth + w * kArrowWidthPerStroke) / 2.f;
        float const stub_length = head_length * kArrowCursorStubRatio;
        float const shaft_half = w * kHalfPixel;

        Microsoft::WRL::ComPtr<ID2D1PathGeometry> arrow_outline;
        if (FAILED(res.factory->CreatePathGeometry(arrow_outline.GetAddressOf()))) {
            return;
        }
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(arrow_outline->Open(sink.GetAddressOf()))) {
            return;
        }
        if (preview.mode == core::LineArrowMode::End) {
            float const base_x = -head_length;
            float const stub_start_x = base_x - stub_length;
            sink->BeginFigure(D2D1::Point2F(stub_start_x, -shaft_half),
                              D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(D2D1::Point2F(base_x, -shaft_half));
            sink->AddLine(D2D1::Point2F(base_x, -head_half));
            sink->AddLine(D2D1::Point2F(0.f, 0.f));
            sink->AddLine(D2D1::Point2F(base_x, head_half));
            sink->AddLine(D2D1::Point2F(base_x, shaft_half));
            sink->AddLine(D2D1::Point2F(stub_start_x, shaft_half));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        } else if (preview.mode == core::LineArrowMode::Start) {
            float const base_x = head_length;
            float const stub_end_x = base_x + stub_length;
            sink->BeginFigure(D2D1::Point2F(stub_end_x, -shaft_half),
                              D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(D2D1::Point2F(base_x, -shaft_half));
            sink->AddLine(D2D1::Point2F(base_x, -head_half));
            sink->AddLine(D2D1::Point2F(0.f, 0.f));
            sink->AddLine(D2D1::Point2F(base_x, head_half));
            sink->AddLine(D2D1::Point2F(base_x, shaft_half));
            sink->AddLine(D2D1::Point2F(stub_end_x, shaft_half));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        } else {
            // Both: symmetric double-headed outline centered on cursor (0, 0).
            float const half_shaft = stub_length;
            float const tip_x = half_shaft + head_length;
            sink->BeginFigure(D2D1::Point2F(-tip_x, 0.f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(D2D1::Point2F(-half_shaft, -head_half));
            sink->AddLine(D2D1::Point2F(-half_shaft, -shaft_half));
            sink->AddLine(D2D1::Point2F(half_shaft, -shaft_half));
            sink->AddLine(D2D1::Point2F(half_shaft, -head_half));
            sink->AddLine(D2D1::Point2F(tip_x, 0.f));
            sink->AddLine(D2D1::Point2F(half_shaft, head_half));
            sink->AddLine(D2D1::Point2F(half_shaft, shaft_half));
            sink->AddLine(D2D1::Point2F(-half_shaft, shaft_half));
            sink->AddLine(D2D1::Point2F(-half_shaft, head_half));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        }
        if (FAILED(sink->Close())) {
            return;
        }
        res.arrow_cursor_preview_cache.geometry = std::move(arrow_outline);
        res.arrow_cursor_preview_cache.width_px = clamped_width;
        res.arrow_cursor_preview_cache.mode = preview.mode;
    }

    D2D1_MATRIX_3X2_F old_transform{};
    rt->GetTransform(&old_transform);
    rt->SetTransform(Compose_translation_before(
        old_transform, static_cast<float>(cursor.x), static_cast<float>(cursor.y)));

    res.solid_brush->SetColor(D2D1::ColorF(1.f, 1.f, 1.f));
    rt->DrawGeometry(res.arrow_cursor_preview_cache.geometry.Get(),
                     res.solid_brush.Get(), kArrowCursorWhiteWidthPx, nullptr);

    res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f));
    rt->DrawGeometry(res.arrow_cursor_preview_cache.geometry.Get(),
                     res.solid_brush.Get(), kArrowCursorBlackWidthPx, nullptr);

    rt->SetTransform(old_transform);
}

void Draw_square_cursor_preview(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                core::PointPx cursor, int32_t width_px) {
    float const inner_sz =
        static_cast<float>(std::max<int32_t>(core::StrokeStyle::kMinWidthPx, width_px));
    constexpr float white_w = 3.f;
    constexpr float black_w = 1.f;
    float const half = inner_sz * kHalfPixel;
    float const cx = static_cast<float>(cursor.x);
    float const cy = static_cast<float>(cursor.y);

    D2D1_RECT_F const rf = D2D1::RectF(cx - half, cy - half, cx + half, cy + half);
    res.solid_brush->SetColor(D2D1::ColorF(1.f, 1.f, 1.f));
    rt->DrawRectangle(rf, res.solid_brush.Get(), white_w, res.flat_cap_style.Get());
    res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f));
    rt->DrawRectangle(rf, res.solid_brush.Get(), black_w, res.flat_cap_style.Get());
}

// ---------------------------------------------------------------------------
// Toolbar buttons + tooltip
// ---------------------------------------------------------------------------

void Draw_toolbar(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                  D2DPaintInput const &input) {
    GREENFLAME_PROFILE_FUNCTION();

    if (input.toolbar_buttons.empty()) {
        return;
    }

    auto const group_at = [&](size_t index) noexcept -> uint8_t {
        return index < input.toolbar_button_inline_groups.size()
                   ? input.toolbar_button_inline_groups[index]
                   : core::kNoInlineToolbarGroup;
    };

    // Style 1C: Crisp paper rail behind each contiguous collinear run of inline-group
    // preset buttons. Splitting on direction changes or gaps keeps corner wraps and
    // monitor-seam jumps clean.
    if (!input.toolbar_button_inline_groups.empty()) {
        enum class RunAxis : uint8_t { Unknown, Horizontal, Vertical };
        size_t i = 0;
        while (i < input.toolbar_buttons.size()) {
            uint8_t const group_id = group_at(i);
            IOverlayButton const *const first_btn = input.toolbar_buttons[i];
            if (group_id == core::kNoInlineToolbarGroup || first_btn == nullptr) {
                ++i;
                continue;
            }
            core::RectPx run_bounds = first_btn->Bounds();
            RunAxis axis = RunAxis::Unknown;
            size_t run_end = i;
            while (run_end + 1 < input.toolbar_buttons.size() &&
                   group_at(run_end + 1) == group_id &&
                   input.toolbar_buttons[run_end + 1] != nullptr) {
                core::RectPx const prev = input.toolbar_buttons[run_end]->Bounds();
                core::RectPx const next = input.toolbar_buttons[run_end + 1]->Bounds();
                int32_t const max_h_step = prev.Width() + (prev.Width() / 2);
                int32_t const max_v_step = prev.Height() + (prev.Height() / 2);
                bool const h_adj = prev.top == next.top && prev.bottom == next.bottom &&
                                   std::abs(next.left - prev.left) <= max_h_step;
                bool const v_adj = prev.left == next.left && prev.right == next.right &&
                                   std::abs(next.top - prev.top) <= max_v_step;
                if (h_adj && axis != RunAxis::Vertical) {
                    axis = RunAxis::Horizontal;
                } else if (v_adj && axis != RunAxis::Horizontal) {
                    axis = RunAxis::Vertical;
                } else {
                    break;
                }
                run_bounds = core::RectPx::Union(run_bounds, next);
                ++run_end;
            }

            D2D1_RECT_F const rail_rf = D2D1::RectF(
                static_cast<float>(run_bounds.left) - kInlineGroupRailPadPx,
                static_cast<float>(run_bounds.top) - kInlineGroupRailPadPx,
                static_cast<float>(run_bounds.right) + kInlineGroupRailPadPx,
                static_cast<float>(run_bounds.bottom) + kInlineGroupRailPadPx);
            if (Box_reaches_target(rt, rail_rf.left, rail_rf.top, rail_rf.right,
                                   rail_rf.bottom)) {
                float const radius = std::min(rail_rf.right - rail_rf.left,
                                              rail_rf.bottom - rail_rf.top) *
                                     0.5f;
                D2D1_ROUNDED_RECT const fill_rr =
                    D2D1::RoundedRect(rail_rf, radius, radius);
                res.solid_brush->SetColor(
                    With_alpha(kBrandPaper, kInlineGroupRailAlpha));
                rt->FillRoundedRectangle(fill_rr, res.solid_brush.Get());

                D2D1_RECT_F const stroke_rf = D2D1::RectF(
                    rail_rf.left + kHalfPixel, rail_rf.top + kHalfPixel,
                    rail_rf.right - kHalfPixel, rail_rf.bottom - kHalfPixel);
                float const stroke_radius = std::max(0.f, radius - kHalfPixel);
                res.solid_brush->SetColor(kBrandInk);
                rt->DrawRoundedRectangle(
                    D2D1::RoundedRect(stroke_rf, stroke_radius, stroke_radius),
                    res.solid_brush.Get(), kInlineGroupRailBorderWidthPx);
            }
            i = run_end + 1;
        }
    }

    constexpr ButtonDrawContext btn_ctx{};
    bool has_any_glyph = false;
    for (size_t i = 0; i < input.toolbar_buttons.size(); ++i) {
        IOverlayButton *const btn = input.toolbar_buttons[i];
        if (!btn) {
            continue;
        }
        btn->Draw_d2d_background(rt, res.solid_brush.Get(), btn_ctx);
        if (group_at(i) != core::kNoInlineToolbarGroup && btn->Is_active()) {
            core::RectPx const bounds = btn->Bounds();
            float const cx =
                static_cast<float>(bounds.left + bounds.right) * kHalfPixel;
            float const cy =
                static_cast<float>(bounds.top + bounds.bottom) * kHalfPixel;
            float const r = static_cast<float>(bounds.Width()) * kHalfPixel +
                            kInlineGroupActiveRingOutsetPx;
            res.solid_brush->SetColor(kBrandGreen);
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r),
                            res.solid_brush.Get(), kInlineGroupActiveRingWidthPx);
        }
        if (i < input.toolbar_button_glyphs.size() &&
            input.toolbar_button_glyphs[i] != nullptr) {
            has_any_glyph = true;
        }
    }
    if (has_any_glyph) {
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        for (size_t i = 0; i < input.toolbar_buttons.size(); ++i) {
            IOverlayButton *const btn = input.toolbar_buttons[i];
            ID2D1Bitmap *const glyph = (i < input.toolbar_button_glyphs.size())
                                           ? input.toolbar_button_glyphs[i]
                                           : nullptr;
            if (btn && glyph) {
                btn->Draw_d2d_glyph(rt, res.solid_brush.Get(), glyph, btn_ctx);
            }
        }
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    }

    // Tooltip above/below hovered button.
    if (!input.toolbar_tooltip_text.empty() &&
        input.hovered_toolbar_bounds.has_value() && res.text_dim) {
        float tw = 0.f, th = 0.f;
        if (!Measure_text(res, res.text_dim.Get(), input.toolbar_tooltip_text, tw,
                          th)) {
            return;
        }
        constexpr float tooltip_offset = 6.f;
        constexpr float tooltip_margin = 4.f;
        float const box_w = tw + 2.f * tooltip_margin;
        float const box_h = th + 2.f * tooltip_margin;
        core::RectPx const &anchor = *input.hovered_toolbar_bounds;
        float const anchor_cx =
            (static_cast<float>(anchor.left) + static_cast<float>(anchor.right)) / 2.f;
        float box_l = anchor_cx - box_w / 2.f;
        float box_t = static_cast<float>(anchor.top) - tooltip_offset - box_h;
        if (box_t < 0.f) {
            box_t = static_cast<float>(anchor.bottom) + tooltip_offset;
        }
        if (box_l < 0.f) {
            box_l = 0.f;
        }
        Draw_text_box(rt, res, res.text_dim.Get(), input.toolbar_tooltip_text, box_l,
                      box_t, box_w, box_h, tooltip_margin);
    }
}

// ---------------------------------------------------------------------------
// Unified property pill, single-row swatch strip, and classic font combo box
// ---------------------------------------------------------------------------

void Draw_pill_line_arrow_glyph(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                D2D1_RECT_F const &bounds, bool arrow_start,
                                bool arrow_end, D2D1_COLOR_F color) {
    float const cx = (bounds.left + bounds.right) * kHalfPixel;
    float const cy = (bounds.top + bounds.bottom) * kHalfPixel;
    float const left_x = cx - kPropertyPillLineGlyphHalfLenPx;
    float const right_x = cx + kPropertyPillLineGlyphHalfLenPx;
    res.solid_brush->SetColor(color);
    rt->DrawLine(D2D1::Point2F(left_x, cy), D2D1::Point2F(right_x, cy),
                 res.solid_brush.Get(), kPropertyUiBorderWidthPx,
                 res.round_cap_style.Get());
    if (arrow_start) {
        rt->DrawLine(D2D1::Point2F(left_x, cy),
                     D2D1::Point2F(left_x + kPropertyPillLineGlyphHeadPx,
                                   cy - kPropertyPillLineGlyphHeadPx),
                     res.solid_brush.Get(), kPropertyUiBorderWidthPx,
                     res.round_cap_style.Get());
        rt->DrawLine(D2D1::Point2F(left_x, cy),
                     D2D1::Point2F(left_x + kPropertyPillLineGlyphHeadPx,
                                   cy + kPropertyPillLineGlyphHeadPx),
                     res.solid_brush.Get(), kPropertyUiBorderWidthPx,
                     res.round_cap_style.Get());
    }
    if (arrow_end) {
        rt->DrawLine(D2D1::Point2F(right_x, cy),
                     D2D1::Point2F(right_x - kPropertyPillLineGlyphHeadPx,
                                   cy - kPropertyPillLineGlyphHeadPx),
                     res.solid_brush.Get(), kPropertyUiBorderWidthPx,
                     res.round_cap_style.Get());
        rt->DrawLine(D2D1::Point2F(right_x, cy),
                     D2D1::Point2F(right_x - kPropertyPillLineGlyphHeadPx,
                                   cy + kPropertyPillLineGlyphHeadPx),
                     res.solid_brush.Get(), kPropertyUiBorderWidthPx,
                     res.round_cap_style.Get());
    }
}

void Draw_centered_pill_label(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                              D2D1_RECT_F const &bounds, std::wstring_view text,
                              D2D1_COLOR_F color, bool bold = false,
                              bool italic = false, bool underline = false,
                              bool strikethrough = false) {
    if (text.empty() || !res.dwrite_factory) {
        return;
    }
    if (!bold && !italic && !underline && !strikethrough && res.text_dim) {
        float const width = std::max(1.f, bounds.right - bounds.left);
        float const height = std::max(1.f, bounds.bottom - bounds.top);
        Microsoft::WRL::ComPtr<IDWriteTextLayout> const layout =
            Find_or_create_text_box_layout(res, res.text_dim.Get(), text, width, height,
                                           DWRITE_TEXT_ALIGNMENT_CENTER);
        if (layout != nullptr) {
            res.solid_brush->SetColor(color);
            rt->DrawTextLayout(D2D1::Point2F(bounds.left, bounds.top), layout.Get(),
                               res.solid_brush.Get());
        }
        return;
    }

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt;
    if (FAILED(res.dwrite_factory->CreateTextFormat(
            L"Segoe UI", nullptr,
            bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, kPropertyPillStyledLabelFontSizePx, L"",
            fmt.GetAddressOf())) ||
        !fmt) {
        return;
    }
    (void)fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    (void)fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    (void)fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(res.dwrite_factory->CreateTextLayout(
            text.data(), static_cast<UINT32>(text.size()), fmt.Get(),
            std::max(1.f, bounds.right - bounds.left),
            std::max(1.f, bounds.bottom - bounds.top), layout.GetAddressOf())) ||
        !layout) {
        return;
    }
    DWRITE_TEXT_RANGE const full_range{0u, static_cast<UINT32>(text.size())};
    if (underline) {
        (void)layout->SetUnderline(TRUE, full_range);
    }
    if (strikethrough) {
        (void)layout->SetStrikethrough(TRUE, full_range);
    }
    res.solid_brush->SetColor(color);
    rt->DrawTextLayout(D2D1::Point2F(bounds.left, bounds.top), layout.Get(),
                       res.solid_brush.Get());
}

[[nodiscard]] D2DOverlayResources::FontDropdownPreviewEntry const *
Find_or_create_font_dropdown_preview(D2DOverlayResources &res, std::wstring_view family,
                                     float max_width) {
    if (!res.dwrite_factory || family.empty() || max_width <= 0.f) {
        return nullptr;
    }

    size_t lru_index = 0;
    uint64_t lru_used = std::numeric_limits<uint64_t>::max();
    for (size_t i = 0; i < res.font_dropdown_previews.size(); ++i) {
        auto &entry = res.font_dropdown_previews[i];
        if (entry.layout && entry.family == family &&
            Float_equal(entry.max_width, max_width)) {
            entry.last_used = ++res.font_dropdown_preview_use_counter;
            return &entry;
        }
        if (entry.last_used < lru_used) {
            lru_used = entry.last_used;
            lru_index = i;
        }
    }

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt = Create_text_format(
        res.dwrite_factory.Get(), family, kFontDropdownPreviewPointSize);
    if (!fmt) {
        fmt = Create_text_format(res.dwrite_factory.Get(), L"Segoe UI",
                                 kFontDropdownPreviewPointSize);
    }
    if (!fmt) {
        return nullptr;
    }
    (void)fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    (void)fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    (void)fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(res.dwrite_factory->CreateEllipsisTrimmingSign(
            fmt.Get(), ellipsis.GetAddressOf())) &&
        ellipsis) {
        DWRITE_TRIMMING const trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        (void)fmt->SetTrimming(&trimming, ellipsis.Get());
    }

    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(res.dwrite_factory->CreateTextLayout(
            family.data(), static_cast<UINT32>(family.size()), fmt.Get(), max_width,
            static_cast<float>(core::kFontDropdownRowHeightPx),
            layout.GetAddressOf())) ||
        !layout) {
        return nullptr;
    }

    auto &slot = res.font_dropdown_previews[lru_index];
    slot.family.assign(family);
    slot.layout = std::move(layout);
    slot.max_width = max_width;
    slot.text_height = static_cast<float>(core::kFontDropdownRowHeightPx);
    slot.last_used = ++res.font_dropdown_preview_use_counter;
    return &slot;
}

void Draw_property_pill(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                        D2DPaintInput const &input) {
    if (input.property_pill == nullptr || !input.property_pill->visible) {
        return;
    }
    core::PillLayout const &pill = *input.property_pill;
    D2D1_RECT_F const rf = Rect(pill.bounds);
    if (!Box_reaches_target(rt, rf.left - kPropertyUiCullMarginPx,
                            rf.top - kPropertyUiCullMarginPx,
                            rf.right + kPropertyUiCullMarginPx,
                            rf.bottom + kPropertyUiCullBottomMarginPx)) {
        return;
    }

    // Soft drop shadow.
    D2D1_RECT_F const shadow_rf =
        D2D1::RectF(rf.left, rf.top + kPropertyUiShadowOffsetYPx, rf.right,
                    rf.bottom + kPropertyUiShadowOffsetYPx);
    res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f, kPropertyUiShadowAlpha));
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(shadow_rf, kPropertyPillRadiusPx, kPropertyPillRadiusPx),
        res.solid_brush.Get());

    // Paper capsule + crisp Ink border.
    res.solid_brush->SetColor(kBrandPaper);
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(rf, kPropertyPillRadiusPx, kPropertyPillRadiusPx),
        res.solid_brush.Get());

    D2D1_RECT_F const border_rf =
        D2D1::RectF(rf.left + kHalfPixel, rf.top + kHalfPixel, rf.right - kHalfPixel,
                    rf.bottom - kHalfPixel);
    res.solid_brush->SetColor(kBrandInk);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(border_rf,
                                               kPropertyPillRadiusPx - kHalfPixel,
                                               kPropertyPillRadiusPx - kHalfPixel),
                             res.solid_brush.Get(), kPropertyUiBorderWidthPx);

    bool const swatch_open =
        input.swatch_strip != nullptr && input.swatch_strip->visible;

    for (size_t i = 0; i < pill.items.size(); ++i) {
        core::PillControlItem const &item = pill.items[i];
        bool const hovered = input.property_pill_hovered_item.has_value() &&
                             *input.property_pill_hovered_item == i;

        if (item.divider_before) {
            float const dx = static_cast<float>(item.divider_x) + kHalfPixel;
            res.solid_brush->SetColor(kBrandRule);
            rt->DrawLine(D2D1::Point2F(dx, rf.top + kPropertyUiDividerInsetPx),
                         D2D1::Point2F(dx, rf.bottom - kPropertyUiDividerInsetPx),
                         res.solid_brush.Get(), kPropertyUiDividerWidthPx);
        }

        D2D1_RECT_F const item_rf = Rect(item.bounds);
        float const item_cx = (item_rf.left + item_rf.right) * kHalfPixel;
        float const item_cy = (item_rf.top + item_rf.bottom) * kHalfPixel;

        switch (item.kind) {
        case core::PillControlKind::ColorSwatch: {
            float const dot_r = kPropertyPillColorDotRadiusPx +
                                (hovered ? kPropertyPillColorDotHoverOutsetPx : 0.f);
            D2D1_ELLIPSE const dot =
                D2D1::Ellipse(D2D1::Point2F(item_cx, item_cy), dot_r, dot_r);
            res.solid_brush->SetColor(Colorref_to_d2d(item.color));
            rt->FillEllipse(dot, res.solid_brush.Get());
            res.solid_brush->SetColor(kBrandInk);
            rt->DrawEllipse(dot, res.solid_brush.Get(), 1.f);
            if (hovered || swatch_open) {
                float const ring_r = dot_r + 2.f;
                res.solid_brush->SetColor(kBrandGreen);
                rt->DrawEllipse(
                    D2D1::Ellipse(D2D1::Point2F(item_cx, item_cy), ring_r, ring_r),
                    res.solid_brush.Get(), kPropertyPillActiveRingWidthPx);
            }
            break;
        }
        case core::PillControlKind::FontCombo: {
            D2D1_ROUNDED_RECT const box_rr = D2D1::RoundedRect(
                item_rf, kPropertyPillComboRadiusPx, kPropertyPillComboRadiusPx);
            res.solid_brush->SetColor((hovered || item.active) ? kBrandCallout
                                                               : kBrandPaper);
            rt->FillRoundedRectangle(box_rr, res.solid_brush.Get());
            res.solid_brush->SetColor(item.active ? kBrandGreen : kBrandRule);
            rt->DrawRoundedRectangle(box_rr, res.solid_brush.Get(),
                                     item.active ? kPropertyUiBorderWidthPx : 1.f);

            // Font name or live filter text, left-aligned and ellipsized.
            float const text_left = item_rf.left + kPropertyPillTextInsetPx;
            float const text_right = item_rf.right - kPropertyPillChevronRightPadPx -
                                     kPropertyPillChevronHalfW * 2.f;
            float const text_w = std::max(1.f, text_right - text_left);
            if (res.text_dim && !item.label.empty()) {
                Microsoft::WRL::ComPtr<IDWriteTextLayout> const layout =
                    Find_or_create_text_box_layout(res, res.text_dim.Get(), item.label,
                                                   text_w, item_rf.bottom - item_rf.top,
                                                   DWRITE_TEXT_ALIGNMENT_LEADING);
                if (layout != nullptr) {
                    rt->PushAxisAlignedClip(
                        D2D1::RectF(text_left, item_rf.top, text_right, item_rf.bottom),
                        D2D1_ANTIALIAS_MODE_ALIASED);
                    res.solid_brush->SetColor(kBrandInk);
                    rt->DrawTextLayout(D2D1::Point2F(text_left, item_rf.top),
                                       layout.Get(), res.solid_brush.Get());
                    rt->PopAxisAlignedClip();
                }
            }

            // Crisp chevron on the right side of the combo box.
            float const chev_x = item_rf.right - kPropertyPillChevronRightPadPx;
            float const chev_dir = item.active ? -1.f : 1.f;
            res.solid_brush->SetColor(kBrandInkSoft);
            rt->DrawLine(
                D2D1::Point2F(chev_x - kPropertyPillChevronHalfW,
                              item_cy - chev_dir * kPropertyPillChevronHalfH),
                D2D1::Point2F(chev_x, item_cy + chev_dir * kPropertyPillChevronHalfH),
                res.solid_brush.Get(), kPropertyUiBorderWidthPx,
                res.round_cap_style.Get());
            rt->DrawLine(
                D2D1::Point2F(chev_x, item_cy + chev_dir * kPropertyPillChevronHalfH),
                D2D1::Point2F(chev_x + kPropertyPillChevronHalfW,
                              item_cy - chev_dir * kPropertyPillChevronHalfH),
                res.solid_brush.Get(), kPropertyUiBorderWidthPx,
                res.round_cap_style.Get());
            break;
        }
        case core::PillControlKind::SizeValue: {
            Draw_centered_pill_label(rt, res, item_rf, item.label, kBrandInk);
            break;
        }
        case core::PillControlKind::SizeDecrement:
        case core::PillControlKind::SizeIncrement: {
            if (hovered) {
                res.solid_brush->SetColor(kBrandCallout);
                rt->FillRoundedRectangle(
                    D2D1::RoundedRect(item_rf, kPropertyPillControlRadiusPx,
                                      kPropertyPillControlRadiusPx),
                    res.solid_brush.Get());
            }
            Draw_centered_pill_label(rt, res, item_rf, item.label,
                                     hovered ? kBrandInk : kBrandInkSoft);
            break;
        }
        case core::PillControlKind::LineArrowNone:
        case core::PillControlKind::LineArrowEnd:
        case core::PillControlKind::LineArrowStart:
        case core::PillControlKind::LineArrowBoth: {
            if (item.active || hovered) {
                res.solid_brush->SetColor(item.active ? kBrandInk : kBrandCallout);
                rt->FillRoundedRectangle(
                    D2D1::RoundedRect(item_rf, kPropertyPillControlRadiusPx,
                                      kPropertyPillControlRadiusPx),
                    res.solid_brush.Get());
                if (item.active) {
                    res.solid_brush->SetColor(kBrandGreen);
                    rt->DrawRoundedRectangle(
                        D2D1::RoundedRect(item_rf, kPropertyPillControlRadiusPx,
                                          kPropertyPillControlRadiusPx),
                        res.solid_brush.Get(), kPropertyUiBorderWidthPx);
                }
            }
            bool const arrow_start =
                item.kind == core::PillControlKind::LineArrowStart ||
                item.kind == core::PillControlKind::LineArrowBoth;
            bool const arrow_end = item.kind == core::PillControlKind::LineArrowEnd ||
                                   item.kind == core::PillControlKind::LineArrowBoth;
            Draw_pill_line_arrow_glyph(rt, res, item_rf, arrow_start, arrow_end,
                                       item.active ? kBrandPaper : kBrandInk);
            break;
        }
        case core::PillControlKind::ShapeOutlined:
        case core::PillControlKind::ShapeFilled:
        case core::PillControlKind::HighlighterOpacity:
        case core::PillControlKind::ObfuscateBlur:
        case core::PillControlKind::ObfuscatePixelate:
        case core::PillControlKind::TextBold:
        case core::PillControlKind::TextItalic:
        case core::PillControlKind::TextUnderline:
        case core::PillControlKind::TextStrikethrough: {
            if (item.active || hovered) {
                res.solid_brush->SetColor(item.active ? kBrandInk : kBrandCallout);
                rt->FillRoundedRectangle(
                    D2D1::RoundedRect(item_rf, kPropertyPillControlRadiusPx,
                                      kPropertyPillControlRadiusPx),
                    res.solid_brush.Get());
                if (item.active) {
                    res.solid_brush->SetColor(kBrandGreen);
                    rt->DrawRoundedRectangle(
                        D2D1::RoundedRect(item_rf, kPropertyPillControlRadiusPx,
                                          kPropertyPillControlRadiusPx),
                        res.solid_brush.Get(), kPropertyUiBorderWidthPx);
                }
            }
            Draw_centered_pill_label(
                rt, res, item_rf, item.label, item.active ? kBrandPaper : kBrandInk,
                /*bold=*/item.kind == core::PillControlKind::TextBold,
                /*italic=*/item.kind == core::PillControlKind::TextItalic,
                /*underline=*/item.kind == core::PillControlKind::TextUnderline,
                /*strikethrough=*/item.kind ==
                    core::PillControlKind::TextStrikethrough);
            break;
        }
        }
    }
}

void Draw_swatch_strip(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                       D2DPaintInput const &input) {
    if (input.swatch_strip == nullptr || !input.swatch_strip->visible) {
        return;
    }
    core::SwatchStripLayout const &strip = *input.swatch_strip;
    D2D1_RECT_F const rf = Rect(strip.bounds);
    if (!Box_reaches_target(rt, rf.left - kPropertyUiCullMarginPx,
                            rf.top - kPropertyUiCullMarginPx,
                            rf.right + kPropertyUiCullMarginPx,
                            rf.bottom + kPropertyUiCullBottomMarginPx)) {
        return;
    }

    // Soft shadow.
    D2D1_RECT_F const shadow_rf =
        D2D1::RectF(rf.left, rf.top + kPropertyUiShadowOffsetYPx, rf.right,
                    rf.bottom + kPropertyUiShadowOffsetYPx);
    res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f, kPropertyUiShadowAlpha));
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(shadow_rf, kSwatchStripRadiusPx, kSwatchStripRadiusPx),
        res.solid_brush.Get());

    // Paper capsule + crisp Ink border.
    res.solid_brush->SetColor(kBrandPaper);
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(rf, kSwatchStripRadiusPx, kSwatchStripRadiusPx),
        res.solid_brush.Get());

    D2D1_RECT_F const border_rf =
        D2D1::RectF(rf.left + kHalfPixel, rf.top + kHalfPixel, rf.right - kHalfPixel,
                    rf.bottom - kHalfPixel);
    res.solid_brush->SetColor(kBrandInk);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(border_rf,
                                               kSwatchStripRadiusPx - kHalfPixel,
                                               kSwatchStripRadiusPx - kHalfPixel),
                             res.solid_brush.Get(), kPropertyUiBorderWidthPx);

    for (size_t i = 0; i < strip.items.size(); ++i) {
        core::SwatchStripItem const &item = strip.items[i];
        bool const hovered = input.swatch_strip_hovered_item.has_value() &&
                             *input.swatch_strip_hovered_item == i;

        if (item.divider_before) {
            float const dx = static_cast<float>(item.divider_x) + kHalfPixel;
            res.solid_brush->SetColor(kBrandRule);
            rt->DrawLine(D2D1::Point2F(dx, rf.top + kPropertyUiDividerInsetPx),
                         D2D1::Point2F(dx, rf.bottom - kPropertyUiDividerInsetPx),
                         res.solid_brush.Get(), kPropertyUiDividerWidthPx);
        }

        D2D1_RECT_F const item_rf = Rect(item.bounds);
        float const cx = (item_rf.left + item_rf.right) * kHalfPixel;
        float const cy = (item_rf.top + item_rf.bottom) * kHalfPixel;

        switch (item.kind) {
        case core::SwatchStripItemKind::PresetColor:
        case core::SwatchStripItemKind::CustomColor: {
            float const r = hovered ? kSwatchDotHoverRadiusPx : kSwatchDotRadiusPx;
            D2D1_ELLIPSE const dot = D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r);
            res.solid_brush->SetColor(Colorref_to_d2d(item.color));
            rt->FillEllipse(dot, res.solid_brush.Get());
            res.solid_brush->SetColor(kBrandInk);
            rt->DrawEllipse(dot, res.solid_brush.Get(), 1.f);
            if (item.selected || hovered) {
                float const ring_r = r + 2.f;
                res.solid_brush->SetColor(item.selected ? kBrandGreen : kBrandInk);
                rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), ring_r, ring_r),
                                res.solid_brush.Get(), kPropertyPillActiveRingWidthPx);
            }
            break;
        }
        case core::SwatchStripItemKind::ColorPicker: {
            if (hovered) {
                res.solid_brush->SetColor(kBrandCallout);
                rt->FillRoundedRectangle(
                    D2D1::RoundedRect(item_rf, kPropertyPillControlRadiusPx,
                                      kPropertyPillControlRadiusPx),
                    res.solid_brush.Get());
            }
            D2D1_ELLIPSE const spectrum = D2D1::Ellipse(
                D2D1::Point2F(cx, cy), kSwatchPickerRadiusPx, kSwatchPickerRadiusPx);
            if (res.hue_spectrum_brush) {
                res.hue_spectrum_brush->SetStartPoint(
                    D2D1::Point2F(cx - kSwatchPickerRadiusPx, cy));
                res.hue_spectrum_brush->SetEndPoint(
                    D2D1::Point2F(cx + kSwatchPickerRadiusPx, cy));
                rt->FillEllipse(spectrum, res.hue_spectrum_brush.Get());
            }
            res.solid_brush->SetColor(hovered ? kBrandGreen : kBrandInk);
            rt->DrawEllipse(spectrum, res.solid_brush.Get(),
                            hovered ? kPropertyUiBorderWidthPx : 1.f);
            break;
        }
        case core::SwatchStripItemKind::Eyedropper: {
            if (hovered) {
                res.solid_brush->SetColor(kBrandCallout);
                rt->FillRoundedRectangle(
                    D2D1::RoundedRect(item_rf, kPropertyPillControlRadiusPx,
                                      kPropertyPillControlRadiusPx),
                    res.solid_brush.Get());
            }
            Draw_eyedropper_glyph(rt, res.solid_brush.Get(), D2D1::Point2F(cx, cy),
                                  kSwatchEyedropperGlyphSizePx, kBrandInk);
            break;
        }
        }
    }
}

void Draw_font_dropdown(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                        D2DPaintInput const &input) {
    if (input.font_dropdown == nullptr || !input.font_dropdown->visible) {
        return;
    }
    core::FontDropdownLayout const &dd = *input.font_dropdown;
    D2D1_RECT_F const rf = Rect(dd.bounds);
    if (!Box_reaches_target(rt, rf.left - kPropertyUiCullMarginPx,
                            rf.top - kPropertyUiCullMarginPx,
                            rf.right + kPropertyUiCullMarginPx,
                            rf.bottom + kPropertyUiCullBottomMarginPx)) {
        return;
    }

    // Soft drop shadow.
    D2D1_RECT_F const shadow_rf =
        D2D1::RectF(rf.left, rf.top + kPropertyUiShadowOffsetYPx, rf.right,
                    rf.bottom + kPropertyUiShadowOffsetYPx);
    res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f, kPropertyUiShadowAlpha));
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(shadow_rf, kFontDropdownRadiusPx, kFontDropdownRadiusPx),
        res.solid_brush.Get());

    // Paper card + Ink border.
    res.solid_brush->SetColor(kBrandPaper);
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(rf, kFontDropdownRadiusPx, kFontDropdownRadiusPx),
        res.solid_brush.Get());
    D2D1_RECT_F const border_rf =
        D2D1::RectF(rf.left + kHalfPixel, rf.top + kHalfPixel, rf.right - kHalfPixel,
                    rf.bottom - kHalfPixel);
    res.solid_brush->SetColor(kBrandInk);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(border_rf,
                                               kFontDropdownRadiusPx - kHalfPixel,
                                               kFontDropdownRadiusPx - kHalfPixel),
                             res.solid_brush.Get(), kPropertyUiBorderWidthPx);

    if (dd.rows.empty()) {
        Draw_centered_pill_label(rt, res, rf, L"No matching fonts", kBrandInkSoft);
        return;
    }

    for (core::FontDropdownRowView const &row : dd.rows) {
        if (row.divider_before) {
            float const dy = static_cast<float>(row.divider_y) + kHalfPixel;
            res.solid_brush->SetColor(kBrandRule);
            rt->DrawLine(D2D1::Point2F(rf.left + kFontDropdownTextPadPx, dy),
                         D2D1::Point2F(rf.right - kFontDropdownTextPadPx, dy),
                         res.solid_brush.Get(), kPropertyUiDividerWidthPx);
        }

        D2D1_RECT_F const row_rf = Rect(row.bounds);
        if (row.highlighted || row.active) {
            res.solid_brush->SetColor(row.highlighted ? kBrandInk : kBrandCallout);
            rt->FillRoundedRectangle(D2D1::RoundedRect(row_rf, kFontDropdownRowRadiusPx,
                                                       kFontDropdownRowRadiusPx),
                                     res.solid_brush.Get());
        }

        float const text_left = row_rf.left + kFontDropdownTextPadPx;
        float const text_max_w =
            std::max(1.f, (row_rf.right - row_rf.left) - kFontDropdownTextPadPx -
                              kFontDropdownCheckReservePx);
        if (auto const *const preview =
                Find_or_create_font_dropdown_preview(res, row.family, text_max_w);
            preview != nullptr && preview->layout) {
            rt->PushAxisAlignedClip(row_rf, D2D1_ANTIALIAS_MODE_ALIASED);
            res.solid_brush->SetColor(row.highlighted ? kBrandPaper : kBrandInk);
            rt->DrawTextLayout(D2D1::Point2F(text_left, row_rf.top),
                               preview->layout.Get(), res.solid_brush.Get());
            rt->PopAxisAlignedClip();
        }

        if (row.active) {
            float const cx = row_rf.right - (kFontDropdownCheckReservePx * kHalfPixel);
            float const cy = (row_rf.top + row_rf.bottom) * kHalfPixel;
            res.solid_brush->SetColor(kBrandGreen);
            rt->DrawLine(
                D2D1::Point2F(cx - kFontDropdownCheckLeftOffsetPx, cy),
                D2D1::Point2F(cx - 1.f, cy + kFontDropdownCheckVerticalOffsetPx),
                res.solid_brush.Get(), 2.f, res.round_cap_style.Get());
            rt->DrawLine(
                D2D1::Point2F(cx - 1.f, cy + kFontDropdownCheckVerticalOffsetPx),
                D2D1::Point2F(cx + kFontDropdownCheckRightOffsetPx,
                              cy - kFontDropdownCheckVerticalOffsetPx),
                res.solid_brush.Get(), 2.f, res.round_cap_style.Get());
        }
    }

    if (!dd.scrollbar_track.Is_empty() && !dd.scrollbar_thumb.Is_empty()) {
        res.solid_brush->SetColor(kBrandCallout);
        rt->FillRoundedRectangle(D2D1::RoundedRect(Rect(dd.scrollbar_track),
                                                   kFontDropdownScrollbarRadiusPx,
                                                   kFontDropdownScrollbarRadiusPx),
                                 res.solid_brush.Get());
        res.solid_brush->SetColor(kBrandInkSoft);
        rt->FillRoundedRectangle(D2D1::RoundedRect(Rect(dd.scrollbar_thumb),
                                                   kFontDropdownScrollbarRadiusPx,
                                                   kFontDropdownScrollbarRadiusPx),
                                 res.solid_brush.Get());
    }
}

// ---------------------------------------------------------------------------
// Color-only radial wheel (Right-Click / Tab)
// ---------------------------------------------------------------------------

void Draw_selection_wheel(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                          D2DPaintInput const &input) {
    GREENFLAME_PROFILE_FUNCTION();

    size_t const segment_count = input.selection_wheel_colors.size();
    if (!input.show_selection_wheel || segment_count == 0 || !res.factory) {
        return;
    }

    float const cx = static_cast<float>(input.selection_wheel_center_px.x);
    float const cy = static_cast<float>(input.selection_wheel_center_px.y);
    float const custom_tabs_reach =
        input.selection_wheel_has_custom_tabs
            ? (core::kCustomWheelTabGapPx + core::kCustomWheelTabThicknessPx +
               core::kCustomWheelTabHoverOuterInflationPx)
            : 0.f;
    float const max_wheel_r =
        static_cast<float>(core::kSelectionWheelOuterDiameterPx) / 2.f +
        core::kSelectionWheelHoverOuterInflationPx + custom_tabs_reach +
        kWheelDirtyExtraMarginPx;
    if (!Box_reaches_target(rt, cx - max_wheel_r, cy - max_wheel_r, cx + max_wheel_r,
                            cy + max_wheel_r)) {
        return;
    }

    auto const arc_pt_origin = [](float r, float angle_deg) -> D2D1_POINT_2F {
        float const rad =
            static_cast<float>(static_cast<double>(angle_deg) * kDegreesToRadians);
        return D2D1::Point2F(r * std::cosf(rad), r * std::sinf(rad));
    };

    auto const build_arc_wedge_path =
        [&](float center_angle_degrees, float wedge_half_slot_deg,
            float segment_outer_r, float segment_inner_r,
            float half_gap_px) -> Microsoft::WRL::ComPtr<ID2D1PathGeometry> {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
        if (segment_outer_r <= segment_inner_r || segment_inner_r <= 0.0f) {
            return path;
        }
        float const outer_gap_deg =
            core::Selection_wheel_gap_half_angle_degrees(segment_outer_r, half_gap_px);
        float const inner_gap_deg =
            core::Selection_wheel_gap_half_angle_degrees(segment_inner_r, half_gap_px);
        float const b_before = center_angle_degrees - wedge_half_slot_deg;
        float const b_after = center_angle_degrees + wedge_half_slot_deg;
        float const outer_sa = b_before + outer_gap_deg;
        float const outer_ea = b_after - outer_gap_deg;
        float const inner_sa = b_before + inner_gap_deg;
        float const inner_ea = b_after - inner_gap_deg;

        float const outer_sweep = outer_ea - outer_sa;
        float const inner_sweep = inner_ea - inner_sa;
        if (outer_sweep <= 0.0f || inner_sweep <= 0.0f) {
            return path;
        }

        D2D1_POINT_2F const outer_start = arc_pt_origin(segment_outer_r, outer_sa);
        D2D1_POINT_2F const outer_end = arc_pt_origin(segment_outer_r, outer_ea);
        D2D1_POINT_2F const inner_end = arc_pt_origin(segment_inner_r, inner_ea);
        D2D1_POINT_2F const inner_start = arc_pt_origin(segment_inner_r, inner_sa);

        D2D1_ARC_SIZE const outer_arc_sz = (outer_sweep >= kWheelAngleHalfCircleDeg)
                                               ? D2D1_ARC_SIZE_LARGE
                                               : D2D1_ARC_SIZE_SMALL;
        D2D1_ARC_SIZE const inner_arc_sz = (inner_sweep >= kWheelAngleHalfCircleDeg)
                                               ? D2D1_ARC_SIZE_LARGE
                                               : D2D1_ARC_SIZE_SMALL;

        if (FAILED(res.factory->CreatePathGeometry(path.GetAddressOf()))) {
            return {};
        }
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(path->Open(sink.GetAddressOf()))) {
            return {};
        }
        sink->BeginFigure(outer_start, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddArc(
            D2D1::ArcSegment(outer_end, D2D1::SizeF(segment_outer_r, segment_outer_r),
                             0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, outer_arc_sz));
        sink->AddLine(inner_end);
        sink->AddArc(D2D1::ArcSegment(
            inner_start, D2D1::SizeF(segment_inner_r, segment_inner_r), 0.f,
            D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, inner_arc_sz));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        (void)sink->Close();
        return path;
    };

    auto const build_segment_band =
        [&](ID2D1Geometry *outer_geo,
            ID2D1Geometry *inner_geo) -> Microsoft::WRL::ComPtr<ID2D1GeometryGroup> {
        if (outer_geo == nullptr || inner_geo == nullptr) {
            return {};
        }
        std::array<ID2D1Geometry *, 2> geos = {{outer_geo, inner_geo}};
        Microsoft::WRL::ComPtr<ID2D1GeometryGroup> group;
        if (FAILED(res.factory->CreateGeometryGroup(
                D2D1_FILL_MODE_ALTERNATE, geos.data(), static_cast<UINT32>(geos.size()),
                group.GetAddressOf()))) {
            return {};
        }
        return group;
    };

    D2DOverlayResources::SelectionWheelCache &cache = res.selection_wheel_cache;
    bool const cache_match =
        cache.segments_valid && cache.segment_count == segment_count &&
        cache.selected_segment == input.selection_wheel_selected_segment &&
        cache.hovered_segment == input.selection_wheel_hovered_segment;
    if (!cache_match) {
        float const half_slot_deg =
            kWheelAngleHalfCircleDeg / static_cast<float>(segment_count);
        auto const build_segment_path =
            [&](core::SelectionWheelSegmentGeometry const &geo, float segment_outer_r,
                float segment_inner_r,
                float half_gap_px = core::kSelectionWheelSegmentGapPx /
                                    2.0f) -> Microsoft::WRL::ComPtr<ID2D1PathGeometry> {
            return build_arc_wedge_path(geo.center_angle_degrees, half_slot_deg,
                                        segment_outer_r, segment_inner_r, half_gap_px);
        };

        cache.segments.clear();
        cache.segments.reserve(segment_count);
        for (size_t seg = 0; seg < segment_count; ++seg) {
            core::SelectionWheelSegmentGeometry const geo =
                core::Get_selection_wheel_segment_geometry(seg, segment_count);
            core::SelectionWheelSegmentVisualMetrics const metrics =
                core::Get_selection_wheel_segment_visual_metrics(
                    seg, input.selection_wheel_selected_segment,
                    input.selection_wheel_hovered_segment);
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> path = build_segment_path(
                geo, metrics.outer_radius_px, metrics.inner_radius_px);
            if (!path) {
                continue;
            }
            float const gray_inner_outer_r =
                metrics.outer_radius_px - core::kSelectionWheelRingOuterBorderWidthPx;
            float const gray_inner_inner_r =
                metrics.inner_radius_px + core::kSelectionWheelRingOuterBorderWidthPx;
            float const gray_half_gap_px = core::kSelectionWheelSegmentGapPx / 2.0f +
                                           core::kSelectionWheelRingOuterBorderWidthPx;
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> gray_inner_path;
            if (gray_inner_outer_r > gray_inner_inner_r) {
                gray_inner_path = build_segment_path(
                    geo, gray_inner_outer_r, gray_inner_inner_r, gray_half_gap_px);
            }
            float const black_inner_outer_r =
                gray_inner_outer_r - core::kSelectionWheelRingInnerBorderWidthPx;
            float const black_inner_inner_r =
                gray_inner_inner_r + core::kSelectionWheelRingInnerBorderWidthPx;
            float const black_half_gap_px =
                gray_half_gap_px + core::kSelectionWheelRingInnerBorderWidthPx;
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> black_inner_path;
            if (black_inner_outer_r > black_inner_inner_r) {
                black_inner_path = build_segment_path(
                    geo, black_inner_outer_r, black_inner_inner_r, black_half_gap_px);
            }

            D2DOverlayResources::SelectionWheelCache::CachedSegment entry{};
            entry.seg = seg;
            if (black_inner_path) {
                entry.fill_geometry = black_inner_path;
            } else if (gray_inner_path) {
                entry.fill_geometry = gray_inner_path;
            } else {
                entry.fill_geometry = path;
            }
            if (gray_inner_path) {
                entry.gray_band = build_segment_band(path.Get(), gray_inner_path.Get());
            }
            if (gray_inner_path && black_inner_path) {
                entry.black_band =
                    build_segment_band(gray_inner_path.Get(), black_inner_path.Get());
            }
            cache.segments.push_back(std::move(entry));
        }
        cache.segment_count = segment_count;
        cache.selected_segment = input.selection_wheel_selected_segment;
        cache.hovered_segment = input.selection_wheel_hovered_segment;
        cache.segments_valid = true;
    }

    D2D1_MATRIX_3X2_F old_transform{};
    rt->GetTransform(&old_transform);
    rt->SetTransform(Compose_translation_before(old_transform, cx, cy));

    for (auto const &cached_seg : cache.segments) {
        size_t const seg = cached_seg.seg;
        ID2D1Geometry *const fill_geometry = cached_seg.fill_geometry.Get();
        if (fill_geometry == nullptr || seg >= segment_count) {
            continue;
        }
        res.solid_brush->SetColor(Colorref_to_d2d(input.selection_wheel_colors[seg]));
        rt->FillGeometry(fill_geometry, res.solid_brush.Get());
        if (cached_seg.gray_band) {
            res.solid_brush->SetColor(
                Colorref_to_d2d(core::kSelectionWheelRingOuterBorderColor, 1.0f));
            rt->FillGeometry(cached_seg.gray_band.Get(), res.solid_brush.Get());
        }
        if (cached_seg.black_band) {
            res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f));
            rt->FillGeometry(cached_seg.black_band.Get(), res.solid_brush.Get());
        }
    }

    if (input.selection_wheel_has_custom_tabs) {
        constexpr std::array<core::CustomWheelActionTab, 2> custom_tabs = {
            {core::CustomWheelActionTab::ColorPicker,
             core::CustomWheelActionTab::Eyedropper}};
        for (core::CustomWheelActionTab const tab : custom_tabs) {
            core::CustomWheelTabVisualMetrics const metrics =
                core::Get_custom_wheel_tab_visual_metrics(
                    tab, input.selection_wheel_selected_segment,
                    input.selection_wheel_hovered_segment,
                    input.custom_wheel_hovered_tab);
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> outer_path = build_arc_wedge_path(
                metrics.center_angle_degrees, metrics.half_slot_degrees,
                metrics.outer_radius_px, metrics.inner_radius_px,
                core::kCustomWheelTabHalfGapPx);
            if (!outer_path) {
                continue;
            }
            float const gray_outer_r =
                metrics.outer_radius_px - core::kSelectionWheelRingOuterBorderWidthPx;
            float const gray_inner_r =
                metrics.inner_radius_px + core::kSelectionWheelRingOuterBorderWidthPx;
            float const gray_half_gap = core::kCustomWheelTabHalfGapPx +
                                        core::kSelectionWheelRingOuterBorderWidthPx;
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> gray_inner_path =
                build_arc_wedge_path(metrics.center_angle_degrees,
                                     metrics.half_slot_degrees, gray_outer_r,
                                     gray_inner_r, gray_half_gap);

            float const black_outer_r =
                gray_outer_r - core::kSelectionWheelRingInnerBorderWidthPx;
            float const black_inner_r =
                gray_inner_r + core::kSelectionWheelRingInnerBorderWidthPx;
            float const black_half_gap =
                gray_half_gap + core::kSelectionWheelRingInnerBorderWidthPx;
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> fill_path = build_arc_wedge_path(
                metrics.center_angle_degrees, metrics.half_slot_degrees, black_outer_r,
                black_inner_r, black_half_gap);

            ID2D1Geometry *const effective_fill =
                fill_path
                    ? fill_path.Get()
                    : (gray_inner_path ? gray_inner_path.Get() : outer_path.Get());
            float const mid_r = (black_outer_r + black_inner_r) / 2.f;

            if (tab == core::CustomWheelActionTab::ColorPicker) {
                if (res.hue_spectrum_brush) {
                    float const fill_gap_deg =
                        core::Selection_wheel_gap_half_angle_degrees(mid_r,
                                                                     black_half_gap);
                    float const half_span =
                        std::max(1.0f, metrics.half_slot_degrees - fill_gap_deg);
                    D2D1_POINT_2F const start_pt =
                        arc_pt_origin(mid_r, metrics.center_angle_degrees + half_span);
                    D2D1_POINT_2F const end_pt =
                        arc_pt_origin(mid_r, metrics.center_angle_degrees - half_span);
                    res.hue_spectrum_brush->SetStartPoint(start_pt);
                    res.hue_spectrum_brush->SetEndPoint(end_pt);
                    rt->FillGeometry(effective_fill, res.hue_spectrum_brush.Get());
                }
            } else {
                res.solid_brush->SetColor(metrics.is_hovered ? kBrandCallout
                                                             : kBrandPaper);
                rt->FillGeometry(effective_fill, res.solid_brush.Get());
                D2D1_POINT_2F const glyph_center =
                    arc_pt_origin(mid_r, metrics.center_angle_degrees);
                Draw_eyedropper_glyph(rt, res.solid_brush.Get(), glyph_center,
                                      kWheelCustomTabEyedropperGlyphSizePx, kBrandInk);
            }

            if (gray_inner_path) {
                Microsoft::WRL::ComPtr<ID2D1GeometryGroup> gray_band =
                    build_segment_band(outer_path.Get(), gray_inner_path.Get());
                if (gray_band) {
                    res.solid_brush->SetColor(Colorref_to_d2d(
                        core::kSelectionWheelRingOuterBorderColor, 1.0f));
                    rt->FillGeometry(gray_band.Get(), res.solid_brush.Get());
                }
            }
            if (gray_inner_path && fill_path) {
                Microsoft::WRL::ComPtr<ID2D1GeometryGroup> black_band =
                    build_segment_band(gray_inner_path.Get(), fill_path.Get());
                if (black_band) {
                    res.solid_brush->SetColor(D2D1::ColorF(0.f, 0.f, 0.f));
                    rt->FillGeometry(black_band.Get(), res.solid_brush.Get());
                }
            }
        }
    }

    rt->SetTransform(old_transform);
}

// ---------------------------------------------------------------------------
// Live freehand draft (brush and highlighter)
// ---------------------------------------------------------------------------

void Clear_bitmap_target(ID2D1BitmapRenderTarget *render_target) {
    if (render_target == nullptr) {
        return;
    }

    render_target->BeginDraw();
    render_target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
    (void)render_target->EndDraw();
}

void Clear_draft_stroke_surface(D2DOverlayResources &res) {
    if (!res.draft_stroke_bitmap && !res.draft_stroke_body_bitmap &&
        !res.freehand_draft.active) {
        return;
    }

    res.Clear_effect_inputs();
    res.freehand_draft = {};
    res.draft_stroke_bitmap.Reset();
    res.draft_stroke_body_bitmap.Reset();
    Clear_bitmap_target(res.draft_stroke_rt.Get());
    Clear_bitmap_target(res.draft_stroke_body_rt.Get());
}

// Pixels past a stroke's geometric edge that antialiasing may still touch.
constexpr int32_t kFreehandDraftAntialiasMarginPx = 2;

[[nodiscard]] bool Is_freehand_draft(D2DPaintInput const &input) noexcept {
    // A one-point brush stroke draws from its committed-form draft annotation instead.
    return input.draft_text_annotation == nullptr &&
           input.draft_annotation == nullptr && !input.draft_freehand_points.empty() &&
           input.draft_freehand_style.has_value();
}

[[nodiscard]] core::RectPx Desktop_rect(int vd_width, int vd_height) noexcept {
    return core::RectPx::From_ltrb(0, 0, vd_width, vd_height);
}

// bounds grown for antialiasing and clipped to the desktop. Empty when bounds is, or
// when nothing is left on the desktop.
[[nodiscard]] core::RectPx Antialiased_desktop_bounds(core::RectPx bounds, int vd_width,
                                                      int vd_height) noexcept {
    if (bounds.Is_empty()) {
        return {};
    }
    core::RectPx const grown =
        core::RectPx::From_ltrb(bounds.left - kFreehandDraftAntialiasMarginPx,
                                bounds.top - kFreehandDraftAntialiasMarginPx,
                                bounds.right + kFreehandDraftAntialiasMarginPx,
                                bounds.bottom + kFreehandDraftAntialiasMarginPx);
    return core::RectPx::Clip(grown, Desktop_rect(vd_width, vd_height))
        .value_or(core::RectPx{});
}

// Pixels a stroke piece may touch, clipped to the desktop. Empty when none.
[[nodiscard]] core::RectPx
Freehand_draft_piece_bounds(std::span<const core::PointPx> points, int32_t width_px,
                            int vd_width, int vd_height) noexcept {
    return Antialiased_desktop_bounds(core::Freehand_points_bounds(points, width_px),
                                      vd_width, vd_height);
}

[[nodiscard]] core::RectPx Union_non_empty(core::RectPx a, core::RectPx b) noexcept {
    if (a.Is_empty()) {
        return b;
    }
    if (b.Is_empty()) {
        return a;
    }
    return core::RectPx::Union(a, b);
}

// Caps the pieces Segment_cover_rects cuts a segment into, and so the recomposites
// and their draw calls per frame. 16 pieces keep thread cycles near the old cost.
constexpr int64_t kMaxSegmentCoverPieces = 16;

// Rects covering every pixel within `reach_px` of the segment a-b on each axis,
// clipped to the desktop. A long diagonal's box is mostly empty, so the segment is
// cut into equal pieces, each covered by its own grown box. The piece count minimizes
// the covered area (about sqrt(|dx| |dy|) / (2 reach)); an axis-aligned or short
// segment gets one rect, its grown box.
[[nodiscard]] std::vector<core::RectPx>
Segment_cover_rects(core::PointPx a, core::PointPx b, int32_t reach_px, int vd_width,
                    int vd_height) {
    double const dx = static_cast<double>(b.x) - static_cast<double>(a.x);
    double const dy = static_cast<double>(b.y) - static_cast<double>(a.y);
    double const piece_side = 2.0 * static_cast<double>(std::max(reach_px, 1));
    int64_t const pieces = std::clamp<int64_t>(
        static_cast<int64_t>(std::sqrt(std::abs(dx) * std::abs(dy)) / piece_side), 1,
        kMaxSegmentCoverPieces);
    core::RectPx const desktop = Desktop_rect(vd_width, vd_height);
    std::vector<core::RectPx> rects;
    rects.reserve(static_cast<size_t>(pieces));
    for (int64_t k = 0; k < pieces; ++k) {
        double const t0 = static_cast<double>(k) / static_cast<double>(pieces);
        double const t1 = static_cast<double>(k + 1) / static_cast<double>(pieces);
        double const x0 = static_cast<double>(a.x) + dx * t0;
        double const x1 = static_cast<double>(a.x) + dx * t1;
        double const y0 = static_cast<double>(a.y) + dy * t0;
        double const y1 = static_cast<double>(a.y) + dy * t1;
        // Round outward, and +1 on the far side: pixel x covers [x, x + 1).
        core::RectPx const grown = core::RectPx::From_ltrb(
            static_cast<int32_t>(std::floor(std::min(x0, x1))) - reach_px,
            static_cast<int32_t>(std::floor(std::min(y0, y1))) - reach_px,
            static_cast<int32_t>(std::ceil(std::max(x0, x1))) + reach_px + 1,
            static_cast<int32_t>(std::ceil(std::max(y0, y1))) + reach_px + 1);
        std::optional<core::RectPx> const clipped = core::RectPx::Clip(grown, desktop);
        if (clipped.has_value() && !clipped->Is_empty()) {
            rects.push_back(*clipped);
        }
    }
    return rects;
}

// The moving end of the stroke, redrawn every frame: the provisional smoothed points
// (joined to the last final point) and the raw tail.
struct FreehandDraftLiveParts final {
    std::vector<core::PointPx> provisional = {};
    std::vector<core::PointPx> tail = {};
    core::RectPx bounds = {}; // pixels the live parts may touch
    // Rects to recomposite each frame; together they cover `bounds`' stroke pixels.
    std::vector<core::RectPx> clips = {};
    // Highlighter only: the body bitmap plus the live parts as one opaque mask,
    // recorded before the frame's BeginDraw. Null if recording failed.
    Microsoft::WRL::ComPtr<ID2D1CommandList> square_mask = {};
};

[[nodiscard]] core::StrokeStyle Opaque_style(core::StrokeStyle style) noexcept {
    style.opacity_percent = core::StrokeStyle::kMaxOpacityPercent;
    return style;
}

// Draws the stroke's pieces (body bitmap, live parts) at full opacity with max
// blending, so overlapping pieces cover like one geometry. dc must be drawing.
void Draw_freehand_draft_pieces(ID2D1DeviceContext *dc, D2DOverlayResources &res,
                                FreehandDraftLiveParts const *live) {
    D2DOverlayResources::FreehandDraftState const &state = res.freehand_draft;
    core::StrokeStyle const opaque_style = Opaque_style(state.style);
    dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_MAX);
    if (res.draft_stroke_body_bitmap) {
        Draw_full_bitmap_1to1(dc, res.draft_stroke_body_bitmap.Get());
    } else {
        Draw_freehand_points(dc, res, state.smoother.Final_points(), opaque_style,
                             state.tip_shape);
    }
    if (live != nullptr) {
        Draw_freehand_points(dc, res, live->provisional, opaque_style, state.tip_shape);
        Draw_freehand_points(dc, res, live->tail, opaque_style, state.tip_shape);
    }
    dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
}

[[nodiscard]] LiftedWindowView Lifted_view(D2DPaintInput const &input) noexcept {
    return LiftedWindowView{.bitmap = input.lifted_window_bitmap,
                            .dest_rect = input.lifted_window_dest_rect,
                            .source_rect = input.lifted_window_source_rect};
}

// The pixels a highlighter tints: the screenshot, except inside a shown lifted
// window's dest rect, where the overlay shows the window's capture instead. The
// screenshot alone if the effects are missing.
[[nodiscard]] Microsoft::WRL::ComPtr<ID2D1Image>
Highlighter_base_image(D2DOverlayResources &res, LiftedWindowView const &lifted) {
    Microsoft::WRL::ComPtr<ID2D1Image> image = res.screenshot;
    if (!lifted.Is_shown() || !res.screenshot || !res.lifted_base_effect) {
        return image;
    }
    D2D1_MATRIX_3X2_F const move = D2D1::Matrix3x2F::Translation(
        static_cast<float>(lifted.dest_rect.left - lifted.source_rect.left),
        static_cast<float>(lifted.dest_rect.top - lifted.source_rect.top));
    D2D1_RECT_F const dest = Rect(lifted.dest_rect);
    D2D1_VECTOR_4F const crop = {dest.left, dest.top, dest.right, dest.bottom};
    res.lifted_transform_effect->SetInput(0, lifted.bitmap);
    (void)res.lifted_transform_effect->SetValue(
        D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, move);
    (void)res.lifted_crop_effect->SetValue(D2D1_CROP_PROP_RECT, crop);
    res.lifted_base_effect->SetInput(0, res.screenshot.Get());
    res.lifted_base_effect->GetOutput(image.ReleaseAndGetAddressOf());
    return image;
}

// Draws the stroke into rt, inside `bounds`.
// Brush: the pieces inside one layer; the style opacity applies once, when the layer
// composites.
// Highlighter: multiplies `base` (Highlighter_base_image) plus committed annotations
// by an opaque coverage mask of the pieces; the opacity applies once, as k1. Opaque
// masks merge without darkening where pieces overlap.
void Draw_freehand_draft_stroke(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                core::RectPx bounds, FreehandDraftLiveParts const *live,
                                ID2D1Image *base) {
    D2DOverlayResources::FreehandDraftState const &state = res.freehand_draft;
    bool const square = state.tip_shape == core::FreehandTipShape::Square;
    float const blit_opacity = Alpha_from_opacity_percent(state.blit_opacity_percent);
    float const opacity =
        square ? blit_opacity
               : static_cast<float>(state.style.opacity_percent) /
                     static_cast<float>(core::StrokeStyle::kMaxOpacityPercent) *
                     blit_opacity;

    Microsoft::WRL::ComPtr<ID2D1DeviceContext> dc;
    bool const has_dc = SUCCEEDED(rt->QueryInterface(IID_PPV_ARGS(&dc)));
    bool const can_multiply = has_dc && res.multiply_effect && base != nullptr;
    // The mask failed to record while there is a live end: draw plainly rather than
    // multiply the body alone and drop the end.
    bool const live_mask_missing = square && live != nullptr && !live->square_mask &&
                                   (!live->provisional.empty() || !live->tail.empty());
    if (!has_dc || (square && !can_multiply) || live_mask_missing) {
        // Plain source-over at the style opacity.
        if (res.draft_stroke_body_bitmap) {
            rt->DrawBitmap(res.draft_stroke_body_bitmap.Get(), nullptr, opacity);
        } else {
            Draw_freehand_points(rt, res, state.smoother.Final_points(), state.style,
                                 state.tip_shape);
        }
        if (live != nullptr) {
            Draw_freehand_points(rt, res, live->provisional, state.style,
                                 state.tip_shape);
            Draw_freehand_points(rt, res, live->tail, state.style, state.tip_shape);
        }
        return;
    }

    if (!square) {
        dc->PushLayer(D2D1::LayerParameters1(Rect(bounds), nullptr,
                                             D2D1_ANTIALIAS_MODE_ALIASED,
                                             D2D1::IdentityMatrix(), opacity),
                      nullptr);
        Draw_freehand_draft_pieces(dc.Get(), res, live);
        dc->PopLayer();
        return;
    }

    ID2D1Image *const mask = live != nullptr && live->square_mask
                                 ? static_cast<ID2D1Image *>(live->square_mask.Get())
                                 : res.draft_stroke_body_bitmap.Get();
    core::RectPx const stroke_bounds = Union_non_empty(
        state.body_bounds, live != nullptr ? live->bounds : core::RectPx{});
    std::optional<core::RectPx> const target =
        core::RectPx::Intersect(bounds, stroke_bounds);
    if (mask == nullptr || !target.has_value() || target->Is_empty()) {
        return;
    }
    D2D1_VECTOR_4F const coeffs = {opacity, 0.0f, 0.0f, 0.0f};
    (void)res.multiply_effect->SetValue(D2D1_ARITHMETICCOMPOSITE_PROP_COEFFICIENTS,
                                        coeffs);
    if (res.base_composite_effect && res.annotations_bitmap) {
        res.base_composite_effect->SetInput(0, base);
        res.base_composite_effect->SetInput(1, res.annotations_bitmap.Get());
        res.multiply_effect->SetInputEffect(0, res.base_composite_effect.Get());
    } else {
        res.multiply_effect->SetInput(0, base);
    }
    res.multiply_effect->SetInput(1, mask);
    D2D1_RECT_F const target_rect = Rect(*target);
    dc->DrawImage(res.multiply_effect.Get(),
                  D2D1::Point2F(target_rect.left, target_rect.top), target_rect,
                  D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                  D2D1_COMPOSITE_MODE_SOURCE_OVER);
}

// Recomposites the overlay frame inside `clip` from its sources, in the order the
// dynamic path uses for a live draft: screenshot, annotations, draft, full dim, then
// the selection restored with its annotations and draft. Every pixel in the clip is
// rebuilt, never layered over earlier output, so clip edges cannot show seams.
// draw_draft(rt, restored) draws the draft; `restored` is true for the pass over the
// restored selection, which shows a lifted window's capture. rt must be inside
// BeginDraw.
template <typename DrawDraft>
void Composite_draft_region(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                            D2DPaintInput const &input, core::RectPx clip, int vd_width,
                            int vd_height, DrawDraft const &draw_draft,
                            bool allow_skip_pass1 = true) {
    GREENFLAME_PROFILE_SCOPE("D2DPaint::Composite_draft_region");

    core::RectPx const restore_rect = Restore_rect(input);
    LiftedWindowView const lifted = Lifted_view(input);
    bool const touches_restore =
        !restore_rect.Is_empty() &&
        core::RectPx::Intersect(clip, restore_rect).has_value();
    bool const clip_in_desktop = clip.left >= 0 && clip.top >= 0 &&
                                 clip.right <= vd_width && clip.bottom <= vd_height;
    bool lifted_covers_clip = false;
    if (lifted.Is_shown() && Rect_contains_rect(lifted.dest_rect, clip)) {
        D2D1_SIZE_U const bmp_size = lifted.bitmap->GetPixelSize();
        core::RectPx const bmp_bounds =
            core::RectPx::From_ltrb(0, 0, static_cast<int32_t>(bmp_size.width),
                                    static_cast<int32_t>(bmp_size.height));
        lifted_covers_clip =
            Rect_contains_rect(bmp_bounds, lifted.source_rect.Normalized());
    }
    bool const skip_pass1 =
        allow_skip_pass1 && touches_restore && Rect_contains_rect(restore_rect, clip) &&
        (lifted.Is_shown() ? lifted_covers_clip
                           : (res.screenshot != nullptr && clip_in_desktop));

    rt->PushAxisAlignedClip(Rect(clip), D2D1_ANTIALIAS_MODE_ALIASED);
    rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f));
    if (!skip_pass1) {
        if (res.screenshot) {
            Draw_full_bitmap_1to1(rt, res.screenshot.Get());
        }
        if (res.annotations_bitmap && !res.annotations_empty) {
            Draw_full_bitmap_1to1(rt, res.annotations_bitmap.Get());
        }
        draw_draft(rt, false);
        Draw_selection_dim(rt, res.solid_brush.Get(), core::RectPx{}, vd_width,
                           vd_height);
    }
    if (touches_restore) {
        if (lifted.Is_shown()) {
            Draw_bitmap_rect(rt, lifted.bitmap, lifted.dest_rect, lifted.source_rect);
        } else if (res.screenshot) {
            Draw_bitmap_pixels_1to1(rt, res.screenshot.Get(), restore_rect, vd_width,
                                    vd_height);
        }
        rt->PushAxisAlignedClip(Rect(restore_rect), D2D1_ANTIALIAS_MODE_ALIASED);
        if (res.annotations_bitmap && !res.annotations_empty) {
            Draw_full_bitmap_1to1(rt, res.annotations_bitmap.Get());
        }
        draw_draft(rt, true);
        rt->PopAxisAlignedClip();
    }
    rt->PopAxisAlignedClip();
}

// The freehand draft's recomposite inside `clip`.
void Composite_freehand_draft_region(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                     D2DPaintInput const &input, core::RectPx clip,
                                     FreehandDraftLiveParts const *live, int vd_width,
                                     int vd_height) {
    GREENFLAME_PROFILE_FUNCTION();

    Microsoft::WRL::ComPtr<ID2D1Image> const restored_base =
        Highlighter_base_image(res, Lifted_view(input));
    bool const allow_skip_pass1 =
        res.freehand_draft.tip_shape != core::FreehandTipShape::Square;
    Composite_draft_region(
        rt, res, input, clip, vd_width, vd_height,
        [&](ID2D1RenderTarget *target, bool restored) {
            Draw_freehand_draft_stroke(target, res, clip, live,
                                       restored ? restored_base.Get()
                                                : res.screenshot.Get());
        },
        allow_skip_pass1);
}

// Starts a new stroke from nothing. Unconditional, unlike Clear_draft_stroke_surface:
// whatever path ended the last stroke (a commit only marks it inactive, so the commit
// can still reuse its body), no counter or pixel of it may carry over.
void Reset_freehand_draft(D2DOverlayResources &res, D2DPaintInput const &input) {
    res.Clear_effect_inputs();
    res.freehand_draft = {};
    res.draft_stroke_bitmap.Reset();
    res.draft_stroke_body_bitmap.Reset();
    Clear_bitmap_target(res.draft_stroke_rt.Get());
    Clear_bitmap_target(res.draft_stroke_body_rt.Get());
    D2DOverlayResources::FreehandDraftState &state = res.freehand_draft;
    state.active = true;
    state.style = *input.draft_freehand_style;
    state.tip_shape = input.draft_freehand_tip_shape;
    state.blit_opacity_percent = input.draft_freehand_blit_opacity_percent;
    state.smoother.Reset(input.draft_freehand_smoothing_mode, state.style.width_px);
    state.first_point = input.draft_freehand_points.front();
}

// Draws final points not yet in the body bitmap. Returns the pixels it touched.
[[nodiscard]] core::RectPx Append_freehand_draft_body(D2DOverlayResources &res,
                                                      int vd_width, int vd_height) {
    GREENFLAME_PROFILE_FUNCTION();

    D2DOverlayResources::FreehandDraftState &state = res.freehand_draft;
    std::span<const core::PointPx> const final_points = state.smoother.Final_points();
    if (final_points.size() <= state.drawn_final_count || !res.draft_stroke_body_rt) {
        return {};
    }
    // Start at the last point already drawn so the new piece joins the old one.
    size_t const begin = state.drawn_final_count > 0 ? state.drawn_final_count - 1 : 0;
    std::span<const core::PointPx> const piece = final_points.subspan(begin);

    ID2D1BitmapRenderTarget *const body_rt = res.draft_stroke_body_rt.Get();
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> dc;
    body_rt->BeginDraw();
    if (SUCCEEDED(body_rt->QueryInterface(IID_PPV_ARGS(&dc)))) {
        dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_MAX);
    }
    Draw_freehand_points(body_rt, res, piece, Opaque_style(state.style),
                         state.tip_shape);
    if (dc) {
        dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    }
    if (FAILED(body_rt->EndDraw()) ||
        FAILED(body_rt->GetBitmap(
            res.draft_stroke_body_bitmap.ReleaseAndGetAddressOf()))) {
        res.draft_stroke_body_bitmap.Reset();
        return {};
    }
    state.drawn_final_count = final_points.size();
    core::RectPx const touched =
        Freehand_draft_piece_bounds(piece, state.style.width_px, vd_width, vd_height);
    state.body_bounds = Union_non_empty(state.body_bounds, touched);
    return touched;
}

// Highlighter: records the body bitmap plus the live parts as one opaque mask for the
// multiply. Uses hwnd_rt while it is not drawing, so no clip or layer is pushed, and
// restores its target. Leaves the mask null on failure (the body bitmap then draws).
// live_base takes its mask from here too, with no live parts: a mask drawn through a
// command list rounds differently from the body bitmap used directly, and live_base
// pixels must match the frame's own recomposite.
void Record_square_draft_mask(D2DOverlayResources &res, FreehandDraftLiveParts &live) {
    GREENFLAME_PROFILE_FUNCTION();

    live.square_mask.Reset();
    ID2D1DeviceContext *const dc = res.hwnd_rt.Get();
    Microsoft::WRL::ComPtr<ID2D1CommandList> list;
    if (dc == nullptr || FAILED(dc->CreateCommandList(list.GetAddressOf()))) {
        return;
    }
    Microsoft::WRL::ComPtr<ID2D1Image> previous_target;
    dc->GetTarget(previous_target.GetAddressOf());
    dc->SetTarget(list.Get());
    dc->BeginDraw();
    Draw_freehand_draft_pieces(dc, res, &live);
    HRESULT const draw_hr = dc->EndDraw();
    dc->SetTarget(previous_target.Get());
    if (FAILED(draw_hr) || FAILED(list->Close())) {
        return;
    }
    live.square_mask = std::move(list);
}

// Recomposites live_base (draft_stroke_rt) inside `clip`, or whole when it is stale.
void Update_freehand_draft_live_base(D2DOverlayResources &res,
                                     D2DPaintInput const &input, core::RectPx clip,
                                     int vd_width, int vd_height) {
    GREENFLAME_PROFILE_FUNCTION();

    D2DOverlayResources::FreehandDraftState &state = res.freehand_draft;
    core::RectPx const restore_rect = Restore_rect(input);
    if (state.live_base_restore_rect != restore_rect ||
        state.live_base_lifted_window != input.lifted_window_bitmap) {
        state.live_base_valid = false;
    }
    if (state.live_base_valid && clip.Is_empty()) {
        return;
    }
    if (!res.draft_stroke_rt) {
        state.live_base_valid = false;
        return;
    }
    core::RectPx const region =
        state.live_base_valid ? clip : Desktop_rect(vd_width, vd_height);
    FreehandDraftLiveParts body_only{};
    bool const square = state.tip_shape == core::FreehandTipShape::Square;
    if (square) {
        Record_square_draft_mask(res, body_only);
    }
    res.draft_stroke_rt->BeginDraw();
    Composite_freehand_draft_region(res.draft_stroke_rt.Get(), res, input, region,
                                    square ? &body_only : nullptr, vd_width, vd_height);
    if (FAILED(res.draft_stroke_rt->EndDraw()) ||
        FAILED(res.draft_stroke_rt->GetBitmap(
            res.draft_stroke_bitmap.ReleaseAndGetAddressOf()))) {
        res.draft_stroke_bitmap.Reset();
        state.live_base_valid = false;
        return;
    }
    state.live_base_valid = true;
    state.live_base_restore_rect = restore_rect;
    state.live_base_lifted_window = input.lifted_window_bitmap;
}

// Brings the freehand draft up to date before the frame: feeds new points to the
// smoother, appends final points to the body bitmap and bakes them into live_base.
// Fills `live` with the moving end and the rects to recomposite around it.
// Must be called BEFORE hwnd_rt->BeginDraw.
void Prepare_freehand_draft(D2DOverlayResources &res, D2DPaintInput const &input,
                            FreehandDraftLiveParts &live, int vd_width, int vd_height,
                            core::RectPx &baked_out, bool &restarted_out) {
    GREENFLAME_PROFILE_FUNCTION();

    (void)res.Ensure_draft_stroke_rt();
    (void)res.Ensure_draft_stroke_body_rt();

    std::span<const core::PointPx> const points = input.draft_freehand_points;
    core::StrokeStyle const style = *input.draft_freehand_style;
    core::FreehandSmoothingMode const mode = input.draft_freehand_smoothing_mode;
    core::FreehandTipShape const tip_shape = input.draft_freehand_tip_shape;
    D2DOverlayResources::FreehandDraftState &state = res.freehand_draft;

    // Off mode has no raw tail: every point is final at once. Smooth mode keeps the
    // newest stretch raw so the tip stays on the cursor.
    std::optional<core::FreehandPreviewPlan> plan = std::nullopt;
    if (mode != core::FreehandSmoothingMode::Off) {
        plan.emplace(core::Build_freehand_preview_plan(points, mode, style.width_px));
    }
    // A straightened highlighter is two points whose end follows the cursor, so it
    // stays live: nothing of it is baked into the body.
    bool const live_only =
        tip_shape == core::FreehandTipShape::Square && points.size() <= 2;
    std::span<const core::PointPx> const body_source =
        live_only
            ? points.first(0)
            : (plan.has_value() ? points.first(plan->stable_raw_point_count) : points);

    // A new stroke that arrives without an empty frame in between restarts the body.
    // The controller blocks style and tool changes mid-stroke, so a different style,
    // tool, opacity or smoothing mode also means a different stroke.
    bool const restart =
        !state.active || state.style != style || state.smoother.Mode() != mode ||
        state.tip_shape != tip_shape ||
        state.blit_opacity_percent != input.draft_freehand_blit_opacity_percent ||
        points.size() < state.raw_point_count || points.front() != state.first_point ||
        body_source.size() < state.fed_point_count;
    restarted_out = restart;
    if (restart) {
        Reset_freehand_draft(res, input);
    }
    state.raw_point_count = points.size();

    if (body_source.size() > state.fed_point_count) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Prepare_freehand_draft::Smooth");
        state.smoother.Append(body_source.subspan(state.fed_point_count));
        state.fed_point_count = body_source.size();
    }

    bool const live_base_was_valid = state.live_base_valid;
    core::RectPx const baked = Append_freehand_draft_body(res, vd_width, vd_height);
    baked_out = baked;
    Update_freehand_draft_live_base(res, input, baked, vd_width, vd_height);
    if (!live_base_was_valid) {
        restarted_out = true;
    }

    std::span<const core::PointPx> const final_points = state.smoother.Final_points();
    std::span<const core::PointPx> const provisional =
        state.smoother.Provisional_points();
    live.provisional.clear();
    if (!provisional.empty()) {
        if (!final_points.empty()) {
            live.provisional.push_back(final_points.back());
        }
        live.provisional.insert(live.provisional.end(), provisional.begin(),
                                provisional.end());
    }
    live.tail.clear();
    if (live_only) {
        live.tail.assign(points.begin(), points.end());
    } else if (plan.has_value()) {
        live.tail = std::move(plan->tail_points);
    }
    live.bounds = Union_non_empty(
        Freehand_draft_piece_bounds(live.provisional, style.width_px, vd_width,
                                    vd_height),
        Freehand_draft_piece_bounds(live.tail, style.width_px, vd_width, vd_height));
    live.clips.clear();
    if (live_only && points.size() == 2) {
        // A straightened bar: its box spans start to cursor, so cover the bar itself.
        // Same reach as Freehand_draft_piece_bounds.
        int32_t const reach_px =
            static_cast<int32_t>(
                std::ceil(static_cast<float>(std::max(1, style.width_px)) * 0.5f)) +
            kFreehandDraftAntialiasMarginPx;
        live.clips =
            Segment_cover_rects(points[0], points[1], reach_px, vd_width, vd_height);
    } else if (!live.bounds.Is_empty()) {
        live.clips.push_back(live.bounds);
    }
    if (tip_shape == core::FreehandTipShape::Square) {
        Record_square_draft_mask(res, live);
    }
}

// ---------------------------------------------------------------------------
// Live layer (drawn every frame)
// ---------------------------------------------------------------------------

[[nodiscard]] bool Has_live_annotation_draft(D2DPaintInput const &input) noexcept {
    return input.draft_annotation != nullptr ||
           input.draft_text_annotation != nullptr ||
           (!input.draft_freehand_points.empty() &&
            input.draft_freehand_style.has_value());
}

void Draw_live_annotation_draft(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                                D2DPaintInput const &input) {
    GREENFLAME_PROFILE_FUNCTION();

    if (input.draft_text_annotation != nullptr) {
        Draw_draft_text(rt, res, input);
    } else if (input.draft_annotation != nullptr) {
        Draw_annotation(rt, res, *input.draft_annotation);
    }
    // Freehand drafts draw on their own path (Composite_freehand_draft_region).
}

// A line, arrow, rectangle, ellipse or obfuscate draft over an up-to-date frozen
// frame, or null. Such a frame is the frozen bitmap plus the draft, instead of a whole
// dynamic frame: outside the selection the frozen bitmap is screenshot, annotations,
// dim; inside it, screenshot and annotations, the same passes the dynamic path makes
// there. These drafts draw source-over and read nothing but the pixels under them: no
// effect samples another bitmap, as the highlighter's multiply does, and an obfuscate
// draws its raster, built from the screenshot and annotations before the paint. Over
// the same base they match the dynamic path (on WARP, to the pixel; on hardware a
// translucent stroked ellipse can differ by a few levels on antialiased edges).
[[nodiscard]] core::Annotation const *
Draft_over_frozen(D2DOverlayResources const &res, D2DPaintInput const &input) noexcept {
    core::RectPx const restore_rect = Restore_rect(input);
    if (input.draft_annotation == nullptr || input.draft_text_annotation != nullptr ||
        !res.frozen_valid || !res.frozen_bitmap ||
        restore_rect != res.frozen_selection ||
        res.frozen_lifted_view != Lifted_view(input) || input.dragging ||
        input.handle_dragging || input.move_dragging || input.annotation_editing ||
        input.modifier_preview) {
        return nullptr;
    }
    core::AnnotationData const &data = input.draft_annotation->data;
    bool const supported = std::holds_alternative<core::LineAnnotation>(data) ||
                           std::holds_alternative<core::RectangleAnnotation>(data) ||
                           std::holds_alternative<core::EllipseAnnotation>(data) ||
                           std::holds_alternative<core::ObfuscateAnnotation>(data);
    return supported ? input.draft_annotation : nullptr;
}

// Pixels the line may touch on either side of its axis, as a Segment_cover_rects
// reach: half its width, or half the arrow head's width, plus antialiasing.
[[nodiscard]] int32_t Line_draft_reach_px(core::LineAnnotation const &line) noexcept {
    float const width = static_cast<float>(line.style.width_px);
    float half_extent = width * 0.5f;
    if (line.Has_arrow_head()) {
        half_extent = std::max(half_extent,
                               (kArrowBaseWidth + width * kArrowWidthPerStroke) * 0.5f);
    }
    return static_cast<int32_t>(std::ceil(half_extent)) +
           kFreehandDraftAntialiasMarginPx;
}

// Rects covering every pixel a Draft_over_frozen draft may touch, clipped to the
// desktop: a line's Segment_cover_rects, else the draft's visual bounds grown for
// antialiasing.
[[nodiscard]] std::vector<core::RectPx> Draft_cover_rects(core::Annotation const &draft,
                                                          int vd_width, int vd_height) {
    if (core::LineAnnotation const *const line =
            std::get_if<core::LineAnnotation>(&draft.data);
        line != nullptr) {
        return Segment_cover_rects(line->start, line->end, Line_draft_reach_px(*line),
                                   vd_width, vd_height);
    }
    core::RectPx const cover = Antialiased_desktop_bounds(
        core::Annotation_visual_bounds(draft).Normalized(), vd_width, vd_height);
    if (cover.Is_empty()) {
        return {};
    }
    return {cover};
}

void Draw_live_layer(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                     D2DPaintInput const &input, int vd_width, int vd_height,
                     bool draw_annotation_draft = true) {
    GREENFLAME_PROFILE_FUNCTION();

    // Draft annotation (while gesture is active).
    if (draw_annotation_draft) {
        Draw_live_annotation_draft(rt, res, input);
    }

    // Selection border: live_rect while dragging; final_selection otherwise.
    // Dashed during drag (rubber-band), solid once the selection is committed.
    bool const interacting = input.dragging || input.handle_dragging ||
                             input.move_dragging || input.modifier_preview;
    core::RectPx const disp_sel = interacting ? input.live_rect : input.final_selection;
    Draw_selection_border(rt, res, disp_sel, /*dashed=*/input.dragging);
    if (input.annotation_selection_dragging &&
        !input.annotation_selection_live_rect.Is_empty()) {
        Draw_selected_annotation_marquee(rt, res, input.annotation_selection_live_rect,
                                         input.selected_annotation_marquee_phase_px);
    }

    // Dimension labels (only while interacting).
    if (interacting && !disp_sel.Is_empty()) {
        Draw_dimension_labels(
            rt, res, disp_sel, input.selection_size_override, vd_width, vd_height,
            input.show_selection_size_side_labels,
            input.show_selection_size_center_label && !input.move_dragging,
            input.show_offscreen_capture_note);
    }

    // Eyedropper mode: undimmed view with the exact selection magnifier loupe +
    // live color swatch & hex tooltip, hiding region handles/toolbar/wheel.
    if (input.eyedropper_active && vd_width > 0 && vd_height > 0) {
        core::PointPx const guide_point = {
            std::clamp(input.cursor_client_px.x, 0, vd_width - 1),
            std::clamp(input.cursor_client_px.y, 0, vd_height - 1),
        };
        Draw_crosshair(rt, res, guide_point, vd_width, vd_height);
        Draw_magnifier(rt, res, guide_point, input.monitor_rects_client, vd_width,
                       vd_height, /*include_annotations=*/true,
                       input.lifted_window_bitmap, input.lifted_window_dest_rect,
                       input.lifted_window_source_rect);
        Draw_eyedropper_tooltip(rt, res, guide_point, input.eyedropper_sampled_color,
                                input.monitor_rects_client, vd_width, vd_height);
        return;
    }

    // Cursor guides before the selection is committed. Same rule as
    // OverlayController::Cursor_guides_visible (which decides when moves repaint).
    bool const show_cursor_guides = input.final_selection.Is_empty() &&
                                    !input.handle_dragging && !input.move_dragging &&
                                    !input.modifier_preview;
    if (show_cursor_guides && vd_width > 0 && vd_height > 0) {
        core::PointPx const raw_guide_point =
            input.dragging && input.selection_drag_corner_guide_px.has_value()
                ? *input.selection_drag_corner_guide_px
                : input.cursor_client_px;
        core::PointPx const guide_point = {
            std::clamp(raw_guide_point.x, 0, vd_width - 1),
            std::clamp(raw_guide_point.y, 0, vd_height - 1),
        };
        if (!input.dragging) {
            Draw_crosshair(rt, res, input.cursor_client_px, vd_width, vd_height);
            Draw_coord_tooltip(rt, res, input.cursor_client_px,
                               input.monitor_rects_client, vd_width, vd_height);
        }
        Draw_magnifier(rt, res, guide_point, input.monitor_rects_client, vd_width,
                       vd_height);
    }

    // Border highlight (hovered selection handle edge).
    if (input.highlight_handle.has_value() && !disp_sel.Is_empty()) {
        Draw_border_highlight(rt, res, disp_sel, *input.highlight_handle);
    }

    // Selected annotation chrome.
    if (input.selected_annotation_bounds.has_value()) {
        Draw_selected_annotation_marquee(rt, res, input.selected_annotation_bounds,
                                         input.selected_annotation_marquee_phase_px);
        if (input.selected_annotation != nullptr) {
            Draw_annotation_handles(rt, res, input.selected_annotation,
                                    input.highlighted_line_control_point_index,
                                    /*show_line_arrow_caps=*/!input.annotation_editing,
                                    input.line_arrow_cap_clamp_bounds,
                                    input.hovered_line_arrow_cap);
        }
        if (input.line_rail_preview_px.has_value()) {
            Draw_spline_rail_preview(rt, res, *input.line_rail_preview_px);
        }
    }

    // Cursor previews (clipped to final selection via axis-aligned clip).
    if (input.brush_cursor_preview_width_px.has_value() ||
        input.square_cursor_preview_width_px.has_value() ||
        input.arrow_cursor_preview.has_value() ||
        input.text_cursor_preview_style.has_value()) {
        bool const has_clip = !input.final_selection.Is_empty();
        D2D1_RECT_F const sel_rf =
            has_clip ? Rect(input.final_selection) : D2D1_RECT_F{};
        bool const reaches =
            !has_clip || Box_reaches_target(rt, sel_rf.left, sel_rf.top, sel_rf.right,
                                            sel_rf.bottom);
        if (reaches) {
            if (has_clip) {
                rt->PushAxisAlignedClip(sel_rf, D2D1_ANTIALIAS_MODE_ALIASED);
            }

            if (input.brush_cursor_preview_width_px.has_value()) {
                Draw_brush_cursor_preview(rt, res, input.cursor_client_px,
                                          *input.brush_cursor_preview_width_px);
            }
            if (input.square_cursor_preview_width_px.has_value()) {
                Draw_square_cursor_preview(rt, res, input.cursor_client_px,
                                           *input.square_cursor_preview_width_px);
            }
            if (input.arrow_cursor_preview.has_value()) {
                Draw_arrow_cursor_preview(rt, res, input.cursor_client_px,
                                          *input.arrow_cursor_preview);
            }
            if (input.text_cursor_preview_style.has_value()) {
                Draw_text_cursor_preview(rt, res, input.cursor_client_px,
                                         *input.text_cursor_preview_style,
                                         input.preset_font_families);
            }

            if (has_clip) {
                rt->PopAxisAlignedClip();
            }
        }
    }

    // Toolbar buttons + tooltip.
    Draw_toolbar(rt, res, input);

    // Unified property pill, swatch strip, font combo dropdown, and radial color wheel.
    Draw_property_pill(rt, res, input);
    Draw_swatch_strip(rt, res, input);
    Draw_font_dropdown(rt, res, input);
    Draw_selection_wheel(rt, res, input);
}

// Points per geometry when a committed highlighter is drawn as its opaque mask. One
// geometry of a whole long stroke costs about 0.1 Mcycles per point: D2D unions every
// overlapping segment hull. Pieces drawn with max blending cover the same pixels, as
// the live draft's body does.
constexpr size_t kSquareStrokeMaskPiecePoints = 4;

// Draws a square-tip stroke in pieces of kSquareStrokeMaskPiecePoints points, each
// starting on the last point of the one before. dc must be drawing with max blending.
// False when a piece could not be drawn: the mask is partial.
bool Draw_square_stroke_mask_pieces(ID2D1DeviceContext *dc, D2DOverlayResources &res,
                                    std::span<const core::PointPx> points,
                                    core::StrokeStyle style) {
    if (points.size() <= kSquareStrokeMaskPiecePoints) {
        return Draw_freehand_points(dc, res, points, style,
                                    core::FreehandTipShape::Square);
    }
    bool whole = true;
    for (size_t begin = 0; begin + 1 < points.size();
         begin += kSquareStrokeMaskPiecePoints - 1) {
        size_t const count =
            std::min(kSquareStrokeMaskPiecePoints, points.size() - begin);
        whole = Draw_freehand_points(dc, res, points.subspan(begin, count), style,
                                     core::FreehandTipShape::Square) &&
                whole;
    }
    return whole;
}

// The cached mask of a committed highlighter with this style and these points, all
// moved by the same whole pixels (offset) since the mask was drawn, or null. A moved
// mask needs nothing of it cut off at the desktop's edge, before or after the move.
[[nodiscard]] D2DOverlayResources::HighlighterMask *
Find_highlighter_mask(D2DOverlayResources &res, uint64_t id,
                      core::FreehandStrokeAnnotation const &fh, core::RectPx bounds,
                      core::PointPx &offset) {
    if (!res.highlighter_mask_cache || !res.draft_stroke_rt ||
        fh.points.size() < D2DOverlayResources::kHighlighterMaskMinPoints) {
        return nullptr;
    }
    core::StrokeStyle const style = Opaque_style(fh.style);
    for (D2DOverlayResources::HighlighterMask &mask : res.highlighter_masks) {
        if (mask.id != id) {
            continue;
        }
        if (mask.style != style || mask.points.size() != fh.points.size()) {
            return nullptr;
        }
        core::PointPx const d = {fh.points.front().x - mask.points.front().x,
                                 fh.points.front().y - mask.points.front().y};
        if (d.x != 0 || d.y != 0) {
            D2D1_SIZE_U const size = res.draft_stroke_rt->GetPixelSize();
            core::RectPx const desktop =
                core::RectPx::From_ltrb(0, 0, static_cast<int32_t>(size.width),
                                        static_cast<int32_t>(size.height));
            if (!mask.whole || core::RectPx::Clip(bounds, desktop) != bounds) {
                return nullptr;
            }
        }
        if (!std::equal(fh.points.begin(), fh.points.end(), mask.points.begin(),
                        [&](core::PointPx a, core::PointPx b) {
                            return a.x == b.x + d.x && a.y == b.y + d.y;
                        })) {
            return nullptr;
        }
        offset = d;
        return &mask;
    }
    return nullptr;
}

// Keeps the part of mask_source (draft_stroke_rt's bitmap, holding fh's mask) inside
// bounds, fh's visual bounds, for Find_highlighter_mask. The rects add up to at most
// the desktop's area: oldest masks go first, but never one drawn in this pass, or a
// pass drawing more than fits would evict each mask before its next use and never
// hit. A mask that does not fit is not kept. Failures cache nothing.
void Store_highlighter_mask(D2DOverlayResources &res, uint64_t id,
                            core::FreehandStrokeAnnotation const &fh,
                            core::RectPx bounds, ID2D1Bitmap *mask_source) {
    if (!res.highlighter_mask_cache || !res.hwnd_rt || mask_source == nullptr ||
        fh.points.size() < D2DOverlayResources::kHighlighterMaskMinPoints) {
        return;
    }
    D2D1_SIZE_U const size = mask_source->GetPixelSize();
    std::optional<core::RectPx> const rect = core::RectPx::Clip(
        bounds, core::RectPx::From_ltrb(0, 0, static_cast<int32_t>(size.width),
                                        static_cast<int32_t>(size.height)));
    if (!rect.has_value() || rect->Is_empty()) {
        return;
    }
    std::erase_if(res.highlighter_masks,
                  [&](D2DOverlayResources::HighlighterMask const &mask) {
                      return mask.id == id;
                  });
    D2DOverlayResources::HighlighterMask mask{.id = id,
                                              .points = fh.points,
                                              .style = Opaque_style(fh.style),
                                              .rect = *rect,
                                              .whole = *rect == bounds,
                                              .bitmap = nullptr,
                                              .pass = res.highlighter_mask_pass};
    auto const area = [](core::RectPx r) {
        return static_cast<int64_t>(r.Width()) * static_cast<int64_t>(r.Height());
    };
    int64_t const budget =
        static_cast<int64_t>(size.width) * static_cast<int64_t>(size.height);
    int64_t used = area(*rect);
    int64_t evictable = 0;
    for (D2DOverlayResources::HighlighterMask const &kept : res.highlighter_masks) {
        used += area(kept.rect);
        if (kept.pass != res.highlighter_mask_pass) {
            evictable += area(kept.rect);
        }
    }
    if (used - evictable > budget) {
        return;
    }
    for (auto it = res.highlighter_masks.begin();
         used > budget && it != res.highlighter_masks.end();) {
        if (it->pass == res.highlighter_mask_pass) {
            ++it;
            continue;
        }
        used -= area(it->rect);
        it = res.highlighter_masks.erase(it);
    }
    D2D1_BITMAP_PROPERTIES props{};
    props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    props.dpiX = res.Target_dpi();
    props.dpiY = res.Target_dpi();
    D2D1_POINT_2U const to = D2D1::Point2U(0, 0);
    D2D1_RECT_U const from = D2D1::RectU(
        static_cast<UINT32>(rect->left), static_cast<UINT32>(rect->top),
        static_cast<UINT32>(rect->right), static_cast<UINT32>(rect->bottom));
    if (FAILED(
            res.hwnd_rt->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(rect->Width()),
                                                  static_cast<UINT32>(rect->Height())),
                                      nullptr, 0, props, mask.bitmap.GetAddressOf())) ||
        FAILED(mask.bitmap->CopyFromBitmap(&to, mask_source, &from))) {
        return;
    }
    res.highlighter_masks.push_back(std::move(mask));
}

// Draws annotations [first, end) to rt using multiply blend for square-tip freehand.
// Indices are absolute: patches and the highlighter checks see the whole span. rt must
// be in BeginDraw state on entry and will remain so on return.
// Temporarily EndDraw/BeginDraw's rt around each highlighter so draft_stroke_rt
// can be used as a scratch surface.
[[nodiscard]] bool
Draw_annotations_to_rt(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                       std::span<const core::Annotation> annotations,
                       std::span<const AnnotationPreviewPatch> patches,
                       std::optional<uint64_t> skip_id, size_t first, size_t end) {
    GREENFLAME_PROFILE_SCOPE("D2DPaint::Draw_annotations_to_rt");

    auto const is_highlighter = [](core::Annotation const &ann) -> bool {
        auto const *fh = std::get_if<core::FreehandStrokeAnnotation>(&ann.data);
        return fh && fh->freehand_tip_shape == core::FreehandTipShape::Square;
    };

    // Invariant: patches never replace a non-highlighter with a highlighter, so the
    // has_highlighter check over the base span is correct for the obfuscate preview
    // scenario.
    bool const has_highlighter =
        std::any_of(annotations.begin(), annotations.end(), is_highlighter);
    if (has_highlighter) {
        (void)res.Ensure_draft_stroke_rt();
    }
    bool const can_multiply =
        res.screenshot && res.multiply_effect && res.draft_stroke_rt && has_highlighter;

    auto const find_patch = [&](size_t i) -> core::Annotation const * {
        for (auto const &p : patches) {
            if (p.index == i) return &p.annotation;
        }
        return nullptr;
    };

    bool has_prior_annotations = first > 0;
    for (size_t i = first; i < std::min(end, annotations.size()); ++i) {
        if (skip_id.has_value() && annotations[i].id == *skip_id) {
            continue;
        }
        auto const *const patch = find_patch(i);
        core::Annotation const &ann = patch != nullptr ? *patch : annotations[i];
        if (can_multiply && is_highlighter(ann)) {
            GREENFLAME_PROFILE_SCOPE("D2DPaint::Draw_annotations_to_rt::Highlighter");
            auto const &fh = *std::get_if<core::FreehandStrokeAnnotation>(&ann.data);
            core::RectPx const highlighter_bounds =
                core::Annotation_visual_bounds(ann).Normalized();
            if (highlighter_bounds.Is_empty()) {
                continue;
            }
            D2D1_SIZE_U const rt_size = res.annotations_rt
                                            ? res.annotations_rt->GetPixelSize()
                                            : res.draft_stroke_rt->GetPixelSize();
            core::RectPx const rt_bounds =
                core::RectPx::From_ltrb(0, 0, static_cast<int32_t>(rt_size.width),
                                        static_cast<int32_t>(rt_size.height));
            std::optional<core::RectPx> const clipped_hl =
                core::RectPx::Clip(highlighter_bounds, rt_bounds);
            if (!clipped_hl.has_value() || clipped_hl->Is_empty()) {
                continue;
            }
            D2D1_RECT_F const highlighter_rect = Rect(*clipped_hl);
            D2D1_POINT_2F const highlighter_target_offset =
                D2D1::Point2F(highlighter_rect.left, highlighter_rect.top);

            bool mask_is_opaque = false;
            // Suspend rt so we can snapshot it for the multiply base and use
            // draft_stroke_rt as scratch for the mask.
            if (FAILED(rt->EndDraw())) {
                res.obfuscate_draw_failed = true;
                if (can_multiply) {
                    res.Clear_effect_inputs();
                    res.draft_stroke_bitmap.Reset();
                }
                return false;
            }

            // Snapshot only the highlighter's clipped bounds from annotations_rt into
            // base_composite_bitmap, and skip the snapshot completely when no prior
            // annotations exist beneath this highlighter.
            bool base_snapshot_ok = false;
            if (has_prior_annotations && res.annotations_rt &&
                res.Ensure_base_composite_bitmap()) {
                GREENFLAME_PROFILE_SCOPE(
                    "D2DPaint::Draw_annotations_to_rt::HighlighterBaseSnapshot");
                D2D1_POINT_2U const copy_pt =
                    D2D1::Point2U(static_cast<UINT32>(clipped_hl->left),
                                  static_cast<UINT32>(clipped_hl->top));
                D2D1_RECT_U const copy_rect =
                    D2D1::RectU(static_cast<UINT32>(clipped_hl->left),
                                static_cast<UINT32>(clipped_hl->top),
                                static_cast<UINT32>(clipped_hl->right),
                                static_cast<UINT32>(clipped_hl->bottom));
                base_snapshot_ok =
                    SUCCEEDED(res.base_composite_bitmap->CopyFromRenderTarget(
                        &copy_pt, res.annotations_rt.Get(), &copy_rect));
            }

            // A stroke committed just now still has its live draft's body bitmap:
            // the smoother's final points, which the committed points start with.
            // Reuse it and draw only the rest. Drawing a long stroke from scratch,
            // even in pieces, costs tens of milliseconds per 10,000 points.
            D2DOverlayResources::FreehandDraftState const &draft = res.freehand_draft;
            std::span<const core::PointPx> const body_points =
                draft.smoother.Final_points().first(std::min(
                    draft.drawn_final_count, draft.smoother.Final_points().size()));
            bool const reuse_body =
                patch == nullptr && i + 1 == annotations.size() &&
                res.draft_stroke_body_bitmap && !body_points.empty() &&
                draft.tip_shape == core::FreehandTipShape::Square &&
                draft.style == fh.style && fh.points.size() >= body_points.size() &&
                std::equal(body_points.begin(), body_points.end(), fh.points.begin());

            core::PointPx mask_offset = {};
            D2DOverlayResources::HighlighterMask *cached_mask =
                reuse_body ? nullptr
                           : Find_highlighter_mask(res, ann.id, fh, highlighter_bounds,
                                                   mask_offset);
            bool store_mask = false;

            Microsoft::WRL::ComPtr<ID2D1Bitmap> stroke_bmp;
            {
                GREENFLAME_PROFILE_SCOPE(
                    "D2DPaint::Draw_annotations_to_rt::HighlighterScratch");
                bool copied_direct = false;
                if (cached_mask != nullptr) {
                    core::RectPx const moved_rect = core::RectPx::From_ltrb(
                        cached_mask->rect.left + mask_offset.x,
                        cached_mask->rect.top + mask_offset.y,
                        cached_mask->rect.right + mask_offset.x,
                        cached_mask->rect.bottom + mask_offset.y);
                    Microsoft::WRL::ComPtr<ID2D1DeviceContext> scratch_dc;
                    if (moved_rect == *clipped_hl &&
                        SUCCEEDED(res.draft_stroke_rt.As(&scratch_dc)) &&
                        SUCCEEDED(res.draft_stroke_rt->GetBitmap(
                            stroke_bmp.ReleaseAndGetAddressOf())) &&
                        stroke_bmp) {
                        D2D1_POINT_2U const to =
                            D2D1::Point2U(static_cast<UINT32>(moved_rect.left),
                                          static_cast<UINT32>(moved_rect.top));
                        if (SUCCEEDED(stroke_bmp->CopyFromBitmap(
                                &to, cached_mask->bitmap.Get(), nullptr))) {
                            mask_is_opaque = true;
                            cached_mask->pass = res.highlighter_mask_pass;
                            ++res.edit_stats.highlighter_mask_hits;
                            if (mask_offset.x != 0 || mask_offset.y != 0) {
                                ++res.edit_stats.highlighter_mask_moved_hits;
                            }
                            copied_direct = true;
                        } else {
                            stroke_bmp.Reset();
                        }
                    }
                }
                if (!copied_direct) {
                    res.draft_stroke_rt->BeginDraw();
                    res.draft_stroke_rt->PushAxisAlignedClip(
                        highlighter_rect, D2D1_ANTIALIAS_MODE_ALIASED);
                    res.draft_stroke_rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
                    Microsoft::WRL::ComPtr<ID2D1DeviceContext> scratch_dc;
                    if (SUCCEEDED(res.draft_stroke_rt->QueryInterface(
                            IID_PPV_ARGS(&scratch_dc)))) {
                        scratch_dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_MAX);
                        std::span<const core::PointPx> rest = fh.points;
                        // A cached mask is copied in after EndDraw: a copy, not a draw,
                        // keeps the pixels exact.
                        if (cached_mask == nullptr) {
                            if (reuse_body) {
                                Draw_full_bitmap_1to1(
                                    scratch_dc.Get(),
                                    res.draft_stroke_body_bitmap.Get());
                                // From the last body point, so the rest joins the body.
                                rest = rest.subspan(body_points.size() - 1);
                            }
                            bool const drawn = Draw_square_stroke_mask_pieces(
                                scratch_dc.Get(), res, rest, Opaque_style(fh.style));
                            // The body's pieces differ from a redraw's: keep only
                            // redraws, and only whole ones (a partial mask would stay
                            // partial).
                            store_mask = drawn && !reuse_body;
                        }
                        scratch_dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
                    } else {
                        // This mask carries the opacity: no cached opaque mask.
                        cached_mask = nullptr;
                        Draw_freehand_points(res.draft_stroke_rt.Get(), res, fh.points,
                                             fh.style, fh.freehand_tip_shape);
                    }
                    res.draft_stroke_rt->PopAxisAlignedClip();
                    mask_is_opaque = scratch_dc != nullptr;
                    if (FAILED(res.draft_stroke_rt->EndDraw()) ||
                        FAILED(res.draft_stroke_rt->GetBitmap(
                            stroke_bmp.ReleaseAndGetAddressOf()))) {
                        stroke_bmp.Reset();
                    } else if (cached_mask != nullptr) {
                        D2D1_POINT_2U const to = D2D1::Point2U(
                            static_cast<UINT32>(cached_mask->rect.left + mask_offset.x),
                            static_cast<UINT32>(cached_mask->rect.top + mask_offset.y));
                        if (FAILED(stroke_bmp->CopyFromBitmap(
                                &to, cached_mask->bitmap.Get(), nullptr))) {
                            stroke_bmp.Reset();
                        } else {
                            cached_mask->pass = res.highlighter_mask_pass;
                            ++res.edit_stats.highlighter_mask_hits;
                            if (mask_offset.x != 0 || mask_offset.y != 0) {
                                ++res.edit_stats.highlighter_mask_moved_hits;
                            }
                        }
                    } else if (store_mask) {
                        Store_highlighter_mask(res, ann.id, fh, highlighter_bounds,
                                               stroke_bmp.Get());
                    }
                }
            }

            rt->BeginDraw();
            bool drew_multiply = false;
            Microsoft::WRL::ComPtr<ID2D1DeviceContext> dc;
            if (stroke_bmp != nullptr &&
                SUCCEEDED(rt->QueryInterface(IID_PPV_ARGS(&dc)))) {
                // The opaque mask takes the style opacity as k1; the fallback mask
                // carries it (k1 = 1).
                D2D1_VECTOR_4F const coeffs = {
                    mask_is_opaque
                        ? Alpha_from_opacity_percent(fh.style.opacity_percent)
                        : 1.0f,
                    0.0f, 0.0f, 0.0f};
                (void)res.multiply_effect->SetValue(
                    D2D1_ARITHMETICCOMPOSITE_PROP_COEFFICIENTS, coeffs);
                // A lifted window shows its capture inside its rect: tint that.
                Microsoft::WRL::ComPtr<ID2D1Image> const base =
                    Highlighter_base_image(res, res.lifted_view);
                if (base_snapshot_ok && res.base_composite_effect) {
                    res.base_composite_effect->SetInput(0, base.Get());
                    res.base_composite_effect->SetInput(
                        1, res.base_composite_bitmap.Get());
                    res.multiply_effect->SetInputEffect(
                        0, res.base_composite_effect.Get());
                } else {
                    res.multiply_effect->SetInput(0, base.Get());
                }
                res.multiply_effect->SetInput(1, stroke_bmp.Get());
                GREENFLAME_PROFILE_SCOPE(
                    "D2DPaint::Draw_annotations_to_rt::HighlighterComposite");
                dc->DrawImage(res.multiply_effect.Get(), highlighter_target_offset,
                              highlighter_rect,
                              D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                              D2D1_COMPOSITE_MODE_SOURCE_OVER);
                drew_multiply = true;
            }
            if (!drew_multiply) {
                // Fallback: plain SOURCE_OVER.
                Draw_freehand_points(rt, res, fh.points, fh.style,
                                     fh.freehand_tip_shape);
            }
            has_prior_annotations = true;
        } else {
            Draw_annotation(rt, res, ann);
            has_prior_annotations = true;
        }
    }

    // draft_stroke_rt held scratch masks, not live_base (Rebuild_annotations_bitmap
    // marks the draft stale). Callers clear effect inputs after EndDraw().
    if (can_multiply) {
        res.draft_stroke_bitmap.Reset();
    }
    return true;
}

void Prune_stale_annotation_bitmaps(D2DOverlayResources &res,
                                    std::span<const core::Annotation> annotations) {
    if (res.obfuscate_bitmaps.empty() && res.text_bitmaps.empty() &&
        res.bubble_bitmaps.empty() && res.freehand_geometries.empty()) {
        return;
    }
    std::vector<uint64_t> live_ids;
    live_ids.reserve(annotations.size());
    for (core::Annotation const &ann : annotations) {
        live_ids.push_back(ann.id);
    }
    std::ranges::sort(live_ids);
    auto const is_stale = [&](auto const &entry) noexcept {
        return !std::ranges::binary_search(live_ids, entry.first);
    };
    std::erase_if(res.obfuscate_bitmaps, is_stale);
    std::erase_if(res.text_bitmaps, is_stale);
    std::erase_if(res.bubble_bitmaps, is_stale);
    std::erase_if(res.freehand_geometries, is_stale);
}

} // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void Rebuild_annotations_bitmap(D2DOverlayResources &res,
                                std::span<const core::Annotation> annotations,
                                std::span<const AnnotationPreviewPatch> patches,
                                std::optional<uint64_t> skip_id) {
    GREENFLAME_PROFILE_SCOPE("D2DPaint::Rebuild_annotations_bitmap");

    if (!res.annotations_rt) {
        return;
    }

    // Highlighters use draft_stroke_rt as scratch, and live_base shows annotations.
    // A commit also ends the stroke: the next draft restarts even when it begins on
    // the previous stroke's first pixel before an empty frame clears the draft.
    res.freehand_draft.live_base_valid = false;
    res.freehand_draft.active = false;
    res.annotations_valid = false;
    res.annotations_source.reset();
    ++res.highlighter_mask_pass;
    res.annotations_rt->BeginDraw();
    res.annotations_rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
    bool const drew_ok =
        Draw_annotations_to_rt(res.annotations_rt.Get(), res, annotations, patches,
                               skip_id, 0, annotations.size());
    if (!drew_ok) {
        res.annotations_bitmap.Reset();
        return;
    }

    HRESULT const hr = res.annotations_rt->EndDraw();
    res.Clear_effect_inputs();
    if (SUCCEEDED(hr) &&
        SUCCEEDED(res.annotations_rt->GetBitmap(
            res.annotations_bitmap.ReleaseAndGetAddressOf())) &&
        res.annotations_bitmap) {
        res.annotations_valid = true;
        res.annotations_empty = annotations.empty() && patches.empty();
        res.annotations_from_edit = false;
        ++res.annotations_generation;
        if (patches.empty() && !skip_id.has_value()) {
            res.annotations_source =
                std::make_shared<const std::vector<core::Annotation>>(
                    annotations.begin(), annotations.end());
            Prune_stale_annotation_bitmaps(res, annotations);
        } else {
            res.annotations_source = nullptr;
        }
    } else {
        res.annotations_bitmap.Reset();
        res.obfuscate_draw_failed = true;
    }
}

void Rebuild_frozen_bitmap(D2DOverlayResources &res, core::RectPx selection,
                           int vd_width, int vd_height) {
    GREENFLAME_PROFILE_SCOPE("D2DPaint::Rebuild_frozen_bitmap");

    // The selection may have changed; live_base dims around it.
    res.freehand_draft.live_base_valid = false;

    if (!res.frozen_rt || !res.screenshot || !res.annotations_bitmap) {
        return;
    }

    // Invalid until drawn: a failed EndDraw must not leave a half-drawn frame marked
    // valid for the old selection.
    res.frozen_valid = false;
    res.frozen_source = res.annotations_source;
    res.edit_cache.frozen_is_edit_start.reset();
    res.frozen_rt->BeginDraw();
    Draw_full_bitmap_1to1(res.frozen_rt.Get(), res.screenshot.Get());

    // Composite committed annotations before dimming so the dim sits on top of them.
    if (!res.annotations_empty) {
        Draw_full_bitmap_1to1(res.frozen_rt.Get(), res.annotations_bitmap.Get());
    }

    if (res.lifted_view.Is_shown()) {
        Draw_selection_dim(res.frozen_rt.Get(), res.solid_brush.Get(), core::RectPx{},
                           vd_width, vd_height);
        if (!selection.Is_empty()) {
            Draw_bitmap_rect(res.frozen_rt.Get(), res.lifted_view.bitmap,
                             res.lifted_view.dest_rect, res.lifted_view.source_rect);
            res.frozen_rt->PushAxisAlignedClip(Rect(selection),
                                               D2D1_ANTIALIAS_MODE_ALIASED);
            if (!res.annotations_empty) {
                Draw_full_bitmap_1to1(res.frozen_rt.Get(),
                                      res.annotations_bitmap.Get());
            }
            res.frozen_rt->PopAxisAlignedClip();
        }
    } else {
        Draw_selection_dim(res.frozen_rt.Get(), res.solid_brush.Get(), selection,
                           vd_width, vd_height);
    }

    HRESULT const hr = res.frozen_rt->EndDraw();
    if (SUCCEEDED(hr) &&
        SUCCEEDED(
            res.frozen_rt->GetBitmap(res.frozen_bitmap.ReleaseAndGetAddressOf())) &&
        res.frozen_bitmap) {
        res.frozen_valid = true;
        res.frozen_selection = selection;
        res.frozen_lifted_view = res.lifted_view;
        ++res.frozen_generation;
    } else {
        res.frozen_bitmap.Reset();
        res.frozen_lifted_view = {};
    }
}

namespace {

// What Prepare work decided for this frame, shared by every target's draw.
struct FramePlan final {
    bool freehand_draft = false;
    bool freehand_restarted = false;
    core::RectPx freehand_baked_bounds = {};
    FreehandDraftLiveParts freehand_live = {};
    bool has_live_annotation_draft = false;
    bool is_steady_state = false;
    // A selection drag, resize or move over the fully dimmed frozen frame.
    bool selection_gesture = false;
    // An annotation edit over the frozen frame of its start: recomposite only
    // edit_clips, the pixels the edit changed.
    bool edit_region = false;
    std::vector<core::RectPx> edit_clips = {};
    // A draft drawn over the frozen frame (Draft_over_frozen), and its cover rects.
    core::Annotation const *frozen_draft = nullptr;
    std::vector<core::RectPx> frozen_draft_clips = {};
};

// A selection drag, resize or move with nothing else going on: no draft, edit,
// modifier preview, lifted window or preview patches. Such a frame is the frozen
// frame built with no selection (everything dimmed) outside the moving selection,
// and the screenshot and annotations inside it.
[[nodiscard]] bool Is_selection_gesture(D2DPaintInput const &input,
                                        bool has_live_annotation_draft) noexcept {
    return (input.dragging || input.handle_dragging || input.move_dragging) &&
           !input.annotation_editing && !input.modifier_preview &&
           !has_live_annotation_draft && input.lifted_window_bitmap == nullptr &&
           input.annotation_patches.empty();
}

// True if rect can touch a pixel of target_rect.
[[nodiscard]] bool Touches(core::RectPx rect, core::RectPx target_rect) noexcept {
    return core::RectPx::Intersect(rect, target_rect).has_value();
}

// False when the live annotation draft cannot touch target_rect, so that target skips
// its draw calls. An obfuscate draft's upload is shared by every target. Text drafts,
// and drafts with no known bounds, always draw.
[[nodiscard]] bool Live_annotation_draft_touches(D2DPaintInput const &input,
                                                 core::RectPx target_rect) noexcept {
    if (input.draft_text_annotation != nullptr || input.draft_annotation == nullptr) {
        return true;
    }
    core::RectPx const bounds = core::Annotation_visual_bounds(*input.draft_annotation);
    if (bounds.Is_empty()) {
        return true;
    }
    core::RectPx const grown =
        core::RectPx::From_ltrb(bounds.left - kFreehandDraftAntialiasMarginPx,
                                bounds.top - kFreehandDraftAntialiasMarginPx,
                                bounds.right + kFreehandDraftAntialiasMarginPx,
                                bounds.bottom + kFreehandDraftAntialiasMarginPx);
    return Touches(grown, target_rect);
}

// The lowest annotation index an edit frame changes: an edited annotation or a preview
// patch. Annotations below it look as they did at the edit's start.
[[nodiscard]] size_t Lowest_edit_index(D2DPaintInput const &input) noexcept {
    size_t lowest = input.annotations.size();
    for (core::AnnotationEditPreview const &preview : input.annotation_edit_previews) {
        lowest = std::min(lowest, preview.index);
    }
    for (AnnotationPreviewPatch const &patch : input.annotation_patches) {
        lowest = std::min(lowest, patch.index);
    }
    return lowest;
}

// An edit frame's annotations_bitmap. With the edit's lower annotations unchanged since
// the last frame, edit_below_bitmap holds them: copy it back and draw only the rest.
// Otherwise draw them, keep a copy, then draw the rest. Without the cache, one pass.
void Draw_annotations_for_edit(D2DOverlayResources &res, D2DPaintInput const &input) {
    if (!res.annotations_rt) {
        return;
    }
    std::span<const core::Annotation> const annotations = input.annotations;
    std::span<const AnnotationPreviewPatch> const patches = input.annotation_patches;
    size_t const below_count = Lowest_edit_index(input);
    bool const split = res.edit_fast_paths && !input.annotation_edit_previews.empty() &&
                       below_count > 0 && res.Ensure_edit_below_bitmap();
    if (!split) {
        Rebuild_annotations_bitmap(res, annotations, patches);
        return;
    }

    res.freehand_draft.live_base_valid = false;
    res.freehand_draft.active = false;
    res.annotations_valid = false;
    ++res.highlighter_mask_pass;
    bool const cached = res.edit_cache.valid && res.annotations_bitmap &&
                        res.edit_cache.below_count == below_count;
    if (cached) {
        if (!res.edit_cache.above_dirty_bounds.Is_empty()) {
            core::RectPx const dirty = res.edit_cache.above_dirty_bounds;
            D2D1_POINT_2U const dst_pt = D2D1::Point2U(static_cast<UINT32>(dirty.left),
                                                       static_cast<UINT32>(dirty.top));
            D2D1_RECT_U const src_rect = D2D1::RectU(
                static_cast<UINT32>(dirty.left), static_cast<UINT32>(dirty.top),
                static_cast<UINT32>(dirty.right), static_cast<UINT32>(dirty.bottom));
            if (FAILED(res.annotations_bitmap->CopyFromBitmap(
                    &dst_pt, res.edit_below_bitmap.Get(), &src_rect))) {
                res.edit_cache = {};
                Rebuild_annotations_bitmap(res, annotations, patches);
                return;
            }
        }
        ++res.edit_stats.below_cache_hits;
    } else {
        res.edit_cache.valid = false;
        res.edit_cache.above_dirty_bounds = {};
        res.annotations_rt->BeginDraw();
        res.annotations_rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
        bool const below_ok =
            Draw_annotations_to_rt(res.annotations_rt.Get(), res, annotations, patches,
                                   std::nullopt, 0, below_count);
        HRESULT const below_hr = below_ok ? res.annotations_rt->EndDraw() : E_FAIL;
        res.Clear_effect_inputs();
        if (!below_ok || FAILED(below_hr) ||
            FAILED(res.annotations_rt->GetBitmap(
                res.annotations_bitmap.ReleaseAndGetAddressOf())) ||
            !res.annotations_bitmap ||
            FAILED(res.edit_below_bitmap->CopyFromBitmap(
                nullptr, res.annotations_bitmap.Get(), nullptr))) {
            Rebuild_annotations_bitmap(res, annotations, patches);
            return;
        }
        res.edit_cache.below_count = below_count;
        res.edit_cache.valid = true;
    }

    D2D1_SIZE_U const rt_size = res.annotations_rt->GetPixelSize();
    core::RectPx const rt_bounds =
        core::RectPx::From_ltrb(0, 0, static_cast<int32_t>(rt_size.width),
                                static_cast<int32_t>(rt_size.height));
    core::RectPx current_above_bounds = {};
    for (size_t i = below_count; i < annotations.size(); ++i) {
        core::Annotation const *effective = &annotations[i];
        for (AnnotationPreviewPatch const &patch : patches) {
            if (patch.index == i) {
                effective = &patch.annotation;
                break;
            }
        }
        core::RectPx const grown =
            Grow_rect_px(core::Annotation_visual_bounds(*effective).Normalized(),
                         kEditDirtyBoundsMarginPx);
        if (std::optional<core::RectPx> const clipped =
                core::RectPx::Clip(grown, rt_bounds);
            clipped.has_value() && !clipped->Is_empty()) {
            current_above_bounds = Union_non_empty(current_above_bounds, *clipped);
        }
    }

    res.annotations_rt->BeginDraw();
    bool const above_ok =
        Draw_annotations_to_rt(res.annotations_rt.Get(), res, annotations, patches,
                               std::nullopt, below_count, annotations.size());
    HRESULT const above_hr = above_ok ? res.annotations_rt->EndDraw() : E_FAIL;
    res.Clear_effect_inputs();
    if (above_ok && SUCCEEDED(above_hr) &&
        SUCCEEDED(res.annotations_rt->GetBitmap(
            res.annotations_bitmap.ReleaseAndGetAddressOf())) &&
        res.annotations_bitmap) {
        res.annotations_valid = true;
        res.annotations_empty = annotations.empty() && patches.empty();
        res.edit_cache.above_dirty_bounds = current_above_bounds;
        ++res.annotations_generation;
    } else {
        res.annotations_bitmap.Reset();
        res.edit_cache.valid = false;
        res.edit_cache.above_dirty_bounds = {};
        res.obfuscate_draw_failed = true;
    }
}

// Whether an edit frame shows the edit's start: every edited annotation is back where
// it began, and every preview patch equals the document's annotation.
[[nodiscard]] bool Edit_frame_shows_start(D2DPaintInput const &input) noexcept {
    for (core::AnnotationEditPreview const &preview : input.annotation_edit_previews) {
        if (preview.index >= input.annotations.size() ||
            input.annotations[preview.index] != preview.annotation_before) {
            return false;
        }
    }
    for (AnnotationPreviewPatch const &patch : input.annotation_patches) {
        if (patch.index >= input.annotations.size() ||
            input.annotations[patch.index] != patch.annotation) {
            return false;
        }
    }
    return true;
}

// Draws an edit frame's annotations_bitmap and records what it shows, without copying
// the document: the frozen frame's record when the frame shows the edit's start (a
// click that moves nothing), else unknown.
void Rebuild_annotations_for_edit(D2DOverlayResources &res,
                                  D2DPaintInput const &input) {
    GREENFLAME_PROFILE_SCOPE("D2DPaint::Rebuild_annotations_for_edit");
    Draw_annotations_for_edit(res, input);
    res.edit_cache.active = true;
    for (AnnotationPreviewPatch const &patch : input.annotation_patches) {
        if (std::holds_alternative<core::ObfuscateAnnotation>(patch.annotation.data) &&
            std::ranges::find(res.edit_cache.patch_ids, patch.annotation.id) ==
                res.edit_cache.patch_ids.end()) {
            res.edit_cache.patch_ids.push_back(patch.annotation.id);
        }
    }
    res.annotations_from_edit = true;
    res.annotations_source =
        res.annotations_valid && res.edit_cache.frozen_is_edit_start.value_or(false) &&
                Edit_frame_shows_start(input)
            ? res.frozen_source
            : nullptr;
}

// The first frame after an edit. The edit may have ended with no action (a drag back
// to the start, a jittery click), so nothing rebuilt annotations_bitmap, which can
// still show the last moved frame. Rebuild it, and the frozen frame, when they do not
// show the document. A frozen frame built from a stale bitmap would keep a ghost, or
// show clear pixels where an obfuscate is, until the next annotation commit.
void End_edit(D2DOverlayResources &res, D2DPaintInput const &input, int vd_width,
              int vd_height) {
    GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::End_edit");
    // Uploads of the edit's preview rasters are no use any more: drop them, even when
    // the edit ended with no action.
    for (uint64_t const id : res.edit_cache.patch_ids) {
        res.obfuscate_bitmaps.erase(id);
    }
    res.edit_cache = {};
    auto const shows_document =
        [&](std::shared_ptr<const std::vector<core::Annotation>> const &source) {
            return source != nullptr && std::ranges::equal(*source, input.annotations);
        };
    if (res.annotations_valid && res.annotations_from_edit &&
        !shows_document(res.annotations_source)) {
        Rebuild_annotations_bitmap(res, input.annotations, input.annotation_patches);
    }
    if (res.frozen_valid && !shows_document(res.frozen_source)) {
        Rebuild_frozen_bitmap(res, res.frozen_selection, vd_width, vd_height);
    }
}

// Whether frozen_bitmap shows the annotations as they were when the edit started: the
// current ones with each edited annotation back at its start state. Only then do the
// frozen frame and this frame differ only where the edit changed something.
[[nodiscard]] bool Frozen_shows_edit_start(D2DOverlayResources const &res,
                                           D2DPaintInput const &input) {
    if (!res.frozen_valid || !res.frozen_bitmap || !res.frozen_source ||
        res.frozen_selection != input.final_selection ||
        res.frozen_lifted_view != Lifted_view(input)) {
        return false;
    }
    std::vector<core::Annotation> const &shown = *res.frozen_source;
    if (shown.size() != input.annotations.size()) {
        return false;
    }
    for (size_t i = 0; i < shown.size(); ++i) {
        core::Annotation const *expected = &input.annotations[i];
        for (core::AnnotationEditPreview const &preview :
             input.annotation_edit_previews) {
            if (preview.index == i) {
                expected = &preview.annotation_before;
            }
        }
        if (shown[i] != *expected) {
            return false;
        }
    }
    return true;
}

// More rects than this and an edit frame recomposites the whole frame instead.
constexpr size_t kMaxEditClips = 32;

// The pixels an edit frame can change against the edit's start: where each edited
// annotation was and is, and each preview obfuscate, grown for antialiasing.
[[nodiscard]] std::vector<core::RectPx>
Edit_changed_rects(D2DPaintInput const &input, int vd_width, int vd_height) {
    std::vector<core::RectPx> rects;
    core::RectPx const desktop = Desktop_rect(vd_width, vd_height);
    auto const add = [&](core::Annotation const &annotation) {
        core::RectPx const bounds =
            core::Annotation_visual_bounds(annotation).Normalized();
        if (bounds.Is_empty()) {
            return;
        }
        core::RectPx const grown =
            core::RectPx::From_ltrb(bounds.left - kFreehandDraftAntialiasMarginPx,
                                    bounds.top - kFreehandDraftAntialiasMarginPx,
                                    bounds.right + kFreehandDraftAntialiasMarginPx,
                                    bounds.bottom + kFreehandDraftAntialiasMarginPx);
        // A preview obfuscate that does not move, and an edited annotation before it
        // has moved, give the same rect twice: recomposite it once.
        if (std::optional<core::RectPx> const clipped =
                core::RectPx::Clip(grown, desktop);
            clipped.has_value() &&
            std::ranges::none_of(rects, [&](core::RectPx const &rect) {
                // A predicate, not find: MSVC's vectorized find rejects this element
                // size under clang-cl.
                return rect == *clipped;
            })) {
            rects.push_back(*clipped);
        }
    };
    for (core::AnnotationEditPreview const &preview : input.annotation_edit_previews) {
        add(preview.annotation_before);
        if (preview.index < input.annotations.size()) {
            add(input.annotations[preview.index]);
        }
    }
    for (AnnotationPreviewPatch const &patch : input.annotation_patches) {
        add(patch.annotation);
        if (patch.index < input.annotations.size()) {
            add(input.annotations[patch.index]);
        }
    }
    return rects;
}

// The once-per-frame work, done before any target draws: the freehand draft and its
// live_base, the edit-time annotation rebuild, and the choice of paint path.
void Prepare_frame(D2DOverlayResources &res, D2DPaintInput const &input, int vd_width,
                   int vd_height, FramePlan &plan) {
    if (input.eyedropper_active) {
        if (!input.annotation_editing && res.edit_cache.active) {
            End_edit(res, input, vd_width, vd_height);
        }
        Clear_draft_stroke_surface(res);
        return;
    }
    plan.freehand_draft = Is_freehand_draft(input);
    plan.has_live_annotation_draft = Has_live_annotation_draft(input);
    if (!input.annotation_editing && res.edit_cache.active) {
        End_edit(res, input, vd_width, vd_height);
    }
    bool const selection_gesture =
        !plan.freehand_draft &&
        Is_selection_gesture(input, plan.has_live_annotation_draft);

    // frozen_bitmap is built for one selection and one lifted window view: none
    // (everything dimmed) during a selection gesture, else final_selection + lifted.
    core::RectPx const frozen_wanted =
        selection_gesture ? core::RectPx{} : input.final_selection;
    LiftedWindowView const input_lifted = Lifted_view(input);
    if (res.frozen_valid &&
        (res.frozen_selection != frozen_wanted ||
         res.frozen_lifted_view != input_lifted) &&
        res.lifted_view == input_lifted) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Rebuild_frozen");
        Rebuild_frozen_bitmap(res, frozen_wanted, vd_width, vd_height);
    }
    bool const frozen_ready = res.frozen_valid && res.frozen_bitmap &&
                              res.frozen_selection == frozen_wanted &&
                              res.frozen_lifted_view == input_lifted;

    {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Update_draft_stroke");
        if (plan.freehand_draft) {
            Prepare_freehand_draft(res, input, plan.freehand_live, vd_width, vd_height,
                                   plan.freehand_baked_bounds, plan.freehand_restarted);
        } else {
            // No stroke, or a one-point brush stroke drawn from its draft annotation.
            Clear_draft_stroke_surface(res);
        }
    }

    // When an annotation edit interaction is active, the annotation under the cursor
    // changes every frame. Rebuild annotations_bitmap with the live state now, before
    // any target's BeginDraw, so the normal blit path gets the correct multiply-blend
    // rendering for highlighters without any mid-frame EndDraw on hwnd_rt.
    if (input.annotation_editing) {
        GREENFLAME_PROFILE_SCOPE(
            "D2DPaint::Paint_d2d_frame::Rebuild_annotations_for_edit");
        if (!res.edit_cache.frozen_is_edit_start.has_value()) {
            res.edit_cache.frozen_is_edit_start = Frozen_shows_edit_start(res, input);
        }
        Rebuild_annotations_for_edit(res, input);
    }

    // Any live annotation draft must be drawn before the dim so the dim sits on top
    // outside the selection: it never takes the steady path. Freehand drafts
    // recomposite around themselves; line, shape and obfuscate drafts over a valid
    // frozen frame draw over it (Draft_over_frozen); any other draft takes the dynamic
    // path.
    plan.selection_gesture = selection_gesture && frozen_ready;
    // An annotation edit with nothing else going on, over the frozen frame of the
    // edit's start, recomposites only what the edit changed.
    if (res.edit_fast_paths && input.annotation_editing &&
        !input.annotation_edit_previews.empty() && !plan.freehand_draft &&
        !plan.has_live_annotation_draft && !input.dragging && !input.handle_dragging &&
        !input.move_dragging && !input.modifier_preview && frozen_ready &&
        res.edit_cache.frozen_is_edit_start.value_or(false)) {
        plan.edit_clips = Edit_changed_rects(input, vd_width, vd_height);
        plan.edit_region = plan.edit_clips.size() <= kMaxEditClips;
        if (plan.edit_region) {
            ++res.edit_stats.region_frames;
        }
    }
    plan.is_steady_state = frozen_ready && !input.dragging && !input.handle_dragging &&
                           !input.move_dragging && !input.annotation_editing &&
                           !input.modifier_preview && !plan.has_live_annotation_draft;
    plan.frozen_draft = plan.freehand_draft ? nullptr : Draft_over_frozen(res, input);
    if (plan.frozen_draft != nullptr) {
        plan.frozen_draft_clips =
            Draft_cover_rects(*plan.frozen_draft, vd_width, vd_height);
        ++res.edit_stats.draft_frames;
    }
}

// Draws the frame's content into rt, which is inside BeginDraw with the world
// transform mapping client pixels into the target. target_rect is the client pixels
// the target shows; draws that cannot touch it are skipped.
void Draw_frame(ID2D1RenderTarget *rt, D2DOverlayResources &res,
                D2DPaintInput const &input, FramePlan const &plan, int vd_width,
                int vd_height, core::RectPx target_rect, IOverlayTopLayer *top_layer) {
    bool const draft_here = Live_annotation_draft_touches(input, target_rect);
    if (input.eyedropper_active) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Eyedropper");
        if (res.screenshot) {
            Draw_full_bitmap_1to1(rt, res.screenshot.Get());
        }
        if (input.lifted_window_bitmap != nullptr &&
            !input.lifted_window_dest_rect.Is_empty() &&
            !input.lifted_window_source_rect.Is_empty()) {
            Draw_bitmap_rect(rt, input.lifted_window_bitmap,
                             input.lifted_window_dest_rect,
                             input.lifted_window_source_rect);
        }
        if (res.annotations_bitmap && !res.annotations_empty) {
            Draw_full_bitmap_1to1(rt, res.annotations_bitmap.Get());
        }
    } else if (plan.freehand_draft) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Freehand_draft");
        // live_base holds everything but the moving end of the stroke; recomposite
        // only around that end. Without live_base, recomposite the whole frame.
        if (res.freehand_draft.live_base_valid && res.draft_stroke_bitmap) {
            // Nearest-neighbor 1:1 copy: a full-surface linear blit rounds differently
            // on very wide desktops.
            Draw_bitmap_pixels_1to1(rt, res.draft_stroke_bitmap.Get(),
                                    Desktop_rect(vd_width, vd_height), vd_width,
                                    vd_height);
            for (core::RectPx const &clip : plan.freehand_live.clips) {
                if (Touches(clip, target_rect)) {
                    Composite_freehand_draft_region(
                        rt, res, input, clip, &plan.freehand_live, vd_width, vd_height);
                }
            }
        } else {
            Composite_freehand_draft_region(rt, res, input,
                                            Desktop_rect(vd_width, vd_height),
                                            &plan.freehand_live, vd_width, vd_height);
        }
    } else if (plan.frozen_draft != nullptr) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Frozen_draft");
        // Every pixel starts from the frozen frame, so a draft that shrank leaves no
        // stale pixels behind.
        Draw_bitmap_pixels_1to1(rt, res.frozen_bitmap.Get(),
                                Desktop_rect(vd_width, vd_height), vd_width, vd_height);
        core::Annotation const &draft = *plan.frozen_draft;
        core::RectPx const restore_rect = Restore_rect(input);
        // Inside the selection the dynamic path ends with screenshot, annotations and
        // the draft, clipped to the selection: the frozen frame is the first two.
        if (draft_here && !restore_rect.Is_empty()) {
            rt->PushAxisAlignedClip(Rect(restore_rect), D2D1_ANTIALIAS_MODE_ALIASED);
            Draw_annotation(rt, res, draft);
            rt->PopAxisAlignedClip();
        }
        // Outside it the draft lies under the dim: recomposite the parts of its cover
        // rects there.
        for (core::RectPx const &clip : plan.frozen_draft_clips) {
            for (core::RectPx const &band :
                 Dim_bands(restore_rect, vd_width, vd_height)) {
                std::optional<core::RectPx> const piece =
                    core::RectPx::Intersect(clip, band);
                if (!piece.has_value() || piece->Is_empty() ||
                    !Touches(*piece, target_rect)) {
                    continue;
                }
                Composite_draft_region(rt, res, input, *piece, vd_width, vd_height,
                                       [&](ID2D1RenderTarget *target, bool) {
                                           Draw_annotation(target, res, draft);
                                       });
            }
        }
    } else if (plan.selection_gesture) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Selection_gesture");
        // Outside the selection: the frozen frame, all dimmed. Inside: screenshot and
        // annotations. Every pixel is drawn once, plus the annotations inside.
        core::RectPx const selection = Restore_rect(input);
        for (core::RectPx const &band : Dim_bands(selection, vd_width, vd_height)) {
            if (!band.Is_empty() && Touches(band, target_rect)) {
                Draw_bitmap_pixels_1to1(rt, res.frozen_bitmap.Get(), band, vd_width,
                                        vd_height);
            }
        }
        if (Touches(selection.Normalized(), target_rect)) {
            Draw_bitmap_pixels_1to1(rt, res.screenshot.Get(), selection, vd_width,
                                    vd_height);
            if (!res.annotations_empty) {
                Draw_bitmap_pixels_1to1(rt, res.annotations_bitmap.Get(), selection,
                                        vd_width, vd_height);
            }
        }
    } else if (plan.edit_region) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Edit_region");
        // The frozen frame of the edit's start, then a recomposite of each rect the
        // edit changed, as the dynamic path draws it there.
        Draw_bitmap_pixels_1to1(rt, res.frozen_bitmap.Get(),
                                Desktop_rect(vd_width, vd_height), vd_width, vd_height);
        for (core::RectPx const &clip : plan.edit_clips) {
            if (Touches(clip, target_rect)) {
                Composite_draft_region(rt, res, input, clip, vd_width, vd_height,
                                       [](ID2D1RenderTarget *, bool) {});
            }
        }
    } else if (plan.is_steady_state) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Steady_state");
        // Fastest path: one GPU blit of the frozen composite, nearest-neighbor 1:1:
        // a full-surface linear blit shifts channel values by 1 on wide desktops.
        if (res.frozen_bitmap) {
            Draw_bitmap_pixels_1to1(rt, res.frozen_bitmap.Get(),
                                    Desktop_rect(vd_width, vd_height), vd_width,
                                    vd_height);
        }
    } else {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Dynamic_frame");
        // Dynamic path: composite content once, then dim outside the selection.
        // Use live_rect while dragging; annotation gestures use final_selection.
        core::RectPx const restore_rect = Restore_rect(input);
        bool const needs_selection_restore =
            input.lifted_window_bitmap != nullptr || plan.has_live_annotation_draft;
        if (res.screenshot) {
            Draw_full_bitmap_1to1(rt, res.screenshot.Get());
        }

        // Composite annotations before dimming so the dim sits on top of them.
        bool const has_annotations = res.annotations_bitmap && !res.annotations_empty;
        if (has_annotations) {
            Draw_full_bitmap_1to1(rt, res.annotations_bitmap.Get());
        }

        // Draft annotations also draw before the dim for the same reason.
        if (plan.has_live_annotation_draft && draft_here) {
            Draw_live_annotation_draft(rt, res, input);
        }

        // Live drafts and lifted windows have distinct blend/background passes.
        // Retain their clipped restore, including large-surface sampling behavior.
        Draw_selection_dim(rt, res.solid_brush.Get(),
                           needs_selection_restore ? core::RectPx{} : restore_rect,
                           vd_width, vd_height);
        if (needs_selection_restore && !restore_rect.Is_empty()) {
            if (input.lifted_window_bitmap != nullptr &&
                !input.lifted_window_dest_rect.Is_empty() &&
                !input.lifted_window_source_rect.Is_empty()) {
                Draw_bitmap_rect(rt, input.lifted_window_bitmap,
                                 input.lifted_window_dest_rect,
                                 input.lifted_window_source_rect);
            } else if (res.screenshot) {
                Draw_bitmap_pixels_1to1(rt, res.screenshot.Get(), restore_rect,
                                        vd_width, vd_height);
            }
        }
        if (needs_selection_restore && !restore_rect.Is_empty()) {
            rt->PushAxisAlignedClip(Rect(restore_rect), D2D1_ANTIALIAS_MODE_ALIASED);
            if (has_annotations) {
                Draw_full_bitmap_1to1(rt, res.annotations_bitmap.Get());
            }
            if (plan.has_live_annotation_draft && draft_here) {
                Draw_live_annotation_draft(rt, res, input);
            }
            rt->PopAxisAlignedClip();
        }
    }

    // Draft visuals were already composited above (freehand, frozen draft or dynamic
    // path); skip them here so Draw_live_layer does not draw them again on top of the
    // dim.
    {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Live_layer");
        Draw_live_layer(rt, res, input, vd_width, vd_height,
                        /*draw_annotation_draft=*/!plan.has_live_annotation_draft);
    }

    if (top_layer != nullptr && top_layer->Is_visible()) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Top_layer");
        (void)top_layer->Paint_d2d(rt, res.dwrite_factory.Get(), res.solid_brush.Get());
    }
}

[[nodiscard]] core::RectPx
Compute_cursor_preview_bounds(D2DPaintInput const &input) noexcept {
    core::RectPx bounds = {};
    int32_t const cx = input.cursor_client_px.x;
    int32_t const cy = input.cursor_client_px.y;
    if (input.brush_cursor_preview_width_px.has_value()) {
        int32_t const r = std::max<int32_t>(core::StrokeStyle::kMinWidthPx,
                                            *input.brush_cursor_preview_width_px) /
                              2 +
                          kEditDirtyBoundsMarginPx * 2;
        bounds = Union_non_empty(
            bounds, core::RectPx::From_ltrb(cx - r, cy - r, cx + r, cy + r));
    }
    if (input.square_cursor_preview_width_px.has_value()) {
        int32_t const r = std::max<int32_t>(core::StrokeStyle::kMinWidthPx,
                                            *input.square_cursor_preview_width_px) /
                              2 +
                          kEditDirtyBoundsMarginPx * 2;
        bounds = Union_non_empty(
            bounds, core::RectPx::From_ltrb(cx - r, cy - r, cx + r, cy + r));
    }
    if (input.arrow_cursor_preview.has_value() &&
        input.arrow_cursor_preview->mode != core::LineArrowMode::None) {
        float const w = static_cast<float>(std::max<int32_t>(
            core::StrokeStyle::kMinWidthPx, input.arrow_cursor_preview->width_px));
        float const head_len =
            kArrowBaseLength + w * (kArrowLengthPerStroke - kArrowOverlapPerStroke);
        float const head_half = (kArrowBaseWidth + w * kArrowWidthPerStroke) / 2.f;
        int32_t const pad = kEditDirtyBoundsMarginPx * 2;
        int32_t const arm_reach =
            static_cast<int32_t>(std::ceil(head_len * (1.f + kArrowCursorStubRatio))) +
            pad;
        int32_t const vert_reach = static_cast<int32_t>(std::ceil(head_half)) + pad;
        int32_t left_reach = pad;
        int32_t right_reach = pad;
        if (input.arrow_cursor_preview->mode == core::LineArrowMode::End) {
            left_reach = arm_reach;
        } else if (input.arrow_cursor_preview->mode == core::LineArrowMode::Start) {
            right_reach = arm_reach;
        } else {
            left_reach = arm_reach;
            right_reach = arm_reach;
        }
        bounds = Union_non_empty(
            bounds, core::RectPx::From_ltrb(cx - left_reach, cy - vert_reach,
                                            cx + right_reach, cy + vert_reach));
    }
    if (input.text_cursor_preview_style.has_value()) {
        int32_t const reach =
            std::max<int32_t>(input.text_cursor_preview_style->point_size * 2, 32) +
            kDraftTextDirtyPaddingPx;
        bounds =
            Union_non_empty(bounds, core::RectPx::From_ltrb(cx - reach, cy - reach,
                                                            cx + reach, cy + reach));
    }
    if (!bounds.Is_empty() && !input.final_selection.Is_empty()) {
        bounds = core::RectPx::Clip(bounds, input.final_selection.Normalized())
                     .value_or(core::RectPx{});
    }
    return bounds;
}

[[nodiscard]] core::RectPx
Compute_draft_text_bounds(D2DOverlayResources const &res,
                          D2DPaintInput const &input) noexcept {
    if (input.draft_text_annotation == nullptr) {
        return {};
    }
    core::RectPx bounds = input.draft_text_caret_rect;
    for (core::RectPx const &sel : input.draft_text_selection_rects) {
        bounds = Union_non_empty(bounds, sel);
    }
    core::PointPx const origin = input.draft_text_annotation->origin;
    if (res.draft_text_cache.layout_valid) {
        int32_t const w =
            static_cast<int32_t>(std::ceil(res.draft_text_cache.layout_width));
        int32_t const h =
            static_cast<int32_t>(std::ceil(res.draft_text_cache.layout_height));
        core::RectPx const text_box = core::RectPx::From_ltrb(
            origin.x - kDraftTextDirtyPaddingPx, origin.y - kDraftTextDirtyPaddingPx,
            origin.x + w + kDraftTextDirtyPaddingPx,
            origin.y + h + kDraftTextDirtyPaddingPx);
        bounds = Union_non_empty(bounds, text_box);
    }
    return bounds;
}

[[nodiscard]] core::RectPx Compute_wheel_dirty_bounds(core::PointPx center) noexcept {
    int32_t const r = static_cast<int32_t>(std::ceil(
        static_cast<float>(core::kSelectionWheelOuterDiameterPx) / 2.f +
        core::kSelectionWheelHoverOuterInflationPx + core::kCustomWheelTabGapPx +
        core::kCustomWheelTabThicknessPx + core::kCustomWheelTabHoverOuterInflationPx +
        kWheelDirtyExtraMarginPx));
    return core::RectPx::From_ltrb(center.x - r, center.y - r, center.x + r,
                                   center.y + r);
}

[[nodiscard]] D2DOverlayResources::LastFrameSnapshot
Build_frame_snapshot(D2DOverlayResources const &res, D2DPaintInput const &input,
                     FramePlan const &plan, int vd_width, int vd_height,
                     IOverlayTopLayer const *top_layer) {
    D2DOverlayResources::LastFrameSnapshot snap{};
    snap.valid = true;
    snap.vd_width = vd_width;
    snap.vd_height = vd_height;
    snap.screenshot_generation = res.screenshot_generation;
    snap.annotations_generation = res.annotations_generation;
    snap.frozen_generation = res.frozen_generation;
    snap.lifted_view = Lifted_view(input);
    snap.top_layer_visible = top_layer != nullptr && top_layer->Is_visible();
    snap.eyedropper_active = input.eyedropper_active;
    snap.eyedropper_sampled_color = input.eyedropper_sampled_color;
    snap.final_selection = input.final_selection;
    snap.live_rect = input.live_rect;
    snap.annotation_selection_live_rect = input.annotation_selection_live_rect;
    snap.dragging = input.dragging;
    snap.handle_dragging = input.handle_dragging;
    snap.move_dragging = input.move_dragging;
    snap.modifier_preview = input.modifier_preview;
    snap.annotation_editing = input.annotation_editing;
    snap.annotation_selection_dragging = input.annotation_selection_dragging;
    snap.show_cursor_guides = input.final_selection.Is_empty() &&
                              !input.handle_dragging && !input.move_dragging &&
                              !input.modifier_preview;
    snap.show_selection_size_side_labels = input.show_selection_size_side_labels;
    snap.show_selection_size_center_label = input.show_selection_size_center_label;
    snap.show_offscreen_capture_note = input.show_offscreen_capture_note;
    snap.selection_size_override = input.selection_size_override;
    snap.cursor_client_px = input.cursor_client_px;
    core::PointPx const raw_guide =
        input.dragging && input.selection_drag_corner_guide_px.has_value()
            ? *input.selection_drag_corner_guide_px
            : input.cursor_client_px;
    snap.guide_point_px = {
        std::clamp(raw_guide.x, 0, std::max(0, vd_width - 1)),
        std::clamp(raw_guide.y, 0, std::max(0, vd_height - 1)),
    };
    snap.highlight_handle = input.highlight_handle;
    snap.selected_annotation_bounds = input.selected_annotation_bounds;
    snap.selected_annotation_id =
        input.selected_annotation != nullptr ? input.selected_annotation->id : 0;
    snap.highlighted_line_control_point_index =
        input.highlighted_line_control_point_index;
    snap.line_rail_preview_px = input.line_rail_preview_px;
    if (input.selected_annotation != nullptr) {
        if (core::LineAnnotation const *const line =
                std::get_if<core::LineAnnotation>(&input.selected_annotation->data);
            line != nullptr) {
            constexpr uint64_t fnv_offset = 14695981039346656037ull;
            constexpr uint64_t fnv_prime = 1099511628211ull;
            uint64_t hash = fnv_offset;
            hash ^= static_cast<uint64_t>(line->control_points.size());
            hash *= fnv_prime;
            for (core::PointPx const &pt : line->control_points) {
                hash ^= static_cast<uint64_t>(static_cast<uint32_t>(pt.x));
                hash *= fnv_prime;
                hash ^= static_cast<uint64_t>(static_cast<uint32_t>(pt.y));
                hash *= fnv_prime;
            }
            snap.selected_line_control_points_hash = hash;
        }
    }
    snap.marquee_phase_px = input.selected_annotation_marquee_phase_px;
    snap.brush_cursor_preview_width_px = input.brush_cursor_preview_width_px;
    snap.square_cursor_preview_width_px = input.square_cursor_preview_width_px;
    if (input.arrow_cursor_preview.has_value()) {
        snap.arrow_cursor_preview_width_px = input.arrow_cursor_preview->width_px;
        snap.arrow_cursor_preview_mode = input.arrow_cursor_preview->mode;
    }
    snap.has_text_cursor_preview = input.text_cursor_preview_style.has_value();
    snap.cursor_preview_bounds = Compute_cursor_preview_bounds(input);
    snap.toolbar_buttons.reserve(input.toolbar_buttons.size());
    for (size_t i = 0; i < input.toolbar_buttons.size(); ++i) {
        IOverlayButton const *const btn = input.toolbar_buttons[i];
        ID2D1Bitmap *const glyph = (i < input.toolbar_button_glyphs.size())
                                       ? input.toolbar_button_glyphs[i]
                                       : nullptr;
        uint8_t const inline_group = (i < input.toolbar_button_inline_groups.size())
                                         ? input.toolbar_button_inline_groups[i]
                                         : core::kNoInlineToolbarGroup;
        if (btn != nullptr) {
            snap.toolbar_buttons.push_back({
                .glyph = glyph,
                .bounds = btn->Bounds(),
                .inline_group = inline_group,
                .hovered = btn->Is_hovered(),
                .active = btn->Is_active(),
                .pressed = btn->Is_pressed(),
            });
        }
    }
    snap.toolbar_tooltip_text.assign(input.toolbar_tooltip_text);
    snap.hovered_toolbar_bounds = input.hovered_toolbar_bounds;
    if (input.property_pill != nullptr && input.property_pill->visible) {
        snap.property_pill = *input.property_pill;
    }
    snap.property_pill_hovered_item = input.property_pill_hovered_item;
    if (input.swatch_strip != nullptr && input.swatch_strip->visible) {
        snap.swatch_strip = *input.swatch_strip;
    }
    snap.swatch_strip_hovered_item = input.swatch_strip_hovered_item;
    if (input.font_dropdown != nullptr && input.font_dropdown->visible) {
        snap.font_dropdown = *input.font_dropdown;
    }
    snap.show_selection_wheel = input.show_selection_wheel;
    snap.selection_wheel_center_px = input.selection_wheel_center_px;
    snap.selection_wheel_segment_count = input.selection_wheel_colors.size();
    snap.selection_wheel_selected_segment = input.selection_wheel_selected_segment;
    snap.selection_wheel_hovered_segment = input.selection_wheel_hovered_segment;
    snap.selection_wheel_has_custom_tabs = input.selection_wheel_has_custom_tabs;
    snap.custom_wheel_hovered_tab = input.custom_wheel_hovered_tab;
    snap.selection_wheel_colors_hash = Hash_color_span(input.selection_wheel_colors);
    snap.hovered_line_arrow_cap = input.hovered_line_arrow_cap;
    snap.line_arrow_cap_clamp_bounds = input.line_arrow_cap_clamp_bounds;
    snap.had_freehand_draft = plan.freehand_draft;
    snap.freehand_live_clips = plan.freehand_live.clips;
    snap.had_frozen_draft = plan.frozen_draft != nullptr;
    snap.frozen_draft_clips = plan.frozen_draft_clips;
    snap.had_edit_region = plan.edit_region;
    snap.edit_clips = plan.edit_clips;
    snap.had_dynamic_draft = plan.has_live_annotation_draft && !plan.freehand_draft &&
                             plan.frozen_draft == nullptr &&
                             input.draft_text_annotation == nullptr;
    if (snap.had_dynamic_draft && input.draft_annotation != nullptr) {
        snap.draft_annotation_bounds = Antialiased_desktop_bounds(
            core::Annotation_visual_bounds(*input.draft_annotation).Normalized(),
            vd_width, vd_height);
    }
    snap.had_draft_text = input.draft_text_annotation != nullptr;
    if (input.draft_text_annotation != nullptr) {
        snap.draft_text_origin = input.draft_text_annotation->origin;
        snap.draft_text_point_size = input.draft_text_annotation->base_style.point_size;
        snap.draft_text_color = input.draft_text_annotation->base_style.color;
        snap.draft_text_font_family.assign(Resolve_text_font_family(
            input.draft_text_annotation->base_style, input.preset_font_families));
        snap.draft_text_runs = input.draft_text_annotation->runs;
        snap.draft_text_selection_rects = input.draft_text_selection_rects;
        snap.draft_text_spell_errors = input.draft_text_spell_errors;
        snap.draft_text_caret_rect = input.draft_text_caret_rect;
        snap.draft_text_insert_mode = input.draft_text_insert_mode;
        snap.draft_text_blink_visible = input.draft_text_blink_visible;
        snap.draft_text_bounds = Compute_draft_text_bounds(res, input);
    }
    return snap;
}

[[nodiscard]] std::vector<bool>
Compute_dirty_targets(D2DOverlayResources const &res, FramePlan const &plan,
                      D2DOverlayResources::LastFrameSnapshot const &cur) {
    std::vector<bool> dirty(res.targets.size(), false);
    auto const mark_all = [&]() { std::ranges::fill(dirty, true); };
    auto const mark_rect = [&](core::RectPx rect) {
        if (rect.Is_empty()) {
            return;
        }
        core::RectPx const norm = rect.Normalized();
        for (size_t i = 0; i < res.targets.size(); ++i) {
            if (!dirty[i] && Touches(norm, res.targets[i].rect_client)) {
                dirty[i] = true;
            }
        }
    };

    // Always render offscreen targets and targets that have not presented yet.
    for (size_t i = 0; i < res.targets.size(); ++i) {
        if (!res.targets[i].swap_chain || !res.targets[i].presented_once) {
            dirty[i] = true;
        }
    }

    D2DOverlayResources::LastFrameSnapshot const &prev = res.last_frame_snapshot;
    if (!prev.valid || prev.vd_width != cur.vd_width ||
        prev.vd_height != cur.vd_height ||
        prev.screenshot_generation != cur.screenshot_generation ||
        prev.lifted_view != cur.lifted_view || prev.top_layer_visible ||
        cur.top_layer_visible || prev.eyedropper_active != cur.eyedropper_active ||
        prev.final_selection != cur.final_selection || prev.dragging != cur.dragging ||
        prev.handle_dragging != cur.handle_dragging ||
        prev.move_dragging != cur.move_dragging ||
        prev.modifier_preview != cur.modifier_preview ||
        prev.annotation_editing != cur.annotation_editing ||
        prev.annotation_selection_dragging != cur.annotation_selection_dragging ||
        prev.show_cursor_guides != cur.show_cursor_guides ||
        prev.show_selection_size_side_labels != cur.show_selection_size_side_labels ||
        prev.show_selection_size_center_label != cur.show_selection_size_center_label ||
        prev.show_offscreen_capture_note != cur.show_offscreen_capture_note ||
        prev.selection_size_override != cur.selection_size_override) {
        mark_all();
        return dirty;
    }

    // Frozen / annotations base changes.
    if (prev.frozen_generation != cur.frozen_generation) {
        mark_all();
        return dirty;
    }
    if (prev.annotations_generation != cur.annotations_generation) {
        if (cur.had_edit_region && (prev.had_edit_region || !prev.annotation_editing)) {
            for (core::RectPx const &r : prev.edit_clips) {
                mark_rect(r);
            }
            for (core::RectPx const &r : cur.edit_clips) {
                mark_rect(r);
            }
        } else {
            mark_all();
            return dirty;
        }
    } else if (prev.had_edit_region != cur.had_edit_region) {
        for (core::RectPx const &r : prev.edit_clips) {
            mark_rect(r);
        }
        for (core::RectPx const &r : cur.edit_clips) {
            mark_rect(r);
        }
    }

    // Freehand draft.
    if (prev.had_freehand_draft != cur.had_freehand_draft ||
        (cur.had_freehand_draft &&
         (plan.freehand_restarted || !res.freehand_draft.live_base_valid))) {
        mark_all();
        return dirty;
    }
    if (cur.had_freehand_draft) {
        mark_rect(plan.freehand_baked_bounds);
        for (core::RectPx const &r : prev.freehand_live_clips) {
            mark_rect(r);
        }
        for (core::RectPx const &r : cur.freehand_live_clips) {
            mark_rect(r);
        }
    }

    // Frozen draft (line/rect/ellipse/obfuscate over frozen bitmap).
    if (prev.had_frozen_draft || cur.had_frozen_draft) {
        for (core::RectPx const &r : prev.frozen_draft_clips) {
            mark_rect(r);
        }
        for (core::RectPx const &r : cur.frozen_draft_clips) {
            mark_rect(r);
        }
    }

    // Other non-text dynamic draft (e.g., bubble draft).
    if (prev.had_dynamic_draft || cur.had_dynamic_draft) {
        if ((prev.had_dynamic_draft && prev.draft_annotation_bounds.Is_empty()) ||
            (cur.had_dynamic_draft && cur.draft_annotation_bounds.Is_empty())) {
            mark_all();
            return dirty;
        }
        mark_rect(prev.draft_annotation_bounds);
        mark_rect(cur.draft_annotation_bounds);
    }

    // Draft text annotation.
    if (prev.had_draft_text != cur.had_draft_text) {
        mark_all();
        return dirty;
    }
    if (cur.had_draft_text) {
        bool const text_changed =
            prev.draft_text_origin != cur.draft_text_origin ||
            prev.draft_text_point_size != cur.draft_text_point_size ||
            prev.draft_text_color != cur.draft_text_color ||
            prev.draft_text_font_family != cur.draft_text_font_family ||
            prev.draft_text_runs != cur.draft_text_runs ||
            prev.draft_text_selection_rects != cur.draft_text_selection_rects ||
            prev.draft_text_spell_errors != cur.draft_text_spell_errors ||
            prev.draft_text_caret_rect != cur.draft_text_caret_rect ||
            prev.draft_text_insert_mode != cur.draft_text_insert_mode ||
            prev.draft_text_blink_visible != cur.draft_text_blink_visible;
        if (text_changed) {
            if (prev.draft_text_bounds.Is_empty() || cur.draft_text_bounds.Is_empty()) {
                mark_all();
                return dirty;
            }
            mark_rect(prev.draft_text_bounds);
            mark_rect(cur.draft_text_bounds);
        }
    }

    // Live selection drag/resize/move rect + border/dimension labels.
    if (prev.live_rect != cur.live_rect) {
        mark_rect(Grow_rect_px(prev.live_rect, kSelectionChromeDirtyMarginPx));
        mark_rect(Grow_rect_px(cur.live_rect, kSelectionChromeDirtyMarginPx));
    }

    // Eyedropper mode (undimmed view + crosshair + magnifier + hex tooltip).
    if (cur.eyedropper_active) {
        if (prev.cursor_client_px != cur.cursor_client_px ||
            prev.eyedropper_sampled_color != cur.eyedropper_sampled_color) {
            mark_rect(core::RectPx::From_ltrb(0, prev.cursor_client_px.y, cur.vd_width,
                                              prev.cursor_client_px.y + 1));
            mark_rect(core::RectPx::From_ltrb(0, cur.cursor_client_px.y, cur.vd_width,
                                              cur.cursor_client_px.y + 1));
            mark_rect(core::RectPx::From_ltrb(prev.cursor_client_px.x, 0,
                                              prev.cursor_client_px.x + 1,
                                              cur.vd_height));
            mark_rect(core::RectPx::From_ltrb(
                cur.cursor_client_px.x, 0, cur.cursor_client_px.x + 1, cur.vd_height));
            mark_rect(core::RectPx::From_ltrb(
                prev.cursor_client_px.x - kCursorGuideDirtyRadiusPx,
                prev.cursor_client_px.y - kCursorGuideDirtyRadiusPx,
                prev.cursor_client_px.x + kCursorGuideDirtyRadiusPx,
                prev.cursor_client_px.y + kCursorGuideDirtyRadiusPx));
            mark_rect(core::RectPx::From_ltrb(
                cur.cursor_client_px.x - kCursorGuideDirtyRadiusPx,
                cur.cursor_client_px.y - kCursorGuideDirtyRadiusPx,
                cur.cursor_client_px.x + kCursorGuideDirtyRadiusPx,
                cur.cursor_client_px.y + kCursorGuideDirtyRadiusPx));
        }
        return dirty;
    }

    // Pre-selection cursor guides (crosshair + coord tooltip + magnifier).
    if (cur.show_cursor_guides) {
        if (!cur.dragging && prev.cursor_client_px != cur.cursor_client_px) {
            mark_rect(core::RectPx::From_ltrb(0, prev.cursor_client_px.y, cur.vd_width,
                                              prev.cursor_client_px.y + 1));
            mark_rect(core::RectPx::From_ltrb(0, cur.cursor_client_px.y, cur.vd_width,
                                              cur.cursor_client_px.y + 1));
            mark_rect(core::RectPx::From_ltrb(prev.cursor_client_px.x, 0,
                                              prev.cursor_client_px.x + 1,
                                              cur.vd_height));
            mark_rect(core::RectPx::From_ltrb(
                cur.cursor_client_px.x, 0, cur.cursor_client_px.x + 1, cur.vd_height));
            mark_rect(core::RectPx::From_ltrb(
                prev.cursor_client_px.x - kCursorGuideDirtyRadiusPx,
                prev.cursor_client_px.y - kCursorGuideDirtyRadiusPx,
                prev.cursor_client_px.x + kCursorGuideDirtyRadiusPx,
                prev.cursor_client_px.y + kCursorGuideDirtyRadiusPx));
            mark_rect(core::RectPx::From_ltrb(
                cur.cursor_client_px.x - kCursorGuideDirtyRadiusPx,
                cur.cursor_client_px.y - kCursorGuideDirtyRadiusPx,
                cur.cursor_client_px.x + kCursorGuideDirtyRadiusPx,
                cur.cursor_client_px.y + kCursorGuideDirtyRadiusPx));
        }
        if (prev.guide_point_px != cur.guide_point_px) {
            mark_rect(core::RectPx::From_ltrb(
                prev.guide_point_px.x - kCursorGuideDirtyRadiusPx,
                prev.guide_point_px.y - kCursorGuideDirtyRadiusPx,
                prev.guide_point_px.x + kCursorGuideDirtyRadiusPx,
                prev.guide_point_px.y + kCursorGuideDirtyRadiusPx));
            mark_rect(core::RectPx::From_ltrb(
                cur.guide_point_px.x - kCursorGuideDirtyRadiusPx,
                cur.guide_point_px.y - kCursorGuideDirtyRadiusPx,
                cur.guide_point_px.x + kCursorGuideDirtyRadiusPx,
                cur.guide_point_px.y + kCursorGuideDirtyRadiusPx));
        }
    }

    // Border highlight handle.
    if (prev.highlight_handle != cur.highlight_handle) {
        core::RectPx const disp_sel = (cur.dragging || cur.handle_dragging ||
                                       cur.move_dragging || cur.modifier_preview)
                                          ? cur.live_rect
                                          : cur.final_selection;
        mark_rect(Grow_rect_px(disp_sel, kHandleHighlightDirtyMarginPx));
    }

    // Selected annotation marquee + handles + endpoint arrow caps + marquee rect.
    if (prev.selected_annotation_bounds != cur.selected_annotation_bounds ||
        prev.selected_annotation_id != cur.selected_annotation_id ||
        prev.selected_line_control_points_hash !=
            cur.selected_line_control_points_hash ||
        prev.highlighted_line_control_point_index !=
            cur.highlighted_line_control_point_index ||
        prev.hovered_line_arrow_cap != cur.hovered_line_arrow_cap ||
        prev.line_arrow_cap_clamp_bounds != cur.line_arrow_cap_clamp_bounds ||
        (cur.selected_annotation_bounds.has_value() &&
         prev.marquee_phase_px != cur.marquee_phase_px)) {
        int32_t const handle_margin =
            core::kLineArrowCapOffsetPx + core::kLineArrowCapDiameterPx;
        if (prev.selected_annotation_bounds.has_value()) {
            mark_rect(Grow_rect_px(*prev.selected_annotation_bounds, handle_margin));
        }
        if (cur.selected_annotation_bounds.has_value()) {
            mark_rect(Grow_rect_px(*cur.selected_annotation_bounds, handle_margin));
        }
    }
    if (prev.line_rail_preview_px != cur.line_rail_preview_px) {
        auto const mark_rail = [&](std::optional<core::PointPx> pt) {
            if (!pt.has_value()) {
                return;
            }
            int32_t const r = core::kSplineRailPreviewOuterRadiusPx + 2;
            mark_rect(
                core::RectPx::From_ltrb(pt->x - r, pt->y - r, pt->x + r, pt->y + r));
        };
        mark_rail(prev.line_rail_preview_px);
        mark_rail(cur.line_rail_preview_px);
    }
    if (prev.annotation_selection_live_rect != cur.annotation_selection_live_rect ||
        (cur.annotation_selection_dragging &&
         prev.marquee_phase_px != cur.marquee_phase_px)) {
        mark_rect(Grow_rect_px(prev.annotation_selection_live_rect,
                               kEditDirtyBoundsMarginPx));
        mark_rect(
            Grow_rect_px(cur.annotation_selection_live_rect, kEditDirtyBoundsMarginPx));
    }

    // Cursor previews.
    bool const preview_changed =
        prev.brush_cursor_preview_width_px != cur.brush_cursor_preview_width_px ||
        prev.square_cursor_preview_width_px != cur.square_cursor_preview_width_px ||
        prev.arrow_cursor_preview_width_px != cur.arrow_cursor_preview_width_px ||
        prev.arrow_cursor_preview_mode != cur.arrow_cursor_preview_mode ||
        prev.has_text_cursor_preview != cur.has_text_cursor_preview ||
        prev.cursor_preview_bounds != cur.cursor_preview_bounds;
    if (preview_changed) {
        mark_rect(prev.cursor_preview_bounds);
        mark_rect(cur.cursor_preview_bounds);
    }

    // Toolbar buttons + tooltip.
    if (prev.toolbar_buttons != cur.toolbar_buttons ||
        prev.toolbar_tooltip_text != cur.toolbar_tooltip_text ||
        prev.hovered_toolbar_bounds != cur.hovered_toolbar_bounds) {
        for (auto const &btn : prev.toolbar_buttons) {
            mark_rect(Grow_rect_px(btn.bounds, kToolbarButtonDirtyMarginPx));
        }
        for (auto const &btn : cur.toolbar_buttons) {
            mark_rect(Grow_rect_px(btn.bounds, kToolbarButtonDirtyMarginPx));
        }
        auto const mark_tooltip = [&](std::optional<core::RectPx> const &anchor) {
            if (!anchor.has_value()) {
                return;
            }
            mark_rect(
                core::RectPx::From_ltrb(anchor->left - kToolbarTooltipDirtyHalfWidthPx,
                                        anchor->top - kToolbarTooltipDirtyHeightPx,
                                        anchor->right + kToolbarTooltipDirtyHalfWidthPx,
                                        anchor->bottom + kToolbarTooltipDirtyHeightPx));
        };
        mark_tooltip(prev.hovered_toolbar_bounds);
        mark_tooltip(cur.hovered_toolbar_bounds);
    }

    // Property pill, swatch strip, and font dropdown.
    if (prev.property_pill != cur.property_pill ||
        prev.property_pill_hovered_item != cur.property_pill_hovered_item) {
        if (prev.property_pill.visible) {
            mark_rect(
                Grow_rect_px(prev.property_pill.bounds, kPropertyUiDirtyMarginPx));
        }
        if (cur.property_pill.visible) {
            mark_rect(Grow_rect_px(cur.property_pill.bounds, kPropertyUiDirtyMarginPx));
        }
    }
    if (prev.swatch_strip != cur.swatch_strip ||
        prev.swatch_strip_hovered_item != cur.swatch_strip_hovered_item) {
        if (prev.swatch_strip.visible) {
            mark_rect(Grow_rect_px(prev.swatch_strip.bounds, kPropertyUiDirtyMarginPx));
        }
        if (cur.swatch_strip.visible) {
            mark_rect(Grow_rect_px(cur.swatch_strip.bounds, kPropertyUiDirtyMarginPx));
        }
    }
    if (prev.font_dropdown != cur.font_dropdown) {
        if (prev.font_dropdown.visible) {
            mark_rect(
                Grow_rect_px(prev.font_dropdown.bounds, kPropertyUiDirtyMarginPx));
        }
        if (cur.font_dropdown.visible) {
            mark_rect(Grow_rect_px(cur.font_dropdown.bounds, kPropertyUiDirtyMarginPx));
        }
    }
    if (prev.show_selection_wheel || cur.show_selection_wheel) {
        bool const wheel_changed =
            prev.show_selection_wheel != cur.show_selection_wheel ||
            prev.selection_wheel_center_px != cur.selection_wheel_center_px ||
            prev.selection_wheel_segment_count != cur.selection_wheel_segment_count ||
            prev.selection_wheel_selected_segment !=
                cur.selection_wheel_selected_segment ||
            prev.selection_wheel_hovered_segment !=
                cur.selection_wheel_hovered_segment ||
            prev.selection_wheel_has_custom_tabs !=
                cur.selection_wheel_has_custom_tabs ||
            prev.custom_wheel_hovered_tab != cur.custom_wheel_hovered_tab ||
            prev.selection_wheel_colors_hash != cur.selection_wheel_colors_hash;
        if (wheel_changed) {
            if (prev.show_selection_wheel) {
                mark_rect(Compute_wheel_dirty_bounds(prev.selection_wheel_center_px));
            }
            if (cur.show_selection_wheel) {
                mark_rect(Compute_wheel_dirty_bounds(cur.selection_wheel_center_px));
            }
        }
    }

    return dirty;
}

} // namespace

D2DFrameStatus Paint_d2d_frame(D2DOverlayResources &res, D2DPaintInput const &input,
                               int vd_width, int vd_height, IOverlayTopLayer *top_layer,
                               DWORD wait_timeout_ms) {
    GREENFLAME_PROFILE_FUNCTION();

    if (!res.hwnd_rt || res.targets.empty()) {
        return D2DFrameStatus::Ok;
    }

    FramePlan plan{};
    Prepare_frame(res, input, vd_width, vd_height, plan);
    // A cache drawn without one of its obfuscates must not reach the screen, now or
    // in a paint before the close is processed: drop the caches too.
    if (res.obfuscate_draw_failed) {
        res.obfuscate_draw_failed = false;
        res.Invalidate_annotations();
        res.Clear_annotation_bitmap_caches();
        res.last_frame_snapshot = {};
        return D2DFrameStatus::DrawFailed;
    }

    bool const track_dirty_targets =
        res.targets.size() > 1 &&
        std::ranges::any_of(res.targets, [](D2DSurfaceTarget const &t) noexcept {
            return t.swap_chain != nullptr;
        });
    D2DOverlayResources::LastFrameSnapshot frame_snapshot{};
    std::vector<bool> dirty_targets(res.targets.size(), true);
    if (track_dirty_targets) {
        frame_snapshot =
            Build_frame_snapshot(res, input, plan, vd_width, vd_height, top_layer);
        dirty_targets = Compute_dirty_targets(res, plan, frame_snapshot);
    }

    // Frame-latency throttle: with FRAME_LATENCY_WAITABLE_OBJECT and max latency 1,
    // wait ONLY on the dirty targets' waitables so an untouched 60 Hz secondary monitor
    // never throttles a higher-refresh active monitor.
    std::vector<HANDLE> waitables;
    bool any_dirty = false;
    for (size_t i = 0; i < res.targets.size(); ++i) {
        if (!dirty_targets[i]) {
            continue;
        }
        any_dirty = true;
        if (res.targets[i].frame_latency_waitable != nullptr) {
            waitables.push_back(res.targets[i].frame_latency_waitable);
        }
    }
    res.last_frame_wait_qpc = 0;
    if (!any_dirty) {
        return D2DFrameStatus::Ok;
    }
    if (!waitables.empty()) {
        GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Wait_frame_latency");
        LARGE_INTEGER wait_start{};
        (void)QueryPerformanceCounter(&wait_start);
        DWORD const wait =
            WaitForMultipleObjectsEx(static_cast<DWORD>(waitables.size()),
                                     waitables.data(), TRUE, wait_timeout_ms, FALSE);
        LARGE_INTEGER wait_end{};
        (void)QueryPerformanceCounter(&wait_end);
        res.last_frame_wait_qpc = wait_end.QuadPart - wait_start.QuadPart;
        if (wait == WAIT_TIMEOUT) {
            return D2DFrameStatus::WaitTimedOut;
        }
        if (wait == WAIT_FAILED) {
            res.last_frame_snapshot = {};
            return D2DFrameStatus::DrawFailed;
        }
    }

    for (size_t i = 0; i < res.targets.size(); ++i) {
        if (!dirty_targets[i]) {
            continue;
        }
        D2DSurfaceTarget &target = res.targets[i];
        res.hwnd_rt->SetTarget(target.bitmap.Get());
        res.hwnd_rt->BeginDraw();
        // Skip the full-surface clear when the target rect is completely covered by an
        // opaque (ALPHA_MODE_IGNORE) screenshot or frozen blit. Freehand drafts blit
        // draft_stroke_bitmap (ALPHA_MODE_PREMULTIPLIED) and therefore still clear.
        bool const needs_frozen = plan.is_steady_state ||
                                  plan.frozen_draft != nullptr ||
                                  plan.selection_gesture || plan.edit_region;
        bool const target_fully_covered =
            !plan.freehand_draft && res.screenshot != nullptr &&
            target.rect_client.left >= 0 && target.rect_client.top >= 0 &&
            target.rect_client.right <= vd_width &&
            target.rect_client.bottom <= vd_height &&
            (!needs_frozen || res.frozen_bitmap != nullptr);
        if (!target_fully_covered) {
            res.hwnd_rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f));
        }
        res.hwnd_rt->SetTransform(
            D2D1::Matrix3x2F::Translation(static_cast<float>(-target.rect_client.left),
                                          static_cast<float>(-target.rect_client.top)));
        Draw_frame(res.hwnd_rt.Get(), res, input, plan, vd_width, vd_height,
                   target.rect_client, top_layer);
        // Identity again before anything else draws with the device context (the
        // next frame's prepare work records with it).
        res.hwnd_rt->SetTransform(D2D1::Matrix3x2F::Identity());

        HRESULT hr = S_OK;
        {
            GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::End_draw");
            hr = res.hwnd_rt->EndDraw();
        }
        if (hr == D2DERR_RECREATE_TARGET) {
            res.last_frame_snapshot = {};
            return D2DFrameStatus::DeviceLost;
        }
        if (FAILED(hr)) {
            res.obfuscate_draw_failed = false;
            res.Invalidate_annotations();
            res.Clear_annotation_bitmap_caches();
            res.last_frame_snapshot = {};
            return D2DFrameStatus::DrawFailed;
        }
        if (res.obfuscate_draw_failed) {
            // A draft obfuscate this target drew failed: do not present it.
            res.obfuscate_draw_failed = false;
            res.Invalidate_annotations();
            res.Clear_annotation_bitmap_caches();
            res.last_frame_snapshot = {};
            return D2DFrameStatus::DrawFailed;
        }
        if (target.swap_chain) {
            GREENFLAME_PROFILE_SCOPE("D2DPaint::Paint_d2d_frame::Present");
            // SyncInterval=1 pairs with the waitable: DWM picks up the new frame
            // on the next vsync. With FLIP_DISCARD the present is a pointer swap;
            // the legacy ~28 ms windowed-blit wait inside Present is gone.
            HRESULT const present_hr = target.swap_chain->Present(1, 0);
            if (present_hr == DXGI_ERROR_DEVICE_REMOVED ||
                present_hr == DXGI_ERROR_DEVICE_RESET) {
                res.last_frame_snapshot = {};
                return D2DFrameStatus::DeviceLost;
            }
            if (FAILED(present_hr)) {
                res.last_frame_snapshot = {};
                return D2DFrameStatus::DrawFailed;
            }
        }
        target.presented_once = true;
    }

    if (track_dirty_targets) {
        if (frame_snapshot.had_draft_text &&
            frame_snapshot.draft_text_bounds.Is_empty()) {
            frame_snapshot.draft_text_bounds = Compute_draft_text_bounds(res, input);
        }
        res.last_frame_snapshot = std::move(frame_snapshot);
    }
    return D2DFrameStatus::Ok;
}

} // namespace greenflame
