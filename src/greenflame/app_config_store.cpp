#include "app_config_store.h"
#include "greenflame_core/app_config_json.h"

namespace greenflame {

namespace {

constexpr uintmax_t kMaxConfigFileBytes = 4ull * 1024ull * 1024ull;
constexpr size_t kConfigIoChunkBytes = 64ull * 1024ull;
constexpr uint32_t kMaxTempConfigFileAttempts = 64;
constexpr DWORD kConfigReadShareMode =
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

class ScopedFileHandle final {
  public:
    explicit ScopedFileHandle(HANDLE handle = INVALID_HANDLE_VALUE) noexcept
        : handle_(handle) {}
    ~ScopedFileHandle() { Reset(); }

    ScopedFileHandle(ScopedFileHandle const &) = delete;
    ScopedFileHandle &operator=(ScopedFileHandle const &) = delete;

    [[nodiscard]] HANDLE Get() const noexcept { return handle_; }
    [[nodiscard]] bool Is_valid() const noexcept {
        return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
    }

    void Mark_delete_on_close() noexcept {
        if (!Is_valid()) {
            return;
        }
        FILE_DISPOSITION_INFO disp{};
        disp.DeleteFile = TRUE;
        (void)SetFileInformationByHandle(handle_, FileDispositionInfo, &disp,
                                         sizeof(disp));
    }

    void Reset(HANDLE handle = INVALID_HANDLE_VALUE) noexcept {
        if (Is_valid()) {
            CloseHandle(handle_);
        }
        handle_ = handle;
    }

  private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
};

[[nodiscard]] std::filesystem::path Get_config_path() {
    std::array<wchar_t, MAX_PATH> home = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, 0, home.data())) ||
        home[0] == L'\0') {
        return {};
    }
    std::filesystem::path path(home.data());
    path /= L".config";
    path /= L"greenflame";
    path /= L"greenflame.json";
    return path;
}

[[nodiscard]] std::optional<std::string>
Read_text_file(std::filesystem::path const &path) {
    ScopedFileHandle const file(
        CreateFileW(path.c_str(), GENERIC_READ, kConfigReadShareMode, nullptr,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.Is_valid()) {
        return std::nullopt;
    }

    LARGE_INTEGER file_size = {};
    if (GetFileSizeEx(file.Get(), &file_size) == 0 || file_size.QuadPart < 0 ||
        static_cast<uintmax_t>(file_size.QuadPart) > kMaxConfigFileBytes) {
        return std::nullopt;
    }

    try {
        std::string content;
        content.reserve(static_cast<size_t>(file_size.QuadPart));
        std::array<char, kConfigIoChunkBytes> buffer = {};
        for (;;) {
            DWORD bytes_read = 0;
            if (ReadFile(file.Get(), buffer.data(), static_cast<DWORD>(buffer.size()),
                         &bytes_read, nullptr) == 0) {
                return std::nullopt;
            }
            if (bytes_read == 0) {
                break;
            }
            size_t const got = static_cast<size_t>(bytes_read);
            if (got > static_cast<size_t>(kMaxConfigFileBytes) - content.size()) {
                return std::nullopt;
            }
            content.append(buffer.data(), got);
        }
        return content;
    } catch (std::bad_alloc const &) {
        return std::nullopt;
    }
}

[[nodiscard]] bool Create_unique_sibling_temp_file(std::filesystem::path const &dir,
                                                   std::filesystem::path &temp_path,
                                                   ScopedFileHandle &handle) {
    static std::atomic<uint64_t> temp_sequence{0};
    DWORD const pid = GetCurrentProcessId();
    ULONGLONG const tick = GetTickCount64();

    for (uint32_t attempt = 0; attempt < kMaxTempConfigFileAttempts; ++attempt) {
        uint64_t const seq = temp_sequence.fetch_add(1, std::memory_order_relaxed);
        std::wstring filename = L"greenflame.json.";
        filename += std::to_wstring(pid);
        filename.push_back(L'.');
        filename += std::to_wstring(tick);
        filename.push_back(L'.');
        filename += std::to_wstring(seq);
        filename += L".tmp";

        std::filesystem::path candidate = dir / filename;
        HANDLE const raw_handle = CreateFileW(
            candidate.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (raw_handle != INVALID_HANDLE_VALUE) {
            temp_path = std::move(candidate);
            handle.Reset(raw_handle);
            return true;
        }

        DWORD const error = GetLastError();
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) {
            return false;
        }
    }
    return false;
}

[[nodiscard]] bool Write_all_bytes(HANDLE file, std::string_view data) noexcept {
    std::span<char const> const bytes(data);
    size_t total_written = 0;
    while (total_written < bytes.size()) {
        std::span<char const> const remaining = bytes.subspan(total_written);
        DWORD const chunk =
            static_cast<DWORD>((std::min)(remaining.size(), kConfigIoChunkBytes));
        DWORD written = 0;
        if (WriteFile(file, remaining.data(), chunk, &written, nullptr) == 0 ||
            written == 0) {
            return false;
        }
        total_written += static_cast<size_t>(written);
    }
    return true;
}

[[nodiscard]] std::wstring
Build_config_issue_detail(core::AppConfigDiagnostic const &diagnostic) {
    std::wstring detail = {};
    if (!diagnostic.message.empty()) {
        if (diagnostic.line.has_value() && diagnostic.column.has_value()) {
            detail += L"Line ";
            detail += std::to_wstring(*diagnostic.line);
            detail += L", column ";
            detail += std::to_wstring(*diagnostic.column);
            detail += L": ";
        }
        detail += diagnostic.message;
    }
    return detail;
}

[[nodiscard]] AppConfigLoadIssue
Build_config_issue(core::AppConfigDiagnostic const &diagnostic) {
    return AppConfigLoadIssue{
        L"The config file has an error.", Build_config_issue_detail(diagnostic),
        L"Using defaults for anything that could not be loaded. The file will not "
        L"be saved until it is fixed, and transient changes may be lost after a "
        L"valid reload."};
}

[[nodiscard]] bool Can_overwrite_config_file(std::filesystem::path const &path) {
    std::error_code exists_ec;
    bool const exists = std::filesystem::exists(path, exists_ec);
    if (exists_ec) {
        return false;
    }
    if (!exists) {
        return true;
    }

    std::optional<std::string> const existing_text = Read_text_file(path);
    if (!existing_text.has_value()) {
        return false;
    }

    return !core::Parse_app_config_json_with_diagnostics(*existing_text).Has_error();
}

struct LastSavedConfigState final {
    LastSavedConfigState() = default;
    LastSavedConfigState(LastSavedConfigState const &) = delete;
    LastSavedConfigState &operator=(LastSavedConfigState const &) = delete;
    LastSavedConfigState(LastSavedConfigState &&) = delete;
    LastSavedConfigState &operator=(LastSavedConfigState &&) = delete;

    std::mutex mutex = {};
    std::optional<std::string> json = std::nullopt;
};

[[nodiscard]] LastSavedConfigState &Last_saved_config_state() {
    CLANG_WARN_IGNORE_PUSH("-Wexit-time-destructors")
    static LastSavedConfigState state;
    CLANG_WARN_IGNORE_POP()
    return state;
}

[[nodiscard]] std::optional<std::string> Copy_last_saved_config_json() {
    LastSavedConfigState &state = Last_saved_config_state();
    std::scoped_lock<std::mutex> const lock(state.mutex);
    return state.json;
}

void Record_last_saved_config_json(std::string json) {
    LastSavedConfigState &state = Last_saved_config_state();
    std::scoped_lock<std::mutex> const lock(state.mutex);
    state.json = std::move(json);
}

[[nodiscard]] AppConfigLoadResult Load_app_config_impl(bool skip_parse_if_self_saved) {
    AppConfigLoadResult result = {};
    result.path = Get_config_path();
    if (result.path.empty()) {
        result.issue =
            AppConfigLoadIssue{L"The config file path could not be resolved.",
                               {},
                               L"Using defaults for this session."};
        return result;
    }
    std::error_code exists_ec;
    bool const config_exists = std::filesystem::exists(result.path, exists_ec);
    if (exists_ec) {
        result.issue = AppConfigLoadIssue{
            L"The config file could not be accessed.",
            {},
            L"Using defaults for this session. The file will not be saved until "
            L"it can be read again."};
        return result;
    }
    if (!config_exists) {
        (void)Save_app_config(result.config); // creates dir + empty file on first run
        return result;
    }

    try {
        std::optional<std::string> const json_text = Read_text_file(result.path);
        if (!json_text.has_value()) {
            result.issue = AppConfigLoadIssue{
                L"The config file could not be read.",
                {},
                L"Using defaults for this session. The file will not be saved until "
                L"it can be read again."};
            return result;
        }

        std::optional<std::string> const last_saved = Copy_last_saved_config_json();
        std::optional<std::string_view> const last_saved_view =
            last_saved.has_value() ? std::optional<std::string_view>{*last_saved}
                                   : std::nullopt;
        result.matched_last_saved_json =
            core::Is_self_triggered_config_write(last_saved_view, *json_text);
        if (skip_parse_if_self_saved && result.matched_last_saved_json) {
            return result;
        }

        core::AppConfigParseResult const parsed =
            core::Parse_app_config_json_with_diagnostics(*json_text);
        result.config = parsed.config;
        if (parsed.diagnostic.has_value()) {
            result.issue = Build_config_issue(*parsed.diagnostic);
        }
    } catch (...) {
        result.issue = AppConfigLoadIssue{
            L"The config file could not be loaded.",
            {},
            L"Using defaults for this session. The file will not be saved until it "
            L"is fixed."};
    }
    return result;
}

} // namespace

std::filesystem::path Get_app_config_dir() {
    std::filesystem::path const path = Get_config_path();
    if (path.empty()) {
        return {};
    }
    return path.parent_path();
}

std::filesystem::path Get_config_file_path() { return Get_config_path(); }

AppConfigLoadResult Load_app_config() { return Load_app_config_impl(false); }

AppConfigLoadResult Load_app_config_for_reload(bool skip_parse_if_self_saved) {
    return Load_app_config_impl(skip_parse_if_self_saved);
}

bool Save_app_config(core::AppConfig const &config) {
    std::filesystem::path const path = Get_config_path();
    if (path.empty()) {
        return false;
    }
    try {
        if (!Can_overwrite_config_file(path)) {
            return false;
        }

        std::filesystem::path const parent_dir = path.parent_path();
        if (parent_dir.empty()) {
            return false;
        }
        std::error_code dir_ec;
        (void)std::filesystem::create_directories(parent_dir, dir_ec);
        if (dir_ec) {
            return false;
        }

        std::string const json_str = core::Serialize_app_config_json(config);
        std::filesystem::path temp_path;
        ScopedFileHandle temp_file;
        if (!Create_unique_sibling_temp_file(parent_dir, temp_path, temp_file)) {
            return false;
        }

        if (!Write_all_bytes(temp_file.Get(), json_str) ||
            FlushFileBuffers(temp_file.Get()) == 0) {
            temp_file.Mark_delete_on_close();
            return false;
        }
        temp_file.Reset();

        if (MoveFileExW(temp_path.c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
            (void)DeleteFileW(temp_path.c_str());
            return false;
        }
        Record_last_saved_config_json(json_str);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace greenflame
