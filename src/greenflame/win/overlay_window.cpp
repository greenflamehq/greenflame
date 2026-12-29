// Overlay window object: fullscreen capture/selection UI.

#include "win/overlay_window.h"

#include "app_config_store.h"
#include "greenflame/win/annotation_capture_renderer.h"
#include "greenflame/win/obfuscate_preview.h"
#include "greenflame_core/app_config.h"
#include "greenflame_core/frame_stats.h"
#include "greenflame_core/modification_command.h"
#include "greenflame_core/monitor_rules.h"
#include "greenflame_core/obfuscate_raster.h"
#include "greenflame_core/pixel_ops.h"
#include "greenflame_core/profiling.h"
#include "greenflame_core/rect_px.h"
#include "greenflame_core/save_image_policy.h"
#include "greenflame_core/selection_handles.h"
#include "greenflame_core/snap_to_edges.h"
#include "greenflame_core/text_html.h"
#include "greenflame_core/text_rtf.h"
#include "greenflame_core/toolbar_placement.h"
#include "greenflame_core/window_query.h"
#include "win/d2d_overlay_resources.h"
#include "win/d2d_paint.h"
#include "win/debug_log.h"
#include "win/display_queries.h"
#include "win/gdi_capture.h"
#include "win/save_image.h"
#include "win/ui_palette.h"
#include "win/wgc_window_capture.h"

namespace {

constexpr wchar_t kOverlayWindowClass[] = L"GreenflameOverlay";
// GetMouseMovePointsEx matches its query point on the low 16 bits of each coordinate.
constexpr int kMouseHistoryCoordinateMask = 0xFFFF;

// Screen position (physical pixels) and tick time of the message being handled.
[[nodiscard]] greenflame::core::MouseMoveSample Current_message_sample() {
    DWORD const pos = GetMessagePos();
    return greenflame::core::MouseMoveSample{
        .screen = {static_cast<int16_t>(LOWORD(pos)),
                   static_cast<int16_t>(HIWORD(pos))},
        .time_ms = static_cast<uint32_t>(GetMessageTime()),
    };
}

constexpr int32_t kSnapThresholdPx = 10;
constexpr int kToolbarButtonSizePx = 36;
constexpr int kToolbarButtonSeparatorPx = 9; // size / 4
constexpr int kAnnotationToolCursorResourceId = 102;
constexpr int kBrushToolGlyphResourceId = 103;
constexpr int kHighlighterToolGlyphResourceId = 104;
constexpr int kLineToolGlyphResourceId = 105;
constexpr int kArrowToolGlyphResourceId = 106;
constexpr int kRectangleToolGlyphResourceId = 107;
constexpr int kFilledRectangleToolGlyphResourceId = 108;
constexpr int kEllipseToolGlyphResourceId = 109;
constexpr int kFilledEllipseToolGlyphResourceId = 110;
constexpr int kObfuscateToolGlyphResourceId = 111;
constexpr int kHelpToolGlyphResourceId = 112;
constexpr int kTextToolGlyphResourceId = 113;
constexpr int kBubbleToolGlyphResourceId = 114;
constexpr int kCursorToolGlyphResourceId = 115;
constexpr int kPinToolGlyphResourceId = 116;
constexpr int kLineArrowToolGlyphResourceId = 117;
constexpr int kLineStartToolGlyphResourceId = 118;
constexpr int kLineBothToolGlyphResourceId = 119;
constexpr UINT_PTR kStyleCoalesceTimeoutTimerId = 1;
constexpr UINT_PTR kCaretBlinkTimerId = 2;
constexpr UINT_PTR kHighlighterStraightenTimerId = 3;
constexpr UINT_PTR kSelectedAnnotationMarqueeTimerId = 4;
constexpr UINT_PTR kConfigSaveDebounceTimerId = 5;
constexpr UINT kStyleCoalesceTimeoutMs = 800;
constexpr UINT kSelectedAnnotationMarqueeTimerIntervalMs = 60;
constexpr UINT kConfigSaveDebounceMs = 500;
// Longest wait for the swap chains to take a frame. A frame that waits this long is
// skipped, never painted late: Present could block too. Vsync waits are 7-17 ms.
constexpr DWORD kFrameWaitTimeoutMs = 1000;
// Timed-out frame waits in a row that close the overlay (about 3 s without a frame).
constexpr int kFrameWaitTimeoutStreak = 3;
// Posted to the primary window to close the overlay after a failure.
constexpr UINT kOverlayFailCloseMessage = WM_APP + 1;
// Posted by the background WGC preview worker when a Ctrl-hover capture finishes.
constexpr UINT kOverlayWgcPreviewReadyMessage = WM_APP + 2;
constexpr int64_t kWgcPreviewDebounceMs = 40;
constexpr int32_t kSelectedAnnotationMarqueePhaseStepPx = 1;
constexpr int64_t kMillisecondsPerSecond = 1000;

[[nodiscard]] int64_t Now_qpc() noexcept {
    LARGE_INTEGER now{};
    (void)QueryPerformanceCounter(&now);
    return now.QuadPart;
}

[[nodiscard]] int64_t Qpc_ticks_from_ms(uint32_t ms) noexcept {
    // Fixed at boot: read it once.
    static int64_t const kQpcFrequency = [] {
        LARGE_INTEGER value{};
        (void)QueryPerformanceFrequency(&value);
        return value.QuadPart;
    }();
    return static_cast<int64_t>(ms) * kQpcFrequency / kMillisecondsPerSecond;
}

constexpr wchar_t kPinToDesktopFailedMessage[] =
    L"Failed to pin the selection to the desktop.";
constexpr wchar_t kSaveFailedMessage[] = L"Failed to save the selection.";
constexpr wchar_t kCopyToClipboardFailedMessage[] =
    L"Failed to copy the selection to the clipboard.";

constexpr int kThumbnailMaxWidth = 320;
constexpr int kThumbnailMaxHeight = 120;
constexpr int kFontDropdownScrollRowsPerTick = 3;

// Adds new_delta to remainder and drains full WHEEL_DELTA ticks, returning
// the count (negative = downward/clockwise on screen).
[[nodiscard]] int Drain_wheel_ticks(int &remainder, int new_delta) noexcept {
    remainder += new_delta;
    int ticks = 0;
    while (remainder >= WHEEL_DELTA) {
        ++ticks;
        remainder -= WHEEL_DELTA;
    }
    while (remainder <= -WHEEL_DELTA) {
        --ticks;
        remainder += WHEEL_DELTA;
    }
    return ticks;
}

struct ToolbarGlyphResourceSpec final {
    greenflame::OverlayToolbarGlyphId glyph = greenflame::OverlayToolbarGlyphId::None;
    int resource_id = 0;
};

constexpr std::array<ToolbarGlyphResourceSpec, 17> kToolbarGlyphResourceSpecs = {{
    {greenflame::OverlayToolbarGlyphId::Brush, kBrushToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Highlighter, kHighlighterToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::LineArrow, kLineArrowToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Line, kLineToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Arrow, kArrowToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::LineStart, kLineStartToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::LineBoth, kLineBothToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Rectangle, kRectangleToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::FilledRectangle,
     kFilledRectangleToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Ellipse, kEllipseToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::FilledEllipse,
     kFilledEllipseToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Obfuscate, kObfuscateToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Text, kTextToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Bubble, kBubbleToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Cursor, kCursorToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Pin, kPinToolGlyphResourceId},
    {greenflame::OverlayToolbarGlyphId::Help, kHelpToolGlyphResourceId},
}};

[[nodiscard]] HBITMAP
Create_thumbnail_from_capture(greenflame::GdiCaptureResult const &capture) {
    if (!capture.Is_valid()) {
        return nullptr;
    }
    return greenflame::Scale_bitmap_to_thumbnail(capture.bitmap, capture.width,
                                                 capture.height, kThumbnailMaxWidth,
                                                 kThumbnailMaxHeight);
}

[[nodiscard]] std::wstring Resolve_absolute_path(std::wstring_view path) {
    if (path.empty()) {
        return {};
    }

    std::wstring input(path);
    DWORD const required = GetFullPathNameW(input.c_str(), 0, nullptr, nullptr);
    if (required == 0) {
        return input;
    }

    std::wstring result(required, L'\0');
    DWORD const written =
        GetFullPathNameW(input.c_str(), required, result.data(), nullptr);
    if (written == 0) {
        return input;
    }
    if (written < result.size()) {
        result.resize(written);
    }
    return result;
}

constexpr size_t kMaxClipboardTextChars = 1024ull * 1024ull;
constexpr size_t kMaxClipboardBytes = 4ull * 1024ull * 1024ull;

class ScopedClipboardOpen final {
  public:
    explicit ScopedClipboardOpen(HWND owner) noexcept
        : open_(OpenClipboard(owner) != 0) {}
    ~ScopedClipboardOpen() {
        if (open_) {
            CloseClipboard();
        }
    }

    ScopedClipboardOpen(ScopedClipboardOpen const &) = delete;
    ScopedClipboardOpen &operator=(ScopedClipboardOpen const &) = delete;

    [[nodiscard]] bool Is_open() const noexcept { return open_; }

  private:
    bool open_ = false;
};

class ScopedGlobalLock final {
  public:
    explicit ScopedGlobalLock(HGLOBAL handle) noexcept
        : handle_(handle), data_(handle != nullptr ? GlobalLock(handle) : nullptr) {}
    ~ScopedGlobalLock() {
        if (data_ != nullptr) {
            GlobalUnlock(handle_);
        }
    }

    ScopedGlobalLock(ScopedGlobalLock const &) = delete;
    ScopedGlobalLock &operator=(ScopedGlobalLock const &) = delete;

    [[nodiscard]] void *Get() const noexcept { return data_; }

  private:
    HGLOBAL handle_ = nullptr;
    void *data_ = nullptr;
};

class ScopedGlobalAlloc final {
  public:
    ScopedGlobalAlloc() = default;
    explicit ScopedGlobalAlloc(HGLOBAL handle) noexcept : handle_(handle) {}
    ~ScopedGlobalAlloc() {
        if (handle_ != nullptr) {
            GlobalFree(handle_);
        }
    }

    ScopedGlobalAlloc(ScopedGlobalAlloc const &) = delete;
    ScopedGlobalAlloc &operator=(ScopedGlobalAlloc const &) = delete;
    ScopedGlobalAlloc(ScopedGlobalAlloc &&other) noexcept
        : handle_(std::exchange(other.handle_, nullptr)) {}
    ScopedGlobalAlloc &operator=(ScopedGlobalAlloc &&other) noexcept {
        if (this != &other) {
            if (handle_ != nullptr) {
                GlobalFree(handle_);
            }
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] HGLOBAL Get() const noexcept { return handle_; }
    [[nodiscard]] HGLOBAL Release() noexcept { return std::exchange(handle_, nullptr); }

  private:
    HGLOBAL handle_ = nullptr;
};

[[nodiscard]] bool Copy_file_path_to_clipboard(std::wstring_view path,
                                               HWND owner_window) {
    std::wstring const absolute_path = Resolve_absolute_path(path);
    if (absolute_path.empty()) {
        return false;
    }

    size_t const path_chars = absolute_path.size();
    size_t const bytes = sizeof(DROPFILES) + (path_chars + 2) * sizeof(wchar_t);
    ScopedGlobalAlloc file_list_memory(GlobalAlloc(GMEM_MOVEABLE, bytes));
    if (file_list_memory.Get() == nullptr) {
        return false;
    }

    {
        ScopedGlobalLock const lock(file_list_memory.Get());
        if (lock.Get() == nullptr) {
            return false;
        }

        DROPFILES *const dropfiles = static_cast<DROPFILES *>(lock.Get());
        *dropfiles = {};
        dropfiles->pFiles = sizeof(DROPFILES);
        dropfiles->fWide = TRUE;

        CLANG_WARN_IGNORE_PUSH("-Wunsafe-buffer-usage")
        wchar_t *const dest = reinterpret_cast<wchar_t *>(
            static_cast<uint8_t *>(lock.Get()) + dropfiles->pFiles);
        CLANG_WARN_IGNORE_POP()
        CLANG_WARN_IGNORE_PUSH("-Wunsafe-buffer-usage-in-container")
        std::span<wchar_t> const dest_span(dest, path_chars + 2);
        CLANG_WARN_IGNORE_POP()
        std::copy_n(absolute_path.c_str(), path_chars, dest_span.begin());
        dest_span[path_chars] = L'\0';
        dest_span[path_chars + 1] = L'\0';
    }

    HWND const clipboard_owner =
        (owner_window != nullptr && IsWindow(owner_window) != 0) ? owner_window
                                                                 : nullptr;
    ScopedClipboardOpen const clipboard(clipboard_owner);
    if (!clipboard.Is_open()) {
        return false;
    }
    if (EmptyClipboard() != 0 &&
        SetClipboardData(CF_HDROP, file_list_memory.Get()) != nullptr) {
        (void)file_list_memory.Release(); // Clipboard owns memory after success.
        return true;
    }
    return false;
}

#if defined(GREENFLAME_LOG)
// The name of the GPU behind a D3D device, for the session log line.
[[nodiscard]] std::wstring Adapter_description(ID3D11Device *device) {
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc{};
    if (device == nullptr ||
        FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf()))) ||
        FAILED(dxgi_device->GetAdapter(adapter.GetAddressOf())) ||
        FAILED(adapter->GetDesc(&desc))) {
        return L"?";
    }
    return std::wstring(desc.Description);
}
#endif

#if defined(GREENFLAME_LOG)
constexpr double kMsPerSecond = 1000.0;

[[nodiscard]] std::wstring_view
Tool_name_for_log(greenflame::core::AnnotationToolId tool) noexcept {
    using Tool = greenflame::core::AnnotationToolId;
    switch (tool) {
    case Tool::Freehand:
        return L"brush";
    case Tool::Highlighter:
        return L"highlighter";
    case Tool::Line:
        return L"line";
    case Tool::Rectangle:
        return L"rectangle";
    case Tool::FilledRectangle:
        return L"filled-rectangle";
    case Tool::Ellipse:
        return L"ellipse";
    case Tool::FilledEllipse:
        return L"filled-ellipse";
    case Tool::Obfuscate:
        return L"obfuscate";
    case Tool::Text:
        return L"text";
    case Tool::Bubble:
        return L"bubble";
    }
    return L"?";
}
#endif

// "(left,top)-(right,bottom)", for failure messages in every build.
[[nodiscard]] std::wstring Rect_text(greenflame::core::RectPx rect) {
    return L"(" + std::to_wstring(rect.left) + L"," + std::to_wstring(rect.top) +
           L")-(" + std::to_wstring(rect.right) + L"," + std::to_wstring(rect.bottom) +
           L")";
}

[[nodiscard]] POINT To_point(greenflame::core::PointPx p) {
    POINT out{};
    out.x = p.x;
    out.y = p.y;
    return out;
}

[[nodiscard]] greenflame::core::RectPx
Capture_bounds_screen(greenflame::core::PointPx origin,
                      greenflame::GdiCaptureResult const &capture) noexcept {
    if (!capture.Is_valid()) {
        return {};
    }
    return greenflame::core::RectPx::From_ltrb(
        origin.x, origin.y, origin.x + capture.width, origin.y + capture.height);
}

[[nodiscard]] bool Rebuild_capture_display(
    greenflame::GdiCaptureResult const &base_capture,
    std::optional<greenflame::CapturedCursorSnapshot> const &captured_cursor,
    bool include_captured_cursor, greenflame::core::PointPx capture_origin_px,
    greenflame::GdiCaptureResult &display_capture) {
    if (!base_capture.Is_valid()) {
        return false;
    }

    int const width = base_capture.width;
    int const height = base_capture.height;
    if (display_capture.Is_valid() && display_capture.width == width &&
        display_capture.height == height) {
        if (!greenflame::Blit_capture(base_capture, 0, 0, width, height,
                                      display_capture, 0, 0)) {
            display_capture.Free();
            return false;
        }
    } else {
        display_capture.Free();
        if (!greenflame::Crop_capture(base_capture, 0, 0, width, height,
                                      display_capture)) {
            return false;
        }
    }

    if (include_captured_cursor && captured_cursor.has_value()) {
        auto const &captured_cursor_value = captured_cursor.value();
        if (captured_cursor_value.Is_valid() &&
            !greenflame::Composite_cursor_snapshot(
                captured_cursor_value, capture_origin_px, display_capture)) {
            display_capture.Free();
            return false;
        }
    }

    return true;
}

[[nodiscard]] HCURSOR Cached_standard_cursor(LPCWSTR cursor_id) noexcept {
    if (cursor_id == IDC_ARROW) {
        static HCURSOR const kArrow = LoadCursorW(nullptr, IDC_ARROW);
        return kArrow;
    }
    if (cursor_id == IDC_IBEAM) {
        static HCURSOR const kIbeam = LoadCursorW(nullptr, IDC_IBEAM);
        return kIbeam;
    }
    if (cursor_id == IDC_CROSS) {
        static HCURSOR const kCross = LoadCursorW(nullptr, IDC_CROSS);
        return kCross;
    }
    if (cursor_id == IDC_SIZEALL) {
        static HCURSOR const kSizeAll = LoadCursorW(nullptr, IDC_SIZEALL);
        return kSizeAll;
    }
    if (cursor_id == IDC_SIZENS) {
        static HCURSOR const kSizeNs = LoadCursorW(nullptr, IDC_SIZENS);
        return kSizeNs;
    }
    if (cursor_id == IDC_SIZEWE) {
        static HCURSOR const kSizeWe = LoadCursorW(nullptr, IDC_SIZEWE);
        return kSizeWe;
    }
    if (cursor_id == IDC_SIZENWSE) {
        static HCURSOR const kSizeNwse = LoadCursorW(nullptr, IDC_SIZENWSE);
        return kSizeNwse;
    }
    if (cursor_id == IDC_SIZENESW) {
        static HCURSOR const kSizeNesw = LoadCursorW(nullptr, IDC_SIZENESW);
        return kSizeNesw;
    }
    return LoadCursorW(nullptr, cursor_id);
}

[[nodiscard]] HCURSOR
Cursor_for_handle(greenflame::core::SelectionHandle handle) noexcept {
    using Handle = greenflame::core::SelectionHandle;
    switch (handle) {
    case Handle::Top:
    case Handle::Bottom:
        return Cached_standard_cursor(IDC_SIZENS);
    case Handle::Left:
    case Handle::Right:
        return Cached_standard_cursor(IDC_SIZEWE);
    case Handle::TopLeft:
    case Handle::BottomRight:
        return Cached_standard_cursor(IDC_SIZENWSE);
    case Handle::TopRight:
    case Handle::BottomLeft:
        return Cached_standard_cursor(IDC_SIZENESW);
    }
    return Cached_standard_cursor(IDC_ARROW);
}

[[nodiscard]] HCURSOR Move_mode_cursor() noexcept {
    return Cached_standard_cursor(IDC_SIZEALL);
}

[[nodiscard]] std::optional<greenflame::core::SelectionHandle>
Selection_handle_for_annotation_edit_target(
    greenflame::core::AnnotationEditTargetKind kind) noexcept {
    using Kind = greenflame::core::AnnotationEditTargetKind;
    using Handle = greenflame::core::SelectionHandle;

    switch (kind) {
    case Kind::RectangleTopLeftHandle:
        return Handle::TopLeft;
    case Kind::RectangleTopRightHandle:
        return Handle::TopRight;
    case Kind::RectangleBottomRightHandle:
        return Handle::BottomRight;
    case Kind::RectangleBottomLeftHandle:
        return Handle::BottomLeft;
    case Kind::RectangleTopHandle:
        return Handle::Top;
    case Kind::RectangleRightHandle:
        return Handle::Right;
    case Kind::RectangleBottomHandle:
        return Handle::Bottom;
    case Kind::RectangleLeftHandle:
        return Handle::Left;
    case Kind::Body:
    case Kind::SelectionBody:
    case Kind::LineStartHandle:
    case Kind::LineEndHandle:
    case Kind::LineControlPointHandle:
    case Kind::FreehandStrokeStartHandle:
    case Kind::FreehandStrokeEndHandle:
        return std::nullopt;
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<greenflame::core::SelectionHandle>
Selection_handle_for_active_annotation_edit(
    greenflame::core::AnnotationEditHandleKind kind) noexcept {
    using Kind = greenflame::core::AnnotationEditHandleKind;
    using Handle = greenflame::core::SelectionHandle;

    switch (kind) {
    case Kind::RectangleTopLeft:
        return Handle::TopLeft;
    case Kind::RectangleTopRight:
        return Handle::TopRight;
    case Kind::RectangleBottomRight:
        return Handle::BottomRight;
    case Kind::RectangleBottomLeft:
        return Handle::BottomLeft;
    case Kind::RectangleTop:
        return Handle::Top;
    case Kind::RectangleRight:
        return Handle::Right;
    case Kind::RectangleBottom:
        return Handle::Bottom;
    case Kind::RectangleLeft:
        return Handle::Left;
    case Kind::LineStart:
    case Kind::LineEnd:
    case Kind::LineControlPoint:
    case Kind::FreehandStrokeStart:
    case Kind::FreehandStrokeEnd:
        return std::nullopt;
    }
    return std::nullopt;
}

[[nodiscard]] HCURSOR Load_annotation_tool_cursor(HINSTANCE hinstance) noexcept {
    if (hinstance != nullptr) {
        static HINSTANCE cached_instance = nullptr;
        static HCURSOR cached_cursor = nullptr;
        if (cached_instance != hinstance || cached_cursor == nullptr) {
            cached_cursor = LoadCursorW(
                hinstance, MAKEINTRESOURCEW(kAnnotationToolCursorResourceId));
            cached_instance = hinstance;
        }
        if (cached_cursor != nullptr) {
            return cached_cursor;
        }
    }
    return Cached_standard_cursor(IDC_CROSS);
}

[[nodiscard]] std::optional<int32_t> Brush_width_delta_for_key(WPARAM wparam) noexcept {
    switch (wparam) {
    case VK_OEM_PLUS:
    case VK_ADD:
        return 1;
    case VK_OEM_MINUS:
    case VK_SUBTRACT:
        return -1;
    default:
        return std::nullopt;
    }
}

[[nodiscard]] std::array<std::wstring_view, 4>
Resolve_text_font_families(greenflame::core::AppConfig const *config) noexcept {
    if (config == nullptr) {
        return greenflame::core::kDefaultTextFontFamilies;
    }
    return {{config->text_font_sans, config->text_font_serif, config->text_font_mono,
             config->text_font_art}};
}

[[nodiscard]] std::optional<greenflame::core::TextNavigationAction>
Text_navigation_action_for_key(WPARAM wparam, bool ctrl) noexcept {
    using Navigation = greenflame::core::TextNavigationAction;
    switch (wparam) {
    case VK_LEFT:
        return ctrl ? Navigation::WordLeft : Navigation::Left;
    case VK_RIGHT:
        return ctrl ? Navigation::WordRight : Navigation::Right;
    case VK_UP:
        return Navigation::Up;
    case VK_DOWN:
        return Navigation::Down;
    case VK_HOME:
        return ctrl ? Navigation::DocHome : Navigation::Home;
    case VK_END:
        return ctrl ? Navigation::DocEnd : Navigation::End;
    case VK_PRIOR:
        return Navigation::PgUp;
    case VK_NEXT:
        return Navigation::PgDn;
    default:
        return std::nullopt;
    }
}

[[nodiscard]] std::wstring Normalize_text_for_clipboard(std::wstring_view text) {
    std::wstring normalized;
    normalized.reserve(text.size() * 2);

    for (size_t index = 0; index < text.size(); ++index) {
        wchar_t const ch = text[index];
        if (ch == L'\r') {
            normalized += L"\r\n";
            if (index + 1 < text.size() && text[index + 1] == L'\n') {
                ++index;
            }
            continue;
        }
        if (ch == L'\n') {
            normalized += L"\r\n";
            continue;
        }
        normalized.push_back(ch);
    }

    return normalized;
}

[[nodiscard]] std::wstring Normalize_text_from_clipboard(std::wstring_view text) {
    std::wstring normalized;
    normalized.reserve(text.size());

    for (size_t index = 0; index < text.size(); ++index) {
        wchar_t const ch = text[index];
        if (ch == L'\r') {
            normalized.push_back(L'\n');
            if (index + 1 < text.size() && text[index + 1] == L'\n') {
                ++index;
            }
            continue;
        }
        normalized.push_back(ch);
    }

    return normalized;
}

template <typename T> struct ComPtr {
    T *p = nullptr;

    ComPtr() = default;
    ~ComPtr() {
        if (p != nullptr) {
            p->Release();
        }
    }

    ComPtr(ComPtr const &) = delete;
    ComPtr &operator=(ComPtr const &) = delete;

    T **operator&() { return &p; }
    T *operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

struct CoInitGuard {
    bool owned = false;

    explicit CoInitGuard(bool owns) : owned(owns) {}
    ~CoInitGuard() {
        if (owned) {
            CoUninitialize();
        }
    }

    CoInitGuard(CoInitGuard const &) = delete;
    CoInitGuard &operator=(CoInitGuard const &) = delete;
};

using ToolbarGlyphArray =
    std::array<std::shared_ptr<greenflame::OverlayButtonGlyph const>,
               static_cast<size_t>(greenflame::OverlayToolbarGlyphId::Count)>;

[[nodiscard]] std::shared_ptr<greenflame::OverlayButtonGlyph const>
Decode_png_resource_alpha_mask(IWICImagingFactory *factory, HINSTANCE hinstance,
                               int resource_id) {
    if (factory == nullptr || hinstance == nullptr) {
        return {};
    }

    HRSRC const resource_info =
        FindResourceW(hinstance, MAKEINTRESOURCEW(resource_id), RT_RCDATA);
    if (resource_info == nullptr) {
        return {};
    }
    DWORD const resource_size = SizeofResource(hinstance, resource_info);
    if (resource_size == 0) {
        return {};
    }
    HGLOBAL const resource_handle = LoadResource(hinstance, resource_info);
    if (resource_handle == nullptr) {
        return {};
    }
    void const *const resource_data = LockResource(resource_handle);
    if (resource_data == nullptr) {
        return {};
    }

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr) || !stream) {
        return {};
    }

    BYTE *const stream_bytes =
        const_cast<BYTE *>(static_cast<BYTE const *>(resource_data));
    hr = stream->InitializeFromMemory(stream_bytes, resource_size);
    if (FAILED(hr)) {
        return {};
    }

    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromStream(stream.p, nullptr,
                                          WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr) || !decoder) {
        return {};
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr) || !frame) {
        return {};
    }

    UINT width = 0;
    UINT height = 0;
    hr = frame->GetSize(&width, &height);
    if (FAILED(hr) || width == 0 || height == 0) {
        return {};
    }

    ComPtr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(&converter);
    if (FAILED(hr) || !converter) {
        return {};
    }
    hr = converter->Initialize(frame.p, GUID_WICPixelFormat32bppBGRA,
                               WICBitmapDitherTypeNone, nullptr, 0.0,
                               WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        return {};
    }

    UINT const stride = width * 4;
    size_t const buffer_size =
        static_cast<size_t>(stride) * static_cast<size_t>(height);
    std::vector<uint8_t> pixels(buffer_size);
    hr = converter->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()),
                               pixels.data());
    if (FAILED(hr)) {
        return {};
    }

    auto glyph = std::make_shared<greenflame::OverlayButtonGlyph>();
    glyph->width = static_cast<int>(width);
    glyph->height = static_cast<int>(height);
    glyph->alpha_mask.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (size_t i = 0; i < glyph->alpha_mask.size(); ++i) {
        glyph->alpha_mask[i] = pixels[i * 4 + 3];
    }
    if (!glyph->Is_valid()) {
        return {};
    }
    return glyph;
}

// Decodes the embedded static toolbar PNG alpha masks once per process using a
// single COM + WIC factory instead of re-decoding 14 PNGs on every overlay open.
[[nodiscard]] ToolbarGlyphArray const &Get_cached_toolbar_glyphs(HINSTANCE hinstance) {
    static std::mutex cache_mutex;
    static HINSTANCE cached_instance = nullptr;
    // Intentional process-lifetime cache: holds only decoded alpha masks (no OS
    // handles), so heap-allocating avoids exit-time destructor ordering issues.
    static auto *const kCachedGlyphs = new ToolbarGlyphArray{};

    std::lock_guard<std::mutex> const lock(cache_mutex);
    if (hinstance == nullptr || cached_instance == hinstance) {
        return *kCachedGlyphs;
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool coinit = SUCCEEDED(hr);
    if (hr == RPC_E_CHANGED_MODE) {
        coinit = false;
    } else if (FAILED(hr)) {
        return *kCachedGlyphs;
    }
    CoInitGuard const co_guard(coinit);

    ComPtr<IWICImagingFactory> factory;
    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) {
        return *kCachedGlyphs;
    }

    ToolbarGlyphArray loaded = {};
    for (ToolbarGlyphResourceSpec const &spec : kToolbarGlyphResourceSpecs) {
        loaded[greenflame::Overlay_toolbar_glyph_index(spec.glyph)] =
            Decode_png_resource_alpha_mask(factory.p, hinstance, spec.resource_id);
    }
    *kCachedGlyphs = std::move(loaded);
    cached_instance = hinstance;
    return *kCachedGlyphs;
}

} // namespace

namespace greenflame {

struct OverlayWindow::OverlayResources {
    struct WindowCaptureState final {
        HWND window = nullptr;
        GdiCaptureResult base_capture = {};
        GdiCaptureResult display_capture = {};
        core::RectPx capture_rect_screen = {};
        core::RectPx visible_rect_screen = {};
        core::PointPx visible_offset_px = {};
        bool has_full_capture = false;

        [[nodiscard]] GdiCaptureResult const &Active_display_capture() const noexcept {
            return display_capture.Is_valid() ? display_capture : base_capture;
        }

        void Reset() noexcept {
            window = nullptr;
            base_capture.Free();
            display_capture.Free();
            capture_rect_screen = {};
            visible_rect_screen = {};
            visible_offset_px = {};
            has_full_capture = false;
        }
    };

    GdiCaptureResult base_capture = {};
    GdiCaptureResult display_capture = {};
    std::optional<CapturedCursorSnapshot> captured_cursor = std::nullopt;
    core::PointPx capture_origin_px = {};
    WindowCaptureState window_capture = {};
    WgcDeviceCache sync_wgc_device_cache = {};
    core::SnapEdges cached_snap_edges = {};
    // Bumped whenever display_capture or window_capture is rebuilt: obfuscate preview
    // patches built from the old pixels must not be kept.
    uint64_t capture_generation = 0;
    ToolbarGlyphArray toolbar_glyphs = {};

    OverlayResources() = default;
    ~OverlayResources() { Reset(); }

    OverlayResources(OverlayResources const &) = delete;
    OverlayResources &operator=(OverlayResources const &) = delete;

    [[nodiscard]] GdiCaptureResult const &Active_display_capture() const noexcept {
        return display_capture.Is_valid() ? display_capture : base_capture;
    }

    [[nodiscard]] bool Initialize_for_capture(HINSTANCE hinstance) {
        if (!base_capture.Is_valid()) {
            return false;
        }
        toolbar_glyphs = Get_cached_toolbar_glyphs(hinstance);
        return true;
    }

    [[nodiscard]] std::array<OverlayButtonGlyph const *,
                             static_cast<size_t>(OverlayToolbarGlyphId::Count)>
    Glyph_pointers() const noexcept {
        std::array<OverlayButtonGlyph const *,
                   static_cast<size_t>(OverlayToolbarGlyphId::Count)>
            glyphs{};
        for (size_t i = 0; i < toolbar_glyphs.size(); ++i) {
            glyphs[i] = toolbar_glyphs[i].get();
        }
        return glyphs;
    }

    void Reset() noexcept {
        ++capture_generation;
        base_capture.Free();
        display_capture.Free();
        captured_cursor.reset();
        capture_origin_px = {};
        window_capture.Reset();
        sync_wgc_device_cache.Reset();
        cached_snap_edges = {};
        for (auto &glyph : toolbar_glyphs) {
            glyph.reset();
        }
    }
};

// Runs Ctrl-hover WGC window captures on a single lazily-started background thread
// with debounce, cancellation, and a persistent D3D11/WinRT device cache so pointer
// movement on the UI thread never blocks inside WGC capture setup or frame waits.
struct OverlayWindow::AsyncWgcPreviewWorker final {
    struct CompletedCapture final {
        GdiCaptureResult capture = {};
        std::wstring error_message = {};
        HWND window = nullptr;
        uint64_t seq = 0;
        core::RectPx capture_rect_screen = {};
        core::CaptureSaveStatus status = core::CaptureSaveStatus::BackendFailed;
    };

    AsyncWgcPreviewWorker() {
        cancel_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    ~AsyncWgcPreviewWorker() { Shutdown(); }

    AsyncWgcPreviewWorker(AsyncWgcPreviewWorker const &) = delete;
    AsyncWgcPreviewWorker &operator=(AsyncWgcPreviewWorker const &) = delete;

    [[nodiscard]] uint64_t Request(HWND notify_hwnd, HWND target_window,
                                   core::RectPx capture_rect_screen) {
        std::lock_guard<std::mutex> const lock(mutex_);
        if (shutdown_) {
            return 0;
        }
        if ((has_request_ || in_flight_) && active_window_ == target_window &&
            active_rect_ == capture_rect_screen && notify_hwnd_ == notify_hwnd) {
            return request_seq_;
        }
        ++request_seq_;
        notify_hwnd_ = notify_hwnd;
        active_window_ = target_window;
        active_rect_ = capture_rect_screen;
        ready_at_ = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(kWgcPreviewDebounceMs);
        has_request_ = true;
        if (completed_.has_value()) {
            completed_->capture.Free();
            completed_.reset();
        }
        if (cancel_event_ != nullptr) {
            (void)SetEvent(cancel_event_);
        }
        if (!thread_.joinable()) {
            thread_ = std::thread([this]() { Run(); });
        }
        cv_.notify_one();
        return request_seq_;
    }

    void Cancel() noexcept {
        std::lock_guard<std::mutex> const lock(mutex_);
        ++request_seq_;
        has_request_ = false;
        active_window_ = nullptr;
        active_rect_ = {};
        if (completed_.has_value()) {
            completed_->capture.Free();
            completed_.reset();
        }
        if (cancel_event_ != nullptr) {
            (void)SetEvent(cancel_event_);
        }
        cv_.notify_one();
    }

    [[nodiscard]] std::optional<CompletedCapture>
    Take_completed(uint64_t expected_seq) {
        std::lock_guard<std::mutex> const lock(mutex_);
        if (!completed_.has_value()) {
            return std::nullopt;
        }
        if (completed_->seq != expected_seq) {
            completed_->capture.Free();
            completed_.reset();
            return std::nullopt;
        }
        std::optional<CompletedCapture> out = std::move(completed_);
        completed_.reset();
        return out;
    }

    void Shutdown() noexcept {
        {
            std::lock_guard<std::mutex> const lock(mutex_);
            shutdown_ = true;
            has_request_ = false;
            ++request_seq_;
            if (completed_.has_value()) {
                completed_->capture.Free();
                completed_.reset();
            }
            if (cancel_event_ != nullptr) {
                (void)SetEvent(cancel_event_);
            }
        }
        cv_.notify_one();
        if (thread_.joinable()) {
            thread_.join();
        }
        if (cancel_event_ != nullptr) {
            CloseHandle(cancel_event_);
            cancel_event_ = nullptr;
        }
    }

  private:
    void Run() {
        bool apartment_initialized = false;
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            apartment_initialized = true;
        } catch (...) {
            apartment_initialized = false;
        }

        WgcDeviceCache device_cache{};
        for (;;) {
            uint64_t seq = 0;
            HWND notify_hwnd = nullptr;
            HWND target_window = nullptr;
            core::RectPx capture_rect{};
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this]() { return shutdown_ || has_request_; });
                if (shutdown_) {
                    break;
                }
                while (!shutdown_ && has_request_) {
                    auto const now = std::chrono::steady_clock::now();
                    if (now >= ready_at_) {
                        break;
                    }
                    cv_.wait_until(lock, ready_at_);
                }
                if (shutdown_) {
                    break;
                }
                if (!has_request_) {
                    continue;
                }
                seq = request_seq_;
                notify_hwnd = notify_hwnd_;
                target_window = active_window_;
                capture_rect = active_rect_;
                has_request_ = false;
                in_flight_ = true;
                if (cancel_event_ != nullptr) {
                    (void)ResetEvent(cancel_event_);
                }
            }

            GdiCaptureResult captured{};
            core::CaptureSaveResult const result = Capture_window_with_wgc(
                target_window, capture_rect, captured, &device_cache, cancel_event_);

            bool should_notify = false;
            {
                std::lock_guard<std::mutex> const lock(mutex_);
                in_flight_ = false;
                if (!shutdown_ && seq == request_seq_) {
                    if (completed_.has_value()) {
                        completed_->capture.Free();
                    }
                    completed_ = CompletedCapture{
                        .capture = captured,
                        .error_message = result.error_message,
                        .window = target_window,
                        .seq = seq,
                        .capture_rect_screen = capture_rect,
                        .status = result.status,
                    };
                    should_notify = notify_hwnd != nullptr;
                } else {
                    captured.Free();
                }
            }
            if (should_notify) {
                (void)PostMessageW(notify_hwnd, kOverlayWgcPreviewReadyMessage,
                                   static_cast<WPARAM>(seq), 0);
            }
        }

        device_cache.Reset();
        if (apartment_initialized) {
            winrt::uninit_apartment();
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    std::thread thread_;
    std::optional<CompletedCapture> completed_;
    std::chrono::steady_clock::time_point ready_at_ = {};
    HANDLE cancel_event_ = nullptr;
    HWND notify_hwnd_ = nullptr;
    HWND active_window_ = nullptr;
    uint64_t request_seq_ = 0;
    core::RectPx active_rect_ = {};
    bool shutdown_ = false;
    bool has_request_ = false;
    bool in_flight_ = false;
};

// The commit path and the preview patches both build sources here. It keeps one
// capture renderer (COM reference and factories) for the overlay's lifetime.
struct OverlayWindow::ObfuscateSourceProvider final
    : public core::IObfuscateSourceProvider {
    explicit ObfuscateSourceProvider(OverlayWindow *owner) : owner_(owner) {}
    ObfuscateSourceProvider(ObfuscateSourceProvider const &) = delete;
    ObfuscateSourceProvider &operator=(ObfuscateSourceProvider const &) = delete;
    ObfuscateSourceProvider(ObfuscateSourceProvider &&) = delete;
    ObfuscateSourceProvider &operator=(ObfuscateSourceProvider &&) = delete;
    ~ObfuscateSourceProvider() override = default;

    [[nodiscard]] std::optional<core::BgraBitmap> Build_composited_source(
        core::RectPx bounds,
        std::span<const core::Annotation> lower_annotations) override {
        core::RectPx const normalized_bounds = bounds.Normalized();
        if (normalized_bounds.Is_empty()) {
            return std::nullopt;
        }
        Source const source = Current_source();
        if (source.capture == nullptr) {
            return std::nullopt;
        }
        return Build_obfuscate_source(*source.capture, source.bounds, normalized_bounds,
                                      lower_annotations, renderer_, source.outer, {});
    }

    // Changes whenever the pixels sources are cut from may have: a capture rebuilt
    // (Ctrl+K, a window capture), or a switch between the screenshot and a window.
    [[nodiscard]] uint64_t Source_generation() {
        Source const source = Current_source();
        uint64_t const capture_generation =
            owner_ != nullptr && owner_->resources_ != nullptr
                ? owner_->resources_->capture_generation
                : 0;
        if (source.capture != last_source_.capture ||
            source.bounds != last_source_.bounds ||
            capture_generation != last_capture_generation_) {
            last_source_ = source;
            last_capture_generation_ = capture_generation;
            ++generation_;
        }
        return generation_;
    }

  private:
    struct Source final {
        GdiCaptureResult const *capture = nullptr;
        core::RectPx bounds = {}; // where the capture's top-left sits, client pixels
        // With a window capture: the desktop screenshot (at the client origin), what
        // the overlay shows around the window, for an obfuscate reaching past it.
        GdiCaptureResult const *outer = nullptr;
    };

    [[nodiscard]] Source Current_source() const {
        if (owner_ == nullptr || owner_->resources_ == nullptr) {
            return {};
        }
        auto const &state = owner_->controller_.State();
        GdiCaptureResult const &active_desktop =
            owner_->resources_->Active_display_capture();
        GdiCaptureResult const &active_window =
            owner_->resources_->window_capture.Active_display_capture();
        if (state.selection_uses_full_window_capture && active_window.Is_valid() &&
            !state.selection_capture_rect_screen.Is_empty()) {
            core::PointPx const origin = owner_->Desktop_origin_px();
            return {&active_window,
                    core::Screen_rect_to_client_rect(
                        state.selection_capture_rect_screen, origin.x, origin.y),
                    &active_desktop};
        }
        if (active_desktop.Is_valid()) {
            return {&active_desktop, {}};
        }
        return {};
    }

    OverlayWindow *owner_ = nullptr;
    AnnotationCaptureRenderer renderer_ = {};
    Source last_source_ = {};
    uint64_t last_capture_generation_ = 0;
    uint64_t generation_ = 0;
};

// While a Save As dialog or message box runs its modal loop, the other overlay
// windows are disabled too (the dialog disables only its owner, the primary), so a
// click on another monitor cannot reach the overlay with the dialog's caller on the
// stack. A fail-close posted meanwhile ends the dialog and runs once it returns.
class OverlayWindow::ModalScope final {
  public:
    explicit ModalScope(OverlayWindow &owner) : owner_(owner) {
        ++owner_.modal_depth_;
        for (OverlaySurface const &surface : owner_.surfaces_) {
            if (surface.hwnd != nullptr && surface.hwnd != owner_.primary_hwnd_) {
                (void)EnableWindow(surface.hwnd, FALSE);
            }
        }
    }
    ~ModalScope() {
        for (OverlaySurface const &surface : owner_.surfaces_) {
            if (surface.hwnd != nullptr && surface.hwnd != owner_.primary_hwnd_) {
                (void)EnableWindow(surface.hwnd, TRUE);
            }
        }
        --owner_.modal_depth_;
        if (owner_.modal_depth_ == 0 && owner_.fail_close_pending_) {
            owner_.fail_close_pending_ = false;
            owner_.Post_fail_close(owner_.fail_close_reason_);
        }
        if (owner_.modal_depth_ == 0 && owner_.close_after_modal_ &&
            owner_.primary_hwnd_ != nullptr) {
            owner_.close_after_modal_ = false;
            owner_.close_after_modal_posted_ = true;
            (void)PostMessageW(owner_.primary_hwnd_, WM_CLOSE, 0, 0);
        }
    }
    ModalScope(ModalScope const &) = delete;
    ModalScope &operator=(ModalScope const &) = delete;
    ModalScope(ModalScope &&) = delete;
    ModalScope &operator=(ModalScope &&) = delete;

  private:
    OverlayWindow &owner_;
};

OverlayWindow::OverlayWindow(IOverlayEvents *events, core::AppConfig *config,
                             IWindowQuery *window_query)
    : events_(events), config_(config), window_query_(window_query),
      resources_(std::make_unique<OverlayResources>()),
      obfuscate_source_provider_(std::make_unique<ObfuscateSourceProvider>(this)) {}

OverlayWindow::~OverlayWindow() {
    Shutdown_wgc_preview_worker();
    Destroy();
    if (!Is_open()) {
        return;
    }
    // Force teardown if destroyed while a modal dialog was still active (e.g. WM_QUIT).
    Flush_pending_tool_size_config_save();
    modal_depth_ = 0;
    closing_ = true;
    Release_mouse_capture();
    color_picker_dialog_.Reset_device_resources();
    if (d2d_resources_) {
        d2d_resources_->Release_all();
        d2d_resources_.reset();
    }
    for (OverlaySurface const &surface : surfaces_) {
        if (surface.hwnd != nullptr && IsWindow(surface.hwnd) != 0) {
            SetWindowLongPtrW(surface.hwnd, GWLP_USERDATA, 0);
            DestroyWindow(surface.hwnd);
        }
    }
    if (primary_hwnd_ != nullptr && IsWindow(primary_hwnd_) != 0) {
        SetWindowLongPtrW(primary_hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(primary_hwnd_);
    }
    surfaces_.clear();
    primary_hwnd_ = nullptr;
    closing_ = false;
}

void OverlayWindow::Set_hotkey_help_content(
    core::OverlayHelpContent const *content) noexcept {
    hotkey_help_overlay_.Set_content(content);
}

void OverlayWindow::Set_testing_toolbar(bool enable) noexcept {
    testing_toolbar_ = enable;
}

bool OverlayWindow::Is_captured_cursor_visible() const noexcept {
    return config_ != nullptr && config_->include_cursor;
}

bool OverlayWindow::Current_capture_has_captured_cursor() const noexcept {
    if (resources_ == nullptr) {
        return false;
    }

    std::optional<CapturedCursorSnapshot> const &captured_cursor =
        resources_->captured_cursor;
    if (!captured_cursor.has_value()) {
        return false;
    }

    auto const &captured_cursor_value = captured_cursor.value();
    return captured_cursor_value.Is_valid();
}

std::wstring OverlayWindow::Build_captured_cursor_tooltip() const {
    std::wstring tooltip = Is_captured_cursor_visible()
                               ? L"Hide captured cursor (Ctrl+K)"
                               : L"Show captured cursor (Ctrl+K)";
    if (!Current_capture_has_captured_cursor()) {
        tooltip += L" - no captured cursor in this image";
    }
    return tooltip;
}

std::wstring OverlayWindow::Build_pin_tooltip() const {
    return L"Pin to desktop (Ctrl+P)";
}

bool OverlayWindow::Rebuild_display_capture() {
    if (resources_ == nullptr || !resources_->base_capture.Is_valid()) {
        return false;
    }
    ++resources_->capture_generation;
    bool const composite_cursor =
        Is_captured_cursor_visible() && Current_capture_has_captured_cursor();
    if (!composite_cursor) {
        resources_->display_capture.Free();
        resources_->window_capture.display_capture.Free();
        return true;
    }

    if (!Rebuild_capture_display(resources_->base_capture, resources_->captured_cursor,
                                 true, resources_->capture_origin_px,
                                 resources_->display_capture)) {
        return false;
    }

    if (resources_->window_capture.base_capture.Is_valid()) {
        if (!Rebuild_capture_display(
                resources_->window_capture.base_capture, resources_->captured_cursor,
                true, resources_->window_capture.capture_rect_screen.Top_left(),
                resources_->window_capture.display_capture)) {
            resources_->window_capture.Reset();
        }
    }

    return true;
}

core::PointPx OverlayWindow::Desktop_origin_px() const noexcept {
    return resources_ != nullptr ? resources_->capture_origin_px : core::PointPx{};
}

core::RectPx OverlayWindow::Desktop_rect_screen() const noexcept {
    if (resources_ == nullptr) {
        return {};
    }
    return Capture_bounds_screen(resources_->capture_origin_px,
                                 resources_->Active_display_capture());
}

core::PointPx OverlayWindow::Cursor_client_px() const {
    core::PointPx const screen = Get_cursor_pos_px();
    core::PointPx const origin = Desktop_origin_px();
    return {screen.x - origin.x, screen.y - origin.y};
}

void OverlayWindow::Request_repaint() const {
    if (primary_hwnd_ != nullptr) {
        InvalidateRect(primary_hwnd_, nullptr, FALSE);
    }
}

void OverlayWindow::Repaint_now() const {
    if (primary_hwnd_ != nullptr) {
        RedrawWindow(primary_hwnd_, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_UPDATENOW);
    }
}

core::RectPx OverlayWindow::Visible_window_rect_screen(
    core::RectPx window_rect_screen) const noexcept {
    if (resources_ == nullptr) {
        return {};
    }

    core::RectPx const capture_bounds =
        Capture_bounds_screen(resources_->capture_origin_px, resources_->base_capture);
    std::optional<core::RectPx> const visible =
        core::RectPx::Intersect(window_rect_screen.Normalized(), capture_bounds);
    return visible.value_or(core::RectPx{});
}

std::optional<HWND> OverlayWindow::Resolve_ctrl_preview_window(
    core::PointPx cursor_screen,
    std::optional<core::RectPx> &window_rect_screen) const {
    window_rect_screen = std::nullopt;
    if (window_query_ == nullptr || primary_hwnd_ == nullptr || resources_ == nullptr) {
        return std::nullopt;
    }

    if (controller_.State().modifier_preview &&
        resources_->window_capture.window != nullptr &&
        resources_->window_capture.has_full_capture &&
        resources_->window_capture.visible_rect_screen.Contains(cursor_screen)) {
        window_rect_screen = resources_->window_capture.capture_rect_screen;
        return resources_->window_capture.window;
    }

    std::optional<HWND> const window =
        window_query_->Get_window_under_cursor(To_point(cursor_screen), primary_hwnd_);
    if (!window.has_value()) {
        return std::nullopt;
    }

    window_rect_screen = window_query_->Get_window_rect(*window);
    if (!window_rect_screen.has_value()) {
        return std::nullopt;
    }
    return window;
}

bool OverlayWindow::Adopt_ctrl_window_capture(HWND window,
                                              core::RectPx capture_rect_screen,
                                              GdiCaptureResult &captured_base) {
    if (resources_ == nullptr || !captured_base.Is_valid()) {
        captured_base.Free();
        return false;
    }

    core::RectPx const normalized_capture_rect = capture_rect_screen.Normalized();
    core::RectPx const visible_rect_screen =
        Visible_window_rect_screen(normalized_capture_rect);
    core::PointPx const visible_offset_px = {
        visible_rect_screen.left - normalized_capture_rect.left,
        visible_rect_screen.top - normalized_capture_rect.top};

    auto &window_capture = resources_->window_capture;
    window_capture.Reset();
    ++resources_->capture_generation;
    window_capture.window = window;
    window_capture.capture_rect_screen = normalized_capture_rect;
    window_capture.visible_rect_screen = visible_rect_screen;
    window_capture.visible_offset_px = visible_offset_px;
    window_capture.base_capture = captured_base;
    captured_base = {};

    bool const composite_cursor =
        Is_captured_cursor_visible() && Current_capture_has_captured_cursor();
    if (composite_cursor) {
        window_capture.has_full_capture = Rebuild_capture_display(
            window_capture.base_capture, resources_->captured_cursor, true,
            normalized_capture_rect.Top_left(), window_capture.display_capture);
    } else {
        window_capture.display_capture.Free();
        window_capture.has_full_capture = window_capture.base_capture.Is_valid();
    }

    GdiCaptureResult const &active_window = window_capture.Active_display_capture();
    if (!window_capture.has_full_capture) {
        GREENFLAME_LOG_WRITE(
            L"overlay", std::wstring(L"Ctrl preview display rebuild failed hwnd=") +
                            Format_hwnd_for_debug_log(window));
        window_capture.base_capture.Free();
        window_capture.display_capture.Free();
        if (d2d_resources_ != nullptr) {
            d2d_resources_->Clear_lifted_window_capture();
        }
    } else if (d2d_resources_ != nullptr &&
               !d2d_resources_->Upload_lifted_window_capture(active_window)) {
        GREENFLAME_LOG_WRITE(
            L"overlay",
            std::wstring(L"Ctrl preview lifted bitmap upload failed hwnd=") +
                Format_hwnd_for_debug_log(window) + L" capture_size=" +
                std::to_wstring(active_window.width) + L"x" +
                std::to_wstring(active_window.height));
        window_capture.base_capture.Free();
        window_capture.display_capture.Free();
        window_capture.has_full_capture = false;
        d2d_resources_->Clear_lifted_window_capture();
    } else {
        GREENFLAME_LOG_WRITE(L"overlay",
                             std::wstring(L"Ctrl preview capture ready hwnd=") +
                                 Format_hwnd_for_debug_log(window) + L" capture_size=" +
                                 std::to_wstring(active_window.width) + L"x" +
                                 std::to_wstring(active_window.height));
    }

    return window_capture.has_full_capture;
}

void OverlayWindow::Request_ctrl_window_preview_async(
    HWND window, core::RectPx capture_rect_screen) {
    if (resources_ == nullptr || primary_hwnd_ == nullptr) {
        return;
    }

    core::RectPx const normalized_capture_rect = capture_rect_screen.Normalized();
    core::RectPx const visible_rect_screen =
        Visible_window_rect_screen(normalized_capture_rect);
    core::PointPx const visible_offset_px = {
        visible_rect_screen.left - normalized_capture_rect.left,
        visible_rect_screen.top - normalized_capture_rect.top};

    auto &window_capture = resources_->window_capture;
    if (window_capture.window == window &&
        window_capture.capture_rect_screen == normalized_capture_rect) {
        window_capture.visible_rect_screen = visible_rect_screen;
        window_capture.visible_offset_px = visible_offset_px;
        return;
    }

    GREENFLAME_LOG_WRITE(L"overlay",
                         std::wstring(L"Ctrl preview async request hwnd=") +
                             Format_hwnd_for_debug_log(window) + L" capture_rect=" +
                             Format_rect_for_debug_log(normalized_capture_rect) +
                             L" visible_rect=" +
                             Format_rect_for_debug_log(visible_rect_screen));

    window_capture.Reset();
    ++resources_->capture_generation;
    window_capture.window = window;
    window_capture.capture_rect_screen = normalized_capture_rect;
    window_capture.visible_rect_screen = visible_rect_screen;
    window_capture.visible_offset_px = visible_offset_px;
    if (d2d_resources_ != nullptr) {
        d2d_resources_->Clear_lifted_window_capture();
    }

    if (!wgc_preview_worker_) {
        wgc_preview_worker_ = std::make_unique<AsyncWgcPreviewWorker>();
    }
    pending_wgc_preview_seq_ =
        wgc_preview_worker_->Request(primary_hwnd_, window, normalized_capture_rect);
}

void OverlayWindow::Clear_ctrl_window_preview_if_uncommitted() {
    if (controller_.State().selection_uses_full_window_capture) {
        return;
    }
    if (wgc_preview_worker_) {
        wgc_preview_worker_->Cancel();
    }
    pending_wgc_preview_seq_ = 0;
    if (resources_ != nullptr && (resources_->window_capture.window != nullptr ||
                                  resources_->window_capture.has_full_capture ||
                                  resources_->window_capture.base_capture.Is_valid())) {
        resources_->window_capture.Reset();
        ++resources_->capture_generation;
    }
    if (d2d_resources_ != nullptr && d2d_resources_->lifted_window_capture) {
        d2d_resources_->Clear_lifted_window_capture();
    }
}

void OverlayWindow::On_wgc_preview_ready_message(uint64_t seq) {
    if (!wgc_preview_worker_) {
        return;
    }
    std::optional<AsyncWgcPreviewWorker::CompletedCapture> completed =
        wgc_preview_worker_->Take_completed(seq);
    if (!completed.has_value()) {
        return;
    }
    if (closing_ || !Is_open() || resources_ == nullptr ||
        !controller_.State().modifier_preview ||
        controller_.State().selection_uses_full_window_capture ||
        seq != pending_wgc_preview_seq_ ||
        resources_->window_capture.window != completed->window ||
        resources_->window_capture.capture_rect_screen !=
            completed->capture_rect_screen) {
        completed->capture.Free();
        return;
    }

    if (completed->status != core::CaptureSaveStatus::Success ||
        !completed->capture.Is_valid()) {
        GREENFLAME_LOG_WRITE(
            L"overlay", std::wstring(L"Ctrl preview async WGC capture failed hwnd=") +
                            Format_hwnd_for_debug_log(completed->window) + L" status=" +
                            std::to_wstring(static_cast<int>(completed->status)) +
                            L" message=" + completed->error_message);
        completed->capture.Free();
        if (d2d_resources_ != nullptr) {
            d2d_resources_->Clear_lifted_window_capture();
        }
        return;
    }

    if (Adopt_ctrl_window_capture(completed->window, completed->capture_rect_screen,
                                  completed->capture)) {
        Request_repaint();
    }
}

bool OverlayWindow::Update_ctrl_window_preview(HWND window,
                                               core::RectPx capture_rect_screen) {
    GREENFLAME_PROFILE_FUNCTION();

    if (resources_ == nullptr) {
        return false;
    }

    core::RectPx const normalized_capture_rect = capture_rect_screen.Normalized();
    core::RectPx const visible_rect_screen =
        Visible_window_rect_screen(normalized_capture_rect);
    core::PointPx const visible_offset_px = {
        visible_rect_screen.left - normalized_capture_rect.left,
        visible_rect_screen.top - normalized_capture_rect.top};

    auto &window_capture = resources_->window_capture;
    if (window_capture.window == window &&
        window_capture.capture_rect_screen == normalized_capture_rect &&
        window_capture.has_full_capture) {
        window_capture.visible_rect_screen = visible_rect_screen;
        window_capture.visible_offset_px = visible_offset_px;
        return true;
    }

    GREENFLAME_LOG_WRITE(L"overlay",
                         std::wstring(L"Ctrl preview sync capture request hwnd=") +
                             Format_hwnd_for_debug_log(window) + L" capture_rect=" +
                             Format_rect_for_debug_log(normalized_capture_rect) +
                             L" visible_rect=" +
                             Format_rect_for_debug_log(visible_rect_screen));

    GdiCaptureResult captured_base{};
    core::CaptureSaveResult const capture_result =
        Capture_window_with_wgc(window, normalized_capture_rect, captured_base,
                                &resources_->sync_wgc_device_cache);
    if (capture_result.status != core::CaptureSaveStatus::Success ||
        !captured_base.Is_valid()) {
        GREENFLAME_LOG_WRITE(
            L"overlay", std::wstring(L"Ctrl preview WGC capture failed hwnd=") +
                            Format_hwnd_for_debug_log(window) + L" status=" +
                            std::to_wstring(static_cast<int>(capture_result.status)) +
                            L" message=" + capture_result.error_message);
        captured_base.Free();
        window_capture.Reset();
        ++resources_->capture_generation;
        window_capture.window = window;
        window_capture.capture_rect_screen = normalized_capture_rect;
        window_capture.visible_rect_screen = visible_rect_screen;
        window_capture.visible_offset_px = visible_offset_px;
        if (d2d_resources_ != nullptr) {
            d2d_resources_->Clear_lifted_window_capture();
        }
        return false;
    }

    return Adopt_ctrl_window_capture(window, normalized_capture_rect, captured_base);
}

bool OverlayWindow::Ensure_ctrl_window_preview_ready(HWND window,
                                                     core::RectPx capture_rect_screen) {
    if (resources_ == nullptr) {
        return false;
    }
    core::RectPx const normalized_capture_rect = capture_rect_screen.Normalized();
    if (resources_->window_capture.window == window &&
        resources_->window_capture.capture_rect_screen == normalized_capture_rect &&
        resources_->window_capture.has_full_capture) {
        return true;
    }
    if (wgc_preview_worker_ && pending_wgc_preview_seq_ != 0) {
        std::optional<AsyncWgcPreviewWorker::CompletedCapture> completed =
            wgc_preview_worker_->Take_completed(pending_wgc_preview_seq_);
        if (completed.has_value()) {
            if (completed->status == core::CaptureSaveStatus::Success &&
                completed->window == window &&
                completed->capture_rect_screen == normalized_capture_rect &&
                Adopt_ctrl_window_capture(window, normalized_capture_rect,
                                          completed->capture)) {
                return true;
            }
            completed->capture.Free();
        }
        wgc_preview_worker_->Cancel();
        pending_wgc_preview_seq_ = 0;
    }
    return Update_ctrl_window_preview(window, normalized_capture_rect);
}

void OverlayWindow::Shutdown_wgc_preview_worker() noexcept {
    pending_wgc_preview_seq_ = 0;
    if (wgc_preview_worker_) {
        wgc_preview_worker_->Shutdown();
        wgc_preview_worker_.reset();
    }
}

core::PointPx OverlayWindow::Update_pointer_state_from_current_input(
    core::OverlayModifierState mods) {
    GREENFLAME_PROFILE_FUNCTION();

    core::PointPx const cursor_client = Cursor_client_px();

    auto const &s = controller_.State();
    bool const needs_preview = !s.dragging && !s.handle_dragging && !s.move_dragging &&
                               s.final_selection.Is_empty() &&
                               (mods.shift || mods.ctrl);
    uint64_t const capture_generation =
        resources_ != nullptr ? resources_->capture_generation : 0;
    core::PointPx cursor_screen{};
    std::optional<core::RectPx> win_rect;
    core::RectPx vdesk{};
    std::optional<size_t> monitor_idx;
    int32_t ox = 0;
    int32_t oy = 0;
    if (needs_preview) {
        GREENFLAME_PROFILE_SCOPE(
            "OverlayWindow::Update_pointer_state_from_current_input::Modifier_preview");
        cursor_screen = Get_cursor_pos_px();
        core::PointPx const origin = Desktop_origin_px();
        ox = origin.x;
        oy = origin.y;
        if (mods.ctrl && !mods.shift) {
            std::optional<HWND> const preview_window =
                Resolve_ctrl_preview_window(cursor_screen, win_rect);
            if (preview_window.has_value() && win_rect.has_value()) {
                Request_ctrl_window_preview_async(*preview_window, *win_rect);
            } else {
                Clear_ctrl_window_preview_if_uncommitted();
            }
        } else {
            Clear_ctrl_window_preview_if_uncommitted();
        }
        if (mods.shift && mods.ctrl) {
            vdesk = Get_virtual_desktop_bounds_px();
        }
        monitor_idx =
            (mods.shift && !mods.ctrl)
                ? core::Index_of_monitor_containing(cursor_screen, s.cached_monitors)
                : std::nullopt;
    } else {
        Clear_ctrl_window_preview_if_uncommitted();
    }

    core::OverlayAction action = core::OverlayAction::None;
    {
        GREENFLAME_PROFILE_SCOPE(
            "OverlayWindow::Update_pointer_state_from_current_input::Controller");
        action = controller_.On_pointer_move(mods, cursor_client, cursor_screen,
                                             win_rect, vdesk, monitor_idx, ox, oy);
    }
    // A pointer move never changes what the toolbar reads (selection, drag flags,
    // active tool, captured cursor): the one flag it flips,
    // annotation_selection_dragging, flips while annotation_selection_pending
    // already hides the toolbar. Rebuilding would also drop the hover state.
    Apply_action(action, false);
    // A new Ctrl preview capture is drawn even when its rect matches the old one.
    if (resources_ != nullptr && resources_->capture_generation != capture_generation) {
        Request_repaint();
    }
    return cursor_client;
}

void OverlayWindow::Refresh_pointer_visual_overlays(core::PointPx cursor_client) {
    GREENFLAME_PROFILE_FUNCTION();

    bool const hover_handle_changed = Refresh_hover_handle();
    if (hover_handle_changed) {
        Request_repaint();
    }

    bool const toolbar_hover_changed = Update_toolbar_hover_states(cursor_client);
    bool const pill_hover_changed = Update_property_pill_hover(cursor_client);
    std::optional<core::AnnotationLineEndpoint> const next_cap_hover =
        Hit_test_selected_line_arrow_cap(cursor_client);
    bool const cap_hover_changed = next_cap_hover != hovered_line_arrow_cap_;
    hovered_line_arrow_cap_ = next_cap_hover;
    if (toolbar_hover_changed || pill_hover_changed || cap_hover_changed) {
        Request_repaint();
    }

    // Visuals that follow the cursor need a paint only when the cursor moved since
    // the last one: compare with what that paint drew, not with the last move.
    if (Cursor_client_px() == last_painted_cursor_px_) {
        return;
    }
    if (controller_.Cursor_guides_visible()) {
        Request_repaint();
    }

    // Let WM_PAINT coalesce cursor preview repaints instead of forcing synchronous
    // RedrawWindow inside WM_MOUSEMOVE.
    if (Should_show_brush_cursor_preview() || Should_show_square_cursor_preview() ||
        Should_show_text_cursor_preview()) {
        Request_repaint();
    }
}

void OverlayWindow::Restore_selection_state(core::OverlaySelectionState const &state) {
    controller_.Restore_selection_state(state);
    if (!Sync_obfuscates_to_source()) {
        return;
    }
    if (d2d_resources_ != nullptr) {
        if (state.selection_uses_full_window_capture && resources_ != nullptr &&
            resources_->window_capture.Active_display_capture().Is_valid()) {
            (void)d2d_resources_->Upload_lifted_window_capture(
                resources_->window_capture.Active_display_capture());
        }
        // Annotations do not depend on the selection: the frozen frame is keyed by it,
        // and a changed lifted window invalidates through Set_lifted_view. Restoring
        // no selection resets the annotations, though.
        if (state.final_selection.Is_empty()) {
            d2d_resources_->Invalidate_annotations();
        }
    }
    Request_repaint();
}

void OverlayWindow::Toggle_captured_cursor_visibility() {
    if (config_ == nullptr) {
        return;
    }

    bool const previous_value = config_->include_cursor;
    config_->include_cursor = !previous_value;
    config_->Normalize();
    if (!Rebuild_display_capture()) {
        config_->include_cursor = previous_value;
        config_->Normalize();
        return;
    }

    Save_config_now();
    // Committed obfuscates were pixelated from the old capture: rebuild them through
    // the commit path, so the overlay and Save show the new one.
    if (!Sync_obfuscates_to_source()) {
        return;
    }
    Rebuild_toolbar_buttons();
    if (d2d_resources_ != nullptr) {
        if (!d2d_resources_->Upload_screenshot(resources_->Active_display_capture())) {
            Post_fail_close(L"the graphics device was lost.");
            return;
        }
        if (resources_->window_capture.Active_display_capture().Is_valid()) {
            if (!d2d_resources_->Upload_lifted_window_capture(
                    resources_->window_capture.Active_display_capture())) {
                Post_fail_close(L"the graphics device was lost.");
                return;
            }
        } else {
            d2d_resources_->Clear_lifted_window_capture();
        }
        d2d_resources_->Invalidate_annotations();
    }
    (void)Refresh_hover_handle();
    (void)Update_toolbar_hover_states(Cursor_client_px());
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Show_help_overlay_at_cursor() {
    if (obfuscate_warning_dialog_.Is_visible() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active()) {
        return;
    }
    if (!Is_selection_stable_for_help()) {
        return;
    }

    core::RectPx const overlay_screen_rect = Desktop_rect_screen();
    hotkey_help_overlay_.Show_at_cursor(
        Get_cursor_pos_px(), controller_.State().cached_monitors, overlay_screen_rect);
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    (void)Clear_toolbar_hover_states();
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Hide_help_overlay(bool suppress_next_lbutton_up) {
    if (!hotkey_help_overlay_.Is_visible()) {
        return;
    }

    hotkey_help_overlay_.Hide();
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    if (suppress_next_lbutton_up) {
        suppress_next_lbutton_up_ = true;
    }
    (void)Refresh_hover_handle();
    (void)Update_toolbar_hover_states(Cursor_client_px());
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Show_obfuscate_warning_at_cursor() {
    core::RectPx const overlay_screen_rect = Desktop_rect_screen();
    obfuscate_warning_dialog_.Show_at_cursor(
        Get_cursor_pos_px(), controller_.State().cached_monitors, overlay_screen_rect);
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    (void)Clear_toolbar_hover_states();
    Dismiss_property_popups(/*revert_preview=*/true, /*repaint=*/false);
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Hide_obfuscate_warning() {
    if (!obfuscate_warning_dialog_.Is_visible()) {
        return;
    }

    obfuscate_warning_dialog_.Hide();
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    (void)Refresh_hover_handle();
    (void)Update_toolbar_hover_states(Cursor_client_px());
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Accept_obfuscate_warning() {
    Hide_obfuscate_warning();
    if (config_ != nullptr) {
        config_->obfuscate_risk_acknowledged = true;
        config_->Normalize();
        Save_config_now();
    }
}

void OverlayWindow::Reject_obfuscate_warning() {
    Hide_obfuscate_warning();
    Apply_action(controller_.On_cancel());
    (void)Refresh_hover_handle();
    Refresh_cursor();
}

bool OverlayWindow::Maybe_show_obfuscate_warning() {
    if (obfuscate_warning_dialog_.Is_visible()) {
        return true;
    }
    if (config_ != nullptr && config_->obfuscate_risk_acknowledged) {
        return false;
    }

    std::optional<core::AnnotationToolId> const active_tool =
        controller_.Active_annotation_tool();
    if (active_tool != core::AnnotationToolId::Obfuscate) {
        return false;
    }

    Show_obfuscate_warning_at_cursor();
    return true;
}

void OverlayWindow::Show_color_picker_at_cursor(ColorEditTarget target,
                                                COLORREF initial_color) {
    color_picker_target_ = target;
    core::RectPx const overlay_screen_rect = Desktop_rect_screen();
    color_picker_dialog_.Show_at_cursor(initial_color, Get_cursor_pos_px(),
                                        controller_.State().cached_monitors,
                                        overlay_screen_rect);
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    (void)Clear_toolbar_hover_states();
    property_pill_hovered_item_ = std::nullopt;
    hovered_line_arrow_cap_ = std::nullopt;
    last_hover_handle_ = std::nullopt;
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Hide_color_picker(bool suppress_next_lbutton_up) {
    if (!color_picker_dialog_.Is_visible()) {
        return;
    }
    color_picker_dialog_.Hide();
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    if (suppress_next_lbutton_up) {
        suppress_next_lbutton_up_ = true;
    }
    (void)Refresh_hover_handle();
    (void)Update_toolbar_hover_states(Cursor_client_px());
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Apply_custom_color(COLORREF color, ColorEditTarget target) {
    Commit_color_for_target(color, target, /*is_highlighter=*/false, std::nullopt,
                            /*is_custom_slot=*/true);
}

void OverlayWindow::Start_eyedropper(EyedropperOrigin origin, ColorEditTarget target) {
    eyedropper_origin_ = origin;
    eyedropper_target_ = target;
    eyedropper_sampled_color_ = Sample_composited_pixel_color(Cursor_client_px());
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    (void)Clear_toolbar_hover_states();
    property_pill_hovered_item_ = std::nullopt;
    hovered_line_arrow_cap_ = std::nullopt;
    last_hover_handle_ = std::nullopt;
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Cancel_eyedropper(bool suppress_next_lbutton_up) {
    EyedropperOrigin const origin = eyedropper_origin_;
    if (origin == EyedropperOrigin::None) {
        return;
    }
    eyedropper_origin_ = EyedropperOrigin::None;
    if (suppress_next_lbutton_up) {
        suppress_next_lbutton_up_ = true;
    }
    if (origin == EyedropperOrigin::FromPanel) {
        color_picker_dialog_.Show_existing_layout();
    } else {
        (void)Refresh_hover_handle();
        (void)Update_toolbar_hover_states(Cursor_client_px());
    }
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Commit_eyedropper_at(core::PointPx cursor_client) {
    EyedropperOrigin const origin = eyedropper_origin_;
    ColorEditTarget const target = eyedropper_target_;
    if (origin == EyedropperOrigin::None) {
        return;
    }
    COLORREF const sampled = Sample_composited_pixel_color(cursor_client);
    eyedropper_sampled_color_ = sampled;
    eyedropper_origin_ = EyedropperOrigin::None;

    if (origin == EyedropperOrigin::FromPanel) {
        color_picker_dialog_.Set_color(sampled);
        color_picker_dialog_.Show_existing_layout();
    } else {
        Apply_custom_color(sampled, target);
        (void)Refresh_hover_handle();
        (void)Update_toolbar_hover_states(cursor_client);
    }
    Update_selected_annotation_marquee_timer();
    Update_caret_blink_timer();
    Refresh_cursor();
    Request_repaint();
}

COLORREF
OverlayWindow::Sample_composited_pixel_color(core::PointPx cursor_client) const {
    if (resources_ == nullptr || obfuscate_source_provider_ == nullptr) {
        return eyedropper_sampled_color_;
    }
    GdiCaptureResult const &active_desktop = resources_->Active_display_capture();
    if (!active_desktop.Is_valid() || active_desktop.width <= 0 ||
        active_desktop.height <= 0) {
        return eyedropper_sampled_color_;
    }
    int32_t const x = std::clamp(cursor_client.x, 0, active_desktop.width - 1);
    int32_t const y = std::clamp(cursor_client.y, 0, active_desktop.height - 1);
    std::optional<core::BgraBitmap> const pixel =
        obfuscate_source_provider_->Build_composited_source(
            core::RectPx::From_ltrb(x, y, x + 1, y + 1), controller_.Annotations());
    if (!pixel.has_value() || pixel->premultiplied_bgra.size() < 4u) {
        return eyedropper_sampled_color_;
    }
    uint8_t const b = pixel->premultiplied_bgra[0];
    uint8_t const g = pixel->premultiplied_bgra[1];
    uint8_t const r = pixel->premultiplied_bgra[2];
    return core::Make_colorref(r, g, b);
}

IOverlayTopLayer *OverlayWindow::Active_top_layer() noexcept {
    if (obfuscate_warning_dialog_.Is_visible()) {
        return &obfuscate_warning_dialog_;
    }
    if (color_picker_dialog_.Is_visible()) {
        return &color_picker_dialog_;
    }
    if (hotkey_help_overlay_.Is_visible()) {
        return &hotkey_help_overlay_;
    }
    return nullptr;
}

std::vector<core::PointPx>
OverlayWindow::Compute_toolbar_positions(int button_count) const {
    auto const &s = controller_.State();
    if (s.final_selection.Is_empty() || button_count <= 0) {
        return {};
    }

    std::vector<core::RectPx> const monitor_client_rects =
        core::Monitor_rects_in_client(s.cached_monitors, Desktop_origin_px());

    core::ToolbarPlacementParams params{};
    params.selection = s.final_selection;
    params.available = monitor_client_rects;
    params.button_size = kToolbarButtonSizePx;
    params.separator = kToolbarButtonSeparatorPx;
    params.button_count = button_count;
    return core::Compute_toolbar_placement(params).positions;
}

OverlayButtonGlyph const *OverlayWindow::Resolve_toolbar_button_glyph(
    OverlayToolbarGlyphId glyph) const noexcept {
    if (resources_ == nullptr) {
        return nullptr;
    }
    size_t const index = Overlay_toolbar_glyph_index(glyph);
    if (index >= resources_->toolbar_glyphs.size() ||
        glyph == OverlayToolbarGlyphId::None) {
        return nullptr;
    }
    return resources_->toolbar_glyphs[index].get();
}

void OverlayWindow::Rebuild_toolbar_buttons() {
    if (!controller_.Should_show_annotation_toolbar()) {
        (void)Clear_toolbar_hover_states();
        toolbar_buttons_.clear();
        return;
    }

    std::vector<core::AnnotationToolbarButtonView> const views =
        controller_.Build_annotation_toolbar_button_views();
    auto const map_annotation_glyph = [](core::AnnotationToolbarGlyph glyph) noexcept {
        switch (glyph) {
        case core::AnnotationToolbarGlyph::Brush:
            return OverlayToolbarGlyphId::Brush;
        case core::AnnotationToolbarGlyph::Highlighter:
            return OverlayToolbarGlyphId::Highlighter;
        case core::AnnotationToolbarGlyph::LineArrow:
            return OverlayToolbarGlyphId::LineArrow;
        case core::AnnotationToolbarGlyph::Line:
            return OverlayToolbarGlyphId::Line;
        case core::AnnotationToolbarGlyph::Arrow:
            return OverlayToolbarGlyphId::Arrow;
        case core::AnnotationToolbarGlyph::LineStart:
            return OverlayToolbarGlyphId::LineStart;
        case core::AnnotationToolbarGlyph::LineBoth:
            return OverlayToolbarGlyphId::LineBoth;
        case core::AnnotationToolbarGlyph::Rectangle:
            return OverlayToolbarGlyphId::Rectangle;
        case core::AnnotationToolbarGlyph::FilledRectangle:
            return OverlayToolbarGlyphId::FilledRectangle;
        case core::AnnotationToolbarGlyph::Ellipse:
            return OverlayToolbarGlyphId::Ellipse;
        case core::AnnotationToolbarGlyph::FilledEllipse:
            return OverlayToolbarGlyphId::FilledEllipse;
        case core::AnnotationToolbarGlyph::Obfuscate:
            return OverlayToolbarGlyphId::Obfuscate;
        case core::AnnotationToolbarGlyph::Text:
            return OverlayToolbarGlyphId::Text;
        case core::AnnotationToolbarGlyph::Bubble:
            return OverlayToolbarGlyphId::Bubble;
        case core::AnnotationToolbarGlyph::None:
            return OverlayToolbarGlyphId::None;
        }
        return OverlayToolbarGlyphId::None;
    };

    size_t const spacer_count = views.empty() ? 1u : 2u;
    size_t const trailing_button_count = 3u;
    std::vector<ToolbarLayoutItem> layout_items;
    layout_items.reserve(views.size() + spacer_count + trailing_button_count);
    for (auto const &view : views) {
        ToolbarButtonModel model{};
        model.action = ToolbarButtonAction::SelectAnnotationTool;
        model.tool_id = view.id;
        model.line_arrow_mode = view.line_arrow_mode;
        model.glyph = map_annotation_glyph(view.glyph);
        model.tooltip = view.tooltip;
        model.label = view.label;
        model.inline_group_id = view.inline_group_id;
        model.active = view.active;
        layout_items.push_back(
            ToolbarLayoutItem{ToolbarLayoutItemKind::Button, std::move(model)});
    }
    if (!views.empty()) {
        layout_items.push_back(ToolbarLayoutItem{ToolbarLayoutItemKind::Spacer});
    }
    {
        ToolbarButtonModel cursor_model{};
        cursor_model.action = ToolbarButtonAction::ToggleCapturedCursor;
        cursor_model.glyph = OverlayToolbarGlyphId::Cursor;
        cursor_model.tooltip = Build_captured_cursor_tooltip();
        cursor_model.label = L"K";
        cursor_model.active = Is_captured_cursor_visible();
        layout_items.push_back(
            ToolbarLayoutItem{ToolbarLayoutItemKind::Button, std::move(cursor_model)});
    }
    {
        ToolbarButtonModel pin_model{};
        pin_model.action = ToolbarButtonAction::PinToDesktop;
        pin_model.glyph = OverlayToolbarGlyphId::Pin;
        pin_model.tooltip = Build_pin_tooltip();
        pin_model.label = L"P";
        layout_items.push_back(
            ToolbarLayoutItem{ToolbarLayoutItemKind::Button, std::move(pin_model)});
    }
    layout_items.push_back(ToolbarLayoutItem{ToolbarLayoutItemKind::Spacer});
    {
        ToolbarButtonModel help_model{};
        help_model.action = ToolbarButtonAction::ShowHelp;
        help_model.glyph = OverlayToolbarGlyphId::Help;
        help_model.tooltip = L"Help (Ctrl+H)";
        help_model.label = L"?";
        layout_items.push_back(
            ToolbarLayoutItem{ToolbarLayoutItemKind::Button, std::move(help_model)});
    }

    std::vector<core::PointPx> const positions =
        Compute_toolbar_positions(static_cast<int>(layout_items.size()));

    toolbar_buttons_.clear();
    toolbar_buttons_.reserve(positions.size());
    size_t const item_count = std::min(layout_items.size(), positions.size());
    for (size_t i = 0; i < item_count; ++i) {
        ToolbarLayoutItem const &layout_item = layout_items[i];
        if (layout_item.kind != ToolbarLayoutItemKind::Button ||
            !layout_item.button.has_value()) {
            continue;
        }
        ToolbarButtonModel const &model = *layout_item.button;
        ToolbarButtonEntry entry{};
        entry.action = model.action;
        entry.tool_id = model.tool_id;
        entry.line_arrow_mode = model.line_arrow_mode;
        entry.glyph = model.glyph;
        entry.tooltip = model.tooltip;
        entry.inline_group_id = model.inline_group_id;
        OverlayButtonGlyph const *const glyph =
            Resolve_toolbar_button_glyph(entry.glyph);
        if (glyph != nullptr) {
            entry.button = std::make_unique<OverlayButton>(
                positions[i], kToolbarButtonSizePx, glyph, false, model.active);
        } else {
            entry.button = std::make_unique<OverlayButton>(
                positions[i], kToolbarButtonSizePx, model.label, false, model.active);
        }
        toolbar_buttons_.push_back(std::move(entry));
    }
    // New buttons start unhovered: restore hover under the cursor, so a keyboard
    // action does not drop the tooltip until the next mouse move.
    Refresh_property_pill_layout();
    if (!selection_wheel_.visible && !swatch_strip_.visible &&
        !font_dropdown_.model.Is_open() && !obfuscate_warning_dialog_.Is_visible() &&
        !color_picker_dialog_.Is_visible() && !Is_eyedropper_active() &&
        !hotkey_help_overlay_.Is_visible() &&
        Update_toolbar_hover_states(Cursor_client_px())) {
        Request_repaint();
    }
}

bool OverlayWindow::Register_window_class(HINSTANCE hinstance) {
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_DBLCLKS; // CS_HREDRAW/CS_VREDRAW cause DWM flicker with D2D
    window_class.lpfnWndProc = &OverlayWindow::Static_wnd_proc;
    window_class.hInstance = hinstance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    window_class.hbrBackground = nullptr;
    window_class.lpszClassName = kOverlayWindowClass;
    return RegisterClassExW(&window_class) != 0;
}

bool OverlayWindow::Create_and_show(HINSTANCE hinstance) {
    if (Is_open()) {
        return true;
    }
    // One overlay at a time: no capture while any overlay window is still around.
    if (!surfaces_.empty() || primary_hwnd_ != nullptr) {
        GREENFLAME_LOG_WRITE(L"overlay",
                             L"Open refused: an overlay window still exists");
        return false;
    }

    if (window_query_ == nullptr) {
        return false;
    }
    hinstance_ = hinstance;
    resources_->Reset();
    mouse_wheel_delta_remainder_ = 0;
    caret_blink_visible_ = true;
    last_painted_cursor_px_ = std::nullopt;
    last_hover_handle_ = std::nullopt;
    suppress_next_lbutton_up_ = false;
    last_press_on_overlay_ui_ = false;
    property_pill_layout_ = {};
    property_pill_anchor_.reset();
    property_pill_hovered_item_ = std::nullopt;
    selection_wheel_ = {};
    swatch_strip_ = {};
    font_dropdown_ = {};
    style_preview_patch_ = std::nullopt;
    color_ui_live_text_before_preview_ = std::nullopt;
    hovered_line_arrow_cap_ = std::nullopt;
    eyedropper_origin_ = EyedropperOrigin::None;
    eyedropper_sampled_color_ = core::kDefaultCustomAnnotationColor;
    hotkey_help_overlay_.Hide();
    obfuscate_warning_dialog_.Hide();
    color_picker_dialog_.Hide();
    color_picker_dialog_.Reset_device_resources();
    text_layout_engine_.reset();

    auto const open_failed = [&](std::wstring_view why) {
        resources_->Reset();
        hinstance_ = nullptr;
        if (events_ != nullptr) {
            events_->On_overlay_failed(L"the overlay could not open (" +
                                       std::wstring(why) + L").");
        }
        return false;
    };
    core::RectPx const bounds = Get_virtual_desktop_bounds_px();
    if (!Capture_virtual_desktop(resources_->base_capture)) {
        return open_failed(L"the screen could not be captured");
    }
    resources_->capture_origin_px = {bounds.left, bounds.top};
    CapturedCursorSnapshot captured_cursor = {};
    if (Capture_cursor_snapshot(captured_cursor)) {
        resources_->captured_cursor = std::move(captured_cursor);
    } else {
        resources_->captured_cursor.reset();
    }

    if (!Rebuild_display_capture() || !resources_->Initialize_for_capture(hinstance_)) {
        return open_failed(L"the screenshot could not be prepared");
    }

    // One window per monitor, else (setting off, or setup failed before any input)
    // one window over the whole desktop.
    std::vector<core::MonitorWithBounds> const monitors = Get_monitors_with_bounds();
    core::PointPx const cursor_screen = Get_cursor_pos_px();
    bool const per_monitor = config_ == nullptr || config_->overlay_window_per_monitor;
    std::wstring fallback_reason =
        per_monitor ? L"" : L"ui.overlay_window_per_monitor is off";
    bool created = false;
    if (per_monitor) {
        core::OverlayLayout const layout =
            core::Plan_overlay_layout(monitors, bounds, cursor_screen, true);
        if (!layout.per_monitor) {
            fallback_reason = L"no monitors to place windows on";
        } else if (Create_surfaces(layout, fallback_reason)) {
            layout_ = layout;
            created = true;
        }
    }
    if (!created) {
        core::OverlayLayout const span =
            core::Plan_overlay_layout(monitors, bounds, cursor_screen, false);
        std::wstring span_failure;
        if (!Create_surfaces(span, span_failure)) {
            GREENFLAME_LOG_WRITE(L"overlay", L"Overlay setup failed: " +
                                                 fallback_reason + L"; span: " +
                                                 span_failure);
            return open_failed(L"its graphics could not start");
        }
        layout_ = span;
    }
#if defined(GREENFLAME_LOG)
    {
        std::wstring line =
            std::wstring(L"Overlay session: mode=") +
            (layout_.per_monitor ? L"per-monitor" : L"span") + L" adapter=\"" +
            Adapter_description(d2d_resources_->d3d_device.Get()) + L"\" windows=";
        for (OverlaySurface const &surface : surfaces_) {
            line += Format_rect_for_debug_log(surface.rect_screen) + L" ";
        }
        // surfaces_ starts with the primary.
        line += L"primary=" + Format_rect_for_debug_log(surfaces_.front().rect_screen);
        if (!layout_.per_monitor) {
            line += L" fallback=\"" + fallback_reason + L"\"";
        }
        GREENFLAME_LOG_WRITE(L"overlay", line);
    }
#endif
    {
        auto const glyphs = resources_->Glyph_pointers();
        (void)d2d_resources_->Upload_glyph_bitmaps(
            std::span<OverlayButtonGlyph const *const>(glyphs));
        if (d2d_resources_->factory && d2d_resources_->dwrite_factory) {
            text_layout_engine_ = std::make_unique<D2DTextLayoutEngine>(
                d2d_resources_->factory.Get(), d2d_resources_->dwrite_factory.Get());
            text_layout_engine_->Set_font_families(Resolve_text_font_families(config_));
            system_font_families_ =
                text_layout_engine_->Enumerate_system_font_families();
        } else {
            system_font_families_.clear();
        }
        font_dropdown_.model.Set_fonts(Resolve_text_font_families(config_),
                                       system_font_families_);
        // Defer COM spell-check initialization until the Text tool is entered or a
        // text annotation is edited.
        spell_check_ready_ = false;
        spell_check_service_.reset();
    }

    controller_.Reset_for_session(monitors);
    controller_.Set_text_layout_engine(text_layout_engine_.get());
    controller_.Set_spell_check_service(nullptr);
    controller_.Set_obfuscate_source_provider(obfuscate_source_provider_.get());
    resources_->cached_snap_edges = Collect_visible_snap_edges();
    controller_.Refresh_snap_edges(resources_->cached_snap_edges, bounds.left,
                                   bounds.top);
    auto const tool_step = [&](core::AnnotationToolId tool, int32_t step) {
        controller_.Set_tool_size_step(tool, step);
    };
    if (config_ != nullptr) {
        tool_step(core::AnnotationToolId::Freehand, config_->brush_size);
        tool_step(core::AnnotationToolId::Line, config_->line_size);
        (void)controller_.Set_line_arrow_mode(core::Line_arrow_mode_from_ends(
            config_->line_arrow_start, config_->line_arrow_end));
        tool_step(core::AnnotationToolId::Rectangle, config_->rect_size);
        (void)controller_.Set_rect_filled(config_->rect_filled);
        tool_step(core::AnnotationToolId::Ellipse, config_->ellipse_size);
        (void)controller_.Set_ellipse_filled(config_->ellipse_filled);
        tool_step(core::AnnotationToolId::Highlighter, config_->highlighter_size);
        tool_step(core::AnnotationToolId::Bubble, config_->bubble_size);
        tool_step(core::AnnotationToolId::Obfuscate, config_->obfuscate_block_size);
        tool_step(core::AnnotationToolId::Text, config_->text_size);
    } else {
        tool_step(core::AnnotationToolId::Freehand, core::AppConfig::kDefaultBrushSize);
        tool_step(core::AnnotationToolId::Line, core::AppConfig::kDefaultLineSize);
        (void)controller_.Set_line_arrow_mode(
            core::Line_arrow_mode_from_ends(core::AppConfig::kDefaultLineArrowStart,
                                            core::AppConfig::kDefaultLineArrowEnd));
        tool_step(core::AnnotationToolId::Rectangle, core::AppConfig::kDefaultRectSize);
        tool_step(core::AnnotationToolId::Ellipse,
                  core::AppConfig::kDefaultEllipseSize);
        tool_step(core::AnnotationToolId::Highlighter,
                  core::AppConfig::kDefaultHighlighterSize);
        tool_step(core::AnnotationToolId::Bubble, core::AppConfig::kDefaultBubbleSize);
        tool_step(core::AnnotationToolId::Obfuscate,
                  core::AppConfig::kDefaultObfuscateBlockSize);
        tool_step(core::AnnotationToolId::Text, core::AppConfig::kDefaultTextSize);
    }
    // Session start: no manipulation can be in progress, so these always apply.
    (void)controller_.Set_brush_annotation_color(
        config_ != nullptr ? config_->Active_annotation_color()
                           : core::kDefaultAnnotationColorPalette[static_cast<size_t>(
                                 core::kDefaultAnnotationColorIndex)]);
    (void)controller_.Set_brush_smoothing_mode(
        config_ != nullptr ? config_->brush_smoothing_mode
                           : core::AppConfig::kDefaultBrushSmoothingMode);
    (void)controller_.Set_highlighter_color(
        config_ != nullptr ? config_->highlighter_colors[static_cast<size_t>(
                                 core::Clamp_highlighter_color_index(
                                     config_->current_highlighter_color_index))]
                           : core::kDefaultHighlighterColorPalette[static_cast<size_t>(
                                 core::kDefaultHighlighterColorIndex)]);
    (void)controller_.Set_highlighter_smoothing_mode(
        config_ != nullptr ? config_->highlighter_smoothing_mode
                           : core::AppConfig::kDefaultHighlighterSmoothingMode);
    (void)controller_.Set_highlighter_opacity_percent(
        config_ != nullptr ? config_->highlighter_opacity_percent
                           : core::kDefaultHighlighterOpacityPercent);
    (void)controller_.Set_text_current_font(
        config_ != nullptr ? config_->text_current_font : core::TextFontChoice::Sans);
    if (config_ != nullptr && !config_->text_font_family.empty()) {
        (void)controller_.Set_text_current_font_family(config_->text_font_family);
    }
    (void)controller_.Set_bubble_current_font(
        config_ != nullptr ? config_->bubble_current_font : core::TextFontChoice::Sans);
    if (config_ != nullptr && !config_->bubble_font_family.empty()) {
        (void)controller_.Set_bubble_current_font_family(config_->bubble_font_family);
    }
    // The others first, without activation; the primary last takes focus.
    for (OverlaySurface const &surface : surfaces_) {
        if (surface.hwnd != primary_hwnd_) {
            ShowWindow(surface.hwnd, SW_SHOWNOACTIVATE);
        }
    }
    ShowWindow(primary_hwnd_, SW_SHOW);
    Reassert_topmost();
    // Lock and display-off notices: no frames are taken then (Presentation_paused).
    session_locked_ = false;
    display_off_ = false;
    caret_blink_timer_running_ = false;
    tool_size_config_dirty_ = false;
    (void)WTSRegisterSessionNotification(primary_hwnd_, NOTIFY_FOR_THIS_SESSION);
    display_state_notify_ = RegisterPowerSettingNotification(
        primary_hwnd_, &GUID_SESSION_DISPLAY_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE);
    return true;
}

bool OverlayWindow::Create_surfaces(core::OverlayLayout const &layout,
                                    std::wstring &failure) {
    creating_ = true;
    auto const fail = [&](std::wstring why) {
        failure = std::move(why);
        Destroy_surfaces_quietly();
        creating_ = false;
        return false;
    };
    if (layout.surfaces.empty() || layout.primary >= layout.surfaces.size()) {
        return fail(L"empty layout");
    }
    d2d_resources_ = std::make_unique<D2DOverlayResources>();
    if (!d2d_resources_->Initialize_factory() ||
        !d2d_resources_->Create_device(nullptr, D3D_DRIVER_TYPE_HARDWARE)) {
        return fail(L"no Direct3D device");
    }
#if defined(DEBUG) || defined(GREENFLAME_LOG)
    // Debug hook: GREENFLAME_FORCE_SPAN_FALLBACK=1 fails per-monitor setup after the
    // first window, to exercise the fallback and its cleanup.
    std::array<wchar_t, 2> force_fallback = {};
    bool const force_span_fallback =
        layout.per_monitor &&
        GetEnvironmentVariableW(L"GREENFLAME_FORCE_SPAN_FALLBACK",
                                force_fallback.data(),
                                static_cast<DWORD>(force_fallback.size())) == 1 &&
        force_fallback[0] == L'1';
#endif
    // The primary first: it owns the others, which keeps them above it, off the
    // taskbar and Alt-Tab, and on its virtual desktop.
    std::vector<size_t> order;
    order.push_back(layout.primary);
    for (size_t i = 0; i < layout.surfaces.size(); ++i) {
        if (i != layout.primary) {
            order.push_back(i);
        }
    }
    for (size_t const index : order) {
        core::OverlaySurfacePlan const &plan = layout.surfaces[index];
        core::RectPx const r = plan.rect_screen;
        HWND const owner = surfaces_.empty() ? nullptr : primary_hwnd_;
        HWND const hwnd = CreateWindowExW(WS_EX_TOPMOST, kOverlayWindowClass, L"",
                                          WS_POPUP, r.left, r.top, r.Width(),
                                          r.Height(), owner, nullptr, hinstance_, this);
        if (hwnd == nullptr) {
            return fail(L"CreateWindowEx failed");
        }
        if (owner == nullptr) {
            primary_hwnd_ = hwnd;
        }
        surfaces_.push_back(OverlaySurface{.hwnd = hwnd,
                                           .rect_screen = plan.rect_screen,
                                           .rect_client = plan.rect_client});
        RECT window_rect{};
        RECT client_rect{};
        (void)GetWindowRect(hwnd, &window_rect);
        (void)GetClientRect(hwnd, &client_rect);
        core::RectPx const actual = core::RectPx::From_ltrb(
            window_rect.left, window_rect.top, window_rect.right, window_rect.bottom);
        if (!core::Surface_matches_plan(
                plan.rect_screen, actual,
                core::SizePx{client_rect.right - client_rect.left,
                             client_rect.bottom - client_rect.top})) {
            return fail(L"window at " + Rect_text(actual) + L", planned " +
                        Rect_text(plan.rect_screen));
        }
        if (!d2d_resources_->Add_swap_chain_target(hwnd, plan.rect_client)) {
            return fail(L"no swap chain for " + Rect_text(plan.rect_screen));
        }
        surfaces_.back().target_index = d2d_resources_->targets.size() - 1;
#if defined(DEBUG) || defined(GREENFLAME_LOG)
        if (force_span_fallback) {
            return fail(L"GREENFLAME_FORCE_SPAN_FALLBACK=1");
        }
#endif
    }
    GdiCaptureResult const &active_desktop = resources_->Active_display_capture();
    int const width = active_desktop.width;
    int const height = active_desktop.height;
    if (!d2d_resources_->Upload_screenshot(active_desktop) ||
        !d2d_resources_->Create_shared_resources() ||
        !d2d_resources_->Create_cache_targets(width, height)) {
        return fail(L"no caches");
    }
    if (resources_->window_capture.Active_display_capture().Is_valid()) {
        (void)d2d_resources_->Upload_lifted_window_capture(
            resources_->window_capture.Active_display_capture());
    } else {
        d2d_resources_->Clear_lifted_window_capture();
    }
    creating_ = false;
    return true;
}

void OverlayWindow::Destroy_surfaces_quietly() {
    // Swap chains go before their windows. creating_ keeps the windows' WM_DESTROY
    // from tearing down the session.
    color_picker_dialog_.Reset_device_resources();
    if (d2d_resources_) {
        d2d_resources_->Release_all();
        d2d_resources_.reset();
    }
    for (auto it = surfaces_.rbegin(); it != surfaces_.rend(); ++it) {
        if (it->hwnd != nullptr) {
            DestroyWindow(it->hwnd);
        }
    }
    surfaces_.clear();
    primary_hwnd_ = nullptr;
}

void OverlayWindow::Destroy() {
    if (!Is_open() || closing_) {
        return;
    }
    if (modal_depth_ > 0) {
        // A Save As dialog or message box is up with its caller on the stack (a
        // WM_CLOSE, or tray Exit, while it runs): end the dialog; the modal scope
        // closes the overlay once its caller has returned.
        close_after_modal_ = true;
        End_modal_dialog();
        return;
    }
    closing_ = true;
    Release_mouse_capture();
    // Swap chains go before their windows.
    if (d2d_resources_) {
        d2d_resources_->Release_targets();
    }
    for (OverlaySurface const &surface : surfaces_) {
        if (surface.hwnd != nullptr && surface.hwnd != primary_hwnd_) {
            DestroyWindow(surface.hwnd);
        }
    }
    // The primary's WM_DESTROY runs the session teardown (On_destroy).
    if (primary_hwnd_ != nullptr) {
        DestroyWindow(primary_hwnd_);
    }
    surfaces_.clear();
    primary_hwnd_ = nullptr;
    closing_ = false;
}

bool OverlayWindow::Is_open() const {
    return std::any_of(surfaces_.begin(), surfaces_.end(), [](OverlaySurface const &s) {
        return s.hwnd != nullptr && IsWindow(s.hwnd) != 0;
    });
}

bool OverlayWindow::Is_surface(HWND hwnd) const noexcept {
    return hwnd != nullptr &&
           std::any_of(surfaces_.begin(), surfaces_.end(),
                       [hwnd](OverlaySurface const &s) { return s.hwnd == hwnd; });
}

void OverlayWindow::Reassert_topmost() const {
    if (modal_depth_ > 0) {
        return; // the dialog stays above every overlay window
    }
    for (OverlaySurface const &surface : surfaces_) {
        if (surface.hwnd != nullptr) {
            (void)SetWindowPos(surface.hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                               SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        }
    }
}

void OverlayWindow::Post_fail_close(std::wstring_view reason) {
    if (closing_ || creating_ || primary_hwnd_ == nullptr) {
        return;
    }
    if (fail_close_reason_.empty()) {
        fail_close_reason_ = reason;
    }
    if (!fail_close_posted_) {
        fail_close_posted_ =
            PostMessageW(primary_hwnd_, kOverlayFailCloseMessage, 0, 0) != FALSE;
        if (!fail_close_posted_) {
            fail_close_pending_ = true;
        }
    }
}

void OverlayWindow::On_fail_close_message() {
    fail_close_posted_ = false;
    if (!Is_open() || closing_) {
        return;
    }
    if (modal_depth_ > 0) {
        // A Save As dialog or message box is up, with its caller on the stack: end the
        // dialog first. The modal scope posts the close again once it returns.
        fail_close_pending_ = true;
        End_modal_dialog();
        return;
    }
    std::wstring const reason = std::move(fail_close_reason_);
    fail_close_reason_.clear();
    GREENFLAME_LOG_WRITE(L"overlay", L"Overlay closed: " + reason);
#if defined(GREENFLAME_LOG)
    Log_gesture_frames();
#endif
    Destroy();
    if (events_ != nullptr) {
        events_->On_overlay_failed(reason);
    }
}

void OverlayWindow::End_modal_dialog() const {
    // IDCANCEL closes the Save As dialog and the message box. A prompt on top of the
    // dialog (overwrite confirm) ignores it: the close then waits for the user, and
    // the save is skipped whatever they answer (Close_requested).
    HWND const popup =
        primary_hwnd_ != nullptr ? GetLastActivePopup(primary_hwnd_) : nullptr;
    if (popup != nullptr && popup != primary_hwnd_) {
        (void)PostMessageW(popup, WM_COMMAND, IDCANCEL, 0);
    }
}

bool OverlayWindow::Close_requested() const noexcept {
    return fail_close_pending_ || fail_close_posted_ || close_after_modal_ ||
           close_after_modal_posted_;
}

bool OverlayWindow::Presentation_paused() const noexcept {
    return session_locked_ || display_off_;
}

void OverlayWindow::Set_presentation_paused(bool session_locked, bool display_off) {
    bool const was_paused = Presentation_paused();
    session_locked_ = session_locked;
    display_off_ = display_off;
    bool const is_paused = Presentation_paused();
    if (was_paused != is_paused) {
        Update_selected_annotation_marquee_timer();
        Update_caret_blink_timer();
    }
    if (was_paused && !is_paused) {
        wait_timeout_streak_ = 0;
        Request_repaint();
    }
}

void OverlayWindow::Check_layout_still_matches(bool recheck_monitors) {
    if (creating_ || closing_ || surfaces_.empty()) {
        return;
    }
    if (recheck_monitors &&
        !core::Layout_still_matches(layout_, Get_monitors_with_bounds(),
                                    Get_virtual_desktop_bounds_px())) {
        Post_fail_close(L"the display layout changed.");
        return;
    }
    for (OverlaySurface const &surface : surfaces_) {
        RECT window_rect{};
        RECT client_rect{};
        if (surface.hwnd == nullptr || GetWindowRect(surface.hwnd, &window_rect) == 0 ||
            GetClientRect(surface.hwnd, &client_rect) == 0) {
            continue;
        }
        if (!core::Surface_matches_plan(
                surface.rect_screen,
                core::RectPx::From_ltrb(window_rect.left, window_rect.top,
                                        window_rect.right, window_rect.bottom),
                core::SizePx{client_rect.right - client_rect.left,
                             client_rect.bottom - client_rect.top})) {
            Post_fail_close(L"an overlay window moved.");
            return;
        }
    }
}

void OverlayWindow::Take_mouse_capture(HWND hwnd) {
    (void)SetCapture(hwnd);
    capture_held_ = true;
}

void OverlayWindow::Release_mouse_capture() {
    if (!capture_held_) {
        return;
    }
    capture_held_ = false;
    releasing_capture_ = true;
    (void)ReleaseCapture();
    releasing_capture_ = false;
}

void OverlayWindow::On_capture_changed(HWND new_owner) {
    // Our own release, a teardown, or capture passing between overlay windows: fine.
    if (releasing_capture_ || closing_ || !capture_held_ || Is_surface(new_owner)) {
        return;
    }
    // Lost while the button was held (lock screen, UAC, Ctrl+Alt+Del, a window that
    // took it): get out rather than guess where the gesture ended.
    capture_held_ = false;
    Post_fail_close(L"mouse input was taken away.");
}

LRESULT OverlayWindow::On_mouse_activate(HWND hwnd, WPARAM wparam, LPARAM lparam) {
    if (hwnd == primary_hwnd_) {
        return DefWindowProcW(hwnd, WM_MOUSEACTIVATE, wparam, lparam);
    }
    // Keyboard focus stays on the primary. A click here still brings the overlay back
    // to the foreground after Alt-Tab, as one window did: the click is this process's
    // last input, so Windows allows it.
    if (GetForegroundWindow() != primary_hwnd_) {
        (void)SetForegroundWindow(primary_hwnd_);
    }
    return MA_NOACTIVATE;
}

void OverlayWindow::Start_gesture_frames() {
#if defined(GREENFLAME_LOG)
    gesture_frames_.clear();
    gesture_frames_.reserve(kGestureFrameCapacity);
    gesture_frames_active_ = true;
    LARGE_INTEGER now{};
    (void)QueryPerformanceCounter(&now);
    gesture_pending_input_qpc_ = now.QuadPart;
#endif
}

void OverlayWindow::Note_gesture_input() {
#if defined(GREENFLAME_LOG)
    if (gesture_frames_active_ && gesture_pending_input_qpc_ == 0) {
        LARGE_INTEGER now{};
        (void)QueryPerformanceCounter(&now);
        gesture_pending_input_qpc_ = now.QuadPart;
    }
#endif
}

void OverlayWindow::Log_gesture_frames() {
#if defined(GREENFLAME_LOG)
    if (!gesture_frames_active_) {
        return;
    }
    gesture_frames_active_ = false;
    if (gesture_frames_.size() < 2) {
        return;
    }
    LARGE_INTEGER frequency{};
    (void)QueryPerformanceFrequency(&frequency);
    auto const to_ms = [&](int64_t ticks) {
        return static_cast<double>(ticks) * kMsPerSecond /
               static_cast<double>(frequency.QuadPart);
    };
    std::vector<double> intervals;
    std::vector<core::FrameIntervalParts> parts;
    intervals.reserve(gesture_frames_.size() - 1);
    parts.reserve(gesture_frames_.size() - 1);
    for (size_t i = 1; i < gesture_frames_.size(); ++i) {
        GestureFrame const &frame = gesture_frames_[i];
        double const interval_ms =
            to_ms(frame.end_qpc - gesture_frames_[i - 1].end_qpc);
        intervals.push_back(interval_ms);
        double const wait_ms = to_ms(frame.wait_qpc);
        parts.push_back(core::FrameIntervalParts{
            .interval_ms = interval_ms,
            .input_to_end_ms = to_ms(frame.end_qpc - frame.input_qpc),
            .wait_ms = wait_ms,
            .paint_ms = to_ms(frame.end_qpc - frame.paint_start_qpc) - wait_ms,
        });
    }
    core::FrameTimeSummary const summary = core::Summarize_frame_times(intervals);
    // Why each interval over kFrameSpikeMs was long: idle (no input), wait
    // (frame-latency wait), paint (drawing) or late (message loop).
    std::wstring spikes;
    auto const spike_counts = core::Summarize_frame_spikes(parts).by_kind;
    for (size_t kind = 0; kind < spike_counts.size(); ++kind) {
        std::string_view const label =
            core::Frame_spike_kind_label(static_cast<core::FrameSpikeKind>(kind));
        spikes += L" " + std::wstring(label.begin(), label.end()) + L"=" +
                  std::to_wstring(spike_counts[kind].count) + L"/" +
                  std::to_wstring(spike_counts[kind].max_ms) + L"ms";
    }
    std::optional<core::AnnotationToolId> const tool =
        controller_.Active_annotation_tool();
    GREENFLAME_LOG_WRITE(
        L"frames",
        std::wstring(L"gesture: tool=") +
            (tool.has_value() ? std::wstring(Tool_name_for_log(*tool)) : L"selection") +
            L" mode=" + (layout_.per_monitor ? L"per-monitor" : L"span") + L" frames=" +
            std::to_wstring(gesture_frames_.size()) + L" p50=" +
            std::to_wstring(summary.p50_ms) + L"ms p95=" +
            std::to_wstring(summary.p95_ms) + L"ms max=" +
            std::to_wstring(summary.max_ms) + L"ms within33=" +
            std::to_wstring(summary.percent_within_30fps) + L"% spikes>" +
            std::to_wstring(static_cast<int>(core::kFrameSpikeMs)) +
            L"ms (count/max):" + spikes);
#endif
}

void OverlayWindow::Rebuild_spell_check_service() {
    if (config_ == nullptr || config_->spell_check_languages.empty()) {
        spell_check_service_.reset();
        controller_.Set_spell_check_service(nullptr);
        return;
    }
    spell_check_service_ =
        std::make_unique<Win32SpellCheckService>(config_->spell_check_languages);
    controller_.Set_spell_check_service(spell_check_service_.get());
}

void OverlayWindow::Ensure_spell_check_service() {
    if (spell_check_ready_) {
        return;
    }
    spell_check_ready_ = true;
    Rebuild_spell_check_service();
}

void OverlayWindow::On_config_updated(bool spell_check_changed) {
    if (Is_open()) {
        if (text_layout_engine_ != nullptr) {
            text_layout_engine_->Set_font_families(Resolve_text_font_families(config_));
        }
        font_dropdown_.model.Set_fonts(Resolve_text_font_families(config_),
                                       system_font_families_);
    }
    if (!spell_check_changed) {
        return;
    }

    // Rebuild when spell-check settings changed so we validate language support and
    // warn immediately, regardless of whether the overlay is currently open.
    Rebuild_spell_check_service();

    if (spell_check_service_ != nullptr && events_ != nullptr) {
        std::vector<std::wstring> const &unsupported =
            spell_check_service_->Unsupported_languages();
        if (!unsupported.empty()) {
            std::wstring msg = L"Unsupported spell check language(s): ";
            for (size_t i = 0; i < unsupported.size(); ++i) {
                if (i > 0) {
                    msg += L", ";
                }
                msg += L'\'' + unsupported[i] + L'\'';
            }
            msg += L'.';
            events_->On_spell_check_languages_unsupported(msg);
        }
    }

    if (!Is_open()) {
        // Overlay is closed; discard the service — it will be lazily initialized when
        // text editing is used in a future session.
        spell_check_ready_ = false;
        spell_check_service_.reset();
        controller_.Set_spell_check_service(nullptr);
    } else {
        spell_check_ready_ = true;
    }
}

core::SnapEdges OverlayWindow::Collect_visible_snap_edges() const {
    core::SnapEdges snap_edges;
    if (window_query_ != nullptr && primary_hwnd_ != nullptr) {
        window_query_->Get_visible_top_level_window_snap_edges(primary_hwnd_,
                                                               snap_edges);
    }
    std::vector<core::RectPx> monitor_rects;
    monitor_rects.reserve(controller_.State().cached_monitors.size());
    for (auto const &monitor : controller_.State().cached_monitors) {
        monitor_rects.push_back(monitor.bounds);
    }
    core::SnapEdges const monitor_edges =
        core::Build_snap_edges_from_screen_rects(monitor_rects, 0, 0);
    snap_edges.vertical.insert(snap_edges.vertical.end(),
                               monitor_edges.vertical.begin(),
                               monitor_edges.vertical.end());
    snap_edges.horizontal.insert(snap_edges.horizontal.end(),
                                 monitor_edges.horizontal.begin(),
                                 monitor_edges.horizontal.end());
    return snap_edges;
}

core::PointPx
OverlayWindow::Refresh_pointer_for_modifier_keys(core::OverlayModifierState mods) {
    if (!Is_freehand_stroke_active()) {
        return Update_pointer_state_from_current_input(mods);
    }
    // Mid-stroke, a modifier key adds no stroke point: the cursor position now is
    // newer than mouse history not yet consumed, so it would land out of order.
    // Re-send the last consumed point with the new modifiers.
    core::PointPx const origin = Desktop_origin_px();
    core::PointPx const screen = stroke_input_.last_consumed.screen;
    core::PointPx const cursor_client = {screen.x - origin.x, screen.y - origin.y};
    Apply_action(
        controller_.On_pointer_move(mods, cursor_client, screen, std::nullopt, {},
                                    std::nullopt, 0, 0),
        /*rebuild_toolbar=*/false); // see Update_pointer_state_from_current_input
    return cursor_client;
}

bool OverlayWindow::Press_lands_on_overlay_ui(core::PointPx cursor) const {
    if (obfuscate_warning_dialog_.Is_visible() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active() || selection_wheel_.visible || swatch_strip_.visible ||
        font_dropdown_.model.Is_open() || hotkey_help_overlay_.Is_visible()) {
        return true;
    }
    if (property_pill_layout_.visible &&
        property_pill_layout_.bounds.Contains(cursor)) {
        return true;
    }
    if (Hit_test_selected_line_arrow_cap(cursor).has_value()) {
        return true;
    }
    return std::ranges::any_of(
        toolbar_buttons_, [cursor](ToolbarButtonEntry const &btn) {
            return btn.button != nullptr && btn.button->Hit_test(cursor);
        });
}

bool OverlayWindow::Is_freehand_tool_armed() const {
    std::optional<core::AnnotationToolId> const tool =
        controller_.Active_annotation_tool();
    return tool == core::AnnotationToolId::Freehand ||
           tool == core::AnnotationToolId::Highlighter;
}

bool OverlayWindow::Is_freehand_stroke_active() const {
    return Is_freehand_tool_armed() && !controller_.Draft_freehand_points().empty();
}

core::PointPx OverlayWindow::Feed_stroke_history(core::OverlayModifierState mods) {
    GREENFLAME_PROFILE_FUNCTION();

    core::MouseMoveSample const message = Current_message_sample();
    core::PointPx const origin = Desktop_origin_px();
    MOUSEMOVEPOINT query{};
    query.x = message.screen.x & kMouseHistoryCoordinateMask;
    query.y = message.screen.y & kMouseHistoryCoordinateMask;
    query.time = message.time_ms;
    std::array<MOUSEMOVEPOINT, core::kMouseMoveHistoryCapacity> history{};
    int const count =
        GetMouseMovePointsEx(sizeof(MOUSEMOVEPOINT), &query, history.data(),
                             static_cast<int>(history.size()), GMMP_USE_DISPLAY_POINTS);

    core::MouseHistoryResult result{};
    if (count < 0) {
        // No history for this message (pen or touch input, a remote session, or a
        // point the buffer no longer holds): take the message point alone.
        ++stroke_input_.fallbacks;
        result.newest = message;
        if (message.screen != stroke_input_.last_consumed.screen) {
            result.points_client.push_back(
                {message.screen.x - origin.x, message.screen.y - origin.y});
        }
    } else {
        std::vector<core::MouseMoveSample> samples;
        samples.reserve(static_cast<size_t>(count));
        for (MOUSEMOVEPOINT const &entry :
             std::span(history).first(static_cast<size_t>(count))) {
            samples.push_back({.screen = {entry.x, entry.y}, .time_ms = entry.time});
        }
        result = core::Collect_new_mouse_points(samples, stroke_input_.last_consumed,
                                                origin);
        if (result.gap) {
            ++stroke_input_.gaps;
        }
        stroke_input_.history_points += result.points_client.size();
    }
    stroke_input_.last_consumed = result.newest;

    // One controller call per point, one repaint request per message.
    core::OverlayAction action = core::OverlayAction::None;
    for (core::PointPx const point : result.points_client) {
        core::OverlayAction const point_action = controller_.On_pointer_move(
            mods, point, {point.x + origin.x, point.y + origin.y}, std::nullopt, {},
            std::nullopt, 0, 0);
        if (point_action != core::OverlayAction::None) {
            action = point_action;
        }
    }
    Apply_action(
        action,
        /*rebuild_toolbar=*/false); // see Update_pointer_state_from_current_input
    return {result.newest.screen.x - origin.x, result.newest.screen.y - origin.y};
}

void OverlayWindow::Log_stroke_input() const {
    GREENFLAME_LOG_WRITE(
        L"freehand", std::wstring(controller_.Active_annotation_tool() ==
                                          core::AnnotationToolId::Highlighter
                                      ? L"highlighter stroke: raw_points="
                                      : L"brush stroke: raw_points=") +
                         std::to_wstring(controller_.Draft_freehand_points().size()) +
                         L" history_points=" +
                         std::to_wstring(stroke_input_.history_points) + L" gaps=" +
                         std::to_wstring(stroke_input_.gaps) + L" fallbacks=" +
                         std::to_wstring(stroke_input_.fallbacks));
}

bool OverlayWindow::Handle_tool_size_delta(int32_t delta_steps) {
    if (controller_.Has_active_text_edit()) {
        std::optional<int32_t> const next_pt =
            controller_.Adjust_active_text_draft_size(delta_steps);
        if (next_pt.has_value()) {
            if (!controller_.Editing_annotation_id().has_value() &&
                config_ != nullptr) {
                config_->text_size =
                    controller_.Tool_size_step(core::AnnotationToolId::Text);
                config_->Normalize();
                Schedule_tool_size_config_save();
            }
            Reset_caret_blink();
            Refresh_property_pill_layout();
            Request_repaint();
        }
        return true;
    }
    std::optional<core::AnnotationToolId> const active_tool =
        controller_.Active_annotation_tool();
    if (!active_tool.has_value()) {
        if (!controller_.Selected_annotation_size_step().has_value()) {
            return false;
        }
        core::OverlayAction const action =
            controller_.Adjust_selected_annotation_size(delta_steps);
        if (action == core::OverlayAction::FailClose) {
            Apply_action(action, false);
            return true;
        }
        if (action != core::OverlayAction::None) {
            Apply_action(action, false);
            Refresh_cursor();
        }
        Schedule_style_coalesce_break();
        return true;
    }
    int32_t const step = controller_.Tool_size_step(*active_tool);
    // step == 0 means this tool does not have a size. Also skip when there's no
    // selection or a manipulation is in progress.
    if (step == 0 || controller_.State().final_selection.Is_empty() ||
        controller_.Is_manipulating()) {
        return false;
    }
    bool const changed = controller_.Adjust_tool_size(delta_steps).has_value();
    if (changed && config_ != nullptr) {
        int32_t const new_step = controller_.Tool_size_step(*active_tool);
        switch (*active_tool) {
        case core::AnnotationToolId::Freehand:
            config_->brush_size = new_step;
            break;
        case core::AnnotationToolId::Line:
            config_->line_size = new_step;
            break;
        case core::AnnotationToolId::Rectangle:
            config_->rect_size = new_step;
            break;
        case core::AnnotationToolId::Ellipse:
            config_->ellipse_size = new_step;
            break;
        case core::AnnotationToolId::Highlighter:
            config_->highlighter_size = new_step;
            break;
        case core::AnnotationToolId::Bubble:
            config_->bubble_size = new_step;
            break;
        case core::AnnotationToolId::Obfuscate:
            config_->obfuscate_block_size = new_step;
            break;
        case core::AnnotationToolId::Text:
            config_->text_size = new_step;
            break;
        case core::AnnotationToolId::FilledRectangle:
        case core::AnnotationToolId::FilledEllipse:
            break;
        }
        config_->Normalize();
        Schedule_tool_size_config_save();
    }
    Refresh_property_pill_layout();
    Request_repaint();
    return true;
}

void OverlayWindow::Sync_line_arrow_config_from_controller() {
    if (config_ == nullptr) {
        return;
    }
    core::LineArrowMode const mode = controller_.Line_arrow_mode();
    bool const arrow_start = core::Line_arrow_mode_has_start(mode);
    bool const arrow_end = core::Line_arrow_mode_has_end(mode);
    if (config_->line_arrow_start == arrow_start &&
        config_->line_arrow_end == arrow_end) {
        return;
    }
    config_->line_arrow_start = arrow_start;
    config_->line_arrow_end = arrow_end;
    config_->Normalize();
    Save_config_now();
}

void OverlayWindow::Sync_shape_filled_config_from_controller() {
    if (config_ == nullptr) {
        return;
    }
    bool const rect_filled = controller_.Rect_filled();
    bool const ellipse_filled = controller_.Ellipse_filled();
    if (config_->rect_filled == rect_filled &&
        config_->ellipse_filled == ellipse_filled) {
        return;
    }
    config_->rect_filled = rect_filled;
    config_->ellipse_filled = ellipse_filled;
    config_->Normalize();
    Save_config_now();
}

void OverlayWindow::Schedule_tool_size_config_save() noexcept {
    tool_size_config_dirty_ = true;
    if (primary_hwnd_ != nullptr) {
        (void)SetTimer(primary_hwnd_, kConfigSaveDebounceTimerId, kConfigSaveDebounceMs,
                       nullptr);
    }
}

void OverlayWindow::Flush_pending_tool_size_config_save() {
    if (primary_hwnd_ != nullptr) {
        (void)KillTimer(primary_hwnd_, kConfigSaveDebounceTimerId);
    }
    if (!tool_size_config_dirty_) {
        return;
    }
    tool_size_config_dirty_ = false;
    if (config_ != nullptr) {
        (void)Save_app_config(*config_);
    }
}

void OverlayWindow::Save_config_now() {
    if (primary_hwnd_ != nullptr) {
        (void)KillTimer(primary_hwnd_, kConfigSaveDebounceTimerId);
    }
    tool_size_config_dirty_ = false;
    if (config_ != nullptr) {
        (void)Save_app_config(*config_);
    }
}

void OverlayWindow::Schedule_style_coalesce_break() noexcept {
    if (primary_hwnd_ != nullptr) {
        (void)SetTimer(primary_hwnd_, kStyleCoalesceTimeoutTimerId,
                       kStyleCoalesceTimeoutMs, nullptr);
    }
}

void OverlayWindow::Cancel_style_coalesce_break() noexcept {
    if (primary_hwnd_ != nullptr) {
        (void)KillTimer(primary_hwnd_, kStyleCoalesceTimeoutTimerId);
    }
    controller_.Break_selected_annotation_style_coalescing();
}

bool OverlayWindow::Read_clipboard_text(std::wstring &out) const {
    out.clear();
    HWND const clipboard_owner =
        (primary_hwnd_ != nullptr && IsWindow(primary_hwnd_) != 0) ? primary_hwnd_
                                                                   : nullptr;
    ScopedClipboardOpen const clipboard(clipboard_owner);
    if (!clipboard.Is_open() || IsClipboardFormatAvailable(CF_UNICODETEXT) == 0) {
        return false;
    }

    HGLOBAL const clipboard_data = GetClipboardData(CF_UNICODETEXT);
    if (clipboard_data == nullptr) {
        return false;
    }
    ScopedGlobalLock const lock(clipboard_data);
    if (lock.Get() == nullptr) {
        return false;
    }

    size_t const total_wchars = GlobalSize(clipboard_data) / sizeof(wchar_t);
    size_t const scan_wchars = std::min(total_wchars, kMaxClipboardTextChars + 1u);
    std::wstring_view const raw_view(static_cast<wchar_t const *>(lock.Get()),
                                     scan_wchars);
    size_t const nul_pos = raw_view.find(L'\0');
    size_t const text_length =
        (nul_pos != std::wstring_view::npos) ? nul_pos : scan_wchars;
    if (text_length > kMaxClipboardTextChars) {
        return false;
    }

    try {
        out = Normalize_text_from_clipboard(raw_view.substr(0, text_length));
        return true;
    } catch (std::bad_alloc const &) {
        out.clear();
        return false;
    }
}

void OverlayWindow::Write_clipboard_text(std::wstring_view text) const {
    if (text.empty()) {
        return;
    }

    std::wstring const clipboard_text = Normalize_text_for_clipboard(text);
    size_t const bytes = (clipboard_text.size() + 1) * sizeof(wchar_t);
    ScopedGlobalAlloc clipboard_data(GlobalAlloc(GMEM_MOVEABLE, bytes));
    if (clipboard_data.Get() == nullptr) {
        return;
    }

    {
        ScopedGlobalLock const lock(clipboard_data.Get());
        if (lock.Get() == nullptr) {
            return;
        }
        std::copy_n(clipboard_text.c_str(), clipboard_text.size() + 1,
                    static_cast<wchar_t *>(lock.Get()));
    }

    HWND const clipboard_owner =
        (primary_hwnd_ != nullptr && IsWindow(primary_hwnd_) != 0) ? primary_hwnd_
                                                                   : nullptr;
    ScopedClipboardOpen const clipboard(clipboard_owner);
    if (!clipboard.Is_open()) {
        return;
    }

    if (EmptyClipboard() != 0 &&
        SetClipboardData(CF_UNICODETEXT, clipboard_data.Get()) != nullptr) {
        (void)clipboard_data.Release();
    }
}

// Allocates a movable HGLOBAL and copies data (including null terminator) into it.
// Returns an empty ScopedGlobalAlloc on failure.
[[nodiscard]] static ScopedGlobalAlloc Alloc_clipboard_bytes(std::string_view data) {
    size_t const byte_count = data.size() + 1;
    ScopedGlobalAlloc hglobal(GlobalAlloc(GMEM_MOVEABLE, byte_count));
    if (hglobal.Get() == nullptr) {
        return {};
    }
    ScopedGlobalLock const lock(hglobal.Get());
    if (lock.Get() == nullptr) {
        return {};
    }
    CLANG_WARN_IGNORE_PUSH("-Wunsafe-buffer-usage-in-container")
    std::span<char> const dest(static_cast<char *>(lock.Get()), byte_count);
    CLANG_WARN_IGNORE_POP()
    std::copy_n(data.data(), data.size(), dest.begin());
    dest[data.size()] = '\0';
    return hglobal;
}

[[nodiscard]] static ScopedGlobalAlloc Alloc_clipboard_wide(std::wstring const &data) {
    size_t const byte_count = (data.size() + 1) * sizeof(wchar_t);
    ScopedGlobalAlloc hglobal(GlobalAlloc(GMEM_MOVEABLE, byte_count));
    if (hglobal.Get() == nullptr) {
        return {};
    }
    ScopedGlobalLock const lock(hglobal.Get());
    if (lock.Get() == nullptr) {
        return {};
    }
    std::copy_n(data.c_str(), data.size() + 1, static_cast<wchar_t *>(lock.Get()));
    return hglobal;
}

void OverlayWindow::Write_clipboard_rich_text(std::wstring_view plain_text,
                                              std::string_view rtf,
                                              std::string_view html) const {
    if (plain_text.empty()) {
        return;
    }

    static UINT const kCfRtf = RegisterClipboardFormat(L"Rich Text Format");
    static UINT const kCfHtmlFormat = RegisterClipboardFormat(L"HTML Format");

    // All HGLOBAL blocks must be allocated before OpenClipboard is called.
    std::wstring const clipboard_text = Normalize_text_for_clipboard(plain_text);
    ScopedGlobalAlloc hglobal_text = Alloc_clipboard_wide(clipboard_text);
    if (hglobal_text.Get() == nullptr) {
        return;
    }

    ScopedGlobalAlloc hglobal_rtf;
    if (!rtf.empty() && kCfRtf != 0) {
        hglobal_rtf = Alloc_clipboard_bytes(rtf);
        if (hglobal_rtf.Get() == nullptr) {
            return;
        }
    }

    ScopedGlobalAlloc hglobal_html;
    if (!html.empty() && kCfHtmlFormat != 0) {
        hglobal_html = Alloc_clipboard_bytes(html);
        if (hglobal_html.Get() == nullptr) {
            return;
        }
    }

    HWND const clipboard_owner =
        (primary_hwnd_ != nullptr && IsWindow(primary_hwnd_) != 0) ? primary_hwnd_
                                                                   : nullptr;
    ScopedClipboardOpen const clipboard(clipboard_owner);
    if (!clipboard.Is_open()) {
        return;
    }

    if (EmptyClipboard() != 0) {
        if (SetClipboardData(CF_UNICODETEXT, hglobal_text.Get()) != nullptr) {
            (void)hglobal_text.Release();
        }
        if (hglobal_rtf.Get() != nullptr &&
            SetClipboardData(kCfRtf, hglobal_rtf.Get()) != nullptr) {
            (void)hglobal_rtf.Release();
        }
        if (hglobal_html.Get() != nullptr &&
            SetClipboardData(kCfHtmlFormat, hglobal_html.Get()) != nullptr) {
            (void)hglobal_html.Release();
        }
    }
}

bool OverlayWindow::Read_clipboard_bytes(UINT fmt, std::string &out) const {
    out.clear();
    HWND const clipboard_owner =
        (primary_hwnd_ != nullptr && IsWindow(primary_hwnd_) != 0) ? primary_hwnd_
                                                                   : nullptr;
    ScopedClipboardOpen const clipboard(clipboard_owner);
    if (!clipboard.Is_open()) {
        return false;
    }

    HGLOBAL const clipboard_data = GetClipboardData(fmt);
    if (clipboard_data == nullptr) {
        return false;
    }
    ScopedGlobalLock const lock(clipboard_data);
    if (lock.Get() == nullptr) {
        return false;
    }

    size_t const total_bytes = GlobalSize(clipboard_data);
    size_t const scan_bytes = std::min(total_bytes, kMaxClipboardBytes + 1u);
    std::string_view const view(static_cast<char const *>(lock.Get()), scan_bytes);
    size_t const nul_pos = view.find('\0');
    size_t const copy_length =
        (nul_pos != std::string_view::npos) ? nul_pos : scan_bytes;
    if (copy_length == 0 || copy_length > kMaxClipboardBytes) {
        return false;
    }

    try {
        out.assign(view.substr(0, copy_length));
        return !out.empty();
    } catch (std::bad_alloc const &) {
        out.clear();
        return false;
    }
}

bool OverlayWindow::Read_clipboard_rtf(std::string &out) const {
    static UINT const kCfRtf = RegisterClipboardFormat(L"Rich Text Format");
    if (kCfRtf == 0 || IsClipboardFormatAvailable(kCfRtf) == 0) {
        return false;
    }
    return Read_clipboard_bytes(kCfRtf, out);
}

bool OverlayWindow::Read_clipboard_html(std::string &out) const {
    static UINT const kCfHtmlFormat = RegisterClipboardFormat(L"HTML Format");
    if (kCfHtmlFormat == 0 || IsClipboardFormatAvailable(kCfHtmlFormat) == 0) {
        return false;
    }
    return Read_clipboard_bytes(kCfHtmlFormat, out);
}

void OverlayWindow::Cancel_highlighter_straighten_pending() noexcept {
    if (highlighter_straighten_pending_) {
        (void)KillTimer(primary_hwnd_, kHighlighterStraightenTimerId);
        highlighter_straighten_pending_ = false;
    }
}

void OverlayWindow::Reset_caret_blink() {
    if (primary_hwnd_ == nullptr || !controller_.Has_active_text_edit()) {
        Stop_caret_blink();
        return;
    }

    UINT const interval = GetCaretBlinkTime();
    if (interval == 0 || interval == INFINITE) {
        Stop_caret_blink();
        return;
    }
    // A reset shows the caret: draw it now if the blink had hidden it (a drag-select
    // move that keeps the selection asks for no paint of its own).
    if (!caret_blink_visible_) {
        Request_repaint();
    }
    caret_blink_visible_ = true;
    caret_blink_step_qpc_ = Qpc_ticks_from_ms(interval);
    caret_blink_clock_.Restart(Now_qpc());
    bool const paused = Presentation_paused() || hotkey_help_overlay_.Is_visible() ||
                        obfuscate_warning_dialog_.Is_visible() ||
                        color_picker_dialog_.Is_visible() || Is_eyedropper_active();
    if (paused) {
        if (caret_blink_timer_running_) {
            (void)KillTimer(primary_hwnd_, kCaretBlinkTimerId);
            caret_blink_timer_running_ = false;
        }
        return;
    }
    (void)SetTimer(primary_hwnd_, kCaretBlinkTimerId, interval, nullptr);
    caret_blink_timer_running_ = true;
}

void OverlayWindow::Stop_caret_blink() noexcept {
    pending_high_surrogate_ = L'\0';
    caret_blink_visible_ = true;
    caret_blink_step_qpc_ = 0;
    caret_blink_timer_running_ = false;
    if (primary_hwnd_ != nullptr) {
        (void)KillTimer(primary_hwnd_, kCaretBlinkTimerId);
    }
}

void OverlayWindow::Update_caret_blink_timer() noexcept {
    if (primary_hwnd_ == nullptr) {
        return;
    }
    if (!controller_.Has_active_text_edit()) {
        Stop_caret_blink();
        return;
    }

    bool const paused = Presentation_paused() || hotkey_help_overlay_.Is_visible() ||
                        obfuscate_warning_dialog_.Is_visible() ||
                        color_picker_dialog_.Is_visible() || Is_eyedropper_active();
    if (paused) {
        if (caret_blink_timer_running_) {
            (void)KillTimer(primary_hwnd_, kCaretBlinkTimerId);
            caret_blink_timer_running_ = false;
        }
        return;
    }

    if (!caret_blink_timer_running_) {
        UINT const interval = GetCaretBlinkTime();
        if (interval == 0 || interval == INFINITE) {
            caret_blink_step_qpc_ = 0;
            caret_blink_visible_ = true;
            return;
        }
        caret_blink_step_qpc_ = Qpc_ticks_from_ms(interval);
        caret_blink_clock_.Restart(Now_qpc());
        (void)SetTimer(primary_hwnd_, kCaretBlinkTimerId, interval, nullptr);
        caret_blink_timer_running_ = true;
    }
}

void OverlayWindow::Update_selected_annotation_marquee_timer() noexcept {
    if (primary_hwnd_ == nullptr) {
        return;
    }

    bool const has_marquee = controller_.Has_selected_annotations() ||
                             controller_.State().annotation_selection_dragging;
    bool const paused = Presentation_paused() || hotkey_help_overlay_.Is_visible() ||
                        obfuscate_warning_dialog_.Is_visible() ||
                        color_picker_dialog_.Is_visible() || Is_eyedropper_active();
    if (has_marquee && !paused) {
        // Do not re-arm the timer on every input event; that can indefinitely delay
        // the next tick while the pointer is moving, freezing the marquee during drag.
        if (!selected_annotation_marquee_timer_running_) {
            (void)SetTimer(primary_hwnd_, kSelectedAnnotationMarqueeTimerId,
                           kSelectedAnnotationMarqueeTimerIntervalMs, nullptr);
            selected_annotation_marquee_timer_running_ = true;
            selected_annotation_marquee_clock_.Restart(Now_qpc());
        }
        return;
    }

    if (!has_marquee) {
        selected_annotation_marquee_phase_px_ = 0;
    }
    if (selected_annotation_marquee_timer_running_) {
        (void)KillTimer(primary_hwnd_, kSelectedAnnotationMarqueeTimerId);
        selected_annotation_marquee_timer_running_ = false;
    }
}

void OverlayWindow::Advance_selected_annotation_marquee_phase() noexcept {
    selected_annotation_marquee_phase_px_ =
        (selected_annotation_marquee_phase_px_ +
         kSelectedAnnotationMarqueePhaseStepPx) %
        greenflame::kSelectedAnnotationMarqueePatternLengthPx;
}

void OverlayWindow::Catch_up_timed_visuals() noexcept {
    int64_t const now = Now_qpc();
    if (selected_annotation_marquee_timer_running_ &&
        selected_annotation_marquee_clock_.Step_on_paint(
            now, Qpc_ticks_from_ms(kSelectedAnnotationMarqueeTimerIntervalMs))) {
        Advance_selected_annotation_marquee_phase();
    }
    if (caret_blink_timer_running_ && caret_blink_step_qpc_ != 0 &&
        controller_.Has_active_text_edit() &&
        caret_blink_clock_.Step_on_paint(now, caret_blink_step_qpc_)) {
        caret_blink_visible_ = !caret_blink_visible_;
    }
}

std::wstring
OverlayWindow::Resolve_effective_font_family(core::TextFontChoice choice,
                                             std::wstring_view explicit_family) const {
    if (!explicit_family.empty()) {
        return std::wstring(explicit_family);
    }
    std::array<std::wstring_view, 4> const families =
        Resolve_text_font_families(config_);
    return std::wstring(families[core::Text_font_choice_index(choice)]);
}

std::optional<core::RectPx> OverlayWindow::Toolbar_union_bounds() const noexcept {
    if (toolbar_buttons_.empty()) {
        return std::nullopt;
    }
    std::optional<core::RectPx> bounds = std::nullopt;
    for (ToolbarButtonEntry const &entry : toolbar_buttons_) {
        if (entry.button == nullptr) {
            continue;
        }
        core::RectPx const r = entry.button->Bounds().Normalized();
        if (r.Is_empty()) {
            continue;
        }
        if (!bounds.has_value()) {
            bounds = r;
        } else {
            bounds = core::RectPx::From_ltrb(
                std::min(bounds->left, r.left), std::min(bounds->top, r.top),
                std::max(bounds->right, r.right), std::max(bounds->bottom, r.bottom));
        }
    }
    return bounds;
}

core::RectPx OverlayWindow::Desktop_client_bounds() const noexcept {
    core::RectPx const desktop = Desktop_rect_screen();
    return core::RectPx::From_ltrb(0, 0, desktop.Width(), desktop.Height());
}

std::optional<core::AnnotationLineEndpoint>
OverlayWindow::Hit_test_selected_line_arrow_cap(core::PointPx cursor) const {
    if (obfuscate_warning_dialog_.Is_visible() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active() || hotkey_help_overlay_.Is_visible() ||
        selection_wheel_.visible || swatch_strip_.visible ||
        font_dropdown_.model.Is_open() || controller_.Has_active_text_edit() ||
        controller_.Line_rail_preview_point().has_value() ||
        !controller_.Should_show_selected_annotation_handles() ||
        controller_.Selected_annotation_count() != 1) {
        return std::nullopt;
    }
    if (std::optional<core::AnnotationEditTarget> const handle =
            controller_.Selected_annotation_edit_target_at(cursor);
        handle.has_value() &&
        (handle->kind == core::AnnotationEditTargetKind::LineStartHandle ||
         handle->kind == core::AnnotationEditTargetKind::LineEndHandle ||
         handle->kind == core::AnnotationEditTargetKind::LineControlPointHandle)) {
        return std::nullopt;
    }
    core::Annotation const *const selected = controller_.Selected_annotation();
    if (selected == nullptr) {
        return std::nullopt;
    }
    auto const *const line = std::get_if<core::LineAnnotation>(&selected->data);
    if (line == nullptr) {
        return std::nullopt;
    }
    return core::Hit_test_line_arrow_caps(*line, cursor, Desktop_client_bounds());
}

void OverlayWindow::Refresh_property_pill_layout() {
    auto const &s = controller_.State();
    bool const blocked =
        s.final_selection.Is_empty() || s.dragging || s.handle_dragging ||
        s.move_dragging || s.modifier_preview || s.annotation_selection_dragging ||
        controller_.Has_active_annotation_gesture() ||
        controller_.Has_active_annotation_edit() ||
        obfuscate_warning_dialog_.Is_visible() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active() || hotkey_help_overlay_.Is_visible();
    if (blocked) {
        property_pill_layout_ = {};
        property_pill_anchor_.reset();
        property_pill_hovered_item_ = std::nullopt;
        return;
    }

    std::vector<core::RectPx> const monitor_client_rects =
        core::Monitor_rects_in_client(s.cached_monitors, Desktop_origin_px());

    core::PillBuildParams params{};
    params.selection = s.final_selection;
    params.toolbar_bounds = Toolbar_union_bounds();
    params.available_monitors = monitor_client_rects;
    params.font_dropdown_open = font_dropdown_.model.Is_open();
    params.font_filter_text = std::wstring(font_dropdown_.model.Filter());
    std::optional<uint64_t> current_annotation_id = std::nullopt;
    uint64_t current_geometry_signature = 0;
    core::PointPx current_live_text_origin = {};

    if (core::TextEditController *const text_edit = controller_.Active_text_edit();
        text_edit != nullptr) {
        core::TextDraftView const view = text_edit->Build_view();
        core::TextAnnotationBaseStyle const base = text_edit->Base_style();
        core::RectPx target = view.annotation != nullptr
                                  ? view.annotation->visual_bounds
                                  : core::RectPx{};
        if (target.Is_empty()) {
            target = view.caret_rect;
        }
        current_annotation_id = controller_.Editing_annotation_id();
        if (view.annotation != nullptr) {
            current_live_text_origin = view.annotation->origin;
        }
        params.subject = core::PropertyPillSubjectKind::LiveTextEdit;
        params.target_bounds = target;
        params.active_color = base.color;
        params.size_step = core::Text_size_step_from_point_size(base.point_size);
        params.display_size_value = base.point_size;
        params.font_family_label =
            Resolve_effective_font_family(base.font_choice, base.font_family);
        params.live_text_style_flags = text_edit->Active_style_flags();
    } else if (controller_.Can_edit_selected_annotation()) {
        core::Annotation const *const selected = controller_.Selected_annotation();
        if (selected != nullptr) {
            current_annotation_id = selected->id;
            params.subject = core::PropertyPillSubjectKind::SelectedAnnotation;
            params.target_bounds =
                controller_.Selected_annotation_bounds().value_or(core::RectPx{});
            params.selected_kind = selected->Kind();
            params.size_step = controller_.Selected_annotation_size_step().value_or(0);
            std::visit(
                core::Overloaded{
                    [&](core::FreehandStrokeAnnotation const &freehand) {
                        params.selected_is_highlighter =
                            core::Annotation_is_highlighter(freehand);
                        params.active_color = freehand.style.color;
                        params.display_size_value = freehand.style.width_px;
                        params.highlighter_opacity_percent =
                            freehand.style.opacity_percent;
                    },
                    [&](core::LineAnnotation const &line) {
                        params.active_color = line.style.color;
                        params.display_size_value = line.style.width_px;
                        params.selected_line_arrow_mode =
                            core::Line_arrow_mode_from_ends(line.arrow_start,
                                                            line.arrow_end);
                        constexpr uint64_t fnv_offset = 14695981039346656037ull;
                        constexpr uint64_t fnv_prime = 1099511628211ull;
                        auto const mix_pt = [&](uint64_t &h, core::PointPx p) {
                            h ^= static_cast<uint64_t>(static_cast<uint32_t>(p.x));
                            h *= fnv_prime;
                            h ^= static_cast<uint64_t>(static_cast<uint32_t>(p.y));
                            h *= fnv_prime;
                        };
                        uint64_t hash = fnv_offset;
                        mix_pt(hash, line.start);
                        mix_pt(hash, line.end);
                        hash ^= static_cast<uint64_t>(line.control_points.size());
                        hash *= fnv_prime;
                        for (core::PointPx const &pt : line.control_points) {
                            mix_pt(hash, pt);
                        }
                        current_geometry_signature = hash;
                    },
                    [&](core::RectangleAnnotation const &rect) {
                        params.active_color = rect.style.color;
                        params.display_size_value = rect.style.width_px;
                        params.selected_shape_filled = rect.filled;
                    },
                    [&](core::EllipseAnnotation const &ellipse) {
                        params.active_color = ellipse.style.color;
                        params.display_size_value = ellipse.style.width_px;
                        params.selected_shape_filled = ellipse.filled;
                    },
                    [&](core::ObfuscateAnnotation const &obfuscate) {
                        params.obfuscate_blur_mode =
                            obfuscate.block_size <= core::kObfuscateMinBlockSize;
                        params.display_size_value = obfuscate.block_size;
                    },
                    [&](core::TextAnnotation const &text) {
                        params.active_color = text.base_style.color;
                        params.display_size_value = text.base_style.point_size;
                        params.font_family_label = Resolve_effective_font_family(
                            text.base_style.font_choice, text.base_style.font_family);
                    },
                    [&](core::BubbleAnnotation const &) {},
                },
                selected->data);
        }
    } else if (std::optional<core::AnnotationToolId> const tool =
                   controller_.Active_annotation_tool();
               tool.has_value()) {
        params.subject = core::PropertyPillSubjectKind::CreationTool;
        params.creation_tool = *tool;
        params.size_step = controller_.Tool_size_step(*tool);
        params.display_size_value = (*tool == core::AnnotationToolId::Text)
                                        ? controller_.Text_point_size()
                                        : controller_.Tool_physical_size(*tool);
        if (*tool == core::AnnotationToolId::Highlighter) {
            params.active_color = controller_.Highlighter_color();
            params.highlighter_opacity_percent =
                controller_.Highlighter_opacity_percent();
        } else if (*tool == core::AnnotationToolId::Obfuscate) {
            params.obfuscate_blur_mode =
                params.size_step <= core::kObfuscateMinBlockSize;
        } else {
            params.active_color = controller_.Annotation_color();
        }
        if (*tool == core::AnnotationToolId::Text) {
            params.font_family_label =
                Resolve_effective_font_family(controller_.Text_current_font(),
                                              controller_.Text_current_font_family());
        } else if (*tool == core::AnnotationToolId::Bubble) {
            params.font_family_label =
                Resolve_effective_font_family(controller_.Bubble_current_font(),
                                              controller_.Bubble_current_font_family());
        }
    }

    bool const is_edit_subject =
        params.subject == core::PropertyPillSubjectKind::SelectedAnnotation ||
        params.subject == core::PropertyPillSubjectKind::LiveTextEdit;
    if (is_edit_subject && property_pill_anchor_.has_value() &&
        property_pill_anchor_->subject == params.subject &&
        property_pill_anchor_->annotation_id == current_annotation_id &&
        property_pill_anchor_->geometry_signature == current_geometry_signature &&
        property_pill_anchor_->live_text_origin == current_live_text_origin &&
        property_pill_anchor_->selection == params.selection &&
        property_pill_anchor_->toolbar_bounds == params.toolbar_bounds) {
        params.locked_anchor = property_pill_anchor_->anchor;
    }

    property_pill_layout_ = core::Compute_pill_layout(params);
    if (is_edit_subject && property_pill_layout_.visible) {
        property_pill_anchor_ = PropertyPillAnchorState{
            .annotation_id = current_annotation_id,
            .geometry_signature = current_geometry_signature,
            .toolbar_bounds = params.toolbar_bounds,
            .selection = params.selection,
            .anchor =
                core::PillAnchor{
                    .left = property_pill_layout_.bounds.left,
                    .top = property_pill_layout_.bounds.top,
                    .placement = property_pill_layout_.placement,
                },
            .live_text_origin = current_live_text_origin,
            .subject = params.subject,
        };
    } else {
        property_pill_anchor_.reset();
    }
    if (!property_pill_layout_.visible ||
        (property_pill_hovered_item_.has_value() &&
         *property_pill_hovered_item_ >= property_pill_layout_.items.size())) {
        property_pill_hovered_item_ = std::nullopt;
    }
}

void OverlayWindow::Dismiss_property_popups(bool revert_preview, bool repaint) {
    bool const had_popup = selection_wheel_.visible || swatch_strip_.visible ||
                           font_dropdown_.model.Is_open();
    Dismiss_font_dropdown(revert_preview, /*repaint=*/false);
    Dismiss_swatch_strip(revert_preview, /*repaint=*/false);
    Dismiss_selection_wheel(revert_preview, /*repaint=*/false);
    if (repaint && had_popup) {
        Request_repaint();
    }
}

void OverlayWindow::Clear_style_preview_patch(bool invalidate_cache) {
    if (!style_preview_patch_.has_value()) {
        return;
    }
    style_preview_patch_.reset();
    if (invalidate_cache && d2d_resources_ != nullptr) {
        d2d_resources_->Invalidate_annotations();
    }
}

void OverlayWindow::Apply_live_color_preview(COLORREF color, ColorEditTarget target) {
    if (target == ColorEditTarget::ToolDefault) {
        return;
    }
    if (target == ColorEditTarget::LiveTextNewDraft ||
        target == ColorEditTarget::LiveTextReEdit) {
        core::TextEditController *const text_edit = controller_.Active_text_edit();
        if (text_edit == nullptr) {
            return;
        }
        if (!color_ui_live_text_before_preview_.has_value()) {
            color_ui_live_text_before_preview_ = text_edit->Base_style();
        }
        core::TextAnnotationBaseStyle preview_style =
            *color_ui_live_text_before_preview_;
        preview_style.color = color;
        text_edit->Preview_base_style(preview_style);
        Request_repaint();
        return;
    }

    core::Annotation const *const selected = controller_.Selected_annotation();
    if (selected == nullptr) {
        return;
    }
    std::span<const core::Annotation> const annotations = controller_.Annotations();
    size_t selected_index = annotations.size();
    for (size_t i = 0; i < annotations.size(); ++i) {
        if (annotations[i].id == selected->id) {
            selected_index = i;
            break;
        }
    }
    if (selected_index >= annotations.size()) {
        return;
    }

    core::Annotation preview = *selected;
    bool applicable = true;
    std::visit(
        core::Overloaded{
            [&](core::FreehandStrokeAnnotation &freehand) {
                freehand.style.color = color;
            },
            [&](core::LineAnnotation &line) { line.style.color = color; },
            [&](core::RectangleAnnotation &rect) { rect.style.color = color; },
            [&](core::EllipseAnnotation &ellipse) { ellipse.style.color = color; },
            [&](core::TextAnnotation &text) {
                text.base_style.color = color;
                if (text_layout_engine_ != nullptr) {
                    text_layout_engine_->Rasterize(text);
                }
            },
            [&](core::ObfuscateAnnotation &) { applicable = false; },
            [&](core::BubbleAnnotation &) { applicable = false; },
        },
        preview.data);
    if (!applicable) {
        return;
    }
    style_preview_patch_ = core::AnnotationPreviewPatch{
        .index = selected_index,
        .annotation = std::move(preview),
    };
    if (d2d_resources_ != nullptr) {
        d2d_resources_->Invalidate_annotations();
    }
    Request_repaint();
}

void OverlayWindow::Apply_live_font_preview(std::wstring_view font_family,
                                            ColorEditTarget target) {
    if (target == ColorEditTarget::ToolDefault || font_family.empty()) {
        return;
    }
    if (target == ColorEditTarget::LiveTextNewDraft ||
        target == ColorEditTarget::LiveTextReEdit) {
        core::TextEditController *const text_edit = controller_.Active_text_edit();
        if (text_edit == nullptr) {
            return;
        }
        if (!font_dropdown_.live_text_before_preview.has_value()) {
            font_dropdown_.live_text_before_preview = text_edit->Base_style();
        }
        core::TextAnnotationBaseStyle preview_style =
            *font_dropdown_.live_text_before_preview;
        preview_style.font_family = std::wstring(font_family);
        text_edit->Preview_base_style(preview_style);
        Request_repaint();
        return;
    }

    if (text_layout_engine_ == nullptr) {
        return;
    }
    core::Annotation const *const selected = controller_.Selected_annotation();
    if (selected == nullptr ||
        !std::holds_alternative<core::TextAnnotation>(selected->data)) {
        return;
    }
    std::span<const core::Annotation> const annotations = controller_.Annotations();
    size_t selected_index = annotations.size();
    for (size_t i = 0; i < annotations.size(); ++i) {
        if (annotations[i].id == selected->id) {
            selected_index = i;
            break;
        }
    }
    if (selected_index >= annotations.size()) {
        return;
    }

    core::Annotation preview = *selected;
    auto &text = std::get<core::TextAnnotation>(preview.data);
    text.base_style.font_family = std::wstring(font_family);
    core::TextDraftBuffer layout_buffer{};
    layout_buffer.base_style = text.base_style;
    layout_buffer.runs = text.runs;
    core::DraftTextLayoutResult const layout =
        text_layout_engine_->Build_draft_layout(layout_buffer, text.origin);
    if (!layout.visual_bounds.Is_empty()) {
        text.visual_bounds = layout.visual_bounds;
    }
    text_layout_engine_->Rasterize(text);

    style_preview_patch_ = core::AnnotationPreviewPatch{
        .index = selected_index,
        .annotation = std::move(preview),
    };
    if (d2d_resources_ != nullptr) {
        d2d_resources_->Invalidate_annotations();
    }
    Request_repaint();
}

void OverlayWindow::Revert_live_style_preview() {
    bool changed = style_preview_patch_.has_value();
    Clear_style_preview_patch(/*invalidate_cache=*/true);
    if (color_ui_live_text_before_preview_.has_value()) {
        if (core::TextEditController *const text_edit = controller_.Active_text_edit();
            text_edit != nullptr) {
            text_edit->Preview_base_style(*color_ui_live_text_before_preview_);
            changed = true;
        }
    }
    if (font_dropdown_.live_text_before_preview.has_value()) {
        if (core::TextEditController *const text_edit = controller_.Active_text_edit();
            text_edit != nullptr) {
            text_edit->Preview_base_style(*font_dropdown_.live_text_before_preview);
            changed = true;
        }
    }
    if (changed) {
        Request_repaint();
    }
}

bool OverlayWindow::Can_open_color_ui(ColorEditTarget &target_out,
                                      bool &is_highlighter_out) const noexcept {
    auto const &s = controller_.State();
    if (s.final_selection.Is_empty() || s.dragging || s.handle_dragging ||
        s.move_dragging || s.modifier_preview ||
        controller_.Has_active_annotation_gesture() || controller_.Is_manipulating() ||
        obfuscate_warning_dialog_.Is_visible() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active() || hotkey_help_overlay_.Is_visible()) {
        return false;
    }
    if (controller_.Has_active_text_edit()) {
        target_out = controller_.Editing_annotation_id().has_value()
                         ? ColorEditTarget::LiveTextReEdit
                         : ColorEditTarget::LiveTextNewDraft;
        is_highlighter_out = false;
        return true;
    }
    if (controller_.Can_edit_selected_annotation()) {
        core::Annotation const *const selected = controller_.Selected_annotation();
        if (selected == nullptr ||
            selected->Kind() == core::AnnotationKind::Obfuscate ||
            selected->Kind() == core::AnnotationKind::Bubble) {
            return false;
        }
        target_out = ColorEditTarget::SelectedAnnotation;
        auto const *const freehand =
            std::get_if<core::FreehandStrokeAnnotation>(&selected->data);
        is_highlighter_out =
            freehand != nullptr && core::Annotation_is_highlighter(*freehand);
        return true;
    }
    std::optional<core::AnnotationToolId> const tool =
        controller_.Active_annotation_tool();
    if (!tool.has_value() || *tool == core::AnnotationToolId::Obfuscate) {
        return false;
    }
    target_out = ColorEditTarget::ToolDefault;
    is_highlighter_out = (*tool == core::AnnotationToolId::Highlighter);
    return true;
}

COLORREF
OverlayWindow::Resolve_target_committed_color(ColorEditTarget target,
                                              bool is_highlighter) const noexcept {
    if (target == ColorEditTarget::ToolDefault) {
        return is_highlighter ? controller_.Highlighter_color()
                              : controller_.Annotation_color();
    }
    if (target == ColorEditTarget::LiveTextNewDraft ||
        target == ColorEditTarget::LiveTextReEdit) {
        if (color_ui_live_text_before_preview_.has_value()) {
            return color_ui_live_text_before_preview_->color;
        }
        if (core::TextEditController const *const text_edit =
                controller_.Active_text_edit();
            text_edit != nullptr) {
            return text_edit->Base_style().color;
        }
        return controller_.Annotation_color();
    }
    if (core::Annotation const *const selected = controller_.Selected_annotation();
        selected != nullptr) {
        COLORREF color = controller_.Annotation_color();
        std::visit(
            core::Overloaded{
                [&](core::FreehandStrokeAnnotation const &fh) {
                    color = fh.style.color;
                },
                [&](core::LineAnnotation const &line) { color = line.style.color; },
                [&](core::RectangleAnnotation const &rect) {
                    color = rect.style.color;
                },
                [&](core::EllipseAnnotation const &ellipse) {
                    color = ellipse.style.color;
                },
                [&](core::TextAnnotation const &text) {
                    color = text.base_style.color;
                },
                [&](core::ObfuscateAnnotation const &) {},
                [&](core::BubbleAnnotation const &) {},
            },
            selected->data);
        return color;
    }
    return is_highlighter ? controller_.Highlighter_color()
                          : controller_.Annotation_color();
}

std::span<const COLORREF> OverlayWindow::Selection_wheel_palette(
    core::AnnotationWheelColorPalette &scratch) const noexcept {
    if (selection_wheel_.is_highlighter) {
        core::HighlighterColorPalette const &hl =
            config_ != nullptr ? config_->highlighter_colors
                               : core::kDefaultHighlighterColorPalette;
        return std::span<const COLORREF>(hl.data(), hl.size());
    }
    core::AnnotationColorPalette const &base =
        config_ != nullptr ? config_->annotation_colors
                           : core::kDefaultAnnotationColorPalette;
    COLORREF const custom = config_ != nullptr ? config_->custom_annotation_color
                                               : core::kDefaultCustomAnnotationColor;
    scratch = core::Build_annotation_wheel_colors(base, custom);
    return std::span<const COLORREF>(scratch.data(), scratch.size());
}

std::optional<size_t> OverlayWindow::Selection_wheel_selected_segment() const noexcept {
    if (!selection_wheel_.visible) {
        return std::nullopt;
    }
    if (selection_wheel_.target == ColorEditTarget::ToolDefault) {
        if (selection_wheel_.is_highlighter) {
            int32_t const idx = config_ != nullptr
                                    ? core::Clamp_highlighter_color_index(
                                          config_->current_highlighter_color_index)
                                    : core::kDefaultHighlighterColorIndex;
            return static_cast<size_t>(idx);
        }
        if (config_ != nullptr && config_->current_annotation_color_is_custom) {
            return core::kAnnotationWheelCustomSlotIndex;
        }
        int32_t const idx = config_ != nullptr
                                ? core::Clamp_annotation_color_index(
                                      config_->current_annotation_color_index)
                                : core::kDefaultAnnotationColorIndex;
        return core::Annotation_palette_index_to_wheel_visual_index(
            static_cast<size_t>(idx));
    }

    COLORREF const active = Resolve_target_committed_color(
        selection_wheel_.target, selection_wheel_.is_highlighter);
    core::AnnotationWheelColorPalette scratch{};
    std::span<const COLORREF> const palette = Selection_wheel_palette(scratch);
    if (selection_wheel_.is_highlighter) {
        for (size_t i = 0; i < palette.size(); ++i) {
            if (palette[i] == active) {
                return i;
            }
        }
        return std::nullopt;
    }
    for (size_t i = 0; i < palette.size(); ++i) {
        if (i == core::kAnnotationWheelCustomSlotIndex) {
            continue;
        }
        if (palette[i] == active) {
            return i;
        }
    }
    if (core::kAnnotationWheelCustomSlotIndex < palette.size() &&
        palette[core::kAnnotationWheelCustomSlotIndex] == active) {
        return core::kAnnotationWheelCustomSlotIndex;
    }
    return std::nullopt;
}

std::optional<size_t> OverlayWindow::Explicit_selection_wheel_hover() const noexcept {
    if (selection_wheel_.nav_hovered_segment.has_value()) {
        return selection_wheel_.nav_hovered_segment;
    }
    return selection_wheel_.mouse_hovered_segment;
}

std::optional<size_t> OverlayWindow::Effective_selection_wheel_hover() const noexcept {
    if (std::optional<size_t> const explicit_hover = Explicit_selection_wheel_hover();
        explicit_hover.has_value()) {
        return explicit_hover;
    }
    return Selection_wheel_selected_segment();
}

void OverlayWindow::Open_selection_wheel_at_cursor(core::PointPx cursor) {
    ColorEditTarget target = ColorEditTarget::ToolDefault;
    bool is_highlighter = false;
    if (!Can_open_color_ui(target, is_highlighter)) {
        return;
    }
    Dismiss_font_dropdown(/*revert_preview=*/true, /*repaint=*/false);
    Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/false);
    if (selection_wheel_.visible) {
        Revert_live_style_preview();
        color_ui_live_text_before_preview_.reset();
    }
    Cancel_style_coalesce_break();
    selection_wheel_.visible = true;
    selection_wheel_.target = target;
    selection_wheel_.is_highlighter = is_highlighter;
    selection_wheel_.center = cursor;
    selection_wheel_.mouse_hovered_segment = std::nullopt;
    selection_wheel_.nav_hovered_segment = std::nullopt;
    selection_wheel_.hovered_custom_tab = std::nullopt;
    selection_wheel_.scroll_delta_remainder = 0;
    if (target == ColorEditTarget::LiveTextNewDraft ||
        target == ColorEditTarget::LiveTextReEdit) {
        if (core::TextEditController *const text_edit = controller_.Active_text_edit();
            text_edit != nullptr) {
            color_ui_live_text_before_preview_ = text_edit->Base_style();
        }
    }
    last_hover_handle_ = std::nullopt;
    hovered_line_arrow_cap_ = std::nullopt;
    property_pill_hovered_item_ = std::nullopt;
    (void)Clear_toolbar_hover_states();
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Dismiss_selection_wheel(bool revert_preview, bool repaint) {
    if (!selection_wheel_.visible) {
        return;
    }
    if (revert_preview) {
        Revert_live_style_preview();
    } else {
        Clear_style_preview_patch(/*invalidate_cache=*/false);
    }
    color_ui_live_text_before_preview_.reset();
    selection_wheel_ = {};
    if (primary_hwnd_ != nullptr) {
        Refresh_cursor();
    }
    if (repaint) {
        Request_repaint();
    }
}

bool OverlayWindow::Update_selection_wheel_hover(core::PointPx cursor) {
    if (!selection_wheel_.visible) {
        return false;
    }
    std::optional<size_t> const selected = Selection_wheel_selected_segment();
    std::optional<size_t> const prev_explicit = Explicit_selection_wheel_hover();
    if (!selection_wheel_.is_highlighter) {
        std::optional<core::CustomWheelActionTab> const tab_hit =
            core::Hit_test_custom_wheel_tab(selection_wheel_.center, cursor, selected,
                                            prev_explicit,
                                            selection_wheel_.hovered_custom_tab);
        if (tab_hit.has_value()) {
            bool const changed = tab_hit != selection_wheel_.hovered_custom_tab ||
                                 selection_wheel_.mouse_hovered_segment.has_value();
            selection_wheel_.hovered_custom_tab = tab_hit;
            selection_wheel_.mouse_hovered_segment = std::nullopt;
            if (changed) {
                Revert_live_style_preview();
            }
            return changed;
        }
    }

    bool const tab_cleared = selection_wheel_.hovered_custom_tab.has_value();
    selection_wheel_.hovered_custom_tab = std::nullopt;

    core::AnnotationWheelColorPalette scratch{};
    std::span<const COLORREF> const palette = Selection_wheel_palette(scratch);
    std::optional<size_t> const seg_hit = core::Hit_test_selection_wheel_segment(
        selection_wheel_.center, cursor, palette.size(), selected, prev_explicit);

    bool changed = tab_cleared || seg_hit != selection_wheel_.mouse_hovered_segment;
    selection_wheel_.mouse_hovered_segment = seg_hit;
    if (seg_hit.has_value() && selection_wheel_.nav_hovered_segment.has_value()) {
        selection_wheel_.nav_hovered_segment = std::nullopt;
        changed = true;
    }
    if (changed) {
        if (std::optional<size_t> const explicit_hover =
                Explicit_selection_wheel_hover();
            explicit_hover.has_value() && *explicit_hover < palette.size()) {
            Apply_live_color_preview(palette[*explicit_hover], selection_wheel_.target);
        } else {
            Revert_live_style_preview();
        }
    }
    return changed;
}

void OverlayWindow::Navigate_selection_wheel_by(int steps) {
    if (!selection_wheel_.visible || steps == 0) {
        return;
    }
    core::AnnotationWheelColorPalette scratch{};
    std::span<const COLORREF> const palette = Selection_wheel_palette(scratch);
    if (palette.empty()) {
        return;
    }
    size_t const current = Effective_selection_wheel_hover().value_or(0);
    int64_t const n = static_cast<int64_t>(palette.size());
    int64_t const idx = (((static_cast<int64_t>(current) + steps) % n) + n) % n;
    selection_wheel_.nav_hovered_segment = static_cast<size_t>(idx);
    selection_wheel_.hovered_custom_tab = std::nullopt;
    Apply_live_color_preview(palette[static_cast<size_t>(idx)],
                             selection_wheel_.target);
    Request_repaint();
}

void OverlayWindow::Select_selection_wheel_segment(size_t index) {
    if (!selection_wheel_.visible) {
        return;
    }
    core::AnnotationWheelColorPalette scratch{};
    std::span<const COLORREF> const palette = Selection_wheel_palette(scratch);
    if (index >= palette.size()) {
        return;
    }
    COLORREF const chosen_color = palette[index];
    ColorEditTarget const target = selection_wheel_.target;
    bool const is_highlighter = selection_wheel_.is_highlighter;

    Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/false);

    if (is_highlighter) {
        Commit_color_for_target(chosen_color, target, /*is_highlighter=*/true, index,
                                /*is_custom_slot=*/false);
        return;
    }
    if (index == core::kAnnotationWheelCustomSlotIndex) {
        Commit_color_for_target(chosen_color, target, /*is_highlighter=*/false,
                                std::nullopt, /*is_custom_slot=*/true);
        return;
    }
    std::optional<size_t> const preset_index =
        core::Annotation_wheel_visual_index_to_palette_index(index);
    Commit_color_for_target(chosen_color, target, /*is_highlighter=*/false,
                            preset_index, /*is_custom_slot=*/false);
}

void OverlayWindow::Toggle_swatch_strip_from_pill() {
    if (swatch_strip_.visible && swatch_strip_.anchored_to_pill) {
        Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/true);
        return;
    }
    ColorEditTarget target = ColorEditTarget::ToolDefault;
    bool is_highlighter = false;
    if (!Can_open_color_ui(target, is_highlighter)) {
        return;
    }
    Dismiss_font_dropdown(/*revert_preview=*/true, /*repaint=*/false);
    Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/false);
    if (swatch_strip_.visible) {
        Revert_live_style_preview();
        color_ui_live_text_before_preview_.reset();
    }
    Cancel_style_coalesce_break();
    swatch_strip_.visible = true;
    swatch_strip_.anchored_to_pill = true;
    swatch_strip_.target = target;
    swatch_strip_.is_highlighter = is_highlighter;
    swatch_strip_.anchor_cursor = Cursor_client_px();
    swatch_strip_.mouse_hovered_item = std::nullopt;
    swatch_strip_.nav_hovered_item = std::nullopt;
    swatch_strip_.scroll_delta_remainder = 0;
    if (target == ColorEditTarget::LiveTextNewDraft ||
        target == ColorEditTarget::LiveTextReEdit) {
        if (core::TextEditController *const text_edit = controller_.Active_text_edit();
            text_edit != nullptr) {
            color_ui_live_text_before_preview_ = text_edit->Base_style();
        }
    }
    Refresh_swatch_strip_layout();
    last_hover_handle_ = std::nullopt;
    hovered_line_arrow_cap_ = std::nullopt;
    (void)Clear_toolbar_hover_states();
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Dismiss_swatch_strip(bool revert_preview, bool repaint) {
    if (!swatch_strip_.visible) {
        return;
    }
    if (revert_preview) {
        Revert_live_style_preview();
    } else {
        Clear_style_preview_patch(/*invalidate_cache=*/false);
    }
    color_ui_live_text_before_preview_.reset();
    swatch_strip_ = {};
    if (primary_hwnd_ != nullptr) {
        Refresh_cursor();
    }
    if (repaint) {
        Request_repaint();
    }
}

void OverlayWindow::Refresh_swatch_strip_layout() {
    if (!swatch_strip_.visible) {
        swatch_strip_.layout = {};
        return;
    }
    auto const &s = controller_.State();
    std::vector<core::RectPx> const monitor_client_rects =
        core::Monitor_rects_in_client(s.cached_monitors, Desktop_origin_px());

    core::SwatchStripBuildParams params{};
    params.is_highlighter = swatch_strip_.is_highlighter;
    params.annotation_colors = config_ != nullptr
                                   ? config_->annotation_colors
                                   : core::kDefaultAnnotationColorPalette;
    params.custom_color = config_ != nullptr ? config_->custom_annotation_color
                                             : core::kDefaultCustomAnnotationColor;
    params.highlighter_colors = config_ != nullptr
                                    ? config_->highlighter_colors
                                    : core::kDefaultHighlighterColorPalette;
    params.available_monitors = monitor_client_rects;
    params.anchor_cursor = swatch_strip_.anchor_cursor;

    if (swatch_strip_.target == ColorEditTarget::ToolDefault) {
        if (swatch_strip_.is_highlighter) {
            params.active_color = controller_.Highlighter_color();
            params.active_preset_index = static_cast<size_t>(
                config_ != nullptr ? core::Clamp_highlighter_color_index(
                                         config_->current_highlighter_color_index)
                                   : core::kDefaultHighlighterColorIndex);
        } else {
            params.active_color = controller_.Annotation_color();
            if (config_ != nullptr && config_->current_annotation_color_is_custom) {
                params.active_is_custom = true;
            } else {
                params.active_preset_index = static_cast<size_t>(
                    config_ != nullptr ? core::Clamp_annotation_color_index(
                                             config_->current_annotation_color_index)
                                       : core::kDefaultAnnotationColorIndex);
            }
        }
    } else {
        params.active_color = Resolve_target_committed_color(
            swatch_strip_.target, swatch_strip_.is_highlighter);
    }

    if (swatch_strip_.anchored_to_pill && property_pill_layout_.visible) {
        params.anchor_pill_bounds = property_pill_layout_.bounds;
        if (core::PillControlItem const *const color_btn =
                property_pill_layout_.Find_control(core::PillControlKind::ColorSwatch);
            color_btn != nullptr) {
            params.anchor_button_bounds = color_btn->bounds;
        }
        params.prefer_above_anchor =
            property_pill_layout_.placement == core::PillPlacementMode::FloatingAbove ||
            property_pill_layout_.placement == core::PillPlacementMode::DockedBottom;
    }

    swatch_strip_.layout = core::Compute_swatch_strip_layout(params);
}

std::optional<size_t> OverlayWindow::Effective_swatch_strip_hover() const noexcept {
    if (swatch_strip_.nav_hovered_item.has_value()) {
        return swatch_strip_.nav_hovered_item;
    }
    return swatch_strip_.mouse_hovered_item;
}

bool OverlayWindow::Update_swatch_strip_hover(core::PointPx cursor) {
    if (!swatch_strip_.visible) {
        return false;
    }
    std::optional<size_t> const hit = swatch_strip_.layout.Hit_test(cursor);
    bool changed = hit != swatch_strip_.mouse_hovered_item;
    swatch_strip_.mouse_hovered_item = hit;
    if (hit.has_value() && swatch_strip_.nav_hovered_item.has_value()) {
        swatch_strip_.nav_hovered_item = std::nullopt;
        changed = true;
    }
    if (changed) {
        if (std::optional<size_t> const eff = Effective_swatch_strip_hover();
            eff.has_value() && *eff < swatch_strip_.layout.items.size()) {
            core::SwatchStripItem const &item = swatch_strip_.layout.items[*eff];
            if (item.kind == core::SwatchStripItemKind::PresetColor ||
                item.kind == core::SwatchStripItemKind::CustomColor) {
                Apply_live_color_preview(item.color, swatch_strip_.target);
            } else {
                Revert_live_style_preview();
            }
        } else {
            Revert_live_style_preview();
        }
    }
    return changed;
}

void OverlayWindow::Navigate_swatch_strip_by(int steps) {
    if (!swatch_strip_.visible || steps == 0 || swatch_strip_.layout.items.empty()) {
        return;
    }
    std::optional<size_t> current = Effective_swatch_strip_hover();
    if (!current.has_value()) {
        for (size_t i = 0; i < swatch_strip_.layout.items.size(); ++i) {
            if (swatch_strip_.layout.items[i].selected) {
                current = i;
                break;
            }
        }
    }
    swatch_strip_.nav_hovered_item =
        core::Navigate_swatch_strip(swatch_strip_.layout.items.size(), current, steps);
    if (swatch_strip_.nav_hovered_item.has_value()) {
        core::SwatchStripItem const &item =
            swatch_strip_.layout.items[*swatch_strip_.nav_hovered_item];
        if (item.kind == core::SwatchStripItemKind::PresetColor ||
            item.kind == core::SwatchStripItemKind::CustomColor) {
            Apply_live_color_preview(item.color, swatch_strip_.target);
        } else {
            Revert_live_style_preview();
        }
    }
    Request_repaint();
}

void OverlayWindow::Activate_swatch_strip_item(size_t index) {
    if (!swatch_strip_.visible || index >= swatch_strip_.layout.items.size()) {
        return;
    }
    core::SwatchStripItem const item = swatch_strip_.layout.items[index];
    ColorEditTarget const target = swatch_strip_.target;
    bool const is_highlighter = swatch_strip_.is_highlighter;

    COLORREF const initial_picker_color =
        (target == ColorEditTarget::ToolDefault)
            ? (config_ != nullptr ? config_->custom_annotation_color
                                  : core::kDefaultCustomAnnotationColor)
            : Resolve_target_committed_color(target, is_highlighter);

    Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/false);

    switch (item.kind) {
    case core::SwatchStripItemKind::PresetColor:
        Commit_color_for_target(item.color, target, is_highlighter, item.slot_index,
                                /*is_custom_slot=*/false);
        break;
    case core::SwatchStripItemKind::CustomColor:
        Commit_color_for_target(item.color, target, is_highlighter, std::nullopt,
                                /*is_custom_slot=*/true);
        break;
    case core::SwatchStripItemKind::ColorPicker:
        Show_color_picker_at_cursor(target, initial_picker_color);
        break;
    case core::SwatchStripItemKind::Eyedropper:
        Start_eyedropper(EyedropperOrigin::FromSwatchStrip, target);
        break;
    }
}

void OverlayWindow::Commit_color_for_target(COLORREF color, ColorEditTarget target,
                                            bool is_highlighter,
                                            std::optional<size_t> preset_index,
                                            bool is_custom_slot) {
    switch (target) {
    case ColorEditTarget::ToolDefault:
        if (is_highlighter) {
            if (controller_.Set_highlighter_color(color) && config_ != nullptr &&
                preset_index.has_value()) {
                config_->current_highlighter_color_index =
                    static_cast<int32_t>(*preset_index);
                config_->Normalize();
                Save_config_now();
            }
        } else {
            (void)controller_.Set_brush_annotation_color(color);
            if (config_ != nullptr) {
                if (is_custom_slot) {
                    config_->custom_annotation_color = color;
                    config_->current_annotation_color_is_custom = true;
                } else if (preset_index.has_value()) {
                    config_->current_annotation_color_index =
                        static_cast<int32_t>(*preset_index);
                    config_->current_annotation_color_is_custom = false;
                }
                config_->Normalize();
                Save_config_now();
            }
        }
        Refresh_property_pill_layout();
        Request_repaint();
        break;
    case ColorEditTarget::SelectedAnnotation: {
        core::OverlayAction const action =
            controller_.Set_selected_annotation_color(color);
        Apply_action(action, /*rebuild_toolbar=*/false);
        Refresh_property_pill_layout();
        break;
    }
    case ColorEditTarget::LiveTextNewDraft:
        if (controller_.Set_active_text_draft_color(color) && config_ != nullptr) {
            if (is_custom_slot) {
                config_->custom_annotation_color = color;
                config_->current_annotation_color_is_custom = true;
            } else if (preset_index.has_value()) {
                config_->current_annotation_color_index =
                    static_cast<int32_t>(*preset_index);
                config_->current_annotation_color_is_custom = false;
            }
            config_->Normalize();
            Save_config_now();
        }
        Reset_caret_blink();
        Refresh_property_pill_layout();
        Request_repaint();
        break;
    case ColorEditTarget::LiveTextReEdit:
        (void)controller_.Set_active_text_draft_color(color);
        Reset_caret_blink();
        Refresh_property_pill_layout();
        Request_repaint();
        break;
    }
}

void OverlayWindow::Toggle_font_dropdown_from_pill() {
    if (font_dropdown_.model.Is_open()) {
        Dismiss_font_dropdown(/*revert_preview=*/true, /*repaint=*/true);
        return;
    }
    ColorEditTarget target = ColorEditTarget::ToolDefault;
    bool is_bubble = false;
    std::wstring active_family;
    std::optional<core::TextAnnotationBaseStyle> live_text_baseline = std::nullopt;

    if (core::TextEditController *const text_edit = controller_.Active_text_edit();
        text_edit != nullptr) {
        target = controller_.Editing_annotation_id().has_value()
                     ? ColorEditTarget::LiveTextReEdit
                     : ColorEditTarget::LiveTextNewDraft;
        core::TextAnnotationBaseStyle const base = text_edit->Base_style();
        active_family =
            Resolve_effective_font_family(base.font_choice, base.font_family);
        live_text_baseline = base;
    } else if (controller_.Can_edit_selected_annotation()) {
        core::Annotation const *const selected = controller_.Selected_annotation();
        if (selected == nullptr) {
            return;
        }
        auto const *const text = std::get_if<core::TextAnnotation>(&selected->data);
        if (text == nullptr) {
            return;
        }
        target = ColorEditTarget::SelectedAnnotation;
        active_family = Resolve_effective_font_family(text->base_style.font_choice,
                                                      text->base_style.font_family);
    } else if (controller_.Active_annotation_tool() == core::AnnotationToolId::Text) {
        target = ColorEditTarget::ToolDefault;
        is_bubble = false;
        active_family = Resolve_effective_font_family(
            controller_.Text_current_font(), controller_.Text_current_font_family());
    } else if (controller_.Active_annotation_tool() == core::AnnotationToolId::Bubble) {
        target = ColorEditTarget::ToolDefault;
        is_bubble = true;
        active_family =
            Resolve_effective_font_family(controller_.Bubble_current_font(),
                                          controller_.Bubble_current_font_family());
    } else {
        return;
    }

    Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/false);
    Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/false);
    Cancel_style_coalesce_break();
    font_dropdown_.target = target;
    font_dropdown_.is_bubble_creation = is_bubble;
    font_dropdown_.live_text_before_preview = live_text_baseline;
    font_dropdown_.scroll_delta_remainder = 0;
    font_dropdown_.model.Open(active_family);
    Refresh_property_pill_layout();
    Refresh_font_dropdown_layout();
    last_hover_handle_ = std::nullopt;
    hovered_line_arrow_cap_ = std::nullopt;
    (void)Clear_toolbar_hover_states();
    Refresh_cursor();
    Request_repaint();
}

void OverlayWindow::Dismiss_font_dropdown(bool revert_preview, bool repaint) {
    if (!font_dropdown_.model.Is_open()) {
        return;
    }
    if (revert_preview) {
        Revert_live_style_preview();
    } else {
        Clear_style_preview_patch(/*invalidate_cache=*/false);
    }
    font_dropdown_.model.Close();
    font_dropdown_.layout = {};
    font_dropdown_.live_text_before_preview.reset();
    font_dropdown_.scroll_delta_remainder = 0;
    Refresh_property_pill_layout();
    if (primary_hwnd_ != nullptr) {
        Refresh_cursor();
    }
    if (repaint) {
        Request_repaint();
    }
}

void OverlayWindow::Refresh_font_dropdown_layout() {
    if (!font_dropdown_.model.Is_open() || !property_pill_layout_.visible) {
        font_dropdown_.layout = {};
        return;
    }
    core::PillControlItem const *const combo =
        property_pill_layout_.Find_control(core::PillControlKind::FontCombo);
    if (combo == nullptr) {
        font_dropdown_.layout = {};
        return;
    }
    auto const &s = controller_.State();
    std::vector<core::RectPx> const monitor_client_rects =
        core::Monitor_rects_in_client(s.cached_monitors, Desktop_origin_px());

    core::FontDropdownBuildParams params{};
    params.model = &font_dropdown_.model;
    params.combo_button_bounds = combo->bounds;
    params.pill_bounds = property_pill_layout_.bounds;
    params.pill_placement = property_pill_layout_.placement;
    params.available_monitors = monitor_client_rects;
    font_dropdown_.layout = core::Compute_font_dropdown_layout(params);
}

bool OverlayWindow::Update_font_dropdown_hover(core::PointPx cursor) {
    if (!font_dropdown_.model.Is_open() || !font_dropdown_.layout.visible) {
        return false;
    }
    std::optional<size_t> const row_entry = font_dropdown_.layout.Hit_test_row(cursor);
    if (!row_entry.has_value()) {
        return false;
    }
    if (!font_dropdown_.model.Set_highlighted_index(row_entry)) {
        return false;
    }
    Refresh_font_dropdown_layout();
    if (core::FontDropdownEntry const *const entry =
            font_dropdown_.model.Highlighted_entry();
        entry != nullptr) {
        Apply_live_font_preview(entry->family, font_dropdown_.target);
    }
    return true;
}

void OverlayWindow::Commit_font_dropdown_entry(core::FontDropdownEntry chosen) {
    ColorEditTarget const target = font_dropdown_.target;
    bool const is_bubble = font_dropdown_.is_bubble_creation;

    Dismiss_font_dropdown(/*revert_preview=*/true, /*repaint=*/false);

    switch (target) {
    case ColorEditTarget::ToolDefault:
        if (is_bubble) {
            if (chosen.preset_choice.has_value()) {
                (void)controller_.Set_bubble_current_font(*chosen.preset_choice);
                (void)controller_.Set_bubble_current_font_family(L"");
                if (config_ != nullptr) {
                    config_->bubble_current_font = *chosen.preset_choice;
                    config_->bubble_font_family.clear();
                    config_->Normalize();
                    Save_config_now();
                }
            } else {
                (void)controller_.Set_bubble_current_font_family(chosen.family);
                if (config_ != nullptr) {
                    config_->bubble_font_family = chosen.family;
                    config_->Normalize();
                    Save_config_now();
                }
            }
        } else {
            if (chosen.preset_choice.has_value()) {
                (void)controller_.Set_text_current_font(*chosen.preset_choice);
                (void)controller_.Set_text_current_font_family(L"");
                if (config_ != nullptr) {
                    config_->text_current_font = *chosen.preset_choice;
                    config_->text_font_family.clear();
                    config_->Normalize();
                    Save_config_now();
                }
            } else {
                (void)controller_.Set_text_current_font_family(chosen.family);
                if (config_ != nullptr) {
                    config_->text_font_family = chosen.family;
                    config_->Normalize();
                    Save_config_now();
                }
            }
        }
        Refresh_property_pill_layout();
        Request_repaint();
        break;
    case ColorEditTarget::SelectedAnnotation: {
        core::OverlayAction const action =
            chosen.preset_choice.has_value()
                ? controller_.Set_selected_text_font(*chosen.preset_choice)
                : controller_.Set_selected_text_font_family(chosen.family);
        Apply_action(action, /*rebuild_toolbar=*/false);
        Refresh_property_pill_layout();
        break;
    }
    case ColorEditTarget::LiveTextNewDraft:
        if (chosen.preset_choice.has_value()) {
            if (controller_.Set_active_text_draft_font(*chosen.preset_choice) &&
                config_ != nullptr) {
                config_->text_current_font = *chosen.preset_choice;
                config_->text_font_family.clear();
                config_->Normalize();
                Save_config_now();
            }
        } else if (controller_.Set_active_text_draft_font_family(chosen.family) &&
                   config_ != nullptr) {
            config_->text_font_family = chosen.family;
            config_->Normalize();
            Save_config_now();
        }
        Reset_caret_blink();
        Refresh_property_pill_layout();
        Request_repaint();
        break;
    case ColorEditTarget::LiveTextReEdit:
        if (chosen.preset_choice.has_value()) {
            (void)controller_.Set_active_text_draft_font(*chosen.preset_choice);
        } else {
            (void)controller_.Set_active_text_draft_font_family(chosen.family);
        }
        Reset_caret_blink();
        Refresh_property_pill_layout();
        Request_repaint();
        break;
    }
}

bool OverlayWindow::Update_property_pill_hover(core::PointPx cursor) {
    if (!property_pill_layout_.visible || selection_wheel_.visible ||
        swatch_strip_.visible || font_dropdown_.model.Is_open()) {
        bool const had_hover = property_pill_hovered_item_.has_value();
        property_pill_hovered_item_ = std::nullopt;
        return had_hover;
    }
    std::optional<size_t> const hit = property_pill_layout_.Hit_test(cursor);
    if (hit == property_pill_hovered_item_) {
        return false;
    }
    property_pill_hovered_item_ = hit;
    return true;
}

bool OverlayWindow::Activate_property_pill_item(size_t index) {
    if (!property_pill_layout_.visible || index >= property_pill_layout_.items.size()) {
        return false;
    }
    core::PillControlItem const item = property_pill_layout_.items[index];
    switch (item.kind) {
    case core::PillControlKind::ColorSwatch:
        Toggle_swatch_strip_from_pill();
        return true;
    case core::PillControlKind::FontCombo:
        Toggle_font_dropdown_from_pill();
        return true;
    case core::PillControlKind::SizeDecrement:
        (void)Handle_tool_size_delta(-1);
        return true;
    case core::PillControlKind::SizeIncrement:
        (void)Handle_tool_size_delta(1);
        return true;
    case core::PillControlKind::SizeValue:
        return true;
    case core::PillControlKind::LineArrowNone:
        Apply_action(
            controller_.Set_selected_line_arrow_mode(core::LineArrowMode::None),
            /*rebuild_toolbar=*/false);
        Refresh_property_pill_layout();
        return true;
    case core::PillControlKind::LineArrowEnd:
        Apply_action(controller_.Set_selected_line_arrow_mode(core::LineArrowMode::End),
                     /*rebuild_toolbar=*/false);
        Refresh_property_pill_layout();
        return true;
    case core::PillControlKind::LineArrowStart:
        Apply_action(
            controller_.Set_selected_line_arrow_mode(core::LineArrowMode::Start),
            /*rebuild_toolbar=*/false);
        Refresh_property_pill_layout();
        return true;
    case core::PillControlKind::LineArrowBoth:
        Apply_action(
            controller_.Set_selected_line_arrow_mode(core::LineArrowMode::Both),
            /*rebuild_toolbar=*/false);
        Refresh_property_pill_layout();
        return true;
    case core::PillControlKind::ShapeOutlined:
    case core::PillControlKind::ShapeFilled: {
        bool const filled = item.kind == core::PillControlKind::ShapeFilled;
        Apply_action(controller_.Set_selected_shape_filled(filled),
                     /*rebuild_toolbar=*/false);
        Refresh_property_pill_layout();
        return true;
    }
    case core::PillControlKind::HighlighterOpacity:
        if (property_pill_layout_.is_selection_edit) {
            Apply_action(
                controller_.Set_selected_highlighter_opacity_percent(item.value),
                /*rebuild_toolbar=*/false);
            Refresh_property_pill_layout();
        } else {
            if (controller_.Set_highlighter_opacity_percent(item.value) &&
                config_ != nullptr) {
                config_->highlighter_opacity_percent = item.value;
                config_->Normalize();
                Save_config_now();
            }
            Refresh_property_pill_layout();
            Request_repaint();
        }
        return true;
    case core::PillControlKind::ObfuscateBlur:
    case core::PillControlKind::ObfuscatePixelate: {
        bool const blur = item.kind == core::PillControlKind::ObfuscateBlur;
        if (property_pill_layout_.is_selection_edit) {
            Apply_action(controller_.Set_selected_obfuscate_blur_mode(blur),
                         /*rebuild_toolbar=*/false);
            Refresh_property_pill_layout();
        } else {
            int32_t const current_step =
                controller_.Tool_size_step(core::AnnotationToolId::Obfuscate);
            int32_t const next_step =
                blur ? core::kObfuscateMinBlockSize
                     : (current_step <= core::kObfuscateMinBlockSize
                            ? core::kObfuscateDefaultBlockSize
                            : current_step);
            if (next_step != current_step) {
                controller_.Set_tool_size_step(core::AnnotationToolId::Obfuscate,
                                               next_step);
                if (config_ != nullptr) {
                    config_->obfuscate_block_size = next_step;
                    config_->Normalize();
                    Save_config_now();
                }
                Refresh_property_pill_layout();
                Request_repaint();
            }
        }
        return true;
    }
    case core::PillControlKind::TextBold:
        if (controller_.Toggle_active_text_draft_style(core::TextStyleToggle::Bold)) {
            Reset_caret_blink();
            Refresh_property_pill_layout();
            Request_repaint();
        }
        return true;
    case core::PillControlKind::TextItalic:
        if (controller_.Toggle_active_text_draft_style(core::TextStyleToggle::Italic)) {
            Reset_caret_blink();
            Refresh_property_pill_layout();
            Request_repaint();
        }
        return true;
    case core::PillControlKind::TextUnderline:
        if (controller_.Toggle_active_text_draft_style(
                core::TextStyleToggle::Underline)) {
            Reset_caret_blink();
            Refresh_property_pill_layout();
            Request_repaint();
        }
        return true;
    case core::PillControlKind::TextStrikethrough:
        if (controller_.Toggle_active_text_draft_style(
                core::TextStyleToggle::Strikethrough)) {
            Reset_caret_blink();
            Refresh_property_pill_layout();
            Request_repaint();
        }
        return true;
    }
    return false;
}

bool OverlayWindow::Clear_toolbar_hover_states() {
    bool changed = false;
    for (auto const &entry : toolbar_buttons_) {
        if (entry.button != nullptr && entry.button->Is_hovered()) {
            entry.button->On_mouse_leave();
            changed = true;
        }
    }
    return changed;
}

bool OverlayWindow::Update_toolbar_hover_states(core::PointPx cursor) {
    if (!controller_.Can_interact_with_annotation_toolbar() ||
        toolbar_buttons_.empty()) {
        return Clear_toolbar_hover_states();
    }

    bool changed = false;
    for (auto const &entry : toolbar_buttons_) {
        if (entry.button == nullptr) {
            continue;
        }
        bool const was_hovered = entry.button->Is_hovered();
        bool const is_hovered = entry.button->Hit_test(cursor);
        if (was_hovered == is_hovered) {
            continue;
        }
        if (is_hovered) {
            entry.button->On_mouse_enter();
        } else {
            entry.button->On_mouse_leave();
        }
        changed = true;
    }
    return changed;
}

bool OverlayWindow::Should_show_brush_cursor_preview() const {
    if (selection_wheel_.visible || swatch_strip_.visible ||
        font_dropdown_.model.Is_open() || property_pill_hovered_item_.has_value() ||
        hovered_line_arrow_cap_.has_value() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active()) {
        return false;
    }
    auto const &s = controller_.State();
    auto const tool = controller_.Active_annotation_tool();
    return (tool == core::AnnotationToolId::Freehand ||
            tool == core::AnnotationToolId::Bubble) &&
           !s.final_selection.Is_empty() && !s.dragging && !s.handle_dragging &&
           !s.move_dragging && !s.modifier_preview && !last_hover_handle_.has_value() &&
           !controller_.Has_active_annotation_gesture();
}

bool OverlayWindow::Should_show_square_cursor_preview() const {
    if (selection_wheel_.visible || swatch_strip_.visible ||
        font_dropdown_.model.Is_open() || property_pill_hovered_item_.has_value() ||
        hovered_line_arrow_cap_.has_value() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active()) {
        return false;
    }
    auto const &s = controller_.State();
    std::optional<core::AnnotationToolId> const active_tool =
        controller_.Active_annotation_tool();
    return active_tool.has_value() &&
           (*active_tool == core::AnnotationToolId::Highlighter ||
            *active_tool == core::AnnotationToolId::Line ||
            *active_tool == core::AnnotationToolId::Rectangle ||
            *active_tool == core::AnnotationToolId::Ellipse ||
            *active_tool == core::AnnotationToolId::Obfuscate) &&
           !s.final_selection.Is_empty() && !s.dragging && !s.handle_dragging &&
           !s.move_dragging && !s.modifier_preview && !last_hover_handle_.has_value() &&
           !controller_.Has_active_annotation_gesture();
}

bool OverlayWindow::Should_show_text_cursor_preview() const {
    if (selection_wheel_.visible || swatch_strip_.visible ||
        font_dropdown_.model.Is_open() || property_pill_hovered_item_.has_value() ||
        hovered_line_arrow_cap_.has_value() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active()) {
        return false;
    }
    auto const &s = controller_.State();
    return controller_.Active_annotation_tool() == core::AnnotationToolId::Text &&
           !s.final_selection.Is_empty() && !s.dragging && !s.handle_dragging &&
           !s.move_dragging && !s.modifier_preview && !last_hover_handle_.has_value() &&
           !controller_.Has_active_annotation_gesture();
}

bool OverlayWindow::Should_force_obfuscate_repaint() const {
    core::Annotation const *const draft =
        controller_.Active_annotation_tool() == core::AnnotationToolId::Obfuscate
            ? controller_.Draft_annotation()
            : nullptr;
    return (draft != nullptr &&
            std::holds_alternative<core::ObfuscateAnnotation>(draft->data)) ||
           !controller_.Active_obfuscate_preview_indices().empty();
}

bool OverlayWindow::Is_selection_stable_for_help() const {
    auto const &s = controller_.State();
    return !s.final_selection.Is_empty() && !s.dragging && !s.handle_dragging &&
           !s.move_dragging && !s.modifier_preview &&
           !controller_.Has_active_annotation_gesture() &&
           !controller_.Is_manipulating();
}

std::wstring_view OverlayWindow::Hovered_toolbar_tooltip_text() const noexcept {
    if (selection_wheel_.visible || swatch_strip_.visible ||
        font_dropdown_.model.Is_open() || obfuscate_warning_dialog_.Is_visible() ||
        color_picker_dialog_.Is_visible() || Is_eyedropper_active() ||
        hotkey_help_overlay_.Is_visible()) {
        return {};
    }
    if (!controller_.Can_interact_with_annotation_toolbar()) {
        return {};
    }
    for (auto const &entry : toolbar_buttons_) {
        if (entry.button && entry.button->Is_hovered()) {
            return entry.tooltip;
        }
    }
    return {};
}

std::optional<core::RectPx> OverlayWindow::Hovered_toolbar_button_bounds() const {
    if (selection_wheel_.visible || swatch_strip_.visible ||
        font_dropdown_.model.Is_open() || obfuscate_warning_dialog_.Is_visible() ||
        color_picker_dialog_.Is_visible() || Is_eyedropper_active() ||
        hotkey_help_overlay_.Is_visible()) {
        return std::nullopt;
    }
    if (!controller_.Can_interact_with_annotation_toolbar()) {
        return std::nullopt;
    }
    for (auto const &entry : toolbar_buttons_) {
        if (entry.button && entry.button->Is_hovered()) {
            return entry.button->Bounds();
        }
    }
    return std::nullopt;
}

LRESULT CALLBACK OverlayWindow::Static_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam,
                                                LPARAM lparam) {
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW const *create = reinterpret_cast<CREATESTRUCTW const *>(lparam);
        OverlayWindow *self = reinterpret_cast<OverlayWindow *>(create->lpCreateParams);
        if (!self) {
            return FALSE;
        }
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return TRUE;
    }

    OverlayWindow *self =
        reinterpret_cast<OverlayWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    LRESULT const result = self->Wnd_proc(hwnd, msg, wparam, lparam);
    if (msg == WM_NCDESTROY) {
        for (OverlaySurface &surface : self->surfaces_) {
            if (surface.hwnd == hwnd) {
                surface.hwnd = nullptr;
            }
        }
        if (self->primary_hwnd_ == hwnd) {
            self->primary_hwnd_ = nullptr;
        }
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    }
    return result;
}

bool OverlayWindow::Sync_obfuscates_to_source() {
    if (obfuscate_source_provider_ == nullptr) {
        return true;
    }
    uint64_t const generation = obfuscate_source_provider_->Source_generation();
    if (generation == obfuscate_source_generation_) {
        return true;
    }
    obfuscate_source_generation_ = generation;
    obfuscate_patch_cache_.Clear();
    // Without obfuscates there is nothing to rebuild (a Ctrl-hover preview switching
    // windows changes the generation with no selection and no annotations).
    if (std::ranges::none_of(controller_.Annotations(), [](core::Annotation const &a) {
            return std::holds_alternative<core::ObfuscateAnnotation>(a.data);
        })) {
        return true;
    }
    if (!controller_.Recompute_obfuscates()) {
        Post_fail_close(L"an obfuscation could not be rebuilt.");
        return false;
    }
    if (d2d_resources_ != nullptr) {
        d2d_resources_->Invalidate_annotations();
    }
    return true;
}

void OverlayWindow::Apply_action(core::OverlayAction action, bool rebuild_toolbar) {
    GREENFLAME_PROFILE_FUNCTION();

    // A selection change may have switched the obfuscates' source (a window
    // selection becoming a region): rebuild them before anything shows or saves.
    if (action != core::OverlayAction::FailClose && !Sync_obfuscates_to_source()) {
        return;
    }

    if (rebuild_toolbar && action != core::OverlayAction::None) {
        Rebuild_toolbar_buttons();
    }
    Update_selected_annotation_marquee_timer();
    Refresh_property_pill_layout();
    if (selection_wheel_.visible) {
        ColorEditTarget target = ColorEditTarget::ToolDefault;
        bool is_highlighter = false;
        if (!Can_open_color_ui(target, is_highlighter) ||
            target != selection_wheel_.target ||
            is_highlighter != selection_wheel_.is_highlighter) {
            Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/false);
        }
    }
    if (swatch_strip_.visible) {
        ColorEditTarget target = ColorEditTarget::ToolDefault;
        bool is_highlighter = false;
        if (!Can_open_color_ui(target, is_highlighter) ||
            target != swatch_strip_.target ||
            is_highlighter != swatch_strip_.is_highlighter) {
            Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/false);
        }
    }
    if (font_dropdown_.model.Is_open() &&
        property_pill_layout_.Find_control(core::PillControlKind::FontCombo) ==
            nullptr) {
        Dismiss_font_dropdown(/*revert_preview=*/true, /*repaint=*/false);
    }
    if (hovered_line_arrow_cap_.has_value() &&
        !Hit_test_selected_line_arrow_cap(Cursor_client_px()).has_value()) {
        hovered_line_arrow_cap_ = std::nullopt;
    }
    switch (action) {
    case core::OverlayAction::Repaint:
        Request_repaint();
        break;
    case core::OverlayAction::InvalidateFrozenCache:
        if (d2d_resources_) {
            d2d_resources_->Apply_overlay_action(action);
        }
        Request_repaint();
        break;
    case core::OverlayAction::Close:
        Destroy();
        break;
    case core::OverlayAction::SaveDirect:
        Save_directly_and_close(false);
        break;
    case core::OverlayAction::SaveDirectAndCopyFile:
        Save_directly_and_close(true);
        break;
    case core::OverlayAction::SaveAs:
        Save_as_and_close(false);
        break;
    case core::OverlayAction::SaveAsAndCopyFile:
        Save_as_and_close(true);
        break;
    case core::OverlayAction::CopyToClipboard:
        Copy_to_clipboard_and_close();
        break;
    case core::OverlayAction::PinToDesktop:
        Pin_to_desktop_and_close();
        break;
    case core::OverlayAction::FailClose:
        Post_fail_close(L"an obfuscation could not be rebuilt.");
        break;
    case core::OverlayAction::None:
        break;
    }
}

LRESULT OverlayWindow::On_key_down(HWND hwnd, WPARAM wparam, LPARAM lparam) {
    bool const ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool const shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    bool const alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    bool const is_repeat = (lparam & (static_cast<LPARAM>(1) << 30)) != 0;
    bool const eff_ctrl = ctrl || (wparam == VK_CONTROL);
    bool const eff_shift = shift || (wparam == VK_SHIFT);
    bool const eff_alt = alt || (wparam == VK_MENU);
    bool const had_text_edit = controller_.Has_active_text_edit();

#if defined(DEBUG) || defined(GREENFLAME_LOG)
    // Debug hooks for the close paths: Ctrl+Shift+Alt+F10 fails the next obfuscate
    // preview build (mid-edit), F11 reports a lost device on the next paint, F12 a
    // streak of frame-wait timeouts.
    if (ctrl && shift && alt &&
        (wparam == VK_F10 || wparam == VK_F11 || wparam == VK_F12)) {
        if (wparam == VK_F10) {
            debug_force_patch_failure_ = true;
        } else if (wparam == VK_F11) {
            debug_force_device_lost_ = true;
        } else {
            debug_force_wait_timeouts_ = kFrameWaitTimeoutStreak;
        }
        Request_repaint();
        return 0;
    }
#endif

    if (wparam == VK_ESCAPE) {
        pending_high_surrogate_ = L'\0';
        if (obfuscate_warning_dialog_.Is_visible()) {
            Reject_obfuscate_warning();
            return 0;
        }
        if (Is_eyedropper_active()) {
            Cancel_eyedropper(false);
            return 0;
        }
        if (color_picker_dialog_.Is_visible()) {
            Hide_color_picker(false);
            return 0;
        }
        if (font_dropdown_.model.Is_open()) {
            Dismiss_font_dropdown(/*revert_preview=*/true, /*repaint=*/true);
            return 0;
        }
        if (selection_wheel_.visible) {
            Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/true);
            return 0;
        }
        if (swatch_strip_.visible) {
            Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/true);
            return 0;
        }
        if (hotkey_help_overlay_.Is_visible()) {
            Hide_help_overlay(false);
            return 0;
        }
        core::OverlayAction const action = controller_.On_cancel();
        Apply_action(action);
        Cancel_highlighter_straighten_pending();
        if (!Is_open()) {
            return 0;
        }
        if (!controller_.Has_active_text_edit()) {
            Stop_caret_blink();
        }
        (void)Refresh_hover_handle();
        Refresh_cursor();
        return 0;
    }
    if (Is_eyedropper_active()) {
        return 0;
    }
    if (color_picker_dialog_.Is_visible()) {
        bool const pure_ctrl = eff_ctrl && !eff_alt;
        if (pure_ctrl && wparam == 'A') {
            if (color_picker_dialog_.On_key(core::ColorPickerKey::SelectAll) ==
                core::ColorPickerAction::Repaint) {
                Request_repaint();
            }
            return 0;
        }
        if (pure_ctrl && wparam == 'C') {
            Write_clipboard_text(color_picker_dialog_.Selected_or_full_copy_text());
            return 0;
        }
        if (pure_ctrl && wparam == 'V') {
            std::wstring clipboard_text;
            if (Read_clipboard_text(clipboard_text) &&
                color_picker_dialog_.On_paste(clipboard_text)) {
                Request_repaint();
            }
            return 0;
        }
        if (wparam == VK_RETURN && !is_repeat) {
            if (color_picker_dialog_.On_key(core::ColorPickerKey::Enter) ==
                core::ColorPickerAction::Apply) {
                Apply_custom_color(color_picker_dialog_.Current_color(),
                                   color_picker_target_);
                Hide_color_picker(false);
            }
            return 0;
        }
        std::optional<core::ColorPickerKey> mapped = std::nullopt;
        switch (wparam) {
        case VK_TAB:
            if (!eff_ctrl && !eff_alt) {
                mapped = core::ColorPickerKey::Tab;
            }
            break;
        case VK_BACK:
            mapped = core::ColorPickerKey::Backspace;
            break;
        case VK_DELETE:
            mapped = core::ColorPickerKey::Delete;
            break;
        case VK_LEFT:
            mapped = core::ColorPickerKey::Left;
            break;
        case VK_RIGHT:
            mapped = core::ColorPickerKey::Right;
            break;
        case VK_UP:
            mapped = core::ColorPickerKey::Up;
            break;
        case VK_DOWN:
            mapped = core::ColorPickerKey::Down;
            break;
        case VK_HOME:
            mapped = core::ColorPickerKey::Home;
            break;
        case VK_END:
            mapped = core::ColorPickerKey::End;
            break;
        default:
            break;
        }
        if (mapped.has_value() && color_picker_dialog_.On_key(*mapped, eff_shift) ==
                                      core::ColorPickerAction::Repaint) {
            Request_repaint();
        }
        return 0;
    }
    if (font_dropdown_.model.Is_open()) {
        pending_high_surrogate_ = L'\0';
        if (wparam == VK_RETURN && !is_repeat) {
            if (core::FontDropdownEntry const *const entry =
                    font_dropdown_.model.Highlighted_entry();
                entry != nullptr) {
                Commit_font_dropdown_entry(*entry);
            } else {
                Dismiss_font_dropdown(/*revert_preview=*/true, /*repaint=*/true);
            }
            return 0;
        }
        auto const sync_dropdown_highlight = [&]() {
            Refresh_property_pill_layout();
            Refresh_font_dropdown_layout();
            if (core::FontDropdownEntry const *const entry =
                    font_dropdown_.model.Highlighted_entry();
                entry != nullptr) {
                Apply_live_font_preview(entry->family, font_dropdown_.target);
            } else {
                Revert_live_style_preview();
            }
            Request_repaint();
        };
        if (wparam == VK_UP) {
            if (font_dropdown_.model.Move_highlight(-1)) {
                sync_dropdown_highlight();
            }
            return 0;
        }
        if (wparam == VK_DOWN) {
            if (font_dropdown_.model.Move_highlight(1)) {
                sync_dropdown_highlight();
            }
            return 0;
        }
        if (wparam == VK_PRIOR) {
            if (font_dropdown_.model.Move_highlight(
                    -static_cast<int>(core::kFontDropdownMaxVisibleRows))) {
                sync_dropdown_highlight();
            }
            return 0;
        }
        if (wparam == VK_NEXT) {
            if (font_dropdown_.model.Move_highlight(
                    static_cast<int>(core::kFontDropdownMaxVisibleRows))) {
                sync_dropdown_highlight();
            }
            return 0;
        }
        if (wparam == VK_HOME) {
            if (!font_dropdown_.model.Filtered_entries().empty() &&
                font_dropdown_.model.Set_highlighted_index(0u)) {
                sync_dropdown_highlight();
            }
            return 0;
        }
        if (wparam == VK_END) {
            size_t const count = font_dropdown_.model.Filtered_entries().size();
            if (count > 0 && font_dropdown_.model.Set_highlighted_index(count - 1)) {
                sync_dropdown_highlight();
            }
            return 0;
        }
        if (wparam == VK_BACK) {
            if (font_dropdown_.model.Backspace_filter()) {
                sync_dropdown_highlight();
            }
            return 0;
        }
        return 0;
    }
    if (selection_wheel_.visible) {
        pending_high_surrogate_ = L'\0';
        if (wparam == VK_TAB && !eff_ctrl && !eff_shift && !eff_alt && !is_repeat) {
            Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/true);
            return 0;
        }
        if (wparam == VK_RETURN && !is_repeat) {
            if (std::optional<size_t> const eff = Effective_selection_wheel_hover();
                eff.has_value()) {
                Select_selection_wheel_segment(*eff);
            } else {
                Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/true);
            }
            return 0;
        }
        if (wparam == VK_UP || wparam == VK_LEFT) {
            Navigate_selection_wheel_by(-1);
            return 0;
        }
        if (wparam == VK_DOWN || wparam == VK_RIGHT) {
            Navigate_selection_wheel_by(1);
            return 0;
        }
        return 0;
    }
    if (swatch_strip_.visible) {
        pending_high_surrogate_ = L'\0';
        if (wparam == VK_TAB && !eff_ctrl && !eff_shift && !eff_alt && !is_repeat) {
            Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/true);
            return 0;
        }
        if (wparam == VK_RETURN && !is_repeat) {
            if (std::optional<size_t> const eff = Effective_swatch_strip_hover();
                eff.has_value()) {
                Activate_swatch_strip_item(*eff);
            } else {
                Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/true);
            }
            return 0;
        }
        if (wparam == VK_LEFT || wparam == VK_UP) {
            Navigate_swatch_strip_by(-1);
            return 0;
        }
        if (wparam == VK_RIGHT || wparam == VK_DOWN) {
            Navigate_swatch_strip_by(1);
            return 0;
        }
        if (!eff_ctrl && !eff_alt && !is_repeat && wparam >= L'1' && wparam <= L'9') {
            if (std::optional<size_t> const idx =
                    core::Swatch_strip_index_for_digit_key(
                        swatch_strip_.layout, static_cast<wchar_t>(wparam));
                idx.has_value()) {
                Activate_swatch_strip_item(*idx);
                return 0;
            }
        }
        return 0;
    }
    if (obfuscate_warning_dialog_.Is_visible()) {
        return 0;
    }
    if (had_text_edit) {
        core::TextEditController *const text_edit = controller_.Active_text_edit();
        if (text_edit == nullptr) {
            pending_high_surrogate_ = L'\0';
            return 0;
        }

        // On Windows international keyboards, AltGr sets both VK_CONTROL and
        // VK_MENU. Exclude AltGr combos from Ctrl+key shortcuts so characters
        // typed with AltGr pass through to WM_CHAR.
        bool const pure_ctrl = eff_ctrl && !eff_alt;
        bool const pure_alt = eff_alt && !eff_ctrl;

        auto repaint_text_draft = [&]() {
            Reset_caret_blink();
            Refresh_cursor();
            Request_repaint();
        };

        if (wparam == VK_RETURN) {
            pending_high_surrogate_ = L'\0';
            if (pure_ctrl) {
                text_edit->On_text_input(L"\n");
                repaint_text_draft();
            } else if (controller_.Commit_active_text_edit()) {
                if (controller_.Obfuscate_rebuild_failed()) {
                    Post_fail_close(L"an obfuscation could not be rebuilt.");
                    return 0;
                }
                if (d2d_resources_) {
                    d2d_resources_->Invalidate_annotations();
                }
                Stop_caret_blink();
                (void)Refresh_hover_handle();
                Refresh_cursor();
                Request_repaint();
            }
            return 0;
        }
        if (std::optional<core::TextNavigationAction> const action =
                Text_navigation_action_for_key(wparam, pure_ctrl);
            action.has_value()) {
            pending_high_surrogate_ = L'\0';
            text_edit->On_navigation(*action, eff_shift);
            repaint_text_draft();
            return 0;
        }
        if (wparam == VK_BACK) {
            pending_high_surrogate_ = L'\0';
            text_edit->On_backspace(pure_ctrl);
            repaint_text_draft();
            return 0;
        }
        if (wparam == VK_DELETE) {
            pending_high_surrogate_ = L'\0';
            text_edit->On_delete(pure_ctrl);
            repaint_text_draft();
            return 0;
        }
        if (wparam == VK_INSERT) {
            pending_high_surrogate_ = L'\0';
            text_edit->Toggle_insert_mode();
            repaint_text_draft();
            return 0;
        }
        if (pure_ctrl && wparam == L'B') {
            pending_high_surrogate_ = L'\0';
            text_edit->Toggle_style(core::TextStyleToggle::Bold);
            repaint_text_draft();
            return 0;
        }
        if (pure_ctrl && wparam == L'I') {
            pending_high_surrogate_ = L'\0';
            text_edit->Toggle_style(core::TextStyleToggle::Italic);
            repaint_text_draft();
            return 0;
        }
        if (pure_ctrl && wparam == L'U') {
            pending_high_surrogate_ = L'\0';
            text_edit->Toggle_style(core::TextStyleToggle::Underline);
            repaint_text_draft();
            return 0;
        }
        if (pure_alt && eff_shift && wparam == L'5') {
            pending_high_surrogate_ = L'\0';
            text_edit->Toggle_style(core::TextStyleToggle::Strikethrough);
            repaint_text_draft();
            return 0;
        }
        if (pure_ctrl && wparam == L'A') {
            pending_high_surrogate_ = L'\0';
            text_edit->On_select_all();
            repaint_text_draft();
            return 0;
        }
        if (pure_ctrl && wparam == L'C') {
            pending_high_surrogate_ = L'\0';
            std::vector<core::TextRun> const selected_runs =
                text_edit->Copy_selected_runs();
            std::wstring const copied_text = text_edit->Copy_selected_text();
            if (!copied_text.empty()) {
                Write_clipboard_rich_text(copied_text, core::Encode_rtf(selected_runs),
                                          core::Encode_html_clipboard(selected_runs));
            }
            return 0;
        }
        if (pure_ctrl && wparam == L'X') {
            pending_high_surrogate_ = L'\0';
            // Capture runs before the cut removes them from the buffer.
            std::vector<core::TextRun> const cut_runs = text_edit->Copy_selected_runs();
            std::wstring const cut_text = text_edit->Cut_selected_text();
            if (!cut_text.empty()) {
                Write_clipboard_rich_text(cut_text, core::Encode_rtf(cut_runs),
                                          core::Encode_html_clipboard(cut_runs));
                repaint_text_draft();
            }
            return 0;
        }
        if (pure_ctrl && wparam == L'V') {
            pending_high_surrogate_ = L'\0';
            // Try CF_RTF first (highest fidelity: greenflame->greenflame).
            std::string rtf_bytes;
            if (Read_clipboard_rtf(rtf_bytes)) {
                std::vector<core::TextRun> runs = core::Decode_rtf(rtf_bytes);
                if (!runs.empty()) {
                    text_edit->Paste_runs(runs);
                    repaint_text_draft();
                    return 0;
                }
            }
            // Fall back to HTML Format (browser clipboard).
            std::string html_bytes;
            if (Read_clipboard_html(html_bytes)) {
                std::vector<core::TextRun> runs =
                    core::Decode_html_clipboard(html_bytes);
                if (!runs.empty()) {
                    text_edit->Paste_runs(runs);
                    repaint_text_draft();
                    return 0;
                }
            }
            // Final fallback: plain text.
            std::wstring clipboard_text;
            if (Read_clipboard_text(clipboard_text)) {
                text_edit->Paste_text(clipboard_text);
                repaint_text_draft();
            }
            return 0;
        }
        if (pure_ctrl && wparam == L'Z') {
            pending_high_surrogate_ = L'\0';
            if (eff_shift) {
                text_edit->Redo();
            } else {
                text_edit->Undo();
            }
            repaint_text_draft();
            return 0;
        }
        if (pure_ctrl) {
            if (std::optional<int32_t> const delta = Brush_width_delta_for_key(wparam);
                delta.has_value()) {
                pending_high_surrogate_ = L'\0';
                (void)Handle_tool_size_delta(*delta);
                return 0;
            }
        }
        return 0;
    }
    // Tab (bare): show color wheel at cursor.
    if (wparam == VK_TAB && !eff_ctrl && !eff_shift && !eff_alt && !is_repeat) {
        Open_selection_wheel_at_cursor(Cursor_client_px());
        return 0;
    }
    if (eff_ctrl && wparam == L'H') {
        if (!is_repeat && !controller_.Is_manipulating()) {
            if (hotkey_help_overlay_.Is_visible()) {
                Hide_help_overlay(false);
            } else {
                Show_help_overlay_at_cursor();
            }
        }
        return 0;
    }
    if (hotkey_help_overlay_.Is_visible()) {
        return 0;
    }
    if (eff_ctrl && wparam == L'P') {
        if (!is_repeat) {
            Apply_action(controller_.On_pin_requested());
        }
        return 0;
    }
    if (eff_ctrl && wparam == L'K') {
        if (!is_repeat && !controller_.Is_manipulating()) {
            Toggle_captured_cursor_visibility();
        }
        return 0;
    }
    if (eff_ctrl && wparam == L'Z') {
        Dismiss_property_popups(/*revert_preview=*/true, /*repaint=*/false);
        property_pill_anchor_.reset();
        bool const applied = eff_shift ? controller_.Redo() : controller_.Undo();
        if (!applied) {
            return 0;
        }
        if (controller_.Obfuscate_rebuild_failed()) {
            Post_fail_close(L"an obfuscation could not be rebuilt.");
            return 0;
        }
        if (d2d_resources_ && controller_.Last_history_step_changed_annotations()) {
            d2d_resources_->Invalidate_annotations();
        }
        Rebuild_toolbar_buttons();
        // An undo or redo can restore a selection: start (or stop) its marquee.
        Update_selected_annotation_marquee_timer();
        (void)Refresh_hover_handle();
        Refresh_cursor();
        Request_repaint();
        return 0;
    }
    if (eff_ctrl && wparam == L'S') {
        Dismiss_property_popups(/*revert_preview=*/true, /*repaint=*/false);
        Apply_action(controller_.On_save_requested(eff_shift, eff_alt));
        return 0;
    }
    if (eff_ctrl && wparam == L'C') {
        Dismiss_property_popups(/*revert_preview=*/true, /*repaint=*/false);
        Apply_action(controller_.On_copy_to_clipboard_requested());
        return 0;
    }
    if (eff_ctrl && !eff_alt) {
        if (std::optional<int32_t> const delta = Brush_width_delta_for_key(wparam);
            delta.has_value()) {
            (void)Handle_tool_size_delta(*delta);
            return 0;
        }
    }
    if (wparam == VK_DELETE) {
        Dismiss_property_popups(/*revert_preview=*/true, /*repaint=*/false);
        Apply_action(controller_.On_delete_selected_annotation());
        return 0;
    }
    if (!eff_ctrl && !eff_alt) {
        core::OverlayAction const action = controller_.On_annotation_tool_hotkey(
            static_cast<wchar_t>(wparam), eff_shift);
        if (action != core::OverlayAction::None) {
            Dismiss_property_popups(/*revert_preview=*/true, /*repaint=*/false);
            Sync_line_arrow_config_from_controller();
            Sync_shape_filled_config_from_controller();
            if (controller_.Active_annotation_tool() == core::AnnotationToolId::Text) {
                Ensure_spell_check_service();
            }
            Cancel_style_coalesce_break();
            Apply_action(action);
            (void)Maybe_show_obfuscate_warning();
            (void)Refresh_hover_handle();
            Refresh_cursor();
            return 0;
        }
    }
    if (wparam == VK_SHIFT || wparam == VK_CONTROL || wparam == VK_MENU) {
        bool const primary_down = (GetKeyState(VK_LBUTTON) & 0x8000) != 0;
        core::OverlayModifierState new_mods{eff_shift, eff_ctrl, eff_alt, primary_down};
        core::PointPx const cursor_client = Refresh_pointer_for_modifier_keys(new_mods);
        Refresh_pointer_visual_overlays(cursor_client);
        Refresh_cursor();
        return 0;
    }
    UINT const message_id =
        (lparam & (static_cast<LPARAM>(1) << 29)) != 0 ? WM_SYSKEYDOWN : WM_KEYDOWN;
    return DefWindowProcW(hwnd, message_id, wparam, lparam);
}

LRESULT OverlayWindow::On_key_up(HWND hwnd, WPARAM wparam, LPARAM lparam) {
    if (selection_wheel_.visible || swatch_strip_.visible ||
        font_dropdown_.model.Is_open() || Is_eyedropper_active() ||
        color_picker_dialog_.Is_visible()) {
        return 0;
    }
    if (obfuscate_warning_dialog_.Is_visible()) {
        return 0;
    }
    if (hotkey_help_overlay_.Is_visible()) {
        return 0;
    }
    if (controller_.Has_active_text_edit()) {
        return 0;
    }

    // Force-clear the released key from the effective modifier state.
    bool const eff_shift =
        (wparam != VK_SHIFT) && (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    bool const eff_ctrl =
        (wparam != VK_CONTROL) && (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool const eff_alt = (wparam != VK_MENU) && (GetKeyState(VK_MENU) & 0x8000) != 0;
    if (wparam == VK_SHIFT || wparam == VK_CONTROL || wparam == VK_MENU) {
        bool const primary_down = (GetKeyState(VK_LBUTTON) & 0x8000) != 0;
        core::OverlayModifierState new_mods{eff_shift, eff_ctrl, eff_alt, primary_down};
        core::PointPx const cursor_client = Refresh_pointer_for_modifier_keys(new_mods);
        Refresh_pointer_visual_overlays(cursor_client);
        Refresh_cursor();
        return 0;
    }
    UINT const message_id =
        (lparam & (static_cast<LPARAM>(1) << 29)) != 0 ? WM_SYSKEYUP : WM_KEYUP;
    return DefWindowProcW(hwnd, message_id, wparam, lparam);
}

LRESULT OverlayWindow::On_char(WPARAM wparam) {
    if (color_picker_dialog_.Is_visible()) {
        pending_high_surrogate_ = L'\0';
        bool const ctrl_down = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool const alt_down = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (ctrl_down != alt_down) {
            return 0;
        }
        wchar_t const ch = static_cast<wchar_t>(wparam);
        if (color_picker_dialog_.On_char(ch)) {
            Request_repaint();
        }
        return 0;
    }
    if (Is_eyedropper_active()) {
        pending_high_surrogate_ = L'\0';
        return 0;
    }
    if (font_dropdown_.model.Is_open()) {
        pending_high_surrogate_ = L'\0';
        bool const ctrl_down = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool const alt_down = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (ctrl_down != alt_down) {
            return 0;
        }
        wchar_t const ch = static_cast<wchar_t>(wparam);
        if (font_dropdown_.model.Append_filter_char(ch)) {
            Refresh_property_pill_layout();
            Refresh_font_dropdown_layout();
            if (core::FontDropdownEntry const *const entry =
                    font_dropdown_.model.Highlighted_entry();
                entry != nullptr) {
                Apply_live_font_preview(entry->family, font_dropdown_.target);
            } else {
                Revert_live_style_preview();
            }
            Request_repaint();
        }
        return 0;
    }
    if (selection_wheel_.visible || swatch_strip_.visible) {
        pending_high_surrogate_ = L'\0';
        return 0;
    }
    core::TextEditController *const text_edit = controller_.Active_text_edit();
    if (text_edit == nullptr) {
        pending_high_surrogate_ = L'\0';
        return 0;
    }

    // Ctrl+letter accelerators can still generate WM_CHAR (for example Ctrl+I as
    // tab). Allow AltGr (which sets both VK_CONTROL and VK_MENU on Windows
    // international keyboards), and suppress plain Ctrl or plain Alt.
    bool const ctrl_down = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool const alt_down = (GetKeyState(VK_MENU) & 0x8000) != 0;
    if (ctrl_down != alt_down) {
        pending_high_surrogate_ = L'\0';
        return 0;
    }

    constexpr wchar_t high_surrogate_min = 0xD800;
    constexpr wchar_t high_surrogate_max = 0xDBFF;
    constexpr wchar_t low_surrogate_min = 0xDC00;
    constexpr wchar_t low_surrogate_max = 0xDFFF;
    constexpr wchar_t ascii_del = 0x007F;

    wchar_t const code_unit = static_cast<wchar_t>(wparam);
    if (code_unit >= high_surrogate_min && code_unit <= high_surrogate_max) {
        pending_high_surrogate_ = code_unit;
        return 0;
    }
    if (code_unit >= low_surrogate_min && code_unit <= low_surrogate_max) {
        if (pending_high_surrogate_ == L'\0') {
            return 0;
        }
        std::array<wchar_t, 2> const pair = {{pending_high_surrogate_, code_unit}};
        pending_high_surrogate_ = L'\0';
        text_edit->On_text_input(
            std::wstring_view(pair.data(), static_cast<size_t>(pair.size())));
        Reset_caret_blink();
        Request_repaint();
        return 0;
    }

    pending_high_surrogate_ = L'\0';

    if ((code_unit < 32 && (code_unit != L'\t' || ctrl_down || alt_down)) ||
        code_unit == ascii_del) {
        return 0;
    }

    std::array<wchar_t, 1> text = {{code_unit}};
    text_edit->On_text_input(
        std::wstring_view(text.data(), static_cast<size_t>(text.size())));
    Reset_caret_blink();
    Request_repaint();
    return 0;
}

LRESULT OverlayWindow::On_l_button_down() {
    pending_high_surrogate_ = L'\0';
    if (resources_ == nullptr || !resources_->Active_display_capture().Is_valid()) {
        return 0;
    }
    bool const had_text_edit = controller_.Has_active_text_edit();
    core::PointPx const cur = Cursor_client_px();
    last_press_on_overlay_ui_ = Press_lands_on_overlay_ui(cur);
    if (obfuscate_warning_dialog_.Is_visible()) {
        (void)obfuscate_warning_dialog_.Update_hover(cur);
        obfuscate_warning_dialog_.On_mouse_down(cur);
        Refresh_cursor();
        Request_repaint();
        return 0;
    }
    if (Is_eyedropper_active()) {
        suppress_next_lbutton_up_ = true;
        Commit_eyedropper_at(cur);
        return 0;
    }
    if (color_picker_dialog_.Is_visible()) {
        (void)color_picker_dialog_.Update_hover(cur);
        core::ColorPickerAction const action = color_picker_dialog_.On_mouse_down(cur);
        switch (action) {
        case core::ColorPickerAction::Apply:
            suppress_next_lbutton_up_ = true;
            Apply_custom_color(color_picker_dialog_.Current_color(),
                               color_picker_target_);
            Hide_color_picker(false);
            return 0;
        case core::ColorPickerAction::Cancel:
            suppress_next_lbutton_up_ = true;
            Hide_color_picker(false);
            return 0;
        case core::ColorPickerAction::StartEyedropper:
            suppress_next_lbutton_up_ = true;
            color_picker_dialog_.Hide();
            Start_eyedropper(EyedropperOrigin::FromPanel, color_picker_target_);
            return 0;
        case core::ColorPickerAction::Repaint:
        case core::ColorPickerAction::None:
            Refresh_cursor();
            Request_repaint();
            return 0;
        }
        return 0;
    }
    if (font_dropdown_.model.Is_open()) {
        if (std::optional<size_t> const row = font_dropdown_.layout.Hit_test_row(cur);
            row.has_value() && *row < font_dropdown_.model.Filtered_entries().size()) {
            suppress_next_lbutton_up_ = true;
            Commit_font_dropdown_entry(font_dropdown_.model.Filtered_entries()[*row]);
            return 0;
        }
        if (font_dropdown_.layout.visible &&
            font_dropdown_.layout.bounds.Contains(cur)) {
            suppress_next_lbutton_up_ = true;
            return 0;
        }
        core::PillControlItem const *const combo =
            property_pill_layout_.Find_control(core::PillControlKind::FontCombo);
        bool const clicked_combo = combo != nullptr && combo->bounds.Contains(cur);
        Dismiss_font_dropdown(/*revert_preview=*/true, /*repaint=*/true);
        if (clicked_combo) {
            suppress_next_lbutton_up_ = true;
            return 0;
        }
        bool const lands_on_pill_or_toolbar =
            (property_pill_layout_.visible &&
             property_pill_layout_.bounds.Contains(cur)) ||
            std::ranges::any_of(toolbar_buttons_, [cur](ToolbarButtonEntry const &btn) {
                return btn.button != nullptr && btn.button->Hit_test(cur);
            });
        if (!lands_on_pill_or_toolbar) {
            suppress_next_lbutton_up_ = true;
            return 0;
        }
    }
    if (selection_wheel_.visible) {
        std::optional<size_t> const selected = Selection_wheel_selected_segment();
        std::optional<size_t> const explicit_hover = Explicit_selection_wheel_hover();
        if (!selection_wheel_.is_highlighter) {
            if (std::optional<core::CustomWheelActionTab> const tab_hit =
                    core::Hit_test_custom_wheel_tab(
                        selection_wheel_.center, cur, selected, explicit_hover,
                        selection_wheel_.hovered_custom_tab);
                tab_hit.has_value()) {
                ColorEditTarget const target = selection_wheel_.target;
                COLORREF const initial_picker_color =
                    (target == ColorEditTarget::ToolDefault)
                        ? (config_ != nullptr ? config_->custom_annotation_color
                                              : core::kDefaultCustomAnnotationColor)
                        : Resolve_target_committed_color(target, false);
                Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/false);
                suppress_next_lbutton_up_ = true;
                if (*tab_hit == core::CustomWheelActionTab::ColorPicker) {
                    Show_color_picker_at_cursor(target, initial_picker_color);
                } else {
                    Start_eyedropper(EyedropperOrigin::FromWheel, target);
                }
                return 0;
            }
        }
        core::AnnotationWheelColorPalette scratch{};
        std::span<const COLORREF> const palette = Selection_wheel_palette(scratch);
        if (std::optional<size_t> const seg_hit =
                core::Hit_test_selection_wheel_segment(selection_wheel_.center, cur,
                                                       palette.size(), selected,
                                                       explicit_hover);
            seg_hit.has_value()) {
            suppress_next_lbutton_up_ = true;
            Select_selection_wheel_segment(*seg_hit);
            return 0;
        }
        Dismiss_selection_wheel(/*revert_preview=*/true, /*repaint=*/true);
        bool const lands_on_pill_or_toolbar =
            (property_pill_layout_.visible &&
             property_pill_layout_.bounds.Contains(cur)) ||
            std::ranges::any_of(toolbar_buttons_, [cur](ToolbarButtonEntry const &btn) {
                return btn.button != nullptr && btn.button->Hit_test(cur);
            });
        if (!lands_on_pill_or_toolbar) {
            suppress_next_lbutton_up_ = true;
            return 0;
        }
    }
    if (swatch_strip_.visible) {
        if (std::optional<size_t> const hit = swatch_strip_.layout.Hit_test(cur);
            hit.has_value()) {
            suppress_next_lbutton_up_ = true;
            Activate_swatch_strip_item(*hit);
            return 0;
        }
        if (swatch_strip_.layout.visible && swatch_strip_.layout.bounds.Contains(cur)) {
            suppress_next_lbutton_up_ = true;
            return 0;
        }
        core::PillControlItem const *const color_btn =
            property_pill_layout_.Find_control(core::PillControlKind::ColorSwatch);
        bool const clicked_color_btn = swatch_strip_.anchored_to_pill &&
                                       color_btn != nullptr &&
                                       color_btn->bounds.Contains(cur);
        Dismiss_swatch_strip(/*revert_preview=*/true, /*repaint=*/true);
        if (clicked_color_btn) {
            suppress_next_lbutton_up_ = true;
            return 0;
        }
        bool const lands_on_pill_or_toolbar =
            (property_pill_layout_.visible &&
             property_pill_layout_.bounds.Contains(cur)) ||
            std::ranges::any_of(toolbar_buttons_, [cur](ToolbarButtonEntry const &btn) {
                return btn.button != nullptr && btn.button->Hit_test(cur);
            });
        if (!lands_on_pill_or_toolbar) {
            suppress_next_lbutton_up_ = true;
            return 0;
        }
    }
    if (hotkey_help_overlay_.Is_visible()) {
        Hide_help_overlay(true);
        return 0;
    }
    if (property_pill_layout_.visible && property_pill_layout_.bounds.Contains(cur)) {
        suppress_next_lbutton_up_ = true;
        if (std::optional<size_t> const hit = property_pill_layout_.Hit_test(cur);
            hit.has_value()) {
            (void)Activate_property_pill_item(*hit);
            (void)Update_property_pill_hover(cur);
        }
        Refresh_cursor();
        return 0;
    }
    if (std::optional<core::AnnotationLineEndpoint> const cap =
            Hit_test_selected_line_arrow_cap(cur);
        cap.has_value()) {
        suppress_next_lbutton_up_ = true;
        Apply_action(controller_.Toggle_selected_line_endpoint_arrow(*cap),
                     /*rebuild_toolbar=*/false);
        Refresh_property_pill_layout();
        hovered_line_arrow_cap_ = Hit_test_selected_line_arrow_cap(cur);
        Refresh_cursor();
        return 0;
    }
    // Route click to any toolbar button under the cursor (consume — do not start
    // dragging).
    if (!toolbar_buttons_.empty()) {
        ToolbarButtonEntry *hit_button = nullptr;
        for (auto &btn : toolbar_buttons_) {
            if (btn.button && btn.button->Hit_test(cur)) {
                hit_button = &btn;
                break;
            }
        }

        if (hit_button != nullptr) {
            if (controller_.Can_interact_with_annotation_toolbar()) {
                (void)Update_toolbar_hover_states(cur);
                hit_button->button->On_mouse_down(cur);
                Request_repaint();
                return 0;
            }

            if (had_text_edit) {
                if (core::TextEditController *const text_edit =
                        controller_.Active_text_edit();
                    text_edit != nullptr) {
                    core::TextDraftView const view = text_edit->Build_view();
                    bool const was_re_edit =
                        controller_.Editing_annotation_id().has_value();
                    bool const has_text = view.annotation != nullptr &&
                                          Text_annotation_has_text(*view.annotation);
                    if (has_text) {
                        (void)controller_.Commit_active_text_edit();
                        if (controller_.Obfuscate_rebuild_failed()) {
                            Post_fail_close(L"an obfuscation could not be rebuilt.");
                            return 0;
                        }
                        if (d2d_resources_) {
                            d2d_resources_->Invalidate_annotations();
                        }
                    } else {
                        controller_.Cancel_text_draft();
                        if (was_re_edit && d2d_resources_) {
                            d2d_resources_->Invalidate_annotations();
                        }
                    }
                    Stop_caret_blink();
                }
                (void)Update_toolbar_hover_states(cur);
                hit_button->button->On_mouse_down(cur);
                Refresh_cursor();
                Request_repaint();
                return 0;
            }
        }
    }
    core::OverlaySelectionState const before_selection = controller_.Selection_state();
    bool const shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    bool const ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool const alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    core::OverlayModifierState mods{shift, ctrl, alt};
    // A brush or highlighter stroke starts at the press message's point, where its
    // mouse history starts. The cursor may already have moved on.
    core::MouseMoveSample const press_message = Current_message_sample();
    core::PointPx const origin = Desktop_origin_px();
    core::PointPx const cursor_client =
        Is_freehand_tool_armed() ? core::PointPx{press_message.screen.x - origin.x,
                                                 press_message.screen.y - origin.y}
                                 : cur;
    core::PointPx const cursor_screen = Get_cursor_pos_px();

    // Pre-resolve only the hint relevant to the active preview mode.
    std::optional<HWND> win_handle;
    std::optional<size_t> monitor_idx;
    std::optional<core::RectPx> win_rect;
    core::RectPx vdesk{};
    bool window_full_capture_available = false;
    bool const in_preview = controller_.State().modifier_preview;
    if (ctrl && !shift && in_preview) {
        win_handle = Resolve_ctrl_preview_window(cursor_screen, win_rect);
        if (win_handle.has_value() && win_rect.has_value()) {
            window_full_capture_available =
                Ensure_ctrl_window_preview_ready(*win_handle, *win_rect);
        }
    }
    if (shift && !ctrl && in_preview) {
        monitor_idx = core::Index_of_monitor_containing(
            cursor_screen, controller_.State().cached_monitors);
    }
    if (shift && ctrl && in_preview) {
        vdesk = Get_virtual_desktop_bounds_px();
    }

    if (controller_.Active_annotation_tool() == core::AnnotationToolId::Text) {
        Ensure_spell_check_service();
    }
    Apply_action(controller_.On_primary_press(mods, cursor_client, cursor_screen,
                                              win_handle, monitor_idx, win_rect, vdesk,
                                              resources_->cached_snap_edges, origin.x,
                                              origin.y, window_full_capture_available));
    if (Is_freehand_stroke_active()) {
        stroke_input_ = StrokeInput{.last_consumed = press_message};
    }
    if (controller_.Has_active_annotation_gesture() ||
        controller_.Has_active_text_edit()) {
        Cancel_style_coalesce_break();
    }
    if (controller_.Active_annotation_tool() == core::AnnotationToolId::Highlighter &&
        controller_.Has_active_annotation_gesture()) {
        int32_t const pause_ms =
            config_ != nullptr ? config_->highlighter_pause_straighten_ms
                               : core::AppConfig::kDefaultHighlighterPauseStraightenMs;
        if (pause_ms == 0) {
            if (controller_.Straighten_highlighter_stroke()) {
                Apply_action(core::OverlayAction::Repaint);
            }
            highlighter_straighten_pending_ = false;
        } else {
            highlighter_straighten_pending_ = true;
            highlighter_straighten_ref_pos_ = cursor_client;
            (void)SetTimer(primary_hwnd_, kHighlighterStraightenTimerId,
                           static_cast<UINT>(pause_ms), nullptr);
        }
    }
    if (controller_.Has_active_text_edit()) {
        Reset_caret_blink();
    } else if (had_text_edit) {
        Stop_caret_blink();
    }
    bool const hover_changed = Refresh_hover_handle();
    Refresh_cursor();
    if (hover_changed) {
        Request_repaint();
    }
    if (Should_force_obfuscate_repaint() ||
        (controller_.Selected_annotation() != nullptr &&
         std::holds_alternative<core::ObfuscateAnnotation>(
             controller_.Selected_annotation()->data))) {
        Repaint_now();
    }
    core::OverlaySelectionState const after_selection = controller_.Selection_state();
    auto const &after_state = controller_.State();
    if (before_selection != after_selection &&
        before_selection.final_selection.Is_empty() &&
        !after_selection.final_selection.Is_empty() && !after_state.dragging &&
        !after_state.handle_dragging && !after_state.move_dragging) {
        controller_.Push_command(
            std::make_unique<core::ModificationCommand<core::OverlaySelectionState>>(
                "Create selection",
                [this](core::OverlaySelectionState const &state) {
                    Restore_selection_state(state);
                },
                before_selection, after_selection));
    }
    return 0;
}

LRESULT OverlayWindow::On_mouse_move() {
    GREENFLAME_PROFILE_FUNCTION();

    if (obfuscate_warning_dialog_.Is_visible()) {
        bool const hover_changed =
            obfuscate_warning_dialog_.Update_hover(Cursor_client_px());
        bool const toolbar_changed = Clear_toolbar_hover_states();
        if (last_hover_handle_.has_value()) {
            last_hover_handle_ = std::nullopt;
        }
        if (hover_changed || toolbar_changed) {
            Request_repaint();
        }
        Refresh_cursor();
        return 0;
    }
    if (Is_eyedropper_active()) {
        core::PointPx const cur = Cursor_client_px();
        eyedropper_sampled_color_ = Sample_composited_pixel_color(cur);
        (void)Clear_toolbar_hover_states();
        last_hover_handle_ = std::nullopt;
        Refresh_cursor();
        Request_repaint();
        return 0;
    }
    if (color_picker_dialog_.Is_visible()) {
        bool const changed = color_picker_dialog_.On_mouse_move(Cursor_client_px());
        bool const toolbar_changed = Clear_toolbar_hover_states();
        if (last_hover_handle_.has_value()) {
            last_hover_handle_ = std::nullopt;
        }
        if (changed || toolbar_changed) {
            Request_repaint();
        }
        Refresh_cursor();
        return 0;
    }
    if (font_dropdown_.model.Is_open()) {
        bool const hover_changed = Update_font_dropdown_hover(Cursor_client_px());
        bool const toolbar_changed = Clear_toolbar_hover_states();
        last_hover_handle_ = std::nullopt;
        hovered_line_arrow_cap_ = std::nullopt;
        if (hover_changed || toolbar_changed) {
            Request_repaint();
        }
        Refresh_cursor();
        return 0;
    }
    if (selection_wheel_.visible) {
        bool const hover_changed = Update_selection_wheel_hover(Cursor_client_px());
        bool const toolbar_changed = Clear_toolbar_hover_states();
        last_hover_handle_ = std::nullopt;
        hovered_line_arrow_cap_ = std::nullopt;
        if (hover_changed || toolbar_changed) {
            Request_repaint();
        }
        Refresh_cursor();
        return 0;
    }
    if (swatch_strip_.visible) {
        bool const hover_changed = Update_swatch_strip_hover(Cursor_client_px());
        bool const toolbar_changed = Clear_toolbar_hover_states();
        last_hover_handle_ = std::nullopt;
        hovered_line_arrow_cap_ = std::nullopt;
        if (hover_changed || toolbar_changed) {
            Request_repaint();
        }
        Refresh_cursor();
        return 0;
    }
    if (hotkey_help_overlay_.Is_visible()) {
        return 0;
    }

    bool const shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    bool const ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool const alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    bool const primary_down = (GetKeyState(VK_LBUTTON) & 0x8000) != 0;
    core::OverlayModifierState mods{shift, ctrl, alt, primary_down};
    core::PointPx const cursor_client =
        Is_freehand_stroke_active() ? Feed_stroke_history(mods)
                                    : Update_pointer_state_from_current_input(mods);
    if (highlighter_straighten_pending_) {
        int32_t const deadzone =
            config_ != nullptr ? config_->highlighter_pause_straighten_deadzone_px : 0;
        int32_t const dx = cursor_client.x - highlighter_straighten_ref_pos_.x;
        int32_t const dy = cursor_client.y - highlighter_straighten_ref_pos_.y;
        if (static_cast<int64_t>(dx) * dx + static_cast<int64_t>(dy) * dy >
            static_cast<int64_t>(deadzone) * deadzone) {
            int32_t const pause_ms =
                config_ != nullptr
                    ? config_->highlighter_pause_straighten_ms
                    : core::AppConfig::kDefaultHighlighterPauseStraightenMs;
            (void)KillTimer(primary_hwnd_, kHighlighterStraightenTimerId);
            (void)SetTimer(primary_hwnd_, kHighlighterStraightenTimerId,
                           static_cast<UINT>(pause_ms), nullptr);
            highlighter_straighten_ref_pos_ = cursor_client;
        }
    }
    if (controller_.Has_active_text_edit() && (GetKeyState(VK_LBUTTON) & 0x8000) != 0) {
        Reset_caret_blink();
    }

    Refresh_pointer_visual_overlays(cursor_client);

    return 0;
}

LRESULT OverlayWindow::On_mouse_wheel(WPARAM wparam) {
    if (obfuscate_warning_dialog_.Is_visible() || color_picker_dialog_.Is_visible() ||
        Is_eyedropper_active()) {
        return 0;
    }
    if (font_dropdown_.model.Is_open()) {
        int const ticks = Drain_wheel_ticks(font_dropdown_.scroll_delta_remainder,
                                            GET_WHEEL_DELTA_WPARAM(wparam));
        if (ticks != 0) {
            int const delta_rows = -ticks * kFontDropdownScrollRowsPerTick;
            if (font_dropdown_.model.Scroll_by(delta_rows)) {
                Refresh_font_dropdown_layout();
                (void)Update_font_dropdown_hover(Cursor_client_px());
                Request_repaint();
            }
        }
        return 0;
    }
    if (selection_wheel_.visible) {
        int const steps = Drain_wheel_ticks(selection_wheel_.scroll_delta_remainder,
                                            GET_WHEEL_DELTA_WPARAM(wparam));
        if (steps != 0) {
            Navigate_selection_wheel_by(-steps);
        }
        return 0;
    }
    if (swatch_strip_.visible) {
        int const steps = Drain_wheel_ticks(swatch_strip_.scroll_delta_remainder,
                                            GET_WHEEL_DELTA_WPARAM(wparam));
        if (steps != 0) {
            Navigate_swatch_strip_by(-steps);
        }
        return 0;
    }
    if (hotkey_help_overlay_.Is_visible()) {
        return 0;
    }
    std::optional<core::AnnotationToolId> const active_tool =
        controller_.Active_annotation_tool();
    if (!controller_.Has_active_text_edit() && !active_tool.has_value() &&
        !controller_.Selected_annotation_size_step().has_value()) {
        mouse_wheel_delta_remainder_ = 0;
        return 0;
    }

    int32_t const delta_steps =
        Drain_wheel_ticks(mouse_wheel_delta_remainder_, GET_WHEEL_DELTA_WPARAM(wparam));
    if (delta_steps != 0) {
        (void)Handle_tool_size_delta(delta_steps);
    }
    return 0;
}

LRESULT OverlayWindow::On_l_button_dbl_clk() {
    pending_high_surrogate_ = L'\0';
    // The window class has CS_DBLCLKS, so a fast second click arrives here. With a
    // tool armed it starts a new stroke or shape like any press. A click on overlay UI
    // (a toolbar button, the warning dialog, the wheel, help) is a press too, and so
    // is the second click when the first went to overlay UI that it dismissed: two
    // clicks on a button act twice, and never open a text annotation underneath.
    if (controller_.Double_press_is_press() || last_press_on_overlay_ui_ ||
        Press_lands_on_overlay_ui(Cursor_client_px())) {
        Start_gesture_frames(); // a press, as in WM_LBUTTONDOWN
        return On_l_button_down();
    }
    core::PointPx const cursor_client = Cursor_client_px();
    Ensure_spell_check_service();
    Apply_action(controller_.On_primary_double_press(cursor_client));
    if (controller_.Has_active_text_edit()) {
        Reset_caret_blink();
    }
    Refresh_cursor();
    return 0;
}

LRESULT OverlayWindow::On_l_button_up() {
    if (suppress_next_lbutton_up_) {
        suppress_next_lbutton_up_ = false;
        return 0;
    }
    if (obfuscate_warning_dialog_.Is_visible()) {
        core::PointPx const cur = Cursor_client_px();
        OverlayWarningDialogAction const action =
            obfuscate_warning_dialog_.On_mouse_up(cur);
        if (action == OverlayWarningDialogAction::Accept) {
            Accept_obfuscate_warning();
        } else if (action == OverlayWarningDialogAction::Reject) {
            Reject_obfuscate_warning();
        } else {
            Refresh_cursor();
            Request_repaint();
        }
        return 0;
    }
    if (Is_eyedropper_active()) {
        return 0;
    }
    if (color_picker_dialog_.Is_visible()) {
        core::PointPx const cur = Cursor_client_px();
        bool const changed = color_picker_dialog_.On_mouse_up(cur);
        bool const hover_changed = color_picker_dialog_.Update_hover(cur);
        Refresh_cursor();
        if (changed || hover_changed) {
            Request_repaint();
        }
        return 0;
    }
    bool const had_text_edit = controller_.Has_active_text_edit();
    if (hotkey_help_overlay_.Is_visible()) {
        return 0;
    }
    // Route release to any toolbar button under the cursor.
    if (controller_.Can_interact_with_annotation_toolbar() &&
        !toolbar_buttons_.empty()) {
        core::PointPx const cur = Cursor_client_px();
        bool const toolbar_hover_changed = Update_toolbar_hover_states(cur);
        for (auto const &btn : toolbar_buttons_) {
            if (btn.button && btn.button->Hit_test(cur)) {
                // Only the button the press started on fires, and only while it is
                // still pressed: leaving a button clears its press (On_mouse_leave).
                // A release on any other button does nothing.
                if (!btn.button->Is_pressed()) {
                    if (toolbar_hover_changed) {
                        Request_repaint();
                    }
                    Refresh_cursor();
                    return 0;
                }
                btn.button->On_mouse_up(cur);
                core::OverlayAction action = core::OverlayAction::None;
                if (btn.action == ToolbarButtonAction::SelectAnnotationTool &&
                    btn.tool_id.has_value()) {
                    Dismiss_property_popups(/*revert_preview=*/true, /*repaint=*/false);
                    if (*btn.tool_id == core::AnnotationToolId::Text) {
                        Ensure_spell_check_service();
                    }
                    if (*btn.tool_id == core::AnnotationToolId::Line &&
                        btn.line_arrow_mode.has_value()) {
                        action = controller_.On_select_line_arrow_preset(
                            *btn.line_arrow_mode);
                        Sync_line_arrow_config_from_controller();
                    } else {
                        action = controller_.On_select_annotation_tool(*btn.tool_id);
                        Sync_shape_filled_config_from_controller();
                    }
                    Cancel_style_coalesce_break();
                    Apply_action(action);
                    (void)Maybe_show_obfuscate_warning();
                } else if (btn.action == ToolbarButtonAction::ToggleCapturedCursor) {
                    Toggle_captured_cursor_visibility();
                    return 0;
                } else if (btn.action == ToolbarButtonAction::PinToDesktop) {
                    Apply_action(controller_.On_pin_requested());
                    return 0;
                } else if (btn.action == ToolbarButtonAction::ShowHelp) {
                    Show_help_overlay_at_cursor();
                }
                bool const hover_changed = Refresh_hover_handle();
                if (action == core::OverlayAction::None) {
                    Request_repaint();
                }
                if (hover_changed && action == core::OverlayAction::None) {
                    Request_repaint();
                }
                Refresh_cursor();
                return 0;
            }
        }
        if (toolbar_hover_changed) {
            Request_repaint();
        }
    }
    auto const &s = controller_.State();
    core::OverlaySelectionState const selection_before = controller_.Selection_state();
    bool const was_drag = s.dragging;
    bool const was_move = s.move_dragging;
    bool const was_resize = s.handle_dragging;
    // Build the "before" snapshot with the pre-drag rect, but leave other fields
    // (including selection_uses_full_window_capture) as they are now — On_pointer_move
    // already cleared them on the first movement. Undoing a move/resize therefore
    // restores the selection position but not window-backed capture semantics.
    core::OverlaySelectionState before = selection_before;
    if (was_move) {
        before.final_selection = s.move_anchor_rect;
    } else if (was_resize) {
        before.final_selection = s.resize_anchor_rect;
    }

    Cancel_highlighter_straighten_pending();
    core::OverlayModifierState mods{};
    mods.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    // A brush or highlighter stroke ends at the release message's point: the cursor may
    // already have moved on, and a point past it would land after the stroke's history.
    core::PointPx release_client = Cursor_client_px();
    if (Is_freehand_stroke_active()) {
        core::OverlayModifierState stroke_mods = mods;
        stroke_mods.primary_down = true;
        release_client = Feed_stroke_history(stroke_mods);
        Log_stroke_input();
    }
    Apply_action(controller_.On_primary_release(mods, release_client));
    if (controller_.Has_active_text_edit()) {
        Reset_caret_blink();
    } else if (had_text_edit) {
        Stop_caret_blink();
    }
    bool const hover_changed = Refresh_hover_handle();
    Refresh_cursor();
    if (hover_changed) {
        Request_repaint();
    }

    core::OverlaySelectionState const after = controller_.Selection_state();
    if ((was_move || was_resize)) {
        if (before != after) {
            controller_.Push_command(
                std::make_unique<
                    core::ModificationCommand<core::OverlaySelectionState>>(
                    was_move ? "Move selection" : "Resize selection",
                    [this](core::OverlaySelectionState const &state) {
                        Restore_selection_state(state);
                    },
                    before, after));
        }
    } else if (was_drag && selection_before != after &&
               !after.final_selection.Is_empty()) {
        controller_.Push_command(
            std::make_unique<core::ModificationCommand<core::OverlaySelectionState>>(
                "Draw selection",
                [this](core::OverlaySelectionState const &state) {
                    Restore_selection_state(state);
                },
                selection_before, after));
    }

    if (Should_force_obfuscate_repaint()) {
        Repaint_now();
    }

    return 0;
}

LRESULT OverlayWindow::On_r_button_down() {
    pending_high_surrogate_ = L'\0';
    if (resources_ == nullptr || !resources_->Active_display_capture().Is_valid()) {
        return 0;
    }
    if (obfuscate_warning_dialog_.Is_visible() || color_picker_dialog_.Is_visible() ||
        hotkey_help_overlay_.Is_visible()) {
        return 0;
    }
    if (Is_eyedropper_active()) {
        Cancel_eyedropper(false);
        return 0;
    }
    core::PointPx const cur = Cursor_client_px();
    if (!selection_wheel_.visible && !swatch_strip_.visible &&
        !font_dropdown_.model.Is_open()) {
        core::OverlayAction const action = controller_.On_secondary_press(cur);
        if (action != core::OverlayAction::None) {
            Apply_action(action);
            Refresh_cursor();
            return 0;
        }
    }
    Open_selection_wheel_at_cursor(cur);
    return 0;
}

LRESULT OverlayWindow::On_timer(HWND hwnd, WPARAM wparam) {
    if (wparam == kHighlighterStraightenTimerId) {
        Cancel_highlighter_straighten_pending();
        if (controller_.Straighten_highlighter_stroke()) {
            Apply_action(core::OverlayAction::Repaint);
        }
        return 0;
    }
    if (wparam == kStyleCoalesceTimeoutTimerId) {
        Cancel_style_coalesce_break();
        return 0;
    }
    if (wparam == kConfigSaveDebounceTimerId) {
        Flush_pending_tool_size_config_save();
        return 0;
    }
    if (wparam == kCaretBlinkTimerId) {
        if (!controller_.Has_active_text_edit()) {
            Stop_caret_blink();
            return 0;
        }
        if (Presentation_paused() || hotkey_help_overlay_.Is_visible() ||
            obfuscate_warning_dialog_.Is_visible() ||
            color_picker_dialog_.Is_visible() || Is_eyedropper_active()) {
            Update_caret_blink_timer();
            return 0;
        }
        // A paint that just caught up already toggled: nothing to show.
        if (caret_blink_clock_.Step_on_tick(Now_qpc(), caret_blink_step_qpc_)) {
            caret_blink_visible_ = !caret_blink_visible_;
            Request_repaint();
        }
        return 0;
    }
    if (wparam == kSelectedAnnotationMarqueeTimerId) {
        if (!controller_.Has_selected_annotations() &&
            !controller_.State().annotation_selection_dragging) {
            selected_annotation_marquee_phase_px_ = 0;
            (void)KillTimer(primary_hwnd_, kSelectedAnnotationMarqueeTimerId);
            selected_annotation_marquee_timer_running_ = false;
            return 0;
        }
        if (Presentation_paused() || hotkey_help_overlay_.Is_visible() ||
            obfuscate_warning_dialog_.Is_visible() ||
            color_picker_dialog_.Is_visible() || Is_eyedropper_active()) {
            Update_selected_annotation_marquee_timer();
            return 0;
        }
        // A paint that just caught up already stepped: nothing to show.
        if (selected_annotation_marquee_clock_.Step_on_tick(
                Now_qpc(),
                Qpc_ticks_from_ms(kSelectedAnnotationMarqueeTimerIntervalMs))) {
            Advance_selected_annotation_marquee_phase();
            Request_repaint();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, WM_TIMER, wparam, 0);
}

bool OverlayWindow::Refresh_hover_handle() {
    auto const &s = controller_.State();
    if (!s.final_selection.Is_empty() && !s.dragging && !s.handle_dragging &&
        !s.move_dragging && !controller_.Has_active_annotation_gesture()) {
        core::PointPx const cur = Cursor_client_px();
        std::optional<core::SelectionHandle> hover =
            core::Hit_test_border_zone(s.final_selection, cur);
        if (hover != last_hover_handle_) {
            last_hover_handle_ = hover;
            return true;
        }
        return false;
    }

    if (last_hover_handle_.has_value()) {
        last_hover_handle_ = std::nullopt;
        return true;
    }
    return false;
}

LRESULT OverlayWindow::Wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        return On_key_down(hwnd, wparam, lparam);
    case WM_KEYUP:
    case WM_SYSKEYUP:
        return On_key_up(hwnd, wparam, lparam);
    case WM_CHAR:
        return On_char(wparam);
    case WM_LBUTTONDOWN:
        // Capture keeps a drag's messages coming when the cursor crosses onto another
        // overlay window or over a foreign window.
        Take_mouse_capture(hwnd);
        Start_gesture_frames();
        return On_l_button_down();
    case WM_LBUTTONDBLCLK:
        Take_mouse_capture(hwnd);
        return On_l_button_dbl_clk();
    case WM_MOUSEMOVE: {
        Note_gesture_input();
        LRESULT const result = On_mouse_move();
#if defined(GREENFLAME_LOG)
        // A move that asked for no paint is not the input the next frame answers.
        if (primary_hwnd_ != nullptr &&
            GetUpdateRect(primary_hwnd_, nullptr, FALSE) == 0) {
            gesture_pending_input_qpc_ = 0;
        }
#endif
        return result;
    }
    case WM_MOUSEWHEEL:
        return On_mouse_wheel(wparam);
    case WM_LBUTTONUP: {
        Release_mouse_capture();
        LRESULT const result = On_l_button_up();
#if defined(GREENFLAME_LOG)
        Log_gesture_frames();
#endif
        return result;
    }
    case WM_CAPTURECHANGED:
        On_capture_changed(reinterpret_cast<HWND>(lparam));
        return 0;
    case WM_MOUSEACTIVATE:
        return On_mouse_activate(hwnd, wparam, lparam);
    case WM_ACTIVATEAPP:
        pending_high_surrogate_ = L'\0';
        if (wparam != FALSE) {
            Reassert_topmost();
        }
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    case WM_KILLFOCUS:
    case WM_SETFOCUS:
        pending_high_surrogate_ = L'\0';
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    case WM_DISPLAYCHANGE:
        Check_layout_still_matches(/*recheck_monitors=*/true);
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    case WM_DPICHANGED:
        // Never take the suggested rect: overlay windows stay on their monitor's
        // physical pixels. Close only if the layout really changed.
        Check_layout_still_matches(/*recheck_monitors=*/true);
        return 0;
    case WM_WINDOWPOSCHANGED:
        // A move with no display message: compare window rects only.
        Check_layout_still_matches(/*recheck_monitors=*/false);
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    case kOverlayFailCloseMessage:
        On_fail_close_message();
        return 0;
    case kOverlayWgcPreviewReadyMessage:
        On_wgc_preview_ready_message(static_cast<uint64_t>(wparam));
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (wparam == WTS_SESSION_LOCK || wparam == WTS_SESSION_UNLOCK) {
            Set_presentation_paused(wparam == WTS_SESSION_LOCK, display_off_);
        }
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    case WM_POWERBROADCAST:
        if (wparam == PBT_POWERSETTINGCHANGE && lparam != 0) {
            auto const *const setting =
                reinterpret_cast<POWERBROADCAST_SETTING const *>(lparam);
            if (setting->PowerSetting == GUID_SESSION_DISPLAY_STATUS &&
                setting->DataLength >= sizeof(DWORD)) {
                // A little-endian DWORD: 0 off, 1 on, 2 dimmed (still shown). The
                // low byte alone tells them apart.
                Set_presentation_paused(session_locked_, setting->Data[0] == 0);
            }
        }
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    case WM_RBUTTONDOWN:
        return On_r_button_down();
    case WM_CONTEXTMENU:
        return 0;
    case WM_PAINT:
        return On_paint(hwnd);
    case WM_SETCURSOR:
        return On_set_cursor(hwnd, wparam, lparam);
    case WM_TIMER:
        return On_timer(hwnd, wparam);
    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
        if (creating_) {
            return 0; // a failed setup attempt cleaning up: no session yet
        }
        if (hwnd == primary_hwnd_) {
            return On_destroy(); // the primary goes last: tear the session down once
        }
        if (!closing_ && primary_hwnd_ != nullptr) {
            // Another overlay window went away on its own: close the rest.
            (void)PostMessageW(primary_hwnd_, WM_CLOSE, 0, 0);
        }
        return 0;
    case WM_CLOSE:
        return On_close();
    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

std::wstring OverlayWindow::Resolve_default_save_directory() const {
    std::wstring dir;
    if (config_ && !config_->default_save_dir.empty()) {
        dir = config_->default_save_dir;
    } else {
        dir = Resolve_default_pictures_save_directory();
    }
    if (!dir.empty()) {
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    return dir;
}

void OverlayWindow::Build_default_save_name(std::wstring_view save_dir_for_num_scan,
                                            std::span<wchar_t> out) const {
    if (out.empty()) {
        return;
    }
    out[0] = L'\0';
    auto const &s = controller_.State();
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::wstring window_title;
    if (s.selection_window.has_value()) {
        wchar_t buffer[256] = {};
        if (GetWindowTextW(*s.selection_window, buffer, 256) > 0 && buffer[0]) {
            window_title = buffer;
        }
    }
    core::FilenamePatternContext ctx{};
    ctx.timestamp.day = st.wDay;
    ctx.timestamp.month = st.wMonth;
    ctx.timestamp.year = st.wYear;
    ctx.timestamp.hour = st.wHour;
    ctx.timestamp.minute = st.wMinute;
    ctx.timestamp.second = st.wSecond;
    ctx.monitor_index_zero_based = s.selection_monitor_index;
    ctx.window_title = window_title;

    std::wstring_view pattern;
    if (config_) {
        switch (s.selection_source) {
        case core::SaveSelectionSource::Region:
            pattern = config_->filename_pattern_region;
            break;
        case core::SaveSelectionSource::Desktop:
            pattern = config_->filename_pattern_desktop;
            break;
        case core::SaveSelectionSource::Monitor:
            pattern = config_->filename_pattern_monitor;
            break;
        case core::SaveSelectionSource::Window:
            pattern = config_->filename_pattern_window;
            break;
        }
    }

    std::wstring_view const effective_pattern =
        pattern.empty() ? core::Default_filename_pattern(s.selection_source) : pattern;
    if (core::Pattern_uses_num(effective_pattern)) {
        std::vector<std::wstring> const files =
            List_directory_filenames(save_dir_for_num_scan);
        ctx.incrementing_number =
            core::Find_next_num_for_pattern(effective_pattern, ctx, files);
    }

    std::wstring const name =
        core::Build_default_save_name(s.selection_source, ctx, pattern);
    size_t const n = name.copy(out.data(), out.size() - 1);
    out[n] = L'\0';
}

core::RectPx OverlayWindow::Selection_screen_rect() const {
    auto const &state = controller_.State();
    if (state.selection_uses_full_window_capture &&
        !state.selection_capture_rect_screen.Is_empty()) {
        return state.selection_capture_rect_screen;
    }

    return Selection_visible_screen_rect();
}

core::RectPx OverlayWindow::Selection_visible_screen_rect() const {
    core::PointPx const origin = Desktop_origin_px();
    core::RectPx const &sel = controller_.State().final_selection;
    return core::RectPx::From_ltrb(sel.left + origin.x, sel.top + origin.y,
                                   sel.right + origin.x, sel.bottom + origin.y);
}

void OverlayWindow::Save_directly_and_close(bool copy_saved_file_to_clipboard) {
    if (resources_ == nullptr || !resources_->base_capture.Is_valid()) {
        return;
    }
    core::RectPx const &selection = controller_.State().final_selection;
    if (selection.Is_empty()) {
        return;
    }

    GdiCaptureResult cropped{};
    if (!Build_rendered_selection_capture(cropped)) {
        Show_warning_box(kSaveFailedMessage);
        Destroy();
        return;
    }

    std::wstring const save_dir = Resolve_default_save_directory();
    if (save_dir.empty()) {
        cropped.Free();
        Show_warning_box(kSaveFailedMessage);
        Destroy();
        return;
    }

    wchar_t default_name[256] = {};
    Build_default_save_name(save_dir, default_name);

    core::ImageSaveFormat const format =
        config_ ? core::Image_save_format_from_config(*config_)
                : core::ImageSaveFormat::Png;

    std::wstring full_path = save_dir;
    if (!full_path.empty() && full_path.back() != L'\\') {
        full_path += L'\\';
    }
    full_path += default_name;
    full_path += core::Extension_for_image_save_format(format);
    std::wstring const reserved_path = Reserve_unique_file_path(full_path);
    if (reserved_path.empty()) {
        cropped.Free();
        Show_warning_box(kSaveFailedMessage);
        Destroy();
        return;
    }

    bool const saved = Save_capture_to_file(cropped, reserved_path.c_str(), format);
    if (!saved) {
        (void)Release_and_delete_reserved_file_path(reserved_path);
        cropped.Free();
        Show_warning_box(kSaveFailedMessage);
        Destroy();
        return;
    }
    bool file_copied_to_clipboard = false;
    if (copy_saved_file_to_clipboard) {
        file_copied_to_clipboard =
            Copy_file_path_to_clipboard(reserved_path, primary_hwnd_);
    }
    bool const file_copy_failed =
        copy_saved_file_to_clipboard && !file_copied_to_clipboard;
    if (config_) {
        config_->default_save_dir = save_dir;
        config_->Normalize();
    }
    Notify_save_and_close(cropped, reserved_path, file_copied_to_clipboard,
                          file_copy_failed);
}

void OverlayWindow::Save_as_and_close(bool copy_saved_file_to_clipboard) {
    if (resources_ == nullptr || !resources_->base_capture.Is_valid()) {
        return;
    }
    core::RectPx const &selection = controller_.State().final_selection;
    if (selection.Is_empty()) {
        return;
    }

    GdiCaptureResult cropped{};
    if (!Build_rendered_selection_capture(cropped)) {
        Show_warning_box(kSaveFailedMessage);
        Destroy();
        return;
    }

    std::wstring const initial_dir = Resolve_initial_save_directory(config_);

    wchar_t default_name[256] = {};
    Build_default_save_name(initial_dir, default_name);

    constexpr size_t save_dialog_path_buffer_chars = 32768;
    OPENFILENAMEW ofn = {};
    std::wstring path_buffer(save_dialog_path_buffer_chars, L'\0');
    {
        std::wstring_view const sv(default_name);
        size_t const n = std::min(sv.size(), path_buffer.size() - 1u);
        std::copy_n(sv.begin(), n, path_buffer.begin());
        path_buffer[n] = L'\0';
    }
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = primary_hwnd_;
    ofn.lpstrFilter = L"PNG (*.png)\0*.png\0JPEG "
                      L"(*.jpg;*.jpeg)\0*.jpg;*.jpeg\0BMP (*.bmp)\0*.bmp\0\0";
    ofn.lpstrFile = path_buffer.data();
    ofn.nMaxFile = static_cast<DWORD>(path_buffer.size());
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;

    if (!initial_dir.empty()) {
        ofn.lpstrInitialDir = initial_dir.c_str();
    }

    bool chosen = false;
    {
        ModalScope const modal(*this);
        chosen = GetSaveFileNameW(&ofn) != FALSE;
    }
    if (!chosen || Close_requested()) {
        // Cancelled, or the overlay is closing under a failure: save nothing.
        cropped.Free();
        return;
    }

    size_t const selected_len = path_buffer.find(L'\0');
    std::wstring_view const selected_path(
        path_buffer.data(),
        selected_len == std::wstring::npos ? path_buffer.size() : selected_len);
    std::wstring const resolved_path =
        core::Ensure_image_save_extension(selected_path, ofn.nFilterIndex);
    if (resolved_path.empty()) {
        cropped.Free();
        Show_warning_box(kSaveFailedMessage);
        return;
    }

    core::ImageSaveFormat const format =
        core::Detect_image_save_format_from_path(resolved_path);
    bool const saved = Save_capture_to_file(cropped, resolved_path.c_str(), format);

    if (!saved) {
        // The overlay stays open so another place can be chosen.
        cropped.Free();
        Show_warning_box(kSaveFailedMessage);
        return;
    }
    bool file_copied_to_clipboard = false;
    if (copy_saved_file_to_clipboard) {
        file_copied_to_clipboard =
            Copy_file_path_to_clipboard(resolved_path, primary_hwnd_);
    }
    bool const file_copy_failed =
        copy_saved_file_to_clipboard && !file_copied_to_clipboard;
    size_t const last_slash_pos = resolved_path.find_last_of(L"\\/");
    if (last_slash_pos != std::wstring::npos && config_) {
        config_->last_save_as_dir.assign(resolved_path.data(), last_slash_pos);
        config_->Normalize();
    }
    Notify_save_and_close(cropped, resolved_path, file_copied_to_clipboard,
                          file_copy_failed);
}

void OverlayWindow::Notify_save_and_close(GdiCaptureResult &cropped,
                                          std::wstring_view saved_path,
                                          bool file_copied_to_clipboard,
                                          bool file_copy_failed) {
    HBITMAP thumb = Create_thumbnail_from_capture(cropped);
    cropped.Free();
    if (events_) {
        events_->On_selection_saved_to_file(
            Selection_screen_rect(), controller_.State().selection_window, thumb,
            saved_path, file_copied_to_clipboard, file_copy_failed);
        thumb = nullptr;
    }
    if (thumb != nullptr) {
        DeleteObject(thumb);
    }
    Destroy();
}

bool OverlayWindow::Build_selection_capture(GdiCaptureResult &out) const {
    out.Free();
    if (resources_ == nullptr || !resources_->base_capture.Is_valid()) {
        return false;
    }

    core::RectPx const &selection = controller_.State().final_selection;
    if (selection.Is_empty()) {
        return false;
    }

    auto const &state = controller_.State();
    if (state.selection_uses_full_window_capture) {
        GdiCaptureResult const &active_window =
            resources_->window_capture.Active_display_capture();
        if (!active_window.Is_valid()) {
            return false;
        }
        return Crop_capture(active_window, 0, 0, active_window.width,
                            active_window.height, out);
    }

    if (!Crop_capture(resources_->base_capture, selection.left, selection.top,
                      selection.Width(), selection.Height(), out)) {
        return false;
    }

    core::RectPx const selection_screen_rect = Selection_visible_screen_rect();
    if (Is_captured_cursor_visible()) {
        std::optional<CapturedCursorSnapshot> const &captured_cursor =
            resources_->captured_cursor;
        if (captured_cursor.has_value()) {
            auto const &captured_cursor_value = captured_cursor.value();
            if (captured_cursor_value.Is_valid() &&
                !Composite_cursor_snapshot(
                    captured_cursor_value,
                    {selection_screen_rect.left, selection_screen_rect.top}, out)) {
                out.Free();
                return false;
            }
        }
    }

    return true;
}

bool OverlayWindow::Build_rendered_selection_capture(GdiCaptureResult &out) const {
    out.Free();
    if (!Build_selection_capture(out)) {
        return false;
    }

    core::PointPx const origin = Desktop_origin_px();
    auto const &state = controller_.State();
    core::RectPx const selection =
        state.selection_uses_full_window_capture &&
                !state.selection_capture_rect_screen.Is_empty()
            ? core::Screen_rect_to_client_rect(state.selection_capture_rect_screen,
                                               origin.x, origin.y)
            : state.final_selection;
    if (!Render_annotations_into_capture(out, controller_.Annotations(), selection)) {
        out.Free();
        return false;
    }

    return true;
}

void OverlayWindow::Show_warning_box(wchar_t const *message) {
    ModalScope const modal(*this);
    MessageBoxW(primary_hwnd_, message, L"Greenflame", MB_OK | MB_ICONWARNING);
}

void OverlayWindow::Copy_to_clipboard_and_close() {
    if (resources_ == nullptr || !resources_->base_capture.Is_valid()) {
        return;
    }
    core::RectPx const &selection = controller_.State().final_selection;
    if (selection.Is_empty()) {
        return;
    }

    GdiCaptureResult cropped{};
    bool const copied_to_clipboard = Build_rendered_selection_capture(cropped) &&
                                     Copy_capture_to_clipboard(cropped, primary_hwnd_);
    cropped.Free();
    if (!copied_to_clipboard) {
        // Never close silently with nothing on the clipboard.
        Show_warning_box(kCopyToClipboardFailedMessage);
        Destroy();
        return;
    }

    if (events_) {
        events_->On_selection_copied_to_clipboard(Selection_screen_rect(),
                                                  controller_.State().selection_window);
    }
    Destroy();
}

void OverlayWindow::Pin_to_desktop_and_close() {
    if (resources_ == nullptr || !resources_->base_capture.Is_valid()) {
        return;
    }
    if (controller_.State().final_selection.Is_empty()) {
        return;
    }

    GdiCaptureResult cropped{};
    if (!Build_rendered_selection_capture(cropped)) {
        Show_warning_box(kPinToDesktopFailedMessage);
        return;
    }

    bool const pinned = events_ != nullptr && events_->On_selection_pinned_to_desktop(
                                                  Selection_screen_rect(), cropped);
    if (pinned) {
        Destroy();
        return;
    }

    cropped.Free();
    Show_warning_box(kPinToDesktopFailedMessage);
}

LRESULT OverlayWindow::On_paint(HWND hwnd) {
    GREENFLAME_PROFILE_FUNCTION();

#if defined(GREENFLAME_LOG)
    LARGE_INTEGER paint_start{};
    (void)QueryPerformanceCounter(&paint_start);
#endif
    PAINTSTRUCT paint{};
    HDC const hdc = BeginPaint(hwnd, &paint);
    if (!hdc) {
        return 0;
    }
    // One paint draws every window: the others need no WM_PAINT of their own.
    for (OverlaySurface const &surface : surfaces_) {
        if (surface.hwnd != nullptr && surface.hwnd != hwnd) {
            (void)ValidateRect(surface.hwnd, nullptr);
        }
    }
    if (closing_ || Presentation_paused()) {
        // Locked or display off: DWM takes no frames, so a paint would only wait out
        // its timeout. Set_presentation_paused repaints on the way back.
        EndPaint(hwnd, &paint);
        return 0;
    }

    Catch_up_timed_visuals();

    auto const &s = controller_.State();

    bool const help_was_visible = hotkey_help_overlay_.Is_visible();
    hotkey_help_overlay_.Hide_if_selection_unstable(Is_selection_stable_for_help());
    if (help_was_visible != hotkey_help_overlay_.Is_visible()) {
        Update_selected_annotation_marquee_timer();
        Update_caret_blink_timer();
    }

    Refresh_property_pill_layout();
    if (swatch_strip_.visible) {
        Refresh_swatch_strip_layout();
    }
    if (font_dropdown_.model.Is_open()) {
        Refresh_font_dropdown_layout();
    }

    std::vector<core::RectPx> const monitor_client_rects =
        core::Monitor_rects_in_client(s.cached_monitors, Desktop_origin_px());

    core::PointPx cursor = Cursor_client_px();
    last_painted_cursor_px_ = cursor;
    bool const snap_enabled = (GetKeyState(VK_MENU) & 0x8000) == 0;
    bool const crosshair_mode = s.final_selection.Is_empty() && !s.dragging &&
                                !s.handle_dragging && !s.modifier_preview;
    if (crosshair_mode && snap_enabled) {
        cursor = core::Snap_point_to_fullscreen_crosshair_edges(
            cursor, s.vertical_edges, s.horizontal_edges, kSnapThresholdPx);
        core::RectPx const desktop = Desktop_rect_screen();
        if (cursor.x >= desktop.Width()) cursor.x = desktop.Width() - 1;
        if (cursor.y >= desktop.Height()) cursor.y = desktop.Height() - 1;
    }

    std::vector<IOverlayButton *> btn_ptrs;
    btn_ptrs.reserve(toolbar_buttons_.size());
    for (auto const &u : toolbar_buttons_) {
        btn_ptrs.push_back(u.button.get());
    }

    // Build per-button D2D glyph pointers and inline group ids (parallel to btn_ptrs).
    std::vector<ID2D1Bitmap *> btn_glyphs;
    std::vector<uint8_t> btn_inline_groups;
    if (d2d_resources_) {
        btn_glyphs.reserve(toolbar_buttons_.size());
        btn_inline_groups.reserve(toolbar_buttons_.size());
        for (auto const &u : toolbar_buttons_) {
            btn_glyphs.push_back(d2d_resources_->Toolbar_glyph_bitmap(u.glyph));
            btn_inline_groups.push_back(u.inline_group_id);
        }
    }

    // --- D2D render path ---
    if (d2d_resources_) {
        bool const has_committed_full_window_capture =
            s.selection_uses_full_window_capture &&
            resources_->window_capture.has_full_capture &&
            !s.selection_capture_rect_screen.Is_empty();
        bool const has_preview_full_window_capture =
            s.modifier_preview && resources_->window_capture.has_full_capture &&
            !resources_->window_capture.visible_rect_screen.Is_empty();
        // The lifted window capture as drawn; committed highlighters tint it.
        LiftedWindowView lifted_view{};
        if ((has_committed_full_window_capture || has_preview_full_window_capture) &&
            d2d_resources_->lifted_window_capture) {
            lifted_view.bitmap = d2d_resources_->lifted_window_capture.Get();
            if (has_committed_full_window_capture) {
                lifted_view.dest_rect = s.final_selection;
                lifted_view.source_rect = core::RectPx::From_ltrb(
                    s.selection_capture_offset_px.x, s.selection_capture_offset_px.y,
                    s.selection_capture_offset_px.x + s.final_selection.Width(),
                    s.selection_capture_offset_px.y + s.final_selection.Height());
            } else {
                core::PointPx const origin = Desktop_origin_px();
                lifted_view.dest_rect = core::Screen_rect_to_client_rect(
                    resources_->window_capture.visible_rect_screen, origin.x, origin.y);
                lifted_view.source_rect = core::RectPx::From_ltrb(
                    resources_->window_capture.visible_offset_px.x,
                    resources_->window_capture.visible_offset_px.y,
                    resources_->window_capture.visible_offset_px.x +
                        resources_->window_capture.visible_rect_screen.Width(),
                    resources_->window_capture.visible_offset_px.y +
                        resources_->window_capture.visible_rect_screen.Height());
            }
        }
        d2d_resources_->Set_lifted_view(lifted_view);
        // Every path that changes the source also syncs; this catches any other.
        if (!Sync_obfuscates_to_source()) {
            EndPaint(hwnd, &paint);
            return 0;
        }
        if (!d2d_resources_->annotations_valid) {
            GREENFLAME_PROFILE_SCOPE(
                "OverlayWindow::On_paint::Rebuild_annotations_cache");
            std::span<const AnnotationPreviewPatch> preview_patches{};
            if (style_preview_patch_.has_value()) {
                preview_patches =
                    std::span<const AnnotationPreviewPatch>(&*style_preview_patch_, 1u);
            }
            Rebuild_annotations_bitmap(*d2d_resources_, controller_.Annotations(),
                                       preview_patches,
                                       controller_.Editing_annotation_id());
        }
        GdiCaptureResult const &active_desktop = resources_->Active_display_capture();
        if (!d2d_resources_->frozen_valid) {
            GREENFLAME_PROFILE_SCOPE("OverlayWindow::On_paint::Rebuild_frozen_cache");
            Rebuild_frozen_bitmap(*d2d_resources_, s.final_selection,
                                  active_desktop.width, active_desktop.height);
        }

        D2DPaintInput input{};
        core::AnnotationWheelColorPalette wheel_palette_scratch{};
        std::optional<core::TextDraftView> draft_text_view = std::nullopt;
        std::optional<core::Annotation> draft_obfuscate_preview = std::nullopt;
        std::span<const core::AnnotationEditPreview> const edit_previews =
            controller_.Active_annotation_edit_previews();
        input.draft_freehand_points = controller_.Draft_freehand_points();
        input.draft_freehand_style = controller_.Draft_freehand_style();
        // Multi-point freehand drafts render from the split-tail preview below.
        // Materializing their committed-form annotation would smooth the entire
        // stroke again, only to discard it.
        core::Annotation const *paint_draft_annotation =
            !input.draft_freehand_style.has_value() ||
                    input.draft_freehand_points.size() <= 1
                ? controller_.Draft_annotation()
                : nullptr;
        {
            GREENFLAME_PROFILE_SCOPE("OverlayWindow::On_paint::Prepare_input");
            if (core::TextEditController *const text_edit =
                    controller_.Active_text_edit();
                text_edit != nullptr) {
                draft_text_view = text_edit->Build_view();
            }
            if (obfuscate_source_provider_ != nullptr) {
                GREENFLAME_PROFILE_SCOPE(
                    "OverlayWindow::On_paint::Obfuscate_preview_patches");
                std::vector<size_t> const preview_indices =
                    controller_.Active_obfuscate_preview_indices();
                if (preview_indices.empty()) {
                    obfuscate_patch_cache_.Clear();
                } else {
                    bool built = obfuscate_patch_cache_.Update(
                        controller_.Annotations(), preview_indices,
                        *obfuscate_source_provider_,
                        obfuscate_source_provider_->Source_generation());
#if defined(DEBUG) || defined(GREENFLAME_LOG)
                    if (debug_force_patch_failure_) {
                        debug_force_patch_failure_ = false;
                        obfuscate_patch_cache_.Clear();
                        built = false;
                    }
#endif
                    if (!built) {
                        // Fail closed: no stale raster, no fill. Keep the last frame
                        // on screen and close.
                        EndPaint(hwnd, &paint);
                        Post_fail_close(L"an obfuscation preview could not be built.");
                        return 0;
                    }
                }

                if (paint_draft_annotation != nullptr &&
                    std::holds_alternative<core::ObfuscateAnnotation>(
                        paint_draft_annotation->data)) {
                    draft_obfuscate_preview = core::Rebuild_obfuscate_from_source(
                        *paint_draft_annotation, controller_.Annotations(),
                        *obfuscate_source_provider_);
#if defined(DEBUG) || defined(GREENFLAME_LOG)
                    if (debug_force_patch_failure_) {
                        debug_force_patch_failure_ = false;
                        draft_obfuscate_preview.reset();
                    }
#endif
                    if (!draft_obfuscate_preview.has_value()) {
                        // Fail closed, as for an edit's patches: the draft would
                        // otherwise show what it covers in the clear.
                        EndPaint(hwnd, &paint);
                        Post_fail_close(L"an obfuscation preview could not be built.");
                        return 0;
                    }
                    paint_draft_annotation = &*draft_obfuscate_preview;
                }
            }
        }
        input.dragging = s.dragging;
        input.annotation_selection_dragging = s.annotation_selection_dragging;
        input.handle_dragging = s.handle_dragging;
        input.move_dragging = s.move_dragging;
        input.annotation_editing = controller_.Has_active_annotation_edit();
        input.annotation_edit_previews = edit_previews;
        input.modifier_preview = s.modifier_preview;
        if (config_ != nullptr) {
            input.show_selection_size_side_labels =
                config_->show_selection_size_side_labels;
            input.show_selection_size_center_label =
                config_->show_selection_size_center_label;
        }
        input.live_rect = s.live_rect;
        input.annotation_selection_live_rect = s.annotation_selection_live_rect;
        input.final_selection = s.final_selection;
        if (lifted_view.bitmap != nullptr) {
            input.lifted_window_bitmap = lifted_view.bitmap;
            input.lifted_window_dest_rect = lifted_view.dest_rect;
            input.lifted_window_source_rect = lifted_view.source_rect;
            if (!has_committed_full_window_capture) {
                input.live_rect = lifted_view.dest_rect;
            }
        }
        if (has_committed_full_window_capture) {
            input.selection_size_override =
                core::SizePx{s.selection_capture_rect_screen.Width(),
                             s.selection_capture_rect_screen.Height()};
        } else if (has_preview_full_window_capture) {
            input.selection_size_override =
                core::SizePx{resources_->window_capture.capture_rect_screen.Width(),
                             resources_->window_capture.capture_rect_screen.Height()};
        }
        input.show_offscreen_capture_note =
            (has_committed_full_window_capture && s.selection_has_offscreen_capture) ||
            (has_preview_full_window_capture &&
             resources_->window_capture.capture_rect_screen !=
                 resources_->window_capture.visible_rect_screen);
        input.monitor_rects_client =
            std::span<const core::RectPx>(monitor_client_rects);
        input.cursor_client_px = cursor;
        if (s.dragging && !s.live_rect.Is_empty()) {
            input.selection_drag_corner_guide_px = core::PointPx{
                cursor.x >= s.start_px.x ? s.live_rect.right : s.live_rect.left,
                cursor.y >= s.start_px.y ? s.live_rect.bottom : s.live_rect.top,
            };
        }
        input.annotations = controller_.Annotations();
        input.annotation_patches = obfuscate_patch_cache_.Patches();
        input.draft_freehand_smoothing_mode =
            controller_.Draft_freehand_smoothing_mode();
        input.draft_freehand_tip_shape =
            controller_.Active_annotation_tool() == core::AnnotationToolId::Highlighter
                ? core::FreehandTipShape::Square
                : core::FreehandTipShape::Round;
        input.draft_freehand_blit_opacity_percent =
            controller_.Active_annotation_tool() == core::AnnotationToolId::Highlighter
                ? std::clamp(config_ != nullptr
                                 ? config_->highlighter_opacity_percent
                                 : core::kDefaultHighlighterOpacityPercent,
                             core::StrokeStyle::kMinOpacityPercent,
                             core::StrokeStyle::kMaxOpacityPercent)
                : core::StrokeStyle::kMaxOpacityPercent;
        input.selected_annotation_marquee_phase_px =
            selected_annotation_marquee_phase_px_;
        input.selected_annotation_bounds = controller_.Selected_annotation_bounds();
        if (draft_text_view.has_value()) {
            input.draft_text_annotation = draft_text_view->annotation;
            input.draft_text_selection_rects =
                std::move(draft_text_view->selection_rects);
            input.draft_text_spell_errors = std::move(draft_text_view->spell_errors);
            input.draft_text_caret_rect = draft_text_view->insert_mode
                                              ? draft_text_view->caret_rect
                                              : draft_text_view->overwrite_caret_rect;
            input.draft_text_insert_mode = draft_text_view->insert_mode;
            input.draft_text_blink_visible = caret_blink_visible_;
            // During re-edit, the stored annotation's visual_bounds are stale;
            // track the live draft bounds so the marquee grows with the text.
            if (controller_.Editing_annotation_id().has_value() &&
                draft_text_view->annotation != nullptr) {
                input.selected_annotation_bounds =
                    draft_text_view->annotation->visual_bounds;
            }
        } else if (!input.draft_freehand_style.has_value() ||
                   (input.draft_freehand_points.size() == 1 &&
                    input.draft_freehand_tip_shape != core::FreehandTipShape::Square)) {
            // A one-point brush stroke draws as its committed form. A one-point
            // highlighter stays on the freehand draft path, which multiplies.
            input.draft_annotation = paint_draft_annotation;
        }
        // Suppress selection handles while a text edit is active (consistent with
        // new text annotation creation where no annotation is selected yet).
        if (controller_.Should_show_selected_annotation_handles() &&
            !draft_text_view.has_value()) {
            input.selected_annotation = controller_.Selected_annotation();
            if (!selection_wheel_.visible && !swatch_strip_.visible &&
                !font_dropdown_.model.Is_open()) {
                input.line_rail_preview_px = controller_.Line_rail_preview_point();
                input.highlighted_line_control_point_index =
                    controller_.Highlighted_line_control_point_index();
            }
        }
        input.toolbar_tooltip_text = Hovered_toolbar_tooltip_text();
        input.hovered_toolbar_bounds = Hovered_toolbar_button_bounds();
        input.property_pill =
            property_pill_layout_.visible ? &property_pill_layout_ : nullptr;
        input.property_pill_hovered_item = property_pill_hovered_item_;
        input.swatch_strip = swatch_strip_.visible ? &swatch_strip_.layout : nullptr;
        input.swatch_strip_hovered_item = Effective_swatch_strip_hover();
        input.font_dropdown =
            (font_dropdown_.model.Is_open() && font_dropdown_.layout.visible)
                ? &font_dropdown_.layout
                : nullptr;
        input.show_selection_wheel = selection_wheel_.visible;
        if (selection_wheel_.visible) {
            input.selection_wheel_center_px = selection_wheel_.center;
            input.selection_wheel_colors =
                Selection_wheel_palette(wheel_palette_scratch);
            input.selection_wheel_selected_segment = Selection_wheel_selected_segment();
            input.selection_wheel_hovered_segment = Explicit_selection_wheel_hover();
            input.selection_wheel_has_custom_tabs = !selection_wheel_.is_highlighter;
            input.custom_wheel_hovered_tab = selection_wheel_.hovered_custom_tab;
        }
        input.hovered_line_arrow_cap = hovered_line_arrow_cap_;
        input.line_arrow_cap_clamp_bounds = Desktop_client_bounds();
        input.preset_font_families = Resolve_text_font_families(config_);
        input.eyedropper_active = Is_eyedropper_active();
        input.eyedropper_sampled_color = eyedropper_sampled_color_;
        if (s.handle_dragging && s.resize_handle.has_value()) {
            input.highlight_handle = s.resize_handle;
        } else if (!s.move_dragging && !s.dragging && !s.modifier_preview &&
                   !controller_.Has_active_annotation_gesture() &&
                   !selection_wheel_.visible && !swatch_strip_.visible &&
                   !font_dropdown_.model.Is_open()) {
            input.highlight_handle = last_hover_handle_;
        }
        if (Should_show_brush_cursor_preview()) {
            input.brush_cursor_preview_width_px =
                controller_.Tool_physical_size(*controller_.Active_annotation_tool());
        }
        if (Should_show_square_cursor_preview()) {
            if (controller_.Active_annotation_tool() == core::AnnotationToolId::Line &&
                controller_.Line_arrow_mode() != core::LineArrowMode::None) {
                input.arrow_cursor_preview = ArrowCursorPreview{
                    .width_px = controller_.Tool_physical_size(
                        *controller_.Active_annotation_tool()),
                    .mode = controller_.Line_arrow_mode(),
                };
            } else {
                input.square_cursor_preview_width_px = controller_.Tool_physical_size(
                    *controller_.Active_annotation_tool());
            }
        }
        if (Should_show_text_cursor_preview()) {
            input.text_cursor_preview_style = core::TextAnnotationBaseStyle{
                .color = controller_.Annotation_color(),
                .font_choice = controller_.Text_current_font(),
                .font_family = std::wstring(controller_.Text_current_font_family()),
                .point_size = controller_.Text_point_size(),
            };
        }
        input.toolbar_buttons = std::span<IOverlayButton *const>(btn_ptrs);
        input.toolbar_button_glyphs = std::span<ID2D1Bitmap *const>(btn_glyphs);
        input.toolbar_button_inline_groups =
            std::span<const uint8_t>(btn_inline_groups);

        D2DFrameStatus status = D2DFrameStatus::Ok;
        {
            GREENFLAME_PROFILE_SCOPE("OverlayWindow::On_paint::Paint_d2d_frame");
            status = Paint_d2d_frame(*d2d_resources_, input, active_desktop.width,
                                     active_desktop.height, Active_top_layer(),
                                     kFrameWaitTimeoutMs);
        }
        EndPaint(hwnd, &paint);
#if defined(DEBUG) || defined(GREENFLAME_LOG)
        if (debug_force_device_lost_) {
            debug_force_device_lost_ = false;
            status = D2DFrameStatus::DeviceLost;
        } else if (debug_force_wait_timeouts_ > 0) {
            --debug_force_wait_timeouts_;
            status = D2DFrameStatus::WaitTimedOut;
        }
#endif
        switch (status) {
        case D2DFrameStatus::Ok:
            wait_timeout_streak_ = 0;
#if defined(GREENFLAME_LOG)
            if (gesture_frames_active_ &&
                gesture_frames_.size() < kGestureFrameCapacity) {
                LARGE_INTEGER now{};
                (void)QueryPerformanceCounter(&now);
                // A paint with no input since the last frame that asked for a paint
                // (a timer, a repaint) counts from its own start.
                int64_t const input_qpc = gesture_pending_input_qpc_ != 0
                                              ? gesture_pending_input_qpc_
                                              : paint_start.QuadPart;
                gesture_frames_.push_back(GestureFrame{
                    .end_qpc = now.QuadPart,
                    .input_qpc = input_qpc,
                    .paint_start_qpc = paint_start.QuadPart,
                    .wait_qpc = d2d_resources_->last_frame_wait_qpc,
                });
                gesture_pending_input_qpc_ = 0;
            }
#endif
            break;
        case D2DFrameStatus::DeviceLost:
            Post_fail_close(L"the graphics device was lost.");
            break;
        case D2DFrameStatus::DrawFailed:
            Post_fail_close(L"an obfuscation could not be drawn.");
            break;
        case D2DFrameStatus::WaitTimedOut:
            // Nothing was drawn. Ask again; the GPU may still be busy. A streak means
            // the display stopped taking frames: get out.
            ++wait_timeout_streak_;
            GREENFLAME_LOG_WRITE(
                L"overlay", std::wstring(L"Frame wait timed out after ") +
                                std::to_wstring(kFrameWaitTimeoutMs) +
                                L" ms; frame skipped (" +
                                std::to_wstring(wait_timeout_streak_) + L" in a row)");
            if (wait_timeout_streak_ >= kFrameWaitTimeoutStreak) {
                Post_fail_close(L"the display stopped taking frames.");
            } else {
                Request_repaint();
            }
            break;
        }
        return 0;
    }

    // D2D resources unavailable; ensure paint cycle completes.
    EndPaint(hwnd, &paint);
    return 0;
}

LRESULT OverlayWindow::On_destroy() {
    pending_high_surrogate_ = L'\0';
    Shutdown_wgc_preview_worker();
    Flush_pending_tool_size_config_save();
    Cancel_style_coalesce_break();
    Stop_caret_blink();
    selected_annotation_marquee_phase_px_ = 0;
    selected_annotation_marquee_timer_running_ = false;
    (void)KillTimer(primary_hwnd_, kSelectedAnnotationMarqueeTimerId);
    Cancel_highlighter_straighten_pending();
    mouse_wheel_delta_remainder_ = 0;
    suppress_next_lbutton_up_ = false;
    last_press_on_overlay_ui_ = false;
    last_hover_handle_ = std::nullopt;
    last_painted_cursor_px_ = std::nullopt;
    spell_check_ready_ = false;
    property_pill_layout_ = {};
    property_pill_anchor_.reset();
    property_pill_hovered_item_ = std::nullopt;
    selection_wheel_ = {};
    swatch_strip_ = {};
    font_dropdown_ = {};
    style_preview_patch_ = std::nullopt;
    color_ui_live_text_before_preview_ = std::nullopt;
    hovered_line_arrow_cap_ = std::nullopt;
    eyedropper_origin_ = EyedropperOrigin::None;
    eyedropper_sampled_color_ = core::kDefaultCustomAnnotationColor;
    hotkey_help_overlay_.Hide();
    obfuscate_warning_dialog_.Hide();
    color_picker_dialog_.Hide();
    color_picker_dialog_.Reset_device_resources();
    toolbar_buttons_.clear();
    controller_.Set_text_layout_engine(nullptr);
    controller_.Set_spell_check_service(nullptr);
    controller_.Set_obfuscate_source_provider(nullptr);
    text_layout_engine_.reset();
    spell_check_service_.reset();
    if (d2d_resources_) {
        d2d_resources_->Release_all();
        d2d_resources_.reset();
    }
    resources_->Reset();
    controller_.Reset_for_session({});
    // Every window is gone or going (the primary goes last); WM_NCDESTROY clears
    // primary_hwnd_.
    surfaces_.clear();
    capture_held_ = false;
    fail_close_pending_ = false;
    fail_close_posted_ = false;
    fail_close_reason_.clear();
    close_after_modal_ = false;
    close_after_modal_posted_ = false;
    if (primary_hwnd_ != nullptr) {
        (void)WTSUnRegisterSessionNotification(primary_hwnd_);
    }
    if (display_state_notify_ != nullptr) {
        (void)UnregisterPowerSettingNotification(display_state_notify_);
        display_state_notify_ = nullptr;
    }
    session_locked_ = false;
    display_off_ = false;
    wait_timeout_streak_ = 0;
#if defined(DEBUG) || defined(GREENFLAME_LOG)
    debug_force_device_lost_ = false;
    debug_force_patch_failure_ = false;
    debug_force_wait_timeouts_ = 0;
#endif
    obfuscate_patch_cache_.Clear();
    core::Clear_obfuscate_blur_scratch();
#if defined(GREENFLAME_LOG)
    gesture_frames_active_ = false;
#endif
    if (events_) {
        events_->On_overlay_closed();
    }
    return 0;
}

LRESULT OverlayWindow::On_close() {
    Destroy();
    return 0;
}

void OverlayWindow::Refresh_cursor() {
    if (Is_eyedropper_active()) {
        SetCursor(Cached_standard_cursor(IDC_CROSS));
        return;
    }
    if (font_dropdown_.model.Is_open() || selection_wheel_.visible ||
        swatch_strip_.visible) {
        SetCursor(Cached_standard_cursor(IDC_ARROW));
        return;
    }
    if (obfuscate_warning_dialog_.Is_visible() || color_picker_dialog_.Is_visible()) {
        SetCursor(Cached_standard_cursor(IDC_ARROW));
        return;
    }
    if (hotkey_help_overlay_.Is_visible()) {
        SetCursor(Cached_standard_cursor(IDC_ARROW));
        return;
    }
    core::PointPx const ui_cursor = Cursor_client_px();
    if (property_pill_layout_.visible &&
        property_pill_layout_.bounds.Contains(ui_cursor)) {
        SetCursor(Cached_standard_cursor(IDC_ARROW));
        return;
    }
    if (Hit_test_selected_line_arrow_cap(ui_cursor).has_value()) {
        SetCursor(Cached_standard_cursor(IDC_HAND));
        return;
    }
    if (!toolbar_buttons_.empty()) {
        for (auto const &entry : toolbar_buttons_) {
            if (entry.button != nullptr && entry.button->Hit_test(ui_cursor)) {
                SetCursor(Cached_standard_cursor(IDC_ARROW));
                return;
            }
        }
    }

    auto const &s = controller_.State();
    if (s.move_dragging || controller_.Is_annotation_dragging()) {
        SetCursor(Move_mode_cursor());
        return;
    }
    if (std::optional<core::AnnotationEditHandleKind> const active_handle =
            controller_.Active_annotation_edit_handle();
        active_handle.has_value()) {
        if (std::optional<core::SelectionHandle> const selection_handle =
                Selection_handle_for_active_annotation_edit(*active_handle);
            selection_handle.has_value()) {
            SetCursor(Cursor_for_handle(*selection_handle));
        } else {
            SetCursor(Load_annotation_tool_cursor(hinstance_));
        }
        return;
    }
    if (controller_.Has_active_text_edit()) {
        SetCursor(Cached_standard_cursor(IDC_IBEAM));
        return;
    }
    if (controller_.Has_active_annotation_gesture()) {
        SetCursor(Load_annotation_tool_cursor(hinstance_));
        return;
    }
    if (s.handle_dragging && s.resize_handle.has_value()) {
        SetCursor(Cursor_for_handle(*s.resize_handle));
        return;
    }
    if (s.modifier_preview) {
        SetCursor(Cached_standard_cursor(IDC_ARROW));
        return;
    }
    if (!s.final_selection.Is_empty() && !s.dragging) {
        core::PointPx const cursor = Cursor_client_px();
        std::optional<core::SelectionHandle> hit =
            core::Hit_test_border_zone(s.final_selection, cursor);
        if (hit.has_value()) {
            SetCursor(Cursor_for_handle(*hit));
            return;
        }
        if (controller_.Line_rail_preview_point().has_value()) {
            SetCursor(Load_annotation_tool_cursor(hinstance_));
            return;
        }
        if (std::optional<core::AnnotationEditTarget> const edit_target =
                controller_.Selected_annotation_edit_target_at(cursor);
            edit_target.has_value()) {
            if (std::optional<core::SelectionHandle> const selection_handle =
                    Selection_handle_for_annotation_edit_target(edit_target->kind);
                selection_handle.has_value()) {
                SetCursor(Cursor_for_handle(*selection_handle));
                return;
            }
            if (edit_target->kind == core::AnnotationEditTargetKind::LineStartHandle ||
                edit_target->kind == core::AnnotationEditTargetKind::LineEndHandle ||
                edit_target->kind ==
                    core::AnnotationEditTargetKind::LineControlPointHandle ||
                edit_target->kind ==
                    core::AnnotationEditTargetKind::FreehandStrokeStartHandle ||
                edit_target->kind ==
                    core::AnnotationEditTargetKind::FreehandStrokeEndHandle) {
                SetCursor(Load_annotation_tool_cursor(hinstance_));
                return;
            }
            if (edit_target->kind == core::AnnotationEditTargetKind::Body &&
                controller_.Selected_annotation_count() == 1) {
                core::Annotation const *const ann = controller_.Selected_annotation();
                // The I-beam belongs on the selected text only.
                if (ann != nullptr && ann->id == edit_target->annotation_id &&
                    std::holds_alternative<core::TextAnnotation>(ann->data)) {
                    SetCursor(Cached_standard_cursor(IDC_IBEAM));
                    return;
                }
            }
        }
        std::optional<core::AnnotationToolId> const active_tool =
            controller_.Active_annotation_tool();
        if (!active_tool.has_value()) {
            SetCursor(Cached_standard_cursor(IDC_ARROW));
            return;
        }
        if (*active_tool == core::AnnotationToolId::Freehand ||
            *active_tool == core::AnnotationToolId::Highlighter ||
            *active_tool == core::AnnotationToolId::Line ||
            *active_tool == core::AnnotationToolId::Rectangle ||
            *active_tool == core::AnnotationToolId::FilledRectangle ||
            *active_tool == core::AnnotationToolId::Ellipse ||
            *active_tool == core::AnnotationToolId::FilledEllipse ||
            *active_tool == core::AnnotationToolId::Obfuscate) {
            SetCursor(Load_annotation_tool_cursor(hinstance_));
        } else if (*active_tool == core::AnnotationToolId::Text) {
            SetCursor(Cached_standard_cursor(IDC_IBEAM));
        } else {
            SetCursor(Cached_standard_cursor(IDC_ARROW));
        }
        return;
    }
    if (controller_.Active_annotation_tool() == core::AnnotationToolId::Text) {
        SetCursor(Cached_standard_cursor(IDC_IBEAM));
        return;
    }
    SetCursor(Cached_standard_cursor(IDC_CROSS));
}

LRESULT OverlayWindow::On_set_cursor(HWND hwnd, WPARAM wparam, LPARAM lparam) {
    if (LOWORD(lparam) != HTCLIENT) {
        return DefWindowProcW(hwnd, WM_SETCURSOR, wparam, lparam);
    }
    Refresh_cursor();
    return TRUE;
}

} // namespace greenflame
