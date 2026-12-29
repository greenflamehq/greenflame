#include "greenflame/win/d2d_annotation_draw.h"

#include "greenflame/win/d2d_draw_helpers.h"
#include "greenflame_core/line_spline.h"
#include "greenflame_core/profiling.h"

namespace greenflame {

namespace {

constexpr float kStrokeMiterLimit = 10.f;

template <typename T>
[[nodiscard]] bool Bitmap_data_is_valid(T const &annotation) noexcept {
    if (annotation.bitmap_width_px <= 0 || annotation.bitmap_height_px <= 0 ||
        annotation.bitmap_row_bytes <= 0) {
        return false;
    }
    int64_t const min_row_bytes = static_cast<int64_t>(annotation.bitmap_width_px) * 4;
    if (static_cast<int64_t>(annotation.bitmap_row_bytes) < min_row_bytes) {
        return false;
    }
    size_t const stride = static_cast<size_t>(annotation.bitmap_row_bytes);
    size_t const height = static_cast<size_t>(annotation.bitmap_height_px);
    if (height > std::numeric_limits<size_t>::max() / stride) {
        return false;
    }
    return annotation.premultiplied_bgra.Size() >= stride * height;
}

[[nodiscard]] bool Draw_line(ID2D1RenderTarget *render_target,
                             D2DAnnotationDrawContext context,
                             core::LineAnnotation const &line) {
    if (render_target == nullptr || context.solid_brush == nullptr ||
        context.flat_cap_style == nullptr || context.factory == nullptr) {
        return false;
    }

    context.solid_brush->SetColor(Colorref_to_d2d(
        line.style.color, Alpha_from_opacity_percent(line.style.opacity_percent)));
    float const stroke_width = static_cast<float>(line.style.width_px);

    if (line.Is_spline()) {
        core::LineSplineGeometry const geom = core::Build_line_spline_geometry(line);
        auto const to_d2d_pt = [](core::SplinePointF p) noexcept {
            return D2D1::Point2F(p.x, p.y);
        };
        if (geom.has_shaft && !geom.shaft_segments.empty()) {
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
            if (FAILED(context.factory->CreatePathGeometry(path.GetAddressOf()))) {
                return false;
            }
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(path->Open(sink.GetAddressOf()))) {
                return false;
            }
            sink->BeginFigure(to_d2d_pt(geom.shaft_segments.front().p0),
                              D2D1_FIGURE_BEGIN_HOLLOW);
            for (core::CubicBezierSegment const &seg : geom.shaft_segments) {
                sink->AddBezier(D2D1::BezierSegment(
                    to_d2d_pt(seg.c1), to_d2d_pt(seg.c2), to_d2d_pt(seg.p3)));
            }
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (FAILED(sink->Close())) {
                return false;
            }
            render_target->DrawGeometry(path.Get(), context.solid_brush, stroke_width,
                                        context.flat_cap_style);
        }
        auto const fill_triangle = [&](core::SplineArrowTriangle const &tri) -> bool {
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> arrow;
            if (FAILED(context.factory->CreatePathGeometry(arrow.GetAddressOf()))) {
                return false;
            }
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(arrow->Open(sink.GetAddressOf()))) {
                return false;
            }
            sink->BeginFigure(to_d2d_pt(tri.vertices[0]), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(to_d2d_pt(tri.vertices[1]));
            sink->AddLine(to_d2d_pt(tri.vertices[2]));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) {
                return false;
            }
            render_target->FillGeometry(arrow.Get(), context.solid_brush);
            return true;
        };
        if (geom.has_start_head && !fill_triangle(geom.start_head)) {
            return false;
        }
        if (geom.has_end_head && !fill_triangle(geom.end_head)) {
            return false;
        }
        return true;
    }

    if (!line.Has_arrow_head()) {
        render_target->DrawLine(Pt(line.start), Pt(line.end), context.solid_brush,
                                stroke_width, context.flat_cap_style);
        return true;
    }

    float const dx = static_cast<float>(line.end.x - line.start.x);
    float const dy = static_cast<float>(line.end.y - line.start.y);
    float const length = std::sqrtf(dx * dx + dy * dy);
    if (length < 1.f) {
        render_target->DrawLine(Pt(line.start), Pt(line.end), context.solid_brush,
                                stroke_width, context.flat_cap_style);
        return true;
    }

    float const ux = dx / length;
    float const uy = dy / length;
    float const raw_head_length =
        kArrowBaseLength + stroke_width * kArrowLengthPerStroke;
    float const nominal_head_length =
        std::max(stroke_width, raw_head_length - stroke_width * kArrowOverlapPerStroke);
    float const max_head_length =
        (line.arrow_start && line.arrow_end) ? (length * kHalfPixel) : length;
    float const head_length = std::min(max_head_length, nominal_head_length);
    float const head_half =
        (kArrowBaseWidth + stroke_width * kArrowWidthPerStroke) * kHalfPixel;
    float const shaft_tuck = std::min(stroke_width * kHalfPixel, head_length * 0.5f);

    float const sx = static_cast<float>(line.start.x);
    float const sy = static_cast<float>(line.start.y);
    float const ex = static_cast<float>(line.end.x);
    float const ey = static_cast<float>(line.end.y);

    D2D1_POINT_2F const start_base_center =
        D2D1::Point2F(sx + ux * head_length, sy + uy * head_length);
    D2D1_POINT_2F const end_base_center =
        D2D1::Point2F(ex - ux * head_length, ey - uy * head_length);

    float const total_heads_length =
        (line.arrow_start ? head_length : 0.f) + (line.arrow_end ? head_length : 0.f);
    if (total_heads_length < length) {
        D2D1_POINT_2F const shaft_start =
            line.arrow_start ? D2D1::Point2F(start_base_center.x - ux * shaft_tuck,
                                             start_base_center.y - uy * shaft_tuck)
                             : Pt(line.start);
        D2D1_POINT_2F const shaft_end =
            line.arrow_end ? D2D1::Point2F(end_base_center.x + ux * shaft_tuck,
                                           end_base_center.y + uy * shaft_tuck)
                           : Pt(line.end);
        render_target->DrawLine(shaft_start, shaft_end, context.solid_brush,
                                stroke_width, context.flat_cap_style);
    }

    auto const fill_arrow_head = [&](D2D1_POINT_2F tip,
                                     D2D1_POINT_2F base_center) -> bool {
        D2D1_POINT_2F const base_left = D2D1::Point2F(base_center.x + uy * head_half,
                                                      base_center.y - ux * head_half);
        D2D1_POINT_2F const base_right = D2D1::Point2F(base_center.x - uy * head_half,
                                                       base_center.y + ux * head_half);
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> arrow;
        if (FAILED(context.factory->CreatePathGeometry(arrow.GetAddressOf()))) {
            return false;
        }
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(arrow->Open(sink.GetAddressOf()))) {
            return false;
        }
        sink->BeginFigure(tip, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(base_left);
        sink->AddLine(base_right);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) {
            return false;
        }
        render_target->FillGeometry(arrow.Get(), context.solid_brush);
        return true;
    };

    if (line.arrow_start) {
        D2D1_POINT_2F const start_tip =
            D2D1::Point2F(sx - ux * kHalfPixel, sy - uy * kHalfPixel);
        if (!fill_arrow_head(start_tip, start_base_center)) {
            return false;
        }
    }
    if (line.arrow_end) {
        D2D1_POINT_2F const end_tip =
            D2D1::Point2F(ex + ux * kHalfPixel, ey + uy * kHalfPixel);
        if (!fill_arrow_head(end_tip, end_base_center)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool Draw_rectangle(ID2D1RenderTarget *render_target,
                                  D2DAnnotationDrawContext context,
                                  core::RectangleAnnotation const &rect) {
    if (render_target == nullptr || context.solid_brush == nullptr ||
        context.flat_cap_style == nullptr) {
        return false;
    }

    context.solid_brush->SetColor(Colorref_to_d2d(
        rect.style.color, Alpha_from_opacity_percent(rect.style.opacity_percent)));
    D2D1_RECT_F const rect_f = Rect(rect.outer_bounds);
    if (rect.filled) {
        render_target->FillRectangle(rect_f, context.solid_brush);
        return true;
    }

    float const half_width = static_cast<float>(rect.style.width_px) * 0.5f;
    D2D1_RECT_F const inset =
        D2D1::RectF(rect_f.left + half_width, rect_f.top + half_width,
                    rect_f.right - half_width, rect_f.bottom - half_width);
    if (inset.left >= inset.right || inset.top >= inset.bottom) {
        render_target->FillRectangle(rect_f, context.solid_brush);
        return true;
    }

    render_target->DrawRectangle(inset, context.solid_brush,
                                 static_cast<float>(rect.style.width_px),
                                 context.flat_cap_style);
    return true;
}

[[nodiscard]] bool Draw_ellipse(ID2D1RenderTarget *render_target,
                                D2DAnnotationDrawContext context,
                                core::EllipseAnnotation const &ellipse) {
    if (render_target == nullptr || context.solid_brush == nullptr ||
        context.flat_cap_style == nullptr) {
        return false;
    }

    context.solid_brush->SetColor(
        Colorref_to_d2d(ellipse.style.color,
                        Alpha_from_opacity_percent(ellipse.style.opacity_percent)));
    D2D1_RECT_F const rect_f = Rect(ellipse.outer_bounds);
    float const rx = (rect_f.right - rect_f.left) * 0.5f;
    float const ry = (rect_f.bottom - rect_f.top) * 0.5f;
    D2D1_ELLIPSE const shape =
        D2D1::Ellipse(D2D1::Point2F(rect_f.left + rx, rect_f.top + ry),
                      std::max(0.0f, rx), std::max(0.0f, ry));

    if (ellipse.filled) {
        render_target->FillEllipse(shape, context.solid_brush);
        return true;
    }

    float const stroke_width = static_cast<float>(ellipse.style.width_px);
    float const inset_rx = rx - stroke_width * 0.5f;
    float const inset_ry = ry - stroke_width * 0.5f;
    if (inset_rx <= 0.0f || inset_ry <= 0.0f) {
        render_target->FillEllipse(shape, context.solid_brush);
        return true;
    }

    render_target->DrawEllipse(D2D1::Ellipse(shape.point, inset_rx, inset_ry),
                               context.solid_brush, stroke_width,
                               context.flat_cap_style);
    return true;
}

[[nodiscard]] bool Draw_text(ID2D1RenderTarget *render_target,
                             D2DAnnotationDrawContext context, uint64_t annotation_id,
                             core::TextAnnotation const &annotation) {
    // Rasterize leaves the buffer empty both for text that draws nothing and for a
    // raster that failed: only the first is fine. A raster that is present is drawn.
    if (annotation.premultiplied_bgra.Empty() &&
        (annotation.visual_bounds.Is_empty() ||
         !core::Text_annotation_has_text(annotation))) {
        return true;
    }
    if (render_target == nullptr || context.text_bitmaps == nullptr ||
        !Bitmap_data_is_valid(annotation)) {
        return false;
    }

    uint64_t const buffer_id = annotation.premultiplied_bgra.Id();
    auto it = context.text_bitmaps->find(annotation_id);
    if (it == context.text_bitmaps->end() || buffer_id == 0 ||
        it->second.buffer_id != buffer_id) {
        D2D1_BITMAP_PROPERTIES props{};
        props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                              D2D1_ALPHA_MODE_PREMULTIPLIED);
        float const dpi = Render_target_dpi(render_target);
        props.dpiX = dpi;
        props.dpiY = dpi;

        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        HRESULT const hr = render_target->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(annotation.bitmap_width_px),
                        static_cast<UINT32>(annotation.bitmap_height_px)),
            annotation.premultiplied_bgra.Data(),
            static_cast<UINT32>(annotation.bitmap_row_bytes), props,
            bitmap.GetAddressOf());
        if (FAILED(hr) || !bitmap) {
            return false;
        }
        it = context.text_bitmaps
                 ->insert_or_assign(annotation_id,
                                    D2DCachedBitmap{buffer_id, std::move(bitmap)})
                 .first;
    }

    render_target->DrawBitmap(it->second.bitmap.Get(), Rect(annotation.visual_bounds),
                              1.f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    return true;
}

[[nodiscard]] bool Draw_obfuscate(ID2D1RenderTarget *render_target,
                                  D2DAnnotationDrawContext context,
                                  uint64_t annotation_id,
                                  core::ObfuscateAnnotation const &annotation) {
    // A dynamic obfuscate has no raster here: the capture path builds its layer itself.
    if (annotation.premultiplied_bgra.Empty()) {
        return true;
    }
    if (render_target == nullptr || context.obfuscate_bitmaps == nullptr ||
        !Bitmap_data_is_valid(annotation)) {
        if (context.obfuscate_draw_failed != nullptr) {
            *context.obfuscate_draw_failed = true;
        }
        return false;
    }

    core::RectPx const bounds = annotation.bounds.Normalized();
    float const dpi = Render_target_dpi(render_target);
    // A preview raster keeps the annotation's id while its pixels change, so the
    // upload is reused only for the very same raster: same storage and content hash.
    core::ObfuscateRasterIdentity const raster =
        core::Obfuscate_raster_identity(annotation);
    auto it = context.obfuscate_bitmaps->find(annotation_id);
    if (it == context.obfuscate_bitmaps->end() ||
        !core::Is_same_obfuscate_raster(it->second.raster, raster)) {
        D2D1_BITMAP_PROPERTIES props{};
        props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                              D2D1_ALPHA_MODE_PREMULTIPLIED);
        props.dpiX = dpi;
        props.dpiY = dpi;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        HRESULT const hr = render_target->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(annotation.bitmap_width_px),
                        static_cast<UINT32>(annotation.bitmap_height_px)),
            annotation.premultiplied_bgra.Data(),
            static_cast<UINT32>(annotation.bitmap_row_bytes), props,
            bitmap.GetAddressOf());
        if (FAILED(hr) || !bitmap) {
            if (context.obfuscate_draw_failed != nullptr) {
                *context.obfuscate_draw_failed = true;
            }
            return false;
        }
        if (context.obfuscate_uploads != nullptr) {
            ++context.obfuscate_uploads->count;
            context.obfuscate_uploads->bytes += annotation.premultiplied_bgra.Size();
        }
        it = context.obfuscate_bitmaps
                 ->insert_or_assign(annotation_id,
                                    D2DObfuscateBitmap{raster, std::move(bitmap)})
                 .first;
    }

    render_target->DrawBitmap(it->second.bitmap.Get(), Rect(bounds), 1.f,
                              D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    return true;
}

[[nodiscard]] bool Draw_bubble(ID2D1RenderTarget *render_target,
                               D2DAnnotationDrawContext context, uint64_t annotation_id,
                               core::BubbleAnnotation const &annotation) {
    if (annotation.premultiplied_bgra.Empty() && annotation.diameter_px <= 0) {
        return true; // nothing to draw
    }
    if (render_target == nullptr || context.bubble_bitmaps == nullptr ||
        !Bitmap_data_is_valid(annotation)) {
        return false;
    }

    int32_t const radius = annotation.diameter_px / 2;
    core::RectPx const bounds = core::RectPx::From_ltrb(
        annotation.center.x - radius, annotation.center.y - radius,
        annotation.center.x - radius + annotation.diameter_px,
        annotation.center.y - radius + annotation.diameter_px);

    uint64_t const buffer_id = annotation.premultiplied_bgra.Id();
    auto it = context.bubble_bitmaps->find(annotation_id);
    if (it == context.bubble_bitmaps->end() || buffer_id == 0 ||
        it->second.buffer_id != buffer_id) {
        D2D1_BITMAP_PROPERTIES props{};
        props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                              D2D1_ALPHA_MODE_PREMULTIPLIED);
        float const dpi = Render_target_dpi(render_target);
        props.dpiX = dpi;
        props.dpiY = dpi;

        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        HRESULT const hr = render_target->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(annotation.bitmap_width_px),
                        static_cast<UINT32>(annotation.bitmap_height_px)),
            annotation.premultiplied_bgra.Data(),
            static_cast<UINT32>(annotation.bitmap_row_bytes), props,
            bitmap.GetAddressOf());
        if (FAILED(hr) || !bitmap) {
            return false;
        }
        it = context.bubble_bitmaps
                 ->insert_or_assign(annotation_id,
                                    D2DCachedBitmap{buffer_id, std::move(bitmap)})
                 .first;
    }

    render_target->DrawBitmap(it->second.bitmap.Get(), Rect(bounds), 1.f,
                              D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    return true;
}

} // namespace

bool D2DAnnotationRenderResources::Initialize(ID2D1Factory *factory,
                                              ID2D1RenderTarget *render_target) {
    if (factory == nullptr || render_target == nullptr) {
        return false;
    }

    HRESULT hr = render_target->CreateSolidColorBrush(
        D2D1::ColorF(1.f, 1.f, 1.f), solid_brush.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }

    {
        D2D1_STROKE_STYLE_PROPERTIES props{};
        props.startCap = D2D1_CAP_STYLE_ROUND;
        props.endCap = D2D1_CAP_STYLE_ROUND;
        props.dashCap = D2D1_CAP_STYLE_ROUND;
        props.lineJoin = D2D1_LINE_JOIN_ROUND;
        props.miterLimit = kStrokeMiterLimit;
        props.dashStyle = D2D1_DASH_STYLE_SOLID;
        hr = factory->CreateStrokeStyle(props, nullptr, 0,
                                        round_cap_style.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    {
        D2D1_STROKE_STYLE_PROPERTIES props{};
        props.startCap = D2D1_CAP_STYLE_FLAT;
        props.endCap = D2D1_CAP_STYLE_FLAT;
        props.dashCap = D2D1_CAP_STYLE_FLAT;
        props.lineJoin = D2D1_LINE_JOIN_MITER;
        props.miterLimit = kStrokeMiterLimit;
        props.dashStyle = D2D1_DASH_STYLE_SOLID;
        hr = factory->CreateStrokeStyle(props, nullptr, 0,
                                        flat_cap_style.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    return true;
}

D2DAnnotationDrawContext
D2DAnnotationRenderResources::Build_context(ID2D1Factory *factory) noexcept {
    return D2DAnnotationDrawContext{
        .factory = factory,
        .solid_brush = solid_brush.Get(),
        .round_cap_style = round_cap_style.Get(),
        .flat_cap_style = flat_cap_style.Get(),
        .obfuscate_bitmaps = &obfuscate_bitmaps,
        .text_bitmaps = &text_bitmaps,
        .bubble_bitmaps = &bubble_bitmaps,
    };
}

void D2DAnnotationRenderResources::Clear_cached_bitmaps() noexcept {
    obfuscate_bitmaps.clear();
    text_bitmaps.clear();
    bubble_bitmaps.clear();
}

bool Draw_d2d_freehand_points(ID2D1RenderTarget *render_target,
                              D2DAnnotationDrawContext context,
                              std::span<const core::PointPx> points,
                              core::StrokeStyle style,
                              core::FreehandTipShape tip_shape) {
    GREENFLAME_PROFILE_FUNCTION();

    if (render_target == nullptr || context.factory == nullptr ||
        context.solid_brush == nullptr || context.round_cap_style == nullptr) {
        return false;
    }
    if (points.empty()) {
        return true;
    }

    context.solid_brush->SetColor(Colorref_to_d2d(
        style.color, Alpha_from_opacity_percent(style.opacity_percent)));
    if (points.size() == 1) {
        float const half_extent = static_cast<float>(std::max<int32_t>(
                                      core::StrokeStyle::kMinWidthPx, style.width_px)) *
                                  0.5f;
        float const cx = static_cast<float>(points.front().x);
        float const cy = static_cast<float>(points.front().y);
        if (tip_shape == core::FreehandTipShape::Square) {
            render_target->FillRectangle(D2D1::RectF(cx - half_extent, cy - half_extent,
                                                     cx + half_extent,
                                                     cy + half_extent),
                                         context.solid_brush);
        } else {
            render_target->FillEllipse(
                D2D1::Ellipse(D2D1::Point2F(cx, cy), half_extent, half_extent),
                context.solid_brush);
        }
        return true;
    }

    if (tip_shape == core::FreehandTipShape::Square) {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
        if (FAILED(context.factory->CreatePathGeometry(path.GetAddressOf()))) {
            return false;
        }
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(path->Open(sink.GetAddressOf()))) {
            return false;
        }
        sink->SetFillMode(D2D1_FILL_MODE_WINDING);

        float const half_extent = static_cast<float>(std::max<int32_t>(
                                      core::StrokeStyle::kMinWidthPx, style.width_px)) *
                                  0.5f;
        for (size_t index = 1; index < points.size(); ++index) {
            float const ax = static_cast<float>(points[index - 1].x);
            float const ay = static_cast<float>(points[index - 1].y);
            float const bx = static_cast<float>(points[index].x);
            float const by = static_cast<float>(points[index].y);
            std::array<D2D1_POINT_2F, 8> const corners = {
                D2D1::Point2F(ax - half_extent, ay - half_extent),
                D2D1::Point2F(ax + half_extent, ay - half_extent),
                D2D1::Point2F(ax + half_extent, ay + half_extent),
                D2D1::Point2F(ax - half_extent, ay + half_extent),
                D2D1::Point2F(bx - half_extent, by - half_extent),
                D2D1::Point2F(bx + half_extent, by - half_extent),
                D2D1::Point2F(bx + half_extent, by + half_extent),
                D2D1::Point2F(bx - half_extent, by + half_extent),
            };
            HullResult const hull = Build_convex_hull(corners);
            if (hull.count < 3) {
                continue;
            }

            sink->BeginFigure(hull.points[0], D2D1_FIGURE_BEGIN_FILLED);
            for (size_t hull_index = 1; hull_index < hull.count; ++hull_index) {
                sink->AddLine(hull.points[hull_index]);
            }
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        }
        if (FAILED(sink->Close())) {
            return false;
        }
        render_target->FillGeometry(path.Get(), context.solid_brush);
        return true;
    }

    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    if (FAILED(context.factory->CreatePathGeometry(path.GetAddressOf()))) {
        return false;
    }
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(sink.GetAddressOf()))) {
        return false;
    }
    sink->BeginFigure(Pt(points[0]), D2D1_FIGURE_BEGIN_HOLLOW);
    for (size_t index = 1; index < points.size(); ++index) {
        sink->AddLine(Pt(points[index]));
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) {
        return false;
    }

    render_target->DrawGeometry(path.Get(), context.solid_brush,
                                static_cast<float>(style.width_px),
                                context.round_cap_style);
    return true;
}

namespace {

[[nodiscard]] bool Try_match_translated_points(std::span<const core::PointPx> cached,
                                               std::span<const core::PointPx> current,
                                               int32_t &dx, int32_t &dy) noexcept {
    if (cached.size() != current.size() || cached.empty()) {
        return false;
    }
    dx = current[0].x - cached[0].x;
    dy = current[0].y - cached[0].y;
    for (size_t i = 1; i < current.size(); ++i) {
        if (current[i].x - cached[i].x != dx || current[i].y - cached[i].y != dy) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool
Draw_freehand_annotation(ID2D1RenderTarget *render_target,
                         D2DAnnotationDrawContext context, uint64_t annotation_id,
                         core::FreehandStrokeAnnotation const &freehand) {
    if (freehand.freehand_tip_shape != core::FreehandTipShape::Round ||
        freehand.points.size() < 2 || context.freehand_geometries == nullptr ||
        annotation_id == 0) {
        return Draw_d2d_freehand_points(render_target, context, freehand.points,
                                        freehand.style, freehand.freehand_tip_shape);
    }

    if (render_target == nullptr || context.solid_brush == nullptr ||
        context.round_cap_style == nullptr || context.factory == nullptr) {
        return false;
    }

    context.solid_brush->SetColor(
        Colorref_to_d2d(freehand.style.color,
                        Alpha_from_opacity_percent(freehand.style.opacity_percent)));
    float const stroke_width = static_cast<float>(freehand.style.width_px);

    auto const existing = context.freehand_geometries->find(annotation_id);
    if (existing != context.freehand_geometries->end() && existing->second.geometry) {
        int32_t dx = 0;
        int32_t dy = 0;
        if (Try_match_translated_points(existing->second.points, freehand.points, dx,
                                        dy)) {
            if (dx == 0 && dy == 0) {
                render_target->DrawGeometry(existing->second.geometry.Get(),
                                            context.solid_brush, stroke_width,
                                            context.round_cap_style);
                return true;
            }
            D2D1_MATRIX_3X2_F saved_transform{};
            render_target->GetTransform(&saved_transform);
            render_target->SetTransform(
                D2D1::Matrix3x2F::Translation(static_cast<float>(dx),
                                              static_cast<float>(dy)) *
                saved_transform);
            render_target->DrawGeometry(existing->second.geometry.Get(),
                                        context.solid_brush, stroke_width,
                                        context.round_cap_style);
            render_target->SetTransform(saved_transform);
            return true;
        }
    }

    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    if (FAILED(context.factory->CreatePathGeometry(path.GetAddressOf()))) {
        return false;
    }
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(sink.GetAddressOf()))) {
        return false;
    }
    sink->BeginFigure(Pt(freehand.points[0]), D2D1_FIGURE_BEGIN_HOLLOW);
    for (size_t index = 1; index < freehand.points.size(); ++index) {
        sink->AddLine(Pt(freehand.points[index]));
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) {
        return false;
    }

    D2DCachedFreehandGeometry cached{};
    cached.points = freehand.points;
    cached.geometry = path;
    (*context.freehand_geometries)[annotation_id] = std::move(cached);

    render_target->DrawGeometry(path.Get(), context.solid_brush, stroke_width,
                                context.round_cap_style);
    return true;
}

} // namespace

bool Draw_d2d_annotation(ID2D1RenderTarget *render_target,
                         D2DAnnotationDrawContext context,
                         core::Annotation const &annotation) {
    GREENFLAME_PROFILE_FUNCTION();

    bool drawn = true;
    std::visit(core::Overloaded{
                   [&](core::FreehandStrokeAnnotation const &freehand) {
                       drawn = Draw_freehand_annotation(render_target, context,
                                                        annotation.id, freehand);
                   },
                   [&](core::LineAnnotation const &line) {
                       drawn = Draw_line(render_target, context, line);
                   },
                   [&](core::RectangleAnnotation const &rect) {
                       drawn = Draw_rectangle(render_target, context, rect);
                   },
                   [&](core::EllipseAnnotation const &ellipse) {
                       drawn = Draw_ellipse(render_target, context, ellipse);
                   },
                   [&](core::ObfuscateAnnotation const &obfuscate) {
                       drawn = Draw_obfuscate(render_target, context, annotation.id,
                                              obfuscate);
                   },
                   [&](core::TextAnnotation const &text) {
                       drawn = Draw_text(render_target, context, annotation.id, text);
                   },
                   [&](core::BubbleAnnotation const &bubble) {
                       drawn =
                           Draw_bubble(render_target, context, annotation.id, bubble);
                   },
               },
               annotation.data);
    return drawn;
}

} // namespace greenflame
