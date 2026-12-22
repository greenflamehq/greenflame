#include "greenflame_core/obfuscate_raster.h"

namespace greenflame::core {

namespace {

constexpr int32_t kChannelsPerPixel = 4;
constexpr size_t kAlphaChannelOffset = 3;
// A pixelate cell sums up to kObfuscateMaxBlockSize squared bytes per channel.
static_assert(static_cast<uint64_t>(kObfuscateMaxBlockSize) * kObfuscateMaxBlockSize *
                  std::numeric_limits<uint8_t>::max() <=
              std::numeric_limits<uint32_t>::max());

[[nodiscard]] int32_t Bytes_per_row(int32_t width_px) noexcept {
    return width_px * kChannelsPerPixel;
}

[[nodiscard]] size_t Pixel_offset(int32_t x, int32_t y, int32_t row_bytes) noexcept {
    return static_cast<size_t>(y) * static_cast<size_t>(row_bytes) +
           static_cast<size_t>(x) * static_cast<size_t>(kChannelsPerPixel);
}

struct BlurScratch {
    // Row-major running column sums for vertical box blur (4 channels per pixel).
    std::vector<uint32_t> col_sums_u32;

    // Double-precision prefix sums, column sums, and float intermediate planes for
    // non-solid holed blur (preserves fractional coverage across all four passes
    // without uint8 truncation to 0).
    std::vector<double> prefix_fb;
    std::vector<double> prefix_fg;
    std::vector<double> prefix_fr;
    std::vector<double> prefix_fa;
    std::vector<double> col_sums_f;
    std::vector<float> float_horizontal;
    std::vector<float> float_vertical;

    // Intermediate pixel buffers for the four-pass blur pipeline.
    BgraBitmap horizontal;
    BgraBitmap vertical;
};

constexpr uint32_t kMaxReciprocalDivisor = 4096u;
constexpr unsigned kReciprocalShift = 32u;

[[nodiscard]] constexpr uint64_t Reciprocal_for_count(uint32_t count) noexcept {
    return ((uint64_t{1} << kReciprocalShift) + static_cast<uint64_t>(count) - 1ull) /
           static_cast<uint64_t>(count);
}

[[nodiscard]] constexpr uint8_t Divide_sum_u8(uint32_t sum, uint32_t count,
                                              uint64_t recip) noexcept {
    if (count == 1u) {
        return static_cast<uint8_t>(sum);
    }
    if (count < kMaxReciprocalDivisor) {
        return static_cast<uint8_t>((static_cast<uint64_t>(sum) * recip) >>
                                    kReciprocalShift);
    }
    return static_cast<uint8_t>(sum / count);
}

template <typename T> void Secure_zero_and_release(std::vector<T> &vec) noexcept {
    try {
        if (vec.capacity() > vec.size()) {
            vec.resize(vec.capacity());
        }
    } catch (...) {
        // Best effort: still wipe initialized elements below.
    }
    if (!vec.empty()) {
        CLANG_WARN_IGNORE_PUSH("-Wunsafe-buffer-usage-in-container")
        std::span<volatile uint8_t> const bytes(
            reinterpret_cast<volatile uint8_t *>(vec.data()), vec.size() * sizeof(T));
        CLANG_WARN_IGNORE_POP()
        for (volatile uint8_t &byte : bytes) {
            byte = 0;
        }
    }
    vec.clear();
    vec.shrink_to_fit();
}

[[nodiscard]] BlurScratch &Get_blur_scratch() noexcept {
    // The scratch buffer is intentionally never destroyed at thread exit: it holds
    // no OS handles, only heap memory, and tearing it down at exit has no value.
    CLANG_WARN_IGNORE_PUSH("-Wexit-time-destructors")
    thread_local BlurScratch scratch;
    CLANG_WARN_IGNORE_POP()
    return scratch;
}

void Box_blur_horizontal(BgraBitmap const &source, int32_t radius,
                         BgraBitmap &destination) {
    destination.width_px = source.width_px;
    destination.height_px = source.height_px;
    destination.row_bytes = source.row_bytes;
    destination.premultiplied_bgra.resize(source.premultiplied_bgra.size());

    if (!source.Is_valid() || radius <= 0) {
        destination = source;
        return;
    }

    int32_t const width = source.width_px;
    int32_t const height = source.height_px;
    size_t const src_stride = static_cast<size_t>(source.row_bytes);
    size_t const dst_stride = static_cast<size_t>(destination.row_bytes);
    size_t const row_bytes_used = static_cast<size_t>(Bytes_per_row(width));
    std::span<const uint8_t> const src_all = source.premultiplied_bgra;
    std::span<uint8_t> const dst_all = destination.premultiplied_bgra;
    int32_t const init_end = std::min(width - 1, radius);
    int32_t const interior_start = std::min(width, radius + 1);
    int32_t const interior_end = std::max(interior_start, width - radius);
    uint32_t const full_count = static_cast<uint32_t>(radius) * 2u + 1u;
    uint64_t const full_recip = Reciprocal_for_count(full_count);

    for (int32_t y = 0; y < height; ++y) {
        std::span<const uint8_t> const src_row =
            src_all.subspan(static_cast<size_t>(y) * src_stride, row_bytes_used);
        std::span<uint8_t> const dst_row =
            dst_all.subspan(static_cast<size_t>(y) * dst_stride, row_bytes_used);

        std::array<uint32_t, kChannelsPerPixel> sum = {};
        for (int32_t x = 0; x <= init_end; ++x) {
            size_t const at = static_cast<size_t>(x) * kChannelsPerPixel;
            for (size_t c = 0; c < kChannelsPerPixel; ++c) {
                sum[c] += src_row[at + c];
            }
        }

        auto write_edge_pixel = [&](int32_t x) noexcept {
            if (x > 0) {
                if (x + radius < width) {
                    size_t const add_at =
                        static_cast<size_t>(x + radius) * kChannelsPerPixel;
                    for (size_t c = 0; c < kChannelsPerPixel; ++c) {
                        sum[c] += src_row[add_at + c];
                    }
                }
                if (x - radius - 1 >= 0) {
                    size_t const sub_at =
                        static_cast<size_t>(x - radius - 1) * kChannelsPerPixel;
                    for (size_t c = 0; c < kChannelsPerPixel; ++c) {
                        sum[c] -= src_row[sub_at + c];
                    }
                }
            }
            int32_t const start_x = std::max(0, x - radius);
            int32_t const end_x = std::min(width - 1, x + radius);
            uint32_t const count = static_cast<uint32_t>(end_x - start_x) + 1u;
            uint64_t const recip = Reciprocal_for_count(count);
            size_t const out_at = static_cast<size_t>(x) * kChannelsPerPixel;
            for (size_t c = 0; c < kChannelsPerPixel; ++c) {
                dst_row[out_at + c] = Divide_sum_u8(sum[c], count, recip);
            }
        };

        for (int32_t x = 0; x < interior_start; ++x) {
            write_edge_pixel(x);
        }
        for (int32_t x = interior_start; x < interior_end; ++x) {
            size_t const add_at = static_cast<size_t>(x + radius) * kChannelsPerPixel;
            size_t const sub_at =
                static_cast<size_t>(x - radius - 1) * kChannelsPerPixel;
            size_t const out_at = static_cast<size_t>(x) * kChannelsPerPixel;
            for (size_t c = 0; c < kChannelsPerPixel; ++c) {
                sum[c] = sum[c] + src_row[add_at + c] - src_row[sub_at + c];
                dst_row[out_at + c] = Divide_sum_u8(sum[c], full_count, full_recip);
            }
        }
        for (int32_t x = interior_end; x < width; ++x) {
            write_edge_pixel(x);
        }
    }
}

void Box_blur_vertical(BgraBitmap const &source, int32_t radius,
                       BgraBitmap &destination) {
    destination.width_px = source.width_px;
    destination.height_px = source.height_px;
    destination.row_bytes = source.row_bytes;
    destination.premultiplied_bgra.resize(source.premultiplied_bgra.size());

    if (!source.Is_valid() || radius <= 0) {
        destination = source;
        return;
    }

    int32_t const width = source.width_px;
    int32_t const height = source.height_px;
    size_t const src_stride = static_cast<size_t>(source.row_bytes);
    size_t const dst_stride = static_cast<size_t>(destination.row_bytes);
    size_t const row_bytes_used = static_cast<size_t>(Bytes_per_row(width));
    std::span<const uint8_t> const src_all = source.premultiplied_bgra;
    std::span<uint8_t> const dst_all = destination.premultiplied_bgra;

    BlurScratch &scratch = Get_blur_scratch();
    if (scratch.col_sums_u32.size() < row_bytes_used) {
        scratch.col_sums_u32.resize(row_bytes_used);
    }
    std::span<uint32_t> const col_sums =
        std::span(scratch.col_sums_u32).first(row_bytes_used);
    std::ranges::fill(col_sums, 0u);

    int32_t const init_end = std::min(height - 1, radius);
    for (int32_t row = 0; row <= init_end; ++row) {
        std::span<const uint8_t> const src_row =
            src_all.subspan(static_cast<size_t>(row) * src_stride, row_bytes_used);
        for (size_t i = 0; i < row_bytes_used; ++i) {
            col_sums[i] += src_row[i];
        }
    }

    for (int32_t y = 0; y < height; ++y) {
        int32_t const start_y = std::max(0, y - radius);
        int32_t const end_y = std::min(height - 1, y + radius);
        uint32_t const count = static_cast<uint32_t>(end_y - start_y) + 1u;
        uint64_t const recip = Reciprocal_for_count(count);
        std::span<uint8_t> const dst_row =
            dst_all.subspan(static_cast<size_t>(y) * dst_stride, row_bytes_used);

        bool const has_add = (y > 0) && (y + radius < height);
        bool const has_sub = (y > 0) && (y - radius - 1 >= 0);

        if (has_add && has_sub) {
            std::span<const uint8_t> const add_row = src_all.subspan(
                static_cast<size_t>(y + radius) * src_stride, row_bytes_used);
            std::span<const uint8_t> const sub_row = src_all.subspan(
                static_cast<size_t>(y - radius - 1) * src_stride, row_bytes_used);
            if (count == 1u) {
                for (size_t i = 0; i < row_bytes_used; ++i) {
                    uint32_t const s = col_sums[i] + add_row[i] - sub_row[i];
                    col_sums[i] = s;
                    dst_row[i] = static_cast<uint8_t>(s);
                }
            } else if (count < kMaxReciprocalDivisor) {
                for (size_t i = 0; i < row_bytes_used; ++i) {
                    uint32_t const s = col_sums[i] + add_row[i] - sub_row[i];
                    col_sums[i] = s;
                    dst_row[i] = static_cast<uint8_t>(
                        (static_cast<uint64_t>(s) * recip) >> kReciprocalShift);
                }
            } else {
                for (size_t i = 0; i < row_bytes_used; ++i) {
                    uint32_t const s = col_sums[i] + add_row[i] - sub_row[i];
                    col_sums[i] = s;
                    dst_row[i] = static_cast<uint8_t>(s / count);
                }
            }
            continue;
        }

        if (has_add) {
            std::span<const uint8_t> const add_row = src_all.subspan(
                static_cast<size_t>(y + radius) * src_stride, row_bytes_used);
            for (size_t i = 0; i < row_bytes_used; ++i) {
                col_sums[i] += add_row[i];
            }
        }
        if (has_sub) {
            std::span<const uint8_t> const sub_row = src_all.subspan(
                static_cast<size_t>(y - radius - 1) * src_stride, row_bytes_used);
            for (size_t i = 0; i < row_bytes_used; ++i) {
                col_sums[i] -= sub_row[i];
            }
        }

        if (count == 1u) {
            for (size_t i = 0; i < row_bytes_used; ++i) {
                dst_row[i] = static_cast<uint8_t>(col_sums[i]);
            }
        } else if (count < kMaxReciprocalDivisor) {
            for (size_t i = 0; i < row_bytes_used; ++i) {
                dst_row[i] = static_cast<uint8_t>(
                    (static_cast<uint64_t>(col_sums[i]) * recip) >> kReciprocalShift);
            }
        } else {
            for (size_t i = 0; i < row_bytes_used; ++i) {
                dst_row[i] = static_cast<uint8_t>(col_sums[i] / count);
            }
        }
    }
}

void Blur_bitmap(BgraBitmap const &source, int32_t radius, BgraBitmap &output) {
    if (!source.Is_valid() || radius <= 0) {
        output = source;
        return;
    }

    BlurScratch &scratch = Get_blur_scratch();
    size_t const pixel_size = source.premultiplied_bgra.size();
    if (scratch.horizontal.premultiplied_bgra.capacity() < pixel_size) {
        scratch.horizontal.premultiplied_bgra.reserve(pixel_size);
    }
    if (scratch.vertical.premultiplied_bgra.capacity() < pixel_size) {
        scratch.vertical.premultiplied_bgra.reserve(pixel_size);
    }

    Box_blur_horizontal(source, radius, scratch.horizontal);
    Box_blur_vertical(scratch.horizontal, radius, scratch.vertical);
    Box_blur_horizontal(scratch.vertical, radius, scratch.horizontal);
    Box_blur_vertical(scratch.horizontal, radius, output);
}

// Pixelates source in blocks of block_size whose grid starts phase_x and phase_y
// pixels before the bitmap's top-left (0 for a grid anchored at it). all_present
// says every pixel of source has alpha above 0, so no pixel is skipped.
[[nodiscard]] BgraBitmap Pixelate_bitmap(BgraBitmap const &source, int32_t block_size,
                                         int32_t phase_x, int32_t phase_y,
                                         bool all_present) {
    BgraBitmap result{};
    result.width_px = source.width_px;
    result.height_px = source.height_px;
    result.row_bytes = source.row_bytes;

    if (!source.Is_valid()) {
        return result;
    }

    int32_t const block = Clamp_obfuscate_block_size(block_size);
    if (block == 1) {
        result.premultiplied_bgra.resize(source.premultiplied_bgra.size());
        Blur_bitmap(source, kObfuscateBlurRadiusPx, result);
        return result;
    }

    result.premultiplied_bgra.resize(source.premultiplied_bgra.size());
    // Local spans, not the vectors: a uint8_t write may alias a vector's own
    // pointer, which would reload it on every pixel.
    std::span<const uint8_t> const from = source.premultiplied_bgra;
    std::span<uint8_t> const to = result.premultiplied_bgra;
    size_t const stride = static_cast<size_t>(source.row_bytes);
    int32_t const width = source.width_px;
    size_t const row_size = static_cast<size_t>(Bytes_per_row(width));

    // One entry per block column; a cell's sums cover all its rows.
    struct CellSum final {
        std::array<uint32_t, kChannelsPerPixel> channels = {};
        uint32_t count = 0;
    };
    size_t const cells = static_cast<size_t>((phase_x + width + block - 1) / block);
    std::vector<CellSum> sums(cells);
    std::vector<std::array<uint8_t, kChannelsPerPixel>> averages(cells);

    for (int32_t cell_y = -phase_y; cell_y < source.height_px; cell_y += block) {
        int32_t const cell_top = std::max(cell_y, 0);
        int32_t const cell_bottom = std::min(source.height_px, cell_y + block);
        std::ranges::fill(sums, CellSum{});

        for (int32_t y = cell_top; y < cell_bottom; ++y) {
            std::span<const uint8_t> const row =
                from.subspan(static_cast<size_t>(y) * stride, row_size);
            size_t cell = 0;
            for (int32_t cell_x = -phase_x; cell_x < width; cell_x += block, ++cell) {
                int32_t const cell_left = std::max(cell_x, 0);
                int32_t const cell_right = std::min(width, cell_x + block);
                CellSum sum = sums[cell];
                for (int32_t x = cell_left; x < cell_right; ++x) {
                    size_t const at = static_cast<size_t>(x) * kChannelsPerPixel;
                    // A pixel with alpha 0 has no source under it: it is left out
                    // of the average and stays transparent.
                    if (!all_present && row[at + kAlphaChannelOffset] == 0) {
                        continue;
                    }
                    for (size_t c = 0; c < sum.channels.size(); ++c) {
                        sum.channels[c] += row[at + c];
                    }
                    ++sum.count;
                }
                sums[cell] = sum;
            }
        }

        for (size_t cell = 0; cell < cells; ++cell) {
            CellSum const &sum = sums[cell];
            for (size_t c = 0; c < sum.channels.size(); ++c) {
                averages[cell][c] =
                    sum.count == 0 ? uint8_t{0}
                                   : static_cast<uint8_t>(sum.channels[c] / sum.count);
            }
        }

        // With every pixel present, each row of the block row is the same: write
        // the first, copy it to the others.
        int32_t const write_bottom = all_present ? cell_top + 1 : cell_bottom;
        for (int32_t y = cell_top; y < write_bottom; ++y) {
            std::span<const uint8_t> const row =
                from.subspan(static_cast<size_t>(y) * stride, row_size);
            std::span<uint8_t> const out =
                to.subspan(static_cast<size_t>(y) * stride, row_size);
            size_t cell = 0;
            for (int32_t cell_x = -phase_x; cell_x < width; cell_x += block, ++cell) {
                if (sums[cell].count == 0) {
                    continue;
                }
                int32_t const cell_left = std::max(cell_x, 0);
                int32_t const cell_right = std::min(width, cell_x + block);
                for (int32_t x = cell_left; x < cell_right; ++x) {
                    size_t const at = static_cast<size_t>(x) * kChannelsPerPixel;
                    if (!all_present && row[at + kAlphaChannelOffset] == 0) {
                        continue;
                    }
                    std::ranges::copy(averages[cell],
                                      out.begin() + static_cast<std::ptrdiff_t>(at));
                }
            }
        }
        if (all_present) {
            std::span<const uint8_t> const first =
                to.subspan(static_cast<size_t>(cell_top) * stride, row_size);
            for (int32_t y = cell_top + 1; y < cell_bottom; ++y) {
                std::ranges::copy(first,
                                  to.subspan(static_cast<size_t>(y) * stride).begin());
            }
        }
    }

    return result;
}

// Where source has pixels with a source under them (alpha not 0): their bounding
// rect, and whether every pixel in it has one. Usually a rect: an obfuscate cut by
// one capture edge. A window capture reaching off the desktop can leave a corner out.
struct PresentPixels final {
    RectPx bounds = {};
    bool solid = false;
};

[[nodiscard]] std::optional<PresentPixels> Present_pixels(BgraBitmap const &source) {
    int32_t left = source.width_px;
    int32_t top = source.height_px;
    int32_t right = 0;
    int32_t bottom = 0;
    size_t count = 0;
    std::span<const uint8_t> const pixels = source.premultiplied_bgra;
    for (int32_t y = 0; y < source.height_px; ++y) {
        std::span<const uint8_t> const row = pixels.subspan(
            static_cast<size_t>(y) * static_cast<size_t>(source.row_bytes),
            static_cast<size_t>(Bytes_per_row(source.width_px)));
        for (int32_t x = 0; x < source.width_px; ++x) {
            if (row[static_cast<size_t>(x) * kChannelsPerPixel + kAlphaChannelOffset] ==
                0) {
                continue;
            }
            ++count;
            left = std::min(left, x);
            top = std::min(top, y);
            right = std::max(right, x + 1);
            bottom = std::max(bottom, y + 1);
        }
    }
    if (right <= left || bottom <= top) {
        return std::nullopt;
    }
    RectPx const bounds = RectPx::From_ltrb(left, top, right, bottom);
    return PresentPixels{
        .bounds = bounds,
        .solid = count == static_cast<size_t>(bounds.Width()) *
                              static_cast<size_t>(bounds.Height()),
    };
}

// Blur with holes (block size 1): each present pixel becomes the average of the
// present pixels around it (the premultiplied blur divided by its own coverage), and
// opaque; a pixel with no source stays transparent. Uses float intermediate planes so
// narrow present protrusions never truncate coverage to 0 and leak unredacted pixels.
void Blur_present_pixels(BgraBitmap const &source, BgraBitmap &result) {
    result.premultiplied_bgra.resize(source.premultiplied_bgra.size());
    if (!source.Is_valid()) {
        return;
    }

    int32_t const width = source.width_px;
    int32_t const height = source.height_px;
    size_t const width_u = static_cast<size_t>(width);
    size_t const height_u = static_cast<size_t>(height);
    if (height_u > std::numeric_limits<size_t>::max() / width_u) {
        return;
    }
    size_t const pixel_count = width_u * height_u;
    if (pixel_count >
        std::numeric_limits<size_t>::max() / static_cast<size_t>(kChannelsPerPixel)) {
        return;
    }
    size_t const float_count = pixel_count * static_cast<size_t>(kChannelsPerPixel);

    BlurScratch &scratch = Get_blur_scratch();
    size_t const required_prefix = std::max(width_u, height_u) + 1u;
    if (scratch.prefix_fb.size() < required_prefix) {
        scratch.prefix_fb.assign(required_prefix, 0.0);
        scratch.prefix_fg.assign(required_prefix, 0.0);
        scratch.prefix_fr.assign(required_prefix, 0.0);
        scratch.prefix_fa.assign(required_prefix, 0.0);
    } else {
        scratch.prefix_fb[0] = 0.0;
        scratch.prefix_fg[0] = 0.0;
        scratch.prefix_fr[0] = 0.0;
        scratch.prefix_fa[0] = 0.0;
    }
    scratch.float_horizontal.resize(float_count);
    scratch.float_vertical.resize(float_count);

    int32_t const radius = kObfuscateBlurRadiusPx;
    auto float_offset = [width_u](int32_t x, int32_t y) noexcept -> size_t {
        return ((static_cast<size_t>(y) * width_u) + static_cast<size_t>(x)) *
               static_cast<size_t>(kChannelsPerPixel);
    };

    // Pass 1 (horizontal): uint8 source -> float_horizontal.
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            size_t const src_at = Pixel_offset(x, y, source.row_bytes);
            size_t const p = static_cast<size_t>(x) + 1u;
            scratch.prefix_fb[p] =
                scratch.prefix_fb[p - 1u] +
                static_cast<double>(source.premultiplied_bgra[src_at]);
            scratch.prefix_fg[p] =
                scratch.prefix_fg[p - 1u] +
                static_cast<double>(source.premultiplied_bgra[src_at + 1u]);
            scratch.prefix_fr[p] =
                scratch.prefix_fr[p - 1u] +
                static_cast<double>(source.premultiplied_bgra[src_at + 2u]);
            scratch.prefix_fa[p] =
                scratch.prefix_fa[p - 1u] +
                static_cast<double>(
                    source.premultiplied_bgra[src_at + kAlphaChannelOffset]);
        }
        for (int32_t x = 0; x < width; ++x) {
            size_t const start_index = static_cast<size_t>(std::max(0, x - radius));
            size_t const end_index =
                static_cast<size_t>(std::min(width - 1, x + radius)) + 1u;
            double const inv_count = 1.0 / static_cast<double>(end_index - start_index);
            size_t const dst_at = float_offset(x, y);
            scratch.float_horizontal[dst_at] = static_cast<float>(
                (scratch.prefix_fb[end_index] - scratch.prefix_fb[start_index]) *
                inv_count);
            scratch.float_horizontal[dst_at + 1u] = static_cast<float>(
                (scratch.prefix_fg[end_index] - scratch.prefix_fg[start_index]) *
                inv_count);
            scratch.float_horizontal[dst_at + 2u] = static_cast<float>(
                (scratch.prefix_fr[end_index] - scratch.prefix_fr[start_index]) *
                inv_count);
            scratch.float_horizontal[dst_at + kAlphaChannelOffset] = static_cast<float>(
                (scratch.prefix_fa[end_index] - scratch.prefix_fa[start_index]) *
                inv_count);
        }
    }

    size_t const row_floats = width_u * static_cast<size_t>(kChannelsPerPixel);
    if (scratch.col_sums_f.size() < row_floats) {
        scratch.col_sums_f.resize(row_floats);
    }

    auto vertical_float_pass = [&](std::span<const float> src,
                                   std::span<float> dst) noexcept {
        std::span<double> const col_sums =
            std::span(scratch.col_sums_f).first(row_floats);
        std::ranges::fill(col_sums, 0.0);

        int32_t const init_end = std::min(height - 1, radius);
        for (int32_t row = 0; row <= init_end; ++row) {
            std::span<const float> const src_row =
                src.subspan(static_cast<size_t>(row) * row_floats, row_floats);
            for (size_t i = 0; i < row_floats; ++i) {
                col_sums[i] += static_cast<double>(src_row[i]);
            }
        }

        for (int32_t y = 0; y < height; ++y) {
            int32_t const start_y = std::max(0, y - radius);
            int32_t const end_y = std::min(height - 1, y + radius);
            double const inv_count = 1.0 / static_cast<double>(end_y - start_y + 1);
            std::span<float> const dst_row =
                dst.subspan(static_cast<size_t>(y) * row_floats, row_floats);

            bool const has_add = (y > 0) && (y + radius < height);
            bool const has_sub = (y > 0) && (y - radius - 1 >= 0);

            if (has_add && has_sub) {
                std::span<const float> const add_row = src.subspan(
                    static_cast<size_t>(y + radius) * row_floats, row_floats);
                std::span<const float> const sub_row = src.subspan(
                    static_cast<size_t>(y - radius - 1) * row_floats, row_floats);
                for (size_t i = 0; i < row_floats; ++i) {
                    double const s = col_sums[i] + static_cast<double>(add_row[i]) -
                                     static_cast<double>(sub_row[i]);
                    col_sums[i] = s;
                    dst_row[i] = static_cast<float>(std::max(0.0, s) * inv_count);
                }
                continue;
            }

            if (has_add) {
                std::span<const float> const add_row = src.subspan(
                    static_cast<size_t>(y + radius) * row_floats, row_floats);
                for (size_t i = 0; i < row_floats; ++i) {
                    col_sums[i] += static_cast<double>(add_row[i]);
                }
            }
            if (has_sub) {
                std::span<const float> const sub_row = src.subspan(
                    static_cast<size_t>(y - radius - 1) * row_floats, row_floats);
                for (size_t i = 0; i < row_floats; ++i) {
                    col_sums[i] -= static_cast<double>(sub_row[i]);
                }
            }
            for (size_t i = 0; i < row_floats; ++i) {
                dst_row[i] = static_cast<float>(std::max(0.0, col_sums[i]) * inv_count);
            }
        }
    };

    auto horizontal_float_pass = [&](std::span<const float> src,
                                     std::span<float> dst) noexcept {
        for (int32_t y = 0; y < height; ++y) {
            for (int32_t x = 0; x < width; ++x) {
                size_t const at = float_offset(x, y);
                size_t const p = static_cast<size_t>(x) + 1u;
                scratch.prefix_fb[p] =
                    scratch.prefix_fb[p - 1u] + static_cast<double>(src[at]);
                scratch.prefix_fg[p] =
                    scratch.prefix_fg[p - 1u] + static_cast<double>(src[at + 1u]);
                scratch.prefix_fr[p] =
                    scratch.prefix_fr[p - 1u] + static_cast<double>(src[at + 2u]);
                scratch.prefix_fa[p] =
                    scratch.prefix_fa[p - 1u] +
                    static_cast<double>(src[at + kAlphaChannelOffset]);
            }
            for (int32_t x = 0; x < width; ++x) {
                size_t const start_index = static_cast<size_t>(std::max(0, x - radius));
                size_t const end_index =
                    static_cast<size_t>(std::min(width - 1, x + radius)) + 1u;
                double const inv_count =
                    1.0 / static_cast<double>(end_index - start_index);
                size_t const dst_at = float_offset(x, y);
                dst[dst_at] = static_cast<float>(
                    (scratch.prefix_fb[end_index] - scratch.prefix_fb[start_index]) *
                    inv_count);
                dst[dst_at + 1u] = static_cast<float>(
                    (scratch.prefix_fg[end_index] - scratch.prefix_fg[start_index]) *
                    inv_count);
                dst[dst_at + 2u] = static_cast<float>(
                    (scratch.prefix_fr[end_index] - scratch.prefix_fr[start_index]) *
                    inv_count);
                dst[dst_at + kAlphaChannelOffset] = static_cast<float>(
                    (scratch.prefix_fa[end_index] - scratch.prefix_fa[start_index]) *
                    inv_count);
            }
        }
    };

    // Passes 2, 3, 4: V -> H -> V into scratch.float_vertical.
    vertical_float_pass(scratch.float_horizontal, scratch.float_vertical);
    horizontal_float_pass(scratch.float_vertical, scratch.float_horizontal);
    vertical_float_pass(scratch.float_horizontal, scratch.float_vertical);

    constexpr uint8_t opaque = 255;
    constexpr float opaque_f = 255.0F;
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            size_t const at = Pixel_offset(x, y, source.row_bytes);
            size_t const out = Pixel_offset(x, y, result.row_bytes);
            if (source.premultiplied_bgra[at + kAlphaChannelOffset] == 0) {
                for (size_t c = 0; c < 4u; ++c) {
                    result.premultiplied_bgra[out + c] = 0;
                }
                continue;
            }
            size_t const f_at = float_offset(x, y);
            float const coverage = scratch.float_vertical[f_at + kAlphaChannelOffset];
            if (coverage > 0.0F && std::isfinite(coverage)) {
                for (size_t c = 0; c < kAlphaChannelOffset; ++c) {
                    float const normalized =
                        (scratch.float_vertical[f_at + c] * opaque_f) / coverage;
                    float const clamped = std::clamp(normalized, 0.0F, opaque_f);
                    result.premultiplied_bgra[out + c] =
                        static_cast<uint8_t>(std::lround(clamped));
                }
            } else {
                for (size_t c = 0; c < kAlphaChannelOffset; ++c) {
                    result.premultiplied_bgra[out + c] =
                        source.premultiplied_bgra[at + c];
                }
            }
            result.premultiplied_bgra[out + kAlphaChannelOffset] = opaque;
        }
    }
}

// Copies rect of from into to, or of to into from's place: rows of rect.Width() pixels.
void Copy_rect(BgraBitmap const &from, RectPx from_rect, BgraBitmap &to,
               RectPx to_rect) {
    size_t const row_size = static_cast<size_t>(Bytes_per_row(from_rect.Width()));
    for (int32_t row = 0; row < from_rect.Height(); ++row) {
        size_t const from_at =
            Pixel_offset(from_rect.left, from_rect.top + row, from.row_bytes);
        size_t const to_at =
            Pixel_offset(to_rect.left, to_rect.top + row, to.row_bytes);
        std::copy_n(from.premultiplied_bgra.begin() +
                        static_cast<std::ptrdiff_t>(from_at),
                    row_size,
                    to.premultiplied_bgra.begin() + static_cast<std::ptrdiff_t>(to_at));
    }
}

} // namespace

bool BgraBitmap::Is_valid() const noexcept {
    if (width_px <= 0 || height_px <= 0 || row_bytes <= 0) {
        return false;
    }
    int64_t const min_row_bytes =
        static_cast<int64_t>(width_px) * static_cast<int64_t>(kChannelsPerPixel);
    if (static_cast<int64_t>(row_bytes) < min_row_bytes) {
        return false;
    }
    size_t const stride = static_cast<size_t>(row_bytes);
    size_t const height = static_cast<size_t>(height_px);
    if (height > std::numeric_limits<size_t>::max() / stride) {
        return false;
    }
    size_t const required_size = stride * height;
    return premultiplied_bgra.size() >= required_size;
}

void Clear_obfuscate_blur_scratch() noexcept {
    BlurScratch &scratch = Get_blur_scratch();
    Secure_zero_and_release(scratch.col_sums_u32);
    Secure_zero_and_release(scratch.prefix_fb);
    Secure_zero_and_release(scratch.prefix_fg);
    Secure_zero_and_release(scratch.prefix_fr);
    Secure_zero_and_release(scratch.prefix_fa);
    Secure_zero_and_release(scratch.col_sums_f);
    Secure_zero_and_release(scratch.float_horizontal);
    Secure_zero_and_release(scratch.float_vertical);
    Secure_zero_and_release(scratch.horizontal.premultiplied_bgra);
    scratch.horizontal.width_px = 0;
    scratch.horizontal.height_px = 0;
    scratch.horizontal.row_bytes = 0;
    Secure_zero_and_release(scratch.vertical.premultiplied_bgra);
    scratch.vertical.width_px = 0;
    scratch.vertical.height_px = 0;
    scratch.vertical.row_bytes = 0;
}

uint64_t Next_shared_pixel_buffer_id() noexcept {
    static std::atomic<uint64_t> next_id{1u};
    return next_id.fetch_add(1u, std::memory_order_relaxed);
}

int32_t Clamp_obfuscate_block_size(int32_t block_size) noexcept {
    return std::clamp(block_size, kObfuscateMinBlockSize, kObfuscateMaxBlockSize);
}

BgraBitmap Rasterize_obfuscate(BgraBitmap const &source, int32_t block_size) {
    if (!source.Is_valid()) {
        return {};
    }
    std::optional<PresentPixels> const present_pixels = Present_pixels(source);
    RectPx const whole = RectPx::From_ltrb(0, 0, source.width_px, source.height_px);
    if (present_pixels.has_value() && present_pixels->solid &&
        present_pixels->bounds == whole) {
        return Pixelate_bitmap(source, block_size, 0, 0, /*all_present=*/true);
    }
    if (present_pixels.has_value() && !present_pixels->solid) {
        // Holes in the present part (rare): the blocks, on their usual grid, skip
        // the missing pixels; the blur averages present pixels only.
        if (Clamp_obfuscate_block_size(block_size) > 1) {
            return Pixelate_bitmap(source, block_size, 0, 0, /*all_present=*/false);
        }
        BgraBitmap result{.width_px = source.width_px,
                          .height_px = source.height_px,
                          .row_bytes = source.row_bytes,
                          .premultiplied_bgra = {}};
        Blur_present_pixels(source, result);
        return result;
    }
    std::optional<RectPx> const present =
        present_pixels.has_value() ? std::optional<RectPx>{present_pixels->bounds}
                                   : std::nullopt;

    // Part of the obfuscate has no source under it: that part stays transparent (it
    // draws nothing), and the rest is pixelated from what exists, on the grid
    // anchored at the obfuscate's top-left. No fill colour is ever averaged in.
    BgraBitmap result{
        .width_px = source.width_px,
        .height_px = source.height_px,
        .row_bytes = Bytes_per_row(source.width_px),
        .premultiplied_bgra =
            std::vector<uint8_t>(static_cast<size_t>(Bytes_per_row(source.width_px)) *
                                     static_cast<size_t>(source.height_px),
                                 0),
    };
    if (!present.has_value()) {
        return result;
    }
    RectPx const part = RectPx::From_ltrb(0, 0, present->Width(), present->Height());
    BgraBitmap inside{
        .width_px = part.Width(),
        .height_px = part.Height(),
        .row_bytes = Bytes_per_row(part.Width()),
        .premultiplied_bgra =
            std::vector<uint8_t>(static_cast<size_t>(Bytes_per_row(part.Width())) *
                                 static_cast<size_t>(part.Height())),
    };
    Copy_rect(source, *present, inside, part);
    int32_t const block = Clamp_obfuscate_block_size(block_size);
    BgraBitmap const raster =
        Pixelate_bitmap(inside, block_size, present->left % block, present->top % block,
                        /*all_present=*/true);
    Copy_rect(raster, part, result, *present);
    return result;
}

uint64_t Hash_raster_pixels(std::span<const uint8_t> pixels) noexcept {
    // FNV-1a's offset basis, then per 8-byte word a multiply by the 64-bit golden
    // ratio and a fold: cheap next to building the raster it hashes.
    constexpr uint64_t offset_basis = 14695981039346656037ull;
    constexpr uint64_t multiplier = 0x9E3779B97F4A7C15ull;
    constexpr unsigned fold_shift = 32;
    constexpr size_t word_bytes = sizeof(uint64_t);
    uint64_t hash = offset_basis ^ static_cast<uint64_t>(pixels.size());
    size_t at = 0;
    for (; at + word_bytes <= pixels.size(); at += word_bytes) {
        uint64_t word = 0;
        std::span<const uint8_t> const bytes = pixels.subspan(at, word_bytes);
        std::copy_n(bytes.begin(), word_bytes, reinterpret_cast<uint8_t *>(&word));
        hash = (hash ^ word) * multiplier;
        hash ^= hash >> fold_shift;
    }
    for (; at < pixels.size(); ++at) {
        hash = (hash ^ pixels[at]) * multiplier;
        hash ^= hash >> fold_shift;
    }
    return hash == 0 ? 1 : hash;
}

void Set_obfuscate_raster(ObfuscateAnnotation &annotation, BgraBitmap raster) noexcept {
    annotation.bitmap_width_px = raster.width_px;
    annotation.bitmap_height_px = raster.height_px;
    annotation.bitmap_row_bytes = raster.row_bytes;
    annotation.raster_hash = Hash_raster_pixels(raster.premultiplied_bgra);
    annotation.premultiplied_bgra.Assign(std::move(raster.premultiplied_bgra));
}

ObfuscateRasterIdentity
Obfuscate_raster_identity(ObfuscateAnnotation const &annotation) noexcept {
    return ObfuscateRasterIdentity{
        .data = annotation.premultiplied_bgra.Data(),
        .size = annotation.premultiplied_bgra.Size(),
        .width_px = annotation.bitmap_width_px,
        .height_px = annotation.bitmap_height_px,
        .hash = annotation.raster_hash,
    };
}

bool Is_same_obfuscate_raster(ObfuscateRasterIdentity uploaded,
                              ObfuscateRasterIdentity current) noexcept {
    return current.hash != 0 && uploaded == current;
}

} // namespace greenflame::core
