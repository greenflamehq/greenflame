// Save GdiCaptureResult to PNG or JPEG via Windows Imaging Component (WIC).

#include "win/save_image.h"

#include "greenflame_core/app_config.h"
#include "greenflame_core/save_image_policy.h"

#pragma comment(lib, "Windowscodecs.lib")

namespace greenflame {

namespace {

constexpr DWORD kMaxWin32PathChars = 32768;
constexpr uint32_t kMaxTempFileAttempts = 64;
constexpr uint32_t kMaxUniquePathSuffix = 10000;

// Minimal RAII wrapper for COM pointers (auto-Release on scope exit).
template <typename T> struct ComPtr {
    T *p = nullptr;
    ComPtr() = default;
    ~ComPtr() {
        if (p) p->Release();
    }
    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;
    T **operator&() { return &p; }
    T *operator->() { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// RAII guard for CoInitializeEx / CoUninitialize.
struct CoInitGuard {
    bool owned;
    explicit CoInitGuard(bool b) : owned(b) {}
    ~CoInitGuard() {
        if (owned) CoUninitialize();
    }
    CoInitGuard(const CoInitGuard &) = delete;
    CoInitGuard &operator=(const CoInitGuard &) = delete;
};

class ScopedFileHandle final {
  public:
    ScopedFileHandle() noexcept = default;
    explicit ScopedFileHandle(HANDLE handle) noexcept : handle_(handle) {}
    ~ScopedFileHandle() { Reset(); }

    ScopedFileHandle(ScopedFileHandle const &) = delete;
    ScopedFileHandle &operator=(ScopedFileHandle const &) = delete;

    ScopedFileHandle(ScopedFileHandle &&other) noexcept : handle_(other.handle_) {
        other.handle_ = INVALID_HANDLE_VALUE;
    }

    ScopedFileHandle &operator=(ScopedFileHandle &&other) noexcept {
        if (this != &other) {
            Reset(other.handle_);
            other.handle_ = INVALID_HANDLE_VALUE;
        }
        return *this;
    }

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

// IStream adapter over an existing Win32 file HANDLE (non-owning).
// Allows WIC to write directly into an exclusively-held CREATE_NEW handle
// without ever reopening the target by path.
class Win32HandleStream final : public IStream {
  public:
    explicit Win32HandleStream(HANDLE file_handle) noexcept
        : file_handle_(file_handle) {}

    Win32HandleStream(Win32HandleStream const &) = delete;
    Win32HandleStream &operator=(Win32HandleStream const &) = delete;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                             void **ppv_object) noexcept override {
        if (ppv_object == nullptr) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_ISequentialStream ||
            riid == IID_IStream) {
            *ppv_object = static_cast<IStream *>(this);
            AddRef();
            return S_OK;
        }
        *ppv_object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() noexcept override {
        return ref_count_.fetch_add(1u, std::memory_order_relaxed) + 1u;
    }

    ULONG STDMETHODCALLTYPE Release() noexcept override {
        ULONG const remaining =
            ref_count_.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
        if (remaining == 0u) {
            delete this;
        }
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE Read(void *pv, ULONG cb,
                                   ULONG *pcb_read) noexcept override {
        if (cb == 0u) {
            if (pcb_read != nullptr) {
                *pcb_read = 0u;
            }
            return S_OK;
        }
        if (pv == nullptr) {
            return STG_E_INVALIDPOINTER;
        }
        DWORD bytes_read = 0;
        if (ReadFile(file_handle_, pv, cb, &bytes_read, nullptr) == 0) {
            if (pcb_read != nullptr) {
                *pcb_read = 0u;
            }
            return HRESULT_FROM_WIN32(GetLastError());
        }
        if (pcb_read != nullptr) {
            *pcb_read = bytes_read;
        }
        return bytes_read == cb ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Write(void const *pv, ULONG cb,
                                    ULONG *pcb_written) noexcept override {
        if (cb == 0u) {
            if (pcb_written != nullptr) {
                *pcb_written = 0u;
            }
            return S_OK;
        }
        if (pv == nullptr) {
            return STG_E_INVALIDPOINTER;
        }

        CLANG_WARN_IGNORE_PUSH("-Wunsafe-buffer-usage-in-container")
        std::span<uint8_t const> const input(reinterpret_cast<uint8_t const *>(pv),
                                             static_cast<size_t>(cb));
        CLANG_WARN_IGNORE_POP()

        size_t total_written = 0;
        while (total_written < input.size()) {
            std::span<uint8_t const> const remaining = input.subspan(total_written);
            DWORD written = 0;
            if (WriteFile(file_handle_, remaining.data(),
                          static_cast<DWORD>(remaining.size()), &written,
                          nullptr) == 0) {
                if (pcb_written != nullptr) {
                    *pcb_written = static_cast<ULONG>(total_written);
                }
                return HRESULT_FROM_WIN32(GetLastError());
            }
            if (written == 0u) {
                break;
            }
            total_written += static_cast<size_t>(written);
        }
        if (pcb_written != nullptr) {
            *pcb_written = static_cast<ULONG>(total_written);
        }
        return total_written == input.size() ? S_OK : STG_E_WRITEFAULT;
    }

    HRESULT STDMETHODCALLTYPE
    Seek(LARGE_INTEGER dlib_move, DWORD dw_origin,
         ULARGE_INTEGER *plib_new_position) noexcept override {
        DWORD move_method = FILE_BEGIN;
        switch (dw_origin) {
        case STREAM_SEEK_SET:
            move_method = FILE_BEGIN;
            break;
        case STREAM_SEEK_CUR:
            move_method = FILE_CURRENT;
            break;
        case STREAM_SEEK_END:
            move_method = FILE_END;
            break;
        default:
            return STG_E_INVALIDFUNCTION;
        }
        LARGE_INTEGER new_pos = {};
        if (SetFilePointerEx(file_handle_, dlib_move, &new_pos, move_method) == 0) {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        if (plib_new_position != nullptr) {
            plib_new_position->QuadPart = static_cast<ULONGLONG>(new_pos.QuadPart);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER lib_new_size) noexcept override {
        LARGE_INTEGER const zero = {};
        LARGE_INTEGER saved_pos = {};
        if (SetFilePointerEx(file_handle_, zero, &saved_pos, FILE_CURRENT) == 0) {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        LARGE_INTEGER target_pos = {};
        target_pos.QuadPart = static_cast<LONGLONG>(lib_new_size.QuadPart);
        if (SetFilePointerEx(file_handle_, target_pos, nullptr, FILE_BEGIN) == 0 ||
            SetEndOfFile(file_handle_) == 0) {
            DWORD const error = GetLastError();
            (void)SetFilePointerEx(file_handle_, saved_pos, nullptr, FILE_BEGIN);
            return HRESULT_FROM_WIN32(error);
        }
        (void)SetFilePointerEx(file_handle_, saved_pos, nullptr, FILE_BEGIN);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *,
                                     ULARGE_INTEGER *) noexcept override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE Commit(DWORD) noexcept override { return S_OK; }

    HRESULT STDMETHODCALLTYPE Revert() noexcept override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER,
                                         DWORD) noexcept override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER,
                                           DWORD) noexcept override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE Stat(STATSTG *pstatstg, DWORD) noexcept override {
        if (pstatstg == nullptr) {
            return STG_E_INVALIDPOINTER;
        }
        *pstatstg = {};
        pstatstg->type = STGTY_STREAM;
        LARGE_INTEGER file_size = {};
        if (GetFileSizeEx(file_handle_, &file_size) == 0) {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        pstatstg->cbSize.QuadPart = static_cast<ULONGLONG>(file_size.QuadPart);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Clone(IStream **) noexcept override { return E_NOTIMPL; }

  private:
    HANDLE file_handle_ = INVALID_HANDLE_VALUE;
    std::atomic<ULONG> ref_count_{1u};
};

[[nodiscard]] std::wstring To_canonical_win32_path(std::wstring_view path) {
    if (path.empty()) {
        return {};
    }
    if (path.starts_with(L"\\\\?\\") || path.starts_with(L"\\\\.\\")) {
        return std::wstring(path);
    }

    std::wstring const input(path);
    std::wstring full(MAX_PATH, L'\0');
    for (;;) {
        DWORD const capacity = static_cast<DWORD>(full.size());
        DWORD const written =
            GetFullPathNameW(input.c_str(), capacity, full.data(), nullptr);
        if (written == 0) {
            return {};
        }
        if (written < capacity) {
            full.resize(static_cast<size_t>(written));
            break;
        }
        if (written > kMaxWin32PathChars) {
            return {};
        }
        full.resize(static_cast<size_t>(written) + 1u);
    }
    return core::Format_win32_extended_length_path(full);
}

[[nodiscard]] bool Paths_equal_ignore_case(std::wstring const &lhs,
                                           std::wstring const &rhs) noexcept {
    return CompareStringOrdinal(lhs.c_str(), -1, rhs.c_str(), -1, TRUE) == CSTR_EQUAL;
}

class ReservedFileRegistry final {
  public:
    ReservedFileRegistry() = default;

    ReservedFileRegistry(ReservedFileRegistry const &) = delete;
    ReservedFileRegistry &operator=(ReservedFileRegistry const &) = delete;

    void Add(std::wstring canonical_path, ScopedFileHandle handle) {
        std::lock_guard<std::mutex> const lock(mutex_);
        entries_.emplace_back(std::move(canonical_path), std::move(handle));
    }

    [[nodiscard]] ScopedFileHandle Take(std::wstring const &canonical_path) noexcept {
        std::lock_guard<std::mutex> const lock(mutex_);
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (Paths_equal_ignore_case(entries_[i].canonical_path, canonical_path)) {
                ScopedFileHandle handle = std::move(entries_[i].handle);
                entries_.erase(entries_.begin() + static_cast<ptrdiff_t>(i));
                return handle;
            }
        }
        return ScopedFileHandle{};
    }

  private:
    struct Entry final {
        Entry(std::wstring path_value, ScopedFileHandle file_handle) noexcept
            : canonical_path(std::move(path_value)), handle(std::move(file_handle)) {}
        ~Entry() = default;

        Entry(Entry const &) = delete;
        Entry &operator=(Entry const &) = delete;
        Entry(Entry &&) noexcept = default;
        Entry &operator=(Entry &&) noexcept = default;

        std::wstring canonical_path = {};
        ScopedFileHandle handle = {};
    };

    std::mutex mutex_ = {};
    std::vector<Entry> entries_ = {};
};

[[nodiscard]] ReservedFileRegistry &Get_reserved_file_registry() {
    static ReservedFileRegistry *const kRegistry = new ReservedFileRegistry();
    return *kRegistry;
}

[[nodiscard]] bool Save_capture_via_wic_handle(GdiCaptureResult const &capture,
                                               HANDLE file_handle,
                                               REFGUID container_format) {
    if (!capture.Is_valid() || file_handle == nullptr ||
        file_handle == INVALID_HANDLE_VALUE) {
        return false;
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool coinit = SUCCEEDED(hr);
    if (hr == RPC_E_CHANGED_MODE) {
        coinit = false;
    } else if (FAILED(hr)) {
        return false;
    }
    CoInitGuard const co_guard(coinit);

    ComPtr<IWICImagingFactory> factory;
    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) return false;

    ComPtr<IWICBitmap> wic_bitmap;
    // GDI capture bitmaps are treated as opaque screenshots. Their alpha bytes are
    // not a reliable part of the image content, so preserve RGB and force opaque
    // output.
    hr = factory->CreateBitmapFromHBITMAP(
        capture.bitmap, nullptr, WICBitmapAlphaChannelOption::WICBitmapIgnoreAlpha,
        &wic_bitmap);
    if (FAILED(hr) || !wic_bitmap) return false;

    ComPtr<IStream> handle_stream;
    handle_stream.p = new (std::nothrow) Win32HandleStream(file_handle);
    if (!handle_stream) return false;

    ComPtr<IWICStream> stream;
    hr = factory->CreateStream(&stream);
    if (FAILED(hr) || !stream) return false;

    hr = stream->InitializeFromIStream(handle_stream.p);
    if (FAILED(hr)) return false;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(container_format, nullptr, &encoder);
    if (FAILED(hr) || !encoder) return false;

    hr = encoder->Initialize(stream.p, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return false;

    ComPtr<IWICBitmapFrameEncode> frame_encode;
    IPropertyBag2 *props = nullptr;
    hr = encoder->CreateNewFrame(&frame_encode, &props);
    if (FAILED(hr) || !frame_encode) return false;
    if (props) {
        props->Release();
        props = nullptr;
    }

    hr = frame_encode->Initialize(nullptr);
    if (FAILED(hr)) return false;

    hr = frame_encode->SetSize(static_cast<UINT>(capture.width),
                               static_cast<UINT>(capture.height));
    if (FAILED(hr)) return false;

    WICPixelFormatGUID pixel_format = GUID_WICPixelFormat32bppBGRA;
    hr = frame_encode->SetPixelFormat(&pixel_format);
    if (FAILED(hr)) return false;

    hr = frame_encode->WriteSource(wic_bitmap.p, nullptr);
    if (FAILED(hr)) return false;

    hr = frame_encode->Commit();
    if (FAILED(hr)) return false;

    hr = encoder->Commit();
    return SUCCEEDED(hr);
}

[[nodiscard]] bool Write_capture_to_handle(GdiCaptureResult const &capture,
                                           HANDLE file_handle,
                                           core::ImageSaveFormat format) {
    LARGE_INTEGER const zero = {};
    if (SetFilePointerEx(file_handle, zero, nullptr, FILE_BEGIN) == 0 ||
        SetEndOfFile(file_handle) == 0) {
        return false;
    }
    if (format == core::ImageSaveFormat::Jpeg) {
        return Save_capture_via_wic_handle(capture, file_handle,
                                           GUID_ContainerFormatJpeg);
    }
    if (format == core::ImageSaveFormat::Bmp) {
        return Save_capture_to_bmp_handle(capture, file_handle);
    }
    return Save_capture_via_wic_handle(capture, file_handle, GUID_ContainerFormatPng);
}

[[nodiscard]] bool Create_unique_sibling_temp_file(std::wstring_view target_win32_path,
                                                   std::wstring &temp_win32_path,
                                                   ScopedFileHandle &handle) {
    temp_win32_path.clear();
    handle.Reset();

    size_t const last_separator = target_win32_path.find_last_of(L"\\/");
    if (last_separator == std::wstring_view::npos) {
        return false;
    }
    std::wstring_view const directory_prefix =
        target_win32_path.substr(0, last_separator + 1u);

    static std::atomic<uint64_t> temp_sequence{0};
    DWORD const pid = GetCurrentProcessId();
    ULONGLONG const tick = GetTickCount64();

    for (uint32_t attempt = 0; attempt < kMaxTempFileAttempts; ++attempt) {
        uint64_t const seq = temp_sequence.fetch_add(1u, std::memory_order_relaxed);
        std::wstring candidate(directory_prefix);
        candidate += L"gf-";
        candidate += std::to_wstring(pid);
        candidate.push_back(L'-');
        candidate += std::to_wstring(tick);
        candidate.push_back(L'-');
        candidate += std::to_wstring(seq);
        candidate += L".tmp";

        std::wstring const win32_candidate =
            core::Format_win32_extended_length_path(candidate);
        HANDLE const raw_handle = CreateFileW(
            win32_candidate.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr,
            CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (raw_handle != INVALID_HANDLE_VALUE) {
            temp_win32_path = win32_candidate;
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

[[nodiscard]] std::wstring Build_suffixed_path(std::wstring_view path,
                                               uint32_t suffix) {
    size_t const last_separator = path.find_last_of(L"\\/");
    size_t const last_dot = path.find_last_of(L'.');
    bool const has_extension =
        last_dot != std::wstring_view::npos &&
        (last_separator == std::wstring_view::npos || last_dot > last_separator);

    std::wstring out;
    if (has_extension) {
        out.assign(path.substr(0, last_dot));
    } else {
        out.assign(path);
    }
    out += L"-";
    out += std::to_wstring(suffix);
    if (has_extension) {
        out += path.substr(last_dot);
    }
    return out;
}

[[nodiscard]] std::wstring Append_greenflame_subdir(std::wstring_view base_dir) {
    if (base_dir.empty()) {
        return {};
    }
    std::wstring dir(base_dir);
    if (dir.back() != L'\\' && dir.back() != L'/') {
        dir.push_back(L'\\');
    }
    dir += L"greenflame";
    return dir;
}

[[nodiscard]] std::wstring Query_env_var(wchar_t const *name) {
    DWORD const required = GetEnvironmentVariableW(name, nullptr, 0);
    if (required == 0 || required > kMaxWin32PathChars) {
        return {};
    }
    std::wstring value(static_cast<size_t>(required), L'\0');
    DWORD const written = GetEnvironmentVariableW(name, value.data(), required);
    if (written == 0 || written >= required) {
        return {};
    }
    value.resize(static_cast<size_t>(written));
    return value;
}

} // namespace

bool Save_capture_to_png(GdiCaptureResult const &capture, wchar_t const *path) {
    return Save_capture_to_file(capture, path, core::ImageSaveFormat::Png);
}

bool Save_capture_to_file(GdiCaptureResult const &capture, wchar_t const *path,
                          core::ImageSaveFormat format) {
    if (!capture.Is_valid() || path == nullptr || path[0] == L'\0') {
        return false;
    }

    std::wstring const target_win32_path = To_canonical_win32_path(path);
    if (target_win32_path.empty()) {
        return false;
    }

    // If this path was reserved by Try_reserve_exact_file_path /
    // Reserve_unique_file_path, write directly through the exclusively held handle
    // so there is zero TOCTOU window between reservation and commit.
    ScopedFileHandle reserved = Get_reserved_file_registry().Take(target_win32_path);
    if (reserved.Is_valid()) {
        bool const ok = Write_capture_to_handle(capture, reserved.Get(), format) &&
                        FlushFileBuffers(reserved.Get()) != 0;
        if (!ok) {
            reserved.Mark_delete_on_close();
            reserved.Reset();
            return false;
        }
        reserved.Reset();
        return true;
    }

    // For unreserved targets (--overwrite, Save As, in-place --input overwrite),
    // write to a unique sibling temp file via an exclusive CREATE_NEW handle
    // (supporting long paths without GetTempFileNameW's MAX_PATH - 14 limit) and
    // atomically replace the target only after the complete file is flushed.
    std::wstring temp_win32_path;
    ScopedFileHandle temp_file;
    if (!Create_unique_sibling_temp_file(target_win32_path, temp_win32_path,
                                         temp_file)) {
        return false;
    }

    if (!Write_capture_to_handle(capture, temp_file.Get(), format) ||
        FlushFileBuffers(temp_file.Get()) == 0) {
        temp_file.Mark_delete_on_close();
        temp_file.Reset();
        return false;
    }
    temp_file.Reset();

    if (MoveFileExW(temp_win32_path.c_str(), target_win32_path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        (void)DeleteFileW(temp_win32_path.c_str());
        return false;
    }
    return true;
}

bool Save_capture_to_jpeg(GdiCaptureResult const &capture, wchar_t const *path) {
    return Save_capture_to_file(capture, path, core::ImageSaveFormat::Jpeg);
}

bool Try_reserve_exact_file_path(std::wstring_view path,
                                 bool &already_exists) noexcept {
    already_exists = false;
    if (path.empty()) {
        return false;
    }
    try {
        std::wstring canonical = To_canonical_win32_path(path);
        if (canonical.empty()) {
            return false;
        }

        HANDLE const raw_handle = CreateFileW(
            canonical.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr,
            CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (raw_handle != INVALID_HANDLE_VALUE) {
            ScopedFileHandle scoped(raw_handle);
            Get_reserved_file_registry().Add(std::move(canonical), std::move(scoped));
            return true;
        }

        DWORD const error = GetLastError();
        already_exists = error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS;
        return false;
    } catch (...) {
        return false;
    }
}

std::wstring Reserve_unique_file_path(std::wstring_view desired_path) noexcept {
    if (desired_path.empty()) {
        return {};
    }
    try {
        bool already_exists = false;
        if (Try_reserve_exact_file_path(desired_path, already_exists)) {
            return std::wstring(desired_path);
        }
        if (!already_exists) {
            return {};
        }

        for (uint32_t suffix = 1; suffix <= kMaxUniquePathSuffix; ++suffix) {
            std::wstring candidate = Build_suffixed_path(desired_path, suffix);
            if (Try_reserve_exact_file_path(candidate, already_exists)) {
                return candidate;
            }
            if (!already_exists) {
                return {};
            }
        }
        return {};
    } catch (...) {
        return {};
    }
}

bool Release_and_delete_reserved_file_path(std::wstring_view path) noexcept {
    if (path.empty()) {
        return false;
    }
    try {
        std::wstring const canonical = To_canonical_win32_path(path);
        if (canonical.empty()) {
            return false;
        }
        ScopedFileHandle handle = Get_reserved_file_registry().Take(canonical);
        if (!handle.Is_valid()) {
            return false;
        }
        handle.Mark_delete_on_close();
        handle.Reset();
        return true;
    } catch (...) {
        return false;
    }
}

std::vector<std::wstring> List_directory_filenames(std::wstring_view dir) {
    std::vector<std::wstring> result;
    if (dir.empty()) {
        return result;
    }
    std::wstring search_path(dir);
    if (search_path.back() != L'\\' && search_path.back() != L'/') {
        search_path += L'\\';
    }
    search_path += L'*';
    WIN32_FIND_DATAW fd{};
    HANDLE const h = FindFirstFileW(search_path.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return result;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            result.emplace_back(fd.cFileName);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return result;
}

std::wstring Resolve_default_pictures_save_directory() {
    std::array<wchar_t, MAX_PATH> folder_path = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES, nullptr, 0,
                                   folder_path.data())) &&
        folder_path[0] != L'\0') {
        return Append_greenflame_subdir(folder_path.data());
    }

    folder_path.fill(L'\0');
    if (SUCCEEDED(
            SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, 0, folder_path.data())) &&
        folder_path[0] != L'\0') {
        return Append_greenflame_subdir(folder_path.data());
    }

    std::wstring const user_profile = Query_env_var(L"USERPROFILE");
    if (!user_profile.empty()) {
        return Append_greenflame_subdir(user_profile);
    }
    return {};
}

std::wstring Resolve_initial_save_directory(core::AppConfig const *config) {
    if (config != nullptr && !config->last_save_as_dir.empty()) {
        return config->last_save_as_dir;
    }
    if (config != nullptr && !config->default_save_dir.empty()) {
        return config->default_save_dir;
    }

    std::wstring const dir = Resolve_default_pictures_save_directory();
    if (!dir.empty()) {
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    return dir;
}

} // namespace greenflame
