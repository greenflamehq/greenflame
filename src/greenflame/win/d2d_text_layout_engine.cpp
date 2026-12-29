#include "greenflame/win/d2d_text_layout_engine.h"

#include "greenflame_core/annotation_palette.h"

namespace greenflame {

namespace {

constexpr float kLayoutMaxExtentPx = 32768.0f;
constexpr int32_t kMaxRasterDimensionPx = 16384;
constexpr uint64_t kMaxRasterBytes = 128ull * 1024ull * 1024ull;
constexpr float kRoundToNearestOffsetPx = 0.5f;
constexpr float kColorChannelMaxF = 255.0f;
constexpr wchar_t kEmptyLayoutPlaceholder[] = L"M";
struct ScopedCoInit final {
    ScopedCoInit() = default;
    ScopedCoInit(ScopedCoInit const &) = delete;
    ScopedCoInit &operator=(ScopedCoInit const &) = delete;
    ScopedCoInit(ScopedCoInit &&other) noexcept : owned(other.owned) {
        other.owned = false;
    }

    bool owned = false;

    ~ScopedCoInit() {
        if (owned) {
            CoUninitialize();
        }
    }
};

[[nodiscard]] double Clamp_to_int32_range(double value) noexcept {
    constexpr double min_val = static_cast<double>(std::numeric_limits<int32_t>::min());
    constexpr double max_val = static_cast<double>(std::numeric_limits<int32_t>::max());
    return std::clamp(value, min_val, max_val);
}

[[nodiscard]] int32_t Floor_to_int(float value) noexcept {
    if (!std::isfinite(value)) {
        return 0;
    }
    return static_cast<int32_t>(
        Clamp_to_int32_range(std::floor(static_cast<double>(value))));
}

[[nodiscard]] int32_t Ceil_to_int(float value) noexcept {
    if (!std::isfinite(value)) {
        return 0;
    }
    return static_cast<int32_t>(
        Clamp_to_int32_range(std::ceil(static_cast<double>(value))));
}

[[nodiscard]] int32_t Round_to_int(float value) noexcept {
    if (!std::isfinite(value)) {
        return 0;
    }
    double const shifted = value >= 0.0f
                               ? (static_cast<double>(value) +
                                  static_cast<double>(kRoundToNearestOffsetPx))
                               : (static_cast<double>(value) -
                                  static_cast<double>(kRoundToNearestOffsetPx));
    return static_cast<int32_t>(Clamp_to_int32_range(std::trunc(shifted)));
}

[[nodiscard]] bool Try_validate_raster_size(int32_t width, int32_t height,
                                            int32_t &row_bytes_out,
                                            size_t &total_bytes_out) noexcept {
    if (width <= 0 || height <= 0 || width > kMaxRasterDimensionPx ||
        height > kMaxRasterDimensionPx) {
        return false;
    }
    uint64_t const row_bytes64 = static_cast<uint64_t>(width) * 4ull;
    uint64_t const total_bytes64 = row_bytes64 * static_cast<uint64_t>(height);
    if (row_bytes64 > static_cast<uint64_t>(INT32_MAX) || total_bytes64 == 0 ||
        total_bytes64 > kMaxRasterBytes ||
        total_bytes64 > static_cast<uint64_t>(UINT_MAX)) {
        return false;
    }
    row_bytes_out = static_cast<int32_t>(row_bytes64);
    total_bytes_out = static_cast<size_t>(total_bytes64);
    return true;
}

[[nodiscard]] int32_t
Flattened_text_length(std::span<const core::TextRun> runs) noexcept {
    int32_t length = 0;
    for (core::TextRun const &run : runs) {
        length += static_cast<int32_t>(run.text.size());
    }
    return length;
}

[[nodiscard]] std::wstring_view
Default_font_family(core::TextFontChoice choice) noexcept {
    switch (choice) {
    case core::TextFontChoice::Sans:
        return L"Arial";
    case core::TextFontChoice::Serif:
        return L"Times New Roman";
    case core::TextFontChoice::Mono:
        return L"Courier New";
    case core::TextFontChoice::Art:
        return L"Comic Sans MS";
    }
    return L"Arial";
}

[[nodiscard]] std::wstring_view
Resolve_text_font_family(core::TextAnnotationBaseStyle const &base_style,
                         std::array<std::wstring, 4> const &font_families) noexcept {
    if (!base_style.font_family.empty()) {
        return base_style.font_family;
    }

    size_t const family_index = core::Text_font_choice_index(base_style.font_choice);
    return font_families[family_index].empty()
               ? Default_font_family(base_style.font_choice)
               : std::wstring_view(font_families[family_index]);
}

[[nodiscard]] std::wstring_view
Resolve_text_font_family(core::BubbleAnnotation const &annotation,
                         std::array<std::wstring, 4> const &font_families) noexcept {
    if (!annotation.font_family.empty()) {
        return annotation.font_family;
    }

    size_t const family_index = core::Text_font_choice_index(annotation.font_choice);
    return font_families[family_index].empty()
               ? Default_font_family(annotation.font_choice)
               : std::wstring_view(font_families[family_index]);
}

struct StyledRange final {
    DWRITE_TEXT_RANGE range = {};
    core::TextStyleFlags flags = {};
};

struct LayoutBuildData final {
    std::wstring text = {};
    std::vector<StyledRange> styled_ranges = {};
};

[[nodiscard]] LayoutBuildData Build_layout_data(std::span<const core::TextRun> runs) {
    LayoutBuildData data{};
    UINT32 position = 0;
    for (core::TextRun const &run : runs) {
        data.text += run.text;
        UINT32 const length = static_cast<UINT32>(run.text.size());
        if (length > 0) {
            data.styled_ranges.push_back(
                StyledRange{DWRITE_TEXT_RANGE{position, length}, run.flags});
            position += length;
        }
    }
    return data;
}

[[nodiscard]] DWRITE_FONT_WEIGHT
Font_weight(core::TextStyleFlags const &flags) noexcept {
    return flags.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
}

[[nodiscard]] DWRITE_FONT_STYLE Font_style(core::TextStyleFlags const &flags) noexcept {
    return flags.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
}

[[nodiscard]] Microsoft::WRL::ComPtr<IDWriteTextFormat>
Create_text_format(IDWriteFactory *factory,
                   core::TextAnnotationBaseStyle const &base_style,
                   std::array<std::wstring, 4> const &font_families) {
    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    if (factory == nullptr) {
        return format;
    }

    std::wstring_view const family =
        Resolve_text_font_family(base_style, font_families);
    std::wstring const family_name(family);
    HRESULT const hr = factory->CreateTextFormat(
        family_name.c_str(), nullptr, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        static_cast<float>(base_style.point_size), L"", format.GetAddressOf());
    if (FAILED(hr) || !format) {
        format.Reset();
        return format;
    }

    (void)format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    (void)format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    (void)format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return format;
}

[[nodiscard]] Microsoft::WRL::ComPtr<IDWriteTextLayout>
Create_text_layout(IDWriteFactory *factory, IDWriteTextFormat *format,
                   std::wstring_view text) {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (factory == nullptr || format == nullptr) {
        return layout;
    }

    HRESULT const hr = factory->CreateTextLayout(
        text.data(), static_cast<UINT32>(text.size()), format, kLayoutMaxExtentPx,
        kLayoutMaxExtentPx, layout.GetAddressOf());
    if (FAILED(hr) || !layout) {
        layout.Reset();
    }
    return layout;
}

void Apply_styled_ranges(IDWriteTextLayout *layout,
                         std::span<const StyledRange> styled_ranges) {
    if (layout == nullptr) {
        return;
    }

    for (StyledRange const &styled_range : styled_ranges) {
        if (styled_range.range.length == 0) {
            continue;
        }
        (void)layout->SetFontWeight(Font_weight(styled_range.flags),
                                    styled_range.range);
        (void)layout->SetFontStyle(Font_style(styled_range.flags), styled_range.range);
        (void)layout->SetUnderline(styled_range.flags.underline, styled_range.range);
        (void)layout->SetStrikethrough(styled_range.flags.strikethrough,
                                       styled_range.range);
    }
}

[[nodiscard]] core::RectPx Rect_from_left_top_width_height(float left, float top,
                                                           float width,
                                                           float height) noexcept {
    return core::RectPx::From_ltrb(Floor_to_int(left), Floor_to_int(top),
                                   Ceil_to_int(left + width),
                                   Ceil_to_int(top + height));
}

[[nodiscard]] core::RectPx Caret_rect_from_hit_metrics(core::PointPx origin, float x,
                                                       float y,
                                                       DWRITE_HIT_TEST_METRICS const &m,
                                                       int32_t width_px) noexcept {
    int32_t const left = origin.x + Floor_to_int(x);
    int32_t const top = origin.y + Floor_to_int(y);
    int32_t const height_px = std::max(1, Ceil_to_int(m.height));
    return core::RectPx::From_ltrb(left, top, left + std::max(1, width_px),
                                   top + height_px);
}

[[nodiscard]] ScopedCoInit Ensure_com_initialized() noexcept {
    ScopedCoInit guard{};
    HRESULT const hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hr)) {
        guard.owned = true;
    }
    return guard;
}

[[nodiscard]] D2D1_COLOR_F Colorref_to_d2d(COLORREF color) noexcept {
    return D2D1::ColorF(static_cast<float>(GetRValue(color)) / kColorChannelMaxF,
                        static_cast<float>(GetGValue(color)) / kColorChannelMaxF,
                        static_cast<float>(GetBValue(color)) / kColorChannelMaxF, 1.0f);
}

[[nodiscard]] bool Build_text_layout(IDWriteFactory *factory,
                                     core::TextAnnotationBaseStyle const &base_style,
                                     std::span<const core::TextRun> runs,
                                     std::array<std::wstring, 4> const &font_families,
                                     Microsoft::WRL::ComPtr<IDWriteTextFormat> &format,
                                     Microsoft::WRL::ComPtr<IDWriteTextLayout> &layout,
                                     LayoutBuildData &data) {
    data = Build_layout_data(runs);
    format = Create_text_format(factory, base_style, font_families);
    if (!format) {
        return false;
    }
    layout = Create_text_layout(factory, format.Get(), data.text);
    if (!layout) {
        return false;
    }
    Apply_styled_ranges(layout.Get(), data.styled_ranges);
    return true;
}

[[nodiscard]] bool
Build_placeholder_layout(IDWriteFactory *factory,
                         core::TextAnnotationBaseStyle const &base_style,
                         std::array<std::wstring, 4> const &font_families,
                         Microsoft::WRL::ComPtr<IDWriteTextFormat> &format,
                         Microsoft::WRL::ComPtr<IDWriteTextLayout> &layout) {
    format = Create_text_format(factory, base_style, font_families);
    if (!format) {
        return false;
    }
    layout = Create_text_layout(factory, format.Get(), kEmptyLayoutPlaceholder);
    return layout != nullptr;
}

[[nodiscard]] int32_t
Insertion_offset_from_hit_test(DWRITE_HIT_TEST_METRICS const &metrics,
                               BOOL trailing_hit, int32_t text_length) noexcept {
    uint64_t const raw_offset =
        static_cast<uint64_t>(metrics.textPosition) +
        (trailing_hit != FALSE ? static_cast<uint64_t>(metrics.length) : 0ull);
    uint64_t const clamped_max =
        text_length > 0 ? static_cast<uint64_t>(text_length) : 0ull;
    return static_cast<int32_t>(std::min(raw_offset, clamped_max));
}

} // namespace

D2DTextLayoutEngine::D2DTextLayoutEngine(ID2D1Factory *d2d_factory,
                                         IDWriteFactory *dwrite_factory) noexcept
    : d2d_factory_(d2d_factory), dwrite_factory_(dwrite_factory) {
    Set_font_families(core::kDefaultTextFontFamilies);
}

void D2DTextLayoutEngine::Set_font_families(std::array<std::wstring_view, 4> families) {
    for (size_t index = 0; index < font_families_.size(); ++index) {
        std::wstring_view const family = families[index].empty()
                                             ? core::kDefaultTextFontFamilies[index]
                                             : families[index];
        font_families_[index].assign(family);
    }
    cached_draft_layout_ = {};
}

bool D2DTextLayoutEngine::Ensure_cached_draft_layout(
    core::TextAnnotationBaseStyle const &base_style,
    std::span<const core::TextRun> runs) {
    if (dwrite_factory_ == nullptr) {
        return false;
    }
    if (cached_draft_layout_.layout && cached_draft_layout_.base_style == base_style &&
        std::ranges::equal(cached_draft_layout_.runs, runs)) {
        return true;
    }

    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    LayoutBuildData data{};
    if (!Build_text_layout(dwrite_factory_, base_style, runs, font_families_, format,
                           layout, data)) {
        cached_draft_layout_ = {};
        return false;
    }

    cached_draft_layout_.base_style = base_style;
    cached_draft_layout_.runs.assign(runs.begin(), runs.end());
    cached_draft_layout_.flattened_text = std::move(data.text);
    cached_draft_layout_.format = std::move(format);
    cached_draft_layout_.layout = std::move(layout);
    return true;
}

void D2DTextLayoutEngine::Set_target_dpi(float dpi) noexcept {
    target_dpi_ = dpi > 0.0f ? dpi : kDefaultTargetDpi;
}

float D2DTextLayoutEngine::Target_dpi() const noexcept { return target_dpi_; }

int32_t D2DTextLayoutEngine::Line_ascent(core::TextAnnotationBaseStyle const &style) {
    Microsoft::WRL::ComPtr<IDWriteTextFormat> format =
        Create_text_format(dwrite_factory_, style, font_families_);
    if (!format) {
        return 0;
    }
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout =
        Create_text_layout(dwrite_factory_, format.Get(), L"A");
    if (!layout) {
        return 0;
    }
    DWRITE_LINE_METRICS metrics{};
    UINT32 count = 1;
    (void)layout->GetLineMetrics(&metrics, 1, &count);
    return static_cast<int32_t>(std::round(metrics.baseline));
}

core::DraftTextLayoutResult
D2DTextLayoutEngine::Build_draft_layout(core::TextDraftBuffer const &buf,
                                        core::PointPx origin) {
    core::DraftTextLayoutResult result{};
    if (dwrite_factory_ == nullptr) {
        return result;
    }

    int32_t const text_length = Flattened_text_length(buf.runs);
    if (text_length == 0) {
        Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (!Build_placeholder_layout(dwrite_factory_, buf.base_style, font_families_,
                                      format, layout)) {
            int32_t const fallback_height =
                std::max(1, Round_to_int(static_cast<float>(buf.base_style.point_size) *
                                         Target_dpi() / 72.0f));
            result.caret_rect = core::RectPx::From_ltrb(
                origin.x, origin.y, origin.x + 1, origin.y + fallback_height);
            result.overwrite_caret_rect =
                core::RectPx::From_ltrb(origin.x, origin.y, origin.x + fallback_height,
                                        origin.y + fallback_height);
            return result;
        }

        float caret_x = 0.0f;
        float caret_y = 0.0f;
        DWRITE_HIT_TEST_METRICS metrics{};
        if (SUCCEEDED(
                layout->HitTestTextPosition(0, FALSE, &caret_x, &caret_y, &metrics))) {
            result.caret_rect =
                Caret_rect_from_hit_metrics(origin, caret_x, caret_y, metrics, 1);
            float next_x = caret_x;
            float next_y = caret_y;
            DWRITE_HIT_TEST_METRICS next_metrics{};
            int32_t overwrite_width = std::max(1, Ceil_to_int(metrics.width));
            if (SUCCEEDED(layout->HitTestTextPosition(1, FALSE, &next_x, &next_y,
                                                      &next_metrics))) {
                overwrite_width = std::max(1, Round_to_int(next_x - caret_x));
            }
            result.overwrite_caret_rect = Caret_rect_from_hit_metrics(
                origin, caret_x, caret_y, metrics, overwrite_width);
        }
        return result;
    }

    if (!Ensure_cached_draft_layout(buf.base_style, buf.runs)) {
        return result;
    }
    IDWriteTextLayout *const layout = cached_draft_layout_.layout.Get();
    std::wstring const &flattened_text = cached_draft_layout_.flattened_text;

    DWRITE_TEXT_METRICS metrics{};
    if (SUCCEEDED(layout->GetMetrics(&metrics))) {
        result.visual_bounds = Rect_from_left_top_width_height(
            static_cast<float>(origin.x) + metrics.left,
            static_cast<float>(origin.y) + metrics.top,
            metrics.widthIncludingTrailingWhitespace, metrics.height);
    }

    int32_t const clamped_anchor =
        std::clamp(buf.selection.anchor_utf16, 0, text_length);
    int32_t const clamped_active =
        std::clamp(buf.selection.active_utf16, 0, text_length);
    int32_t const selection_start = std::min(clamped_anchor, clamped_active);
    int32_t const selection_end = std::max(clamped_anchor, clamped_active);
    if (selection_start < selection_end) {
        UINT32 actual_count = 0;
        (void)layout->HitTestTextRange(
            static_cast<UINT32>(selection_start),
            static_cast<UINT32>(selection_end - selection_start),
            static_cast<float>(origin.x), static_cast<float>(origin.y), nullptr, 0,
            &actual_count);
        if (actual_count > 0) {
            std::vector<DWRITE_HIT_TEST_METRICS> hit_metrics(actual_count);
            if (SUCCEEDED(layout->HitTestTextRange(
                    static_cast<UINT32>(selection_start),
                    static_cast<UINT32>(selection_end - selection_start),
                    static_cast<float>(origin.x), static_cast<float>(origin.y),
                    hit_metrics.data(), static_cast<UINT32>(hit_metrics.size()),
                    &actual_count))) {
                hit_metrics.resize(std::min<size_t>(actual_count, hit_metrics.size()));
                result.selection_rects.reserve(hit_metrics.size());
                for (DWRITE_HIT_TEST_METRICS const &metric : hit_metrics) {
                    if (metric.width <= 0.0f || metric.height <= 0.0f) {
                        continue;
                    }
                    result.selection_rects.push_back(Rect_from_left_top_width_height(
                        metric.left, metric.top, metric.width, metric.height));
                }
            }
        }
    }

    float caret_x = 0.0f;
    float caret_y = 0.0f;
    DWRITE_HIT_TEST_METRICS caret_metrics{};
    if (SUCCEEDED(layout->HitTestTextPosition(static_cast<UINT32>(clamped_active),
                                              FALSE, &caret_x, &caret_y,
                                              &caret_metrics))) {
        result.caret_rect =
            Caret_rect_from_hit_metrics(origin, caret_x, caret_y, caret_metrics, 1);
        result.preferred_x_px = Round_to_int(caret_x);

        int32_t overwrite_width = 1;
        size_t const active_index = static_cast<size_t>(clamped_active);
        if (active_index < flattened_text.size() &&
            flattened_text[active_index] != L'\n') {
            int32_t step = 1;
            if (active_index + 1u < flattened_text.size()) {
                constexpr wchar_t high_surrogate_min = 0xD800;
                constexpr wchar_t high_surrogate_max = 0xDBFF;
                constexpr wchar_t low_surrogate_min = 0xDC00;
                constexpr wchar_t low_surrogate_max = 0xDFFF;
                wchar_t const first = flattened_text[active_index];
                wchar_t const second = flattened_text[active_index + 1u];
                if (first >= high_surrogate_min && first <= high_surrogate_max &&
                    second >= low_surrogate_min && second <= low_surrogate_max) {
                    step = 2;
                }
            }
            float next_x = caret_x;
            float next_y = caret_y;
            DWRITE_HIT_TEST_METRICS next_metrics{};
            if (SUCCEEDED(layout->HitTestTextPosition(
                    static_cast<UINT32>(clamped_active + step), FALSE, &next_x, &next_y,
                    &next_metrics))) {
                overwrite_width = std::max(1, Round_to_int(next_x - caret_x));
            } else {
                overwrite_width = std::max(1, Ceil_to_int(caret_metrics.width));
            }
        }
        result.overwrite_caret_rect = Caret_rect_from_hit_metrics(
            origin, caret_x, caret_y, caret_metrics, overwrite_width);
    }

    return result;
}

int32_t D2DTextLayoutEngine::Hit_test_point(core::TextDraftBuffer const &buf,
                                            core::PointPx origin, core::PointPx point) {
    int32_t const text_length = Flattened_text_length(buf.runs);
    if (dwrite_factory_ == nullptr || text_length == 0) {
        return 0;
    }

    if (!Ensure_cached_draft_layout(buf.base_style, buf.runs)) {
        return 0;
    }
    IDWriteTextLayout *const layout = cached_draft_layout_.layout.Get();

    BOOL trailing_hit = FALSE;
    BOOL inside = FALSE;
    DWRITE_HIT_TEST_METRICS metrics{};
    HRESULT const hr = layout->HitTestPoint(static_cast<float>(point.x - origin.x),
                                            static_cast<float>(point.y - origin.y),
                                            &trailing_hit, &inside, &metrics);
    (void)inside;
    if (FAILED(hr)) {
        return 0;
    }

    return Insertion_offset_from_hit_test(metrics, trailing_hit, text_length);
}

int32_t D2DTextLayoutEngine::Move_vertical(core::TextDraftBuffer const &buf,
                                           core::PointPx origin, int32_t offset,
                                           int delta_lines, int32_t preferred_x_px) {
    (void)origin;
    int32_t const text_length = Flattened_text_length(buf.runs);
    if (dwrite_factory_ == nullptr || text_length == 0 || delta_lines == 0) {
        return std::clamp(offset, 0, text_length);
    }

    if (!Ensure_cached_draft_layout(buf.base_style, buf.runs)) {
        return std::clamp(offset, 0, text_length);
    }
    IDWriteTextLayout *const layout = cached_draft_layout_.layout.Get();

    float caret_x = 0.0f;
    float caret_y = 0.0f;
    DWRITE_HIT_TEST_METRICS caret_metrics{};
    if (FAILED(layout->HitTestTextPosition(
            static_cast<UINT32>(std::clamp(offset, 0, text_length)), FALSE, &caret_x,
            &caret_y, &caret_metrics))) {
        return std::clamp(offset, 0, text_length);
    }

    UINT32 line_count = 0;
    (void)layout->GetLineMetrics(nullptr, 0, &line_count);
    if (line_count == 0) {
        return std::clamp(offset, 0, text_length);
    }

    std::vector<DWRITE_LINE_METRICS> line_metrics(line_count);
    if (FAILED(layout->GetLineMetrics(line_metrics.data(),
                                      static_cast<UINT32>(line_metrics.size()),
                                      &line_count))) {
        return std::clamp(offset, 0, text_length);
    }
    line_metrics.resize(std::min<size_t>(line_count, line_metrics.size()));
    if (line_metrics.empty()) {
        return std::clamp(offset, 0, text_length);
    }

    std::vector<float> line_tops(line_metrics.size(), 0.0f);
    float current_top = 0.0f;
    for (size_t index = 0; index < line_metrics.size(); ++index) {
        line_tops[index] = current_top;
        current_top += line_metrics[index].height;
    }

    int32_t current_line = 0;
    for (size_t index = 0; index < line_metrics.size(); ++index) {
        float const line_bottom = line_tops[index] + line_metrics[index].height;
        if (caret_y < line_bottom || index + 1 == line_metrics.size()) {
            current_line = static_cast<int32_t>(index);
            break;
        }
    }

    int32_t const last_line = static_cast<int32_t>(line_metrics.size()) - 1;
    int32_t const unclamped_target_line = current_line + delta_lines;
    if (unclamped_target_line < 0) {
        return 0;
    }
    if (unclamped_target_line > last_line) {
        return text_length;
    }
    int32_t const target_line = unclamped_target_line;
    float const target_y =
        line_tops[static_cast<size_t>(target_line)] +
        (line_metrics[static_cast<size_t>(target_line)].height * 0.5f);

    BOOL trailing_hit = FALSE;
    BOOL inside = FALSE;
    DWRITE_HIT_TEST_METRICS hit_metrics{};
    if (FAILED(layout->HitTestPoint(static_cast<float>(preferred_x_px), target_y,
                                    &trailing_hit, &inside, &hit_metrics))) {
        return std::clamp(offset, 0, text_length);
    }
    (void)inside;

    return Insertion_offset_from_hit_test(hit_metrics, trailing_hit, text_length);
}

bool D2DTextLayoutEngine::Prepare_for_cli(core::TextAnnotation &annotation) {
    if (dwrite_factory_ == nullptr || !core::Text_runs_have_text(annotation.runs)) {
        return false;
    }

    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    LayoutBuildData data{};
    if (!Build_text_layout(dwrite_factory_, annotation.base_style, annotation.runs,
                           font_families_, format, layout, data)) {
        return false;
    }

    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) {
        return false;
    }

    annotation.visual_bounds = Rect_from_left_top_width_height(
        static_cast<float>(annotation.origin.x) + metrics.left,
        static_cast<float>(annotation.origin.y) + metrics.top,
        metrics.widthIncludingTrailingWhitespace, metrics.height);
    Rasterize(annotation);
    return annotation.bitmap_width_px > 0 && annotation.bitmap_height_px > 0 &&
           annotation.bitmap_row_bytes > 0 && !annotation.premultiplied_bgra.Empty();
}

void D2DTextLayoutEngine::Rasterize(core::TextAnnotation &annotation) {
    annotation.bitmap_width_px = 0;
    annotation.bitmap_height_px = 0;
    annotation.bitmap_row_bytes = 0;
    annotation.premultiplied_bgra.Clear();

    if (d2d_factory_ == nullptr || dwrite_factory_ == nullptr ||
        annotation.visual_bounds.Is_empty() ||
        !core::Text_runs_have_text(annotation.runs)) {
        return;
    }

    int32_t const raster_width = annotation.visual_bounds.Width();
    int32_t const raster_height = annotation.visual_bounds.Height();
    int32_t raster_row_bytes = 0;
    size_t raster_total_bytes = 0;
    if (!Try_validate_raster_size(raster_width, raster_height, raster_row_bytes,
                                  raster_total_bytes)) {
        return;
    }

    ScopedCoInit const co_init = Ensure_com_initialized();
    (void)co_init;

    Microsoft::WRL::ComPtr<IWICImagingFactory> wic_factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_factory));
    if (FAILED(hr) || !wic_factory) {
        return;
    }

    Microsoft::WRL::ComPtr<IWICBitmap> wic_bitmap;
    hr = wic_factory->CreateBitmap(
        static_cast<UINT>(raster_width), static_cast<UINT>(raster_height),
        GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, wic_bitmap.GetAddressOf());
    if (FAILED(hr) || !wic_bitmap) {
        return;
    }

    D2D1_RENDER_TARGET_PROPERTIES rt_props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        Target_dpi(), Target_dpi());

    Microsoft::WRL::ComPtr<ID2D1RenderTarget> render_target;
    hr = d2d_factory_->CreateWicBitmapRenderTarget(wic_bitmap.Get(), rt_props,
                                                   render_target.GetAddressOf());
    if (FAILED(hr) || !render_target) {
        return;
    }
    render_target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    LayoutBuildData data{};
    if (!Build_text_layout(dwrite_factory_, annotation.base_style, annotation.runs,
                           font_families_, format, layout, data)) {
        return;
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    hr = render_target->CreateSolidColorBrush(
        Colorref_to_d2d(annotation.base_style.color), brush.GetAddressOf());
    if (FAILED(hr) || !brush) {
        return;
    }

    float const draw_x =
        static_cast<float>(annotation.origin.x - annotation.visual_bounds.left);
    float const draw_y =
        static_cast<float>(annotation.origin.y - annotation.visual_bounds.top);

    render_target->BeginDraw();
    render_target->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    render_target->DrawTextLayout(D2D1::Point2F(draw_x, draw_y), layout.Get(),
                                  brush.Get());
    hr = render_target->EndDraw();
    if (FAILED(hr)) {
        return;
    }

    WICRect rect = {0, 0, raster_width, raster_height};
    std::vector<uint8_t> pixels;
    try {
        pixels.resize(raster_total_bytes);
    } catch (std::bad_alloc const &) {
        annotation.premultiplied_bgra.Clear();
        return;
    }
    hr = wic_bitmap->CopyPixels(&rect, static_cast<UINT>(raster_row_bytes),
                                static_cast<UINT>(pixels.size()), pixels.data());
    if (FAILED(hr)) {
        annotation.bitmap_width_px = 0;
        annotation.bitmap_height_px = 0;
        annotation.bitmap_row_bytes = 0;
        annotation.premultiplied_bgra.Clear();
        return;
    }
    annotation.bitmap_width_px = raster_width;
    annotation.bitmap_height_px = raster_height;
    annotation.bitmap_row_bytes = raster_row_bytes;
    annotation.premultiplied_bgra.Assign(std::move(pixels));
}

void D2DTextLayoutEngine::Rasterize_bubble(core::BubbleAnnotation &annotation) {
    annotation.bitmap_width_px = 0;
    annotation.bitmap_height_px = 0;
    annotation.bitmap_row_bytes = 0;
    annotation.premultiplied_bgra.Clear();

    if (d2d_factory_ == nullptr || dwrite_factory_ == nullptr ||
        annotation.diameter_px <= 0) {
        return;
    }

    int32_t const d = annotation.diameter_px;
    int32_t bubble_row_bytes = 0;
    size_t bubble_total_bytes = 0;
    if (!Try_validate_raster_size(d, d, bubble_row_bytes, bubble_total_bytes)) {
        return;
    }
    float const fd = static_cast<float>(d);

    ScopedCoInit const co_init = Ensure_com_initialized();
    (void)co_init;

    Microsoft::WRL::ComPtr<IWICImagingFactory> wic_factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_factory));
    if (FAILED(hr) || !wic_factory) {
        return;
    }

    Microsoft::WRL::ComPtr<IWICBitmap> wic_bitmap;
    hr = wic_factory->CreateBitmap(static_cast<UINT>(d), static_cast<UINT>(d),
                                   GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                   wic_bitmap.GetAddressOf());
    if (FAILED(hr) || !wic_bitmap) {
        return;
    }

    D2D1_RENDER_TARGET_PROPERTIES rt_props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        Target_dpi(), Target_dpi());

    Microsoft::WRL::ComPtr<ID2D1RenderTarget> render_target;
    hr = d2d_factory_->CreateWicBitmapRenderTarget(wic_bitmap.Get(), rt_props,
                                                   render_target.GetAddressOf());
    if (FAILED(hr) || !render_target) {
        return;
    }

    COLORREF const text_color = core::Bubble_text_color(annotation.color);

    // Font size: fraction of diameter in DIP units. Larger fraction for 1-2 digits.
    int32_t const n = annotation.counter_value;
    float const font_fraction = (n >= 100) ? 0.38f : 0.55f;
    float const font_size_dip = font_fraction * fd;

    std::wstring_view const family =
        Resolve_text_font_family(annotation, font_families_);
    std::wstring const family_name(family);

    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    hr = dwrite_factory_->CreateTextFormat(
        family_name.c_str(), nullptr, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, font_size_dip, L"", format.GetAddressOf());
    if (FAILED(hr) || !format) {
        return;
    }
    (void)format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    (void)format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    (void)format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    std::wstring const text = std::to_wstring(n);

    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    hr = dwrite_factory_->CreateTextLayout(text.c_str(),
                                           static_cast<UINT32>(text.size()),
                                           format.Get(), fd, fd, layout.GetAddressOf());
    if (FAILED(hr) || !layout) {
        return;
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> fill_brush;
    hr = render_target->CreateSolidColorBrush(Colorref_to_d2d(annotation.color),
                                              fill_brush.GetAddressOf());
    if (FAILED(hr) || !fill_brush) {
        return;
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> text_brush;
    hr = render_target->CreateSolidColorBrush(Colorref_to_d2d(text_color),
                                              text_brush.GetAddressOf());
    if (FAILED(hr) || !text_brush) {
        return;
    }

    render_target->BeginDraw();
    render_target->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    // Filled circle (inset by 0.5px so the edge doesn't get clipped)
    float const r = fd / 2.0f;
    float const fill_r = r - 0.5f;
    if (fill_r > 0.0f) {
        D2D1_ELLIPSE const fill_ellipse =
            D2D1::Ellipse(D2D1::Point2F(r, r), fill_r, fill_r);
        render_target->FillEllipse(fill_ellipse, fill_brush.Get());
    }

    // Inner 1px stroke inset 1px from the outer edge (stroke center at r - 1.5)
    float const stroke_r = r - 1.5f;
    if (stroke_r > 0.0f) {
        D2D1_ELLIPSE const stroke_ellipse =
            D2D1::Ellipse(D2D1::Point2F(r, r), stroke_r, stroke_r);
        render_target->DrawEllipse(stroke_ellipse, text_brush.Get(), 1.0f);
    }

    // Number centered in the bitmap
    render_target->DrawTextLayout(D2D1::Point2F(0.0f, 0.0f), layout.Get(),
                                  text_brush.Get());

    hr = render_target->EndDraw();
    if (FAILED(hr)) {
        return;
    }

    WICRect rect = {0, 0, d, d};
    std::vector<uint8_t> pixels;
    try {
        pixels.resize(bubble_total_bytes);
    } catch (std::bad_alloc const &) {
        annotation.premultiplied_bgra.Clear();
        return;
    }
    hr = wic_bitmap->CopyPixels(&rect, static_cast<UINT>(bubble_row_bytes),
                                static_cast<UINT>(pixels.size()), pixels.data());
    if (FAILED(hr)) {
        annotation.bitmap_width_px = 0;
        annotation.bitmap_height_px = 0;
        annotation.bitmap_row_bytes = 0;
        annotation.premultiplied_bgra.Clear();
        return;
    }
    annotation.bitmap_width_px = d;
    annotation.bitmap_height_px = d;
    annotation.bitmap_row_bytes = bubble_row_bytes;
    annotation.premultiplied_bgra.Assign(std::move(pixels));
}

std::vector<std::wstring> D2DTextLayoutEngine::Enumerate_system_font_families() const {
    std::vector<std::wstring> families;
    if (dwrite_factory_ == nullptr) {
        return families;
    }

    Microsoft::WRL::ComPtr<IDWriteFontCollection> collection;
    if (FAILED(dwrite_factory_->GetSystemFontCollection(collection.GetAddressOf(),
                                                        FALSE)) ||
        !collection) {
        return families;
    }

    std::array<wchar_t, LOCALE_NAME_MAX_LENGTH> user_locale{};
    bool const has_user_locale =
        GetUserDefaultLocaleName(user_locale.data(), LOCALE_NAME_MAX_LENGTH) > 0;

    UINT32 const family_count = collection->GetFontFamilyCount();
    families.reserve(family_count);
    for (UINT32 index = 0; index < family_count; ++index) {
        Microsoft::WRL::ComPtr<IDWriteFontFamily> font_family;
        if (FAILED(collection->GetFontFamily(index, font_family.GetAddressOf())) ||
            !font_family) {
            continue;
        }
        Microsoft::WRL::ComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(font_family->GetFamilyNames(names.GetAddressOf())) || !names) {
            continue;
        }

        UINT32 name_index = 0;
        BOOL exists = FALSE;
        if (has_user_locale) {
            (void)names->FindLocaleName(user_locale.data(), &name_index, &exists);
        }
        if (exists == FALSE) {
            (void)names->FindLocaleName(L"en-us", &name_index, &exists);
        }
        if (exists == FALSE) {
            name_index = 0;
        }

        UINT32 length = 0;
        if (FAILED(names->GetStringLength(name_index, &length)) || length == 0) {
            continue;
        }
        std::wstring family_name(static_cast<size_t>(length) + 1u, L'\0');
        if (FAILED(names->GetString(name_index, family_name.data(), length + 1u))) {
            continue;
        }
        family_name.resize(length);
        if (!family_name.empty()) {
            families.push_back(std::move(family_name));
        }
    }
    return families;
}

} // namespace greenflame
