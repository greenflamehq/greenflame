#pragma once

#include "greenflame_core/rect_px.h"
#include "greenflame_core/shared_pixel_buffer.h"

namespace greenflame::core {

struct ObfuscateAnnotation final {
    RectPx bounds = {};
    int32_t block_size = 10;
    int32_t bitmap_width_px = 0;
    int32_t bitmap_height_px = 0;
    int32_t bitmap_row_bytes = 0;
    SharedPixelBuffer premultiplied_bgra = {};
    // Hash_raster_pixels of premultiplied_bgra, set with it by Set_obfuscate_raster; 0
    // when unknown. Draw code keys GPU uploads on it, so it must match the pixels.
    uint64_t raster_hash = 0;

    [[nodiscard]] bool operator==(ObfuscateAnnotation const &other) const noexcept {
        return bounds == other.bounds && block_size == other.block_size &&
               bitmap_width_px == other.bitmap_width_px &&
               bitmap_height_px == other.bitmap_height_px &&
               bitmap_row_bytes == other.bitmap_row_bytes &&
               raster_hash == other.raster_hash &&
               premultiplied_bgra == other.premultiplied_bgra;
    }
};

} // namespace greenflame::core
