#include "fake_spell_check_service.h"
#include "fake_text_layout_engine.h"
#include "greenflame_core/annotation_controller.h"
#include "greenflame_core/annotation_hit_test.h"
#include "greenflame_core/undo_stack.h"

using namespace greenflame::core;

namespace {

Annotation Make_stroke(uint64_t id, std::initializer_list<PointPx> points) {
    Annotation annotation{};
    annotation.id = id;
    annotation.data = FreehandStrokeAnnotation{
        .points = std::vector<PointPx>(points),
        .style = {},
    };
    return annotation;
}

Annotation Make_line(uint64_t id, PointPx start, PointPx end,
                     int32_t width_px = StrokeStyle::kDefaultWidthPx,
                     bool arrow_end = false, bool arrow_start = false) {
    Annotation annotation{};
    annotation.id = id;
    annotation.data = LineAnnotation{
        .start = start,
        .end = end,
        .style = {.width_px = width_px},
        .arrow_start = arrow_start,
        .arrow_end = arrow_end,
    };
    return annotation;
}

Annotation Make_rectangle(uint64_t id, RectPx outer_bounds, int32_t width_px,
                          bool filled = false) {
    Annotation annotation{};
    annotation.id = id;
    annotation.data = RectangleAnnotation{
        .outer_bounds = outer_bounds,
        .style = {.width_px = width_px},
        .filled = filled,
    };
    return annotation;
}

Annotation Make_ellipse(uint64_t id, RectPx outer_bounds, int32_t width_px,
                        bool filled = false) {
    Annotation annotation{};
    annotation.id = id;
    annotation.data = EllipseAnnotation{
        .outer_bounds = outer_bounds,
        .style = {.width_px = width_px},
        .filled = filled,
    };
    return annotation;
}

Annotation Make_text(uint64_t id, PointPx origin, RectPx visual_bounds,
                     std::wstring text = L"abc") {
    Annotation annotation{};
    annotation.id = id;

    TextAnnotation text_annotation{};
    text_annotation.origin = origin;
    text_annotation.base_style = {
        .color = RGB(0x11, 0x22, 0x33),
        .font_choice = TextFontChoice::Sans,
        .point_size = 12,
    };
    text_annotation.runs = {TextRun{std::move(text), {}}};
    text_annotation.visual_bounds = visual_bounds;
    text_annotation.bitmap_width_px = visual_bounds.Width();
    text_annotation.bitmap_height_px = visual_bounds.Height();
    text_annotation.bitmap_row_bytes = text_annotation.bitmap_width_px * 4;
    std::vector<uint8_t> pixels(
        static_cast<size_t>(text_annotation.bitmap_row_bytes) *
            static_cast<size_t>(text_annotation.bitmap_height_px),
        0);
    for (size_t index = 3; index < pixels.size(); index += 4) {
        pixels[index] = 255;
    }
    text_annotation.premultiplied_bgra.Assign(std::move(pixels));

    annotation.data = std::move(text_annotation);
    return annotation;
}

Annotation Make_obfuscate(uint64_t id, RectPx bounds, int32_t block_size,
                          std::vector<uint8_t> premultiplied_bgra = {}) {
    Annotation annotation{};
    annotation.id = id;
    RectPx const normalized = bounds.Normalized();
    int32_t const row_bytes = normalized.Width() * 4;
    if (premultiplied_bgra.empty()) {
        premultiplied_bgra.assign(static_cast<size_t>(row_bytes) *
                                      static_cast<size_t>(normalized.Height()),
                                  0xFF);
    }
    annotation.data = ObfuscateAnnotation{
        .bounds = normalized,
        .block_size = block_size,
        .bitmap_width_px = normalized.Width(),
        .bitmap_height_px = normalized.Height(),
        .bitmap_row_bytes = row_bytes,
        .premultiplied_bgra = std::move(premultiplied_bgra),
    };
    return annotation;
}

struct RecordingObfuscateSourceProvider final : public IObfuscateSourceProvider {
    struct Request final {
        RectPx bounds = {};
        size_t lower_annotation_count = 0;
        uint32_t lower_annotations_hash = 0;
    };

    [[nodiscard]] std::optional<BgraBitmap>
    Build_composited_source(RectPx bounds,
                            std::span<const Annotation> lower_annotations) override {
        RectPx const normalized_bounds = bounds.Normalized();
        if (normalized_bounds.Is_empty() || requests.size() >= fail_from_request) {
            return std::nullopt;
        }

        // As the capture renderer: only lower annotations whose visual bounds touch
        // the obfuscate add pixels, and a lower obfuscate adds its raster.
        uint32_t hash = salt;
        size_t touching = 0;
        for (Annotation const &annotation : lower_annotations) {
            if (!RectPx::Intersect(Annotation_visual_bounds(annotation),
                                   normalized_bounds)
                     .has_value()) {
                continue;
            }
            ++touching;
            if (ObfuscateAnnotation const *const obfuscate =
                    std::get_if<ObfuscateAnnotation>(&annotation.data);
                obfuscate != nullptr) {
                for (uint8_t const byte : obfuscate->premultiplied_bgra.Span()) {
                    hash = hash * 31u + byte;
                }
            }
            hash += static_cast<uint32_t>(annotation.id);
            if (std::optional<RectPx> const annotation_bounds =
                    Annotation_bounds(annotation);
                annotation_bounds.has_value()) {
                hash += static_cast<uint32_t>(annotation_bounds->left);
                hash += static_cast<uint32_t>(annotation_bounds->top);
                hash += static_cast<uint32_t>(annotation_bounds->right);
                hash += static_cast<uint32_t>(annotation_bounds->bottom);
            }
        }
        requests.push_back(Request{
            .bounds = normalized_bounds,
            .lower_annotation_count = touching,
            .lower_annotations_hash = hash,
        });

        int32_t const width = normalized_bounds.Width();
        int32_t const height = normalized_bounds.Height();
        int32_t const row_bytes = width * 4;
        BgraBitmap bitmap{
            .width_px = width,
            .height_px = height,
            .row_bytes = row_bytes,
            .premultiplied_bgra = std::vector<uint8_t>(
                static_cast<size_t>(row_bytes) * static_cast<size_t>(height), 0),
        };
        uint8_t const blue = static_cast<uint8_t>(hash & 255u);
        uint8_t const green = static_cast<uint8_t>((hash >> 8u) & 255u);
        uint8_t const red = static_cast<uint8_t>(touching * 37u);
        for (size_t index = 0; index < bitmap.premultiplied_bgra.size(); index += 4u) {
            bitmap.premultiplied_bgra[index] = blue;
            bitmap.premultiplied_bgra[index + 1u] = green;
            bitmap.premultiplied_bgra[index + 2u] = red;
            bitmap.premultiplied_bgra[index + 3u] = 255u;
        }
        return bitmap;
    }

    std::vector<Request> requests = {};
    // Requests from this count on fail (a source that cannot be built).
    size_t fail_from_request = ~size_t{0};
    // The capture's pixels: changing it changes every source (Ctrl+K).
    uint32_t salt = 0;
};

[[nodiscard]] uint32_t Obfuscate_bitmap_signature(Annotation const &annotation) {
    ObfuscateAnnotation const &obfuscate =
        std::get<ObfuscateAnnotation>(annotation.data);
    if (obfuscate.premultiplied_bgra.Size() < 4u) {
        return 0;
    }
    return static_cast<uint32_t>(obfuscate.premultiplied_bgra[0]) |
           (static_cast<uint32_t>(obfuscate.premultiplied_bgra[1]) << 8u) |
           (static_cast<uint32_t>(obfuscate.premultiplied_bgra[2]) << 16u) |
           (static_cast<uint32_t>(obfuscate.premultiplied_bgra[3]) << 24u);
}

[[nodiscard]] Annotation
Build_obfuscate_with_provider(RecordingObfuscateSourceProvider &source_provider,
                              uint64_t id, RectPx bounds, int32_t block_size,
                              std::span<const Annotation> lower_annotations) {
    std::optional<BgraBitmap> const source =
        source_provider.Build_composited_source(bounds, lower_annotations);
    EXPECT_TRUE(source.has_value());
    if (!source.has_value()) {
        return {};
    }
    EXPECT_TRUE(source.value().Is_valid());

    BgraBitmap const raster = Rasterize_obfuscate(source.value(), block_size);
    EXPECT_TRUE(raster.Is_valid());

    Annotation annotation{};
    annotation.id = id;
    annotation.data = ObfuscateAnnotation{
        .bounds = bounds.Normalized(),
        .block_size = block_size,
        .bitmap_width_px = raster.width_px,
        .bitmap_height_px = raster.height_px,
        .bitmap_row_bytes = raster.row_bytes,
        .premultiplied_bgra = raster.premultiplied_bgra,
    };
    return annotation;
}

} // namespace

TEST(annotation_controller, InitialState_DefaultsToNoActiveTool) {
    AnnotationController controller;

    EXPECT_EQ(controller.Active_tool(), std::nullopt);
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
}

TEST(annotation_controller, ToolbarViews_ExposeAnnotationTools) {
    AnnotationController controller;

    std::vector<AnnotationToolbarButtonView> const views =
        controller.Build_toolbar_button_views();

    ASSERT_EQ(views.size(), 10u);
    EXPECT_EQ(views[0].id, AnnotationToolId::Freehand);
    EXPECT_EQ(views[0].label, L"B");
    EXPECT_EQ(views[0].tooltip, L"Brush (B)");
    EXPECT_EQ(views[0].glyph, AnnotationToolbarGlyph::Brush);
    EXPECT_EQ(views[0].inline_group_id, kNoInlineToolbarGroup);
    EXPECT_FALSE(views[0].active);
    EXPECT_EQ(views[1].id, AnnotationToolId::Highlighter);
    EXPECT_EQ(views[1].label, L"H");
    EXPECT_EQ(views[1].tooltip, L"Highlighter (H)");
    EXPECT_EQ(views[1].glyph, AnnotationToolbarGlyph::Highlighter);
    EXPECT_FALSE(views[1].active);
    EXPECT_EQ(views[2].id, AnnotationToolId::Line);
    EXPECT_EQ(views[2].label, L"L");
    EXPECT_EQ(views[2].tooltip, L"Line / Arrow (L / A)");
    EXPECT_EQ(views[2].glyph, AnnotationToolbarGlyph::LineArrow);
    EXPECT_EQ(views[2].line_arrow_mode, std::nullopt);
    EXPECT_EQ(views[2].inline_group_id, kNoInlineToolbarGroup);
    EXPECT_FALSE(views[2].active);
    EXPECT_EQ(views[3].id, AnnotationToolId::Rectangle);
    EXPECT_EQ(views[3].label, L"R");
    EXPECT_EQ(views[3].tooltip, L"Rectangle (R)");
    EXPECT_EQ(views[3].glyph, AnnotationToolbarGlyph::Rectangle);
    EXPECT_FALSE(views[3].active);
    EXPECT_EQ(views[4].id, AnnotationToolId::FilledRectangle);
    EXPECT_EQ(views[4].label, L"\u21e7R");
    EXPECT_EQ(views[4].tooltip, L"Filled rectangle (Shift+R)");
    EXPECT_EQ(views[4].glyph, AnnotationToolbarGlyph::FilledRectangle);
    EXPECT_FALSE(views[4].active);
    EXPECT_EQ(views[5].id, AnnotationToolId::Ellipse);
    EXPECT_EQ(views[5].label, L"E");
    EXPECT_EQ(views[5].tooltip, L"Ellipse (E)");
    EXPECT_EQ(views[5].glyph, AnnotationToolbarGlyph::Ellipse);
    EXPECT_FALSE(views[5].active);
    EXPECT_EQ(views[6].id, AnnotationToolId::FilledEllipse);
    EXPECT_EQ(views[6].label, L"\u21e7E");
    EXPECT_EQ(views[6].tooltip, L"Filled ellipse (Shift+E)");
    EXPECT_EQ(views[6].glyph, AnnotationToolbarGlyph::FilledEllipse);
    EXPECT_FALSE(views[6].active);
    EXPECT_EQ(views[7].id, AnnotationToolId::Obfuscate);
    EXPECT_EQ(views[7].label, L"O");
    EXPECT_EQ(views[7].tooltip, L"Obfuscate (O)");
    EXPECT_EQ(views[7].glyph, AnnotationToolbarGlyph::Obfuscate);
    EXPECT_FALSE(views[7].active);
    EXPECT_EQ(views[8].id, AnnotationToolId::Text);
    EXPECT_EQ(views[8].label, L"T");
    EXPECT_EQ(views[8].tooltip, L"Text (T)");
    EXPECT_EQ(views[8].glyph, AnnotationToolbarGlyph::Text);
    EXPECT_FALSE(views[8].active);
    EXPECT_EQ(views[9].id, AnnotationToolId::Bubble);
    EXPECT_EQ(views[9].label, L"N");
    EXPECT_EQ(views[9].tooltip, L"Bubble (N)");
    EXPECT_EQ(views[9].glyph, AnnotationToolbarGlyph::Bubble);
    EXPECT_FALSE(views[9].active);
}

TEST(annotation_controller, ToolbarViews_ExpandLineInlineGroupWhenLineToolActive) {
    AnnotationController controller;
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::End);

    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Line));
    std::vector<AnnotationToolbarButtonView> const expanded =
        controller.Build_toolbar_button_views();

    ASSERT_EQ(expanded.size(), 13u);
    EXPECT_EQ(expanded[1].id, AnnotationToolId::Highlighter);
    EXPECT_EQ(expanded[1].inline_group_id, kNoInlineToolbarGroup);

    EXPECT_EQ(expanded[2].id, AnnotationToolId::Line);
    EXPECT_EQ(expanded[2].glyph, AnnotationToolbarGlyph::Line);
    EXPECT_EQ(expanded[2].tooltip, L"Line (L)");
    EXPECT_EQ(expanded[2].line_arrow_mode,
              std::optional<LineArrowMode>{LineArrowMode::None});
    EXPECT_EQ(expanded[2].inline_group_id, kLineInlineToolbarGroup);
    EXPECT_FALSE(expanded[2].active);

    EXPECT_EQ(expanded[3].id, AnnotationToolId::Line);
    EXPECT_EQ(expanded[3].glyph, AnnotationToolbarGlyph::Arrow);
    EXPECT_EQ(expanded[3].tooltip, L"End arrow (A)");
    EXPECT_EQ(expanded[3].line_arrow_mode,
              std::optional<LineArrowMode>{LineArrowMode::End});
    EXPECT_EQ(expanded[3].inline_group_id, kLineInlineToolbarGroup);
    EXPECT_TRUE(expanded[3].active);

    EXPECT_EQ(expanded[4].id, AnnotationToolId::Line);
    EXPECT_EQ(expanded[4].glyph, AnnotationToolbarGlyph::LineStart);
    EXPECT_EQ(expanded[4].tooltip, L"Start arrow (Shift+L)");
    EXPECT_EQ(expanded[4].line_arrow_mode,
              std::optional<LineArrowMode>{LineArrowMode::Start});
    EXPECT_EQ(expanded[4].inline_group_id, kLineInlineToolbarGroup);
    EXPECT_FALSE(expanded[4].active);

    EXPECT_EQ(expanded[5].id, AnnotationToolId::Line);
    EXPECT_EQ(expanded[5].glyph, AnnotationToolbarGlyph::LineBoth);
    EXPECT_EQ(expanded[5].tooltip, L"Both arrows (Shift+A)");
    EXPECT_EQ(expanded[5].line_arrow_mode,
              std::optional<LineArrowMode>{LineArrowMode::Both});
    EXPECT_EQ(expanded[5].inline_group_id, kLineInlineToolbarGroup);
    EXPECT_FALSE(expanded[5].active);

    EXPECT_EQ(expanded[6].id, AnnotationToolId::Rectangle);
    EXPECT_EQ(expanded[6].inline_group_id, kNoInlineToolbarGroup);

    // Selecting another preset switches mode while keeping the group expanded.
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::Start));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::Start);
    std::vector<AnnotationToolbarButtonView> const switched =
        controller.Build_toolbar_button_views();
    ASSERT_EQ(switched.size(), 13u);
    EXPECT_FALSE(switched[3].active);
    EXPECT_TRUE(switched[4].active);

    // Clicking the active preset toggles the tool off and collapses back to 10 buttons.
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::Start));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::Start);
    EXPECT_EQ(controller.Build_toolbar_button_views().size(), 10u);
}

TEST(annotation_controller, ToolIdFromHotkey_MapsShiftVariantsAndRejectsUnknown) {
    AnnotationController controller;

    EXPECT_EQ(controller.Tool_id_from_hotkey(L'b'),
              std::optional<AnnotationToolId>{AnnotationToolId::Freehand});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'H'),
              std::optional<AnnotationToolId>{AnnotationToolId::Highlighter});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'L'),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'L', true),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'A'),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'A', true),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'R', true),
              std::optional<AnnotationToolId>{AnnotationToolId::FilledRectangle});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'E', true),
              std::optional<AnnotationToolId>{AnnotationToolId::FilledEllipse});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'N'),
              std::optional<AnnotationToolId>{AnnotationToolId::Bubble});
    EXPECT_EQ(controller.Tool_id_from_hotkey(L'Z'), std::nullopt);
}

TEST(annotation_controller, SetHighlighterOpacityPercent_ClampsAndNoopsAtLimits) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Set_highlighter_opacity_percent(
        StrokeStyle::kMaxOpacityPercent + 10));
    EXPECT_EQ(controller.Highlighter_opacity_percent(),
              StrokeStyle::kMaxOpacityPercent);
    EXPECT_FALSE(
        controller.Set_highlighter_opacity_percent(StrokeStyle::kMaxOpacityPercent));

    EXPECT_TRUE(controller.Set_highlighter_opacity_percent(
        StrokeStyle::kMinOpacityPercent - 10));
    EXPECT_EQ(controller.Highlighter_opacity_percent(),
              StrokeStyle::kMinOpacityPercent);
    EXPECT_FALSE(
        controller.Set_highlighter_opacity_percent(StrokeStyle::kMinOpacityPercent));
}

TEST(annotation_controller,
     DraftFreehandSmoothingMode_ReflectsBrushAndHighlighterGestures) {
    AnnotationController controller;

    EXPECT_EQ(controller.Draft_freehand_smoothing_mode(), FreehandSmoothingMode::Off);

    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({12, 11}));
    EXPECT_EQ(controller.Draft_freehand_smoothing_mode(),
              FreehandSmoothingMode::Smooth);
    EXPECT_TRUE(controller.On_cancel());

    EXPECT_TRUE(controller.Set_brush_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(controller.On_primary_press({20, 20}));
    EXPECT_TRUE(controller.On_pointer_move({22, 22}));
    EXPECT_EQ(controller.Draft_freehand_smoothing_mode(), FreehandSmoothingMode::Off);
    EXPECT_TRUE(controller.On_cancel());

    EXPECT_TRUE(controller.Set_highlighter_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Highlighter));
    EXPECT_TRUE(controller.On_primary_press({30, 30}));
    EXPECT_TRUE(controller.On_pointer_move({40, 40}));
    EXPECT_EQ(controller.Draft_freehand_smoothing_mode(), FreehandSmoothingMode::Off);
}

TEST(annotation_controller, SetSpellCheckService_PropagatesIntoTextDraft) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    FakeSpellCheckService spell_service;
    spell_service.errors_to_return = {SpellError{0, 4}};

    controller.Set_text_layout_engine(&engine);
    controller.Set_spell_check_service(&spell_service);
    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::Text));

    controller.Begin_text_draft({100, 200});
    ASSERT_TRUE(controller.Has_active_text_edit());
    controller.Active_text_edit()->On_text_input(L"helo");

    TextDraftView const view = controller.Active_text_edit()->Build_view();
    ASSERT_EQ(view.spell_errors.size(), 1u);
    EXPECT_EQ(view.spell_errors[0].start_utf16, 0);
    EXPECT_EQ(view.spell_errors[0].length_utf16, 4);
}

TEST(annotation_controller, PointerMove_TextEditReportsOnlySelectionChanges) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    controller.Set_text_layout_engine(&engine);
    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::Text));
    controller.Begin_text_draft({100, 200});
    ASSERT_TRUE(controller.Has_active_text_edit());
    controller.Active_text_edit()->On_text_input(L"abcd");
    controller.Active_text_edit()->On_pointer_press({110, 200});

    EXPECT_FALSE(controller.On_pointer_move({130, 200}, false)); // button up
    EXPECT_TRUE(controller.On_pointer_move({130, 200}, true));
    EXPECT_FALSE(controller.On_pointer_move({130, 200}, true)); // same offset
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesFreehand) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'B'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Freehand});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'B'));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, ToggleToolByLowercaseHotkey_ActivatesFreehand) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'b'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Freehand});
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesHighlighter) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'H'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Highlighter});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'h'));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesLine) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'L'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::None);
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'l'));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesArrowPresets) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'A'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::End);

    // Switching presets directly via hotkeys keeps Line active.
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'L'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::None);

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'A', true));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::Both);

    // Pressing Shift+A again disarms.
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'a', true));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);

    // Shift+L cycles None -> End -> Start -> Both -> None, arming if inactive.
    EXPECT_TRUE(controller.Set_line_arrow_mode(LineArrowMode::None));
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'L', true));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::End);

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'L', true));
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::Start);

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'L', true));
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::Both);

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'L', true));
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::None);
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesRectangle) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'R'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Rectangle});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'r'));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesFilledRectangle) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'R', true));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::FilledRectangle});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'r', true));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesEllipse) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'E'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Ellipse});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'e'));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesFilledEllipse) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'E', true));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::FilledEllipse});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'e', true));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesText) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'T'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Text});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L't'));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesObfuscate) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'O'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Obfuscate});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'o'));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, BeginTextDraft_CapturesCurrentColorFontAndPointSize) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    COLORREF const green = RGB(0x12, 0xA4, 0x56);

    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Set_annotation_color(green));
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Text, 12));
    controller.Set_text_current_font(TextFontChoice::Mono);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Text));

    EXPECT_TRUE(controller.On_primary_press({50, 60}));
    ASSERT_TRUE(controller.Has_active_text_edit());

    TextDraftView const view = controller.Active_text_edit()->Build_view();
    ASSERT_NE(view.annotation, nullptr);
    EXPECT_EQ(view.annotation->origin, (PointPx{61, 70}));
    EXPECT_EQ(view.annotation->base_style.color, green);
    EXPECT_EQ(view.annotation->base_style.font_choice, TextFontChoice::Mono);
    EXPECT_EQ(view.annotation->base_style.point_size, 16);
    EXPECT_TRUE(view.annotation->runs.empty());
    EXPECT_TRUE(view.insert_mode);

    controller.Active_text_edit()->On_text_input(L"x");
    TextDraftView const typed_view = controller.Active_text_edit()->Build_view();
    ASSERT_NE(typed_view.annotation, nullptr);
    ASSERT_EQ(typed_view.annotation->runs.size(), 1u);
    EXPECT_EQ(typed_view.annotation->runs[0].text, L"x");
    EXPECT_FALSE(typed_view.annotation->runs[0].flags.bold);
    EXPECT_FALSE(typed_view.annotation->runs[0].flags.italic);
    EXPECT_FALSE(typed_view.annotation->runs[0].flags.underline);
    EXPECT_FALSE(typed_view.annotation->runs[0].flags.strikethrough);
}

TEST(annotation_controller, CommitTextAnnotation_AddsUndoableTextAnnotation) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;

    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Text));
    EXPECT_TRUE(controller.On_primary_press({20, 30}));
    ASSERT_TRUE(controller.Has_active_text_edit());

    controller.Active_text_edit()->On_text_input(L"abc");
    EXPECT_EQ(undo_stack.Count(), 0u);
    EXPECT_EQ(undo_stack.Index(), 0);
    controller.Commit_text_annotation(undo_stack,
                                      controller.Active_text_edit()->Commit());

    EXPECT_FALSE(controller.Has_active_text_edit());
    EXPECT_EQ(undo_stack.Count(), 1u);
    EXPECT_EQ(undo_stack.Index(), 1);
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0].Kind(), AnnotationKind::Text);
    {
        auto const &text = std::get<TextAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(Flatten_text(text.runs), L"abc");
        EXPECT_EQ(text.origin, (PointPx{31, 40}));
        EXPECT_EQ(text.bitmap_width_px, text.visual_bounds.Width());
        EXPECT_EQ(text.bitmap_height_px, text.visual_bounds.Height());
    }

    undo_stack.Undo();
    EXPECT_EQ(undo_stack.Count(), 1u);
    EXPECT_EQ(undo_stack.Index(), 0);
    EXPECT_TRUE(controller.Annotations().empty());

    undo_stack.Redo();
    EXPECT_EQ(undo_stack.Count(), 1u);
    EXPECT_EQ(undo_stack.Index(), 1);
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0].Kind(), AnnotationKind::Text);
}

TEST(annotation_controller, CommitTextAnnotation_PreservesInsertedNewlines) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;

    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Text));
    EXPECT_TRUE(controller.On_primary_press({20, 30}));
    ASSERT_TRUE(controller.Has_active_text_edit());

    controller.Active_text_edit()->On_text_input(L"alpha\nbeta");
    controller.Commit_text_annotation(undo_stack,
                                      controller.Active_text_edit()->Commit());

    ASSERT_EQ(controller.Annotations().size(), 1u);
    ASSERT_EQ(controller.Annotations()[0].Kind(), AnnotationKind::Text);
    EXPECT_EQ(
        Flatten_text(std::get<TextAnnotation>(controller.Annotations()[0].data).runs),
        L"alpha\nbeta");
}

TEST(annotation_controller, CancelTextDraft_ClearsDraftWithoutCommit) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;

    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Text));
    EXPECT_TRUE(controller.On_primary_press({10, 20}));
    ASSERT_TRUE(controller.Has_active_text_edit());

    controller.Active_text_edit()->On_text_input(L"abc");
    EXPECT_EQ(undo_stack.Count(), 0u);
    EXPECT_EQ(undo_stack.Index(), 0);
    EXPECT_TRUE(controller.On_cancel());
    EXPECT_FALSE(controller.Has_active_text_edit());
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(undo_stack.Count(), 0u);
    EXPECT_EQ(undo_stack.Index(), 0);
}

TEST(annotation_controller, CommittedTextAnnotation_IsSelectableMovableAndDeletable) {
    AnnotationController controller;
    UndoStack undo_stack;
    Annotation const original =
        Make_text(1, {20, 30}, RectPx::From_ltrb(20, 30, 50, 50));

    controller.Insert_annotation_at(0, original, std::nullopt);

    EXPECT_TRUE(controller.Select_topmost_annotation({25, 35}));
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {25, 35}));
    EXPECT_TRUE(controller.On_pointer_move({35, 45}));
    {
        auto const &moved_text =
            std::get<TextAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(moved_text.origin, (PointPx{30, 40}));
        EXPECT_EQ(moved_text.visual_bounds, (RectPx::From_ltrb(30, 40, 60, 60)));
    }
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    Annotation const moved = controller.Annotations()[0];

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], original);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], moved);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    EXPECT_TRUE(controller.Delete_selected_annotation(undo_stack));
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], moved);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    undo_stack.Redo();
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
}

TEST(annotation_controller, AnnotationIdAt_ReturnsTopmostAnnotationByCoveredPixel) {
    AnnotationController controller;
    controller.Insert_annotation_at(0, Make_stroke(1, {{20, 20}, {30, 20}}),
                                    std::nullopt);
    controller.Insert_annotation_at(1, Make_stroke(2, {{20, 20}, {30, 20}}),
                                    std::nullopt);

    EXPECT_EQ(controller.Annotation_id_at({25, 20}), std::optional<uint64_t>{2});
}

TEST(annotation_controller, SetSelectedAnnotation_ClearsSelection) {
    AnnotationController controller;
    controller.Insert_annotation_at(0, Make_stroke(1, {{20, 20}, {30, 20}}),
                                    std::optional<uint64_t>{1});

    EXPECT_TRUE(controller.Set_selected_annotation(std::nullopt));
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    EXPECT_FALSE(controller.Set_selected_annotation(std::nullopt));
}

TEST(annotation_controller, FreehandRelease_AddsAnnotationAndKeepsSelectionEmpty) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Set_brush_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({12, 11}));
    EXPECT_TRUE(controller.On_pointer_move({14, 12}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Freehand});
    {
        auto const &fh =
            std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(fh.points.size(), 3u);
        EXPECT_EQ(fh.points[0], (PointPx{10, 10}));
        EXPECT_EQ(fh.points[2], (PointPx{14, 12}));
    }
}

TEST(annotation_controller, FreehandRelease_SmoothsBrushWhenEnabled) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Set_brush_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(controller.Set_brush_smoothing_mode(FreehandSmoothingMode::Smooth));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_pointer_move({30, 20}));
    EXPECT_TRUE(controller.On_pointer_move({40, 20}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    FreehandStrokeAnnotation const &fh =
        std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data);
    ASSERT_GT(fh.points.size(), 4u);
    EXPECT_EQ(fh.points.front(), (PointPx{10, 10}));
    EXPECT_EQ(fh.points.back(), (PointPx{40, 20}));
}

TEST(annotation_controller, HighlighterStraighten_BypassesEnabledSmoothing) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Set_highlighter_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(
        controller.Set_highlighter_smoothing_mode(FreehandSmoothingMode::Smooth));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Highlighter));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({20, 12}));
    EXPECT_TRUE(controller.On_pointer_move({30, 16}));
    EXPECT_TRUE(controller.Straighten_highlighter_stroke());
    EXPECT_TRUE(controller.On_pointer_move({45, 22}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    FreehandStrokeAnnotation const &fh =
        std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data);
    ASSERT_EQ(fh.points.size(), 2u);
    EXPECT_EQ(fh.points[0], (PointPx{10, 10}));
    EXPECT_EQ(fh.points[1], (PointPx{45, 22}));
}

TEST(annotation_controller, FreehandToolSelectionClearsSelectedAnnotation) {
    AnnotationController controller;
    UndoStack undo_stack;
    controller.Insert_annotation_at(0, Make_stroke(1, {{20, 20}, {30, 20}}),
                                    std::optional<uint64_t>{1});
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);

    EXPECT_TRUE(controller.On_primary_press({100, 100}));
    EXPECT_TRUE(controller.On_pointer_move({110, 110}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 2u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 2u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
}

TEST(annotation_controller, LineRelease_AddsAnnotationAndKeepsSelectionEmpty) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::None));

    EXPECT_TRUE(controller.On_primary_press({15, 25}));
    EXPECT_TRUE(controller.On_pointer_move({45, 55}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    {
        auto const &line = std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(controller.Annotations()[0].Kind(), AnnotationKind::Line);
        EXPECT_FALSE(line.arrow_start);
        EXPECT_FALSE(line.arrow_end);
        EXPECT_EQ(line.start, (PointPx{15, 25}));
        EXPECT_EQ(line.end, (PointPx{45, 55}));
    }
}

TEST(annotation_controller, LineClickWithoutDrag_DoesNotCommitOrPushUndo) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Line));

    EXPECT_TRUE(controller.On_primary_press({15, 25}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_FALSE(controller.On_primary_release(undo_stack));

    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(undo_stack.Count(), 0u);
    EXPECT_EQ(undo_stack.Index(), 0);
}

TEST(annotation_controller, ArrowRelease_AddsAnnotationAndKeepsSelectionEmpty) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::End));

    EXPECT_TRUE(controller.On_primary_press({15, 25}));
    EXPECT_TRUE(controller.On_pointer_move({45, 55}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    {
        auto const &arrow = std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(controller.Annotations()[0].Kind(), AnnotationKind::Line);
        EXPECT_FALSE(arrow.arrow_start);
        EXPECT_TRUE(arrow.arrow_end);
        EXPECT_EQ(arrow.start, (PointPx{15, 25}));
        EXPECT_EQ(arrow.end, (PointPx{45, 55}));
    }
}

TEST(annotation_controller, ArrowClickWithoutDrag_DoesNotCommitOrPushUndo) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::Both));

    EXPECT_TRUE(controller.On_primary_press({15, 25}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_FALSE(controller.On_primary_release(undo_stack));

    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(undo_stack.Count(), 0u);
    EXPECT_EQ(undo_stack.Index(), 0);
}

TEST(annotation_controller, LineToolSelectionClearsSelectedAnnotation) {
    AnnotationController controller;
    UndoStack undo_stack;
    controller.Insert_annotation_at(0, Make_stroke(1, {{20, 20}, {30, 20}}),
                                    std::optional<uint64_t>{1});
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Line));
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);

    EXPECT_TRUE(controller.On_primary_press({100, 100}));
    EXPECT_TRUE(controller.On_pointer_move({140, 130}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 2u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 2u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
}

TEST(annotation_controller, RectangleRelease_AddsAnnotationAndKeepsSelectionEmpty) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Rectangle));

    EXPECT_TRUE(controller.On_primary_press({15, 25}));
    EXPECT_TRUE(controller.On_pointer_move({45, 55}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Rectangle});
    {
        auto const &rect =
            std::get<RectangleAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(controller.Annotations()[0].Kind(), AnnotationKind::Rectangle);
        EXPECT_FALSE(rect.filled);
        EXPECT_EQ(rect.outer_bounds, (RectPx::From_ltrb(15, 25, 46, 56)));
    }
}

TEST(annotation_controller, RectangleClickWithoutDrag_DoesNotCommitOrPushUndo) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Rectangle));

    EXPECT_TRUE(controller.On_primary_press({15, 25}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_FALSE(controller.On_primary_release(undo_stack));

    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(undo_stack.Count(), 0u);
    EXPECT_EQ(undo_stack.Index(), 0);
}

TEST(annotation_controller,
     FilledRectangleRelease_AddsAnnotationAndKeepsSelectionEmpty) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::FilledRectangle));

    EXPECT_TRUE(controller.On_primary_press({20, 30}));
    EXPECT_TRUE(controller.On_pointer_move({35, 40}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    {
        auto const &rect =
            std::get<RectangleAnnotation>(controller.Annotations()[0].data);
        EXPECT_TRUE(rect.filled);
        EXPECT_EQ(rect.outer_bounds, (RectPx::From_ltrb(20, 30, 36, 41)));
    }
}

TEST(annotation_controller, FilledRectangleClickWithoutDrag_DoesNotCommitOrPushUndo) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::FilledRectangle));

    EXPECT_TRUE(controller.On_primary_press({15, 25}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_FALSE(controller.On_primary_release(undo_stack));

    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(undo_stack.Count(), 0u);
    EXPECT_EQ(undo_stack.Index(), 0);
}

TEST(annotation_controller, EllipseRelease_AddsAnnotationAndKeepsSelectionEmpty) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Ellipse));

    EXPECT_TRUE(controller.On_primary_press({20, 30}));
    EXPECT_TRUE(controller.On_pointer_move({35, 40}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    {
        auto const &ellipse =
            std::get<EllipseAnnotation>(controller.Annotations()[0].data);
        EXPECT_FALSE(ellipse.filled);
        EXPECT_EQ(ellipse.outer_bounds, (RectPx::From_ltrb(20, 30, 36, 41)));
    }
}

TEST(annotation_controller, FilledEllipseRelease_AddsAnnotationAndKeepsSelectionEmpty) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::FilledEllipse));

    EXPECT_TRUE(controller.On_primary_press({20, 30}));
    EXPECT_TRUE(controller.On_pointer_move({35, 40}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
    {
        auto const &ellipse =
            std::get<EllipseAnnotation>(controller.Annotations()[0].data);
        EXPECT_TRUE(ellipse.filled);
        EXPECT_EQ(ellipse.outer_bounds, (RectPx::From_ltrb(20, 30, 36, 41)));
    }
}

TEST(annotation_controller, FreehandDraftPointsTrackActiveGesture) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({12, 11}));
    EXPECT_TRUE(controller.On_pointer_move({14, 12}));

    ASSERT_EQ(controller.Draft_freehand_points().size(), 3u);
    EXPECT_EQ(controller.Draft_freehand_points()[0], (PointPx{10, 10}));
    EXPECT_EQ(controller.Draft_freehand_points()[2], (PointPx{14, 12}));
    EXPECT_EQ(controller.Draft_freehand_style(),
              std::optional<StrokeStyle>{StrokeStyle{}});

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_TRUE(controller.Draft_freehand_points().empty());
    EXPECT_EQ(controller.Draft_freehand_style(), std::nullopt);
}

TEST(annotation_controller, LineDraftTracksActiveGesture) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::None));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({20, 20}));

    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(controller.Draft_annotation()->Kind(), AnnotationKind::Line);
    {
        auto const &draft_line =
            std::get<LineAnnotation>(controller.Draft_annotation()->data);
        EXPECT_FALSE(draft_line.arrow_start);
        EXPECT_FALSE(draft_line.arrow_end);
        EXPECT_EQ(draft_line.start, (PointPx{10, 10}));
        EXPECT_EQ(draft_line.end, (PointPx{20, 20}));
    }
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
}

TEST(annotation_controller, ArrowDraftTracksActiveGesture) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::End));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({20, 20}));

    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(controller.Draft_annotation()->Kind(), AnnotationKind::Line);
    {
        auto const &draft_arrow =
            std::get<LineAnnotation>(controller.Draft_annotation()->data);
        EXPECT_FALSE(draft_arrow.arrow_start);
        EXPECT_TRUE(draft_arrow.arrow_end);
        EXPECT_EQ(draft_arrow.start, (PointPx{10, 10}));
        EXPECT_EQ(draft_arrow.end, (PointPx{20, 20}));
    }
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
}

TEST(annotation_controller, RectangleDraftTracksActiveGesture) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Rectangle));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({20, 20}));

    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(controller.Draft_annotation()->Kind(), AnnotationKind::Rectangle);
    {
        auto const &draft_rect =
            std::get<RectangleAnnotation>(controller.Draft_annotation()->data);
        EXPECT_FALSE(draft_rect.filled);
        EXPECT_EQ(draft_rect.outer_bounds, (RectPx::From_ltrb(10, 10, 21, 21)));
    }

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
}

TEST(annotation_controller, EllipseDraftTracksActiveGesture) {
    AnnotationController controller;
    UndoStack undo_stack;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Ellipse));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({20, 20}));

    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(controller.Draft_annotation()->Kind(), AnnotationKind::Ellipse);
    {
        auto const &draft_ellipse =
            std::get<EllipseAnnotation>(controller.Draft_annotation()->data);
        EXPECT_FALSE(draft_ellipse.filled);
        EXPECT_EQ(draft_ellipse.outer_bounds, (RectPx::From_ltrb(10, 10, 21, 21)));
    }

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
}

TEST(annotation_controller, ToolSize_ClampsToSupportedRange) {
    AnnotationController controller;

    // Freehand: step = physical px
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Freehand, 0));
    EXPECT_EQ(controller.Tool_physical_size(AnnotationToolId::Freehand), 1);
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Freehand, 500));
    EXPECT_EQ(controller.Tool_physical_size(AnnotationToolId::Freehand), 50);

    // Highlighter: physical = step + 10
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Highlighter, 0));
    EXPECT_EQ(controller.Tool_physical_size(AnnotationToolId::Highlighter), 11);
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Highlighter, 500));
    EXPECT_EQ(controller.Tool_physical_size(AnnotationToolId::Highlighter), 60);

    // Bubble: physical = step + 20
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Bubble, 0));
    EXPECT_EQ(controller.Tool_physical_size(AnnotationToolId::Bubble), 21);
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Bubble, 500));
    EXPECT_EQ(controller.Tool_physical_size(AnnotationToolId::Bubble), 70);

    // Obfuscate: step = physical block size
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Obfuscate, 0));
    EXPECT_EQ(controller.Tool_physical_size(AnnotationToolId::Obfuscate), 1);
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Obfuscate, 500));
    EXPECT_EQ(controller.Tool_physical_size(AnnotationToolId::Obfuscate), 50);
}

TEST(annotation_controller, ToolSize_AffectsDraftAndCommittedFreehandStyle) {
    AnnotationController controller;
    UndoStack undo_stack;

    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Freehand, 12));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    std::optional<StrokeStyle> const draft_style = controller.Draft_freehand_style();
    ASSERT_TRUE(draft_style.has_value());
    if (!draft_style.has_value()) {
        return;
    }
    EXPECT_EQ(draft_style.value().width_px, 12);

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data)
                  .style.width_px,
              12);
}

TEST(annotation_controller, ToolSize_AffectsDraftAndCommittedLineStyle) {
    AnnotationController controller;
    UndoStack undo_stack;

    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Line, 12));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Line));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(
        std::get<LineAnnotation>(controller.Draft_annotation()->data).style.width_px,
        12);

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(std::get<LineAnnotation>(controller.Annotations()[0].data).style.width_px,
              12);
}

TEST(annotation_controller, ToolSize_AffectsDraftAndCommittedArrowStyle) {
    AnnotationController controller;
    UndoStack undo_stack;

    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Line, 12));
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::End));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    {
        auto const &draft_arrow =
            std::get<LineAnnotation>(controller.Draft_annotation()->data);
        EXPECT_EQ(draft_arrow.style.width_px, 12);
        EXPECT_FALSE(draft_arrow.arrow_start);
        EXPECT_TRUE(draft_arrow.arrow_end);
    }

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    {
        auto const &arrow = std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(arrow.style.width_px, 12);
        EXPECT_FALSE(arrow.arrow_start);
        EXPECT_TRUE(arrow.arrow_end);
    }
}

TEST(annotation_controller, ToolSize_AffectsDraftAndCommittedHighlighterStyle) {
    AnnotationController controller;
    UndoStack undo_stack;

    // Highlighter physical = step + 10; step 2 → 12 px
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Highlighter, 2));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Highlighter));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    std::optional<StrokeStyle> const draft_style = controller.Draft_freehand_style();
    ASSERT_TRUE(draft_style.has_value());
    if (!draft_style.has_value()) {
        return;
    }
    EXPECT_EQ(draft_style.value().width_px, 12);
    EXPECT_EQ(draft_style.value().opacity_percent,
              controller.Highlighter_opacity_percent());

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    auto const &highlighter =
        std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data);
    EXPECT_EQ(highlighter.style.width_px, 12);
    EXPECT_EQ(highlighter.freehand_tip_shape, FreehandTipShape::Square);
    EXPECT_EQ(highlighter.style.opacity_percent,
              controller.Highlighter_opacity_percent());
}

TEST(annotation_controller, ToolSize_AffectsDraftAndCommittedRectangleStyle) {
    AnnotationController controller;
    UndoStack undo_stack;

    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Rectangle, 12));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Rectangle));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(std::get<RectangleAnnotation>(controller.Draft_annotation()->data)
                  .style.width_px,
              12);

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(
        std::get<RectangleAnnotation>(controller.Annotations()[0].data).style.width_px,
        12);
}

TEST(annotation_controller, ToolSize_AffectsDraftAndCommittedEllipseStyle) {
    AnnotationController controller;
    UndoStack undo_stack;

    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Ellipse, 12));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Ellipse));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(
        std::get<EllipseAnnotation>(controller.Draft_annotation()->data).style.width_px,
        12);

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(
        std::get<EllipseAnnotation>(controller.Annotations()[0].data).style.width_px,
        12);
}

TEST(annotation_controller, ObfuscateTool_BuildsCommittedBitmapFromSourceProvider) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;

    controller.Set_obfuscate_source_provider(&source_provider);
    EXPECT_TRUE(controller.Set_tool_size_step(AnnotationToolId::Obfuscate, 6));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Obfuscate));
    EXPECT_TRUE(controller.On_primary_press({10, 20}));
    EXPECT_TRUE(controller.On_pointer_move({30, 50}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(controller.Draft_annotation()->Kind(), AnnotationKind::Obfuscate);
    EXPECT_EQ(
        std::get<ObfuscateAnnotation>(controller.Draft_annotation()->data).block_size,
        6);

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    ASSERT_EQ(controller.Annotations().size(), 1u);
    ASSERT_EQ(source_provider.requests.size(), 1u);
    EXPECT_EQ(source_provider.requests[0].bounds, (RectPx::From_ltrb(10, 20, 31, 51)));
    EXPECT_EQ(source_provider.requests[0].lower_annotation_count, 0u);

    ObfuscateAnnotation const &obfuscate =
        std::get<ObfuscateAnnotation>(controller.Annotations()[0].data);
    EXPECT_EQ(obfuscate.bounds, (RectPx::From_ltrb(10, 20, 31, 51)));
    EXPECT_EQ(obfuscate.block_size, 6);
    EXPECT_EQ(obfuscate.bitmap_width_px, 21);
    EXPECT_EQ(obfuscate.bitmap_height_px, 31);
    EXPECT_FALSE(obfuscate.premultiplied_bgra.Empty());
}

TEST(annotation_controller,
     ActiveObfuscatePreviewIndices_TracksIntersectingHigherObfuscates) {
    AnnotationController controller;

    controller.Insert_annotation_at(
        0, Make_rectangle(1, RectPx::From_ltrb(10, 10, 31, 31), 2), std::nullopt);
    controller.Insert_annotation_at(
        1, Make_obfuscate(2, RectPx::From_ltrb(0, 0, 40, 40), 4), std::nullopt);
    controller.Insert_annotation_at(
        2, Make_obfuscate(3, RectPx::From_ltrb(20, 20, 60, 60), 4), std::nullopt);

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {15, 15}));
    EXPECT_TRUE(controller.On_pointer_move({30, 30}));

    EXPECT_EQ(controller.Active_obfuscate_preview_indices(),
              (std::vector<size_t>{1u, 2u}));
    EXPECT_TRUE(controller.On_cancel());
}

TEST(annotation_controller,
     ReactiveObfuscateRecompute_UpdatesAfterLowerMoveAndUndoRestores) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;

    controller.Set_obfuscate_source_provider(&source_provider);
    controller.Insert_annotation_at(
        0, Make_rectangle(1, RectPx::From_ltrb(10, 10, 31, 31), 2), std::nullopt);
    controller.Insert_annotation_at(
        1,
        Build_obfuscate_with_provider(source_provider, 2,
                                      RectPx::From_ltrb(5, 5, 40, 40), 4,
                                      controller.Annotations().first(1)),
        std::nullopt);
    uint32_t const before_signature =
        Obfuscate_bitmap_signature(controller.Annotations()[1]);

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {20, 20}));
    EXPECT_TRUE(controller.On_pointer_move({30, 35}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 2u);
    uint32_t const after_signature =
        Obfuscate_bitmap_signature(controller.Annotations()[1]);
    EXPECT_NE(after_signature, before_signature);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 2u);
    EXPECT_EQ(Obfuscate_bitmap_signature(controller.Annotations()[1]),
              before_signature);

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 2u);
    EXPECT_EQ(Obfuscate_bitmap_signature(controller.Annotations()[1]), after_signature);
}

TEST(annotation_controller,
     ReactiveObfuscateRecompute_UpdatesAfterLowerDeleteAndUndoRestores) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;

    controller.Set_obfuscate_source_provider(&source_provider);
    controller.Insert_annotation_at(
        0, Make_rectangle(1, RectPx::From_ltrb(10, 10, 31, 31), 2), std::nullopt);
    controller.Insert_annotation_at(
        1,
        Build_obfuscate_with_provider(source_provider, 2,
                                      RectPx::From_ltrb(5, 5, 40, 40), 4,
                                      controller.Annotations().first(1)),
        std::nullopt);
    uint32_t const before_signature =
        Obfuscate_bitmap_signature(controller.Annotations()[1]);

    ASSERT_TRUE(controller.Set_selected_annotation(1));
    EXPECT_TRUE(controller.Delete_selected_annotation(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    uint32_t const after_signature =
        Obfuscate_bitmap_signature(controller.Annotations()[0]);
    EXPECT_NE(after_signature, before_signature);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 2u);
    EXPECT_EQ(Obfuscate_bitmap_signature(controller.Annotations()[1]),
              before_signature);

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(Obfuscate_bitmap_signature(controller.Annotations()[0]), after_signature);
}

TEST(annotation_controller, AnnotationColor_AffectsDraftAndCommittedStrokeStyle) {
    AnnotationController controller;
    UndoStack undo_stack;
    COLORREF const green = RGB(0x12, 0xA4, 0x56);

    EXPECT_TRUE(controller.Set_annotation_color(green));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    std::optional<StrokeStyle> const draft_style = controller.Draft_freehand_style();
    ASSERT_TRUE(draft_style.has_value());
    if (!draft_style.has_value()) {
        return;
    }
    EXPECT_EQ(draft_style.value().color, green);

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data)
                  .style.color,
              green);
}

TEST(annotation_controller, HighlighterColor_AffectsDraftAndCommittedStrokeStyle) {
    AnnotationController controller;
    UndoStack undo_stack;
    COLORREF const green = RGB(0x12, 0xA4, 0x56);

    EXPECT_TRUE(controller.Set_highlighter_color(green));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Highlighter));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    std::optional<StrokeStyle> const draft_style = controller.Draft_freehand_style();
    ASSERT_TRUE(draft_style.has_value());
    if (!draft_style.has_value()) {
        return;
    }
    EXPECT_EQ(draft_style.value().color, green);
    EXPECT_EQ(controller.Annotation_color(), green);

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data)
                  .style.color,
              green);
}

TEST(annotation_controller, SetAnnotationColor_RoutesToHighlighterWhenActive) {
    AnnotationController controller;
    COLORREF const brush_color = RGB(0x11, 0x22, 0x33);
    COLORREF const highlighter_color = RGB(0x44, 0x55, 0x66);

    EXPECT_TRUE(controller.Set_brush_annotation_color(brush_color));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Highlighter));
    EXPECT_TRUE(controller.Set_annotation_color(highlighter_color));

    EXPECT_EQ(controller.Brush_annotation_color(), brush_color);
    EXPECT_EQ(controller.Highlighter_color(), highlighter_color);
    EXPECT_EQ(controller.Annotation_color(), highlighter_color);
}

TEST(annotation_controller, AnnotationColor_AffectsDraftAndCommittedLineStyle) {
    AnnotationController controller;
    UndoStack undo_stack;
    COLORREF const green = RGB(0x12, 0xA4, 0x56);

    EXPECT_TRUE(controller.Set_annotation_color(green));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Line));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(std::get<LineAnnotation>(controller.Draft_annotation()->data).style.color,
              green);

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(std::get<LineAnnotation>(controller.Annotations()[0].data).style.color,
              green);
}

TEST(annotation_controller, AnnotationColor_AffectsDraftAndCommittedArrowStyle) {
    AnnotationController controller;
    UndoStack undo_stack;
    COLORREF const green = RGB(0x12, 0xA4, 0x56);

    EXPECT_TRUE(controller.Set_annotation_color(green));
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::End));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    {
        auto const &draft_arrow =
            std::get<LineAnnotation>(controller.Draft_annotation()->data);
        EXPECT_EQ(draft_arrow.style.color, green);
        EXPECT_FALSE(draft_arrow.arrow_start);
        EXPECT_TRUE(draft_arrow.arrow_end);
    }

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    {
        auto const &arrow = std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(arrow.style.color, green);
        EXPECT_FALSE(arrow.arrow_start);
        EXPECT_TRUE(arrow.arrow_end);
    }
}

TEST(annotation_controller, AnnotationColor_AffectsDraftAndCommittedFilledRectangle) {
    AnnotationController controller;
    UndoStack undo_stack;
    COLORREF const green = RGB(0x12, 0xA4, 0x56);

    EXPECT_TRUE(controller.Set_annotation_color(green));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::FilledRectangle));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    {
        auto const &draft_rect =
            std::get<RectangleAnnotation>(controller.Draft_annotation()->data);
        EXPECT_EQ(draft_rect.style.color, green);
        EXPECT_TRUE(draft_rect.filled);
    }

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(
        std::get<RectangleAnnotation>(controller.Annotations()[0].data).style.color,
        green);
}

TEST(annotation_controller, AnnotationColor_AffectsDraftAndCommittedFilledEllipse) {
    AnnotationController controller;
    UndoStack undo_stack;
    COLORREF const green = RGB(0x12, 0xA4, 0x56);

    EXPECT_TRUE(controller.Set_annotation_color(green));
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::FilledEllipse));
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    {
        auto const &draft_ellipse =
            std::get<EllipseAnnotation>(controller.Draft_annotation()->data);
        EXPECT_EQ(draft_ellipse.style.color, green);
        EXPECT_TRUE(draft_ellipse.filled);
    }

    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(std::get<EllipseAnnotation>(controller.Annotations()[0].data).style.color,
              green);
}

TEST(annotation_controller, CancelDuringFreehand_ClearsDraftWithoutCommit) {
    AnnotationController controller;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({20, 10}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);

    EXPECT_TRUE(controller.On_cancel());
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
    EXPECT_TRUE(controller.Annotations().empty());
}

TEST(annotation_controller, CancelDuringLine_ClearsDraftWithoutCommit) {
    AnnotationController controller;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Line));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({25, 18}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);

    EXPECT_TRUE(controller.On_cancel());
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
    EXPECT_TRUE(controller.Annotations().empty());
}

TEST(annotation_controller, CancelDuringArrow_ClearsDraftWithoutCommit) {
    AnnotationController controller;
    EXPECT_TRUE(controller.Select_line_arrow_preset(LineArrowMode::End));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({25, 18}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);

    EXPECT_TRUE(controller.On_cancel());
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
    EXPECT_TRUE(controller.Annotations().empty());
}

TEST(annotation_controller, CancelDuringRectangle_ClearsDraftWithoutCommit) {
    AnnotationController controller;
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Rectangle));

    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_pointer_move({25, 18}));
    ASSERT_NE(controller.Draft_annotation(), nullptr);

    EXPECT_TRUE(controller.On_cancel());
    EXPECT_EQ(controller.Draft_annotation(), nullptr);
    EXPECT_TRUE(controller.Annotations().empty());
}

TEST(annotation_controller,
     AnnotationEditTargetAt_PrefersSelectedLineHandlesAndFallsBackToBody) {
    AnnotationController controller;
    controller.Insert_annotation_at(0, Make_line(1, {40, 40}, {80, 50}, 6),
                                    std::optional<uint64_t>{1});

    EXPECT_EQ(controller.Annotation_edit_target_at({40, 40}),
              (std::optional<AnnotationEditTarget>{
                  AnnotationEditTarget{1, AnnotationEditTargetKind::LineStartHandle}}));
    EXPECT_EQ(controller.Annotation_edit_target_at({80, 50}),
              (std::optional<AnnotationEditTarget>{
                  AnnotationEditTarget{1, AnnotationEditTargetKind::LineEndHandle}}));
    EXPECT_EQ(controller.Annotation_edit_target_at({60, 45}),
              (std::optional<AnnotationEditTarget>{
                  AnnotationEditTarget{1, AnnotationEditTargetKind::Body}}));
}

TEST(annotation_controller,
     AnnotationEditTargetAt_PrefersSelectedRectangleHandlesAndFallsBackToBody) {
    AnnotationController controller;
    controller.Insert_annotation_at(
        0, Make_rectangle(1, RectPx::From_ltrb(40, 40, 81, 81), 4),
        std::optional<uint64_t>{1});

    EXPECT_EQ(controller.Annotation_edit_target_at({40, 40}),
              (std::optional<AnnotationEditTarget>{AnnotationEditTarget{
                  1, AnnotationEditTargetKind::RectangleTopLeftHandle}}));
    EXPECT_EQ(controller.Annotation_edit_target_at({60, 40}),
              (std::optional<AnnotationEditTarget>{AnnotationEditTarget{
                  1, AnnotationEditTargetKind::RectangleTopHandle}}));
    EXPECT_EQ(controller.Annotation_edit_target_at({50, 42}),
              (std::optional<AnnotationEditTarget>{
                  AnnotationEditTarget{1, AnnotationEditTargetKind::Body}}));
    EXPECT_FALSE(Annotation_hits_point(controller.Annotations()[0], {60, 60}));
    EXPECT_EQ(controller.Annotation_edit_target_at({60, 60}),
              (std::optional<AnnotationEditTarget>{
                  AnnotationEditTarget{1, AnnotationEditTargetKind::Body}}));
}

TEST(annotation_controller,
     AnnotationEditTargetAt_PrefersSelectedEllipseHandlesAndFallsBackToBody) {
    AnnotationController controller;
    controller.Insert_annotation_at(
        0, Make_ellipse(1, RectPx::From_ltrb(40, 40, 81, 81), 4, true),
        std::optional<uint64_t>{1});

    EXPECT_EQ(controller.Annotation_edit_target_at({40, 40}),
              (std::optional<AnnotationEditTarget>{AnnotationEditTarget{
                  1, AnnotationEditTargetKind::RectangleTopLeftHandle}}));
    EXPECT_EQ(controller.Annotation_edit_target_at({60, 60}),
              (std::optional<AnnotationEditTarget>{
                  AnnotationEditTarget{1, AnnotationEditTargetKind::Body}}));
}

TEST(annotation_controller, AnnotationDragRelease_MovesAnnotationAndIsUndoable) {
    AnnotationController controller;
    UndoStack undo_stack;
    Annotation const original = Make_stroke(1, {{40, 40}, {60, 40}});
    RectPx const orig_bounds = Annotation_visual_bounds(original);
    RectPx const expected_bounds =
        RectPx::From_ltrb(orig_bounds.left + 20, orig_bounds.top + 20,
                          orig_bounds.right + 20, orig_bounds.bottom + 20);

    controller.Insert_annotation_at(0, original, std::nullopt);

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {50, 40}));
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});
    EXPECT_TRUE(controller.On_pointer_move({70, 60}));
    EXPECT_EQ(
        std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data).points[0],
        (PointPx{60, 60}));
    EXPECT_EQ(controller.Selected_annotation_bounds(),
              std::optional<RectPx>{expected_bounds});

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_FALSE(controller.Is_annotation_dragging());

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], original);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(
        std::get<FreehandStrokeAnnotation>(controller.Annotations()[0].data).points[0],
        (PointPx{60, 60}));
    EXPECT_EQ(controller.Selected_annotation_bounds(),
              std::optional<RectPx>{expected_bounds});
}

TEST(annotation_controller, CancelDuringAnnotationDrag_RestoresOriginalAnnotation) {
    AnnotationController controller;
    Annotation const original = Make_stroke(1, {{40, 40}, {60, 40}});
    controller.Insert_annotation_at(0, original, std::nullopt);

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {50, 40}));
    EXPECT_TRUE(controller.On_pointer_move({80, 70}));
    ASSERT_NE(controller.Annotations()[0], original);

    EXPECT_TRUE(controller.On_cancel());
    EXPECT_FALSE(controller.Is_annotation_dragging());
    EXPECT_EQ(controller.Annotations()[0], original);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});
}

TEST(annotation_controller, ArrowBodyDragRelease_PreservesArrowHeadCoverage) {
    AnnotationController controller;
    UndoStack undo_stack;
    Annotation const original = Make_line(1, {10, 10}, {50, 10}, 4, true, true);
    controller.Insert_annotation_at(0, original, std::optional<uint64_t>{1});

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {30, 10}));
    EXPECT_TRUE(controller.On_pointer_move({50, 25}));
    {
        auto const &moved_arrow =
            std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_TRUE(moved_arrow.arrow_start);
        EXPECT_TRUE(moved_arrow.arrow_end);
        EXPECT_EQ(moved_arrow.start, (PointPx{30, 25}));
        EXPECT_EQ(moved_arrow.end, (PointPx{70, 25}));
    }
    EXPECT_TRUE(Annotation_hits_point(controller.Annotations()[0], {70, 25}));
    EXPECT_TRUE(Annotation_hits_point(controller.Annotations()[0], {60, 22}));
    EXPECT_TRUE(Annotation_hits_point(controller.Annotations()[0], {30, 25}));
    EXPECT_TRUE(Annotation_hits_point(controller.Annotations()[0], {40, 22}));

    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], original);

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_TRUE(std::get<LineAnnotation>(controller.Annotations()[0].data).arrow_start);
    EXPECT_TRUE(std::get<LineAnnotation>(controller.Annotations()[0].data).arrow_end);
    EXPECT_TRUE(Annotation_hits_point(controller.Annotations()[0], {70, 25}));
    EXPECT_TRUE(Annotation_hits_point(controller.Annotations()[0], {60, 22}));
}

TEST(annotation_controller, LineEndpointDragRelease_UpdatesLineAndIsUndoable) {
    AnnotationController controller;
    UndoStack undo_stack;
    Annotation const original = Make_line(1, {40, 40}, {90, 40}, 6);
    controller.Insert_annotation_at(0, original, std::optional<uint64_t>{1});

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::LineStartHandle}, {40, 40}));
    EXPECT_EQ(
        controller.Active_annotation_edit_handle(),
        std::optional<AnnotationEditHandleKind>{AnnotationEditHandleKind::LineStart});
    EXPECT_TRUE(controller.On_pointer_move({60, 65}));
    {
        auto const &edited_line =
            std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(edited_line.start, (PointPx{60, 65}));
        EXPECT_EQ(edited_line.end, (PointPx{90, 40}));
    }

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Active_annotation_edit_handle(), std::nullopt);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], original);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    {
        auto const &redone_line =
            std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_EQ(redone_line.start, (PointPx{60, 65}));
        EXPECT_EQ(redone_line.end, (PointPx{90, 40}));
    }
}

TEST(annotation_controller, CancelDuringLineEndpointDrag_RestoresOriginalLine) {
    AnnotationController controller;
    Annotation const original = Make_line(1, {40, 40}, {90, 40}, 6);
    controller.Insert_annotation_at(0, original, std::optional<uint64_t>{1});

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::LineEndHandle}, {90, 40}));
    EXPECT_TRUE(controller.On_pointer_move({120, 70}));
    ASSERT_NE(controller.Annotations()[0], original);

    EXPECT_TRUE(controller.On_cancel());
    EXPECT_EQ(controller.Active_annotation_edit_handle(), std::nullopt);
    EXPECT_EQ(controller.Annotations()[0], original);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});
}

TEST(annotation_controller, ArrowEndpointDragRelease_UpdatesArrowAndPreservesHead) {
    AnnotationController controller;
    UndoStack undo_stack;
    Annotation const original = Make_line(1, {40, 40}, {90, 40}, 6, true, true);
    controller.Insert_annotation_at(0, original, std::optional<uint64_t>{1});

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::LineEndHandle}, {90, 40}));
    EXPECT_EQ(
        controller.Active_annotation_edit_handle(),
        std::optional<AnnotationEditHandleKind>{AnnotationEditHandleKind::LineEnd});
    EXPECT_TRUE(controller.On_pointer_move({120, 70}));
    {
        auto const &edited_arrow =
            std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_TRUE(edited_arrow.arrow_start);
        EXPECT_TRUE(edited_arrow.arrow_end);
        EXPECT_EQ(edited_arrow.start, (PointPx{40, 40}));
        EXPECT_EQ(edited_arrow.end, (PointPx{120, 70}));
    }

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Active_annotation_edit_handle(), std::nullopt);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], original);

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    {
        auto const &redone_arrow =
            std::get<LineAnnotation>(controller.Annotations()[0].data);
        EXPECT_TRUE(redone_arrow.arrow_start);
        EXPECT_TRUE(redone_arrow.arrow_end);
        EXPECT_EQ(redone_arrow.end, (PointPx{120, 70}));
    }
}

TEST(annotation_controller, RectangleHandleDragRelease_UpdatesBoundsAndIsUndoable) {
    AnnotationController controller;
    UndoStack undo_stack;
    Annotation const original = Make_rectangle(1, RectPx::From_ltrb(40, 40, 81, 81), 6);
    controller.Insert_annotation_at(0, original, std::optional<uint64_t>{1});

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::RectangleRightHandle},
        {80, 60}));
    EXPECT_EQ(controller.Active_annotation_edit_handle(),
              std::optional<AnnotationEditHandleKind>{
                  AnnotationEditHandleKind::RectangleRight});
    EXPECT_TRUE(controller.On_pointer_move({100, 60}));
    EXPECT_EQ(
        std::get<RectangleAnnotation>(controller.Annotations()[0].data).outer_bounds,
        (RectPx::From_ltrb(40, 40, 101, 81)));

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Active_annotation_edit_handle(), std::nullopt);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], original);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(
        std::get<RectangleAnnotation>(controller.Annotations()[0].data).outer_bounds,
        (RectPx::From_ltrb(40, 40, 101, 81)));
}

TEST(annotation_controller, EllipseHandleDragRelease_UpdatesBoundsAndIsUndoable) {
    AnnotationController controller;
    UndoStack undo_stack;
    Annotation const original = Make_ellipse(1, RectPx::From_ltrb(40, 40, 81, 81), 6);
    controller.Insert_annotation_at(0, original, std::optional<uint64_t>{1});

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::RectangleRightHandle},
        {80, 60}));
    EXPECT_EQ(controller.Active_annotation_edit_handle(),
              std::optional<AnnotationEditHandleKind>{
                  AnnotationEditHandleKind::RectangleRight});
    EXPECT_TRUE(controller.On_pointer_move({100, 60}));
    EXPECT_EQ(
        std::get<EllipseAnnotation>(controller.Annotations()[0].data).outer_bounds,
        (RectPx::From_ltrb(40, 40, 101, 81)));

    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Active_annotation_edit_handle(), std::nullopt);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0], original);

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(
        std::get<EllipseAnnotation>(controller.Annotations()[0].data).outer_bounds,
        (RectPx::From_ltrb(40, 40, 101, 81)));
}

TEST(annotation_controller, DeleteSelectedAnnotation_IsUndoableAndRedoable) {
    AnnotationController controller;
    UndoStack undo_stack;

    controller.Insert_annotation_at(0, Make_stroke(1, {{20, 20}, {30, 20}}),
                                    std::nullopt);
    EXPECT_TRUE(controller.Set_selected_annotation(std::optional<uint64_t>{1}));
    ASSERT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    EXPECT_TRUE(controller.Delete_selected_annotation(undo_stack));
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);

    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});

    undo_stack.Redo();
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
}

TEST(annotation_controller, SelectedAnnotationBounds_FreehandUsesVisualBounds) {
    AnnotationController controller;
    Annotation const stroke = Make_stroke(1, {{40, 40}, {60, 40}});
    controller.Insert_annotation_at(0, stroke, std::nullopt);
    ASSERT_TRUE(controller.Set_selected_annotation(std::optional<uint64_t>{1}));

    EXPECT_EQ(controller.Selected_annotation_bounds(),
              std::optional<RectPx>{Annotation_visual_bounds(stroke)});
}

TEST(annotation_controller, SelectedAnnotationBounds_LineUsesVisualNotHitTestBounds) {
    AnnotationController controller;
    Annotation const line = Make_line(1, {10, 100}, {200, 100}, 2);
    controller.Insert_annotation_at(0, line, std::optional<uint64_t>{1});

    std::optional<RectPx> const bounds = controller.Selected_annotation_bounds();

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(*bounds, Annotation_visual_bounds(line));
    EXPECT_NE(*bounds, Annotation_bounds(line));
}

TEST(annotation_controller,
     ActiveAnnotationEditPreview_ReturnsSinglePreviewForEndpointEdits) {
    AnnotationController controller;
    Annotation const original = Make_line(1, {40, 40}, {90, 40}, 6);
    controller.Insert_annotation_at(0, original, std::optional<uint64_t>{1});

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::LineEndHandle}, {90, 40}));
    EXPECT_TRUE(controller.On_pointer_move({120, 70}));

    std::optional<AnnotationEditPreview> const preview =
        controller.Active_annotation_edit_preview();
    ASSERT_TRUE(preview.has_value());
    if (!preview.has_value()) {
        return;
    }
    AnnotationEditPreview const &preview_value = preview.value();
    EXPECT_EQ(preview_value.index, 0u);
    EXPECT_EQ(preview_value.annotation_before, original);
    ASSERT_TRUE(
        std::holds_alternative<LineAnnotation>(preview_value.annotation_after.data));
    EXPECT_EQ(std::get<LineAnnotation>(preview_value.annotation_after.data).end,
              (PointPx{120, 70}));
}

TEST(annotation_controller,
     ActiveAnnotationEditPreviews_ReturnMultipleEntriesForSelectionMove) {
    AnnotationController controller;
    controller.Insert_annotation_at(
        0, Make_rectangle(1, RectPx::From_ltrb(40, 40, 81, 81), 4), std::nullopt);
    controller.Insert_annotation_at(
        1, Make_ellipse(2, RectPx::From_ltrb(120, 50, 171, 101), 6), std::nullopt);
    std::array<uint64_t, 2> const selection_ids = {1, 2};
    ASSERT_TRUE(controller.Set_selected_annotations(selection_ids));

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{0, AnnotationEditTargetKind::SelectionBody}, {60, 60}));
    EXPECT_TRUE(controller.On_pointer_move({90, 100}));

    EXPECT_EQ(controller.Active_annotation_edit_preview(), std::nullopt);
    std::span<const AnnotationEditPreview> const previews =
        controller.Active_annotation_edit_previews();
    ASSERT_EQ(previews.size(), 2u);
    EXPECT_EQ(previews[0].index, 0u);
    EXPECT_EQ(
        std::get<RectangleAnnotation>(previews[0].annotation_after.data).outer_bounds,
        (RectPx::From_ltrb(70, 80, 111, 121)));
    EXPECT_EQ(previews[1].index, 1u);
    EXPECT_EQ(
        std::get<EllipseAnnotation>(previews[1].annotation_after.data).outer_bounds,
        (RectPx::From_ltrb(150, 90, 201, 141)));
}

TEST(annotation_controller, UpdateAnnotationAt_OptionalSelectionIdUpdatesSelection) {
    AnnotationController controller;
    controller.Insert_annotation_at(0, Make_line(1, {10, 10}, {30, 30}), std::nullopt);

    controller.Update_annotation_at(0, Make_line(1, {20, 20}, {40, 50}),
                                    std::optional<uint64_t>{1});

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(std::get<LineAnnotation>(controller.Annotations()[0].data).start,
              (PointPx{20, 20}));
    EXPECT_EQ(std::get<LineAnnotation>(controller.Annotations()[0].data).end,
              (PointPx{40, 50}));
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{1});
}

TEST(annotation_controller,
     EraseAnnotationAt_OptionalSelectionIdUpdatesOrClearsSelection) {
    AnnotationController controller;
    controller.Insert_annotation_at(0, Make_line(1, {10, 10}, {30, 30}), std::nullopt);
    controller.Insert_annotation_at(1, Make_line(2, {40, 40}, {60, 60}), std::nullopt);

    controller.Erase_annotation_at(0, std::optional<uint64_t>{2});
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Annotations()[0].id, 2u);
    EXPECT_EQ(controller.Selected_annotation_id(), std::optional<uint64_t>{2});

    controller.Erase_annotation_at(0, std::nullopt);
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Selected_annotation_id(), std::nullopt);
}

// ---------------------------------------------------------------------------
// Bubble tool — hotkey, font, counter
// ---------------------------------------------------------------------------

TEST(annotation_controller, ToggleToolByHotkey_ActivatesAndDeactivatesBubble) {
    AnnotationController controller;

    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'N'));
    EXPECT_EQ(controller.Active_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Bubble});
    EXPECT_TRUE(controller.Toggle_tool_by_hotkey(L'n'));
    EXPECT_EQ(controller.Active_tool(), std::nullopt);
}

TEST(annotation_controller, BubbleFontChoice_DefaultsToSans) {
    AnnotationController controller;
    EXPECT_EQ(controller.Bubble_current_font(), TextFontChoice::Sans);
}

TEST(annotation_controller, BubbleFontChoice_PersistsAfterSet) {
    AnnotationController controller;

    controller.Set_bubble_current_font(TextFontChoice::Serif);
    EXPECT_EQ(controller.Bubble_current_font(), TextFontChoice::Serif);

    controller.Set_bubble_current_font(TextFontChoice::Mono);
    EXPECT_EQ(controller.Bubble_current_font(), TextFontChoice::Mono);
}

TEST(annotation_controller, BubbleCounter_InitialValueIsOne) {
    AnnotationController controller;
    EXPECT_EQ(controller.Current_bubble_counter(), 1);
}

TEST(annotation_controller, BubblePlacement_ShowsSingleDraftOnPressAndMove) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));

    EXPECT_TRUE(controller.On_primary_press({50, 50}));
    EXPECT_TRUE(controller.Has_active_gesture());
    EXPECT_TRUE(controller.Annotations().empty());
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(controller.Draft_annotation()->Kind(), AnnotationKind::Bubble);
    EXPECT_EQ(std::get<BubbleAnnotation>(controller.Draft_annotation()->data).center,
              (PointPx{50, 50}));

    EXPECT_TRUE(controller.On_pointer_move({80, 90}));
    EXPECT_TRUE(controller.Annotations().empty());
    ASSERT_NE(controller.Draft_annotation(), nullptr);
    EXPECT_EQ(std::get<BubbleAnnotation>(controller.Draft_annotation()->data).center,
              (PointPx{80, 90}));
}

TEST(annotation_controller, BubblePlacement_PlacesWithCurrentCounterThenIncrements) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;
    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));

    EXPECT_EQ(controller.Current_bubble_counter(), 1);
    EXPECT_TRUE(controller.On_primary_press({50, 50}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(
        std::get<BubbleAnnotation>(controller.Annotations()[0].data).counter_value, 1);
    EXPECT_EQ(controller.Current_bubble_counter(), 2);
}

TEST(annotation_controller, BubblePlacement_UndoDecrementsCounter) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;
    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));

    EXPECT_TRUE(controller.On_primary_press({50, 50}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    undo_stack.Undo();
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Current_bubble_counter(), 1);
}

TEST(annotation_controller, BubblePlacement_RedoIncrementsCounter) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;
    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));

    EXPECT_TRUE(controller.On_primary_press({50, 50}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    undo_stack.Undo();
    EXPECT_EQ(controller.Current_bubble_counter(), 1);

    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Current_bubble_counter(), 2);
}

TEST(annotation_controller, BubblePlacement_DeleteDoesNotAffectCounter) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;
    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));

    EXPECT_TRUE(controller.On_primary_press({50, 50}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble)); // deactivate
    uint64_t const id = controller.Annotations()[0].id;
    EXPECT_TRUE(controller.Set_selected_annotation(std::optional<uint64_t>{id}));
    EXPECT_TRUE(controller.Delete_selected_annotation(undo_stack));
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Current_bubble_counter(), 2);
}

TEST(annotation_controller, BubblePlacement_UndoDeleteDoesNotAffectCounter) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;
    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));

    EXPECT_TRUE(controller.On_primary_press({50, 50}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));

    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble)); // deactivate
    uint64_t const id = controller.Annotations()[0].id;
    EXPECT_TRUE(controller.Set_selected_annotation(std::optional<uint64_t>{id}));
    EXPECT_TRUE(controller.Delete_selected_annotation(undo_stack));
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    undo_stack.Undo(); // undo Delete
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Current_bubble_counter(), 2);
}

TEST(annotation_controller, BubblePlacement_SwitchingToolsDoesNotResetCounter) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;
    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));

    EXPECT_TRUE(controller.On_primary_press({50, 50}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));   // off
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand)); // on
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand)); // off
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));   // back on
    EXPECT_EQ(controller.Current_bubble_counter(), 2);
}

TEST(annotation_controller, BubblePlacement_FullCounterSequence) {
    AnnotationController controller;
    FakeTextLayoutEngine engine;
    UndoStack undo_stack;
    controller.Set_text_layout_engine(&engine);
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble));

    // Add bubble: counter 1→2, shows "1"
    EXPECT_TRUE(controller.On_primary_press({10, 10}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Current_bubble_counter(), 2);
    EXPECT_EQ(
        std::get<BubbleAnnotation>(controller.Annotations()[0].data).counter_value, 1);

    // Add bubble: counter 2→3, shows "2"
    EXPECT_TRUE(controller.On_primary_press({20, 20}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Current_bubble_counter(), 3);
    EXPECT_EQ(
        std::get<BubbleAnnotation>(controller.Annotations()[1].data).counter_value, 2);

    // Undo(Add): counter 3→2, "2" removed
    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    // Delete "1": counter unchanged at 2
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble)); // deactivate
    uint64_t const id_1 = controller.Annotations()[0].id;
    EXPECT_TRUE(controller.Set_selected_annotation(std::optional<uint64_t>{id_1}));
    EXPECT_TRUE(controller.Delete_selected_annotation(undo_stack));
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    // Add bubble: counter 2→3, shows "2"
    EXPECT_TRUE(controller.Toggle_tool(AnnotationToolId::Bubble)); // reactivate
    EXPECT_TRUE(controller.On_primary_press({30, 30}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(controller.Current_bubble_counter(), 3);
    EXPECT_EQ(
        std::get<BubbleAnnotation>(controller.Annotations().back().data).counter_value,
        2);

    // Undo(Add): counter 3→2
    undo_stack.Undo();
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    // Undo(Delete): "1" restored, counter unchanged at 2
    undo_stack.Undo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    // Redo(Delete): "1" removed, counter unchanged at 2
    undo_stack.Redo();
    EXPECT_TRUE(controller.Annotations().empty());
    EXPECT_EQ(controller.Current_bubble_counter(), 2);

    // Redo(Add): "2" restored, counter 2→3
    undo_stack.Redo();
    ASSERT_EQ(controller.Annotations().size(), 1u);
    EXPECT_EQ(controller.Current_bubble_counter(), 3);
}

namespace {

// A rectangle under an obfuscate built from the provider, as committed.
void Insert_rect_under_obfuscate(AnnotationController &controller,
                                 RecordingObfuscateSourceProvider &source_provider) {
    controller.Insert_annotation_at(
        0, Make_rectangle(1, RectPx::From_ltrb(10, 10, 31, 31), 2), std::nullopt);
    controller.Insert_annotation_at(
        1,
        Build_obfuscate_with_provider(source_provider, 2,
                                      RectPx::From_ltrb(5, 5, 40, 40), 4,
                                      controller.Annotations().first(1)),
        std::nullopt);
}

} // namespace

TEST(annotation_controller, EditRelease_FailedRebuildOfMovedObfuscateFailsClosed) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    controller.Set_obfuscate_source_provider(&source_provider);
    Insert_rect_under_obfuscate(controller, source_provider);
    std::vector<Annotation> const before(controller.Annotations().begin(),
                                         controller.Annotations().end());

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{2, AnnotationEditTargetKind::Body}, {20, 20}));
    EXPECT_TRUE(controller.On_pointer_move({60, 70}));
    source_provider.fail_from_request = source_provider.requests.size();
    EXPECT_FALSE(controller.On_primary_release(undo_stack));

    // Not left stretched with no undo: the document is as before the edit, and the
    // overlay is told to close.
    EXPECT_TRUE(controller.Obfuscate_rebuild_failed());
    EXPECT_FALSE(controller.Has_active_edit_interaction());
    EXPECT_TRUE(std::ranges::equal(controller.Annotations(), before));
    EXPECT_FALSE(undo_stack.Can_undo());
}

TEST(annotation_controller, EditRelease_FailedReactiveRebuildFailsClosed) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    controller.Set_obfuscate_source_provider(&source_provider);
    Insert_rect_under_obfuscate(controller, source_provider);
    std::vector<Annotation> const before(controller.Annotations().begin(),
                                         controller.Annotations().end());

    // The rectangle moves under the obfuscate, whose rebuild then fails. It must not
    // keep its old raster silently.
    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {20, 20}));
    EXPECT_TRUE(controller.On_pointer_move({25, 26}));
    source_provider.fail_from_request = source_provider.requests.size();
    EXPECT_FALSE(controller.On_primary_release(undo_stack));

    EXPECT_TRUE(controller.Obfuscate_rebuild_failed());
    EXPECT_TRUE(std::ranges::equal(controller.Annotations(), before));
    EXPECT_FALSE(undo_stack.Can_undo());

    // The next release that works clears the flag.
    source_provider.fail_from_request = ~size_t{0};
    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {20, 20}));
    EXPECT_TRUE(controller.On_pointer_move({25, 26}));
    EXPECT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_FALSE(controller.Obfuscate_rebuild_failed());
}

TEST(annotation_controller, Delete_FailedReactiveRebuildChangesNothing) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    controller.Set_obfuscate_source_provider(&source_provider);
    Insert_rect_under_obfuscate(controller, source_provider);
    std::vector<Annotation> const before(controller.Annotations().begin(),
                                         controller.Annotations().end());

    ASSERT_TRUE(controller.Set_selected_annotation(1));
    source_provider.fail_from_request = source_provider.requests.size();
    EXPECT_FALSE(controller.Delete_selected_annotation(undo_stack));
    EXPECT_TRUE(controller.Obfuscate_rebuild_failed());
    EXPECT_TRUE(std::ranges::equal(controller.Annotations(), before));
    EXPECT_FALSE(undo_stack.Can_undo());
}

TEST(annotation_controller, RecomputeObfuscates_RebuildsEveryObfuscateFromNewSource) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    controller.Set_obfuscate_source_provider(&source_provider);
    Insert_rect_under_obfuscate(controller, source_provider);
    controller.Insert_annotation_at(
        2,
        Build_obfuscate_with_provider(source_provider, 3,
                                      RectPx::From_ltrb(30, 30, 70, 70), 4,
                                      controller.Annotations().first(2)),
        std::nullopt);
    uint32_t const lower_before =
        Obfuscate_bitmap_signature(controller.Annotations()[1]);
    uint32_t const upper_before =
        Obfuscate_bitmap_signature(controller.Annotations()[2]);

    // The capture is rebuilt with other pixels (Ctrl+K).
    constexpr uint32_t new_salt = 101;
    source_provider.salt = new_salt;
    ASSERT_TRUE(controller.Recompute_obfuscates());

    // Each raster is what a fresh commit builds now, in z-order: the upper one over
    // the lower one's new raster.
    Annotation const lower_expected = Build_obfuscate_with_provider(
        source_provider, 2, RectPx::From_ltrb(5, 5, 40, 40), 4,
        controller.Annotations().first(1));
    EXPECT_EQ(std::get<ObfuscateAnnotation>(controller.Annotations()[1].data)
                  .premultiplied_bgra,
              std::get<ObfuscateAnnotation>(lower_expected.data).premultiplied_bgra);
    Annotation const upper_expected = Build_obfuscate_with_provider(
        source_provider, 3, RectPx::From_ltrb(30, 30, 70, 70), 4,
        controller.Annotations().first(2));
    EXPECT_EQ(std::get<ObfuscateAnnotation>(controller.Annotations()[2].data)
                  .premultiplied_bgra,
              std::get<ObfuscateAnnotation>(upper_expected.data).premultiplied_bgra);
    EXPECT_NE(Obfuscate_bitmap_signature(controller.Annotations()[1]), lower_before);
    EXPECT_NE(Obfuscate_bitmap_signature(controller.Annotations()[2]), upper_before);

    source_provider.fail_from_request = source_provider.requests.size();
    EXPECT_FALSE(controller.Recompute_obfuscates());
}

TEST(annotation_controller, ObfuscatePreviewIndices_FollowZOrderAndCloseUpward) {
    // 0: obfuscate below the move (its source cannot change)
    // 1: the moved rectangle
    // 2: obfuscate the rectangle passes under
    // 3: obfuscate above 2, touching it, off the rectangle's path
    // 4: obfuscate above everything, touching nothing that changes
    std::vector<Annotation> annotations = {
        Make_obfuscate(10, RectPx::From_ltrb(0, 0, 40, 40), 4),
        Make_rectangle(11, RectPx::From_ltrb(10, 10, 30, 30), 2),
        Make_obfuscate(12, RectPx::From_ltrb(20, 0, 60, 40), 4),
        Make_obfuscate(13, RectPx::From_ltrb(50, 35, 90, 80), 4),
        Make_obfuscate(14, RectPx::From_ltrb(200, 200, 240, 240), 4),
    };
    Annotation const moved = Translate_annotation(annotations[1], {5, 0});
    std::array<AnnotationEditPreview, 1> const previews = {AnnotationEditPreview{
        .index = 1, .annotation_before = annotations[1], .annotation_after = moved}};
    annotations[1] = moved;
    EXPECT_EQ(Obfuscate_preview_indices(annotations, previews),
              (std::vector<size_t>{2u, 3u}));

    // An edited obfuscate is always in, and the ones it touches above it join.
    std::array<AnnotationEditPreview, 1> const obfuscate_edit = {
        AnnotationEditPreview{.index = 0,
                              .annotation_before = annotations[0],
                              .annotation_after = annotations[0]}};
    EXPECT_EQ(Obfuscate_preview_indices(annotations, obfuscate_edit),
              (std::vector<size_t>{0u, 2u, 3u}));
}

TEST(annotation_controller, ObfuscateFailureFlagClearsAtTheNextTextCommit) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    FakeTextLayoutEngine engine;
    controller.Set_text_layout_engine(&engine);
    controller.Set_obfuscate_source_provider(&source_provider);
    Insert_rect_under_obfuscate(controller, source_provider);
    ASSERT_TRUE(controller.Set_selected_annotation(1));
    source_provider.fail_from_request = source_provider.requests.size();
    ASSERT_FALSE(controller.Delete_selected_annotation(undo_stack));
    ASSERT_TRUE(controller.Obfuscate_rebuild_failed());

    // A new text commit (the window reads the flag after it) starts clear.
    TextAnnotation text{};
    text.runs = {TextRun{L"abc", {}}};
    text.visual_bounds = RectPx::From_ltrb(100, 100, 130, 120);
    controller.Commit_text_annotation(undo_stack, std::move(text));
    EXPECT_FALSE(controller.Obfuscate_rebuild_failed());
}

namespace {

// 0: rectangle S, 1: obfuscate A over S, 2: obfuscate C over A but off S, 3: obfuscate
// B away from everything, 4: rectangle U above all of them, over A and C.
constexpr RectPx kRebuildRect = RectPx::From_ltrb(10, 10, 31, 31);
constexpr RectPx kRebuildA = RectPx::From_ltrb(5, 5, 40, 40);
constexpr RectPx kRebuildC = RectPx::From_ltrb(38, 5, 78, 40);
constexpr RectPx kRebuildB = RectPx::From_ltrb(200, 200, 240, 240);
constexpr RectPx kRebuildAbove = RectPx::From_ltrb(0, 0, 50, 50);
constexpr int32_t kRebuildBlock = 4;

[[nodiscard]] std::vector<Annotation> Rebuild_scene() {
    return {
        Make_rectangle(1, kRebuildRect, 2),
        Make_obfuscate(2, kRebuildA, kRebuildBlock),
        Make_obfuscate(3, kRebuildC, kRebuildBlock),
        Make_obfuscate(4, kRebuildB, kRebuildBlock),
        Make_rectangle(5, kRebuildAbove, 2),
    };
}

[[nodiscard]] RectPx Shifted(RectPx rect, int32_t by) {
    return RectPx::From_ltrb(rect.left + by, rect.top + by, rect.right + by,
                             rect.bottom + by);
}

} // namespace

TEST(annotation_controller, ObfuscatesToRebuild_UnchangedDocumentRebuildsNothing) {
    std::vector<Annotation> const scene = Rebuild_scene();
    EXPECT_TRUE(Obfuscates_to_rebuild(scene, scene, true).empty());
}

TEST(annotation_controller, ObfuscatesToRebuild_ChangeBelowReachesItAndClosesUpward) {
    std::vector<Annotation> const before = Rebuild_scene();
    std::vector<Annotation> after = before;
    after[0] = Make_rectangle(1, Shifted(kRebuildRect, 2), 2);
    // A over the rectangle, C over A; B is out of reach.
    EXPECT_EQ(Obfuscates_to_rebuild(before, after, false),
              (std::vector<size_t>{1u, 2u}));

    std::vector<Annotation> deleted = before;
    deleted.erase(deleted.begin());
    EXPECT_EQ(Obfuscates_to_rebuild(before, deleted, false),
              (std::vector<size_t>{0u, 1u}));
}

TEST(annotation_controller, ObfuscatesToRebuild_ChangeMovedUnderItReachesIt) {
    // The rectangle comes from away from every obfuscate: only its new bounds touch.
    constexpr int32_t far_px = 150;
    std::vector<Annotation> before = Rebuild_scene();
    before[0] = Make_rectangle(1, Shifted(kRebuildRect, far_px), 2);
    std::vector<Annotation> const after = Rebuild_scene();
    EXPECT_EQ(Obfuscates_to_rebuild(before, after, false),
              (std::vector<size_t>{1u, 2u}));
}

TEST(annotation_controller, ObfuscatesToRebuild_ChangeAboveDoesNotReachIt) {
    std::vector<Annotation> const before = Rebuild_scene();
    std::vector<Annotation> after = before;
    after[4] = Make_rectangle(5, Shifted(kRebuildAbove, 2), 2);
    EXPECT_TRUE(Obfuscates_to_rebuild(before, after, true).empty());
}

TEST(annotation_controller, ObfuscatesToRebuild_ChangedObfuscateIsStaleOnlyWhenAsked) {
    std::vector<Annotation> const before = Rebuild_scene();
    std::vector<Annotation> after = before;
    after[1] = Make_obfuscate(2, Shifted(kRebuildA, 1), kRebuildBlock);
    // C sits on A either way; A itself only when its raster may be a recorded one.
    EXPECT_EQ(Obfuscates_to_rebuild(before, after, false), (std::vector<size_t>{2u}));
    EXPECT_EQ(Obfuscates_to_rebuild(before, after, true),
              (std::vector<size_t>{1u, 2u}));
}

TEST(annotation_controller, ObfuscatesToRebuild_NewObfuscateIsAlwaysRebuilt) {
    std::vector<Annotation> const after = Rebuild_scene();
    std::vector<Annotation> before = after;
    before.erase(before.begin() + 3); // B comes back, as an undo of its delete does
    EXPECT_EQ(Obfuscates_to_rebuild(before, after, false), (std::vector<size_t>{3u}));
}

TEST(annotation_controller, ObfuscatesToRebuild_ReorderRebuildsEveryObfuscate) {
    std::vector<Annotation> const before = Rebuild_scene();
    std::vector<Annotation> after = before;
    std::swap(after[2], after[3]);
    EXPECT_EQ(Obfuscates_to_rebuild(before, after, false),
              (std::vector<size_t>{1u, 2u, 3u}));
}

namespace {

// The rebuild scene with every obfuscate committed from the provider, in z-order.
void Insert_rebuild_scene(AnnotationController &controller,
                          RecordingObfuscateSourceProvider &source_provider) {
    controller.Set_obfuscate_source_provider(&source_provider);
    std::vector<Annotation> const scene = Rebuild_scene();
    for (size_t index = 0; index < scene.size(); ++index) {
        Annotation annotation = scene[index];
        if (std::holds_alternative<ObfuscateAnnotation>(annotation.data)) {
            std::optional<Annotation> const built = Rebuild_obfuscate_from_source(
                annotation, controller.Annotations().first(index), source_provider);
            ASSERT_TRUE(built.has_value());
            annotation = *built;
        }
        controller.Insert_annotation_at(index, annotation, std::nullopt);
    }
}

[[nodiscard]] std::vector<RectPx>
Requested_bounds(RecordingObfuscateSourceProvider const &source_provider, size_t from) {
    std::vector<RectPx> bounds = {};
    for (size_t index = from; index < source_provider.requests.size(); ++index) {
        bounds.push_back(source_provider.requests[index].bounds);
    }
    return bounds;
}

// The document equals what rebuilding every obfuscate gives.
void Expect_same_as_full_rebuild(AnnotationController &controller) {
    std::vector<Annotation> const narrowed(controller.Annotations().begin(),
                                           controller.Annotations().end());
    ASSERT_TRUE(controller.Recompute_obfuscates());
    EXPECT_TRUE(std::ranges::equal(controller.Annotations(), narrowed));
}

} // namespace

TEST(annotation_controller, EditRelease_RebuildsOnlyReachedObfuscatesAsAFullRebuild) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    Insert_rebuild_scene(controller, source_provider);
    std::vector<Annotation> const before(controller.Annotations().begin(),
                                         controller.Annotations().end());

    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {20, 20}));
    EXPECT_TRUE(controller.On_pointer_move({22, 22}));
    size_t const from = source_provider.requests.size();
    ASSERT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(Requested_bounds(source_provider, from),
              (std::vector<RectPx>{kRebuildA, kRebuildC}));
    EXPECT_NE(controller.Annotations()[1], before[1]);
    EXPECT_NE(controller.Annotations()[2], before[2]);
    EXPECT_EQ(controller.Annotations()[3], before[3]);
    Expect_same_as_full_rebuild(controller);
}

TEST(annotation_controller, EditRelease_MovedObfuscateIsBuiltOnce) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    Insert_rebuild_scene(controller, source_provider);

    // B moves where nothing is below it: its own build is the only one.
    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{4, AnnotationEditTargetKind::Body}, {220, 220}));
    EXPECT_TRUE(controller.On_pointer_move({222, 222}));
    size_t const from = source_provider.requests.size();
    ASSERT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(Requested_bounds(source_provider, from),
              (std::vector<RectPx>{Shifted(kRebuildB, 2)}));
    Expect_same_as_full_rebuild(controller);
}

TEST(annotation_controller, Delete_RebuildsOnlyReachedObfuscatesAsAFullRebuild) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    Insert_rebuild_scene(controller, source_provider);

    ASSERT_TRUE(controller.Set_selected_annotation(1));
    size_t const from = source_provider.requests.size();
    ASSERT_TRUE(controller.Delete_selected_annotation(undo_stack));
    EXPECT_EQ(Requested_bounds(source_provider, from),
              (std::vector<RectPx>{kRebuildA, kRebuildC}));
    Expect_same_as_full_rebuild(controller);
}

TEST(annotation_controller, UndoRedo_RebuildRestoredAndReachedObfuscatesOnly) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    Insert_rebuild_scene(controller, source_provider);
    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{1, AnnotationEditTargetKind::Body}, {20, 20}));
    EXPECT_TRUE(controller.On_pointer_move({22, 22}));
    ASSERT_TRUE(controller.On_primary_release(undo_stack));

    // The capture changes (Ctrl+K): every raster is rebuilt outside the undo stack,
    // so the commands hold rasters from the old capture.
    constexpr uint32_t new_salt = 101;
    source_provider.salt = new_salt;
    ASSERT_TRUE(controller.Recompute_obfuscates());

    for (bool const redo : {false, true}) {
        std::vector<Annotation> const before(controller.Annotations().begin(),
                                             controller.Annotations().end());
        redo ? undo_stack.Redo() : undo_stack.Undo();
        size_t const from = source_provider.requests.size();
        ASSERT_TRUE(controller.Recompute_obfuscates_changed_since(before));
        // A and C came back with old rasters and the rectangle moved under A; B kept
        // its current raster.
        EXPECT_EQ(Requested_bounds(source_provider, from),
                  (std::vector<RectPx>{kRebuildA, kRebuildC}));
        EXPECT_EQ(controller.Annotations()[3], before[3]);
        Expect_same_as_full_rebuild(controller);
    }
}

TEST(annotation_controller, EditRelease_TwoOverlappingMovedObfuscatesEachBuiltOnce) {
    AnnotationController controller;
    RecordingObfuscateSourceProvider source_provider;
    UndoStack undo_stack;
    Insert_rebuild_scene(controller, source_provider);

    // Select both overlapping obfuscates A (id 2, index 1) and C (id 3, index 2) and
    // drag them together. Each must be rebuilt once in ascending z-order, not twice.
    ASSERT_TRUE(controller.Set_selected_annotations(std::array<uint64_t, 2>{2, 3}));
    ASSERT_TRUE(controller.Begin_annotation_edit(
        AnnotationEditTarget{0, AnnotationEditTargetKind::SelectionBody}, {60, 60}));
    EXPECT_TRUE(controller.On_pointer_move({64, 64}));

    size_t const from = source_provider.requests.size();
    ASSERT_TRUE(controller.On_primary_release(undo_stack));
    EXPECT_EQ(Requested_bounds(source_provider, from),
              (std::vector<RectPx>{Shifted(kRebuildA, 4), Shifted(kRebuildC, 4)}));
    Expect_same_as_full_rebuild(controller);
}

TEST(annotation_controller,
     SelectedAnnotationEditTargetAt_InspectsSelectedAnnotationsOnly) {
    AnnotationController controller;
    UndoStack undo_stack;

    // Commit a line (id 1), a rectangle (id 2), and a freehand stroke (id 3).
    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::Line));
    ASSERT_TRUE(controller.On_primary_press({10, 10}));
    ASSERT_TRUE(controller.On_pointer_move({64, 10}));
    ASSERT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::Rectangle));
    ASSERT_TRUE(controller.On_primary_press({100, 100}));
    ASSERT_TRUE(controller.On_pointer_move({164, 164}));
    ASSERT_TRUE(controller.On_primary_release(undo_stack));

    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));
    ASSERT_TRUE(controller.On_primary_press({256, 10}));
    ASSERT_TRUE(controller.On_pointer_move({256, 64}));
    ASSERT_TRUE(controller.On_primary_release(undo_stack));
    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::Freehand));

    ASSERT_EQ(controller.Annotations().size(), 3u);

    // Nothing selected: hovering any annotation handle or body returns nullopt.
    EXPECT_FALSE(controller.Selected_annotation_edit_target_at({10, 10}).has_value());
    EXPECT_FALSE(controller.Selected_annotation_edit_target_at({100, 100}).has_value());
    EXPECT_FALSE(controller.Selected_annotation_edit_target_at({128, 128}).has_value());
    EXPECT_FALSE(controller.Selected_annotation_edit_target_at({256, 32}).has_value());

    // Select only the rectangle (id 2): its handle and body hit, others return nullopt.
    ASSERT_TRUE(controller.Set_selected_annotation(2));
    std::optional<AnnotationEditTarget> const rect_handle =
        controller.Selected_annotation_edit_target_at({100, 100});
    ASSERT_TRUE(rect_handle.has_value());
    if (rect_handle.has_value()) {
        EXPECT_EQ(rect_handle->annotation_id, 2u);
        EXPECT_EQ(rect_handle->kind, AnnotationEditTargetKind::RectangleTopLeftHandle);
    }
    std::optional<AnnotationEditTarget> const rect_body =
        controller.Selected_annotation_edit_target_at({128, 128});
    ASSERT_TRUE(rect_body.has_value());
    if (rect_body.has_value()) {
        EXPECT_EQ(rect_body->annotation_id, 2u);
        EXPECT_EQ(rect_body->kind, AnnotationEditTargetKind::Body);
    }
    EXPECT_FALSE(controller.Selected_annotation_edit_target_at({10, 10}).has_value());
    EXPECT_FALSE(controller.Selected_annotation_edit_target_at({256, 32}).has_value());

    // Multi-selection of line (id 1) and rectangle (id 2): combined bounds hit as
    // SelectionBody while the unselected freehand stroke remains ignored.
    ASSERT_TRUE(controller.Set_selected_annotations(std::array<uint64_t, 2>{1, 2}));
    std::optional<AnnotationEditTarget> const group_target =
        controller.Selected_annotation_edit_target_at({64, 64});
    ASSERT_TRUE(group_target.has_value());
    if (group_target.has_value()) {
        EXPECT_EQ(group_target->kind, AnnotationEditTargetKind::SelectionBody);
    }
    EXPECT_FALSE(controller.Selected_annotation_edit_target_at({256, 32}).has_value());
}
