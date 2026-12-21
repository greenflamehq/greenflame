#include "win/window_query.h"

namespace greenflame {

namespace {

[[nodiscard]] bool Is_empty_rect(RECT const &rect) noexcept {
    return rect.left >= rect.right || rect.top >= rect.bottom;
}

class ScopedRegion final {
  public:
    explicit ScopedRegion(HRGN handle = nullptr) noexcept : handle_(handle) {}
    ~ScopedRegion() {
        if (handle_ != nullptr) {
            DeleteObject(handle_);
        }
    }

    ScopedRegion(ScopedRegion const &) = delete;
    ScopedRegion &operator=(ScopedRegion const &) = delete;

    [[nodiscard]] HRGN Get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

  private:
    HRGN handle_ = nullptr;
};

[[nodiscard]] bool Is_window_cloaked(HWND hwnd) noexcept {
    DWORD cloaked = 0;
    HRESULT const hr =
        DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    return SUCCEEDED(hr) && cloaked != 0;
}

[[nodiscard]] bool Try_get_window_bounds(HWND hwnd, RECT &out_rect) noexcept {
    HRESULT const hr = DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS,
                                             &out_rect, sizeof(out_rect));
    if (!SUCCEEDED(hr)) {
        if (GetWindowRect(hwnd, &out_rect) == 0) {
            return false;
        }
    }
    return !Is_empty_rect(out_rect);
}

[[nodiscard]] bool Is_visible_top_level_window(HWND hwnd) noexcept {
    return IsWindow(hwnd) != 0 && IsWindowVisible(hwnd) != 0 &&
           GetParent(hwnd) == nullptr && IsIconic(hwnd) == 0 &&
           !Is_window_cloaked(hwnd);
}

void Merge_segments(std::vector<greenflame::core::SnapEdgeSegmentPx> &segments) {
    std::sort(segments.begin(), segments.end(),
              [](greenflame::core::SnapEdgeSegmentPx const &lhs,
                 greenflame::core::SnapEdgeSegmentPx const &rhs) {
                  if (lhs.line != rhs.line) {
                      return lhs.line < rhs.line;
                  }
                  if (lhs.span_start != rhs.span_start) {
                      return lhs.span_start < rhs.span_start;
                  }
                  return lhs.span_end < rhs.span_end;
              });

    std::vector<greenflame::core::SnapEdgeSegmentPx> merged;
    merged.reserve(segments.size());
    for (greenflame::core::SnapEdgeSegmentPx segment : segments) {
        segment = segment.Normalized();
        if (segment.Is_empty()) {
            continue;
        }
        if (merged.empty() || merged.back().line != segment.line ||
            merged.back().span_end < segment.span_start) {
            merged.push_back(segment);
            continue;
        }
        merged.back().span_end = std::max(merged.back().span_end, segment.span_end);
    }
    segments = std::move(merged);
}

void Collect_region_rects(HRGN region, std::vector<std::byte> &scratch_buffer,
                          std::vector<RECT> &out) {
    out.clear();
    DWORD const bytes = GetRegionData(region, 0, nullptr);
    size_t const header_bytes = offsetof(RGNDATA, Buffer);
    if (bytes < header_bytes) {
        return;
    }

    if (scratch_buffer.size() < bytes) {
        scratch_buffer.resize(bytes);
    }

    CLANG_WARN_IGNORE_PUSH("-Wunsafe-buffer-usage")
    RGNDATA *const data = reinterpret_cast<RGNDATA *>(scratch_buffer.data());
    CLANG_WARN_IGNORE_POP()
    if (GetRegionData(region, bytes, data) == 0) {
        return;
    }

    size_t const available_rect_count =
        (static_cast<size_t>(bytes) - header_bytes) / sizeof(RECT);
    size_t const rect_count =
        std::min(static_cast<size_t>(data->rdh.nCount), available_rect_count);
    out.resize(rect_count);
    std::copy_n(reinterpret_cast<RECT const *>(data->Buffer), rect_count, out.begin());
}

struct StripScratch final {
    StripScratch() = default;
    StripScratch(StripScratch const &) = delete;
    StripScratch &operator=(StripScratch const &) = delete;

    ScopedRegion strip_rgn{CreateRectRgn(0, 0, 0, 0)};
    ScopedRegion inter_rgn{CreateRectRgn(0, 0, 0, 0)};
    std::vector<std::byte> region_data_buffer = {};
    std::vector<RECT> region_rects = {};
    std::vector<greenflame::core::SnapEdgeSegmentPx> segments = {};
};

void Append_edge_segments_from_strip(
    HRGN visible_region, RECT const &strip_rect, bool vertical, int32_t line,
    StripScratch &scratch, std::vector<greenflame::core::SnapEdgeSegmentPx> &out) {
    if (visible_region == nullptr || Is_empty_rect(strip_rect) || !scratch.strip_rgn ||
        !scratch.inter_rgn) {
        return;
    }

    if (SetRectRgn(scratch.strip_rgn.Get(), strip_rect.left, strip_rect.top,
                   strip_rect.right, strip_rect.bottom) == 0) {
        return;
    }

    int const result = CombineRgn(scratch.inter_rgn.Get(), visible_region,
                                  scratch.strip_rgn.Get(), RGN_AND);
    if (result == ERROR || result == NULLREGION) {
        return;
    }

    Collect_region_rects(scratch.inter_rgn.Get(), scratch.region_data_buffer,
                         scratch.region_rects);
    scratch.segments.clear();
    scratch.segments.reserve(scratch.region_rects.size());
    for (RECT const &rect : scratch.region_rects) {
        if (vertical) {
            scratch.segments.push_back({line, static_cast<int32_t>(rect.top),
                                        static_cast<int32_t>(rect.bottom)});
        } else {
            scratch.segments.push_back({line, static_cast<int32_t>(rect.left),
                                        static_cast<int32_t>(rect.right)});
        }
    }

    Merge_segments(scratch.segments);
    out.insert(out.end(), scratch.segments.begin(), scratch.segments.end());
}

void Append_visible_window_snap_edges(RECT const &window_rect, HRGN visible_region,
                                      StripScratch &scratch,
                                      greenflame::core::SnapEdges &out) {
    RECT const left_strip = {window_rect.left, window_rect.top, window_rect.left + 1,
                             window_rect.bottom};
    RECT const right_strip = {window_rect.right - 1, window_rect.top, window_rect.right,
                              window_rect.bottom};
    RECT const top_strip = {window_rect.left, window_rect.top, window_rect.right,
                            window_rect.top + 1};
    RECT const bottom_strip = {window_rect.left, window_rect.bottom - 1,
                               window_rect.right, window_rect.bottom};

    Append_edge_segments_from_strip(visible_region, left_strip, true,
                                    static_cast<int32_t>(window_rect.left), scratch,
                                    out.vertical);
    Append_edge_segments_from_strip(visible_region, right_strip, true,
                                    static_cast<int32_t>(window_rect.right), scratch,
                                    out.vertical);
    Append_edge_segments_from_strip(visible_region, top_strip, false,
                                    static_cast<int32_t>(window_rect.top), scratch,
                                    out.horizontal);
    Append_edge_segments_from_strip(visible_region, bottom_strip, false,
                                    static_cast<int32_t>(window_rect.bottom), scratch,
                                    out.horizontal);
}

// EnumWindows takes a safe kernel Z-order snapshot (unlike GetWindow(GW_HWNDNEXT)
// loops which can spin indefinitely when Z-order mutates concurrently).
template <typename Callback> void Enumerate_top_level_windows(Callback &&callback) {
    auto *const cb_ptr = &callback;
    (void)EnumWindows(
        [](HWND hwnd, LPARAM lparam) noexcept -> BOOL {
            auto *const fn = reinterpret_cast<Callback *>(lparam);
            return (*fn)(hwnd) ? TRUE : FALSE;
        },
        reinterpret_cast<LPARAM>(cb_ptr));
}

} // namespace

bool Is_window_excluded_from_capture(HWND hwnd) noexcept {
    DWORD affinity = WDA_NONE;
    return GetWindowDisplayAffinity(hwnd, &affinity) != 0 &&
           affinity == WDA_EXCLUDEFROMCAPTURE;
}

std::optional<HWND> Win32WindowQuery::Get_window_under_cursor(POINT screen_pt,
                                                              HWND exclude_hwnd) const {
    bool passed_exclude = (exclude_hwnd == nullptr);
    std::optional<HWND> found = std::nullopt;
    Enumerate_top_level_windows([&](HWND hwnd) noexcept -> bool {
        if (!passed_exclude) {
            if (hwnd == exclude_hwnd) {
                passed_exclude = true;
            }
            return true;
        }
        RECT rect{};
        if (Is_visible_top_level_window(hwnd) &&
            !Is_window_excluded_from_capture(hwnd) &&
            Try_get_window_bounds(hwnd, rect) && PtInRect(&rect, screen_pt)) {
            found = hwnd;
            return false;
        }
        return true;
    });
    return found;
}

std::optional<greenflame::core::RectPx>
Win32WindowQuery::Get_window_rect(HWND hwnd) const {
    if (hwnd == nullptr || !Is_visible_top_level_window(hwnd)) {
        return std::nullopt;
    }

    RECT rect{};
    if (!Try_get_window_bounds(hwnd, rect)) {
        return std::nullopt;
    }
    return greenflame::core::RectPx::From_ltrb(
        static_cast<int32_t>(rect.left), static_cast<int32_t>(rect.top),
        static_cast<int32_t>(rect.right), static_cast<int32_t>(rect.bottom));
}

std::optional<greenflame::core::RectPx>
Win32WindowQuery::Get_foreground_window_rect(HWND exclude_hwnd) const {
    HWND const window = GetForegroundWindow();
    if (window == nullptr || window == exclude_hwnd ||
        !Is_visible_top_level_window(window) ||
        Is_window_excluded_from_capture(window)) {
        return std::nullopt;
    }

    RECT rect{};
    if (!Try_get_window_bounds(window, rect)) {
        return std::nullopt;
    }
    return greenflame::core::RectPx::From_ltrb(
        static_cast<int32_t>(rect.left), static_cast<int32_t>(rect.top),
        static_cast<int32_t>(rect.right), static_cast<int32_t>(rect.bottom));
}

std::optional<greenflame::core::RectPx>
Win32WindowQuery::Get_window_rect_under_cursor(POINT screen_pt,
                                               HWND exclude_hwnd) const {
    std::optional<HWND> window = Get_window_under_cursor(screen_pt, exclude_hwnd);
    if (!window.has_value()) {
        return std::nullopt;
    }
    RECT rect{};
    if (!Try_get_window_bounds(*window, rect)) {
        return std::nullopt;
    }
    return greenflame::core::RectPx::From_ltrb(
        static_cast<int32_t>(rect.left), static_cast<int32_t>(rect.top),
        static_cast<int32_t>(rect.right), static_cast<int32_t>(rect.bottom));
}

void Win32WindowQuery::Get_visible_top_level_window_snap_edges(
    HWND exclude_hwnd, greenflame::core::SnapEdges &out) const {
    ScopedRegion const occluder_union(CreateRectRgn(0, 0, 0, 0));
    ScopedRegion const window_rgn(CreateRectRgn(0, 0, 0, 0));
    ScopedRegion const visible_rgn(CreateRectRgn(0, 0, 0, 0));
    if (!occluder_union || !window_rgn || !visible_rgn) {
        return;
    }

    StripScratch strip_scratch{};
    bool passed_exclude = (exclude_hwnd == nullptr);
    bool has_occluders = false;

    Enumerate_top_level_windows([&](HWND hwnd) -> bool {
        if (!passed_exclude) {
            if (hwnd == exclude_hwnd) {
                passed_exclude = true;
            }
            return true;
        }
        RECT rect{};
        // Uncapturable windows are excluded from both snap edges and the
        // occluder union: they render no visible content, so they should not
        // clip snap edges of windows behind them.
        if (!Is_visible_top_level_window(hwnd) ||
            Is_window_excluded_from_capture(hwnd) ||
            !Try_get_window_bounds(hwnd, rect)) {
            return true;
        }
        if (SetRectRgn(window_rgn.Get(), rect.left, rect.top, rect.right,
                       rect.bottom) == 0) {
            return true;
        }

        if (!has_occluders) {
            Append_visible_window_snap_edges(rect, window_rgn.Get(), strip_scratch,
                                             out);
            (void)CombineRgn(occluder_union.Get(), window_rgn.Get(), nullptr, RGN_COPY);
            has_occluders = true;
            return true;
        }

        int const vis_type = CombineRgn(visible_rgn.Get(), window_rgn.Get(),
                                        occluder_union.Get(), RGN_DIFF);
        if (vis_type != ERROR && vis_type != NULLREGION) {
            Append_visible_window_snap_edges(rect, visible_rgn.Get(), strip_scratch,
                                             out);
        }
        (void)CombineRgn(occluder_union.Get(), occluder_union.Get(), window_rgn.Get(),
                         RGN_OR);
        return true;
    });
}

WindowObscuration Win32WindowQuery::Get_window_obscuration(HWND hwnd) const {
    if (hwnd == nullptr || !Is_visible_top_level_window(hwnd)) {
        return WindowObscuration::None;
    }

    RECT target_rect{};
    if (!Try_get_window_bounds(hwnd, target_rect)) {
        return WindowObscuration::None;
    }

    ScopedRegion const occluder_union(CreateRectRgn(0, 0, 0, 0));
    ScopedRegion const occluder_rgn(CreateRectRgn(0, 0, 0, 0));
    ScopedRegion const target_rgn(CreateRectRgnIndirect(&target_rect));
    ScopedRegion const visible_rgn(CreateRectRgn(0, 0, 0, 0));
    if (!occluder_union || !occluder_rgn || !target_rgn || !visible_rgn) {
        return WindowObscuration::None;
    }

    bool reached_target = false;
    bool has_overlap = false;
    Enumerate_top_level_windows([&](HWND scan) noexcept -> bool {
        if (scan == hwnd) {
            reached_target = true;
            return false;
        }
        if (!Is_visible_top_level_window(scan)) {
            return true;
        }
        RECT occluder_rect{};
        RECT overlap{};
        if (!Try_get_window_bounds(scan, occluder_rect) ||
            IntersectRect(&overlap, &target_rect, &occluder_rect) == 0 ||
            Is_empty_rect(overlap)) {
            return true;
        }
        if (SetRectRgn(occluder_rgn.Get(), overlap.left, overlap.top, overlap.right,
                       overlap.bottom) != 0) {
            if (!has_overlap) {
                (void)CombineRgn(occluder_union.Get(), occluder_rgn.Get(), nullptr,
                                 RGN_COPY);
            } else {
                (void)CombineRgn(occluder_union.Get(), occluder_union.Get(),
                                 occluder_rgn.Get(), RGN_OR);
            }
            has_overlap = true;
        }
        return true;
    });

    if (!reached_target || !has_overlap) {
        return WindowObscuration::None;
    }

    int const vis_type =
        CombineRgn(visible_rgn.Get(), target_rgn.Get(), occluder_union.Get(), RGN_DIFF);
    if (vis_type == NULLREGION) {
        return WindowObscuration::Full;
    }
    return WindowObscuration::Partial;
}

} // namespace greenflame
