#pragma once

#include "greenflame_core/bubble_annotation_types.h"
#include "greenflame_core/obfuscate_annotation_types.h"
#include "greenflame_core/rect_px.h"
#include "greenflame_core/selection_handles.h"
#include "greenflame_core/text_annotation_types.h"

namespace greenflame::core {

enum class AnnotationKind : uint8_t {
    Freehand,
    Line,
    Rectangle,
    Ellipse,
    Obfuscate,
    Text,
    Bubble,
};

enum class FreehandTipShape : uint8_t {
    Round,
    Square,
};

struct StrokeStyle final {
    static constexpr int32_t kMinWidthPx = 1;
    static constexpr int32_t kDefaultWidthPx = 2;
    static constexpr int32_t kMaxWidthPx = 50;
    static constexpr int32_t kMinOpacityPercent = 0;
    static constexpr int32_t kDefaultOpacityPercent = 100;
    static constexpr int32_t kMaxOpacityPercent = 100;
    static constexpr COLORREF kDefaultColor = static_cast<COLORREF>(0x00000000u);

    int32_t width_px = kDefaultWidthPx;
    COLORREF color = kDefaultColor;
    // opacity_percent applies to all annotation types, including Line and Rectangle.
    int32_t opacity_percent = kDefaultOpacityPercent;

    constexpr bool operator==(StrokeStyle const &) const noexcept = default;
};

struct FreehandStrokeAnnotation final {
    std::vector<PointPx> points = {};
    StrokeStyle style = {};
    FreehandTipShape freehand_tip_shape = FreehandTipShape::Round;

    constexpr bool
    operator==(FreehandStrokeAnnotation const &) const noexcept = default;
};

enum class LineArrowMode : uint8_t {
    None,
    End,
    Start,
    Both,
};

[[nodiscard]] constexpr bool Line_arrow_mode_has_start(LineArrowMode mode) noexcept {
    return mode == LineArrowMode::Start || mode == LineArrowMode::Both;
}

[[nodiscard]] constexpr bool Line_arrow_mode_has_end(LineArrowMode mode) noexcept {
    return mode == LineArrowMode::End || mode == LineArrowMode::Both;
}

[[nodiscard]] constexpr LineArrowMode
Line_arrow_mode_from_ends(bool arrow_start, bool arrow_end) noexcept {
    if (arrow_start && arrow_end) {
        return LineArrowMode::Both;
    }
    if (arrow_start) {
        return LineArrowMode::Start;
    }
    if (arrow_end) {
        return LineArrowMode::End;
    }
    return LineArrowMode::None;
}

[[nodiscard]] constexpr LineArrowMode
Next_line_arrow_mode(LineArrowMode mode) noexcept {
    switch (mode) {
    case LineArrowMode::None:
        return LineArrowMode::End;
    case LineArrowMode::End:
        return LineArrowMode::Start;
    case LineArrowMode::Start:
        return LineArrowMode::Both;
    case LineArrowMode::Both:
        return LineArrowMode::None;
    }
    return LineArrowMode::End;
}

struct LineAnnotation final {
    PointPx start = {};
    PointPx end = {};
    std::vector<PointPx> control_points = {};
    StrokeStyle style = {};
    bool arrow_start = false;
    bool arrow_end = false;

    [[nodiscard]] constexpr bool Has_arrow_head() const noexcept {
        return arrow_start || arrow_end;
    }

    [[nodiscard]] constexpr bool Is_spline() const noexcept {
        return !control_points.empty();
    }

    constexpr bool operator==(LineAnnotation const &) const noexcept = default;
};

struct RectangleAnnotation final {
    RectPx outer_bounds = {};
    StrokeStyle style = {};
    bool filled = false;

    constexpr bool operator==(RectangleAnnotation const &) const noexcept = default;
};

struct EllipseAnnotation final {
    RectPx outer_bounds = {};
    StrokeStyle style = {};
    bool filled = false;

    constexpr bool operator==(EllipseAnnotation const &) const noexcept = default;
};

using AnnotationData =
    std::variant<FreehandStrokeAnnotation, LineAnnotation, RectangleAnnotation,
                 EllipseAnnotation, ObfuscateAnnotation, TextAnnotation,
                 BubbleAnnotation>;

using AnnotationSelection = std::vector<uint64_t>;

template <class... Ts> struct Overloaded : Ts... {
    using Ts::operator()...;
    constexpr explicit Overloaded(Ts... ts) : Ts(std::move(ts))... {}
    Overloaded(Overloaded const &) = default;
    Overloaded(Overloaded &&) = default;
    Overloaded &operator=(Overloaded const &) = delete;
    Overloaded &operator=(Overloaded &&) = delete;
};

template <class... Ts> Overloaded(Ts...) -> Overloaded<Ts...>;

enum class AnnotationLineEndpoint : uint8_t {
    Start,
    End,
};

inline constexpr int32_t kAnnotationHandleBodySizePx = 10;
inline constexpr int32_t kAnnotationHandleHaloSizePx = 1;
inline constexpr int32_t kAnnotationHandleOuterSizePx =
    kAnnotationHandleBodySizePx + (kAnnotationHandleHaloSizePx * 2);
inline constexpr int32_t kAnnotationHandleHitSizePx = 11;
inline constexpr int32_t kSplineRailPreviewOuterRadiusPx = 12;

struct Annotation final {
    uint64_t id = 0;
    AnnotationData data{};

    [[nodiscard]] AnnotationKind Kind() const noexcept;

    constexpr bool operator==(Annotation const &) const noexcept = default;
};

[[nodiscard]] constexpr bool
Annotation_is_highlighter(FreehandStrokeAnnotation const &freehand) noexcept {
    return freehand.freehand_tip_shape == FreehandTipShape::Square;
}

[[nodiscard]] inline bool
Annotation_is_style_editable(Annotation const &annotation) noexcept {
    return annotation.Kind() != AnnotationKind::Bubble;
}

[[nodiscard]] std::optional<int32_t>
Annotation_size_step(Annotation const &annotation) noexcept;

struct SelectedAnnotationStyleMutation final {
    std::optional<std::wstring> text_font_family = std::nullopt;
    std::string_view description = "Edit annotation style";
    std::optional<COLORREF> color = std::nullopt;
    std::optional<int32_t> size_step = std::nullopt;
    std::optional<int32_t> size_delta_steps = std::nullopt;
    std::optional<int32_t> highlighter_opacity_percent = std::nullopt;
    std::optional<LineArrowMode> line_arrow_mode = std::nullopt;
    std::optional<bool> shape_filled = std::nullopt;
    std::optional<TextFontChoice> text_font_choice = std::nullopt;
    std::optional<bool> obfuscate_blur_mode = std::nullopt;
    bool coalesce_undo = false;
};

struct AnnotationDocument final {
    std::vector<Annotation> annotations = {};
    AnnotationSelection selected_annotation_ids = {};
    uint64_t next_annotation_id = 1;

    constexpr bool operator==(AnnotationDocument const &) const noexcept = default;
};

} // namespace greenflame::core
