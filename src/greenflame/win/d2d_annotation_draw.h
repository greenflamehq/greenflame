#pragma once

#include "greenflame_core/annotation_types.h"
#include "greenflame_core/obfuscate_raster.h"

namespace greenflame {

// An uploaded text or bubble bitmap keyed by SharedPixelBuffer::Id() so cached
// bitmaps survive Invalidate_annotations() when an annotation is unchanged while
// still re-uploading whenever its raster changes.
struct D2DCachedBitmap final {
    uint64_t buffer_id = 0;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
};
using D2DAnnotationBitmapMap = std::unordered_map<uint64_t, D2DCachedBitmap>;

// An uploaded obfuscate raster and the raster it was made from. Drawn again only while
// the annotation's raster has the same identity (address, size and content hash).
struct D2DObfuscateBitmap final {
    core::ObfuscateRasterIdentity raster = {};
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
};
using D2DObfuscateBitmapMap = std::unordered_map<uint64_t, D2DObfuscateBitmap>;

// A cached D2D path geometry for a committed round-tip freehand stroke
// (points.size() >= 2). Built from ID2D1Factory so it is device-independent.
struct D2DCachedFreehandGeometry final {
    std::vector<core::PointPx> points = {};
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
};
using D2DFreehandGeometryMap = std::unordered_map<uint64_t, D2DCachedFreehandGeometry>;

// Obfuscate raster uploads (CreateBitmap) and their bytes. The render bench reads it.
struct D2DUploadStats final {
    size_t count = 0;
    size_t bytes = 0;
};

struct D2DAnnotationDrawContext final {
    ID2D1Factory *factory = nullptr;
    ID2D1SolidColorBrush *solid_brush = nullptr;
    ID2D1StrokeStyle *round_cap_style = nullptr;
    ID2D1StrokeStyle *flat_cap_style = nullptr;
    D2DObfuscateBitmapMap *obfuscate_bitmaps = nullptr;
    D2DAnnotationBitmapMap *text_bitmaps = nullptr;
    D2DAnnotationBitmapMap *bubble_bitmaps = nullptr;
    D2DFreehandGeometryMap *freehand_geometries = nullptr;
    D2DUploadStats *obfuscate_uploads = nullptr; // optional
    // Set when an obfuscate could not be drawn (its upload failed, or its raster data
    // is inconsistent): the target then shows what is under it in the clear, so the
    // caller must fail closed.
    bool *obfuscate_draw_failed = nullptr;
};

struct D2DAnnotationRenderResources final {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> solid_brush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> round_cap_style;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> flat_cap_style;
    D2DObfuscateBitmapMap obfuscate_bitmaps = {};
    D2DAnnotationBitmapMap text_bitmaps = {};
    D2DAnnotationBitmapMap bubble_bitmaps = {};

    [[nodiscard]] bool Initialize(ID2D1Factory *factory,
                                  ID2D1RenderTarget *render_target);
    [[nodiscard]] D2DAnnotationDrawContext
    Build_context(ID2D1Factory *factory) noexcept;
    void Clear_cached_bitmaps() noexcept;
};

// False when the stroke could not be drawn whole (missing resources, a geometry that
// could not be built). Nothing tells the caller which part was drawn.
bool Draw_d2d_freehand_points(ID2D1RenderTarget *render_target,
                              D2DAnnotationDrawContext context,
                              std::span<const core::PointPx> points,
                              core::StrokeStyle style,
                              core::FreehandTipShape tip_shape);

// False when the annotation could not be drawn whole: missing resources, a geometry or
// bitmap that could not be created, inconsistent bitmap data. Save and Copy must fail
// on it; on-screen paint may ignore it.
[[nodiscard]] bool Draw_d2d_annotation(ID2D1RenderTarget *render_target,
                                       D2DAnnotationDrawContext context,
                                       core::Annotation const &annotation);

} // namespace greenflame
