#pragma once

// Save GdiCaptureResult to PNG or JPEG via Windows Imaging Component (WIC).

#include "win/gdi_capture.h"

namespace greenflame::core {
enum class ImageSaveFormat : uint8_t;
struct AppConfig;
} // namespace greenflame::core

namespace greenflame {

// Writes the capture to PNG or JPEG. Path is UTF-16 (wchar_t).
bool Save_capture_to_png(GdiCaptureResult const &capture, wchar_t const *path);
bool Save_capture_to_jpeg(GdiCaptureResult const &capture, wchar_t const *path);

// Dispatches to the appropriate encoder based on format.
bool Save_capture_to_file(GdiCaptureResult const &capture, wchar_t const *path,
                          core::ImageSaveFormat format);

// Atomically reserves an exact file path (with CREATE_NEW and exclusive share mode)
// until Save_capture_to_file writes it or Release_and_delete_reserved_file_path
// deletes it. Sets already_exists when the path already exists.
[[nodiscard]] bool Try_reserve_exact_file_path(std::wstring_view path,
                                               bool &already_exists) noexcept;

// Atomically reserves a writable file path. The returned file path exists
// (created as an empty placeholder) and is exclusively held until saved or released.
// If the requested path is already taken, a numeric suffix is appended.
// Returns empty string on failure.
[[nodiscard]] std::wstring
Reserve_unique_file_path(std::wstring_view desired_path) noexcept;

// Releases and deletes a path previously reserved by Try_reserve_exact_file_path
// or Reserve_unique_file_path via its held handle. Returns true if the path was
// actively reserved by this process.
bool Release_and_delete_reserved_file_path(std::wstring_view path) noexcept;

// Returns the filenames (not full paths) of all non-directory entries in dir.
[[nodiscard]] std::vector<std::wstring> List_directory_filenames(std::wstring_view dir);

// Resolves the default "<Pictures>\greenflame" save directory, falling back to
// "<USERPROFILE>\greenflame" when Pictures cannot be queried, or empty on failure.
[[nodiscard]] std::wstring Resolve_default_pictures_save_directory();

// Returns the best initial directory for a Save As dialog.
// Prefers last_save_as_dir, then default_save_dir, then the greenflame subfolder
// of the user's Pictures folder (creating it if necessary).
[[nodiscard]] std::wstring
Resolve_initial_save_directory(core::AppConfig const *config);

} // namespace greenflame
