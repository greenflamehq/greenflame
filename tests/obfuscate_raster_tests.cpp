#include "greenflame_core/obfuscate_raster.h"

using namespace greenflame::core;

namespace {

// Byte offset of (row, col_bytes) in a bitmap with the given stride, computed in
// size_t.
[[nodiscard]] size_t Byte_offset(int32_t row, int32_t row_bytes, int32_t col_bytes) {
    return static_cast<size_t>(row) * static_cast<size_t>(row_bytes) +
           static_cast<size_t>(col_bytes);
}

[[nodiscard]] BgraBitmap Make_bitmap(int32_t width_px, int32_t height_px,
                                     std::initializer_list<COLORREF> colors) {
    int32_t const row_bytes = width_px * 4;
    std::vector<COLORREF> const color_values(colors);
    BgraBitmap bitmap{
        .width_px = width_px,
        .height_px = height_px,
        .row_bytes = row_bytes,
        .premultiplied_bgra = std::vector<uint8_t>(
            static_cast<size_t>(row_bytes) * static_cast<size_t>(height_px), 0),
    };

    size_t color_index = 0;
    for (int32_t y = 0; y < height_px; ++y) {
        for (int32_t x = 0; x < width_px; ++x) {
            COLORREF const color = color_values[color_index];
            size_t const offset =
                static_cast<size_t>(y) * static_cast<size_t>(row_bytes) +
                static_cast<size_t>(x) * 4u;
            bitmap.premultiplied_bgra[offset] =
                static_cast<uint8_t>((color >> 16) & 255u);
            bitmap.premultiplied_bgra[offset + 1u] =
                static_cast<uint8_t>((color >> 8) & 255u);
            bitmap.premultiplied_bgra[offset + 2u] = static_cast<uint8_t>(color & 255u);
            bitmap.premultiplied_bgra[offset + 3u] = 255u;
            ++color_index;
        }
    }
    return bitmap;
}

[[nodiscard]] COLORREF Pixel_color(BgraBitmap const &bitmap, int32_t x,
                                   int32_t y) noexcept {
    size_t const offset =
        static_cast<size_t>(y) * static_cast<size_t>(bitmap.row_bytes) +
        static_cast<size_t>(x) * 4u;
    return RGB(bitmap.premultiplied_bgra[offset + 2u],
               bitmap.premultiplied_bgra[offset + 1u],
               bitmap.premultiplied_bgra[offset]);
}

} // namespace

TEST(obfuscate_raster, Pixelate_AveragesWithinEachBlockWithoutBleedingAcrossBlocks) {
    BgraBitmap const source = Make_bitmap(
        4, 2,
        {RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 255),
         RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 255)});

    BgraBitmap const result = Rasterize_obfuscate(source, 2);

    EXPECT_EQ(Pixel_color(result, 0, 0), Pixel_color(result, 1, 0));
    EXPECT_EQ(Pixel_color(result, 0, 1), Pixel_color(result, 1, 1));
    EXPECT_EQ(Pixel_color(result, 2, 0), Pixel_color(result, 3, 0));
    EXPECT_EQ(Pixel_color(result, 2, 1), Pixel_color(result, 3, 1));
    EXPECT_NE(Pixel_color(result, 0, 0), Pixel_color(result, 2, 0));
}

TEST(obfuscate_raster, Pixelate_PreservesPartialEdgeCellsAsIndependentBlocks) {
    BgraBitmap const source =
        Make_bitmap(3, 1, {RGB(255, 0, 0), RGB(0, 0, 255), RGB(0, 255, 0)});

    BgraBitmap const result = Rasterize_obfuscate(source, 2);

    EXPECT_EQ(Pixel_color(result, 0, 0), Pixel_color(result, 1, 0));
    EXPECT_EQ(Pixel_color(result, 2, 0), RGB(0, 255, 0));
}

TEST(obfuscate_raster, BlurMode_PreservesUniformSource) {
    BgraBitmap const source = Make_bitmap(
        4, 4,
        {RGB(20, 40, 60), RGB(20, 40, 60), RGB(20, 40, 60), RGB(20, 40, 60),
         RGB(20, 40, 60), RGB(20, 40, 60), RGB(20, 40, 60), RGB(20, 40, 60),
         RGB(20, 40, 60), RGB(20, 40, 60), RGB(20, 40, 60), RGB(20, 40, 60),
         RGB(20, 40, 60), RGB(20, 40, 60), RGB(20, 40, 60), RGB(20, 40, 60)});

    BgraBitmap const result = Rasterize_obfuscate(source, 1);

    EXPECT_EQ(result.width_px, source.width_px);
    EXPECT_EQ(result.height_px, source.height_px);
    EXPECT_EQ(Pixel_color(result, 0, 0), RGB(20, 40, 60));
    EXPECT_EQ(Pixel_color(result, 3, 3), RGB(20, 40, 60));
}

TEST(obfuscate_raster, BlurMode_SmoothsNonUniformSourceAndKeepsOpaqueAlpha) {
    BgraBitmap const source =
        Make_bitmap(4, 4,
                    {RGB(0, 0, 0), RGB(0, 0, 0), RGB(0, 0, 0), RGB(0, 0, 0),
                     RGB(0, 0, 0), RGB(255, 255, 255), RGB(255, 255, 255), RGB(0, 0, 0),
                     RGB(0, 0, 0), RGB(255, 255, 255), RGB(255, 255, 255), RGB(0, 0, 0),
                     RGB(0, 0, 0), RGB(0, 0, 0), RGB(0, 0, 0), RGB(0, 0, 0)});

    BgraBitmap const result = Rasterize_obfuscate(source, 1);

    EXPECT_NE(Pixel_color(result, 0, 0), RGB(0, 0, 0));
    EXPECT_NE(Pixel_color(result, 1, 1), RGB(255, 255, 255));
    for (size_t index = 3; index < result.premultiplied_bgra.size(); index += 4u) {
        EXPECT_EQ(result.premultiplied_bgra[index], 255u);
    }
}

TEST(obfuscate_raster, HashRasterPixels_FollowsContentAndIsNeverZero) {
    std::vector<uint8_t> const a = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    std::vector<uint8_t> b = a;
    EXPECT_NE(Hash_raster_pixels(a), 0u);
    EXPECT_NE(Hash_raster_pixels({}), 0u);
    EXPECT_EQ(Hash_raster_pixels(a), Hash_raster_pixels(b));
    b.back() = 13; // the tail past the last whole word counts
    EXPECT_NE(Hash_raster_pixels(a), Hash_raster_pixels(b));
    b = a;
    b.front() = 0;
    EXPECT_NE(Hash_raster_pixels(a), Hash_raster_pixels(b));
}

TEST(obfuscate_raster, SetObfuscateRaster_StoresPixelsWithTheirHash) {
    ObfuscateAnnotation annotation{};
    BgraBitmap raster = Make_bitmap(2, 1, {RGB(10, 20, 30), RGB(40, 50, 60)});
    std::vector<uint8_t> const pixels = raster.premultiplied_bgra;
    Set_obfuscate_raster(annotation, std::move(raster));
    EXPECT_EQ(annotation.bitmap_width_px, 2);
    EXPECT_EQ(annotation.bitmap_height_px, 1);
    EXPECT_EQ(annotation.bitmap_row_bytes, 8);
    EXPECT_EQ(annotation.premultiplied_bgra, pixels);
    EXPECT_EQ(annotation.raster_hash, Hash_raster_pixels(pixels));
}

// The GPU upload of a raster is drawn again only for the very same raster. A raster
// rewritten in place (same storage, same size, the address an upload is keyed by)
// with other pixels must not match: that is what the hash is for.
TEST(obfuscate_raster, SameObfuscateRaster_RejectsOtherPixelsAtTheSameAddress) {
    ObfuscateAnnotation annotation{};
    Set_obfuscate_raster(annotation,
                         Make_bitmap(2, 1, {RGB(10, 20, 30), RGB(40, 50, 60)}));
    ObfuscateRasterIdentity const uploaded = Obfuscate_raster_identity(annotation);
    EXPECT_TRUE(
        Is_same_obfuscate_raster(uploaded, Obfuscate_raster_identity(annotation)));

    // Same storage address with a different pixel hash must not match.
    ObfuscateRasterIdentity modified = uploaded;
    modified.hash ^= 1u;
    EXPECT_FALSE(Is_same_obfuscate_raster(uploaded, modified));

    // Copying shares the immutable pixel buffer in O(1) and keeps the same identity.
    ObfuscateAnnotation const copy = annotation;
    EXPECT_EQ(copy.premultiplied_bgra.Data(), annotation.premultiplied_bgra.Data());
    EXPECT_TRUE(Is_same_obfuscate_raster(Obfuscate_raster_identity(annotation),
                                         Obfuscate_raster_identity(copy)));

    // A separately allocated raster with the same pixel values has a distinct address.
    ObfuscateAnnotation separate{};
    Set_obfuscate_raster(separate,
                         Make_bitmap(2, 1, {RGB(10, 20, 30), RGB(40, 50, 60)}));
    EXPECT_NE(separate.premultiplied_bgra.Data(), annotation.premultiplied_bgra.Data());
    EXPECT_FALSE(Is_same_obfuscate_raster(Obfuscate_raster_identity(annotation),
                                          Obfuscate_raster_identity(separate)));

    // A raster with no hash never matches.
    annotation.raster_hash = 0;
    EXPECT_FALSE(Is_same_obfuscate_raster(Obfuscate_raster_identity(annotation),
                                          Obfuscate_raster_identity(annotation)));
}

namespace {

// An opaque noise source of width x height.
[[nodiscard]] BgraBitmap Make_noise(int32_t width, int32_t height) {
    BgraBitmap bitmap{.width_px = width,
                      .height_px = height,
                      .row_bytes = width * 4,
                      .premultiplied_bgra =
                          std::vector<uint8_t>(static_cast<size_t>(width) * 4u *
                                               static_cast<size_t>(height))};
    constexpr uint32_t multiplier = 2654435761u;
    for (size_t at = 0; at < bitmap.premultiplied_bgra.size(); ++at) {
        bitmap.premultiplied_bgra[at] =
            (at % 4u) == 3u
                ? uint8_t{255}
                : static_cast<uint8_t>((static_cast<uint32_t>(at) * multiplier) >> 24u);
    }
    return bitmap;
}

// The rect of bitmap as its own bitmap.
[[nodiscard]] BgraBitmap Cut(BgraBitmap const &bitmap, RectPx rect) {
    BgraBitmap cut{.width_px = rect.Width(),
                   .height_px = rect.Height(),
                   .row_bytes = rect.Width() * 4,
                   .premultiplied_bgra =
                       std::vector<uint8_t>(static_cast<size_t>(rect.Width()) * 4u *
                                            static_cast<size_t>(rect.Height()))};
    for (int32_t y = 0; y < rect.Height(); ++y) {
        for (int32_t x = 0; x < rect.Width() * 4; ++x) {
            cut.premultiplied_bgra[Byte_offset(y, cut.row_bytes, x)] =
                bitmap.premultiplied_bgra[Byte_offset((rect.top + y), bitmap.row_bytes,
                                                      rect.left * 4 + x)];
        }
    }
    return cut;
}

// source with every pixel outside present made transparent (no source under it), as
// Build_obfuscate_source leaves the part of an obfuscate outside the capture.
[[nodiscard]] BgraBitmap Keep_only(BgraBitmap source, RectPx present) {
    for (int32_t y = 0; y < source.height_px; ++y) {
        for (int32_t x = 0; x < source.width_px; ++x) {
            if (!present.Contains({x, y})) {
                for (int32_t c = 0; c < 4; ++c) {
                    source.premultiplied_bgra[Byte_offset(y, source.row_bytes,
                                                          x * 4 + c)] = 0;
                }
            }
        }
    }
    return source;
}

// Inside present, raster must equal expected; outside, every byte must be 0.
void Expect_inside_matches(BgraBitmap const &raster, RectPx present,
                           BgraBitmap const &expected) {
    ASSERT_TRUE(raster.Is_valid());
    for (int32_t y = 0; y < raster.height_px; ++y) {
        for (int32_t x = 0; x < raster.width_px; ++x) {
            for (int32_t c = 0; c < 4; ++c) {
                uint8_t const actual = raster.premultiplied_bgra[Byte_offset(
                    y, raster.row_bytes, x * 4 + c)];
                if (present.Contains({x, y})) {
                    uint8_t const want = expected.premultiplied_bgra[Byte_offset(
                        (y - present.top), expected.row_bytes,
                        (x - present.left) * 4 + c)];
                    ASSERT_EQ(actual, want) << "x=" << x << " y=" << y << " c=" << c;
                } else {
                    ASSERT_EQ(actual, 0) << "x=" << x << " y=" << y << " c=" << c;
                }
            }
        }
    }
}

} // namespace

// An obfuscate that reaches past the capture (dragged off an edge) has no source for
// that part. It must not fail, must not average a fill colour in, and must draw
// nothing there; inside the capture it pixelates what is there.
TEST(obfuscate_raster, PartWithNoSourceStaysTransparent_RightAndBottom) {
    constexpr int32_t block = 8;
    BgraBitmap const source = Make_noise(40, 30);
    // The capture ends inside the obfuscate, off a block boundary.
    RectPx const present = RectPx::From_ltrb(0, 0, 27, 19);
    BgraBitmap const raster = Rasterize_obfuscate(Keep_only(source, present), block);
    // The grid is anchored at the obfuscate's top-left, as for the clipped area.
    Expect_inside_matches(raster, present,
                          Rasterize_obfuscate(Cut(source, present), block));
}

TEST(obfuscate_raster, PartWithNoSourceStaysTransparent_LeftAndTopOnTheGrid) {
    constexpr int32_t block = 8;
    BgraBitmap const source = Make_noise(40, 30);
    RectPx const present = RectPx::From_ltrb(16, 8, 40, 30);
    BgraBitmap const raster = Rasterize_obfuscate(Keep_only(source, present), block);
    Expect_inside_matches(raster, present,
                          Rasterize_obfuscate(Cut(source, present), block));
}

TEST(obfuscate_raster, PartWithNoSourceKeepsTheGridAnchoredAtTheObfuscate) {
    constexpr int32_t block = 8;
    BgraBitmap const source = Make_noise(24, 16);
    // The capture starts 3 px in: the first block column averages only its 5
    // present pixels, and the next blocks sit where they would with no clip.
    RectPx const present = RectPx::From_ltrb(3, 0, 24, 16);
    BgraBitmap const raster = Rasterize_obfuscate(Keep_only(source, present), block);
    BgraBitmap const full = Rasterize_obfuscate(source, block);
    for (int32_t y = 0; y < 16; ++y) {
        for (int32_t x = 0; x < 24; ++x) {
            size_t const at = Byte_offset(y, raster.row_bytes, x * 4);
            if (x < 3) {
                EXPECT_EQ(raster.premultiplied_bgra[at + 3u], 0);
            } else if (x >= block) {
                // Whole blocks: the same as with the source all there.
                EXPECT_EQ(raster.premultiplied_bgra[at], full.premultiplied_bgra[at]);
                EXPECT_EQ(raster.premultiplied_bgra[at + 3u], 255);
            } else {
                // The partial block: the average of its present pixels only.
                uint64_t sum = 0;
                uint64_t count = 0;
                int32_t const cell_top = (y / block) * block;
                for (int32_t sy = cell_top; sy < cell_top + block; ++sy) {
                    for (int32_t sx = 3; sx < block; ++sx) {
                        sum += source.premultiplied_bgra[Byte_offset(
                            sy, source.row_bytes, sx * 4)];
                        ++count;
                    }
                }
                EXPECT_EQ(raster.premultiplied_bgra[at],
                          static_cast<uint8_t>(sum / count));
                EXPECT_EQ(raster.premultiplied_bgra[at + 3u], 255);
            }
        }
    }
}

TEST(obfuscate_raster, PartWithNoSourceStaysTransparent_Blur) {
    BgraBitmap const source = Make_noise(40, 30);
    RectPx const present = RectPx::From_ltrb(5, 4, 33, 30);
    BgraBitmap const raster = Rasterize_obfuscate(Keep_only(source, present), 1);
    Expect_inside_matches(raster, present,
                          Rasterize_obfuscate(Cut(source, present), 1));
}

TEST(obfuscate_raster, NoSourceAtAllDrawsNothing) {
    BgraBitmap const source = Make_noise(12, 10);
    BgraBitmap const raster =
        Rasterize_obfuscate(Keep_only(source, RectPx::From_ltrb(0, 0, 0, 0)), 4);
    ASSERT_TRUE(raster.Is_valid());
    EXPECT_TRUE(std::ranges::all_of(raster.premultiplied_bgra,
                                    [](uint8_t value) { return value == 0; }));
}

TEST(obfuscate_raster, BlurMode_MatchesDirectReferenceWithPaddedRowBytes) {
    constexpr int32_t width = 27;
    constexpr int32_t height = 25;
    constexpr int32_t row_padding = 16;
    constexpr int32_t blur_radius = kObfuscateBlurRadiusPx;
    constexpr int32_t blur_pass_pairs = 2;

    BgraBitmap const packed = Make_noise(width, height);
    BgraBitmap padded{
        .width_px = width,
        .height_px = height,
        .row_bytes = width * 4 + row_padding,
        .premultiplied_bgra = std::vector<uint8_t>(
            static_cast<size_t>(width * 4 + row_padding) * static_cast<size_t>(height),
            0xAAu),
    };
    for (int32_t y = 0; y < height; ++y) {
        std::copy_n(packed.premultiplied_bgra.begin() +
                        static_cast<ptrdiff_t>(Byte_offset(y, packed.row_bytes, 0)),
                    static_cast<size_t>(width) * 4u,
                    padded.premultiplied_bgra.begin() +
                        static_cast<ptrdiff_t>(Byte_offset(y, padded.row_bytes, 0)));
    }

    // Direct reference: 2 horizontal+vertical truncated-window box blur pairs.
    std::vector<uint8_t> ref = packed.premultiplied_bgra;
    std::vector<uint8_t> tmp(ref.size(), 0);
    int32_t const stride = width * 4;
    for (int32_t pass = 0; pass < blur_pass_pairs; ++pass) {
        for (int32_t y = 0; y < height; ++y) {
            for (int32_t x = 0; x < width; ++x) {
                int32_t const start_x = std::max(0, x - blur_radius);
                int32_t const end_x = std::min(width - 1, x + blur_radius);
                uint64_t const count = static_cast<uint64_t>(end_x - start_x) + 1u;
                uint64_t b = 0;
                uint64_t g = 0;
                uint64_t r = 0;
                for (int32_t sx = start_x; sx <= end_x; ++sx) {
                    size_t const off = Byte_offset(y, stride, sx * 4);
                    b += ref[off];
                    g += ref[off + 1u];
                    r += ref[off + 2u];
                }
                size_t const dst = Byte_offset(y, stride, x * 4);
                tmp[dst] = static_cast<uint8_t>(b / count);
                tmp[dst + 1u] = static_cast<uint8_t>(g / count);
                tmp[dst + 2u] = static_cast<uint8_t>(r / count);
                tmp[dst + 3u] = 255u;
            }
        }
        for (int32_t y = 0; y < height; ++y) {
            int32_t const start_y = std::max(0, y - blur_radius);
            int32_t const end_y = std::min(height - 1, y + blur_radius);
            uint64_t const count = static_cast<uint64_t>(end_y - start_y) + 1u;
            for (int32_t x = 0; x < width; ++x) {
                uint64_t b = 0;
                uint64_t g = 0;
                uint64_t r = 0;
                for (int32_t sy = start_y; sy <= end_y; ++sy) {
                    size_t const off = Byte_offset(sy, stride, x * 4);
                    b += tmp[off];
                    g += tmp[off + 1u];
                    r += tmp[off + 2u];
                }
                size_t const dst = Byte_offset(y, stride, x * 4);
                ref[dst] = static_cast<uint8_t>(b / count);
                ref[dst + 1u] = static_cast<uint8_t>(g / count);
                ref[dst + 2u] = static_cast<uint8_t>(r / count);
                ref[dst + 3u] = 255u;
            }
        }
    }

    BgraBitmap const actual = Rasterize_obfuscate(padded, 1);
    ASSERT_TRUE(actual.Is_valid());
    ASSERT_EQ(actual.width_px, width);
    ASSERT_EQ(actual.height_px, height);
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width * 4; ++x) {
            ASSERT_EQ(actual.premultiplied_bgra[Byte_offset(y, actual.row_bytes, x)],
                      ref[Byte_offset(y, stride, x)])
                << "y=" << y << " byte=" << x;
        }
    }
}

TEST(obfuscate_raster, SameObfuscateRaster_RejectsOtherDimensions) {
    // The same bytes read as 2x1 or 1x2 are different rasters.
    ObfuscateAnnotation annotation{};
    Set_obfuscate_raster(annotation,
                         Make_bitmap(2, 1, {RGB(10, 20, 30), RGB(40, 50, 60)}));
    ObfuscateRasterIdentity const uploaded = Obfuscate_raster_identity(annotation);
    annotation.bitmap_width_px = 1;
    annotation.bitmap_height_px = 2;
    annotation.bitmap_row_bytes = 4;
    EXPECT_FALSE(
        Is_same_obfuscate_raster(uploaded, Obfuscate_raster_identity(annotation)));
}

// A window capture reaching off the desktop leaves the source with a missing corner:
// not a rectangle. Missing pixels stay transparent and are never averaged in.
TEST(obfuscate_raster, PartWithNoSourceThatIsNotARectangle) {
    BgraBitmap const source = Make_noise(24, 16);
    RectPx const missing = RectPx::From_ltrb(12, 0, 24, 8); // the top-right corner
    BgraBitmap holed = source;
    for (int32_t y = missing.top; y < missing.bottom; ++y) {
        for (int32_t x = missing.left; x < missing.right; ++x) {
            for (int32_t c = 0; c < 4; ++c) {
                holed.premultiplied_bgra[Byte_offset(y, holed.row_bytes, x * 4 + c)] =
                    0;
            }
        }
    }
    constexpr int32_t block = 8;
    BgraBitmap const pixelated = Rasterize_obfuscate(holed, block);
    BgraBitmap const blurred = Rasterize_obfuscate(holed, 1);
    BgraBitmap const full = Rasterize_obfuscate(source, block);
    for (int32_t y = 0; y < 16; ++y) {
        for (int32_t x = 0; x < 24; ++x) {
            size_t const at = Byte_offset(y, 24 * 4, x * 4);
            if (missing.Contains({x, y})) {
                for (size_t c = 0; c < 4u; ++c) {
                    ASSERT_EQ(pixelated.premultiplied_bgra[at + c], 0);
                    ASSERT_EQ(blurred.premultiplied_bgra[at + c], 0);
                }
                continue;
            }
            ASSERT_EQ(pixelated.premultiplied_bgra[at + 3u], 255);
            ASSERT_EQ(blurred.premultiplied_bgra[at + 3u], 255);
            // Blocks the hole does not reach are as with the whole source; the block
            // it cuts (x 8-15, y 0-7) averages its present half only.
            if (x < 8 || y >= 8) {
                ASSERT_EQ(pixelated.premultiplied_bgra[at],
                          full.premultiplied_bgra[at]);
            } else {
                uint64_t sum = 0;
                for (int32_t sy = 0; sy < 8; ++sy) {
                    for (int32_t sx = 8; sx < 12; ++sx) {
                        sum += source.premultiplied_bgra[Byte_offset(
                            sy, source.row_bytes, sx * 4)];
                    }
                }
                ASSERT_EQ(pixelated.premultiplied_bgra[at],
                          static_cast<uint8_t>(sum / 32u));
            }
        }
    }
}

namespace {

// How a generated source's pixels carry a source under them.
enum class SourceAlpha : uint8_t {
    Opaque,  // alpha 255 everywhere
    Partial, // alpha 1-254: present, not opaque
};

// Which pixels of a generated source have no source under them (all four bytes 0).
enum class SourceHoles : uint8_t {
    None,
    Scattered, // about one pixel in five, anywhere
    Left,      // a rect along an edge, as an obfuscate dragged past it
    Top,
    Right,
    Bottom,
    Corner, // the top-right quarter, as a window capture reaching off the desktop
    All,
};

[[nodiscard]] uint8_t Noise_byte(size_t at, uint32_t seed) noexcept {
    constexpr uint32_t multiplier = 2654435761u;
    return static_cast<uint8_t>(((static_cast<uint32_t>(at) ^ seed) * multiplier) >>
                                24u);
}

[[nodiscard]] bool Is_hole(SourceHoles holes, int32_t x, int32_t y, int32_t width,
                           int32_t height, size_t at, uint32_t seed) noexcept {
    switch (holes) {
    case SourceHoles::None:
        return false;
    case SourceHoles::Scattered:
        return Noise_byte(at + 1u, seed ^ 0x5bd1e995u) < 51u;
    case SourceHoles::Left:
        return x < width / 3;
    case SourceHoles::Top:
        return y < height / 3;
    case SourceHoles::Right:
        return x >= width - width / 3;
    case SourceHoles::Bottom:
        return y >= height - height / 3;
    case SourceHoles::Corner:
        return x >= width / 2 && y < height / 2;
    case SourceHoles::All:
        return true;
    }
    return false;
}

// A noise source of width x height, rows row_bytes apart (padding bytes are noise).
[[nodiscard]] BgraBitmap Make_source(int32_t width, int32_t height, int32_t row_bytes,
                                     SourceAlpha alpha, SourceHoles holes,
                                     uint32_t seed) {
    BgraBitmap bitmap{.width_px = width,
                      .height_px = height,
                      .row_bytes = row_bytes,
                      .premultiplied_bgra =
                          std::vector<uint8_t>(static_cast<size_t>(row_bytes) *
                                               static_cast<size_t>(height))};
    for (size_t at = 0; at < bitmap.premultiplied_bgra.size(); ++at) {
        bitmap.premultiplied_bgra[at] = Noise_byte(at, seed);
    }
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            size_t const at = Byte_offset(y, row_bytes, x * 4);
            if (Is_hole(holes, x, y, width, height, at, seed)) {
                for (size_t c = 0; c < 4u; ++c) {
                    bitmap.premultiplied_bgra[at + c] = 0;
                }
                continue;
            }
            bitmap.premultiplied_bgra[at + 3u] =
                alpha == SourceAlpha::Opaque
                    ? uint8_t{255}
                    : static_cast<uint8_t>(1u + Noise_byte(at + 3u, seed) % 254u);
        }
    }
    return bitmap;
}

using Pixel = std::array<uint8_t, 4>;

// The pixelation, written plainly: cells of block x block on a grid anchored at
// (0, 0); each cell's pixels with alpha above 0 take the truncated average of those
// pixels, per channel; every other pixel is 0. One entry per pixel, row by row.
[[nodiscard]] std::vector<Pixel> Reference_pixelate(BgraBitmap const &source,
                                                    int32_t block) {
    std::vector<Pixel> pixels(static_cast<size_t>(source.width_px) *
                              static_cast<size_t>(source.height_px));
    for (int32_t cell_y = 0; cell_y < source.height_px; cell_y += block) {
        for (int32_t cell_x = 0; cell_x < source.width_px; cell_x += block) {
            int32_t const right = std::min(source.width_px, cell_x + block);
            int32_t const bottom = std::min(source.height_px, cell_y + block);
            std::array<uint64_t, 4> sum = {};
            uint64_t count = 0;
            for (int32_t y = cell_y; y < bottom; ++y) {
                for (int32_t x = cell_x; x < right; ++x) {
                    size_t const at = Byte_offset(y, source.row_bytes, x * 4);
                    if (source.premultiplied_bgra[at + 3u] == 0) {
                        continue;
                    }
                    for (size_t c = 0; c < 4u; ++c) {
                        sum[c] += source.premultiplied_bgra[at + c];
                    }
                    ++count;
                }
            }
            for (int32_t y = cell_y; y < bottom; ++y) {
                for (int32_t x = cell_x; x < right; ++x) {
                    size_t const at = Byte_offset(y, source.row_bytes, x * 4);
                    if (source.premultiplied_bgra[at + 3u] == 0) {
                        continue;
                    }
                    Pixel &pixel = pixels[static_cast<size_t>(y) *
                                              static_cast<size_t>(source.width_px) +
                                          static_cast<size_t>(x)];
                    for (size_t c = 0; c < 4u; ++c) {
                        pixel[c] = static_cast<uint8_t>(sum[c] / count);
                    }
                }
            }
        }
    }
    return pixels;
}

// Independent of any reference: a pixel with a source is drawn (alpha above 0), and
// a pixel with none draws nothing (all four bytes 0).
void Expect_only_present_pixels_drawn(BgraBitmap const &source,
                                      BgraBitmap const &raster) {
    ASSERT_TRUE(raster.Is_valid());
    ASSERT_EQ(raster.width_px, source.width_px);
    ASSERT_EQ(raster.height_px, source.height_px);
    for (int32_t y = 0; y < source.height_px; ++y) {
        for (int32_t x = 0; x < source.width_px; ++x) {
            size_t const from = Byte_offset(y, source.row_bytes, x * 4);
            size_t const to = Byte_offset(y, raster.row_bytes, x * 4);
            if (source.premultiplied_bgra[from + 3u] != 0) {
                ASSERT_NE(raster.premultiplied_bgra[to + 3u], 0)
                    << "x=" << x << " y=" << y;
                continue;
            }
            for (size_t c = 0; c < 4u; ++c) {
                ASSERT_EQ(raster.premultiplied_bgra[to + c], 0)
                    << "x=" << x << " y=" << y << " c=" << c;
            }
        }
    }
}

void Expect_matches_reference(BgraBitmap const &raster,
                              std::span<const Pixel> expected) {
    ASSERT_TRUE(raster.Is_valid());
    for (int32_t y = 0; y < raster.height_px; ++y) {
        for (int32_t x = 0; x < raster.width_px; ++x) {
            size_t const at = Byte_offset(y, raster.row_bytes, x * 4);
            Pixel const &want =
                expected[static_cast<size_t>(y) * static_cast<size_t>(raster.width_px) +
                         static_cast<size_t>(x)];
            for (size_t c = 0; c < 4u; ++c) {
                ASSERT_EQ(raster.premultiplied_bgra[at + c], want[c])
                    << "x=" << x << " y=" << y << " c=" << c;
            }
        }
    }
}

struct RasterSize final {
    int32_t width = 0;
    int32_t height = 0;
};

constexpr auto kRasterSizes =
    std::to_array({RasterSize{1, 1}, RasterSize{7, 13}, RasterSize{50, 50},
                   RasterSize{51, 49}, RasterSize{101, 37}});

} // namespace

// Every pixelation path (whole source, holes, a part with no source) against the plain
// reference, byte for byte, including block sizes over the maximum (clamped) and rows
// with padding past the last pixel.
TEST(obfuscate_raster, Pixelate_MatchesThePlainReferenceOnEveryPath) {
    constexpr auto blocks = std::to_array(
        {2, 3, 12, 49, kObfuscateMaxBlockSize, kObfuscateMaxBlockSize + 1, 200});
    constexpr auto paddings = std::to_array({0, 12});
    constexpr auto holes_list =
        std::to_array({SourceHoles::None, SourceHoles::Scattered, SourceHoles::Left,
                       SourceHoles::Top, SourceHoles::Right, SourceHoles::Bottom,
                       SourceHoles::Corner, SourceHoles::All});
    uint32_t seed = 1;
    for (RasterSize const size : kRasterSizes) {
        for (int32_t const padding : paddings) {
            for (SourceAlpha const alpha :
                 {SourceAlpha::Opaque, SourceAlpha::Partial}) {
                for (SourceHoles const holes : holes_list) {
                    BgraBitmap const source =
                        Make_source(size.width, size.height, size.width * 4 + padding,
                                    alpha, holes, seed++);
                    for (int32_t const block : blocks) {
                        SCOPED_TRACE(testing::Message()
                                     << size.width << "x" << size.height << " padding="
                                     << padding << " alpha=" << static_cast<int>(alpha)
                                     << " holes=" << static_cast<int>(holes)
                                     << " block=" << block);
                        BgraBitmap const raster = Rasterize_obfuscate(source, block);
                        Expect_only_present_pixels_drawn(source, raster);
                        Expect_matches_reference(
                            raster, Reference_pixelate(
                                        source, Clamp_obfuscate_block_size(block)));
                    }
                }
            }
        }
    }
}

// The blur (block size 1) draws every pixel with a source and nothing elsewhere, for
// the shapes a capture edge leaves: a missing edge rect or corner.
TEST(obfuscate_raster, BlurMode_DrawsOnlyPixelsWithASource) {
    constexpr auto holes_list = std::to_array(
        {SourceHoles::None, SourceHoles::Left, SourceHoles::Top, SourceHoles::Right,
         SourceHoles::Bottom, SourceHoles::Corner, SourceHoles::All});
    uint32_t seed = 1000;
    for (RasterSize const size : kRasterSizes) {
        for (SourceHoles const holes : holes_list) {
            SCOPED_TRACE(testing::Message() << size.width << "x" << size.height
                                            << " holes=" << static_cast<int>(holes));
            BgraBitmap const source =
                Make_source(size.width, size.height, size.width * 4,
                            SourceAlpha::Opaque, holes, seed++);
            Expect_only_present_pixels_drawn(source, Rasterize_obfuscate(source, 1));
        }
    }
}

TEST(obfuscate_raster, BlurMode_DoesNotLeakOnNarrowPresentProtrusions) {
    constexpr int32_t size = 60;
    BgraBitmap source{
        .width_px = size,
        .height_px = size,
        .row_bytes = size * 4,
        .premultiplied_bgra =
            std::vector<uint8_t>(static_cast<size_t>(size) * 4u * size, 0),
    };
    // Place a 1x1 isolated pixel at the center and a 2x2 corner island: with radius 10
    // and 4 box-blur passes, uint8 intermediate coverage would truncate to 0.
    auto set_opaque = [&](int32_t x, int32_t y, uint8_t b, uint8_t g, uint8_t r) {
        size_t const at = Byte_offset(y, source.row_bytes, x * 4);
        source.premultiplied_bgra[at] = b;
        source.premultiplied_bgra[at + 1u] = g;
        source.premultiplied_bgra[at + 2u] = r;
        source.premultiplied_bgra[at + 3u] = 255u;
    };
    set_opaque(30, 30, 120, 180, 240);
    set_opaque(0, 0, 50, 100, 150);
    set_opaque(1, 0, 50, 100, 150);
    set_opaque(0, 1, 50, 100, 150);
    set_opaque(1, 1, 50, 100, 150);

    BgraBitmap const blurred = Rasterize_obfuscate(source, 1);
    Expect_only_present_pixels_drawn(source, blurred);
    EXPECT_EQ(
        blurred.premultiplied_bgra[Byte_offset(30, blurred.row_bytes, 30 * 4) + 3u],
        255u);
    EXPECT_EQ(blurred.premultiplied_bgra[Byte_offset(0, blurred.row_bytes, 0) + 3u],
              255u);

    Clear_obfuscate_blur_scratch();
    BgraBitmap const after_clear = Rasterize_obfuscate(source, 1);
    EXPECT_EQ(after_clear, blurred);
    Clear_obfuscate_blur_scratch();
}

TEST(obfuscate_raster, BgraBitmapIsValid_RejectsSignedRowBytesOverflow) {
    BgraBitmap overflow_bitmap{
        .width_px = std::numeric_limits<int32_t>::max() / 2,
        .height_px = 1,
        .row_bytes = 4,
        .premultiplied_bgra = std::vector<uint8_t>(4, 255),
    };
    EXPECT_FALSE(overflow_bitmap.Is_valid());
}
