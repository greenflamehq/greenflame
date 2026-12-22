#pragma once

#include "greenflame_core/rect_px.h"

namespace greenflame::core {

inline constexpr size_t kBmpFileHeaderSize = 14;
inline constexpr size_t kBmpInfoHeaderSize = 40;
inline constexpr size_t kBmpHeaderSize = kBmpFileHeaderSize + kBmpInfoHeaderSize;

// Builds the 54-byte BMP file and DIB info header for a bottom-up 32bpp BGRA image.
// row_bytes must equal width * 4 and the resulting BMP file size must fit in uint32_t.
// Returns nullopt on invalid input.
[[nodiscard]] std::optional<std::array<uint8_t, kBmpHeaderSize>>
Build_bmp_header(int width, int height, int row_bytes) noexcept;

// Builds a BMP file (with headers) from a 32bpp BGRA pixel buffer.
// Pixels are assumed in BMP row order: row 0 = bottom of image (as returned
// by GetDIBits with positive biHeight). rowBytes = (width * 4 + 3) & ~3.
// Returns empty vector on invalid input.
[[nodiscard]] std::vector<uint8_t>
Build_bmp_bytes(std::span<const uint8_t> pixels, int width, int height, int row_bytes);

// A 32bpp BMP read back from bytes. Pixels keep the file's row order, packed at
// width * 4 bytes per row.
struct BmpImage final {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels = {};
};

// Parses the format Build_bmp_bytes writes: uncompressed (BI_RGB) 32bpp with a
// 40-byte info header and positive height. Returns nullopt for anything else.
[[nodiscard]] std::optional<BmpImage> Parse_bmp_bytes(std::span<const uint8_t> bytes);

struct BmpDiff final {
    // Pixels where any channel differs at all.
    size_t differing_pixels = 0;
    // Pixels where some channel differs by more than the tolerance.
    size_t pixels_over_tolerance = 0;
    // Largest absolute difference of any channel of any pixel, 0..255.
    int max_channel_delta = 0;
};

// Compares two BMP files pixel by pixel. Returns nullopt if either fails to parse
// or their sizes differ. With a mask, only pixels inside one of its rects count; the
// rects use top-down image coordinates (y = 0 is the top row).
[[nodiscard]] std::optional<BmpDiff> Diff_bmp_bytes(std::span<const uint8_t> a,
                                                    std::span<const uint8_t> b,
                                                    int tolerance,
                                                    std::span<const RectPx> mask = {});

} // namespace greenflame::core
