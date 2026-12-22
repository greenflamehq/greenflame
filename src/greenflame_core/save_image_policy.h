#pragma once

namespace greenflame::core {

struct AppConfig;

enum class CliOutputFormat : uint8_t;

enum class SaveSelectionSource : uint8_t {
    Region = 0,
    Window = 1,
    Monitor = 2,
    Desktop = 3,
};

struct SaveTimestamp {
    unsigned day = 0;
    unsigned month = 0;
    unsigned year = 0; // Full 4-digit year (e.g. 2026).
    unsigned hour = 0;
    unsigned minute = 0;
    unsigned second = 0;
};

[[nodiscard]] bool Is_windows_reserved_device_name(std::wstring_view name) noexcept;
[[nodiscard]] bool Is_valid_filename_pattern(std::wstring_view pattern) noexcept;
[[nodiscard]] std::wstring Sanitize_filename_segment(std::wstring_view input,
                                                     size_t max_chars);

// Filename pattern constants (Greenshot-style ${VARIABLE} syntax).
inline constexpr wchar_t kDefaultPatternRegion[] =
    L"screenshot-${YYYY}-${MM}-${DD}_${hh}${mm}${ss}";
inline constexpr wchar_t kDefaultPatternDesktop[] =
    L"screenshot-${YYYY}-${MM}-${DD}_${hh}${mm}${ss}";
inline constexpr wchar_t kDefaultPatternMonitor[] =
    L"screenshot-${YYYY}-${MM}-${DD}_${hh}${mm}${ss}-monitor${monitor}";
inline constexpr wchar_t kDefaultPatternWindow[] =
    L"screenshot-${YYYY}-${MM}-${DD}_${hh}${mm}${ss}-${title}";

struct FilenamePatternContext {
    std::wstring_view window_title = {};
    SaveTimestamp timestamp = {};
    std::optional<size_t> monitor_index_zero_based = std::nullopt;
    unsigned incrementing_number = 0; // For ${num}; 0 = not set.
};

/// Returns true if the pattern contains ${num}.
[[nodiscard]] bool Pattern_uses_num(std::wstring_view pattern) noexcept;

/// Finds the smallest num (starting at 1) such that expanding the pattern
/// with that num produces a filename not present in `existing_filenames`.
/// Comparison is case-insensitive. Returns 1 if the pattern does not use ${num}.
[[nodiscard]] unsigned
Find_next_num_for_pattern(std::wstring_view pattern, FilenamePatternContext const &ctx,
                          std::vector<std::wstring> const &existing_filenames);

[[nodiscard]] std::wstring
Expand_filename_pattern(std::wstring_view pattern,
                        FilenamePatternContext const &context);

[[nodiscard]] std::wstring_view Default_filename_pattern(SaveSelectionSource source);

[[nodiscard]] std::wstring
Build_default_save_name(SaveSelectionSource selection_source,
                        FilenamePatternContext const &context,
                        std::wstring_view pattern_override = {});

[[nodiscard]] std::wstring Ensure_image_save_extension(std::wstring_view path,
                                                       uint32_t filter_index_1_based);

enum class ImageSaveFormat : uint8_t {
    Png = 0,
    Jpeg = 1,
    Bmp = 2,
};

[[nodiscard]] ImageSaveFormat
Image_save_format_from_config(AppConfig const &config) noexcept;

[[nodiscard]] ImageSaveFormat
Image_save_format_from_cli_format(CliOutputFormat format) noexcept;

[[nodiscard]] std::wstring_view
Extension_for_image_save_format(ImageSaveFormat format) noexcept;

[[nodiscard]] std::wstring_view
Name_for_image_save_format(ImageSaveFormat format) noexcept;

[[nodiscard]] ImageSaveFormat
Detect_image_save_format_from_path(std::wstring_view path) noexcept;

// Adds the Win32 extended-length prefix (\\?\ or \\?\UNC\) when an absolute
// path reaches or exceeds MAX_PATH (260) characters and is not already prefixed.
[[nodiscard]] std::wstring
Format_win32_extended_length_path(std::wstring_view absolute_path);

} // namespace greenflame::core
