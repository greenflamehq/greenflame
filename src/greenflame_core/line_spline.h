#pragma once

#include "greenflame_core/annotation_types.h"

namespace greenflame::core {

struct SplinePointF final {
    float x = 0.0F;
    float y = 0.0F;

    constexpr bool operator==(SplinePointF const &) const noexcept = default;
};

struct CubicBezierSegment final {
    SplinePointF p0 = {};
    SplinePointF c1 = {};
    SplinePointF c2 = {};
    SplinePointF p3 = {};

    constexpr bool operator==(CubicBezierSegment const &) const noexcept = default;
};

struct SplineSamplePoint final {
    SplinePointF point = {};
    size_t segment_index = 0;
    float segment_t = 0.0F;
    float arc_length = 0.0F;
};

struct SplineArrowTriangle final {
    std::array<SplinePointF, 3> vertices = {};
};

struct LineSplineGeometry final {
    // Full natural cubic spline segments from start through control_points to end.
    std::vector<CubicBezierSegment> cubic_segments = {};
    // Trimmed cubic Bezier shaft segments (shortened at arrow ends by head_length -
    // shaft_tuck). Empty when arrow heads consume the entire curve length.
    std::vector<CubicBezierSegment> shaft_segments = {};
    // Densely sampled points along the full curve (with cumulative arc length).
    std::vector<SplineSamplePoint> samples = {};
    // Densely sampled points along the trimmed shaft (for hit-testing & bounds).
    std::vector<SplinePointF> shaft_samples = {};
    SplineArrowTriangle start_head = {};
    SplineArrowTriangle end_head = {};
    float total_arc_length = 0.0F;
    float head_length = 0.0F;
    bool has_shaft = false;
    bool has_start_head = false;
    bool has_end_head = false;
};

struct LineSplineProjection final {
    PointPx projected_point = {};
    size_t segment_index = 0;
    float distance_sq = 0.0F;
};

// Collects [line.start, line.control_points..., line.end].
[[nodiscard]] std::vector<PointPx> Line_all_points(LineAnnotation const &line);

// Evaluates the natural cubic spline (centripetal knot spacing, C2 continuous,
// natural zero-curvature boundaries M_0 = M_{n-1} = 0) and computes trimmed cubic
// Bezier shaft segments, arrowhead triangles, and arc-length samples.
// Works for both straight lines (2 points) and splines (3+ points).
[[nodiscard]] LineSplineGeometry Build_line_spline_geometry(LineAnnotation const &line);

// Projects cursor onto the line or spline curve (works for both 2-point straight lines
// and multi-point splines). Returns nullopt only for degenerate empty geometry.
[[nodiscard]] std::optional<LineSplineProjection>
Project_point_onto_line_spline(LineAnnotation const &line, PointPx cursor);

// Returns a Magnetic Rail projection when cursor is within magnetic pickup tolerance
// of the line/spline curve (or its arrowheads). Works for both straight lines and
// splines.
[[nodiscard]] std::optional<LineSplineProjection>
Hit_test_line_spline_rail(LineAnnotation const &line, PointPx cursor);

// Tight visual bounds (for selection marquee & dirty tracking) of a spline line/arrow.
[[nodiscard]] RectPx Line_spline_visual_bounds_px(LineAnnotation const &line);

// Padded raster bounds (matching Annotation_bounds convention) of a spline line/arrow.
[[nodiscard]] RectPx Line_spline_raster_bounds_px(LineAnnotation const &line);

// Pixel-accurate hit test for a spline line/arrow (4x4 supersampled at pixel `point`).
[[nodiscard]] bool Line_spline_hits_point(LineAnnotation const &line,
                                          PointPx point) noexcept;

} // namespace greenflame::core
