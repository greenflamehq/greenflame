#pragma once

#include "greenflame/win/gdi_capture.h"
#include "greenflame_core/annotation_types.h"

namespace greenflame {

struct D2DAnnotationRenderResources;

// Composites annotations into captures in software (WIC render target). It holds one
// COM reference, D2D/WIC factories, and reusable scratch render surfaces for its
// lifetime, so a caller that renders often (the obfuscate preview source) does not
// recreate them per call. Use it on the thread that made it.
class AnnotationCaptureRenderer final {
  public:
    AnnotationCaptureRenderer();
    ~AnnotationCaptureRenderer();
    AnnotationCaptureRenderer(AnnotationCaptureRenderer const &) = delete;
    AnnotationCaptureRenderer &operator=(AnnotationCaptureRenderer const &) = delete;
    AnnotationCaptureRenderer(AnnotationCaptureRenderer &&) = delete;
    AnnotationCaptureRenderer &operator=(AnnotationCaptureRenderer &&) = delete;

    // Draws annotations, in z-order, into capture, whose top-left pixel is
    // target_bounds' top-left in annotation coordinates. Annotations whose visual
    // bounds miss the capture are skipped: they would write nothing.
    [[nodiscard]] bool Render(GdiCaptureResult &capture,
                              std::span<const core::Annotation> annotations,
                              core::RectPx target_bounds);

    // Same as Render, but writes the composited top-down 32bpp BGRA pixels directly
    // into pixels_out without writing back to capture.bitmap.
    [[nodiscard]] bool Render_to_pixels(GdiCaptureResult const &capture,
                                        std::span<const core::Annotation> annotations,
                                        core::RectPx target_bounds,
                                        std::vector<uint8_t> &pixels_out);

  private:
    [[nodiscard]] bool Ensure_scratch_target(int width, int height);

    bool com_ok_ = false;
    bool com_owned_ = false;
    Microsoft::WRL::ComPtr<ID2D1Factory1> d2d_factory_;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic_factory_;
    Microsoft::WRL::ComPtr<IWICBitmap> scratch_bitmap_;
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> scratch_rt_;
    std::unique_ptr<D2DAnnotationRenderResources> annotation_resources_;
    int scratch_width_ = 0;
    int scratch_height_ = 0;
    std::vector<uint8_t> layer_pixels_ = {};
    std::vector<uint8_t> render_pixels_ = {};
};

// One-off render through a fresh AnnotationCaptureRenderer (Save, Copy, CLI).
[[nodiscard]] bool
Render_annotations_into_capture(GdiCaptureResult &capture,
                                std::span<const core::Annotation> annotations,
                                core::RectPx target_bounds);

} // namespace greenflame
