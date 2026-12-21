#pragma once

#include "greenflame_core/app_services.h"
#include "win/gdi_capture.h"

namespace greenflame {

// Reusable D3D11 + WinRT device state for repeated WGC window captures on one thread
// (for example, Ctrl-hover previews on a dedicated worker thread).
struct WgcDeviceCache final {
    Microsoft::WRL::ComPtr<ID3D11Device> d3d_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3d_context;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrt_device{
        nullptr};

    void Reset() noexcept {
        winrt_device = nullptr;
        d3d_context.Reset();
        d3d_device.Reset();
    }
};

[[nodiscard]] core::CaptureSaveResult Capture_window_with_wgc(
    HWND hwnd, core::RectPx window_rect_screen, GdiCaptureResult &capture_out,
    WgcDeviceCache *device_cache = nullptr, HANDLE cancel_event = nullptr);

} // namespace greenflame
