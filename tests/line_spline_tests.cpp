#include "greenflame_core/line_spline.h"

namespace greenflame::core {

namespace {

constexpr float kGeomTolerance = 1e-3F;
constexpr float kContinuityTolerance = 1e-2F;

[[nodiscard]] LineAnnotation
Make_test_line(PointPx start, PointPx end, std::vector<PointPx> control_points = {},
               int32_t width_px = 4, bool arrow_start = false, bool arrow_end = false) {
    LineAnnotation line{};
    line.start = start;
    line.end = end;
    line.control_points = std::move(control_points);
    line.style.width_px = width_px;
    line.arrow_start = arrow_start;
    line.arrow_end = arrow_end;
    return line;
}

[[nodiscard]] double Segment_knot_spacing(PointPx a, PointPx b) noexcept {
    constexpr double min_chord = 1e-3;
    double const chord =
        std::hypot(static_cast<double>(b.x - a.x), static_cast<double>(b.y - a.y));
    return std::sqrt(std::max(chord, min_chord));
}

} // namespace

TEST(line_spline, NaturalCubic_InterpolatesAllControlPoints) {
    constexpr int32_t start_x = 20;
    constexpr int32_t start_y = 140;
    constexpr int32_t p1_x = 120;
    constexpr int32_t p1_y = 40;
    constexpr int32_t p2_x = 230;
    constexpr int32_t p2_y = 150;
    constexpr int32_t p3_x = 310;
    constexpr int32_t p3_y = 70;
    constexpr int32_t end_x = 360;
    constexpr int32_t end_y = 56;

    LineAnnotation const line = Make_test_line(
        {start_x, start_y}, {end_x, end_y}, {{p1_x, p1_y}, {p2_x, p2_y}, {p3_x, p3_y}});
    LineSplineGeometry const geom = Build_line_spline_geometry(line);

    ASSERT_EQ(geom.cubic_segments.size(), 4u);
    std::vector<PointPx> const pts = Line_all_points(line);
    ASSERT_EQ(pts.size(), 5u);

    for (size_t i = 0; i < geom.cubic_segments.size(); ++i) {
        EXPECT_NEAR(geom.cubic_segments[i].p0.x, static_cast<float>(pts[i].x),
                    kGeomTolerance);
        EXPECT_NEAR(geom.cubic_segments[i].p0.y, static_cast<float>(pts[i].y),
                    kGeomTolerance);
        EXPECT_NEAR(geom.cubic_segments[i].p3.x, static_cast<float>(pts[i + 1].x),
                    kGeomTolerance);
        EXPECT_NEAR(geom.cubic_segments[i].p3.y, static_cast<float>(pts[i + 1].y),
                    kGeomTolerance);
    }
    EXPECT_TRUE(geom.has_shaft);
    EXPECT_EQ(geom.shaft_segments.size(), 4u);
}

TEST(line_spline, NaturalCubic_MaintainsC1C2ContinuityAndZeroEndCurvature) {
    constexpr int32_t p1_x = 90;
    constexpr int32_t p1_y = 20;
    constexpr int32_t p2_x = 210;
    constexpr int32_t p2_y = 180;
    constexpr int32_t end_x = 300;
    constexpr int32_t end_y = 60;

    LineAnnotation const line =
        Make_test_line({10, 100}, {end_x, end_y}, {{p1_x, p1_y}, {p2_x, p2_y}});
    LineSplineGeometry const geom = Build_line_spline_geometry(line);
    std::vector<PointPx> const pts = Line_all_points(line);
    ASSERT_EQ(geom.cubic_segments.size(), 3u);

    constexpr double bezier_d1_scale = 3.0;
    constexpr double bezier_d2_scale = 6.0;

    // Natural boundary condition: second derivative at t=0 of first segment is 0.
    CubicBezierSegment const &first = geom.cubic_segments.front();
    EXPECT_NEAR(first.p0.x - (2.0F * first.c1.x) + first.c2.x, 0.0F,
                kContinuityTolerance);
    EXPECT_NEAR(first.p0.y - (2.0F * first.c1.y) + first.c2.y, 0.0F,
                kContinuityTolerance);

    // Natural boundary condition: second derivative at t=1 of last segment is 0.
    CubicBezierSegment const &last = geom.cubic_segments.back();
    EXPECT_NEAR(last.c1.x - (2.0F * last.c2.x) + last.p3.x, 0.0F, kContinuityTolerance);
    EXPECT_NEAR(last.c1.y - (2.0F * last.c2.y) + last.p3.y, 0.0F, kContinuityTolerance);

    // Interior knots: C1 and C2 match with respect to centripetal parameter h_i.
    for (size_t i = 0; i + 1 < geom.cubic_segments.size(); ++i) {
        CubicBezierSegment const &left = geom.cubic_segments[i];
        CubicBezierSegment const &right = geom.cubic_segments[i + 1];
        double const h_left = Segment_knot_spacing(pts[i], pts[i + 1]);
        double const h_right = Segment_knot_spacing(pts[i + 1], pts[i + 2]);

        double const d1_left_x =
            bezier_d1_scale * static_cast<double>(left.p3.x - left.c2.x) / h_left;
        double const d1_right_x =
            bezier_d1_scale * static_cast<double>(right.c1.x - right.p0.x) / h_right;
        double const d1_left_y =
            bezier_d1_scale * static_cast<double>(left.p3.y - left.c2.y) / h_left;
        double const d1_right_y =
            bezier_d1_scale * static_cast<double>(right.c1.y - right.p0.y) / h_right;
        EXPECT_NEAR(d1_left_x, d1_right_x, kContinuityTolerance);
        EXPECT_NEAR(d1_left_y, d1_right_y, kContinuityTolerance);

        double const d2_left_x =
            bezier_d2_scale *
            static_cast<double>(left.c1.x - (2.0F * left.c2.x) + left.p3.x) /
            (h_left * h_left);
        double const d2_right_x =
            bezier_d2_scale *
            static_cast<double>(right.p0.x - (2.0F * right.c1.x) + right.c2.x) /
            (h_right * h_right);
        double const d2_left_y =
            bezier_d2_scale *
            static_cast<double>(left.c1.y - (2.0F * left.c2.y) + left.p3.y) /
            (h_left * h_left);
        double const d2_right_y =
            bezier_d2_scale *
            static_cast<double>(right.p0.y - (2.0F * right.c1.y) + right.c2.y) /
            (h_right * h_right);
        EXPECT_NEAR(d2_left_x, d2_right_x, kContinuityTolerance);
        EXPECT_NEAR(d2_left_y, d2_right_y, kContinuityTolerance);
    }
}

TEST(line_spline, DegenerateCoincidentPoints_RemainFinite) {
    constexpr int32_t coord = 50;
    LineAnnotation const line =
        Make_test_line({coord, coord}, {coord, coord}, {{coord, coord}, {coord, coord}},
                       4, true, true);
    LineSplineGeometry const geom = Build_line_spline_geometry(line);

    ASSERT_EQ(geom.cubic_segments.size(), 3u);
    for (CubicBezierSegment const &seg : geom.cubic_segments) {
        EXPECT_TRUE(std::isfinite(seg.p0.x));
        EXPECT_TRUE(std::isfinite(seg.c1.x));
        EXPECT_TRUE(std::isfinite(seg.c2.x));
        EXPECT_TRUE(std::isfinite(seg.p3.x));
    }
    EXPECT_TRUE(std::isfinite(geom.total_arc_length));
}

TEST(line_spline, Arrowheads_BuildHeadsAndTrimShaftOnCurvedArrow) {
    constexpr int32_t mid_x = 150;
    constexpr int32_t mid_y = 20;
    constexpr int32_t end_x = 280;
    constexpr int32_t end_y = 140;

    LineAnnotation const arrow =
        Make_test_line({20, 140}, {end_x, end_y}, {{mid_x, mid_y}}, 6, true, true);
    LineSplineGeometry const geom = Build_line_spline_geometry(arrow);

    EXPECT_TRUE(geom.has_start_head);
    EXPECT_TRUE(geom.has_end_head);
    EXPECT_TRUE(geom.has_shaft);
    ASSERT_FALSE(geom.shaft_segments.empty());

    // Shaft must start past start and end before end (trimmed for arrowheads).
    EXPECT_GT(std::hypot(geom.shaft_segments.front().p0.x - 20.0F,
                         geom.shaft_segments.front().p0.y - 140.0F),
              10.0F);
    EXPECT_GT(std::hypot(geom.shaft_segments.back().p3.x - static_cast<float>(end_x),
                         geom.shaft_segments.back().p3.y - static_cast<float>(end_y)),
              10.0F);
}

TEST(line_spline, ShortDoubleHeadedSpline_ClampsHeadsWithoutOverlap) {
    constexpr int32_t start_x = 100;
    constexpr int32_t start_y = 100;
    constexpr int32_t mid_x = 106;
    constexpr int32_t mid_y = 95;
    constexpr int32_t end_x = 112;
    constexpr int32_t end_y = 100;

    LineAnnotation const tiny = Make_test_line({start_x, start_y}, {end_x, end_y},
                                               {{mid_x, mid_y}}, 6, true, true);
    LineSplineGeometry const geom = Build_line_spline_geometry(tiny);

    EXPECT_TRUE(geom.has_start_head);
    EXPECT_TRUE(geom.has_end_head);
    EXPECT_FALSE(geom.has_shaft);
    EXPECT_LE(geom.head_length, (geom.total_arc_length * 0.5F) + kGeomTolerance);
}

TEST(line_spline, HitTestLineSplineRail_ProjectsStraightAndCurvedSegments) {
    constexpr int32_t straight_end_x = 200;
    constexpr int32_t straight_y = 100;
    constexpr int32_t probe_x = 90;
    constexpr int32_t near_y = 104;
    constexpr int32_t far_y = 140;

    LineAnnotation const straight =
        Make_test_line({20, straight_y}, {straight_end_x, straight_y}, {}, 2);
    std::optional<LineSplineProjection> const hit =
        Hit_test_line_spline_rail(straight, {probe_x, near_y});
    ASSERT_TRUE(hit.has_value());
    if (!hit.has_value()) {
        return;
    }
    EXPECT_EQ(hit->projected_point, (PointPx{probe_x, straight_y}));
    EXPECT_EQ(hit->segment_index, 0u);
    EXPECT_FALSE(Hit_test_line_spline_rail(straight, {probe_x, far_y}).has_value());

    // Multi-segment spline: probing near second span must return segment_index == 1.
    constexpr int32_t bend_x = 110;
    constexpr int32_t bend_y = 30;
    constexpr int32_t right_probe_x = 160;
    constexpr int32_t right_probe_y = 62;
    LineAnnotation const curved = Make_test_line(
        {20, straight_y}, {straight_end_x, straight_y}, {{bend_x, bend_y}}, 4);
    std::optional<LineSplineProjection> const right_hit =
        Hit_test_line_spline_rail(curved, {right_probe_x, right_probe_y});
    ASSERT_TRUE(right_hit.has_value());
    if (!right_hit.has_value()) {
        return;
    }
    EXPECT_EQ(right_hit->segment_index, 1u);
}

} // namespace greenflame::core
