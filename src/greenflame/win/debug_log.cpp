#include "win/debug_log.h"

#if defined(GREENFLAME_LOG)

#include "greenflame_core/rect_px.h"

namespace {

constexpr wchar_t kDebugLogFileName[] = L"greenflame-debug.log";
constexpr DWORD kAppendFileShareMask =
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
constexpr std::array<char, 16> kAsciiHexChars = {
    {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'}};
constexpr size_t kLogLineReserveOverhead = 96;
constexpr size_t kCrashLogBufferBytes = 512;
constexpr size_t kMaxDecimalDigits64 = 20;
constexpr unsigned int kBitsPerHexNibble = 4;
constexpr uint64_t kHexNibbleMask = 0xFu;
constexpr size_t kHex32Width = 8;
constexpr size_t kHex64Width = 16;
constexpr ULONG_PTR kAccessViolationExecuteOp = 8u;

std::atomic<HANDLE> s_crash_log_handle{INVALID_HANDLE_VALUE};
std::atomic<uintptr_t> s_executable_module_base{0};

[[nodiscard]] std::mutex &Debug_log_mutex() noexcept {
    static std::mutex mutex = {};
    return mutex;
}

[[nodiscard]] std::wstring Zero_pad_uint(uint32_t value, size_t width) {
    std::wstring text = std::to_wstring(value);
    if (text.size() < width) {
        text.insert(text.begin(), width - text.size(), L'0');
    }
    return text;
}

[[nodiscard]] std::wstring Build_debug_log_path() {
    std::array<wchar_t, MAX_PATH + 1> temp_path = {};
    DWORD const length =
        GetTempPathW(static_cast<DWORD>(temp_path.size()), temp_path.data());
    if (length == 0 || length >= temp_path.size()) {
        return {};
    }

    std::wstring path(temp_path.data(), static_cast<size_t>(length));
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/') {
        path.push_back(L'\\');
    }
    path += kDebugLogFileName;
    return path;
}

[[nodiscard]] HANDLE Open_safe_debug_log_file(wchar_t const *path) noexcept {
    if (path == nullptr || path[0] == L'\0') {
        return INVALID_HANDLE_VALUE;
    }

    HANDLE const file = CreateFileW(
        path, FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, kAppendFileShareMask, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return INVALID_HANDLE_VALUE;
    }

    BY_HANDLE_FILE_INFORMATION file_info = {};
    if (GetFileInformationByHandle(file, &file_info) == 0 ||
        (file_info.dwFileAttributes &
         (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0 ||
        GetFileType(file) != FILE_TYPE_DISK) {
        CloseHandle(file);
        return INVALID_HANDLE_VALUE;
    }
    return file;
}

[[nodiscard]] std::wstring Build_log_line(std::wstring_view category,
                                          std::wstring_view message) {
    SYSTEMTIME local_time = {};
    GetLocalTime(&local_time);

    std::wstring line = {};
    line.reserve(kLogLineReserveOverhead + category.size() + message.size());
    line += std::to_wstring(local_time.wYear);
    line.push_back(L'-');
    line += Zero_pad_uint(local_time.wMonth, 2);
    line.push_back(L'-');
    line += Zero_pad_uint(local_time.wDay, 2);
    line.push_back(L' ');
    line += Zero_pad_uint(local_time.wHour, 2);
    line.push_back(L':');
    line += Zero_pad_uint(local_time.wMinute, 2);
    line.push_back(L':');
    line += Zero_pad_uint(local_time.wSecond, 2);
    line.push_back(L'.');
    line += Zero_pad_uint(local_time.wMilliseconds, 3);
    line += L" [";
    line += std::to_wstring(GetCurrentProcessId());
    line.push_back(L':');
    line += std::to_wstring(GetCurrentThreadId());
    line += L"] [";
    line.append(category);
    line += L"] ";
    line.append(message);
    line += L"\r\n";
    return line;
}

[[nodiscard]] std::string Utf8_from_wide(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }

    int const required_bytes =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                            nullptr, 0, nullptr, nullptr);
    if (required_bytes <= 0) {
        return {};
    }

    std::string utf8(static_cast<size_t>(required_bytes), '\0');
    int const converted_bytes =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                            utf8.data(), required_bytes, nullptr, nullptr);
    if (converted_bytes != required_bytes) {
        return {};
    }

    return utf8;
}

class FixedAsciiWriter final {
  public:
    explicit FixedAsciiWriter(std::span<char> buffer) noexcept : buffer_(buffer) {}

    void Append(std::string_view text) noexcept {
        for (char const ch : text) {
            Append_char(ch);
        }
    }

    void Append_char(char ch) noexcept {
        if (size_ < buffer_.size()) {
            buffer_[size_] = ch;
            ++size_;
        }
    }

    void Append_uint(uint64_t value, size_t min_width = 1) noexcept {
        std::array<char, kMaxDecimalDigits64> digits = {};
        size_t count = 0;
        do {
            digits[count] = static_cast<char>('0' + (value % 10u));
            value /= 10u;
            ++count;
        } while (value != 0 && count < digits.size());

        for (size_t pad = count; pad < min_width; ++pad) {
            Append_char('0');
        }
        for (size_t i = 0; i < count; ++i) {
            Append_char(digits[count - 1u - i]);
        }
    }

    void Append_hex(uint64_t value, size_t width) noexcept {
        for (size_t index = 0; index < width; ++index) {
            size_t const shift = (width - 1u - index) * kBitsPerHexNibble;
            Append_char(kAsciiHexChars[(value >> shift) & kHexNibbleMask]);
        }
    }

    [[nodiscard]] char const *Data() const noexcept { return buffer_.data(); }
    [[nodiscard]] DWORD Size_dword() const noexcept {
        return static_cast<DWORD>(size_);
    }

  private:
    std::span<char> buffer_ = {};
    size_t size_ = 0;
};

// SEH unhandled exception filter: strictly lock-free and heap-allocation-free
// so a crash while holding Debug_log_mutex() or with a corrupted heap still
// writes a diagnostic line safely to the pre-opened file handle.
LONG WINAPI
Debug_unhandled_exception_filter(EXCEPTION_POINTERS *exception_pointers) noexcept {
    HANDLE const file = s_crash_log_handle.load(std::memory_order_acquire);
    if (file == INVALID_HANDLE_VALUE) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    SYSTEMTIME local_time = {};
    GetLocalTime(&local_time);

    std::array<char, kCrashLogBufferBytes> buffer = {};
    FixedAsciiWriter writer(buffer);
    writer.Append_uint(local_time.wYear, 4);
    writer.Append_char('-');
    writer.Append_uint(local_time.wMonth, 2);
    writer.Append_char('-');
    writer.Append_uint(local_time.wDay, 2);
    writer.Append_char(' ');
    writer.Append_uint(local_time.wHour, 2);
    writer.Append_char(':');
    writer.Append_uint(local_time.wMinute, 2);
    writer.Append_char(':');
    writer.Append_uint(local_time.wSecond, 2);
    writer.Append_char('.');
    writer.Append_uint(local_time.wMilliseconds, 3);
    writer.Append(" [");
    writer.Append_uint(GetCurrentProcessId());
    writer.Append_char(':');
    writer.Append_uint(GetCurrentThreadId());
    writer.Append("] [crash] ");

    if (exception_pointers == nullptr ||
        exception_pointers->ExceptionRecord == nullptr) {
        writer.Append("Unhandled exception with null exception pointers\r\n");
    } else {
        EXCEPTION_RECORD const *const exception_record =
            exception_pointers->ExceptionRecord;
        writer.Append("Unhandled exception code=0x");
        writer.Append_hex(static_cast<uint32_t>(exception_record->ExceptionCode),
                          kHex32Width);
        writer.Append(" address=0x");
        writer.Append_hex(
            reinterpret_cast<uint64_t>(exception_record->ExceptionAddress),
            kHex64Width);

        uintptr_t const module_address =
            s_executable_module_base.load(std::memory_order_acquire);
        if (module_address != 0 && exception_record->ExceptionAddress != nullptr) {
            uintptr_t const exception_address =
                reinterpret_cast<uintptr_t>(exception_record->ExceptionAddress);
            if (exception_address >= module_address) {
                writer.Append(" exe_offset=0x");
                writer.Append_hex(
                    static_cast<uint64_t>(exception_address - module_address),
                    kHex64Width);
            }
        }

        CONTEXT const *const context = exception_pointers->ContextRecord;
        if (context != nullptr) {
#if defined(_M_X64)
            writer.Append(" rip=0x");
            writer.Append_hex(context->Rip, kHex64Width);
            writer.Append(" rsp=0x");
            writer.Append_hex(context->Rsp, kHex64Width);
#elif defined(_M_IX86)
            writer.Append(" eip=0x");
            writer.Append_hex(context->Eip, kHex32Width);
            writer.Append(" esp=0x");
            writer.Append_hex(context->Esp, kHex32Width);
#endif
        }

        if (exception_record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
            exception_record->NumberParameters >= 2) {
            writer.Append(" access=");
            ULONG_PTR const operation = exception_record->ExceptionInformation[0];
            if (operation == 0u) {
                writer.Append("read");
            } else if (operation == 1u) {
                writer.Append("write");
            } else if (operation == kAccessViolationExecuteOp) {
                writer.Append("execute");
            } else {
                writer.Append("unknown");
            }
            writer.Append(" target=0x");
            writer.Append_hex(
                static_cast<uint64_t>(exception_record->ExceptionInformation[1]),
                kHex64Width);
        }
        writer.Append("\r\n");
    }

    DWORD written = 0;
    (void)WriteFile(file, writer.Data(), writer.Size_dword(), &written, nullptr);
    return EXCEPTION_CONTINUE_SEARCH;
}

} // namespace

namespace greenflame {

std::wstring const &Debug_log_path() noexcept {
    static std::wstring *const kPath = new std::wstring(Build_debug_log_path());
    return *kPath;
}

void Debug_log_write(std::wstring_view category, std::wstring_view message) noexcept {
    try {
        std::wstring const &path = Debug_log_path();
        if (path.empty()) {
            return;
        }
        std::lock_guard<std::mutex> const lock(Debug_log_mutex());
        std::wstring const line = Build_log_line(category, message);
        std::string const utf8_line = Utf8_from_wide(line);
        if (utf8_line.empty() || utf8_line.size() > std::numeric_limits<DWORD>::max()) {
            return;
        }

        HANDLE const file = Open_safe_debug_log_file(path.c_str());
        if (file == INVALID_HANDLE_VALUE) {
            return;
        }

        DWORD written = 0;
        (void)WriteFile(file, utf8_line.data(), static_cast<DWORD>(utf8_line.size()),
                        &written, nullptr);
        CloseHandle(file);
    } catch (...) {
    }
}

void Install_debug_crash_logging() noexcept {
    try {
        s_executable_module_base.store(
            reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),
            std::memory_order_release);
        std::wstring const &path = Debug_log_path();
        if (!path.empty() && s_crash_log_handle.load(std::memory_order_acquire) ==
                                 INVALID_HANDLE_VALUE) {
            HANDLE const file = Open_safe_debug_log_file(path.c_str());
            if (file != INVALID_HANDLE_VALUE) {
                HANDLE expected = INVALID_HANDLE_VALUE;
                if (!s_crash_log_handle.compare_exchange_strong(
                        expected, file, std::memory_order_acq_rel)) {
                    CloseHandle(file);
                }
            }
        }
        SetUnhandledExceptionFilter(Debug_unhandled_exception_filter);
        Debug_log_write(L"crash", L"Installed unhandled exception logger");
    } catch (...) {
    }
}

std::wstring Format_rect_for_debug_log(core::RectPx rect) {
    rect = rect.Normalized();
    std::wstring text = L"[";
    text += std::to_wstring(rect.left);
    text += L",";
    text += std::to_wstring(rect.top);
    text += L" -> ";
    text += std::to_wstring(rect.right);
    text += L",";
    text += std::to_wstring(rect.bottom);
    text += L"]";
    return text;
}

std::wstring Format_hwnd_for_debug_log(HWND hwnd) {
    return std::to_wstring(reinterpret_cast<uintptr_t>(hwnd));
}

} // namespace greenflame

#endif
