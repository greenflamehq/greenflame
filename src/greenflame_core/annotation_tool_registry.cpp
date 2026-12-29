#include "greenflame_core/annotation_tool_registry.h"

#include "greenflame_core/bubble_annotation_tool.h"
#include "greenflame_core/ellipse_annotation_tool.h"
#include "greenflame_core/freehand_annotation_tool.h"
#include "greenflame_core/line_annotation_tool.h"
#include "greenflame_core/obfuscate_annotation_tool.h"
#include "greenflame_core/rectangle_annotation_tool.h"
#include "greenflame_core/text_annotation_tool.h"

namespace greenflame::core {

namespace {

[[nodiscard]] wchar_t Normalize_hotkey(wchar_t hotkey) noexcept {
    return static_cast<wchar_t>(std::towupper(hotkey));
}

[[nodiscard]] std::wstring Tooltip_label_for_name(std::wstring_view name) {
    constexpr std::wstring_view k_tool_suffix = L" tool";
    if (name.size() >= k_tool_suffix.size() &&
        name.substr(name.size() - k_tool_suffix.size()) == k_tool_suffix) {
        return std::wstring(name.substr(0, name.size() - k_tool_suffix.size()));
    }
    return std::wstring(name);
}

[[nodiscard]] std::wstring
Tooltip_hotkey_text(AnnotationToolDescriptor const &descriptor) {
    std::wstring hotkey;
    if (descriptor.requires_shift) {
        hotkey = L"Shift+";
    }
    hotkey.push_back(Normalize_hotkey(descriptor.hotkey));
    return hotkey;
}

[[nodiscard]] std::wstring
Build_toolbar_tooltip(AnnotationToolDescriptor const &descriptor) {
    std::wstring tooltip = Tooltip_label_for_name(descriptor.name);
    tooltip += L" (";
    tooltip += Tooltip_hotkey_text(descriptor);
    tooltip += L")";
    return tooltip;
}

} // namespace

AnnotationToolRegistry::AnnotationToolRegistry() {
    tools_.push_back(std::make_unique<FreehandAnnotationTool>());
    tools_.push_back(std::make_unique<FreehandAnnotationTool>(
        AnnotationToolDescriptor{AnnotationToolId::Highlighter, L"Highlighter tool",
                                 L'H', L"H", AnnotationToolbarGlyph::Highlighter},
        FreehandTipShape::Square));
    tools_.push_back(std::make_unique<LineAnnotationTool>(
        AnnotationToolDescriptor{AnnotationToolId::Line, L"Line / Arrow tool", L'L',
                                 L"L", AnnotationToolbarGlyph::LineArrow}));
    tools_.push_back(std::make_unique<RectangleAnnotationTool>(
        AnnotationToolDescriptor{AnnotationToolId::Rectangle, L"Rectangle tool", L'R',
                                 L"R", AnnotationToolbarGlyph::Rectangle},
        false));
    tools_.push_back(std::make_unique<RectangleAnnotationTool>(
        AnnotationToolDescriptor{AnnotationToolId::FilledRectangle,
                                 L"Filled rectangle tool", L'R', L"\u21e7R",
                                 AnnotationToolbarGlyph::FilledRectangle, true},
        true));
    tools_.push_back(std::make_unique<EllipseAnnotationTool>(
        AnnotationToolDescriptor{AnnotationToolId::Ellipse, L"Ellipse tool", L'E', L"E",
                                 AnnotationToolbarGlyph::Ellipse},
        false));
    tools_.push_back(std::make_unique<EllipseAnnotationTool>(
        AnnotationToolDescriptor{AnnotationToolId::FilledEllipse,
                                 L"Filled ellipse tool", L'E', L"\u21e7E",
                                 AnnotationToolbarGlyph::FilledEllipse, true},
        true));
    tools_.push_back(std::make_unique<ObfuscateAnnotationTool>());
    tools_.push_back(std::make_unique<TextAnnotationTool>());
    tools_.push_back(std::make_unique<BubbleAnnotationTool>());
}

IAnnotationTool const *
AnnotationToolRegistry::Find_by_id(AnnotationToolId id) const noexcept {
    for (auto const &tool : tools_) {
        if (tool->Descriptor().id == id) {
            return tool.get();
        }
    }
    return nullptr;
}

IAnnotationTool *AnnotationToolRegistry::Find_by_id(AnnotationToolId id) noexcept {
    return const_cast<IAnnotationTool *>(
        static_cast<AnnotationToolRegistry const *>(this)->Find_by_id(id));
}

IAnnotationTool const *
AnnotationToolRegistry::Find_by_hotkey(wchar_t hotkey, bool shift) const noexcept {
    wchar_t const normalized = Normalize_hotkey(hotkey);
    for (auto const &tool : tools_) {
        AnnotationToolDescriptor const &desc = tool->Descriptor();
        if (Normalize_hotkey(desc.hotkey) == normalized &&
            desc.requires_shift == shift) {
            return tool.get();
        }
    }
    return nullptr;
}

IAnnotationTool *AnnotationToolRegistry::Find_by_hotkey(wchar_t hotkey,
                                                        bool shift) noexcept {
    return const_cast<IAnnotationTool *>(
        static_cast<AnnotationToolRegistry const *>(this)->Find_by_hotkey(hotkey,
                                                                          shift));
}

std::vector<AnnotationToolbarButtonView>
AnnotationToolRegistry::Build_toolbar_button_views(
    std::optional<AnnotationToolId> active_tool, LineArrowMode line_arrow_mode,
    bool rect_filled, bool ellipse_filled) const {
    std::vector<AnnotationToolbarButtonView> views;
    views.reserve(tools_.size() + 3u);
    for (auto const &tool : tools_) {
        AnnotationToolDescriptor const &descriptor = tool->Descriptor();
        if (descriptor.id == AnnotationToolId::FilledRectangle ||
            descriptor.id == AnnotationToolId::FilledEllipse) {
            continue;
        }
        if (descriptor.id == AnnotationToolId::Line) {
            if (active_tool == AnnotationToolId::Line) {
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::Line,
                    .label = L"L",
                    .tooltip = L"Line (L)",
                    .glyph = AnnotationToolbarGlyph::Line,
                    .line_arrow_mode = LineArrowMode::None,
                    .inline_group_id = kLineInlineToolbarGroup,
                    .active = line_arrow_mode == LineArrowMode::None,
                });
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::Line,
                    .label = L"A",
                    .tooltip = L"End arrow (A)",
                    .glyph = AnnotationToolbarGlyph::Arrow,
                    .line_arrow_mode = LineArrowMode::End,
                    .inline_group_id = kLineInlineToolbarGroup,
                    .active = line_arrow_mode == LineArrowMode::End,
                });
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::Line,
                    .label = L"\u2190",
                    .tooltip = L"Start arrow (Shift+L)",
                    .glyph = AnnotationToolbarGlyph::LineStart,
                    .line_arrow_mode = LineArrowMode::Start,
                    .inline_group_id = kLineInlineToolbarGroup,
                    .active = line_arrow_mode == LineArrowMode::Start,
                });
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::Line,
                    .label = L"\u21e7A",
                    .tooltip = L"Both arrows (Shift+A)",
                    .glyph = AnnotationToolbarGlyph::LineBoth,
                    .line_arrow_mode = LineArrowMode::Both,
                    .inline_group_id = kLineInlineToolbarGroup,
                    .active = line_arrow_mode == LineArrowMode::Both,
                });
            } else {
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::Line,
                    .label = descriptor.toolbar_label,
                    .tooltip = L"Line / Arrow (L / A)",
                    .glyph = AnnotationToolbarGlyph::LineArrow,
                    .line_arrow_mode = std::nullopt,
                    .inline_group_id = kNoInlineToolbarGroup,
                    .active = false,
                });
            }
            continue;
        }
        if (descriptor.id == AnnotationToolId::Rectangle) {
            bool const rect_active = active_tool == AnnotationToolId::Rectangle ||
                                     active_tool == AnnotationToolId::FilledRectangle;
            if (rect_active) {
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::Rectangle,
                    .label = L"R",
                    .tooltip = L"Rectangle (R)",
                    .glyph = AnnotationToolbarGlyph::Rectangle,
                    .line_arrow_mode = std::nullopt,
                    .inline_group_id = kRectangleInlineToolbarGroup,
                    .active = active_tool == AnnotationToolId::Rectangle,
                });
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::FilledRectangle,
                    .label = L"\u21e7R",
                    .tooltip = L"Filled rectangle (Shift+R)",
                    .glyph = AnnotationToolbarGlyph::FilledRectangle,
                    .line_arrow_mode = std::nullopt,
                    .inline_group_id = kRectangleInlineToolbarGroup,
                    .active = active_tool == AnnotationToolId::FilledRectangle,
                });
            } else {
                views.push_back(AnnotationToolbarButtonView{
                    .id = rect_filled ? AnnotationToolId::FilledRectangle
                                      : AnnotationToolId::Rectangle,
                    .label = L"R",
                    .tooltip = L"Rectangle (R / Shift+R)",
                    .glyph = rect_filled ? AnnotationToolbarGlyph::FilledRectangle
                                         : AnnotationToolbarGlyph::Rectangle,
                    .line_arrow_mode = std::nullopt,
                    .inline_group_id = kNoInlineToolbarGroup,
                    .active = false,
                });
            }
            continue;
        }
        if (descriptor.id == AnnotationToolId::Ellipse) {
            bool const ellipse_active = active_tool == AnnotationToolId::Ellipse ||
                                        active_tool == AnnotationToolId::FilledEllipse;
            if (ellipse_active) {
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::Ellipse,
                    .label = L"E",
                    .tooltip = L"Ellipse (E)",
                    .glyph = AnnotationToolbarGlyph::Ellipse,
                    .line_arrow_mode = std::nullopt,
                    .inline_group_id = kEllipseInlineToolbarGroup,
                    .active = active_tool == AnnotationToolId::Ellipse,
                });
                views.push_back(AnnotationToolbarButtonView{
                    .id = AnnotationToolId::FilledEllipse,
                    .label = L"\u21e7E",
                    .tooltip = L"Filled ellipse (Shift+E)",
                    .glyph = AnnotationToolbarGlyph::FilledEllipse,
                    .line_arrow_mode = std::nullopt,
                    .inline_group_id = kEllipseInlineToolbarGroup,
                    .active = active_tool == AnnotationToolId::FilledEllipse,
                });
            } else {
                views.push_back(AnnotationToolbarButtonView{
                    .id = ellipse_filled ? AnnotationToolId::FilledEllipse
                                         : AnnotationToolId::Ellipse,
                    .label = L"E",
                    .tooltip = L"Ellipse (E / Shift+E)",
                    .glyph = ellipse_filled ? AnnotationToolbarGlyph::FilledEllipse
                                            : AnnotationToolbarGlyph::Ellipse,
                    .line_arrow_mode = std::nullopt,
                    .inline_group_id = kNoInlineToolbarGroup,
                    .active = false,
                });
            }
            continue;
        }
        views.push_back(AnnotationToolbarButtonView{
            .id = descriptor.id,
            .label = descriptor.toolbar_label,
            .tooltip = Build_toolbar_tooltip(descriptor),
            .glyph = descriptor.toolbar_glyph,
            .line_arrow_mode = std::nullopt,
            .inline_group_id = kNoInlineToolbarGroup,
            .active = active_tool.has_value() && descriptor.id == *active_tool,
        });
    }
    return views;
}

void AnnotationToolRegistry::Reset_all() noexcept {
    for (auto &tool : tools_) {
        tool->Reset();
    }
}

void AnnotationToolRegistry::On_stroke_style_changed() noexcept {
    for (auto &tool : tools_) {
        tool->On_stroke_style_changed();
    }
}

} // namespace greenflame::core
