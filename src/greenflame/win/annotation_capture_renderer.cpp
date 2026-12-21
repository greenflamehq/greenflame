#include "greenflame/win/annotation_capture_renderer.h"

#include "greenflame/win/d2d_annotation_draw.h"
#include "greenflame/win/debug_log.h"
#include "greenflame_core/annotation_hit_test.h"
#include "greenflame_core/obfuscate_raster.h"
#include "greenflame_core/pixel_ops.h"

namespace greenflame {

namespace {

constexpr float kCaptureScratchDpi = 96.f;
#define LOG_ANNOTATION_CAPTURE_MESSAGE(message_expression)                             \
    GREENFLAME_LOG_WRITE(L"annotation_capture", (message_expression))

[[nodiscard]] bool
Is_highlighter_annotation(core::Annotation const &annotation) noexcept {
    auto const *freehand =
        std::get_if<core::FreehandStrokeAnnotation>(&annotation.data);
    return freehand != nullptr &&
           freehand->freehand_tip_shape == core::FreehandTipShape::Square;
}

[[nodiscard]] std::optional<core::RectPx>
Clip_screen_bounds_to_local(core::RectPx screen_bounds, core::RectPx target_bounds,
                            int width, int height) noexcept {
    if (width <= 0 || height <= 0) {
        return std::nullopt;
    }
    core::RectPx const normalized = screen_bounds.Normalized();
    int64_t const local_left = static_cast<int64_t>(normalized.left) -
                               static_cast<int64_t>(target_bounds.left);
    int64_t const local_top =
        static_cast<int64_t>(normalized.top) - static_cast<int64_t>(target_bounds.top);
    int64_t const local_right = static_cast<int64_t>(normalized.right) -
                                static_cast<int64_t>(target_bounds.left);
    int64_t const local_bottom = static_cast<int64_t>(normalized.bottom) -
                                 static_cast<int64_t>(target_bounds.top);
    int64_t const clipped_left = std::max<int64_t>(local_left, 0);
    int64_t const clipped_top = std::max<int64_t>(local_top, 0);
    int64_t const clipped_right =
        std::min<int64_t>(local_right, static_cast<int64_t>(width));
    int64_t const clipped_bottom =
        std::min<int64_t>(local_bottom, static_cast<int64_t>(height));
    if (clipped_left >= clipped_right || clipped_top >= clipped_bottom) {
        return std::nullopt;
    }
    return core::RectPx::From_ltrb(
        static_cast<int32_t>(clipped_left), static_cast<int32_t>(clipped_top),
        static_cast<int32_t>(clipped_right), static_cast<int32_t>(clipped_bottom));
}

struct DynamicObfuscateLayer final {
    core::RectPx bounds = {};
    core::BgraBitmap bitmap = {};
};

[[nodiscard]] std::optional<core::BgraBitmap>
Extract_bitmap_from_pixels(std::span<const uint8_t> pixels, int width, int height,
                           int row_bytes, core::RectPx bounds) {
    std::optional<core::RectPx> const clipped_bounds =
        core::RectPx::Clip(bounds, core::RectPx::From_ltrb(0, 0, width, height));
    if (!clipped_bounds.has_value()) {
        return std::nullopt;
    }

    int32_t const clipped_width = clipped_bounds->Width();
    int32_t const clipped_height = clipped_bounds->Height();
    int32_t const clipped_row_bytes = clipped_width * 4;
    if (clipped_row_bytes <= 0) {
        return std::nullopt;
    }
    size_t const clipped_row_bytes_size = static_cast<size_t>(clipped_row_bytes);
    size_t const clipped_height_size = static_cast<size_t>(clipped_height);
    if (clipped_height_size >
        std::numeric_limits<size_t>::max() / clipped_row_bytes_size) {
        return std::nullopt;
    }
    std::vector<uint8_t> premultiplied_bgra = {};
    try {
        premultiplied_bgra.resize(clipped_row_bytes_size * clipped_height_size);
    } catch (std::bad_alloc const &) {
        LOG_ANNOTATION_CAPTURE_MESSAGE(
            L"Extract_bitmap_from_pixels bad_alloc while allocating obfuscate source");
        return std::nullopt;
    }
    core::BgraBitmap bitmap{
        .width_px = clipped_width,
        .height_px = clipped_height,
        .row_bytes = clipped_row_bytes,
        .premultiplied_bgra = std::move(premultiplied_bgra),
    };
    std::span<uint8_t> const destination_pixels(bitmap.premultiplied_bgra);
    for (int32_t row = 0; row < clipped_height; ++row) {
        size_t const source_offset = (static_cast<size_t>(clipped_bounds->top + row) *
                                      static_cast<size_t>(row_bytes)) +
                                     (static_cast<size_t>(clipped_bounds->left) * 4u);
        size_t const destination_offset =
            static_cast<size_t>(row) * static_cast<size_t>(clipped_row_bytes);
        std::span<const uint8_t> const source_row =
            pixels.subspan(source_offset, static_cast<size_t>(clipped_row_bytes));
        std::span<uint8_t> const destination_row = destination_pixels.subspan(
            destination_offset, static_cast<size_t>(clipped_row_bytes));
        std::ranges::copy(source_row, destination_row.begin());
    }
    core::Force_alpha_opaque(destination_pixels);
    return bitmap;
}

[[nodiscard]] std::optional<DynamicObfuscateLayer> Build_dynamic_obfuscate_layer(
    std::span<const uint8_t> pixels, int width, int height, int row_bytes,
    core::ObfuscateAnnotation const &annotation, core::RectPx target_bounds) {
    std::optional<core::RectPx> const clipped_bounds =
        Clip_screen_bounds_to_local(annotation.bounds, target_bounds, width, height);
    if (!clipped_bounds.has_value()) {
        return std::nullopt;
    }

    std::optional<core::BgraBitmap> const source =
        Extract_bitmap_from_pixels(pixels, width, height, row_bytes, *clipped_bounds);
    if (!source.has_value() || !source->Is_valid()) {
        return std::nullopt;
    }

    core::BgraBitmap const raster =
        core::Rasterize_obfuscate(*source, annotation.block_size);
    if (!raster.Is_valid()) {
        return std::nullopt;
    }

    return DynamicObfuscateLayer{*clipped_bounds, raster};
}

[[nodiscard]] bool Write_capture_pixels(GdiCaptureResult &capture,
                                        std::span<const uint8_t> pixels) {
    HDC const dc = GetDC(nullptr);
    if (dc == nullptr) {
        return false;
    }

    BITMAPINFOHEADER bmi{};
    Fill_bmi32_top_down(bmi, capture.width, capture.height);
    int const result =
        SetDIBits(dc, capture.bitmap, 0, static_cast<UINT>(capture.height),
                  pixels.data(), reinterpret_cast<BITMAPINFO *>(&bmi), DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    return result != 0;
}

[[nodiscard]] bool
Create_scratch_render_target(IWICImagingFactory *wic_factory, ID2D1Factory *d2d_factory,
                             int width, int height,
                             Microsoft::WRL::ComPtr<IWICBitmap> &wic_bitmap,
                             Microsoft::WRL::ComPtr<ID2D1RenderTarget> &render_target) {
    if (wic_factory == nullptr || d2d_factory == nullptr || width <= 0 || height <= 0) {
        return false;
    }

    HRESULT hr = wic_factory->CreateBitmap(
        static_cast<UINT>(width), static_cast<UINT>(height),
        GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, wic_bitmap.GetAddressOf());
    if (FAILED(hr) || !wic_bitmap) {
        return false;
    }

    // This WIC render target is intentionally 96 DPI because capture compositing is
    // still pixel-space output. At 96 DPI, 1 D2D DIP == 1 pixel, so the scratch
    // surface maps capture pixels 1:1.
    D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        kCaptureScratchDpi, kCaptureScratchDpi);
    hr = d2d_factory->CreateWicBitmapRenderTarget(wic_bitmap.Get(), properties,
                                                  render_target.GetAddressOf());
    return SUCCEEDED(hr) && static_cast<bool>(render_target);
}

} // namespace

AnnotationCaptureRenderer::AnnotationCaptureRenderer() {
    HRESULT const hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (hr == RPC_E_CHANGED_MODE) {
        // Already initialized in another apartment mode: usable, not ours to release.
        com_ok_ = true;
    } else if (SUCCEEDED(hr)) {
        com_ok_ = true;
        com_owned_ = true;
    } else {
        LOG_ANNOTATION_CAPTURE_MESSAGE(
            L"AnnotationCaptureRenderer CoInitializeEx failed");
    }
}

AnnotationCaptureRenderer::~AnnotationCaptureRenderer() {
    // The factories are COM objects: release them before the COM reference.
    wic_factory_.Reset();
    d2d_factory_.Reset();
    if (com_owned_) {
        CoUninitialize();
    }
}

bool AnnotationCaptureRenderer::Render(GdiCaptureResult &capture,
                                       std::span<const core::Annotation> annotations,
                                       core::RectPx target_bounds) {
    if (!capture.Is_valid() || annotations.empty()) {
        return true;
    }
    if (!com_ok_) {
        return false;
    }

    int const row_bytes = Row_bytes32(capture.width);
    if (row_bytes <= 0 || capture.height <= 0) {
        LOG_ANNOTATION_CAPTURE_MESSAGE(
            L"Render_annotations_into_capture invalid capture dimensions");
        return false;
    }

    size_t const row_bytes_size = static_cast<size_t>(row_bytes);
    size_t const height_size = static_cast<size_t>(capture.height);
    if (height_size > std::numeric_limits<size_t>::max() / row_bytes_size) {
        LOG_ANNOTATION_CAPTURE_MESSAGE(
            L"Render_annotations_into_capture buffer size overflow");
        return false;
    }
    size_t const buffer_size = row_bytes_size * height_size;

    try {
        std::vector<uint8_t> pixels(buffer_size);
        if (!Read_capture_pixels(capture, pixels)) {
            return false;
        }

        HRESULT hr = S_OK;
        if (!d2d_factory_) {
            hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                   d2d_factory_.ReleaseAndGetAddressOf());
            if (FAILED(hr) || !d2d_factory_) {
                d2d_factory_.Reset();
                return false;
            }
        }
        if (!wic_factory_) {
            hr =
                CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(wic_factory_.ReleaseAndGetAddressOf()));
            if (FAILED(hr) || !wic_factory_) {
                wic_factory_.Reset();
                return false;
            }
        }
        ID2D1Factory1 *const d2d_factory = d2d_factory_.Get();
        IWICImagingFactory *const wic_factory = wic_factory_.Get();

        Microsoft::WRL::ComPtr<IWICBitmap> scratch_bitmap;
        Microsoft::WRL::ComPtr<ID2D1RenderTarget> scratch_rt;
        if (!Create_scratch_render_target(wic_factory, d2d_factory, capture.width,
                                          capture.height, scratch_bitmap, scratch_rt)) {
            return false;
        }

        D2DAnnotationRenderResources annotation_resources{};
        if (!annotation_resources.Initialize(d2d_factory, scratch_rt.Get())) {
            return false;
        }
        bool obfuscate_draw_failed = false;
        D2DAnnotationDrawContext annotation_context =
            annotation_resources.Build_context(d2d_factory);
        annotation_context.obfuscate_draw_failed = &obfuscate_draw_failed;

        std::vector<uint8_t> layer_pixels(buffer_size);
        WICRect const copy_rect = {0, 0, capture.width, capture.height};
        D2D1_MATRIX_3X2_F const annotation_transform =
            D2D1::Matrix3x2F::Translation(-static_cast<float>(target_bounds.left),
                                          -static_cast<float>(target_bounds.top));
        D2D1_MATRIX_3X2_F const identity_transform = D2D1::Matrix3x2F::Identity();

        for (core::Annotation const &annotation : annotations) {
            core::ObfuscateAnnotation const *const obfuscate =
                std::get_if<core::ObfuscateAnnotation>(&annotation.data);
            bool const dynamic_obfuscate =
                obfuscate != nullptr && obfuscate->premultiplied_bgra.empty();
            // Each layer is composited only inside these bounds (the dynamic layer is
            // cut to them, the blends clip to them), so a layer that misses the
            // capture writes nothing: skip drawing it.
            core::RectPx const screen_bounds =
                dynamic_obfuscate ? obfuscate->bounds
                                  : core::Annotation_visual_bounds(annotation);
            std::optional<core::RectPx> const clipped_layer_bounds =
                Clip_screen_bounds_to_local(screen_bounds, target_bounds, capture.width,
                                            capture.height);
            if (!clipped_layer_bounds.has_value()) {
                continue;
            }
            core::RectPx const layer_bounds = *clipped_layer_bounds;
            if (dynamic_obfuscate) {
                std::optional<DynamicObfuscateLayer> const layer =
                    Build_dynamic_obfuscate_layer(pixels, capture.width, capture.height,
                                                  row_bytes, *obfuscate, target_bounds);
                if (!layer.has_value()) {
                    // The region would be saved unblurred.
                    return false;
                }

                core::Blend_premultiplied_bitmap_onto_opaque_pixels(
                    pixels, capture.width, capture.height, row_bytes,
                    layer->bitmap.premultiplied_bgra, layer->bitmap.width_px,
                    layer->bitmap.height_px, layer->bitmap.row_bytes, layer->bounds);
                continue;
            }

            scratch_rt->BeginDraw();
            scratch_rt->SetTransform(identity_transform);
            scratch_rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
            scratch_rt->SetTransform(annotation_transform);
            bool const drawn =
                Draw_d2d_annotation(scratch_rt.Get(), annotation_context, annotation);
            scratch_rt->SetTransform(identity_transform);
            hr = scratch_rt->EndDraw();
            if (FAILED(hr) || obfuscate_draw_failed || !drawn) {
                // An obfuscate missing from the output would leave its pixels clear,
                // and no annotation that could not be drawn may vanish from Save and
                // Copy without an error.
                return false;
            }

            hr = scratch_bitmap->CopyPixels(&copy_rect, static_cast<UINT>(row_bytes),
                                            static_cast<UINT>(layer_pixels.size()),
                                            layer_pixels.data());
            if (FAILED(hr)) {
                return false;
            }

            if (Is_highlighter_annotation(annotation)) {
                core::Multiply_premultiplied_layer_onto_opaque_pixels(
                    pixels, capture.width, capture.height, row_bytes, layer_pixels,
                    row_bytes, layer_bounds);
            } else {
                core::Blend_premultiplied_layer_onto_opaque_pixels(
                    pixels, capture.width, capture.height, row_bytes, layer_pixels,
                    row_bytes, layer_bounds);
            }
        }

        return Write_capture_pixels(capture, pixels);
    } catch (std::bad_alloc const &) {
        LOG_ANNOTATION_CAPTURE_MESSAGE(L"Render_annotations_into_capture bad_alloc "
                                       L"while allocating capture buffers");
        return false;
    } catch (std::exception const &) {
        LOG_ANNOTATION_CAPTURE_MESSAGE(
            L"Render_annotations_into_capture std::exception");
        return false;
    } catch (...) {
        LOG_ANNOTATION_CAPTURE_MESSAGE(
            L"Render_annotations_into_capture unexpected exception");
        return false;
    }
}

bool Render_annotations_into_capture(GdiCaptureResult &capture,
                                     std::span<const core::Annotation> annotations,
                                     core::RectPx target_bounds) {
    if (!capture.Is_valid() || annotations.empty()) {
        return true;
    }
    AnnotationCaptureRenderer renderer;
    return renderer.Render(capture, annotations, target_bounds);
}

} // namespace greenflame
