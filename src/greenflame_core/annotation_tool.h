#pragma once

#include "greenflame_core/annotation_types.h"

namespace greenflame::core {

class UndoStack;

enum class AnnotationToolId : uint8_t {
    Freehand,
    Highlighter,
    Line,
    Rectangle,
    FilledRectangle,
    Ellipse,
    FilledEllipse,
    Obfuscate,
    Text,
    Bubble,
};

enum class AnnotationToolbarGlyph : uint8_t {
    None = 0,
    Brush,
    Highlighter,
    LineArrow,
    Line,
    Arrow,
    LineStart,
    LineBoth,
    Rectangle,
    FilledRectangle,
    Ellipse,
    FilledEllipse,
    Obfuscate,
    Text,
    Bubble,
};

inline constexpr uint8_t kNoInlineToolbarGroup = 0;
inline constexpr uint8_t kLineInlineToolbarGroup = 1;
inline constexpr uint8_t kRectangleInlineToolbarGroup = 2;
inline constexpr uint8_t kEllipseInlineToolbarGroup = 3;

struct AnnotationToolDescriptor final {
    AnnotationToolId id = AnnotationToolId::Freehand;
    std::wstring name = {};
    wchar_t hotkey = L'\0';
    std::wstring toolbar_label = {};
    AnnotationToolbarGlyph toolbar_glyph = AnnotationToolbarGlyph::None;
    bool requires_shift = false;
};

struct AnnotationToolbarButtonView final {
    AnnotationToolId id = AnnotationToolId::Freehand;
    std::wstring label = {};
    std::wstring tooltip = {};
    AnnotationToolbarGlyph glyph = AnnotationToolbarGlyph::None;
    std::optional<LineArrowMode> line_arrow_mode = std::nullopt;
    uint8_t inline_group_id = kNoInlineToolbarGroup;
    bool active = false;
};

class IAnnotationToolHost {
  public:
    IAnnotationToolHost() = default;
    IAnnotationToolHost(IAnnotationToolHost const &) = default;
    IAnnotationToolHost &operator=(IAnnotationToolHost const &) = default;
    IAnnotationToolHost(IAnnotationToolHost &&) = default;
    IAnnotationToolHost &operator=(IAnnotationToolHost &&) = default;
    virtual ~IAnnotationToolHost() = default;

    [[nodiscard]] virtual StrokeStyle Current_stroke_style() const noexcept = 0;
    [[nodiscard]] virtual LineArrowMode Current_line_arrow_mode() const noexcept {
        return LineArrowMode::End;
    }
    [[nodiscard]] virtual uint64_t Next_annotation_id() const noexcept = 0;
    [[nodiscard]] virtual std::vector<PointPx>
    Smooth_points(std::span<const PointPx> points) const = 0;
    [[nodiscard]] virtual int32_t Current_obfuscate_block_size() const noexcept = 0;
    [[nodiscard]] virtual std::optional<Annotation>
    Build_bubble_annotation(PointPx cursor) const = 0;
    [[nodiscard]] virtual std::optional<Annotation>
    Build_obfuscate_annotation(RectPx bounds) const = 0;
    virtual void Commit_new_annotation(UndoStack &undo_stack,
                                       Annotation annotation) = 0;
};

class IAnnotationTool {
  public:
    IAnnotationTool() = default;
    IAnnotationTool(IAnnotationTool const &) = default;
    IAnnotationTool &operator=(IAnnotationTool const &) = default;
    IAnnotationTool(IAnnotationTool &&) = default;
    IAnnotationTool &operator=(IAnnotationTool &&) = default;
    virtual ~IAnnotationTool() = default;

    [[nodiscard]] virtual AnnotationToolDescriptor const &
    Descriptor() const noexcept = 0;

    virtual void Reset() noexcept = 0;
    [[nodiscard]] virtual bool Has_active_gesture() const noexcept = 0;
    [[nodiscard]] virtual bool On_primary_press(IAnnotationToolHost &host,
                                                PointPx cursor) = 0;
    [[nodiscard]] virtual bool On_pointer_move(IAnnotationToolHost &host,
                                               PointPx cursor) = 0;
    [[nodiscard]] virtual bool On_primary_release(IAnnotationToolHost &host,
                                                  UndoStack &undo_stack) = 0;
    [[nodiscard]] virtual bool On_cancel(IAnnotationToolHost &host) = 0;
    [[nodiscard]] virtual Annotation const *
    Draft_annotation(IAnnotationToolHost const &host) const noexcept {
        (void)host;
        return nullptr;
    }
    [[nodiscard]] virtual std::span<const PointPx>
    Draft_freehand_points() const noexcept {
        return {};
    }
    [[nodiscard]] virtual std::optional<StrokeStyle>
    Draft_freehand_style(IAnnotationToolHost const &host) const noexcept {
        (void)host;
        return std::nullopt;
    }
    virtual void On_stroke_style_changed() noexcept {}
};

} // namespace greenflame::core
