#include "greenflame_core/annotation_hit_test.h"

using namespace greenflame::core;

namespace {

Annotation Make_freehand(uint64_t id, std::initializer_list<PointPx> points,
                         StrokeStyle style = {},
                         FreehandTipShape tip_shape = FreehandTipShape::Round) {
    Annotation annotation{};
    annotation.id = id;
    annotation.data = FreehandStrokeAnnotation{
        .points = std::vector<PointPx>(points),
        .style = style,
        .freehand_tip_shape = tip_shape,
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
                     std::vector<uint8_t> premultiplied_bgra) {
    Annotation annotation{};
    annotation.id = id;
    TextAnnotation text{};
    text.origin = origin;
    text.visual_bounds = visual_bounds;
    text.bitmap_width_px = visual_bounds.Width();
    text.bitmap_height_px = visual_bounds.Height();
    text.bitmap_row_bytes = text.bitmap_width_px * 4;
    text.premultiplied_bgra = std::move(premultiplied_bgra);
    annotation.data = std::move(text);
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

} // namespace

TEST(annotation_hit_test, AnnotationHitsPoint_SquareFreehandUsesSquareTipCoverage) {
    Annotation const square_stroke = Make_freehand(
        6, {{10, 10}}, StrokeStyle{.width_px = 4}, FreehandTipShape::Square);

    EXPECT_TRUE(Annotation_hits_point(square_stroke, {11, 11}));
    EXPECT_FALSE(Annotation_hits_point(square_stroke, {12, 12}));
}

TEST(annotation_hit_test,
     AnnotationHitsPoint_SquareFreehandDiagonalUsesAxisAlignedSquareSweep) {
    Annotation const square_stroke = Make_freehand(
        7, {{10, 10}, {14, 14}}, StrokeStyle{.width_px = 2}, FreehandTipShape::Square);

    EXPECT_TRUE(Annotation_hits_point(square_stroke, {13, 11}));
    EXPECT_FALSE(Annotation_hits_point(square_stroke, {14, 10}));
}

TEST(annotation_hit_test, AnnotationHitsPoint_LineUsesSquareCaps) {
    Annotation const line = Make_line(8, {10, 10}, {20, 10}, 4);

    EXPECT_TRUE(Annotation_hits_point(line, {8, 10}));
    EXPECT_TRUE(Annotation_hits_point(line, {21, 10}));
    EXPECT_FALSE(Annotation_hits_point(line, {7, 10}));
    EXPECT_FALSE(Annotation_hits_point(line, {22, 10}));
}

TEST(annotation_hit_test, AnnotationHitsPoint_ArrowCoversTipAndHeadBase) {
    Annotation const arrow = Make_line(8, {10, 10}, {50, 10}, 4, true, false);

    EXPECT_TRUE(Annotation_hits_point(arrow, {50, 10}));
    EXPECT_TRUE(Annotation_hits_point(arrow, {40, 7}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {50, 2}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {20, 7}));
}

TEST(annotation_hit_test, AnnotationHitsPoint_StartArrowCoversStartTipAndBaseOnly) {
    Annotation const start_arrow = Make_line(8, {10, 10}, {50, 10}, 4, false, true);

    EXPECT_TRUE(Annotation_hits_point(start_arrow, {10, 10}));
    EXPECT_TRUE(Annotation_hits_point(start_arrow, {20, 7}));
    EXPECT_FALSE(Annotation_hits_point(start_arrow, {10, 2}));
    EXPECT_FALSE(Annotation_hits_point(start_arrow, {40, 7}));
}

TEST(annotation_hit_test, AnnotationHitsPoint_BothArrowsCoverBothHeads) {
    Annotation const double_arrow = Make_line(8, {10, 10}, {70, 10}, 4, true, true);

    EXPECT_TRUE(Annotation_hits_point(double_arrow, {10, 10}));
    EXPECT_TRUE(Annotation_hits_point(double_arrow, {20, 7}));
    EXPECT_TRUE(Annotation_hits_point(double_arrow, {70, 10}));
    EXPECT_TRUE(Annotation_hits_point(double_arrow, {60, 7}));
    EXPECT_FALSE(Annotation_hits_point(double_arrow, {40, 5}));
}

TEST(annotation_hit_test,
     AnnotationHitsPoint_ShortDoubleArrowClampsHeadsWithoutOverlap) {
    // 4px width has nominal head length 16px, so a 12px line clamps each head to 6px.
    Annotation const short_both = Make_line(8, {10, 10}, {22, 10}, 4, true, true);

    EXPECT_TRUE(Annotation_hits_point(short_both, {10, 10}));
    EXPECT_TRUE(Annotation_hits_point(short_both, {16, 10}));
    EXPECT_TRUE(Annotation_hits_point(short_both, {22, 10}));
    EXPECT_TRUE(Annotation_hits_point(short_both, {15, 8}));
    EXPECT_TRUE(Annotation_hits_point(short_both, {17, 8}));
    EXPECT_FALSE(Annotation_hits_point(short_both, {8, 10}));
    EXPECT_FALSE(Annotation_hits_point(short_both, {24, 10}));

    RectPx const bounds = Annotation_bounds(short_both);
    RectPx const visual = Annotation_visual_bounds(short_both);
    EXPECT_TRUE(visual.Contains({10, 10}));
    EXPECT_TRUE(visual.Contains({22, 10}));
    EXPECT_LE(bounds.left, visual.left);
    EXPECT_LE(bounds.top, visual.top);
    EXPECT_GE(bounds.right, visual.right);
    EXPECT_GE(bounds.bottom, visual.bottom);
}

TEST(annotation_hit_test, TranslateAnnotation_LineMovesEndpoints) {
    Annotation const line = Make_line(9, {20, 30}, {40, 30}, 6);

    Annotation const moved = Translate_annotation(line, {5, -3});

    auto const &moved_line = std::get<LineAnnotation>(moved.data);
    EXPECT_EQ(moved_line.start, (PointPx{25, 27}));
    EXPECT_EQ(moved_line.end, (PointPx{45, 27}));
}

TEST(annotation_hit_test, TranslateAnnotation_ArrowMovesEndpoints) {
    Annotation const arrow = Make_line(10, {20, 30}, {60, 45}, 6, true, true);

    Annotation const moved = Translate_annotation(arrow, {5, -3});

    auto const &moved_arrow = std::get<LineAnnotation>(moved.data);
    EXPECT_TRUE(moved_arrow.arrow_start);
    EXPECT_TRUE(moved_arrow.arrow_end);
    EXPECT_EQ(moved_arrow.start, (PointPx{25, 27}));
    EXPECT_EQ(moved_arrow.end, (PointPx{65, 42}));
}

TEST(annotation_hit_test, HitTestLineEndpointHandles_FavorsNearestVisibleHandle) {
    EXPECT_EQ(Hit_test_line_endpoint_handles({30, 40}, {90, 40}, {30, 40}),
              std::optional<AnnotationLineEndpoint>{AnnotationLineEndpoint::Start});
    EXPECT_EQ(Hit_test_line_endpoint_handles({30, 40}, {90, 40}, {90, 40}),
              std::optional<AnnotationLineEndpoint>{AnnotationLineEndpoint::End});
    EXPECT_EQ(Hit_test_line_endpoint_handles({50, 50}, {53, 50}, {51, 50}),
              std::optional<AnnotationLineEndpoint>{AnnotationLineEndpoint::Start});
    EXPECT_EQ(Hit_test_line_endpoint_handles({30, 40}, {90, 40}, {60, 40}),
              std::nullopt);
}

TEST(annotation_hit_test, HitTestLineEndpointHandles_UsesElevenPixelPickupArea) {
    EXPECT_EQ(Hit_test_line_endpoint_handles({30, 40}, {90, 40}, {35, 45}),
              std::optional<AnnotationLineEndpoint>{AnnotationLineEndpoint::Start});
    EXPECT_EQ(Hit_test_line_endpoint_handles({30, 40}, {90, 40}, {36, 45}),
              std::nullopt);
}

TEST(annotation_hit_test, AnnotationHitsPoint_RectangleOuterBoundaryHit) {
    Annotation const rectangle =
        Make_rectangle(1, RectPx::From_ltrb(10, 20, 31, 41), 4, false);

    EXPECT_TRUE(Annotation_hits_point(rectangle, {10, 20}));
    EXPECT_TRUE(Annotation_hits_point(rectangle, {30, 40}));
    EXPECT_FALSE(Annotation_hits_point(rectangle, {31, 40}));
}

TEST(annotation_hit_test, RasterizeRectangle_OutlineStaysInsetFromOuterEdge) {
    Annotation const rectangle =
        Make_rectangle(1, RectPx::From_ltrb(10, 10, 21, 21), 3, false);

    EXPECT_TRUE(Annotation_hits_point(rectangle, {10, 10}));
    EXPECT_TRUE(Annotation_hits_point(rectangle, {20, 20}));
    EXPECT_FALSE(Annotation_hits_point(rectangle, {13, 13}));
}

TEST(annotation_hit_test, RasterizeRectangle_FilledIgnoresInteriorHole) {
    Annotation const rectangle =
        Make_rectangle(1, RectPx::From_ltrb(10, 10, 21, 21), 8, true);

    EXPECT_TRUE(Annotation_hits_point(rectangle, {10, 10}));
    EXPECT_TRUE(Annotation_hits_point(rectangle, {15, 15}));
    EXPECT_TRUE(Annotation_hits_point(rectangle, {20, 20}));
}

TEST(annotation_hit_test, AnnotationHitsPoint_EllipseOutlineUsesInteriorHole) {
    Annotation const ellipse =
        Make_ellipse(11, RectPx::From_ltrb(10, 10, 31, 31), 4, false);

    EXPECT_TRUE(Annotation_hits_point(ellipse, {20, 10}));
    EXPECT_TRUE(Annotation_hits_point(ellipse, {10, 20}));
    EXPECT_FALSE(Annotation_hits_point(ellipse, {20, 20}));
}

TEST(annotation_hit_test, AnnotationHitsPoint_FilledEllipseCoversInterior) {
    Annotation const ellipse =
        Make_ellipse(12, RectPx::From_ltrb(10, 10, 31, 31), 4, true);

    EXPECT_TRUE(Annotation_hits_point(ellipse, {20, 20}));
    EXPECT_TRUE(Annotation_hits_point(ellipse, {20, 10}));
    EXPECT_FALSE(Annotation_hits_point(ellipse, {10, 10}));
}

TEST(annotation_hit_test,
     RectangleResizeHandles_HideSideHandlesWhenTheyOverlapCorners) {
    std::array<bool, 8> const visible =
        Visible_rectangle_resize_handles(RectPx::From_ltrb(10, 10, 18, 18));

    EXPECT_TRUE(visible[static_cast<size_t>(SelectionHandle::TopLeft)]);
    EXPECT_TRUE(visible[static_cast<size_t>(SelectionHandle::TopRight)]);
    EXPECT_TRUE(visible[static_cast<size_t>(SelectionHandle::BottomRight)]);
    EXPECT_TRUE(visible[static_cast<size_t>(SelectionHandle::BottomLeft)]);
    EXPECT_FALSE(visible[static_cast<size_t>(SelectionHandle::Top)]);
    EXPECT_FALSE(visible[static_cast<size_t>(SelectionHandle::Right)]);
    EXPECT_FALSE(visible[static_cast<size_t>(SelectionHandle::Bottom)]);
    EXPECT_FALSE(visible[static_cast<size_t>(SelectionHandle::Left)]);
}

TEST(annotation_hit_test, HitTestRectangleResizeHandles_PrefersVisibleCorners) {
    EXPECT_EQ(
        Hit_test_rectangle_resize_handles(RectPx::From_ltrb(10, 10, 18, 18), {10, 10}),
        std::optional<SelectionHandle>{SelectionHandle::TopLeft});
    EXPECT_EQ(
        Hit_test_rectangle_resize_handles(RectPx::From_ltrb(10, 10, 40, 40), {25, 10}),
        std::optional<SelectionHandle>{SelectionHandle::Top});
}

TEST(annotation_hit_test, ResizeRectangleFromHandle_UsesInclusiveCursorForRightEdge) {
    RectPx const resized = Resize_rectangle_from_handle(
        RectPx::From_ltrb(10, 10, 21, 21), SelectionHandle::Right, {30, 15});

    EXPECT_EQ(resized, (RectPx::From_ltrb(10, 10, 31, 21)));
}

TEST(annotation_hit_test, TranslateAnnotation_RectangleMovesBounds) {
    Annotation const rectangle =
        Make_rectangle(2, RectPx::From_ltrb(10, 10, 21, 21), 2, false);

    Annotation const moved = Translate_annotation(rectangle, {5, -3});

    EXPECT_EQ(std::get<RectangleAnnotation>(moved.data).outer_bounds,
              (RectPx::From_ltrb(15, 7, 26, 18)));
}

TEST(annotation_hit_test, TranslateAnnotation_EllipseMovesBounds) {
    Annotation const ellipse = Make_ellipse(13, RectPx::From_ltrb(10, 10, 21, 21), 2);

    Annotation const moved = Translate_annotation(ellipse, {5, -3});

    EXPECT_EQ(std::get<EllipseAnnotation>(moved.data).outer_bounds,
              (RectPx::From_ltrb(15, 7, 26, 18)));
}

TEST(annotation_hit_test, AnnotationHitsPoint_TextUsesBitmapAlphaCoverage) {
    std::vector<uint8_t> bitmap(16u, 0);
    bitmap[7] = 255;  // pixel (1, 0) alpha
    bitmap[11] = 255; // pixel (0, 1) alpha
    Annotation const text =
        Make_text(3, {40, 50}, RectPx::From_ltrb(40, 50, 42, 52), std::move(bitmap));

    EXPECT_FALSE(Annotation_hits_point(text, {40, 50}));
    EXPECT_TRUE(Annotation_hits_point(text, {41, 50}));
    EXPECT_TRUE(Annotation_hits_point(text, {40, 51}));
    EXPECT_FALSE(Annotation_hits_point(text, {41, 51}));
}

TEST(annotation_hit_test, TranslateAnnotation_TextMovesOriginAndBounds) {
    std::vector<uint8_t> bitmap(16u, 0);
    Annotation const text =
        Make_text(4, {40, 50}, RectPx::From_ltrb(40, 50, 42, 52), std::move(bitmap));

    Annotation const moved = Translate_annotation(text, {5, -3});

    auto const &moved_text = std::get<TextAnnotation>(moved.data);
    EXPECT_EQ(moved_text.origin, (PointPx{45, 47}));
    EXPECT_EQ(moved_text.visual_bounds, (RectPx::From_ltrb(45, 47, 47, 49)));
}

TEST(annotation_hit_test, AnnotationHitsPoint_ObfuscateUsesNormalizedBounds) {
    Annotation const obfuscate =
        Make_obfuscate(5, RectPx::From_ltrb(30, 40, 51, 61), 4);

    EXPECT_TRUE(Annotation_hits_point(obfuscate, {30, 40}));
    EXPECT_TRUE(Annotation_hits_point(obfuscate, {50, 60}));
    EXPECT_FALSE(Annotation_hits_point(obfuscate, {51, 60}));
}

TEST(annotation_hit_test, TranslateAnnotation_ObfuscateMovesBounds) {
    Annotation const obfuscate =
        Make_obfuscate(6, RectPx::From_ltrb(10, 10, 21, 21), 4);

    Annotation const moved = Translate_annotation(obfuscate, {5, -3});

    EXPECT_EQ(std::get<ObfuscateAnnotation>(moved.data).bounds,
              (RectPx::From_ltrb(15, 7, 26, 18)));
}

TEST(annotation_hit_test, AnnotationSelectionFrameBounds_FreehandMatchesVisualBounds) {
    Annotation ann{};
    ann.id = 1;
    ann.data = FreehandStrokeAnnotation{
        .points = {PointPx{10, 20}, PointPx{30, 40}, PointPx{50, 20}},
        .style = {.width_px = 4},
    };

    EXPECT_EQ(Annotation_selection_frame_bounds(ann), Annotation_visual_bounds(ann));
}

TEST(annotation_hit_test, AnnotationSelectionFrameBounds_LineMatchesVisualBounds) {
    Annotation const line = Make_line(1, {10, 20}, {50, 60}, 4);

    EXPECT_EQ(Annotation_selection_frame_bounds(line), Annotation_visual_bounds(line));
}

TEST(annotation_hit_test,
     AnnotationSelectionFrameBounds_RectangleExpandsOutwardByOnePx) {
    Annotation const rect = Make_rectangle(1, RectPx::From_ltrb(10, 20, 50, 60), 4);

    EXPECT_EQ(Annotation_selection_frame_bounds(rect),
              (RectPx::From_ltrb(9, 19, 51, 61)));
}

TEST(annotation_hit_test, AnnotationSelectionFrameBounds_EllipseExpandsOutwardByOnePx) {
    Annotation const ellipse = Make_ellipse(1, RectPx::From_ltrb(10, 20, 50, 60), 4);

    EXPECT_EQ(Annotation_selection_frame_bounds(ellipse),
              (RectPx::From_ltrb(9, 19, 51, 61)));
}

TEST(annotation_hit_test,
     AnnotationSelectionFrameBounds_ObfuscateExpandsOutwardByOnePx) {
    Annotation const obfuscate =
        Make_obfuscate(7, RectPx::From_ltrb(10, 20, 50, 60), 4);

    EXPECT_EQ(Annotation_selection_frame_bounds(obfuscate),
              (RectPx::From_ltrb(9, 19, 51, 61)));
}

TEST(annotation_hit_test, AnnotationVisualBounds_FreehandMatchesHitTestBounds) {
    Annotation ann{};
    ann.id = 1;
    ann.data = FreehandStrokeAnnotation{
        .points = {PointPx{10, 20}, PointPx{30, 40}, PointPx{50, 20}},
        .style = {.width_px = 4},
    };

    EXPECT_EQ(Annotation_visual_bounds(ann), Annotation_bounds(ann));
}

TEST(annotation_hit_test, AnnotationVisualBounds_RectangleMatchesHitTestBounds) {
    Annotation const rect = Make_rectangle(1, RectPx::From_ltrb(10, 20, 50, 60), 4);

    EXPECT_EQ(Annotation_visual_bounds(rect), Annotation_bounds(rect));
}

TEST(annotation_hit_test, AnnotationVisualBounds_EllipseMatchesHitTestBounds) {
    Annotation const ellipse = Make_ellipse(1, RectPx::From_ltrb(10, 20, 50, 60), 4);

    EXPECT_EQ(Annotation_visual_bounds(ellipse), Annotation_bounds(ellipse));
}

TEST(annotation_hit_test, AnnotationVisualBounds_ObfuscateMatchesHitTestBounds) {
    Annotation const obfuscate =
        Make_obfuscate(7, RectPx::From_ltrb(10, 20, 50, 60), 4);

    EXPECT_EQ(Annotation_visual_bounds(obfuscate), Annotation_bounds(obfuscate));
}

TEST(annotation_hit_test, AnnotationVisualBounds_HorizontalLineExcludesCapAndPadding) {
    // 2px wide line from (10,100) to (200,100).
    // Tight rectangle corners: (10,99), (10,101), (200,99), (200,101).
    // -> From_ltrb(10, 99, 201, 102)
    // Hit-test bounds are larger due to cap extension and floor-1/ceil+2 padding.
    Annotation const line = Make_line(1, {10, 100}, {200, 100}, 2);

    RectPx const visual = Annotation_visual_bounds(line);
    RectPx const hit = Annotation_bounds(line);

    EXPECT_EQ(visual, (RectPx::From_ltrb(10, 99, 201, 102)));
    EXPECT_GT(visual.left, hit.left);
    EXPECT_GT(visual.top, hit.top);
    EXPECT_LT(visual.right, hit.right);
    EXPECT_LT(visual.bottom, hit.bottom);
}

TEST(annotation_hit_test, AnnotationVisualBounds_VerticalLineExcludesCapExtension) {
    // 4px wide vertical line from (50,10) to (50,90).
    // axis_v = (-1,0), half_w = 2.
    // Corners: (48,10), (52,10), (48,90), (52,90).
    // -> From_ltrb(48, 10, 53, 91)
    Annotation const line = Make_line(1, {50, 10}, {50, 90}, 4);

    EXPECT_EQ(Annotation_visual_bounds(line), (RectPx::From_ltrb(48, 10, 53, 91)));
}

TEST(annotation_hit_test, AnnotationHitsPoint_RoundFreehandSinglePointUsesCircularTip) {
    Annotation const stroke = Make_freehand(11, {{10, 10}}, StrokeStyle{.width_px = 4});

    EXPECT_TRUE(Annotation_hits_point(stroke, {10, 10}));
    EXPECT_FALSE(Annotation_hits_point(stroke, {12, 12}));
}

TEST(annotation_hit_test, AnnotationHitsPoint_EmptyFreehandMisses) {
    Annotation const stroke = Make_freehand(12, {}, StrokeStyle{.width_px = 4});

    EXPECT_FALSE(Annotation_hits_point(stroke, {10, 10}));
}

TEST(annotation_hit_test, AnnotationBoundsAndVisualBounds_ArrowIncludeHeadGeometry) {
    Annotation const end_arrow = Make_line(13, {10, 10}, {50, 10}, 4, true, false);
    Annotation const start_arrow = Make_line(14, {10, 10}, {50, 10}, 4, false, true);
    Annotation const both_arrow = Make_line(15, {10, 10}, {50, 10}, 4, true, true);

    for (Annotation const &arrow : {end_arrow, start_arrow, both_arrow}) {
        RectPx const bounds = Annotation_bounds(arrow);
        RectPx const visual = Annotation_visual_bounds(arrow);

        EXPECT_TRUE(bounds.Contains({10, 10}));
        EXPECT_TRUE(bounds.Contains({50, 10}));
        EXPECT_TRUE(visual.Contains({10, 10}));
        EXPECT_TRUE(visual.Contains({50, 10}));
        EXPECT_LE(bounds.left, visual.left);
        EXPECT_LE(bounds.top, visual.top);
        EXPECT_GE(bounds.right, visual.right);
        EXPECT_GE(bounds.bottom, visual.bottom);
    }

    RectPx const plain_visual =
        Annotation_visual_bounds(Make_line(16, {10, 10}, {50, 10}, 4, false, false));
    RectPx const start_visual = Annotation_visual_bounds(start_arrow);
    EXPECT_LT(start_visual.top, plain_visual.top);
    EXPECT_GT(start_visual.bottom, plain_visual.bottom);
}

TEST(annotation_hit_test, AnnotationHitsPoint_TextWithInvalidBitmapLayoutMisses) {
    {
        Annotation text = Make_text(14, {40, 50}, RectPx::From_ltrb(40, 50, 42, 52),
                                    std::vector<uint8_t>(16u, 0xFF));
        auto &text_data = std::get<TextAnnotation>(text.data);
        text_data.bitmap_row_bytes = 7;

        EXPECT_FALSE(Annotation_hits_point(text, {40, 50}));
    }

    {
        Annotation text = Make_text(15, {40, 50}, RectPx::From_ltrb(40, 50, 42, 52),
                                    std::vector<uint8_t>(16u, 0xFF));
        auto &text_data = std::get<TextAnnotation>(text.data);
        text_data.premultiplied_bgra.Assign(8u, 0xFF);

        EXPECT_FALSE(Annotation_hits_point(text, {41, 51}));
    }

    {
        Annotation text = Make_text(16, {40, 50}, RectPx::From_ltrb(40, 50, 42, 52),
                                    std::vector<uint8_t>(16u, 0xFF));
        EXPECT_FALSE(Annotation_hits_point(text, {42, 51}));
    }
}

TEST(annotation_hit_test, SelectionHelpers_NormalizeBoundsIntersectAndIndex) {
    Annotation const rect0 =
        Make_rectangle(1, RectPx::From_ltrb(0, 0, 11, 11), 2, true);
    Annotation const rect1 =
        Make_rectangle(2, RectPx::From_ltrb(5, 5, 16, 16), 2, true);
    std::vector<Annotation> const annotations = {rect0, rect1};

    AnnotationSelection const normalized =
        Normalize_annotation_selection(annotations, AnnotationSelection{2, 1, 2, 99});
    EXPECT_EQ(normalized, (AnnotationSelection{1, 2}));
    EXPECT_TRUE(Selection_contains_annotation_id(normalized, 2));
    EXPECT_FALSE(Selection_contains_annotation_id(normalized, 3));

    std::optional<RectPx> const bounds =
        Annotation_selection_bounds(annotations, normalized);
    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(*bounds, (RectPx::From_ltrb(-1, -1, 17, 17)));

    EXPECT_EQ(Annotation_ids_intersecting_selection_rect(
                  annotations, RectPx::From_ltrb(14, 14, 15, 15)),
              (AnnotationSelection{2}));
    EXPECT_TRUE(Annotation_ids_intersecting_selection_rect(
                    annotations, RectPx::From_ltrb(5, 5, 5, 5))
                    .empty());

    EXPECT_EQ(Index_of_topmost_annotation_at(annotations, {6, 6}),
              std::optional<size_t>{1});
    EXPECT_EQ(Index_of_annotation_id(annotations, 2), std::optional<size_t>{1});
    EXPECT_EQ(Index_of_annotation_id(annotations, 7), std::nullopt);
}

TEST(annotation_hit_test, HitTestRectangleResizeHandles_HiddenSideHandleDoesNotHit) {
    EXPECT_EQ(
        Hit_test_rectangle_resize_handles(RectPx::From_ltrb(10, 10, 31, 31), {20, 10}),
        std::nullopt);
}

TEST(annotation_hit_test, ResizeRectangleFromHandle_EmptyBoundsStayEmpty) {
    EXPECT_EQ(
        Resize_rectangle_from_handle(RectPx{}, SelectionHandle::TopLeft, {10, 10}),
        RectPx{});
}

TEST(annotation_hit_test, ResizeRectangleFromHandle_ClampsMinimumSizeForCrossedEdges) {
    RectPx const from_top_left = Resize_rectangle_from_handle(
        RectPx::From_ltrb(10, 10, 21, 21), SelectionHandle::TopLeft, {21, 21});
    EXPECT_EQ(from_top_left, (RectPx::From_ltrb(20, 20, 21, 21)));

    RectPx const from_left = Resize_rectangle_from_handle(
        RectPx::From_ltrb(10, 10, 21, 21), SelectionHandle::Left, {21, 15});
    EXPECT_EQ(from_left, (RectPx::From_ltrb(20, 10, 21, 21)));

    RectPx const from_top = Resize_rectangle_from_handle(
        RectPx::From_ltrb(10, 10, 21, 21), SelectionHandle::Top, {15, 21});
    EXPECT_EQ(from_top, (RectPx::From_ltrb(10, 20, 21, 21)));
}

TEST(annotation_hit_test, FreehandPointsBounds_CoverHalfTheStrokeWidth) {
    std::vector<PointPx> const points = {{-10, 5}, {20, -3}, {4, 4}};
    // Width 11: half is 5.5, rounded out to 6; right and bottom are exclusive.
    EXPECT_EQ(Freehand_points_bounds(points, 11), RectPx::From_ltrb(-16, -9, 27, 12));
    EXPECT_EQ(Freehand_points_bounds({}, 11), RectPx{});
}

TEST(annotation_hit_test,
     AnnotationHitsPoint_ZeroLengthArrowDoesNotCaptureDistantClicks) {
    Annotation const arrow = Make_line(17, {500, 400}, {500, 400}, 4, true);

    EXPECT_TRUE(Annotation_hits_point(arrow, {500, 400}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {0, 0}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {100, 100}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {900, 900}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {505, 400}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {495, 400}));
}

TEST(annotation_hit_test,
     AnnotationBoundsAndVisualBounds_ZeroLengthArrowStayLocalAndExcludeOrigin) {
    Annotation const arrow = Make_line(18, {500, 400}, {500, 400}, 4, true);
    Annotation const plain_line = Make_line(19, {500, 400}, {500, 400}, 4, false);

    RectPx const bounds = Annotation_bounds(arrow);
    RectPx const visual = Annotation_visual_bounds(arrow);

    EXPECT_EQ(bounds, Annotation_bounds(plain_line));
    EXPECT_EQ(visual, Annotation_visual_bounds(plain_line));
    EXPECT_TRUE(bounds.Contains({500, 400}));
    EXPECT_TRUE(visual.Contains({500, 400}));
    EXPECT_FALSE(bounds.Contains({0, 0}));
    EXPECT_FALSE(visual.Contains({0, 0}));
    EXPECT_FALSE(bounds.Contains({100, 100}));
    EXPECT_FALSE(visual.Contains({100, 100}));
    EXPECT_FALSE(bounds.Contains({900, 900}));
    EXPECT_FALSE(visual.Contains({900, 900}));
    EXPECT_GT(bounds.left, 490);
    EXPECT_GT(bounds.top, 390);
    EXPECT_LT(bounds.right, 510);
    EXPECT_LT(bounds.bottom, 410);
}

TEST(annotation_hit_test,
     IndexOfTopmostAnnotationAt_ZeroLengthArrowDoesNotShadowOtherAnnotations) {
    std::vector<Annotation> const annotations = {
        Make_rectangle(1, RectPx::From_ltrb(50, 50, 100, 100), 2, true),
        Make_line(2, {500, 400}, {500, 400}, 4, true),
    };

    EXPECT_EQ(Index_of_topmost_annotation_at(annotations, {75, 75}),
              std::optional<size_t>{0});
    EXPECT_EQ(Index_of_topmost_annotation_at(annotations, {10, 10}), std::nullopt);
    EXPECT_EQ(Index_of_topmost_annotation_at(annotations, {500, 400}),
              std::optional<size_t>{1});
}

TEST(annotation_hit_test, TextHitTest_RejectsSignedRowBytesOverflow) {
    TextAnnotation text{};
    text.visual_bounds = RectPx::From_ltrb(0, 0, 10, 10);
    text.bitmap_width_px = std::numeric_limits<int32_t>::max() / 2;
    text.bitmap_height_px = 1;
    text.bitmap_row_bytes = 4;
    text.premultiplied_bgra.Assign(4, 255);

    Annotation const annotation{.id = 1, .data = std::move(text)};
    EXPECT_FALSE(Annotation_hits_point(annotation, {0, 0}));
}

TEST(annotation_hit_test,
     AnnotationHitsPoint_FreehandRoundAndSquareBoundaryAndCullingAccuracy) {
    constexpr int32_t stroke_width = 4;
    StrokeStyle const style = {.width_px = stroke_width};
    Annotation const round_stroke = Make_freehand(1, {{10, 10}, {32, 10}, {32, 32}},
                                                  style, FreehandTipShape::Round);
    EXPECT_TRUE(Annotation_hits_point(round_stroke, {10, 10}));
    EXPECT_TRUE(Annotation_hits_point(round_stroke, {20, 10}));
    EXPECT_TRUE(Annotation_hits_point(round_stroke, {32, 20}));
    EXPECT_TRUE(Annotation_hits_point(round_stroke, {20, 11}));
    EXPECT_FALSE(Annotation_hits_point(round_stroke, {20, 13}));
    EXPECT_FALSE(Annotation_hits_point(round_stroke, {10, 32}));
    EXPECT_FALSE(Annotation_hits_point(round_stroke, {100, 100}));

    Annotation const square_stroke = Make_freehand(2, {{10, 10}, {32, 10}, {32, 32}},
                                                   style, FreehandTipShape::Square);
    EXPECT_TRUE(Annotation_hits_point(square_stroke, {10, 10}));
    EXPECT_TRUE(Annotation_hits_point(square_stroke, {20, 11}));
    EXPECT_TRUE(Annotation_hits_point(square_stroke, {32, 20}));
    EXPECT_FALSE(Annotation_hits_point(square_stroke, {20, 13}));
    EXPECT_FALSE(Annotation_hits_point(square_stroke, {10, 32}));
    EXPECT_FALSE(Annotation_hits_point(square_stroke, {100, 100}));
}

TEST(annotation_hit_test, AnnotationHitsPoint_LineAndArrowBoundaryAndCullingAccuracy) {
    constexpr int32_t thin_width = 2;
    constexpr int32_t thick_width = 8;
    constexpr int32_t diag_end = 64;
    constexpr int32_t mid = 32;
    constexpr int32_t far_coord = 256;

    Annotation const diag_line =
        Make_line(1, {0, 0}, {diag_end, diag_end}, thin_width, false);
    EXPECT_TRUE(Annotation_hits_point(diag_line, {0, 0}));
    EXPECT_TRUE(Annotation_hits_point(diag_line, {mid, mid}));
    EXPECT_TRUE(Annotation_hits_point(diag_line, {diag_end, diag_end}));
    // Empty corners of the diagonal's coarse bounding box must miss.
    EXPECT_FALSE(Annotation_hits_point(diag_line, {0, diag_end}));
    EXPECT_FALSE(Annotation_hits_point(diag_line, {diag_end, 0}));
    EXPECT_FALSE(Annotation_hits_point(diag_line, {far_coord, far_coord}));

    Annotation const arrow = Make_line(2, {10, 32}, {100, 32}, thick_width, true);
    // Shaft center and arrow tip must hit.
    EXPECT_TRUE(Annotation_hits_point(arrow, {10, 32}));
    EXPECT_TRUE(Annotation_hits_point(arrow, {32, 32}));
    EXPECT_TRUE(Annotation_hits_point(arrow, {100, 32}));
    // Points outside shaft half-width (4 px) near the start must miss, while wider
    // arrowhead wings near the end must still hit.
    constexpr int32_t head_x = 80;
    constexpr int32_t wing_y = 26;
    constexpr int32_t miss_near_start_y = 22;
    EXPECT_TRUE(Annotation_hits_point(arrow, {head_x, wing_y}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {20, miss_near_start_y}));
    EXPECT_FALSE(Annotation_hits_point(arrow, {far_coord, 32}));
}

TEST(annotation_hit_test, AnnotationSelectionBounds_EmptyAndMultiSubset) {
    std::vector<Annotation> const annotations = {
        Make_rectangle(1, RectPx::From_ltrb(10, 10, 32, 32), 2),
        Make_rectangle(2, RectPx::From_ltrb(64, 10, 100, 32), 2),
        Make_rectangle(3, RectPx::From_ltrb(256, 256, 288, 288), 2),
    };

    EXPECT_FALSE(Annotation_selection_bounds(annotations, {}).has_value());

    std::array<uint64_t, 2> const pair_ids = {1, 2};
    std::optional<RectPx> const pair_bounds =
        Annotation_selection_bounds(annotations, pair_ids);
    ASSERT_TRUE(pair_bounds.has_value());
    if (pair_bounds.has_value()) {
        EXPECT_EQ(*pair_bounds, RectPx::From_ltrb(9, 9, 101, 33));
    }
}

TEST(annotation_hit_test, SplineLine_VisualBoundsAndHitsFollowCurvedArch) {
    constexpr int32_t start_x = 20;
    constexpr int32_t baseline_y = 140;
    constexpr int32_t end_x = 220;
    constexpr int32_t peak_x = 120;
    constexpr int32_t peak_y = 40;

    Annotation spline{};
    spline.id = 42;
    spline.data = LineAnnotation{
        .start = {start_x, baseline_y},
        .end = {end_x, baseline_y},
        .control_points = {{peak_x, peak_y}},
        .style = StrokeStyle{.width_px = 4},
        .arrow_start = false,
        .arrow_end = true,
    };

    RectPx const visual = Annotation_visual_bounds(spline);
    EXPECT_LE(visual.top, peak_y);
    EXPECT_GE(visual.bottom, baseline_y);

    // Curve passes through the peak control point, not the empty straight chord below.
    EXPECT_TRUE(Annotation_hits_point(spline, {peak_x, peak_y}));
    EXPECT_FALSE(Annotation_hits_point(spline, {peak_x, baseline_y}));
}

TEST(annotation_hit_test, TranslateAnnotation_SplineMovesControlPoints) {
    constexpr int32_t delta_x = 15;
    constexpr int32_t delta_y = -7;
    constexpr int32_t cp1_x = 80;
    constexpr int32_t cp1_y = 30;
    constexpr int32_t cp2_x = 140;
    constexpr int32_t cp2_y = 90;

    Annotation spline{};
    spline.id = 43;
    spline.data = LineAnnotation{
        .start = {20, 60},
        .end = {200, 60},
        .control_points = {{cp1_x, cp1_y}, {cp2_x, cp2_y}},
        .style = StrokeStyle{.width_px = 4},
        .arrow_start = false,
        .arrow_end = true,
    };

    Annotation const moved = Translate_annotation(spline, {delta_x, delta_y});
    LineAnnotation const &moved_line = std::get<LineAnnotation>(moved.data);
    EXPECT_EQ(moved_line.start, (PointPx{20 + delta_x, 60 + delta_y}));
    EXPECT_EQ(moved_line.end, (PointPx{200 + delta_x, 60 + delta_y}));
    ASSERT_EQ(moved_line.control_points.size(), 2u);
    EXPECT_EQ(moved_line.control_points[0],
              (PointPx{cp1_x + delta_x, cp1_y + delta_y}));
    EXPECT_EQ(moved_line.control_points[1],
              (PointPx{cp2_x + delta_x, cp2_y + delta_y}));
}

TEST(annotation_hit_test, HitTestLineControlPointHandles_PicksNearestWithinPickupArea) {
    constexpr int32_t cp0_x = 80;
    constexpr int32_t cp0_y = 50;
    constexpr int32_t cp1_x = 84;
    constexpr int32_t cp1_y = 50;

    LineAnnotation line{};
    line.start = {10, 50};
    line.end = {200, 50};
    line.control_points = {{cp0_x, cp0_y}, {cp1_x, cp1_y}};

    EXPECT_EQ(Hit_test_line_control_point_handles(line, {cp0_x, cp0_y}),
              std::optional<size_t>{0u});
    EXPECT_EQ(Hit_test_line_control_point_handles(line, {83, cp1_y}),
              std::optional<size_t>{1u});
    EXPECT_EQ(Hit_test_line_control_point_handles(line, {cp0_x - 5, cp0_y + 5}),
              std::optional<size_t>{0u});
    EXPECT_EQ(Hit_test_line_control_point_handles(line, {cp0_x - 6, cp0_y + 5}),
              std::nullopt);
}
