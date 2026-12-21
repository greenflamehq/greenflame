#include "greenflame_core/output_path.h"

namespace greenflame::core {

namespace {

[[nodiscard]] bool Is_ascii_letter(wchar_t ch) noexcept {
    return (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z');
}

[[nodiscard]] bool Has_control_character(std::wstring_view value) noexcept {
    for (wchar_t const ch : value) {
        if (static_cast<unsigned>(ch) < 0x20u) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool Has_disallowed_colon(std::wstring_view path) noexcept {
    size_t allowed_colon_index = std::wstring_view::npos;
    if (path.size() >= 2 && Is_ascii_letter(path[0]) && path[1] == L':') {
        allowed_colon_index = 1;
    }
    for (size_t i = 0; i < path.size(); ++i) {
        if (path[i] == L':' && i != allowed_colon_index) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool Has_invalid_filename_character(std::wstring_view filename) noexcept {
    static constexpr std::wstring_view kInvalid = L"\\/:*?\"<>|";
    for (wchar_t const ch : filename) {
        if (static_cast<unsigned>(ch) < 0x20u ||
            kInvalid.find(ch) != std::wstring_view::npos) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::wstring_view
Extract_filename_component(std::wstring_view path) noexcept {
    size_t const slash = path.find_last_of(L"\\/");
    if (slash != std::wstring_view::npos) {
        return path.substr(slash + 1);
    }
    if (path.size() >= 2 && Is_ascii_letter(path[0]) && path[1] == L':') {
        return path.substr(2);
    }
    return path;
}

} // namespace

OutputPathExtensionResult Inspect_output_path_extension(std::wstring_view path) {
    OutputPathExtensionResult result{};
    size_t const slash = path.find_last_of(L"\\/");
    size_t const dot = path.find_last_of(L'.');
    if (dot == std::wstring_view::npos ||
        (slash != std::wstring_view::npos && dot < slash)) {
        result.kind = OutputPathExtensionKind::None;
        return result;
    }

    std::wstring ext(path.substr(dot));
    for (wchar_t &ch : ext) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    result.extension = ext;

    if (ext == L".png") {
        result.kind = OutputPathExtensionKind::Supported;
        result.format = ImageSaveFormat::Png;
        return result;
    }
    if (ext == L".jpg" || ext == L".jpeg") {
        result.kind = OutputPathExtensionKind::Supported;
        result.format = ImageSaveFormat::Jpeg;
        return result;
    }
    if (ext == L".bmp") {
        result.kind = OutputPathExtensionKind::Supported;
        result.format = ImageSaveFormat::Bmp;
        return result;
    }

    result.kind = OutputPathExtensionKind::Unsupported;
    return result;
}

ResolveExplicitPathResult
Resolve_explicit_output_path(std::wstring_view explicit_path,
                             ImageSaveFormat default_format,
                             std::optional<CliOutputFormat> cli_format) {
    ResolveExplicitPathResult result{};
    if (explicit_path.empty()) {
        result.error_message = L"Error: --output path is empty.";
        return result;
    }
    if (Has_control_character(explicit_path)) {
        result.error_message = L"Error: --output path contains control characters.";
        return result;
    }
    if (explicit_path.back() == L'\\' || explicit_path.back() == L'/') {
        result.error_message =
            L"Error: --output path must name a file, not a directory.";
        return result;
    }
    if (Has_disallowed_colon(explicit_path)) {
        result.error_message =
            L"Error: --output path must not contain NTFS alternate data streams.";
        return result;
    }

    std::wstring_view const filename = Extract_filename_component(explicit_path);
    if (filename.empty() || filename == L"." || filename == L".." ||
        filename.back() == L' ' || Has_invalid_filename_character(filename)) {
        result.error_message = L"Error: --output path has an invalid filename.";
        return result;
    }
    if (Is_windows_reserved_device_name(filename)) {
        result.error_message =
            L"Error: --output path uses a reserved Windows device name.";
        return result;
    }

    OutputPathExtensionResult const ext = Inspect_output_path_extension(explicit_path);
    if (ext.kind == OutputPathExtensionKind::Unsupported) {
        result.error_message = L"Error: --output has unsupported extension ";
        result.error_message += ext.extension;
        result.error_message +=
            L". Supported extensions are .png, .jpg/.jpeg, and .bmp.";
        return result;
    }

    if (ext.kind == OutputPathExtensionKind::Supported) {
        if (cli_format.has_value()) {
            ImageSaveFormat const requested =
                Image_save_format_from_cli_format(*cli_format);
            if (requested != ext.format) {
                result.error_message = L"Error: --output extension ";
                result.error_message += ext.extension;
                result.error_message += L" conflicts with --format ";
                result.error_message += Name_for_image_save_format(requested);
                result.error_message += L".";
                return result;
            }
        }
        result.ok = true;
        result.path = std::wstring(explicit_path);
        result.format = ext.format;
        return result;
    }

    result.ok = true;
    result.path = std::wstring(explicit_path);
    result.path += Extension_for_image_save_format(default_format);
    result.format = default_format;
    return result;
}

} // namespace greenflame::core
