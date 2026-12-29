#include "fake_text_layout_engine.h"
#include "greenflame_core/overlay_controller.h"

using namespace greenflame::core;

namespace {

constexpr COLORREF kColorRed = RGB(0xFF, 0x00, 0x00);
constexpr COLORREF kColorBlue = RGB(0x00, 0x00, 0xFF);
constexpr COLORREF kColorGreen = RGB(0x00, 0xFF, 0x00);
constexpr COLORREF kColorYellow = RGB(0xF7, 0xEB, 0x62);
constexpr COLORREF kColorPink = RGB(0xFF, 0x79, 0xB9);
constexpr int32_t kHighlighterWidthOffsetPx = 10;
constexpr int32_t kSelectionWidthPx = 400;
constexpr int32_t kSelectionHeightPx = 300;
constexpr int32_t kDefaultPointSize = 14;
constexpr int32_t kStepFive = 5;
constexpr int32_t kStepSix = 6;
constexpr int32_t kStepSeven = 7;
constexpr int32_t kStepTen = 10;
constexpr int32_t kStepTwelve = 12;
constexpr int32_t kOpacityFifty = 50;
constexpr int32_t kOpacitySixtySix = 66;
constexpr int32_t kOpacityOverMax = 150;
constexpr int32_t kOriginCoord = 40;
constexpr int32_t kEndX = 180;
constexpr int32_t kEndY = 120;
constexpr int32_t kRectLeft = 50;
constexpr int32_t kRectTop = 50;
constexpr int32_t kRectRight = 150;
constexpr int32_t kRectBottom = 130;
constexpr int32_t kObfLeft = 60;
constexpr int32_t kObfTop = 60;
constexpr int32_t kObfRight = 120;
constexpr int32_t kObfBottom = 100;
constexpr int32_t kBubbleDiameterPx = 30;
constexpr uint8_t kSourceFillByte = 0xAA;

class SizeAwareFakeTextLayoutEngine final : public ITextLayoutEngine {
  public:
    [[nodiscard]] int32_t Line_ascent(TextAnnotationBaseStyle const &) override {
        return 0;
    }

    [[nodiscard]] DraftTextLayoutResult Build_draft_layout(TextDraftBuffer const &buf,
                                                           PointPx origin) override {
        std::wstring const text = Flatten_text(buf.runs);
        DraftTextLayoutResult result{};
        if (!text.empty()) {
            int32_t const pt = std::max(1, buf.base_style.point_size);
            int32_t const family_extra = buf.base_style.font_family.empty() ? 0 : 4;
            int32_t const width = static_cast<int32_t>(text.size()) * pt + family_extra;
            int32_t const height = pt * 2;
            result.visual_bounds = RectPx::From_ltrb(
                origin.x, origin.y, origin.x + width, origin.y + height);
        }
        return result;
    }

    [[nodiscard]] int32_t Hit_test_point(TextDraftBuffer const &, PointPx,
                                         PointPx) override {
        return 0;
    }

    [[nodiscard]] int32_t Move_vertical(TextDraftBuffer const &, PointPx, int32_t, int,
                                        int32_t) override {
        return 0;
    }

    void Rasterize(TextAnnotation &annotation) override {
        ++rasterize_calls;
        annotation.bitmap_width_px = std::max(0, annotation.visual_bounds.Width());
        annotation.bitmap_height_px = std::max(0, annotation.visual_bounds.Height());
        annotation.bitmap_row_bytes = annotation.bitmap_width_px * 4;
        uint8_t const tag_byte =
            static_cast<uint8_t>(annotation.base_style.color & 0xFF);
        annotation.premultiplied_bgra.Assign(
            static_cast<size_t>(annotation.bitmap_row_bytes) *
                static_cast<size_t>(annotation.bitmap_height_px),
            tag_byte);
    }

    void Rasterize_bubble(BubbleAnnotation &annotation) override {
        int32_t const d = annotation.diameter_px;
        annotation.bitmap_width_px = d;
        annotation.bitmap_height_px = d;
        annotation.bitmap_row_bytes = d * 4;
        annotation.premultiplied_bgra.Assign(
            static_cast<size_t>(d) * static_cast<size_t>(d) * 4u, 0xFF);
    }

    int32_t rasterize_calls = 0;
};

class ConfigurableObfuscateSourceProvider final : public IObfuscateSourceProvider {
  public:
    [[nodiscard]] std::optional<BgraBitmap>
    Build_composited_source(RectPx bounds,
                            std::span<const Annotation> lower_annotations) override {
        ++build_calls;
        if (should_fail) {
            return std::nullopt;
        }
        RectPx const norm = bounds.Normalized();
        if (norm.Is_empty()) {
            return std::nullopt;
        }
        BgraBitmap bitmap{};
        bitmap.width_px = norm.Width();
        bitmap.height_px = norm.Height();
        bitmap.row_bytes = norm.Width() * 4;
        bitmap.premultiplied_bgra.assign(static_cast<size_t>(bitmap.row_bytes) *
                                             static_cast<size_t>(bitmap.height_px),
                                         kSourceFillByte);

        // Encode lower annotation styles into the top-left pixel so reactive
        // obfuscate recomputes produce distinct rasters when lower colors/widths
        // change.
        uint32_t color_acc = 0;
        for (Annotation const &ann : lower_annotations) {
            std::visit(Overloaded{
                           [&](FreehandStrokeAnnotation const &fh) {
                               color_acc ^= static_cast<uint32_t>(fh.style.color) ^
                                            static_cast<uint32_t>(fh.style.width_px);
                           },
                           [&](LineAnnotation const &line) {
                               color_acc ^= static_cast<uint32_t>(line.style.color) ^
                                            static_cast<uint32_t>(line.style.width_px);
                           },
                           [&](RectangleAnnotation const &rect) {
                               color_acc ^= static_cast<uint32_t>(rect.style.color) ^
                                            static_cast<uint32_t>(rect.filled ? 1 : 0);
                           },
                           [&](EllipseAnnotation const &ell) {
                               color_acc ^= static_cast<uint32_t>(ell.style.color) ^
                                            static_cast<uint32_t>(ell.filled ? 1 : 0);
                           },
                           [&](TextAnnotation const &text) {
                               color_acc ^=
                                   static_cast<uint32_t>(text.base_style.color) ^
                                   static_cast<uint32_t>(text.base_style.point_size);
                           },
                           [&](auto const &) {},
                       },
                       ann.data);
        }
        for (size_t i = 0; i + 3 < bitmap.premultiplied_bgra.size(); i += 4) {
            bitmap.premultiplied_bgra[i] =
                static_cast<uint8_t>((color_acc + i) & 0xFFu);
            bitmap.premultiplied_bgra[i + 1] =
                static_cast<uint8_t>(((color_acc >> 8u) + i) & 0xFFu);
            bitmap.premultiplied_bgra[i + 2] =
                static_cast<uint8_t>(((color_acc >> 16u) + i) & 0xFFu);
            bitmap.premultiplied_bgra[i + 3] = 255;
        }
        return bitmap;
    }

    int32_t build_calls = 0;
    bool should_fail = false;
};

struct OverlayHarness {
    OverlayController controller;

    OverlayHarness()
        : controller({
              MonitorWithBounds{
                  .bounds =
                      RectPx::From_ltrb(0, 0, kSelectionWidthPx, kSelectionHeightPx),
              },
          }) {
        controller.Set_final_selection(
            RectPx::From_ltrb(0, 0, kSelectionWidthPx, kSelectionHeightPx));
    }
    OverlayHarness(OverlayHarness const &) = delete;
    OverlayHarness &operator=(OverlayHarness const &) = delete;
    OverlayHarness(OverlayHarness &&) = delete;
    OverlayHarness &operator=(OverlayHarness &&) = delete;
};

void Draw_and_select_tool_drag(OverlayController &controller, AnnotationToolId tool,
                               PointPx start, PointPx end) {
    RectPx const desktop =
        RectPx::From_ltrb(0, 0, kSelectionWidthPx, kSelectionHeightPx);
    SnapEdges const empty_edges{};
    OverlayModifierState const no_mods{};
    ASSERT_EQ(controller.On_select_annotation_tool(tool), OverlayAction::Repaint);
    ASSERT_NE(controller.On_primary_press(no_mods, start, start, std::nullopt, 0,
                                          std::nullopt, desktop, empty_edges, 0, 0),
              OverlayAction::None);
    OverlayModifierState drag_mods{};
    drag_mods.primary_down = true;
    (void)controller.On_pointer_move(drag_mods, end, end, std::nullopt, desktop, 0, 0,
                                     0);
    ASSERT_NE(controller.On_primary_release(no_mods, end), OverlayAction::None);
    // Disarm tool back to default select mode.
    ASSERT_EQ(controller.On_select_annotation_tool(tool), OverlayAction::Repaint);
    ASSERT_FALSE(controller.Active_annotation_tool().has_value());
}

void Click_to_select(OverlayController &controller, PointPx pt) {
    RectPx const desktop =
        RectPx::From_ltrb(0, 0, kSelectionWidthPx, kSelectionHeightPx);
    SnapEdges const empty_edges{};
    OverlayModifierState const no_mods{};
    (void)controller.On_primary_press(no_mods, pt, pt, std::nullopt, 0, std::nullopt,
                                      desktop, empty_edges, 0, 0);
    (void)controller.On_primary_release(no_mods, pt);
}

} // namespace

TEST(AnnotationStyleEditTests, TextSizeStepInverseMatchesTableAndClamps) {
    EXPECT_EQ(Text_size_step_from_point_size(0), kMinToolSizeStep);
    EXPECT_EQ(Text_size_step_from_point_size(kTextSizePtTable.front()),
              kMinToolSizeStep);
    EXPECT_EQ(Text_size_step_from_point_size(kTextSizePtTable.back()),
              kMaxToolSizeStep);
    EXPECT_EQ(Text_size_step_from_point_size(kTextSizePtTable.back() + kStepTen),
              kMaxToolSizeStep);

    for (size_t i = 0; i < kTextSizePtTable.size(); ++i) {
        int32_t const expected_step = static_cast<int32_t>(i) + kMinToolSizeStep;
        EXPECT_EQ(Text_size_step_from_point_size(kTextSizePtTable[i]), expected_step);
    }

    // 14 pt is step 10 in kTextSizePtTable.
    EXPECT_EQ(Text_size_step_from_point_size(kDefaultPointSize), kStepTen);
}

TEST(AnnotationStyleEditTests, EditBrushColorAndWidthStrictlyScopedToSelection) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    ASSERT_TRUE(controller.Set_brush_annotation_color(kColorRed));
    controller.Set_tool_size_step(AnnotationToolId::Freehand, kStepFive);

    Draw_and_select_tool_drag(controller, AnnotationToolId::Freehand,
                              PointPx{kOriginCoord, kOriginCoord},
                              PointPx{kEndX, kOriginCoord});
    Click_to_select(controller, PointPx{kOriginCoord, kOriginCoord});
    ASSERT_TRUE(controller.Can_edit_selected_annotation());
    EXPECT_EQ(controller.Selected_annotation_size_step(), kStepFive);

    EXPECT_EQ(controller.Set_selected_annotation_color(kColorBlue),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(controller.Adjust_selected_annotation_size(2),
              OverlayAction::InvalidateFrozenCache);

    Annotation const *const edited = controller.Selected_annotation();
    ASSERT_NE(edited, nullptr);
    auto const *const brush = std::get_if<FreehandStrokeAnnotation>(&edited->data);
    ASSERT_NE(brush, nullptr);
    EXPECT_EQ(brush->style.color, kColorBlue);
    EXPECT_EQ(brush->style.width_px, kStepSeven);

    // Persisted tool defaults MUST remain untouched (strictly scoped!).
    EXPECT_EQ(controller.Brush_annotation_color(), kColorRed);
    EXPECT_EQ(controller.Tool_size_step(AnnotationToolId::Freehand), kStepFive);

    // Undo size, then undo color.
    ASSERT_TRUE(controller.Undo());
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.width_px,
              kStepFive);
    ASSERT_TRUE(controller.Undo());
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.color,
              kColorRed);
    ASSERT_TRUE(controller.Redo());
    ASSERT_TRUE(controller.Redo());
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.color,
              kColorBlue);
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.width_px,
              kStepSeven);
}

TEST(AnnotationStyleEditTests, EditHighlighterColorOpacityAndWidthPreservesOffset) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    ASSERT_TRUE(controller.Set_highlighter_color(kColorYellow));
    ASSERT_TRUE(controller.Set_highlighter_opacity_percent(kOpacityFifty));
    controller.Set_tool_size_step(AnnotationToolId::Highlighter, kStepTen);

    Draw_and_select_tool_drag(controller, AnnotationToolId::Highlighter,
                              PointPx{kOriginCoord, kOriginCoord},
                              PointPx{kEndX, kOriginCoord});
    Click_to_select(controller, PointPx{kOriginCoord, kOriginCoord});
    ASSERT_TRUE(controller.Can_edit_selected_annotation());
    EXPECT_EQ(controller.Selected_annotation_size_step(), kStepTen);

    EXPECT_EQ(controller.Set_selected_annotation_color(kColorPink),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(controller.Set_selected_highlighter_opacity_percent(kOpacitySixtySix),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(controller.Adjust_selected_annotation_size(2),
              OverlayAction::InvalidateFrozenCache);

    auto const &hi =
        std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data);
    EXPECT_EQ(hi.style.color, kColorPink);
    EXPECT_EQ(hi.style.opacity_percent, kOpacitySixtySix);
    EXPECT_EQ(hi.style.width_px, kStepTwelve + kHighlighterWidthOffsetPx);
    EXPECT_EQ(controller.Selected_annotation_size_step(), kStepTwelve);

    // Out-of-range opacity clamps cleanly to 100.
    EXPECT_EQ(controller.Set_selected_highlighter_opacity_percent(kOpacityOverMax),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.opacity_percent,
              StrokeStyle::kMaxOpacityPercent);

    // Tool defaults untouched.
    EXPECT_EQ(controller.Highlighter_color(), kColorYellow);
    EXPECT_EQ(controller.Highlighter_opacity_percent(), kOpacityFifty);
    EXPECT_EQ(controller.Tool_size_step(AnnotationToolId::Highlighter), kStepTen);
}

TEST(AnnotationStyleEditTests, EditLineColorWidthArrowModesAndEndpointToggles) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    (void)controller.Set_line_arrow_mode(LineArrowMode::End);
    ASSERT_EQ(controller.Line_arrow_mode(), LineArrowMode::End);
    ASSERT_TRUE(controller.Set_brush_annotation_color(kColorRed));
    controller.Set_tool_size_step(AnnotationToolId::Line, 2);

    Draw_and_select_tool_drag(controller, AnnotationToolId::Line,
                              PointPx{kOriginCoord, kOriginCoord},
                              PointPx{kEndX, kOriginCoord});
    Click_to_select(controller, PointPx{kOriginCoord + kStepTen, kOriginCoord});
    ASSERT_TRUE(controller.Can_edit_selected_annotation());

    EXPECT_EQ(
        controller.Toggle_selected_line_endpoint_arrow(AnnotationLineEndpoint::Start),
        OverlayAction::InvalidateFrozenCache);
    {
        auto const &line =
            std::get<LineAnnotation>(controller.Selected_annotation()->data);
        EXPECT_TRUE(line.arrow_start);
        EXPECT_TRUE(line.arrow_end);
    }

    EXPECT_EQ(
        controller.Toggle_selected_line_endpoint_arrow(AnnotationLineEndpoint::End),
        OverlayAction::InvalidateFrozenCache);
    {
        auto const &line =
            std::get<LineAnnotation>(controller.Selected_annotation()->data);
        EXPECT_TRUE(line.arrow_start);
        EXPECT_FALSE(line.arrow_end);
    }

    EXPECT_EQ(controller.Set_selected_line_arrow_mode(LineArrowMode::None),
              OverlayAction::InvalidateFrozenCache);
    {
        auto const &line =
            std::get<LineAnnotation>(controller.Selected_annotation()->data);
        EXPECT_FALSE(line.arrow_start);
        EXPECT_FALSE(line.arrow_end);
    }

    // Tool default arrow mode still End!
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::End);

    // Undo restores Start-only arrow.
    ASSERT_TRUE(controller.Undo());
    {
        auto const &line =
            std::get<LineAnnotation>(controller.Selected_annotation()->data);
        EXPECT_TRUE(line.arrow_start);
        EXPECT_FALSE(line.arrow_end);
    }
}

TEST(AnnotationStyleEditTests, EditRectangleAndEllipseFilledToggleAndBorderWidth) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    controller.Set_tool_size_step(AnnotationToolId::Rectangle, kStepFive);

    Draw_and_select_tool_drag(controller, AnnotationToolId::Rectangle,
                              PointPx{kRectLeft, kRectTop},
                              PointPx{kRectRight, kRectBottom});
    Click_to_select(controller, PointPx{kRectLeft + 1, kRectTop + 1});
    ASSERT_TRUE(controller.Can_edit_selected_annotation());
    EXPECT_EQ(controller.Selected_annotation_size_step(), kStepFive);

    // Switch Outlined -> Filled.
    EXPECT_EQ(controller.Set_selected_shape_filled(true),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(
        std::get<RectangleAnnotation>(controller.Selected_annotation()->data).filled);
    // Filled shapes have no border width to adjust.
    EXPECT_FALSE(controller.Selected_annotation_size_step().has_value());
    EXPECT_EQ(controller.Adjust_selected_annotation_size(2), OverlayAction::None);

    // Switch Filled -> Outlined restores editable width.
    EXPECT_EQ(controller.Set_selected_shape_filled(false),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(
        std::get<RectangleAnnotation>(controller.Selected_annotation()->data).filled);
    EXPECT_EQ(controller.Selected_annotation_size_step(), kStepFive);
    EXPECT_EQ(controller.Adjust_selected_annotation_size(1),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(controller.Selected_annotation_size_step(), kStepSix);

    // Same toggle on Ellipse.
    Draw_and_select_tool_drag(controller, AnnotationToolId::FilledEllipse,
                              PointPx{kRectLeft, kRectTop},
                              PointPx{kRectRight, kRectBottom});
    Click_to_select(controller, PointPx{(kRectLeft + kRectRight) / 2,
                                        (kRectTop + kRectBottom) / 2});
    ASSERT_TRUE(controller.Can_edit_selected_annotation());
    EXPECT_TRUE(
        std::get<EllipseAnnotation>(controller.Selected_annotation()->data).filled);
    EXPECT_FALSE(controller.Selected_annotation_size_step().has_value());
    EXPECT_EQ(controller.Set_selected_shape_filled(false),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(
        std::get<EllipseAnnotation>(controller.Selected_annotation()->data).filled);
    EXPECT_TRUE(controller.Selected_annotation_size_step().has_value());
}

TEST(AnnotationStyleEditTests, EditObfuscateBlurAndPixelateRebuildsRaster) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    ConfigurableObfuscateSourceProvider source_provider;
    controller.Set_obfuscate_source_provider(&source_provider);
    controller.Set_tool_size_step(AnnotationToolId::Obfuscate, kStepTen);

    Draw_and_select_tool_drag(controller, AnnotationToolId::Obfuscate,
                              PointPx{kObfLeft, kObfTop},
                              PointPx{kObfRight, kObfBottom});
    Click_to_select(controller,
                    PointPx{(kObfLeft + kObfRight) / 2, (kObfTop + kObfBottom) / 2});
    ASSERT_TRUE(controller.Can_edit_selected_annotation());
    EXPECT_EQ(controller.Selected_annotation_size_step(), kStepTen);

    uint64_t const initial_hash =
        std::get<ObfuscateAnnotation>(controller.Selected_annotation()->data)
            .raster_hash;

    // Color edits are ignored on Obfuscate.
    EXPECT_EQ(controller.Set_selected_annotation_color(kColorRed), OverlayAction::None);

    // Switch Pixelate -> Blur (block_size == 1).
    EXPECT_EQ(controller.Set_selected_obfuscate_blur_mode(true),
              OverlayAction::InvalidateFrozenCache);
    {
        auto const &obf =
            std::get<ObfuscateAnnotation>(controller.Selected_annotation()->data);
        EXPECT_EQ(obf.block_size, kObfuscateMinBlockSize);
        EXPECT_NE(obf.raster_hash, initial_hash);
    }

    // Switch Blur -> Pixelate (block_size == default 10).
    EXPECT_EQ(controller.Set_selected_obfuscate_blur_mode(false),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(std::get<ObfuscateAnnotation>(controller.Selected_annotation()->data)
                  .block_size,
              kObfuscateDefaultBlockSize);

    // Direct scroll sizing adjusts block_size without modifying tool default.
    EXPECT_EQ(controller.Adjust_selected_annotation_size(2),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(std::get<ObfuscateAnnotation>(controller.Selected_annotation()->data)
                  .block_size,
              kStepTwelve);
    EXPECT_EQ(controller.Tool_size_step(AnnotationToolId::Obfuscate), kStepTen);
}

TEST(AnnotationStyleEditTests,
     EditTextColorFontAndSizeRecomputesBoundsAndRasterWithoutMutatingDefaults) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    SizeAwareFakeTextLayoutEngine layout_engine;
    controller.Set_text_layout_engine(&layout_engine);
    ASSERT_TRUE(controller.Set_brush_annotation_color(kColorRed));
    ASSERT_TRUE(controller.Set_text_current_font(TextFontChoice::Sans));
    controller.Set_tool_size_step(AnnotationToolId::Text, kStepTen);

    // Create and commit a text annotation.
    ASSERT_EQ(controller.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    RectPx const desktop =
        RectPx::From_ltrb(0, 0, kSelectionWidthPx, kSelectionHeightPx);
    SnapEdges const empty_edges{};
    OverlayModifierState const no_mods{};
    PointPx const text_click{kOriginCoord, kOriginCoord};
    ASSERT_NE(controller.On_primary_press(no_mods, text_click, text_click, std::nullopt,
                                          0, std::nullopt, desktop, empty_edges, 0, 0),
              OverlayAction::None);
    ASSERT_NE(controller.Active_text_edit(), nullptr);
    controller.Active_text_edit()->On_text_input(L"Hi");
    ASSERT_TRUE(controller.Commit_active_text_edit());
    ASSERT_EQ(controller.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    ASSERT_EQ(controller.Annotations().size(), 1u);

    RectPx const initial_bounds =
        std::get<TextAnnotation>(controller.Annotations()[0].data).visual_bounds;
    Click_to_select(controller,
                    PointPx{initial_bounds.left + 2, initial_bounds.top + 2});
    ASSERT_TRUE(controller.Can_edit_selected_annotation());
    EXPECT_EQ(controller.Selected_annotation_size_step(), kStepTen);

    int32_t const raster_calls_before = layout_engine.rasterize_calls;
    EXPECT_EQ(controller.Set_selected_annotation_color(kColorBlue),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(controller.Set_selected_text_font(TextFontChoice::Mono),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(controller.Set_selected_text_font_family(L"JetBrains Mono"),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(controller.Adjust_selected_annotation_size(kStepFive),
              OverlayAction::InvalidateFrozenCache);

    auto const &text = std::get<TextAnnotation>(controller.Selected_annotation()->data);
    EXPECT_EQ(text.base_style.color, kColorBlue);
    EXPECT_EQ(text.base_style.font_family, L"JetBrains Mono");
    EXPECT_EQ(text.base_style.point_size,
              Text_point_size_from_step(kStepTen + kStepFive));
    EXPECT_GT(text.visual_bounds.Width(), initial_bounds.Width());
    EXPECT_GT(text.visual_bounds.Height(), initial_bounds.Height());
    EXPECT_GT(layout_engine.rasterize_calls, raster_calls_before);

    // Defaults remain completely untouched.
    EXPECT_EQ(controller.Brush_annotation_color(), kColorRed);
    EXPECT_EQ(controller.Text_current_font(), TextFontChoice::Sans);
    EXPECT_EQ(controller.Tool_size_step(AnnotationToolId::Text), kStepTen);
}

TEST(AnnotationStyleEditTests, BubbleCannotBeStyleEdited) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    SizeAwareFakeTextLayoutEngine layout_engine;
    controller.Set_text_layout_engine(&layout_engine);

    Draw_and_select_tool_drag(controller, AnnotationToolId::Bubble,
                              PointPx{kOriginCoord, kOriginCoord},
                              PointPx{kOriginCoord, kOriginCoord});
    Click_to_select(controller, PointPx{kOriginCoord, kOriginCoord});
    ASSERT_NE(controller.Selected_annotation(), nullptr);
    ASSERT_EQ(controller.Selected_annotation()->Kind(), AnnotationKind::Bubble);

    EXPECT_FALSE(controller.Can_edit_selected_annotation());
    EXPECT_FALSE(controller.Selected_annotation_size_step().has_value());
    EXPECT_EQ(controller.Set_selected_annotation_color(kColorBlue),
              OverlayAction::None);
    EXPECT_EQ(controller.Adjust_selected_annotation_size(2), OverlayAction::None);
    EXPECT_EQ(controller.Set_selected_text_font(TextFontChoice::Serif),
              OverlayAction::None);
}

TEST(AnnotationStyleEditTests, MultiSelectUiDeferredWhileCoreSpanApiIsReady) {
    AnnotationController controller;
    UndoStack undo_stack;
    SizeAwareFakeTextLayoutEngine layout_engine;
    controller.Set_text_layout_engine(&layout_engine);

    Annotation line{};
    line.id = 1;
    line.data = LineAnnotation{
        .start = PointPx{10, 10},
        .end = PointPx{100, 10},
        .style = {.width_px = 2, .color = kColorRed},
        .arrow_end = true,
    };
    Annotation rect{};
    rect.id = 2;
    rect.data = RectangleAnnotation{
        .outer_bounds = RectPx::From_ltrb(kRectLeft, kRectTop, kRectRight, kRectBottom),
        .style = {.width_px = 2, .color = kColorRed},
        .filled = false,
    };
    Annotation bubble{};
    bubble.id = 3;
    bubble.data = BubbleAnnotation{
        .center = PointPx{kEndX, kEndY},
        .diameter_px = kBubbleDiameterPx,
        .color = kColorRed,
        .counter_value = 1,
    };

    controller.Insert_annotation_at(0, std::move(line), std::nullopt);
    controller.Insert_annotation_at(1, std::move(rect), std::nullopt);
    controller.Insert_annotation_at(2, std::move(bubble), std::nullopt);

    std::array<uint64_t, 3> const all_ids = {1, 2, 3};
    ASSERT_TRUE(controller.Set_selected_annotations(all_ids));
    // Single-selection UI guard stays false for multi-select.
    EXPECT_FALSE(controller.Can_edit_selected_annotation());

    // Core span API updates compatible annotations atomically and skips Bubble!
    SelectedAnnotationStyleMutation mutation{};
    mutation.color = kColorGreen;
    mutation.description = "Batch recolor";
    ASSERT_TRUE(
        controller.Apply_style_mutation_to_annotations(undo_stack, all_ids, mutation));
    EXPECT_EQ(std::get<LineAnnotation>(controller.Annotations()[0].data).style.color,
              kColorGreen);
    EXPECT_EQ(
        std::get<RectangleAnnotation>(controller.Annotations()[1].data).style.color,
        kColorGreen);
    EXPECT_EQ(std::get<BubbleAnnotation>(controller.Annotations()[2].data).color,
              kColorRed);
    EXPECT_EQ(undo_stack.Count(), 1u);

    undo_stack.Undo();
    EXPECT_EQ(std::get<LineAnnotation>(controller.Annotations()[0].data).style.color,
              kColorRed);
    EXPECT_EQ(
        std::get<RectangleAnnotation>(controller.Annotations()[1].data).style.color,
        kColorRed);
}

TEST(AnnotationStyleEditTests,
     CoalescedSizeAdjustmentsUndoInSingleStepAndBreakOnBoundaries) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    controller.Set_tool_size_step(AnnotationToolId::Freehand, 2);

    Draw_and_select_tool_drag(controller, AnnotationToolId::Freehand,
                              PointPx{kOriginCoord, kOriginCoord},
                              PointPx{kEndX, kOriginCoord});
    Click_to_select(controller, PointPx{kOriginCoord, kOriginCoord});
    ASSERT_TRUE(controller.Can_edit_selected_annotation());

    // Five consecutive ticks coalesce into one Undo step (2 -> 7).
    for (int i = 0; i < kStepFive; ++i) {
        EXPECT_EQ(controller.Adjust_selected_annotation_size(1),
                  OverlayAction::InvalidateFrozenCache);
    }
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.width_px,
              kStepSeven);

    // One Undo reverts the entire burst back to 2!
    ASSERT_TRUE(controller.Undo());
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.width_px,
              2);

    // Redo restores 7!
    ASSERT_TRUE(controller.Redo());
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.width_px,
              kStepSeven);

    // Breaking coalescing starts a distinct second Undo entry (7 -> 10).
    controller.Break_selected_annotation_style_coalescing();
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(controller.Adjust_selected_annotation_size(1),
                  OverlayAction::InvalidateFrozenCache);
    }
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.width_px,
              kStepTen);

    // First Undo stops at 7; second Undo goes back to 2!
    ASSERT_TRUE(controller.Undo());
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.width_px,
              kStepSeven);
    ASSERT_TRUE(controller.Undo());
    EXPECT_EQ(std::get<FreehandStrokeAnnotation>(controller.Selected_annotation()->data)
                  .style.width_px,
              2);
}

TEST(AnnotationStyleEditTests,
     StyleEditBelowObfuscateRebuildsHigherObfuscateAndFailsClosed) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    ConfigurableObfuscateSourceProvider source_provider;
    controller.Set_obfuscate_source_provider(&source_provider);
    ASSERT_TRUE(controller.Set_brush_annotation_color(kColorRed));
    controller.Set_tool_size_step(AnnotationToolId::Line, 2);

    // Draw line first (index 0), then obfuscate overlapping its center (index 1).
    Draw_and_select_tool_drag(controller, AnnotationToolId::Line,
                              PointPx{kOriginCoord, kObfTop + kStepTen},
                              PointPx{kEndX, kObfTop + kStepTen});
    Draw_and_select_tool_drag(controller, AnnotationToolId::Obfuscate,
                              PointPx{kObfLeft, kObfTop},
                              PointPx{kObfRight, kObfBottom});
    ASSERT_EQ(controller.Annotations().size(), 2u);

    // Click exposed left segment of the line to select it.
    Click_to_select(controller, PointPx{kOriginCoord + 2, kObfTop + kStepTen});
    ASSERT_NE(controller.Selected_annotation(), nullptr);
    ASSERT_EQ(controller.Selected_annotation()->Kind(), AnnotationKind::Line);

    uint64_t const obf_hash_before =
        std::get<ObfuscateAnnotation>(controller.Annotations()[1].data).raster_hash;

    EXPECT_EQ(controller.Set_selected_annotation_color(kColorBlue),
              OverlayAction::InvalidateFrozenCache);
    uint64_t const obf_hash_after =
        std::get<ObfuscateAnnotation>(controller.Annotations()[1].data).raster_hash;
    EXPECT_NE(obf_hash_after, obf_hash_before);

    // Single Undo restores both the line color AND the obfuscate raster.
    ASSERT_TRUE(controller.Undo());
    EXPECT_EQ(std::get<LineAnnotation>(controller.Annotations()[0].data).style.color,
              kColorRed);
    EXPECT_EQ(
        std::get<ObfuscateAnnotation>(controller.Annotations()[1].data).raster_hash,
        obf_hash_before);

    // Source failure fails closed without mutating the document.
    source_provider.should_fail = true;
    EXPECT_EQ(controller.Set_selected_annotation_color(kColorGreen),
              OverlayAction::FailClose);
    EXPECT_TRUE(controller.Obfuscate_rebuild_failed());
    EXPECT_EQ(std::get<LineAnnotation>(controller.Annotations()[0].data).style.color,
              kColorRed);
}

TEST(AnnotationStyleEditTests, ToolHotkeysRemainInvariantWhileAnnotationSelected) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    ASSERT_TRUE(controller.Set_line_arrow_mode(LineArrowMode::None));
    Draw_and_select_tool_drag(controller, AnnotationToolId::Line,
                              PointPx{kOriginCoord, kOriginCoord},
                              PointPx{kEndX, kOriginCoord});
    Click_to_select(controller, PointPx{kOriginCoord + kStepTen, kOriginCoord});
    ASSERT_NE(controller.Selected_annotation(), nullptr);
    ASSERT_FALSE(
        std::get<LineAnnotation>(controller.Selected_annotation()->data).arrow_end);

    // Pressing 'A' arms the End Arrow creation tool and deselects without mutating
    // the previously selected plain line.
    EXPECT_EQ(controller.On_annotation_tool_hotkey(L'A', false),
              OverlayAction::Repaint);
    EXPECT_EQ(controller.Active_annotation_tool(), AnnotationToolId::Line);
    EXPECT_EQ(controller.Line_arrow_mode(), LineArrowMode::End);
    EXPECT_FALSE(controller.Has_selected_annotations());
    EXPECT_FALSE(std::get<LineAnnotation>(controller.Annotations()[0].data).arrow_end);
}

TEST(AnnotationStyleEditTests, ScopedEditsOnBentSplinePreserveControlPoints) {
    OverlayHarness harness;
    OverlayController &controller = harness.controller;
    (void)controller.Set_line_arrow_mode(LineArrowMode::End);
    ASSERT_EQ(controller.Line_arrow_mode(), LineArrowMode::End);
    ASSERT_TRUE(controller.Set_brush_annotation_color(kColorRed));
    controller.Set_tool_size_step(AnnotationToolId::Line, 2);

    PointPx const start{kOriginCoord, kOriginCoord};
    PointPx const end{kEndX, kOriginCoord};
    PointPx const mid{(kOriginCoord + kEndX) / 2, kOriginCoord};
    Draw_and_select_tool_drag(controller, AnnotationToolId::Line, start, end);
    Click_to_select(controller, mid);
    ASSERT_NE(controller.Selected_annotation(), nullptr);

    // Double-click curve midpoint to insert a spline bend point.
    ASSERT_EQ(controller.On_primary_double_press(mid),
              OverlayAction::InvalidateFrozenCache);
    std::vector<PointPx> const expected_points =
        std::get<LineAnnotation>(controller.Selected_annotation()->data).control_points;
    ASSERT_EQ(expected_points.size(), 1u);

    // Style mutations (color, width, arrowheads) preserve spline control points.
    EXPECT_EQ(controller.Set_selected_annotation_color(kColorBlue),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(controller.Adjust_selected_annotation_size(3),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(
        controller.Toggle_selected_line_endpoint_arrow(AnnotationLineEndpoint::Start),
        OverlayAction::InvalidateFrozenCache);
    {
        auto const &spline =
            std::get<LineAnnotation>(controller.Selected_annotation()->data);
        EXPECT_EQ(spline.control_points, expected_points);
        EXPECT_EQ(spline.style.color, kColorBlue);
        EXPECT_EQ(spline.style.width_px, kStepFive);
        EXPECT_TRUE(spline.arrow_start);
        EXPECT_TRUE(spline.arrow_end);
    }

    // Undo restores arrowheads while preserving spline control points.
    ASSERT_TRUE(controller.Undo());
    {
        auto const &spline =
            std::get<LineAnnotation>(controller.Selected_annotation()->data);
        EXPECT_EQ(spline.control_points, expected_points);
        EXPECT_FALSE(spline.arrow_start);
        EXPECT_TRUE(spline.arrow_end);
    }
}
