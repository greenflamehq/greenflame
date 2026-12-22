#include "greenflame/win/d2d_overlay_resources.h"

#include "greenflame/win/d2d_draw_helpers.h"
#include "greenflame_core/overlay_controller.h"
#include "win/ui_palette.h"

namespace greenflame {

namespace {

constexpr float kStrokeMiterLimit = 10.f;
constexpr float kDimTextFormatSizePt = 12.f;
constexpr float kCenterTextFormatSizePt = 27.f;
constexpr float kHintTextFormatSizePt = 12.f;
constexpr size_t kTextWheelHueStopCount = 7;
constexpr float kTextWheelHuePositionDivisor =
    static_cast<float>(kTextWheelHueStopCount - 1);
constexpr UINT32 kCheckerCellPx = 8;
constexpr UINT32 kCheckerBitmapPx = kCheckerCellPx * 2;
constexpr UINT32 kMagnifierCheckerCellPx = 16;
constexpr UINT32 kMagnifierCheckerBitmapPx = kMagnifierCheckerCellPx * 2;
constexpr float kMagnifierClipRadiusPx = 128.f;
constexpr UINT32 kOpaqueAlphaMask = 0xFF000000u;
constexpr UINT32 kMarqueePatternLengthPx = 8;
constexpr UINT32 kMarqueeBlackPixel = 0xFF000000u;
constexpr UINT32 kMarqueeGrayPixel = 0xFFBBBBBBu;
constexpr UINT32 kMarqueeWhitePixel = 0xFFFFFFFFu;
constexpr int kBytesPerPixel = 4;

// Convert an OverlayButtonGlyph alpha mask (single-channel, row-major) into an
// A8_UNORM D2D bitmap and store it in out_bitmap.
// D2D FillOpacityMask requires DXGI_FORMAT_A8_UNORM; any other format puts the
// render target into an error state and silently drops all subsequent draw calls.
// Returns false if the glyph is null/invalid or the upload fails.
[[nodiscard]] bool Upload_glyph(ID2D1RenderTarget *rt, OverlayButtonGlyph const *glyph,
                                Microsoft::WRL::ComPtr<ID2D1Bitmap> &out_bitmap) {
    if (!glyph || !glyph->Is_valid()) {
        out_bitmap.Reset();
        return true; // skip silently — caller may not provide all glyphs
    }

    int const w = glyph->width;
    int const h = glyph->height;

    D2D1_BITMAP_PROPERTIES props{};
    props.pixelFormat.format = DXGI_FORMAT_A8_UNORM;
    props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    float const dpi = Render_target_dpi(rt);
    props.dpiX = dpi;
    props.dpiY = dpi;

    UINT32 const row_bytes = static_cast<UINT32>(w); // 1 byte per pixel
    HRESULT const hr =
        rt->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)),
                         glyph->alpha_mask.data(), row_bytes, props,
                         out_bitmap.ReleaseAndGetAddressOf());
    return SUCCEEDED(hr);
}

[[nodiscard]] bool
Upload_capture_bitmap(ID2D1RenderTarget *hwnd_rt, GdiCaptureResult const &cap,
                      float target_dpi,
                      Microsoft::WRL::ComPtr<ID2D1Bitmap> &out_bitmap) {
    if (hwnd_rt == nullptr || !cap.Is_valid()) {
        return false;
    }

    int const width = cap.width;
    int const height = cap.height;
    int const row_bytes =
        width > 0 && width <= (std::numeric_limits<int>::max() / kBytesPerPixel)
            ? width * kBytesPerPixel
            : 0;
    if (row_bytes <= 0 || height <= 0) {
        return false;
    }

    D2D1_BITMAP_PROPERTIES props{};
    props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
    props.dpiX = target_dpi;
    props.dpiY = target_dpi;

    // Fast path: top-down 32bpp BI_RGB DIB section can upload straight from bmBits
    // without allocating a desktop-sized temporary buffer or calling GetDIBits.
    DIBSECTION dib{};
    if (GetObjectW(cap.bitmap, sizeof(dib), &dib) == sizeof(dib) &&
        dib.dsBm.bmBits != nullptr && dib.dsBm.bmWidth == width &&
        dib.dsBm.bmHeight == height && dib.dsBm.bmBitsPixel == 32 &&
        dib.dsBmih.biCompression == BI_RGB && dib.dsBmih.biHeight < 0 &&
        dib.dsBm.bmWidthBytes >= row_bytes) {
        (void)GdiFlush();
        HRESULT const hr = hwnd_rt->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height)),
            dib.dsBm.bmBits, static_cast<UINT32>(dib.dsBm.bmWidthBytes), props,
            out_bitmap.ReleaseAndGetAddressOf());
        if (SUCCEEDED(hr)) {
            return true;
        }
    }

    size_t const row_bytes_size = static_cast<size_t>(row_bytes);
    size_t const height_size = static_cast<size_t>(height);
    if (height_size > std::numeric_limits<size_t>::max() / row_bytes_size) {
        return false;
    }
    size_t const pixel_byte_count = row_bytes_size * height_size;

    std::vector<uint8_t> pixels = {};
    try {
        pixels.resize(pixel_byte_count);
    } catch (std::bad_alloc const &) {
        return false;
    }
    BITMAPINFOHEADER bmi{};
    bmi.biSize = sizeof(bmi);
    bmi.biWidth = width;
    bmi.biHeight = -height;
    bmi.biPlanes = 1;
    bmi.biBitCount = 32;
    bmi.biCompression = BI_RGB;

    HDC screen_dc = GetDC(nullptr);
    if (screen_dc == nullptr) {
        return false;
    }
    int const lines =
        GetDIBits(screen_dc, cap.bitmap, 0, static_cast<UINT>(height), pixels.data(),
                  reinterpret_cast<BITMAPINFO *>(&bmi), DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen_dc);
    if (lines != height) {
        return false;
    }

    HRESULT const hr = hwnd_rt->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height)),
        pixels.data(), static_cast<UINT32>(row_bytes), props,
        out_bitmap.ReleaseAndGetAddressOf());
    return SUCCEEDED(hr);
}

} // namespace

bool D2DOverlayResources::Initialize_factory() {
    HRESULT hr = D2D1CreateFactory(
        D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr,
        reinterpret_cast<void **>(factory.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) {
        return false;
    }

    hr = DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown **>(dwrite_factory.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) {
        return false;
    }

    (void)factory->CreateEllipseGeometry(
        D2D1::Ellipse(D2D1::Point2F(kMagnifierClipRadiusPx, kMagnifierClipRadiusPx),
                      kMagnifierClipRadiusPx, kMagnifierClipRadiusPx),
        magnifier_clip_geometry.ReleaseAndGetAddressOf());
    return true;
}

void D2DOverlayResources::Set_target_dpi(float dpi) noexcept {
    target_dpi = dpi > 0.f ? dpi : kDefaultTargetDpi;
}

float D2DOverlayResources::Target_dpi() const noexcept { return target_dpi; }

bool D2DOverlayResources::Create_device(IDXGIAdapter *adapter,
                                        D3D_DRIVER_TYPE driver_type) {
    if (!factory) {
        return false;
    }

    // 1. D3D11 device. BGRA support is required for D2D interop. A non-null
    // adapter requires D3D_DRIVER_TYPE_UNKNOWN (anything else is E_INVALIDARG).
    UINT device_flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(_DEBUG)
    // Debug layer is best-effort: silently fall back if SDK layers are missing.
    device_flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    constexpr std::array<D3D_FEATURE_LEVEL, 4> feature_levels = {{
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    }};
    HRESULT hr = D3D11CreateDevice(
        adapter, driver_type, nullptr, device_flags, feature_levels.data(),
        static_cast<UINT>(feature_levels.size()), D3D11_SDK_VERSION,
        d3d_device.ReleaseAndGetAddressOf(), nullptr, nullptr);
#if defined(_DEBUG)
    if (FAILED(hr) && (device_flags & D3D11_CREATE_DEVICE_DEBUG) != 0) {
        device_flags &= ~static_cast<UINT>(D3D11_CREATE_DEVICE_DEBUG);
        hr = D3D11CreateDevice(
            adapter, driver_type, nullptr, device_flags, feature_levels.data(),
            static_cast<UINT>(feature_levels.size()), D3D11_SDK_VERSION,
            d3d_device.ReleaseAndGetAddressOf(), nullptr, nullptr);
    }
#endif
    if (FAILED(hr)) {
        return false;
    }

    // 2. D2D device + device context backed by the same D3D11 device. The
    // device context becomes the new "hwnd_rt": every Draw_* helper, brush
    // creator, and offscreen-RT factory in this file already takes an
    // ID2D1RenderTarget* (or ID2D1DeviceContext*), so swapping the concrete
    // type here is the entire ripple.
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
    hr = d3d_device.As(&dxgi_device);
    if (FAILED(hr)) {
        return false;
    }
    hr = factory->CreateDevice(dxgi_device.Get(), d2d_device.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }
    hr = d2d_device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,
                                         hwnd_rt.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }
    hwnd_rt->SetDpi(Target_dpi(), Target_dpi());
    hwnd_rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // 3. Effects shared with the rest of the pipeline (multiply for highlighter
    // tinting, source-over composite for the highlighter base).
    multiply_effect.Reset();
    base_composite_effect.Reset();
    lifted_transform_effect.Reset();
    lifted_crop_effect.Reset();
    lifted_base_effect.Reset();
    Microsoft::WRL::ComPtr<ID2D1Effect> effect;
    if (SUCCEEDED(hwnd_rt->CreateEffect(CLSID_D2D1ArithmeticComposite, &effect))) {
        // k1=1, k2=k3=k4=0 → O = I1 * I2 (premultiplied multiply).
        D2D1_VECTOR_4F const coeffs = {1.0f, 0.0f, 0.0f, 0.0f};
        (void)effect->SetValue(D2D1_ARITHMETICCOMPOSITE_PROP_COEFFICIENTS, coeffs);
        multiply_effect = std::move(effect);
    }
    if (SUCCEEDED(hwnd_rt->CreateEffect(
            CLSID_D2D1Composite, base_composite_effect.ReleaseAndGetAddressOf()))) {
        // SOURCE_OVER: composite committed annotations on top of the screenshot
        // to form the highlighter multiply base.
    }
    Microsoft::WRL::ComPtr<ID2D1Effect> transform;
    Microsoft::WRL::ComPtr<ID2D1Effect> crop;
    Microsoft::WRL::ComPtr<ID2D1Effect> composite;
    if (SUCCEEDED(hwnd_rt->CreateEffect(CLSID_D2D12DAffineTransform, &transform)) &&
        SUCCEEDED(hwnd_rt->CreateEffect(CLSID_D2D1Crop, &crop)) &&
        SUCCEEDED(hwnd_rt->CreateEffect(CLSID_D2D1Composite, &composite))) {
        // Whole-pixel moves only: nearest neighbor keeps the capture's pixels exact.
        (void)transform->SetValue(
            D2D1_2DAFFINETRANSFORM_PROP_INTERPOLATION_MODE,
            D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        crop->SetInputEffect(0, transform.Get());
        composite->SetInputEffect(1, crop.Get());
        lifted_transform_effect = std::move(transform);
        lifted_crop_effect = std::move(crop);
        lifted_base_effect = std::move(composite);
    }
    return true;
}

bool D2DOverlayResources::Create_hwnd_rt(HWND hwnd, int width, int height,
                                         IDXGIAdapter *adapter) {
    // A window holds one swap chain at a time: drop the old targets first.
    Release_targets();
    if (!Create_device(adapter, adapter != nullptr ? D3D_DRIVER_TYPE_UNKNOWN
                                                   : D3D_DRIVER_TYPE_HARDWARE)) {
        return false;
    }
    return Add_swap_chain_target(hwnd, core::RectPx::From_ltrb(0, 0, width, height));
}

bool D2DOverlayResources::Add_swap_chain_target(HWND hwnd, core::RectPx rect_client) {
    if (!d3d_device || !hwnd_rt || rect_client.Is_empty()) {
        return false;
    }
    D2DSurfaceTarget target{};
    target.rect_client = rect_client;

    // Reach the DXGI factory through the device. Going through the device's
    // adapter (rather than CreateDXGIFactory*) is the documented requirement
    // for swap chains that share the same device.
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
    HRESULT hr = d3d_device.As(&dxgi_device);
    if (FAILED(hr)) {
        return false;
    }
    Microsoft::WRL::ComPtr<IDXGIAdapter> dxgi_adapter;
    hr = dxgi_device->GetAdapter(dxgi_adapter.GetAddressOf());
    if (FAILED(hr)) {
        return false;
    }
    Microsoft::WRL::ComPtr<IDXGIFactory2> dxgi_factory;
    hr = dxgi_adapter->GetParent(IID_PPV_ARGS(dxgi_factory.GetAddressOf()));
    if (FAILED(hr)) {
        return false;
    }

    // Flip-discard swap chain with a frame-latency waitable. SCALING_STRETCH
    // tolerates transient size mismatches between WM_SIZE and ResizeBuffers; the
    // overlay window is fullscreen-borderless and does not perform live resizes,
    // so the visual difference vs. SCALING_NONE is irrelevant here.
    DXGI_SWAP_CHAIN_DESC1 sc_desc{};
    sc_desc.Width = static_cast<UINT>(rect_client.Width());
    sc_desc.Height = static_cast<UINT>(rect_client.Height());
    sc_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sc_desc.Stereo = FALSE;
    sc_desc.SampleDesc.Count = 1;
    sc_desc.SampleDesc.Quality = 0;
    sc_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sc_desc.BufferCount = 2;
    sc_desc.Scaling = DXGI_SCALING_STRETCH;
    sc_desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sc_desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    sc_desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    Microsoft::WRL::ComPtr<IDXGISwapChain1> sc1;
    hr = dxgi_factory->CreateSwapChainForHwnd(d3d_device.Get(), hwnd, &sc_desc, nullptr,
                                              nullptr, sc1.GetAddressOf());
    if (FAILED(hr)) {
        return false;
    }
    // Alt+Enter must not flip the overlay into exclusive fullscreen.
    (void)dxgi_factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    hr = sc1.As(&target.swap_chain);
    if (FAILED(hr)) {
        return false;
    }
    // Latency 1: Paint blocks on the waitable until DWM has consumed the prior
    // frame, then produces exactly one new frame. Replaces the implicit
    // backpressure that Present() used to apply via PrepareWindowedBltPresent.
    (void)target.swap_chain->SetMaximumFrameLatency(1);
    target.frame_latency_waitable = target.swap_chain->GetFrameLatencyWaitableObject();
    // A failure below must not leave the waitable open.
    auto const fail = [&target]() {
        if (target.frame_latency_waitable != nullptr) {
            CloseHandle(target.frame_latency_waitable);
            target.frame_latency_waitable = nullptr;
        }
        return false;
    };

    // Wrap the back buffer surface as an ID2D1Bitmap1 marked TARGET. With
    // BufferCount == 2 + FLIP_DISCARD the same DXGI surface object is reused
    // across Present() calls, so a single CreateBitmapFromDxgiSurface call at
    // setup is sufficient — no per-frame rebind required.
    Microsoft::WRL::ComPtr<IDXGISurface> back_surface;
    hr = target.swap_chain->GetBuffer(0, IID_PPV_ARGS(back_surface.GetAddressOf()));
    if (FAILED(hr)) {
        return fail();
    }
    D2D1_BITMAP_PROPERTIES1 bp{};
    bp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    bp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
    bp.dpiX = Target_dpi();
    bp.dpiY = Target_dpi();
    bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    hr = hwnd_rt->CreateBitmapFromDxgiSurface(back_surface.Get(), &bp,
                                              target.bitmap.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return fail();
    }
    hwnd_rt->SetTarget(target.bitmap.Get());
    targets.push_back(std::move(target));
    return true;
}

bool D2DOverlayResources::Add_offscreen_target(core::RectPx rect_client) {
    if (!hwnd_rt || rect_client.Is_empty()) {
        return false;
    }
    D2DSurfaceTarget target{};
    target.rect_client = rect_client;
    // Same format and alpha mode as the swap-chain back buffer, without
    // CANNOT_DRAW so the render benchmark can copy it out for a pixel dump.
    D2D1_BITMAP_PROPERTIES1 bp{};
    bp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    bp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
    bp.dpiX = Target_dpi();
    bp.dpiY = Target_dpi();
    bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
    HRESULT const hr =
        hwnd_rt->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(rect_client.Width()),
                                          static_cast<UINT32>(rect_client.Height())),
                              nullptr, 0, bp, target.bitmap.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }
    hwnd_rt->SetTarget(target.bitmap.Get());
    targets.push_back(std::move(target));
    return true;
}

void D2DOverlayResources::Release_targets() noexcept {
    if (hwnd_rt) {
        hwnd_rt->SetTarget(nullptr);
    }
    for (D2DSurfaceTarget &target : targets) {
        target.bitmap.Reset();
        if (target.frame_latency_waitable != nullptr) {
            CloseHandle(target.frame_latency_waitable);
            target.frame_latency_waitable = nullptr;
        }
        target.swap_chain.Reset();
    }
    targets.clear();
    last_frame_snapshot = {};
}

void D2DOverlayResources::Clear_effect_inputs() noexcept {
    if (multiply_effect) {
        multiply_effect->SetInput(0, nullptr);
        multiply_effect->SetInput(1, nullptr);
    }
    if (base_composite_effect) {
        base_composite_effect->SetInput(0, nullptr);
        base_composite_effect->SetInput(1, nullptr);
    }
    if (lifted_transform_effect) {
        lifted_transform_effect->SetInput(0, nullptr);
    }
    if (lifted_base_effect) {
        lifted_base_effect->SetInput(0, nullptr);
    }
}

bool D2DOverlayResources::Upload_screenshot(GdiCaptureResult const &cap) {
    // Highlighters below an edit multiply onto the screenshot.
    Clear_effect_inputs();
    edit_cache = {};
    highlighter_masks.clear();
    bool const ok = Upload_capture_bitmap(hwnd_rt.Get(), cap, Target_dpi(), screenshot);
    if (ok) {
        ++screenshot_generation;
    }
    return ok;
}

void D2DOverlayResources::Set_lifted_view(LiftedWindowView const &view) noexcept {
    if (view != lifted_view) {
        lifted_view = view;
        annotations_valid = false;
        frozen_valid = false;
        // Highlighters below an edit tint the lifted window.
        edit_cache = {};
    }
}

// A new or cleared capture may reuse the old one's address, so the view drops it and
// annotations drawn over it are rebuilt.
bool D2DOverlayResources::Upload_lifted_window_capture(GdiCaptureResult const &cap) {
    Clear_effect_inputs();
    Set_lifted_view({});
    return Upload_capture_bitmap(hwnd_rt.Get(), cap, Target_dpi(),
                                 lifted_window_capture);
}

void D2DOverlayResources::Clear_lifted_window_capture() noexcept {
    Clear_effect_inputs();
    Set_lifted_view({});
    lifted_window_capture.Reset();
}

bool D2DOverlayResources::Create_shared_resources() {
    if (!hwnd_rt || !dwrite_factory) {
        return false;
    }

    HRESULT hr = hwnd_rt->CreateSolidColorBrush(D2D1::ColorF(1.f, 1.f, 1.f),
                                                solid_brush.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }

    // Round cap style: for freehand strokes and lines.
    {
        D2D1_STROKE_STYLE_PROPERTIES props{};
        props.startCap = D2D1_CAP_STYLE_ROUND;
        props.endCap = D2D1_CAP_STYLE_ROUND;
        props.dashCap = D2D1_CAP_STYLE_ROUND;
        props.lineJoin = D2D1_LINE_JOIN_ROUND;
        props.miterLimit = kStrokeMiterLimit;
        props.dashStyle = D2D1_DASH_STYLE_SOLID;
        hr = factory->CreateStrokeStyle(props, nullptr, 0,
                                        round_cap_style.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    // Flat cap style: for rectangle outlines.
    {
        D2D1_STROKE_STYLE_PROPERTIES props{};
        props.startCap = D2D1_CAP_STYLE_FLAT;
        props.endCap = D2D1_CAP_STYLE_FLAT;
        props.dashCap = D2D1_CAP_STYLE_FLAT;
        props.lineJoin = D2D1_LINE_JOIN_MITER;
        props.miterLimit = kStrokeMiterLimit;
        props.dashStyle = D2D1_DASH_STYLE_SOLID;
        hr = factory->CreateStrokeStyle(props, nullptr, 0,
                                        flat_cap_style.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    // Dashed style: for selection border (4-on 3-off in DIPs at stroke width 1).
    {
        D2D1_STROKE_STYLE_PROPERTIES props{};
        props.startCap = D2D1_CAP_STYLE_FLAT;
        props.endCap = D2D1_CAP_STYLE_FLAT;
        props.dashCap = D2D1_CAP_STYLE_FLAT;
        props.lineJoin = D2D1_LINE_JOIN_MITER;
        props.miterLimit = kStrokeMiterLimit;
        props.dashStyle = D2D1_DASH_STYLE_CUSTOM;
        props.dashOffset = 0.f;
        float const dashes[] = {kBorderDashOnPx, kBorderDashOffPx};
        hr = factory->CreateStrokeStyle(props, dashes, 2,
                                        dashed_style.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    // Crosshair stipple brush: 2x2 bitmap, kBorderColor on the diagonal,
    // transparent off-diagonal, wrapped on both axes.
    //
    // Renders the same 1-on/1-off dotted crosshair the GDI overlay used to draw,
    // but with no per-frame dash tessellation. A 1px-wide vertical FillRectangle
    // (or 1px-tall horizontal one) sampled with EXTEND_MODE_WRAP produces an
    // alternating opaque/transparent column (or row) regardless of the cursor's
    // parity, since both diagonals of the 2x2 cell carry the same opaque pixel.
    {
        constexpr UINT32 stipple_size = 2;
        // BGRA8 premultiplied: kBorderColor with A=255. Memory order is B, G, R, A;
        // on little-endian that packs into the UINT32 as 0xAA RR GG BB. Transposing
        // R and B once rendered the crosshair cyan-green.
        static_assert(Channel_to_byte(kBorderColor.r) == kBrandGreenRed &&
                          Channel_to_byte(kBorderColor.g) == kBrandGreenGreen &&
                          Channel_to_byte(kBorderColor.b) == kBrandGreenBlue,
                      "stipple uses kBrandGreen*; keep it equal to kBorderColor");
        constexpr UINT32 opaque = 0xFF000000u |
                                  (static_cast<UINT32>(kBrandGreenRed) << 16u) |
                                  (static_cast<UINT32>(kBrandGreenGreen) << 8u) |
                                  static_cast<UINT32>(kBrandGreenBlue);
        constexpr UINT32 transparent = 0x00000000u;
        std::array<UINT32, static_cast<size_t>(stipple_size) * stipple_size> const
            pixels = {{
                opaque,
                transparent,
                transparent,
                opaque,
            }};

        D2D1_BITMAP_PROPERTIES bmp_props{};
        bmp_props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        bmp_props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
        float const dpi = Target_dpi();
        bmp_props.dpiX = dpi;
        bmp_props.dpiY = dpi;

        Microsoft::WRL::ComPtr<ID2D1Bitmap> stipple_bmp;
        hr = hwnd_rt->CreateBitmap(D2D1::SizeU(stipple_size, stipple_size),
                                   pixels.data(),
                                   static_cast<UINT32>(stipple_size * sizeof(UINT32)),
                                   bmp_props, stipple_bmp.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }

        D2D1_BITMAP_BRUSH_PROPERTIES const brush_props = D2D1::BitmapBrushProperties(
            D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP,
            D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        hr = hwnd_rt->CreateBitmapBrush(
            stipple_bmp.Get(), brush_props,
            crosshair_stipple_brush.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    // Text formats.
    // GDI used CreateFontW with positive cell-height values (14, 36, 16 px).
    // These point sizes preserve the historical overlay proportions; the
    // render target DPI is handled separately by the target_dpi seam above.
    hr = dwrite_factory->CreateTextFormat(
        L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, kDimTextFormatSizePt, L"",
        text_dim.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }

    hr = dwrite_factory->CreateTextFormat(
        L"Segoe UI Black", nullptr, DWRITE_FONT_WEIGHT_BLACK, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, kCenterTextFormatSizePt, L"",
        text_center.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }

    hr = dwrite_factory->CreateTextFormat(
        L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, kHintTextFormatSizePt, L"",
        text_hint.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }

    {
        std::array<D2D1_COLOR_F, kTextWheelHueStopCount> const stop_colors = {{
            D2D1::ColorF(1.f, 0.f, 0.f), // Red
            D2D1::ColorF(1.f, 1.f, 0.f), // Yellow
            D2D1::ColorF(0.f, 1.f, 0.f), // Green
            D2D1::ColorF(0.f, 1.f, 1.f), // Cyan
            D2D1::ColorF(0.f, 0.f, 1.f), // Blue
            D2D1::ColorF(1.f, 0.f, 1.f), // Magenta
            D2D1::ColorF(1.f, 0.f, 0.f), // Red (wrap)
        }};
        std::array<D2D1_GRADIENT_STOP, kTextWheelHueStopCount> stops{};
        for (size_t index = 0; index < stop_colors.size(); ++index) {
            stops[index].position =
                static_cast<float>(index) / kTextWheelHuePositionDivisor;
            stops[index].color = stop_colors[index];
        }
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stop_coll;
        hr = hwnd_rt->CreateGradientStopCollection(stops.data(),
                                                   static_cast<UINT32>(stops.size()),
                                                   stop_coll.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
        hr = hwnd_rt->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.f, 0.f),
                                                D2D1::Point2F(1.f, 0.f)),
            stop_coll.Get(), text_wheel_hue_brush.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    // Checker brush for highlighter opacity ring segments.
    // 16×16 bitmap (two 8×8 cells): TL=dark, TR=light, BL=light, BR=dark.
    {
        constexpr UINT32 dark_color = 0xFF666666u;  // 0xAARRGGBB: opaque mid-dark grey
        constexpr UINT32 light_color = 0xFF999999u; // 0xAARRGGBB: opaque mid-light grey
        std::array<UINT32, static_cast<size_t>(kCheckerBitmapPx) * kCheckerBitmapPx>
            pixels{};
        for (UINT32 y = 0; y < kCheckerBitmapPx; ++y) {
            for (UINT32 x = 0; x < kCheckerBitmapPx; ++x) {
                bool const left_half = x < kCheckerCellPx;
                bool const top_half = y < kCheckerCellPx;
                pixels[y * kCheckerBitmapPx + x] =
                    ((left_half == top_half) ? dark_color : light_color);
            }
        }
        D2D1_BITMAP_PROPERTIES checker_props{};
        checker_props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        checker_props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        float const dpi = Target_dpi();
        checker_props.dpiX = dpi;
        checker_props.dpiY = dpi;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> checker_bmp;
        hr = hwnd_rt->CreateBitmap(D2D1::SizeU(kCheckerBitmapPx, kCheckerBitmapPx),
                                   pixels.data(), kCheckerBitmapPx * sizeof(UINT32),
                                   checker_props, checker_bmp.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
        D2D1_BITMAP_BRUSH_PROPERTIES const brush_props =
            D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP);
        hr = hwnd_rt->CreateBitmapBrush(checker_bmp.Get(), brush_props,
                                        checker_brush.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    // Marquee 8x1 / 1x8 wrapping nearest-neighbor bitmap brushes.
    {
        std::array<UINT32, kMarqueePatternLengthPx> const marquee_pixels = {{
            kMarqueeBlackPixel,
            kMarqueeBlackPixel,
            kMarqueeBlackPixel,
            kMarqueeGrayPixel,
            kMarqueeWhitePixel,
            kMarqueeWhitePixel,
            kMarqueeWhitePixel,
            kMarqueeGrayPixel,
        }};
        D2D1_BITMAP_PROPERTIES bmp_props{};
        bmp_props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        bmp_props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        float const dpi = Target_dpi();
        bmp_props.dpiX = dpi;
        bmp_props.dpiY = dpi;
        D2D1_BITMAP_BRUSH_PROPERTIES const brush_props = D2D1::BitmapBrushProperties(
            D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP,
            D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);

        Microsoft::WRL::ComPtr<ID2D1Bitmap> h_bmp;
        hr = hwnd_rt->CreateBitmap(D2D1::SizeU(kMarqueePatternLengthPx, 1u),
                                   marquee_pixels.data(),
                                   kMarqueePatternLengthPx * sizeof(UINT32), bmp_props,
                                   h_bmp.ReleaseAndGetAddressOf());
        if (FAILED(hr) ||
            FAILED(hwnd_rt->CreateBitmapBrush(
                h_bmp.Get(), brush_props, marquee_h_brush.ReleaseAndGetAddressOf()))) {
            return false;
        }

        Microsoft::WRL::ComPtr<ID2D1Bitmap> v_bmp;
        hr = hwnd_rt->CreateBitmap(D2D1::SizeU(1u, kMarqueePatternLengthPx),
                                   marquee_pixels.data(), sizeof(UINT32), bmp_props,
                                   v_bmp.ReleaseAndGetAddressOf());
        if (FAILED(hr) ||
            FAILED(hwnd_rt->CreateBitmapBrush(
                v_bmp.Get(), brush_props, marquee_v_brush.ReleaseAndGetAddressOf()))) {
            return false;
        }
    }

    // Magnifier 32x32 wrapping nearest-neighbor checkerboard brush (two 16x16 cells).
    {
        auto const pack_bgra = [](D2D1_COLOR_F const &color) noexcept -> UINT32 {
            return kOpaqueAlphaMask |
                   (static_cast<UINT32>(Channel_to_byte(color.r)) << 16u) |
                   (static_cast<UINT32>(Channel_to_byte(color.g)) << 8u) |
                   static_cast<UINT32>(Channel_to_byte(color.b));
        };
        UINT32 const light_pixel = pack_bgra(kMagnifierCheckerLight);
        UINT32 const dark_pixel = pack_bgra(kMagnifierCheckerDark);
        std::array<UINT32, static_cast<size_t>(kMagnifierCheckerBitmapPx) *
                               kMagnifierCheckerBitmapPx>
            pixels{};
        for (UINT32 y = 0; y < kMagnifierCheckerBitmapPx; ++y) {
            for (UINT32 x = 0; x < kMagnifierCheckerBitmapPx; ++x) {
                bool const left_half = x < kMagnifierCheckerCellPx;
                bool const top_half = y < kMagnifierCheckerCellPx;
                pixels[static_cast<size_t>(y) * kMagnifierCheckerBitmapPx + x] =
                    (left_half == top_half) ? light_pixel : dark_pixel;
            }
        }
        D2D1_BITMAP_PROPERTIES bmp_props{};
        bmp_props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        bmp_props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        float const dpi = Target_dpi();
        bmp_props.dpiX = dpi;
        bmp_props.dpiY = dpi;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> mag_bmp;
        hr = hwnd_rt->CreateBitmap(
            D2D1::SizeU(kMagnifierCheckerBitmapPx, kMagnifierCheckerBitmapPx),
            pixels.data(), kMagnifierCheckerBitmapPx * sizeof(UINT32), bmp_props,
            mag_bmp.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
        D2D1_BITMAP_BRUSH_PROPERTIES const brush_props = D2D1::BitmapBrushProperties(
            D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP,
            D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        hr = hwnd_rt->CreateBitmapBrush(
            mag_bmp.Get(), brush_props,
            magnifier_checker_brush.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    return true;
}

bool D2DOverlayResources::Create_cache_targets(int width, int height) {
    if (!hwnd_rt || width <= 0 || height <= 0) {
        return false;
    }

    Clear_effect_inputs();
    cache_width = width;
    cache_height = height;

    // annotations_rt: transparent BGRA premultiplied (annotations drawn over nothing).
    {
        D2D1_PIXEL_FORMAT pf{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
        D2D1_SIZE_F const size_f =
            D2D1::SizeF(static_cast<float>(width), static_cast<float>(height));
        HRESULT const hr = hwnd_rt->CreateCompatibleRenderTarget(
            &size_f, nullptr, &pf, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE,
            annotations_rt.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    // frozen_rt: opaque BGRA (screenshot fills the background completely).
    {
        D2D1_PIXEL_FORMAT pf{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE};
        D2D1_SIZE_F const size_f =
            D2D1::SizeF(static_cast<float>(width), static_cast<float>(height));
        HRESULT const hr = hwnd_rt->CreateCompatibleRenderTarget(
            &size_f, nullptr, &pf, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE,
            frozen_rt.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
    }

    // Optional scratch targets are allocated lazily on first freehand/highlighter/edit
    // use so screenshot-only sessions avoid 4 full-desktop VRAM surfaces.
    draft_stroke_rt.Reset();
    draft_stroke_body_rt.Reset();
    draft_stroke_bitmap.Reset();
    draft_stroke_body_bitmap.Reset();
    base_composite_bitmap.Reset();
    edit_below_bitmap.Reset();

    edit_cache = {};
    highlighter_masks.clear();
    frozen_lifted_view = {};

    annotations_valid = false;
    frozen_valid = false;
    freehand_draft = {};
    ++annotations_generation;
    ++frozen_generation;
    return true;
}

bool D2DOverlayResources::Ensure_draft_stroke_rt() {
    if (draft_stroke_rt) {
        return true;
    }
    if (!hwnd_rt || cache_width <= 0 || cache_height <= 0) {
        return false;
    }
    D2D1_PIXEL_FORMAT pf{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
    D2D1_SIZE_F const size_f =
        D2D1::SizeF(static_cast<float>(cache_width), static_cast<float>(cache_height));
    return SUCCEEDED(hwnd_rt->CreateCompatibleRenderTarget(
        &size_f, nullptr, &pf, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE,
        draft_stroke_rt.ReleaseAndGetAddressOf()));
}

bool D2DOverlayResources::Ensure_draft_stroke_body_rt() {
    if (draft_stroke_body_rt) {
        return true;
    }
    if (!hwnd_rt || cache_width <= 0 || cache_height <= 0) {
        return false;
    }
    D2D1_PIXEL_FORMAT pf{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
    D2D1_SIZE_F const size_f =
        D2D1::SizeF(static_cast<float>(cache_width), static_cast<float>(cache_height));
    return SUCCEEDED(hwnd_rt->CreateCompatibleRenderTarget(
        &size_f, nullptr, &pf, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE,
        draft_stroke_body_rt.ReleaseAndGetAddressOf()));
}

bool D2DOverlayResources::Ensure_base_composite_bitmap() {
    if (base_composite_bitmap) {
        return true;
    }
    if (!hwnd_rt || cache_width <= 0 || cache_height <= 0) {
        return false;
    }
    D2D1_BITMAP_PROPERTIES pf{};
    pf.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    pf.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    pf.dpiX = Target_dpi();
    pf.dpiY = Target_dpi();
    return SUCCEEDED(hwnd_rt->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(cache_width),
                    static_cast<UINT32>(cache_height)),
        nullptr, 0, pf, base_composite_bitmap.ReleaseAndGetAddressOf()));
}

bool D2DOverlayResources::Ensure_edit_below_bitmap() {
    if (edit_below_bitmap) {
        return true;
    }
    if (!hwnd_rt || cache_width <= 0 || cache_height <= 0) {
        return false;
    }
    D2D1_BITMAP_PROPERTIES pf{};
    pf.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    pf.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    pf.dpiX = Target_dpi();
    pf.dpiY = Target_dpi();
    return SUCCEEDED(hwnd_rt->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(cache_width),
                    static_cast<UINT32>(cache_height)),
        nullptr, 0, pf, edit_below_bitmap.ReleaseAndGetAddressOf()));
}

bool D2DOverlayResources::Upload_glyph_bitmaps(
    std::span<OverlayButtonGlyph const *const> glyphs) {
    if (!hwnd_rt) {
        return false;
    }
    size_t const count = std::min(toolbar_glyphs.size(), glyphs.size());
    for (size_t i = 0; i < count; ++i) {
        if (!Upload_glyph(hwnd_rt.Get(), glyphs[i], toolbar_glyphs[i])) {
            return false;
        }
    }
    for (size_t i = count; i < toolbar_glyphs.size(); ++i) {
        toolbar_glyphs[i].Reset();
    }
    return true;
}

ID2D1Bitmap *
D2DOverlayResources::Toolbar_glyph_bitmap(OverlayToolbarGlyphId glyph) const noexcept {
    size_t const index = Overlay_toolbar_glyph_index(glyph);
    if (index >= toolbar_glyphs.size()) {
        return nullptr;
    }
    return toolbar_glyphs[index].Get();
}

void D2DOverlayResources::Invalidate_annotations() noexcept {
    edit_cache = {};
    annotations_valid = false;
    frozen_valid = false;
}

void D2DOverlayResources::Clear_annotation_bitmap_caches() noexcept {
    obfuscate_bitmaps.clear();
    text_bitmaps.clear();
    bubble_bitmaps.clear();
}

void D2DOverlayResources::Invalidate_frozen() noexcept { frozen_valid = false; }

void D2DOverlayResources::Apply_overlay_action(core::OverlayAction action) noexcept {
    if (action == core::OverlayAction::InvalidateFrozenCache) {
        Invalidate_annotations();
    }
}

void D2DOverlayResources::Release_device_resources() {
    Clear_effect_inputs();
    screenshot.Reset();
    lifted_window_capture.Reset();
    annotations_rt.Reset();
    frozen_rt.Reset();
    draft_stroke_rt.Reset();
    draft_stroke_body_rt.Reset();
    annotations_bitmap.Reset();
    frozen_bitmap.Reset();
    draft_stroke_bitmap.Reset();
    draft_stroke_body_bitmap.Reset();
    base_composite_bitmap.Reset();
    edit_below_bitmap.Reset();
    highlighter_masks.clear();
    edit_cache = {};
    freehand_draft = {};
    multiply_effect.Reset();
    base_composite_effect.Reset();
    lifted_transform_effect.Reset();
    lifted_crop_effect.Reset();
    lifted_base_effect.Reset();
    lifted_view = {};
    frozen_lifted_view = {};
    solid_brush.Reset();
    round_cap_style.Reset();
    flat_cap_style.Reset();
    dashed_style.Reset();
    crosshair_stipple_brush.Reset();
    marquee_h_brush.Reset();
    marquee_v_brush.Reset();
    magnifier_checker_brush.Reset();
    text_dim.Reset();
    text_center.Reset();
    text_hint.Reset();
    measured_text = {};
    text_box_layouts = {};
    measured_text_use_counter = 0;
    text_box_layout_use_counter = 0;
    text_wheel_hue_brush.Reset();
    checker_brush.Reset();
    for (auto &glyph : toolbar_glyphs) {
        glyph.Reset();
    }
    Clear_annotation_bitmap_caches();
    selection_wheel_cache = {};
    draft_text_cache = {};
    last_frame_snapshot = {};
    cache_width = 0;
    cache_height = 0;
    Release_targets();
    hwnd_rt.Reset();
    d2d_device.Reset();
    d3d_device.Reset();
    annotations_valid = false;
    frozen_valid = false;
}

void D2DOverlayResources::Release_all() {
    Release_device_resources();
    freehand_geometries.clear();
    magnifier_clip_geometry.Reset();
    text_cursor_preview_cache.reset();
    arrow_cursor_preview_cache = {};
    dwrite_factory.Reset();
    factory.Reset();
}

} // namespace greenflame
