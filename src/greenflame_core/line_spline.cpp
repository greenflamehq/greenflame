#include "greenflame_core/line_spline.h"

namespace greenflame::core {

namespace {

constexpr double kMinKnotChordLength = 1e-3;
constexpr double kNaturalCubicRhsScale = 6.0;
constexpr double kNaturalCubicBezierTangentDivisor = 3.0;
constexpr double kNaturalCubicCurvatureDivisor = 6.0;
constexpr float kFloatEpsilon = 1e-6F;
constexpr float kHalfPixel = 0.5F;
constexpr float kMinCurveLengthForArrowPx = 1.0F;
constexpr float kSplineSampleSpacingPx = 3.0F;
constexpr int32_t kMinSamplesPerSegment = 8;
constexpr int32_t kMaxSamplesPerSegment = 256;
constexpr int kSplineHitSamplesPerAxis = 4;
constexpr float kArrowHeadBaseWidthPx = 10.0F;
constexpr float kArrowHeadBaseLengthPx = 18.0F;
constexpr float kArrowHeadWidthPerStrokePx = 2.0F;
constexpr float kArrowHeadLengthPerStrokePx = 4.0F;
constexpr float kArrowHeadShaftOverlapPerStrokePx = 2.0F;
constexpr float kSplineRailMinHitRadiusPx = 8.0F;
constexpr float kSplineRailHitPadPx = 5.0F;

struct PointD final {
    double x = 0.0;
    double y = 0.0;
};

[[nodiscard]] SplinePointF To_spline_point_f(PointPx p) noexcept {
    return {static_cast<float>(p.x), static_cast<float>(p.y)};
}

[[nodiscard]] SplinePointF To_spline_point_f(PointD p) noexcept {
    return {static_cast<float>(p.x), static_cast<float>(p.y)};
}

[[nodiscard]] PointPx Round_to_point_px(SplinePointF p) noexcept {
    double const min_val = static_cast<double>(std::numeric_limits<int32_t>::min());
    double const max_val = static_cast<double>(std::numeric_limits<int32_t>::max());
    double const cx = std::isfinite(p.x)
                          ? std::clamp(static_cast<double>(p.x), min_val, max_val)
                          : 0.0;
    double const cy = std::isfinite(p.y)
                          ? std::clamp(static_cast<double>(p.y), min_val, max_val)
                          : 0.0;
    return {static_cast<int32_t>(std::llround(cx)),
            static_cast<int32_t>(std::llround(cy))};
}

[[nodiscard]] float Distance_f(SplinePointF a, SplinePointF b) noexcept {
    return std::hypot(b.x - a.x, b.y - a.y);
}

[[nodiscard]] SplinePointF Lerp_f(SplinePointF a, SplinePointF b, float t) noexcept {
    return {a.x + ((b.x - a.x) * t), a.y + ((b.y - a.y) * t)};
}

[[nodiscard]] SplinePointF Eval_cubic(CubicBezierSegment const &seg, float t) noexcept {
    float const u = 1.0F - t;
    float const uu = u * u;
    float const tt = t * t;
    float const b0 = uu * u;
    float const b1 = static_cast<float>(3) * uu * t;
    float const b2 = static_cast<float>(3) * u * tt;
    float const b3 = tt * t;
    return {
        (b0 * seg.p0.x) + (b1 * seg.c1.x) + (b2 * seg.c2.x) + (b3 * seg.p3.x),
        (b0 * seg.p0.y) + (b1 * seg.c1.y) + (b2 * seg.c2.y) + (b3 * seg.p3.y),
    };
}

// Splits a cubic Bezier at parameter t in [0, 1] into {left, right} via De Casteljau.
[[nodiscard]] std::pair<CubicBezierSegment, CubicBezierSegment>
Split_cubic(CubicBezierSegment const &seg, float t) noexcept {
    float const clamped_t = std::clamp(t, 0.0F, 1.0F);
    SplinePointF const p01 = Lerp_f(seg.p0, seg.c1, clamped_t);
    SplinePointF const p12 = Lerp_f(seg.c1, seg.c2, clamped_t);
    SplinePointF const p23 = Lerp_f(seg.c2, seg.p3, clamped_t);
    SplinePointF const p012 = Lerp_f(p01, p12, clamped_t);
    SplinePointF const p123 = Lerp_f(p12, p23, clamped_t);
    SplinePointF const mid = Lerp_f(p012, p123, clamped_t);
    return {
        CubicBezierSegment{seg.p0, p01, p012, mid},
        CubicBezierSegment{mid, p123, p23, seg.p3},
    };
}

// Extracts the sub-curve of seg over [t0, t1] where 0 <= t0 <= t1 <= 1.
[[nodiscard]] CubicBezierSegment Sub_cubic(CubicBezierSegment const &seg, float t0,
                                           float t1) noexcept {
    float const a = std::clamp(t0, 0.0F, 1.0F);
    float const b = std::clamp(t1, a, 1.0F);
    if (a <= kFloatEpsilon && b >= 1.0F - kFloatEpsilon) {
        return seg;
    }
    CubicBezierSegment const left_of_b = Split_cubic(seg, b).first;
    if (b <= kFloatEpsilon) {
        return left_of_b;
    }
    return Split_cubic(left_of_b, a / b).second;
}

// Solves the strictly diagonally dominant tridiagonal system for natural cubic spline
// interior second derivatives M[1..n-2] (with M[0] = M[n-1] = 0).
[[nodiscard]] std::vector<double> Solve_natural_cubic_1d(std::span<const double> values,
                                                         std::span<const double> h) {
    size_t const n = values.size();
    std::vector<double> second_deriv(n, 0.0);
    if (n < 3) {
        return second_deriv;
    }

    size_t const interior_count = n - 2;
    std::vector<double> sub(interior_count, 0.0);
    std::vector<double> diag(interior_count, 0.0);
    std::vector<double> sup(interior_count, 0.0);
    std::vector<double> rhs(interior_count, 0.0);

    for (size_t i = 0; i < interior_count; ++i) {
        size_t const idx = i + 1;
        sub[i] = h[idx - 1];
        diag[i] = 2.0 * (h[idx - 1] + h[idx]);
        sup[i] = h[idx];
        double const slope_right = (values[idx + 1] - values[idx]) / h[idx];
        double const slope_left = (values[idx] - values[idx - 1]) / h[idx - 1];
        rhs[i] = kNaturalCubicRhsScale * (slope_right - slope_left);
    }

    // Forward elimination (Thomas algorithm).
    for (size_t i = 1; i < interior_count; ++i) {
        double const weight = sub[i] / diag[i - 1];
        diag[i] -= weight * sup[i - 1];
        rhs[i] -= weight * rhs[i - 1];
    }

    // Back substitution.
    std::vector<double> sol(interior_count, 0.0);
    sol[interior_count - 1] = rhs[interior_count - 1] / diag[interior_count - 1];
    for (size_t i = interior_count - 1; i > 0; --i) {
        sol[i - 1] = (rhs[i - 1] - (sup[i - 1] * sol[i])) / diag[i - 1];
    }

    for (size_t i = 0; i < interior_count; ++i) {
        second_deriv[i + 1] = sol[i];
    }
    return second_deriv;
}

[[nodiscard]] std::vector<CubicBezierSegment>
Compute_natural_cubic_segments(std::span<const PointPx> points) {
    std::vector<CubicBezierSegment> segments = {};
    size_t const n = points.size();
    if (n < 2) {
        return segments;
    }

    segments.reserve(n - 1);
    if (n == 2) {
        SplinePointF const p0 = To_spline_point_f(points[0]);
        SplinePointF const p1 = To_spline_point_f(points[1]);
        SplinePointF const c1 = Lerp_f(
            p0, p1, 1.0F / static_cast<float>(kNaturalCubicBezierTangentDivisor));
        SplinePointF const c2 = Lerp_f(
            p0, p1, 2.0F / static_cast<float>(kNaturalCubicBezierTangentDivisor));
        segments.push_back(CubicBezierSegment{p0, c1, c2, p1});
        return segments;
    }

    std::vector<double> xs(n, 0.0);
    std::vector<double> ys(n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        xs[i] = static_cast<double>(points[i].x);
        ys[i] = static_cast<double>(points[i].y);
    }

    // Centripetal knot spacing h_i = sqrt(max(||P_{i+1} - P_i||, eps)).
    std::vector<double> h(n - 1, kMinKnotChordLength);
    for (size_t i = 0; i < n - 1; ++i) {
        double const chord = std::hypot(xs[i + 1] - xs[i], ys[i + 1] - ys[i]);
        h[i] = std::sqrt(std::max(chord, kMinKnotChordLength));
    }

    std::vector<double> const mx = Solve_natural_cubic_1d(xs, h);
    std::vector<double> const my = Solve_natural_cubic_1d(ys, h);

    for (size_t i = 0; i < n - 1; ++i) {
        double const hi = h[i];
        double const inv_h = 1.0 / hi;
        double const h_over_6 = hi / kNaturalCubicCurvatureDivisor;
        double const h_over_3 = hi / kNaturalCubicBezierTangentDivisor;

        double const dx = xs[i + 1] - xs[i];
        double const dy = ys[i + 1] - ys[i];

        double const m0x = (dx * inv_h) - (h_over_6 * ((2.0 * mx[i]) + mx[i + 1]));
        double const m0y = (dy * inv_h) - (h_over_6 * ((2.0 * my[i]) + my[i + 1]));
        double const m1x = (dx * inv_h) + (h_over_6 * (mx[i] + (2.0 * mx[i + 1])));
        double const m1y = (dy * inv_h) + (h_over_6 * (my[i] + (2.0 * my[i + 1])));

        PointD const p0{xs[i], ys[i]};
        PointD const p3{xs[i + 1], ys[i + 1]};
        PointD const c1{xs[i] + (m0x * h_over_3), ys[i] + (m0y * h_over_3)};
        PointD const c2{xs[i + 1] - (m1x * h_over_3), ys[i + 1] - (m1y * h_over_3)};

        segments.push_back(CubicBezierSegment{
            To_spline_point_f(p0),
            To_spline_point_f(c1),
            To_spline_point_f(c2),
            To_spline_point_f(p3),
        });
    }
    return segments;
}

[[nodiscard]] int32_t Steps_for_segment(CubicBezierSegment const &seg) noexcept {
    float const poly_len = Distance_f(seg.p0, seg.c1) + Distance_f(seg.c1, seg.c2) +
                           Distance_f(seg.c2, seg.p3);
    float const raw = std::ceil(poly_len / kSplineSampleSpacingPx);
    if (!std::isfinite(raw)) {
        return kMaxSamplesPerSegment;
    }
    return std::clamp(static_cast<int32_t>(raw), kMinSamplesPerSegment,
                      kMaxSamplesPerSegment);
}

struct ArcLocation final {
    SplinePointF point = {};
    size_t segment_index = 0;
    float segment_t = 0.0F;
};

[[nodiscard]] ArcLocation Locate_arc_length(std::span<const SplineSamplePoint> samples,
                                            float target_arc) noexcept {
    if (samples.empty()) {
        return {};
    }
    if (target_arc <= 0.0F || samples.size() == 1) {
        return {samples.front().point, samples.front().segment_index,
                samples.front().segment_t};
    }
    if (target_arc >= samples.back().arc_length) {
        return {samples.back().point, samples.back().segment_index,
                samples.back().segment_t};
    }

    size_t lo = 0;
    size_t hi = samples.size() - 1;
    while (lo + 1 < hi) {
        size_t const mid = lo + ((hi - lo) / 2);
        if (samples[mid].arc_length <= target_arc) {
            lo = mid;
        } else {
            hi = mid;
        }
    }

    SplineSamplePoint const &a = samples[lo];
    SplineSamplePoint const &b = samples[hi];
    float const span = b.arc_length - a.arc_length;
    float const frac = span > kFloatEpsilon ? (target_arc - a.arc_length) / span : 0.0F;
    SplinePointF const pt = Lerp_f(a.point, b.point, frac);
    // Samples at segment boundaries share the same geometric point; b owns the segment
    // containing interval (a, b].
    float const t_start = (a.segment_index == b.segment_index) ? a.segment_t : 0.0F;
    float const seg_t = t_start + ((b.segment_t - t_start) * frac);
    return {pt, b.segment_index, std::clamp(seg_t, 0.0F, 1.0F)};
}

[[nodiscard]] SplineArrowTriangle Build_arrow_head_triangle(SplinePointF tip_anchor,
                                                            SplinePointF base_anchor,
                                                            float head_length,
                                                            float head_half) noexcept {
    float const dx = tip_anchor.x - base_anchor.x;
    float const dy = tip_anchor.y - base_anchor.y;
    float const len = std::hypot(dx, dy);
    float const ux = len > kFloatEpsilon ? (dx / len) : 1.0F;
    float const uy = len > kFloatEpsilon ? (dy / len) : 0.0F;

    SplinePointF const tip{tip_anchor.x + (ux * kHalfPixel),
                           tip_anchor.y + (uy * kHalfPixel)};
    SplinePointF const base_center{tip_anchor.x - (ux * head_length),
                                   tip_anchor.y - (uy * head_length)};
    return SplineArrowTriangle{std::array<SplinePointF, 3>{
        tip,
        SplinePointF{base_center.x + (uy * head_half),
                     base_center.y - (ux * head_half)},
        SplinePointF{base_center.x - (uy * head_half),
                     base_center.y + (ux * head_half)},
    }};
}

[[nodiscard]] float Triangle_edge_fn(SplinePointF a, SplinePointF b, float px,
                                     float py) noexcept {
    return ((px - a.x) * (b.y - a.y)) - ((py - a.y) * (b.x - a.x));
}

[[nodiscard]] bool Point_in_triangle_f(float px, float py,
                                       SplineArrowTriangle const &tri) noexcept {
    float const area2 = Triangle_edge_fn(tri.vertices[0], tri.vertices[1],
                                         tri.vertices[2].x, tri.vertices[2].y);
    if (std::abs(area2) <= kFloatEpsilon) {
        return false;
    }
    float const e0 = Triangle_edge_fn(tri.vertices[0], tri.vertices[1], px, py);
    float const e1 = Triangle_edge_fn(tri.vertices[1], tri.vertices[2], px, py);
    float const e2 = Triangle_edge_fn(tri.vertices[2], tri.vertices[0], px, py);
    bool const has_neg = e0 < 0.0F || e1 < 0.0F || e2 < 0.0F;
    bool const has_pos = e0 > 0.0F || e1 > 0.0F || e2 > 0.0F;
    return !(has_neg && has_pos);
}

struct SegmentProjectionF final {
    SplinePointF point = {};
    float distance_sq = 0.0F;
};

[[nodiscard]] SegmentProjectionF
Project_to_segment_f(float px, float py, SplinePointF a, SplinePointF b) noexcept {
    float const abx = b.x - a.x;
    float const aby = b.y - a.y;
    float const apx = px - a.x;
    float const apy = py - a.y;
    float const ab_len_sq = (abx * abx) + (aby * aby);
    if (ab_len_sq <= kFloatEpsilon) {
        return {a, (apx * apx) + (apy * apy)};
    }
    float const t = std::clamp(((apx * abx) + (apy * aby)) / ab_len_sq, 0.0F, 1.0F);
    SplinePointF const q{a.x + (t * abx), a.y + (t * aby)};
    float const dx = px - q.x;
    float const dy = py - q.y;
    return {q, (dx * dx) + (dy * dy)};
}

[[nodiscard]] bool Point_hits_polyline_f(float px, float py,
                                         std::span<const SplinePointF> pts,
                                         float radius) noexcept {
    if (pts.empty()) {
        return false;
    }
    float const radius_sq = radius * radius;
    if (pts.size() == 1) {
        float const dx = px - pts.front().x;
        float const dy = py - pts.front().y;
        return ((dx * dx) + (dy * dy)) <= radius_sq;
    }
    float const min_x = px - radius;
    float const min_y = py - radius;
    float const max_x = px + radius;
    float const max_y = py + radius;
    for (size_t i = 1; i < pts.size(); ++i) {
        SplinePointF const a = pts[i - 1];
        SplinePointF const b = pts[i];
        if (std::max(a.x, b.x) < min_x || std::min(a.x, b.x) > max_x ||
            std::max(a.y, b.y) < min_y || std::min(a.y, b.y) > max_y) {
            continue;
        }
        if (Project_to_segment_f(px, py, a, b).distance_sq <= radius_sq) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] RectPx Compute_spline_bounds_px(LineSplineGeometry const &geom,
                                              int32_t width_px, bool padded) noexcept {
    float min_x = std::numeric_limits<float>::infinity();
    float min_y = std::numeric_limits<float>::infinity();
    float max_x = -std::numeric_limits<float>::infinity();
    float max_y = -std::numeric_limits<float>::infinity();

    auto include_point = [&](SplinePointF p, float expand) noexcept {
        min_x = std::min(min_x, p.x - expand);
        min_y = std::min(min_y, p.y - expand);
        max_x = std::max(max_x, p.x + expand);
        max_y = std::max(max_y, p.y + expand);
    };

    float const half_w = std::max(1.0F, static_cast<float>(width_px)) * kHalfPixel;
    if (geom.has_shaft) {
        for (SplinePointF const &p : geom.shaft_samples) {
            include_point(p, half_w);
        }
    } else if (!geom.samples.empty()) {
        for (SplineSamplePoint const &s : geom.samples) {
            include_point(s.point, half_w);
        }
    }
    if (geom.has_start_head) {
        for (SplinePointF const &v : geom.start_head.vertices) {
            include_point(v, 0.0F);
        }
    }
    if (geom.has_end_head) {
        for (SplinePointF const &v : geom.end_head.vertices) {
            include_point(v, 0.0F);
        }
    }

    if (!std::isfinite(min_x) || !std::isfinite(min_y) || !std::isfinite(max_x) ||
        !std::isfinite(max_y)) {
        return {};
    }

    if (padded) {
        return RectPx::From_ltrb(static_cast<int32_t>(std::floor(min_x)) - 1,
                                 static_cast<int32_t>(std::floor(min_y)) - 1,
                                 static_cast<int32_t>(std::ceil(max_x)) + 2,
                                 static_cast<int32_t>(std::ceil(max_y)) + 2);
    }
    return RectPx::From_ltrb(static_cast<int32_t>(std::floor(min_x)),
                             static_cast<int32_t>(std::floor(min_y)),
                             static_cast<int32_t>(std::floor(max_x)) + 1,
                             static_cast<int32_t>(std::floor(max_y)) + 1);
}

} // namespace

std::vector<PointPx> Line_all_points(LineAnnotation const &line) {
    std::vector<PointPx> pts = {};
    pts.reserve(line.control_points.size() + 2);
    pts.push_back(line.start);
    pts.insert(pts.end(), line.control_points.begin(), line.control_points.end());
    pts.push_back(line.end);
    return pts;
}

LineSplineGeometry Build_line_spline_geometry(LineAnnotation const &line) {
    LineSplineGeometry geom{};
    std::vector<PointPx> const pts = Line_all_points(line);
    geom.cubic_segments = Compute_natural_cubic_segments(pts);
    if (geom.cubic_segments.empty()) {
        return geom;
    }

    // Build densely sampled polyline with cumulative arc length.
    geom.samples.push_back(
        SplineSamplePoint{geom.cubic_segments.front().p0, 0, 0.0F, 0.0F});
    float cumulative_arc = 0.0F;
    for (size_t seg_idx = 0; seg_idx < geom.cubic_segments.size(); ++seg_idx) {
        CubicBezierSegment const &seg = geom.cubic_segments[seg_idx];
        int32_t const steps = Steps_for_segment(seg);
        for (int32_t step = 1; step <= steps; ++step) {
            float const t = static_cast<float>(step) / static_cast<float>(steps);
            SplinePointF const pt = (step == steps) ? seg.p3 : Eval_cubic(seg, t);
            cumulative_arc += Distance_f(geom.samples.back().point, pt);
            geom.samples.push_back(SplineSamplePoint{pt, seg_idx, t, cumulative_arc});
        }
    }
    geom.total_arc_length = cumulative_arc;

    float const stroke_width = std::max(1.0F, static_cast<float>(line.style.width_px));

    if (!line.Has_arrow_head() || geom.total_arc_length < kMinCurveLengthForArrowPx) {
        geom.shaft_segments = geom.cubic_segments;
        geom.shaft_samples.reserve(geom.samples.size());
        for (SplineSamplePoint const &s : geom.samples) {
            geom.shaft_samples.push_back(s.point);
        }
        geom.has_shaft = true;
        return geom;
    }

    float const raw_head_length =
        kArrowHeadBaseLengthPx + (stroke_width * kArrowHeadLengthPerStrokePx);
    float const nominal_head_length =
        std::max(stroke_width,
                 raw_head_length - (stroke_width * kArrowHeadShaftOverlapPerStrokePx));
    float const max_head_length = (line.arrow_start && line.arrow_end)
                                      ? (geom.total_arc_length * kHalfPixel)
                                      : geom.total_arc_length;
    geom.head_length = std::min(max_head_length, nominal_head_length);
    float const head_half =
        (kArrowHeadBaseWidthPx + (stroke_width * kArrowHeadWidthPerStrokePx)) *
        kHalfPixel;
    float const shaft_tuck =
        std::min(stroke_width * kHalfPixel, geom.head_length * kHalfPixel);

    if (line.arrow_start) {
        ArcLocation const base = Locate_arc_length(geom.samples, geom.head_length);
        geom.start_head = Build_arrow_head_triangle(
            geom.samples.front().point, base.point, geom.head_length, head_half);
        geom.has_start_head = true;
    }
    if (line.arrow_end) {
        ArcLocation const base =
            Locate_arc_length(geom.samples, geom.total_arc_length - geom.head_length);
        geom.end_head = Build_arrow_head_triangle(geom.samples.back().point, base.point,
                                                  geom.head_length, head_half);
        geom.has_end_head = true;
    }

    float const total_heads_length = (line.arrow_start ? geom.head_length : 0.0F) +
                                     (line.arrow_end ? geom.head_length : 0.0F);
    if (total_heads_length < geom.total_arc_length) {
        float const trim_start =
            line.arrow_start ? std::max(0.0F, geom.head_length - shaft_tuck) : 0.0F;
        float const trim_end =
            line.arrow_end
                ? std::min(geom.total_arc_length,
                           geom.total_arc_length - geom.head_length + shaft_tuck)
                : geom.total_arc_length;
        if (trim_end > trim_start + kFloatEpsilon) {
            ArcLocation const start_loc = Locate_arc_length(geom.samples, trim_start);
            ArcLocation const end_loc = Locate_arc_length(geom.samples, trim_end);

            if (start_loc.segment_index == end_loc.segment_index) {
                geom.shaft_segments.push_back(
                    Sub_cubic(geom.cubic_segments[start_loc.segment_index],
                              start_loc.segment_t, end_loc.segment_t));
            } else if (start_loc.segment_index < end_loc.segment_index) {
                geom.shaft_segments.reserve(
                    (end_loc.segment_index - start_loc.segment_index) + 1);
                geom.shaft_segments.push_back(
                    Sub_cubic(geom.cubic_segments[start_loc.segment_index],
                              start_loc.segment_t, 1.0F));
                for (size_t i = start_loc.segment_index + 1; i < end_loc.segment_index;
                     ++i) {
                    geom.shaft_segments.push_back(geom.cubic_segments[i]);
                }
                geom.shaft_segments.push_back(
                    Sub_cubic(geom.cubic_segments[end_loc.segment_index], 0.0F,
                              end_loc.segment_t));
            }

            // Build trimmed shaft samples matching the trimmed arc range.
            geom.shaft_samples.push_back(start_loc.point);
            for (size_t i = 1; i + 1 < geom.samples.size(); ++i) {
                if (geom.samples[i].arc_length > trim_start &&
                    geom.samples[i].arc_length < trim_end) {
                    geom.shaft_samples.push_back(geom.samples[i].point);
                }
            }
            geom.shaft_samples.push_back(end_loc.point);
            geom.has_shaft = !geom.shaft_segments.empty();
        }
    }

    return geom;
}

std::optional<LineSplineProjection>
Project_point_onto_line_spline(LineAnnotation const &line, PointPx cursor) {
    LineSplineGeometry const geom = Build_line_spline_geometry(line);
    if (geom.samples.size() < 2) {
        return std::nullopt;
    }

    float const px = static_cast<float>(cursor.x);
    float const py = static_cast<float>(cursor.y);
    float best_dist_sq = std::numeric_limits<float>::infinity();
    SplinePointF best_point = geom.samples.front().point;
    size_t best_seg_index = 0;

    for (size_t i = 1; i < geom.samples.size(); ++i) {
        SegmentProjectionF const proj = Project_to_segment_f(
            px, py, geom.samples[i - 1].point, geom.samples[i].point);
        if (proj.distance_sq < best_dist_sq) {
            best_dist_sq = proj.distance_sq;
            best_point = proj.point;
            best_seg_index = geom.samples[i].segment_index;
        }
    }

    return LineSplineProjection{
        .projected_point = Round_to_point_px(best_point),
        .segment_index = best_seg_index,
        .distance_sq = best_dist_sq,
    };
}

std::optional<LineSplineProjection>
Hit_test_line_spline_rail(LineAnnotation const &line, PointPx cursor) {
    LineSplineGeometry const geom = Build_line_spline_geometry(line);
    if (geom.samples.size() < 2) {
        return std::nullopt;
    }

    float const px = static_cast<float>(cursor.x);
    float const py = static_cast<float>(cursor.y);
    float best_dist_sq = std::numeric_limits<float>::infinity();
    SplinePointF best_point = geom.samples.front().point;
    size_t best_seg_index = 0;

    for (size_t i = 1; i < geom.samples.size(); ++i) {
        SegmentProjectionF const proj = Project_to_segment_f(
            px, py, geom.samples[i - 1].point, geom.samples[i].point);
        if (proj.distance_sq < best_dist_sq) {
            best_dist_sq = proj.distance_sq;
            best_point = proj.point;
            best_seg_index = geom.samples[i].segment_index;
        }
    }

    float const half_w =
        std::max(1.0F, static_cast<float>(line.style.width_px)) * kHalfPixel;
    float const threshold =
        std::max(kSplineRailMinHitRadiusPx, half_w + kSplineRailHitPadPx);
    bool const in_head =
        (geom.has_start_head && Point_in_triangle_f(px, py, geom.start_head)) ||
        (geom.has_end_head && Point_in_triangle_f(px, py, geom.end_head));
    if (!in_head && best_dist_sq > (threshold * threshold)) {
        return std::nullopt;
    }

    return LineSplineProjection{
        .projected_point = Round_to_point_px(best_point),
        .segment_index = best_seg_index,
        .distance_sq = best_dist_sq,
    };
}

RectPx Line_spline_visual_bounds_px(LineAnnotation const &line) {
    LineSplineGeometry const geom = Build_line_spline_geometry(line);
    return Compute_spline_bounds_px(geom, line.style.width_px, /*padded=*/false);
}

RectPx Line_spline_raster_bounds_px(LineAnnotation const &line) {
    LineSplineGeometry const geom = Build_line_spline_geometry(line);
    return Compute_spline_bounds_px(geom, line.style.width_px, /*padded=*/true);
}

bool Line_spline_hits_point(LineAnnotation const &line, PointPx point) noexcept {
    LineSplineGeometry const geom = Build_line_spline_geometry(line);
    RectPx const bounds =
        Compute_spline_bounds_px(geom, line.style.width_px, /*padded=*/true);
    if (!bounds.Contains(point)) {
        return false;
    }

    float const half_w =
        std::max(1.0F, static_cast<float>(line.style.width_px)) * kHalfPixel;
    constexpr int samples = kSplineHitSamplesPerAxis;
    constexpr float step = 1.0F / static_cast<float>(samples);

    for (int sy = 0; sy < samples; ++sy) {
        float const sample_y = static_cast<float>(point.y) +
                               ((static_cast<float>(sy) + kHalfPixel) * step);
        for (int sx = 0; sx < samples; ++sx) {
            float const sample_x = static_cast<float>(point.x) +
                                   ((static_cast<float>(sx) + kHalfPixel) * step);
            if ((geom.has_start_head &&
                 Point_in_triangle_f(sample_x, sample_y, geom.start_head)) ||
                (geom.has_end_head &&
                 Point_in_triangle_f(sample_x, sample_y, geom.end_head)) ||
                (geom.has_shaft && Point_hits_polyline_f(sample_x, sample_y,
                                                         geom.shaft_samples, half_w))) {
                return true;
            }
        }
    }
    return false;
}

} // namespace greenflame::core
