#include "greenflame_core/save_image_policy.h"

#include "greenflame_core/app_config.h"
#include "greenflame_core/cli_options.h"
#include "greenflame_core/string_utils.h"

namespace greenflame::core {

namespace {
constexpr size_t kMaxWindowTitleChars = 50;
constexpr size_t kMaxFilenamePatternChars = 256;

[[nodiscard]] bool Is_ascii_digit_1_to_9(wchar_t ch) noexcept {
    return ch >= L'1' && ch <= L'9';
}

[[nodiscard]] wchar_t To_upper_ascii(wchar_t ch) noexcept {
    if (ch >= L'a' && ch <= L'z') {
        return static_cast<wchar_t>(ch - L'a' + L'A');
    }
    return ch;
}

[[nodiscard]] bool Equals_upper_ascii(std::wstring_view value,
                                      std::wstring_view upper_literal) noexcept {
    if (value.size() != upper_literal.size()) {
        return false;
    }
    for (size_t i = 0; i < value.size(); ++i) {
        if (To_upper_ascii(value[i]) != upper_literal[i]) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::wstring Pad_unsigned(unsigned value, size_t width) {
    auto s = std::to_wstring(value);
    if (s.size() >= width) return s;
    return std::wstring(width - s.size(), L'0') + s;
}

[[nodiscard]] bool Is_invalid_filename_char(wchar_t ch) noexcept {
    static constexpr std::wstring_view kInvalid = L"\\/:*?\"<>|";
    return static_cast<unsigned>(ch) < 0x20u ||
           kInvalid.find(ch) != std::wstring_view::npos;
}

[[nodiscard]] bool Ends_with_no_case(std::wstring_view s,
                                     std::wstring_view suffix) noexcept {
    if (s.size() < suffix.size()) return false;
    size_t const offset = s.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        wchar_t const a = static_cast<wchar_t>(std::towlower(s[offset + i]));
        wchar_t const b = static_cast<wchar_t>(std::towlower(suffix[i]));
        if (a != b) return false;
    }
    return true;
}

[[nodiscard]] bool Is_known_variable(std::wstring_view name) noexcept {
    return name == L"YYYY" || name == L"YY" || name == L"MM" || name == L"DD" ||
           name == L"hh" || name == L"mm" || name == L"ss" || name == L"title" ||
           name == L"monitor" || name == L"num";
}

[[nodiscard]] std::wstring Resolve_variable(std::wstring_view name,
                                            FilenamePatternContext const &ctx) {
    auto const &ts = ctx.timestamp;
    if (name == L"YYYY") {
        return Pad_unsigned(ts.year, 4);
    }
    if (name == L"YY") {
        return Pad_unsigned(ts.year % 100, 2);
    }
    if (name == L"MM") {
        return Pad_unsigned(ts.month, 2);
    }
    if (name == L"DD") {
        return Pad_unsigned(ts.day, 2);
    }
    if (name == L"hh") {
        return Pad_unsigned(ts.hour, 2);
    }
    if (name == L"mm") {
        return Pad_unsigned(ts.minute, 2);
    }
    if (name == L"ss") {
        return Pad_unsigned(ts.second, 2);
    }
    if (name == L"title") {
        if (ctx.window_title.empty()) return L"window";
        std::wstring sanitized =
            Sanitize_filename_segment(ctx.window_title, kMaxWindowTitleChars);
        return sanitized.empty() ? std::wstring(L"window") : sanitized;
    }
    if (name == L"monitor") {
        if (!ctx.monitor_index_zero_based.has_value()) return {};
        return std::to_wstring(*ctx.monitor_index_zero_based + 1);
    }
    if (name == L"num") {
        constexpr size_t k_padding_width = 6;
        return Pad_unsigned(ctx.incrementing_number, k_padding_width);
    }
    return {};
}

} // namespace

bool Is_windows_reserved_device_name(std::wstring_view name) noexcept {
    while (!name.empty() && (name.back() == L' ' || name.back() == L'.')) {
        name.remove_suffix(1);
    }
    size_t const first_dot = name.find(L'.');
    if (first_dot != std::wstring_view::npos) {
        name = name.substr(0, first_dot);
    }
    while (!name.empty() && name.back() == L' ') {
        name.remove_suffix(1);
    }
    if (name.size() == 3) {
        return Equals_upper_ascii(name, L"CON") || Equals_upper_ascii(name, L"PRN") ||
               Equals_upper_ascii(name, L"AUX") || Equals_upper_ascii(name, L"NUL");
    }
    if (name.size() == 4 && Is_ascii_digit_1_to_9(name[3])) {
        std::wstring_view const prefix = name.substr(0, 3);
        return Equals_upper_ascii(prefix, L"COM") || Equals_upper_ascii(prefix, L"LPT");
    }
    return false;
}

bool Is_valid_filename_pattern(std::wstring_view pattern) noexcept {
    if (pattern.empty() || pattern.size() > kMaxFilenamePatternChars) {
        return false;
    }
    if (pattern == L"." || pattern.find(L"..") != std::wstring_view::npos) {
        return false;
    }
    if (pattern.back() == L'.' || pattern.back() == L' ') {
        return false;
    }
    for (wchar_t const ch : pattern) {
        if (Is_invalid_filename_char(ch)) {
            return false;
        }
    }
    if (Is_windows_reserved_device_name(pattern)) {
        return false;
    }
    return true;
}

std::wstring Sanitize_filename_segment(std::wstring_view input, size_t max_chars) {
    if (max_chars == 0) return L"";
    size_t const out_size = input.size() < max_chars ? input.size() : max_chars;
    std::wstring out;
    out.reserve(out_size);
    for (size_t i = 0; i < out_size; ++i) {
        wchar_t const ch = input[i];
        out.push_back(Is_invalid_filename_char(ch) || std::iswspace(ch) ? L'_' : ch);
    }
    for (size_t i = out.size(); i > 0 && out[i - 1] == L'.'; --i) {
        out[i - 1] = L'_';
    }
    if (out == L"." || out == L".." || Is_windows_reserved_device_name(out)) {
        if (max_chars == 1) {
            out = L"_";
        } else {
            out.insert(out.begin(), L'_');
            if (out.size() > max_chars) {
                out.resize(max_chars);
            }
            for (size_t i = out.size(); i > 0 && out[i - 1] == L'.'; --i) {
                out[i - 1] = L'_';
            }
        }
    }
    return out;
}

std::wstring Expand_filename_pattern(std::wstring_view pattern,
                                     FilenamePatternContext const &ctx) {
    std::wstring result;
    result.reserve(pattern.size() + 32);
    size_t i = 0;
    while (i < pattern.size()) {
        if (i + 1 < pattern.size() && pattern[i] == L'$' && pattern[i + 1] == L'{') {
            size_t const close = pattern.find(L'}', i + 2);
            if (close == std::wstring_view::npos) {
                result.append(pattern.substr(i));
                break;
            }
            std::wstring_view var_name = pattern.substr(i + 2, close - (i + 2));
            if (Is_known_variable(var_name)) {
                result.append(Resolve_variable(var_name, ctx));
            } else {
                result.append(pattern.substr(i, close - i + 1));
            }
            i = close + 1;
        } else {
            result.push_back(pattern[i]);
            ++i;
        }
    }
    return result;
}

bool Pattern_uses_num(std::wstring_view pattern) noexcept {
    return pattern.find(L"${num}") != std::wstring_view::npos;
}

unsigned
Find_next_num_for_pattern(std::wstring_view pattern, FilenamePatternContext const &ctx,
                          std::vector<std::wstring> const &existing_filenames) {
    if (!Pattern_uses_num(pattern)) return 1;

    auto to_lower = [](std::wstring_view s) {
        std::wstring lowered;
        lowered.reserve(s.size());
        for (wchar_t const ch : s) {
            lowered.push_back(static_cast<wchar_t>(std::towlower(ch)));
        }
        return lowered;
    };

    std::unordered_set<std::wstring> existing_lower;
    existing_lower.reserve(existing_filenames.size());
    for (std::wstring const &existing : existing_filenames) {
        existing_lower.insert(to_lower(existing));
    }

    static constexpr std::wstring_view kExtensions[] = {L".png", L".jpg", L".jpeg",
                                                        L".bmp"};
    FilenamePatternContext trial_ctx = ctx;
    std::wstring probe;
    for (unsigned num = 1;; ++num) {
        trial_ctx.incrementing_number = num;
        std::wstring const candidate_lower =
            to_lower(Expand_filename_pattern(pattern, trial_ctx));
        bool found = false;
        for (std::wstring_view const ext : kExtensions) {
            probe.clear();
            probe.reserve(candidate_lower.size() + ext.size());
            probe.append(candidate_lower);
            probe.append(ext);
            if (existing_lower.contains(probe)) {
                found = true;
                break;
            }
        }
        if (!found) return num;
    }
}

std::wstring_view Default_filename_pattern(SaveSelectionSource source) {
    switch (source) {
    case SaveSelectionSource::Region:
        return kDefaultPatternRegion;
    case SaveSelectionSource::Desktop:
        return kDefaultPatternDesktop;
    case SaveSelectionSource::Monitor:
        return kDefaultPatternMonitor;
    case SaveSelectionSource::Window:
        return kDefaultPatternWindow;
    }
    return kDefaultPatternRegion;
}

std::wstring Build_default_save_name(SaveSelectionSource selection_source,
                                     FilenamePatternContext const &context,
                                     std::wstring_view pattern_override) {
    bool const use_override =
        !pattern_override.empty() && Is_valid_filename_pattern(pattern_override);
    std::wstring_view const pattern =
        use_override ? pattern_override : Default_filename_pattern(selection_source);
    std::wstring result = Expand_filename_pattern(pattern, context);
    while (!result.empty() && (result.back() == L'.' || result.back() == L' ')) {
        result.back() = L'_';
    }
    if (result.empty() || result == L"." || result == L".." ||
        Is_windows_reserved_device_name(result)) {
        result.insert(result.begin(), L'_');
    }
    return result;
}

std::wstring Ensure_image_save_extension(std::wstring_view path,
                                         uint32_t filter_index_1_based) {
    if (Ends_with_no_case(path, L".png") || Ends_with_no_case(path, L".jpg") ||
        Ends_with_no_case(path, L".jpeg") || Ends_with_no_case(path, L".bmp")) {
        return std::wstring(path);
    }
    std::wstring out(path);
    if (filter_index_1_based == 2) {
        out += L".jpg";
    } else if (filter_index_1_based == 3) {
        out += L".bmp";
    } else {
        out += L".png";
    }
    return out;
}

ImageSaveFormat Image_save_format_from_config(AppConfig const &config) noexcept {
    if (config.default_save_format == L"jpg" || config.default_save_format == L"jpeg") {
        return ImageSaveFormat::Jpeg;
    }
    if (config.default_save_format == L"bmp") {
        return ImageSaveFormat::Bmp;
    }
    return ImageSaveFormat::Png;
}

ImageSaveFormat Image_save_format_from_cli_format(CliOutputFormat format) noexcept {
    switch (format) {
    case CliOutputFormat::Jpeg:
        return ImageSaveFormat::Jpeg;
    case CliOutputFormat::Bmp:
        return ImageSaveFormat::Bmp;
    case CliOutputFormat::Png:
        return ImageSaveFormat::Png;
    }
    return ImageSaveFormat::Png;
}

std::wstring_view Extension_for_image_save_format(ImageSaveFormat format) noexcept {
    switch (format) {
    case ImageSaveFormat::Jpeg:
        return L".jpg";
    case ImageSaveFormat::Bmp:
        return L".bmp";
    case ImageSaveFormat::Png:
        return L".png";
    }
    return L".png";
}

std::wstring_view Name_for_image_save_format(ImageSaveFormat format) noexcept {
    switch (format) {
    case ImageSaveFormat::Jpeg:
        return L"jpg";
    case ImageSaveFormat::Bmp:
        return L"bmp";
    case ImageSaveFormat::Png:
        return L"png";
    }
    return L"png";
}

ImageSaveFormat Detect_image_save_format_from_path(std::wstring_view path) noexcept {
    if (Ends_with_no_case(path, L".jpg") || Ends_with_no_case(path, L".jpeg")) {
        return ImageSaveFormat::Jpeg;
    }
    if (Ends_with_no_case(path, L".bmp")) return ImageSaveFormat::Bmp;
    return ImageSaveFormat::Png;
}

std::wstring Format_win32_extended_length_path(std::wstring_view absolute_path) {
    constexpr size_t max_legacy_win32_path_chars = 260;
    if (absolute_path.size() < max_legacy_win32_path_chars) {
        return std::wstring(absolute_path);
    }
    if (absolute_path.starts_with(L"\\\\?\\") ||
        absolute_path.starts_with(L"\\\\.\\")) {
        return std::wstring(absolute_path);
    }
    if (absolute_path.starts_with(L"\\\\")) {
        std::wstring extended = L"\\\\?\\UNC\\";
        extended += absolute_path.substr(2);
        return extended;
    }
    bool const has_drive_letter =
        absolute_path.size() >= 3 &&
        ((absolute_path[0] >= L'A' && absolute_path[0] <= L'Z') ||
         (absolute_path[0] >= L'a' && absolute_path[0] <= L'z')) &&
        absolute_path[1] == L':' && absolute_path[2] == L'\\';
    if (has_drive_letter) {
        std::wstring extended = L"\\\\?\\";
        extended += absolute_path;
        return extended;
    }
    return std::wstring(absolute_path);
}

} // namespace greenflame::core
