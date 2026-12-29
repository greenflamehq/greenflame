#pragma once

#include "greenflame/win/d2d_annotation_draw.h"
#include "greenflame/win/gdi_capture.h"
#include "greenflame/win/overlay_button.h"
#include "greenflame_core/annotation_types.h"
#include "greenflame_core/freehand_smoothing.h"
#include "greenflame_core/selection_handles.h"
#include "greenflame_core/selection_wheel.h"
#include "greenflame_core/spell_check_service.h"
#include "greenflame_core/text_annotation_types.h"

namespace greenflame::core {
enum class OverlayAction : uint8_t;
} // namespace greenflame::core

namespace greenflame {

// The selection border dash pattern while dragging, in pixels at stroke width 1.
inline constexpr float kBorderDashOnPx = 4.f;
inline constexpr float kBorderDashOffPx = 3.f;

// A lifted window capture as the overlay shows it: `bitmap`'s `source_rect` drawn 1:1
// at `dest_rect`. All null or empty when no window is lifted.
struct LiftedWindowView final {
    ID2D1Bitmap *bitmap = nullptr;
    core::RectPx dest_rect = {};
    core::RectPx source_rect = {};

    [[nodiscard]] bool Is_shown() const noexcept {
        return bitmap != nullptr && !dest_rect.Is_empty() && !source_rect.Is_empty();
    }
    bool operator==(LiftedWindowView const &) const noexcept = default;
};

// One surface a frame is drawn into: a window's flip-model swap chain, or an offscreen
// bitmap (render benchmark). It shows the client pixels inside rect_client, so the
// frame draws into it translated by minus rect_client's top-left.
struct D2DSurfaceTarget final {
    core::RectPx rect_client = {};
    // Null for an offscreen target.
    Microsoft::WRL::ComPtr<IDXGISwapChain2> swap_chain;
    // The swap chain's back buffer (made once: FLIP_DISCARD with BufferCount 2 keeps
    // the same surface object across Present calls), or the offscreen bitmap.
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
    // Frame-latency waitable (swap chain only). Waited on before drawing so frames
    // are never built faster than DWM consumes them.
    HANDLE frame_latency_waitable = nullptr;
    // True once this target has presented at least one frame.
    bool presented_once = false;
};

// Holds all Direct2D and DirectWrite resources for the overlay render pipeline.
// Lifetime: created once per overlay session; released when the overlay closes.
//
// Layer model:
//   screenshot    — uploaded once at capture time, never redrawn
//   annotations   — rebuilt on annotation commit/undo/redo/delete
//   frozen        — rebuilt when selection or annotations change; built for no
//                   selection (all dimmed) during a selection drag, resize or move
//   draft_stroke  — during a freehand stroke: the stroke body (append only) and
//                   live_base, the whole frame as of the last body update
//   live layer    — drawn every frame (selection border, handles, UI)
struct D2DOverlayResources final {
    static constexpr float kDefaultTargetDpi = 96.f;
    Microsoft::WRL::ComPtr<ID2D1Factory1> factory;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_factory;
    // Flip-model swap chain stack. Replaces ID2D1HwndRenderTarget so that
    // Present() no longer falls into CDXGISwapChain::PrepareWindowedBltPresent
    // (the legacy DWM-throttled blit path that blocked ~28 ms per frame on the
    // overlay's WM_PAINT thread). With FRAME_LATENCY_WAITABLE_OBJECT and a max
    // latency of 1, the message pump throttles itself by waiting on the
    // waitable handle before producing a frame, instead of stalling inside
    // Present.
    Microsoft::WRL::ComPtr<ID3D11Device> d3d_device;
    Microsoft::WRL::ComPtr<ID2D1Device> d2d_device;
    // The "hwnd_rt" name is kept for blast-radius reasons: every Draw_*
    // helper and offscreen-rt creator already takes an ID2D1RenderTarget*.
    // ID2D1DeviceContext IS-A ID2D1RenderTarget so existing callsites keep
    // working unchanged.
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> hwnd_rt;
    // The surfaces each frame is drawn into, all on this device. The caches below are
    // desktop-sized and shared by every target.
    std::vector<D2DSurfaceTarget> targets;
    // ArithmeticComposite effect (k2=k3=k4=0) for multiply-blend highlighting: input 0
    // is the base, input 1 the highlighter mask, k1 the opacity (1 when the mask
    // carries it). Created by Create_device; null if effect creation failed.
    Microsoft::WRL::ComPtr<ID2D1Effect> multiply_effect;
    // Composite effect that combines the screenshot with already-committed annotations
    // to form the base (input 0) of the highlighter multiply. This is what lets a
    // highlighter tint the pixels of prior annotations that sit beneath it, rather
    // than only tinting the raw screenshot.
    Microsoft::WRL::ComPtr<ID2D1Effect> base_composite_effect;
    // A lifted window shows its capture, not the screenshot, so highlighters over it
    // multiply onto the capture: the capture moved to its dest rect (affine
    // transform), cut to it (crop), over the screenshot (composite).
    Microsoft::WRL::ComPtr<ID2D1Effect> lifted_transform_effect;
    Microsoft::WRL::ComPtr<ID2D1Effect> lifted_crop_effect;
    Microsoft::WRL::ComPtr<ID2D1Effect> lifted_base_effect;

    // Per-session bitmaps
    Microsoft::WRL::ComPtr<ID2D1Bitmap> screenshot;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> lifted_window_capture;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> annotations_rt;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> frozen_rt;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> draft_stroke_rt;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> draft_stroke_body_rt;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> annotations_bitmap;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> frozen_bitmap;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> draft_stroke_bitmap;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> draft_stroke_body_bitmap;
    // Snapshot of annotations_rt contents taken mid-rebuild, just before a highlighter
    // draws. Used as input 1 of base_composite_effect so the multiply sees the prior
    // annotations underneath.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> base_composite_bitmap;
    // Annotation edits: annotations_bitmap as of the annotations below the edit (see
    // edit_cache), copied back at the start of each edit frame's rebuild.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> edit_below_bitmap;

    // Live freehand stroke (brush and highlighter). The smoother turns the stroke's
    // stable body into final points, drawn once each into draft_stroke_body_rt (append
    // only, at full opacity, max blend). draft_stroke_rt holds live_base: the whole
    // overlay frame (screenshot, annotations, body, dim) as of the last body update, so
    // a frame is one live_base blit plus a recomposite clipped to the moving tail. The
    // brush composites the body under a layer at its opacity; the highlighter
    // multiplies by it as an opaque mask, with the opacity as k1.
    struct FreehandDraftState final {
        bool active = false;
        core::FreehandIncrementalSmoother smoother = {};
        core::StrokeStyle style = {};
        core::FreehandTipShape tip_shape = core::FreehandTipShape::Round;
        int32_t blit_opacity_percent = core::StrokeStyle::kMaxOpacityPercent;
        core::PointPx first_point = {};
        size_t raw_point_count = 0;    // raw stroke points seen
        size_t fed_point_count = 0;    // raw points fed to the smoother
        size_t drawn_final_count = 0;  // final points drawn into the body bitmap
        core::RectPx body_bounds = {}; // pixels the body bitmap covers
        bool live_base_valid = false;
        core::RectPx live_base_restore_rect = {};
        ID2D1Bitmap *live_base_lifted_window = nullptr;
    };
    FreehandDraftState freehand_draft = {};

    // Reusable shared resources (recreated on device loss)
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> solid_brush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> round_cap_style; // freehand, lines
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> flat_cap_style;  // rectangles
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> dashed_style;    // selection border
    // 1-on/1-off stipple bitmap brush for the fullscreen crosshair guides.
    // Replaces the prior CreateStrokeStyle dashed style: a custom 2-DIP dash
    // explodes into one convex figure per dash inside D2D's tessellator
    // (CDasher -> CWidener -> CConvexFigureStorage), which dominated CPU on
    // 4K-class virtual desktops where each crosshair line spans thousands of
    // dashes per frame. A 2x2 wrapping bitmap brush samples to the same
    // 1-on/1-off pixel pattern with zero tessellation.
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> crosshair_stipple_brush;
    // 8x1 / 1x8 wrapping nearest-neighbor bitmap brushes for the selected-annotation
    // marquee border. The 8-pixel pattern is palindromic, so each marquee edge draws
    // in a single FillRectangle regardless of direction.
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> marquee_h_brush;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> marquee_v_brush;
    // 32x32 wrapping nearest-neighbor checkerboard brush for the magnifier backdrop.
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> magnifier_checker_brush;
    // Device-independent circular clip geometry for the magnifier, centered at
    // (radius, radius) and translated per frame via the layer maskTransform.
    Microsoft::WRL::ComPtr<ID2D1EllipseGeometry> magnifier_clip_geometry;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> text_dim;    // 12pt Segoe UI
    Microsoft::WRL::ComPtr<IDWriteTextFormat> text_center; // 36pt Segoe UI Black
    Microsoft::WRL::ComPtr<IDWriteTextFormat> text_hint;   // 16pt Segoe UI
    // LRU caches for measured overlay labels and DirectWrite text box layouts so
    // frames with multiple labels or per-monitor targets reuse layouts instead of
    // recreating IDWriteTextLayout on every draw. Cleared with the text formats.
    struct MeasuredText final {
        IDWriteTextFormat *format = nullptr;
        std::wstring text = {};
        uint64_t last_used = 0;
        float width = 0.f;
        float height = 0.f;
    };
    struct CachedTextBoxLayout final {
        IDWriteTextFormat *format = nullptr;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        std::wstring text = {};
        uint64_t last_used = 0;
        float max_width = 0.f;
        float max_height = 0.f;
        DWRITE_TEXT_ALIGNMENT text_align = DWRITE_TEXT_ALIGNMENT_CENTER;
    };
    static constexpr size_t kMeasuredTextSlots = 32;
    std::array<MeasuredText, kMeasuredTextSlots> measured_text = {};
    std::array<CachedTextBoxLayout, kMeasuredTextSlots> text_box_layouts = {};
    uint64_t measured_text_use_counter = 0;
    uint64_t text_box_layout_use_counter = 0;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> text_wheel_hue_brush;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> checker_brush;

    // Toolbar glyph bitmaps (BGRA premultiplied, from OverlayButtonGlyph alpha
    // masks), indexed by OverlayToolbarGlyphId.
    std::array<Microsoft::WRL::ComPtr<ID2D1Bitmap>,
               static_cast<size_t>(OverlayToolbarGlyphId::Count)>
        toolbar_glyphs = {};

    // Per-annotation bitmap caches: keyed by annotation ID.
    // Cleared on Invalidate_annotations() and Release_device_resources(). An obfuscate
    // entry is drawn only for the raster it was uploaded from; an edit's preview
    // entries are dropped when the edit ends.
    D2DObfuscateBitmapMap obfuscate_bitmaps;
    // Obfuscate uploads since the bench last reset it.
    D2DUploadStats obfuscate_uploads = {};
    D2DAnnotationBitmapMap text_bitmaps;
    D2DAnnotationBitmapMap bubble_bitmaps;
    // Device-independent cached path geometries for committed round-tip freehand
    // strokes; pruned when annotations are removed and cleared in Release_all().
    D2DFreehandGeometryMap freehand_geometries;

    // Cached glyph outline geometry for the text cursor preview ("A").
    // Device-independent (path geometry from factory); cleared only in Release_all().
    // The geometries are built at layout origin (0,0) with y-flip applied;
    // a render-target translation to the cursor position is pushed at draw time.
    struct TextCursorPreviewCache {
        core::TextFontChoice font_choice = core::TextFontChoice::Sans;
        std::wstring font_family = {};
        int32_t point_size = 0;
        std::vector<Microsoft::WRL::ComPtr<ID2D1TransformedGeometry>> geometries;
    };
    std::optional<TextCursorPreviewCache> text_cursor_preview_cache;

    // Cached geometry for the arrow cursor preview, built at origin (0,0) and
    // translated to the cursor at draw time. Device-independent; cleared in
    // Release_all.
    struct ArrowCursorPreviewCache final {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
        int32_t width_px = 0;
        core::LineArrowMode mode = core::LineArrowMode::End;
    };
    ArrowCursorPreviewCache arrow_cursor_preview_cache = {};

    // Cached geometries and font previews for the selection wheel, built at origin
    // (0,0) and drawn under a translation to the wheel center.
    struct SelectionWheelCache final {
        struct CachedSegment final {
            Microsoft::WRL::ComPtr<ID2D1Geometry> fill_geometry;
            Microsoft::WRL::ComPtr<ID2D1GeometryGroup> gray_band;
            Microsoft::WRL::ComPtr<ID2D1GeometryGroup> black_band;
            size_t seg = 0;
            D2D1_POINT_2F label_center = {};
        };
        struct CachedHub final {
            Microsoft::WRL::ComPtr<ID2D1Geometry> fill_geometry;
            Microsoft::WRL::ComPtr<ID2D1GeometryGroup> gray_band;
            Microsoft::WRL::ComPtr<ID2D1GeometryGroup> black_band;
            float radius_px = 0.f;
            float glyph_center_x = 0.f;
            bool is_left = false;
            bool valid = false;
        };
        struct CachedFontPreview final {
            std::wstring family = {};
            Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
            float width = 0.f;
            float height = 0.f;
        };

        std::vector<CachedSegment> segments = {};
        std::vector<CachedFontPreview> font_previews = {};
        std::optional<size_t> selected_segment = std::nullopt;
        std::optional<size_t> hovered_segment = std::nullopt;
        size_t segment_count = 0;
        CachedHub left_hub = {};
        CachedHub right_hub = {};
        float ring_angle_offset = 0.f;
        bool clamp_nav = false;
        bool segments_valid = false;
    };
    SelectionWheelCache selection_wheel_cache = {};

    // Cached DirectWrite format/layout and batched spell-check squiggle geometry for
    // the active draft text annotation so caret blink and cursor moves avoid rebuilding
    // DirectWrite layouts and issuing hundreds of DrawLine calls per frame.
    struct DraftTextPaintCache final {
        std::wstring font_family = {};
        std::vector<core::TextRun> runs = {};
        Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        std::vector<core::SpellError> spell_errors = {};
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> squiggle_geometry;
        core::PointPx squiggle_origin = {};
        int32_t point_size = 0;
        float layout_width = 0.f;
        float layout_height = 0.f;
        bool layout_valid = false;
        bool squiggle_valid = false;
    };
    DraftTextPaintCache draft_text_cache = {};

    // The annotations annotations_bitmap shows, and the ones frozen_bitmap shows. Null
    // when not known: preview patches, a skipped annotation, or an edit frame that
    // shows something other than the edit's start.
    std::shared_ptr<const std::vector<core::Annotation>> annotations_source = nullptr;
    std::shared_ptr<const std::vector<core::Annotation>> frozen_source = nullptr;
    // Annotation edits (move, resize). Every edit frame rebuilds annotations_bitmap.
    // The annotations below the lowest one the edit changes stay the same, so they are
    // drawn once into edit_below_bitmap and each frame draws only the rest.
    struct EditCache final {
        // Ids of the obfuscates drawn from preview patches during the edit.
        std::vector<uint64_t> patch_ids = {};
        size_t below_count = 0;
        // Desktop-clipped union of visual bounds drawn by [below_count, N) on the
        // previous edit frame. On the next edit frame only this region needs restoring
        // from edit_below_bitmap instead of copying the entire desktop.
        core::RectPx above_dirty_bounds = {};
        // Whether frozen_bitmap shows the annotations the edit started from, so a frame
        // can recomposite only what the edit changed. Decided at the edit's first
        // frame; cleared when frozen_bitmap is rebuilt and when the edit ends.
        std::optional<bool> frozen_is_edit_start = std::nullopt;
        bool active = false; // an edit frame was drawn since the last non-edit frame
        // edit_below_bitmap holds the first below_count annotations. Within one edit
        // they cannot change (the document is locked mid-manipulation; lifted window
        // and screenshot changes drop this cache).
        bool valid = false;
    };
    EditCache edit_cache = {};
    // How often the fast paths ran: frames drawn as an edit's changed-area recomposite,
    // frames whose rebuild reused edit_below_bitmap, and frames that drew a line, shape
    // or obfuscate draft over the frozen frame. The render bench checks them.
    struct EditStats final {
        size_t region_frames = 0;
        size_t below_cache_hits = 0;
        size_t draft_frames = 0;
        // Committed highlighters drawn from highlighter_masks instead of their points,
        // and those of them drawn moved.
        size_t highlighter_mask_hits = 0;
        size_t highlighter_mask_moved_hits = 0;
    };
    EditStats edit_stats = {};
    // Committed highlighter masks, keyed by annotation id: the opaque mask a
    // highlighter draws into draft_stroke_rt, cut to its visual bounds on the desktop.
    // Drawing a mask from points costs O(points) (tens of milliseconds at 10,000), so a
    // highlighter drawn again with the same points and style (an edit below it, a
    // commit, undo), or with every point moved by the same whole pixels (moving it),
    // copies its mask instead: a copy, as a DrawBitmap of it is not exact on WARP. A
    // moved mask matched the redrawn one at 0 px on NVIDIA, Intel and WARP (render
    // bench --verify-edit). A mask depends only on the points and the style, so the
    // cache outlives Invalidate_annotations; it is dropped with the desktop-sized
    // bitmaps and the screenshot. Shorter highlighters are cheap to draw and are not
    // cached.
    struct HighlighterMask final {
        uint64_t id = 0;
        std::vector<core::PointPx> points = {};
        core::StrokeStyle style = {}; // at full opacity, as the mask is drawn
        core::RectPx rect = {};       // the desktop pixels the bitmap holds
        // rect is the whole visual bounds (none of it was off the desktop), so the
        // mask can be reused moved.
        bool whole = false;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        uint64_t pass = 0; // the highlighter_mask_pass that last drew it
    };
    static constexpr size_t kHighlighterMaskMinPoints = 256;
    // Oldest first. Their rects add up to at most the desktop's area.
    std::vector<HighlighterMask> highlighter_masks = {};
    // Counts annotations_bitmap builds (a rebuild, an edit frame's draw). A mask drawn
    // in the current one is never evicted for another.
    uint64_t highlighter_mask_pass = 0;
    // QPC ticks the last Paint_d2d_frame spent in its frame-latency wait (debug log).
    int64_t last_frame_wait_qpc = 0;
    // The lifted window the overlay shows. Committed highlighters multiply onto it
    // inside its dest rect; set it with Set_lifted_view.
    LiftedWindowView lifted_view = {};
    // The lifted window view frozen_bitmap was built with.
    LiftedWindowView frozen_lifted_view = {};

    // Monotonic generations for multi-monitor dirty-target tracking.
    uint64_t screenshot_generation = 0;
    uint64_t annotations_generation = 0;
    uint64_t frozen_generation = 0;

    // Compact snapshot of the last successfully painted frame so multi-monitor
    // sessions wait on and present only swap chains whose rect actually changed.
    struct LastFrameSnapshot final {
        struct ToolbarButtonState final {
            ID2D1Bitmap *glyph = nullptr;
            core::RectPx bounds = {};
            uint8_t inline_group = 0;
            bool hovered = false;
            bool active = false;
            bool pressed = false;

            bool operator==(ToolbarButtonState const &) const noexcept = default;
        };

        uint64_t screenshot_generation = 0;
        uint64_t annotations_generation = 0;
        uint64_t frozen_generation = 0;
        uint64_t selected_annotation_id = 0;
        uint64_t selected_line_control_points_hash = 0;
        uint64_t wheel_colors_hash = 0;
        LiftedWindowView lifted_view = {};
        std::wstring transient_center_label_text = {};
        std::wstring toolbar_tooltip_text = {};
        std::wstring draft_text_font_family = {};
        std::vector<ToolbarButtonState> toolbar_buttons = {};
        std::vector<core::RectPx> freehand_live_clips = {};
        std::vector<core::RectPx> frozen_draft_clips = {};
        std::vector<core::RectPx> edit_clips = {};
        std::vector<core::RectPx> draft_text_selection_rects = {};
        std::vector<core::SpellError> draft_text_spell_errors = {};
        std::vector<core::TextRun> draft_text_runs = {};
        std::optional<size_t> wheel_selected_segment = std::nullopt;
        std::optional<size_t> wheel_hovered_segment = std::nullopt;
        std::optional<size_t> highlighted_line_control_point_index = std::nullopt;
        size_t wheel_segment_count = 0;
        int vd_width = 0;
        int vd_height = 0;
        core::RectPx final_selection = {};
        core::RectPx live_rect = {};
        core::RectPx annotation_selection_live_rect = {};
        core::RectPx cursor_preview_bounds = {};
        core::RectPx draft_annotation_bounds = {};
        core::RectPx draft_text_bounds = {};
        core::RectPx draft_text_caret_rect = {};
        core::PointPx cursor_client_px = {};
        core::PointPx guide_point_px = {};
        core::PointPx wheel_center_px = {};
        core::PointPx draft_text_origin = {};
        std::optional<core::RectPx> selected_annotation_bounds = std::nullopt;
        std::optional<core::RectPx> hovered_toolbar_bounds = std::nullopt;
        std::optional<core::PointPx> line_rail_preview_px = std::nullopt;
        std::optional<core::SizePx> selection_size_override = std::nullopt;
        std::optional<int32_t> brush_cursor_preview_width_px = std::nullopt;
        std::optional<int32_t> square_cursor_preview_width_px = std::nullopt;
        std::optional<int32_t> arrow_cursor_preview_width_px = std::nullopt;
        core::LineArrowMode arrow_cursor_preview_mode = core::LineArrowMode::End;
        int32_t marquee_phase_px = 0;
        int32_t highlighter_wheel_opacity_percent = 0;
        int32_t draft_text_point_size = 0;
        COLORREF highlighter_wheel_color = 0;
        COLORREF draft_text_color = 0;
        COLORREF eyedropper_sampled_color = 0;
        float wheel_ring_angle_offset = 0.f;
        std::optional<core::SelectionHandle> highlight_handle = std::nullopt;
        std::optional<core::TextWheelHubSide> text_wheel_hovered_hub = std::nullopt;
        std::optional<core::HighlighterWheelHubSide> highlighter_wheel_hovered_hub =
            std::nullopt;
        std::optional<core::CustomWheelActionTab> custom_wheel_hovered_tab =
            std::nullopt;
        core::TextWheelMode text_wheel_active_mode = core::TextWheelMode::Color;
        core::HighlighterWheelMode highlighter_wheel_active_mode =
            core::HighlighterWheelMode::Color;
        bool valid = false;
        bool top_layer_visible = false;
        bool eyedropper_active = false;
        bool dragging = false;
        bool handle_dragging = false;
        bool move_dragging = false;
        bool modifier_preview = false;
        bool annotation_editing = false;
        bool annotation_selection_dragging = false;
        bool show_cursor_guides = false;
        bool show_selection_size_side_labels = true;
        bool show_selection_size_center_label = true;
        bool show_offscreen_capture_note = false;
        bool show_selection_wheel = false;
        bool selection_wheel_has_style_hub = false;
        bool selection_wheel_has_highlighter_hub = false;
        bool selection_wheel_has_custom_tabs = false;
        bool selection_wheel_clamp_nav = false;
        bool has_text_cursor_preview = false;
        bool had_freehand_draft = false;
        bool had_frozen_draft = false;
        bool had_edit_region = false;
        bool had_dynamic_draft = false;
        bool had_draft_text = false;
        bool draft_text_insert_mode = true;
        bool draft_text_blink_visible = true;
    };
    LastFrameSnapshot last_frame_snapshot = {};

    // Member order keeps clang-analyzer-optin.performance.Padding quiet: 8-byte-aligned
    // members above, then 4-byte-aligned, then 1-byte-aligned.
    float target_dpi = kDefaultTargetDpi;
    int cache_width = 0;
    int cache_height = 0;
    core::RectPx frozen_selection = {}; // the selection frozen_bitmap was built with
    // An obfuscate could not be drawn since the last frame: Paint_d2d_frame reports
    // D2DFrameStatus::DrawFailed (and clears it) instead of showing the frame.
    bool obfuscate_draw_failed = false;
    bool annotations_valid = false;
    // True when an edit frame drew annotations_bitmap last. The first frame after the
    // edit rebuilds it if it does not show the document: an edit can end with no
    // action, so nothing else would.
    bool annotations_from_edit = false;
    // False: edit frames take the full rebuild and the dynamic path (render bench
    // checks against it).
    bool edit_fast_paths = true;
    // False: every highlighter mask is drawn from its points (render bench reference).
    bool highlighter_mask_cache = true;
    // True when annotations_bitmap was last built from no annotations, so it is all
    // transparent and blitting it changes nothing.
    bool annotations_empty = false;
    bool frozen_valid = false;

    // Initialize the process-lifetime factories (call once).
    [[nodiscard]] bool Initialize_factory();

    // Set the render target DPI used for the overlay surface and uploaded bitmaps.
    void Set_target_dpi(float dpi) noexcept;
    [[nodiscard]] float Target_dpi() const noexcept;

    // Create (or recreate) the D3D11 device, the D2D device context (hwnd_rt) and
    // the shared effects. Call after Initialize_factory. Pass a null adapter with
    // HARDWARE or WARP, or a real adapter with UNKNOWN.
    [[nodiscard]] bool Create_device(IDXGIAdapter *adapter,
                                     D3D_DRIVER_TYPE driver_type);

    // Create (or recreate) the device and one swap-chain target on hwnd covering
    // client pixels (0, 0)-(width, height). A null adapter means the default hardware
    // adapter (the app always passes null). Call after Initialize_factory.
    [[nodiscard]] bool Create_hwnd_rt(HWND hwnd, int width, int height,
                                      IDXGIAdapter *adapter = nullptr);

    // Add a target: a swap chain on hwnd, on this device, sized to rect_client. Call
    // after Create_device.
    [[nodiscard]] bool Add_swap_chain_target(HWND hwnd, core::RectPx rect_client);

    // Add an offscreen target sized to rect_client (render benchmark). Call after
    // Create_device.
    [[nodiscard]] bool Add_offscreen_target(core::RectPx rect_client);

    // Release every target (swap chains, bitmaps, waitables).
    void Release_targets() noexcept;

    // Upload the GDI capture as a D2D bitmap.
    [[nodiscard]] bool Upload_screenshot(GdiCaptureResult const &cap);
    [[nodiscard]] bool Upload_lifted_window_capture(GdiCaptureResult const &cap);
    void Clear_lifted_window_capture() noexcept;
    // Sets lifted_view; a change marks annotations (and frozen) stale.
    void Set_lifted_view(LiftedWindowView const &view) noexcept;

    // Create device-dependent shared resources (brushes, stroke styles, text formats).
    [[nodiscard]] bool Create_shared_resources();

    // Create the annotations and frozen off-screen bitmap render targets. Optional
    // scratch targets (draft stroke, highlighter base, edit below) are allocated lazily
    // on first use.
    [[nodiscard]] bool Create_cache_targets(int width, int height);
    [[nodiscard]] bool Ensure_draft_stroke_rt();
    [[nodiscard]] bool Ensure_draft_stroke_body_rt();
    [[nodiscard]] bool Ensure_base_composite_bitmap();
    [[nodiscard]] bool Ensure_edit_below_bitmap();

    // Clears external bitmap inputs from shared D2D effects so replaced screenshots,
    // lifted captures, and scratch bitmaps release GPU memory immediately.
    void Clear_effect_inputs() noexcept;

    // Upload toolbar glyph alpha masks as D2D bitmaps, indexed by
    // OverlayToolbarGlyphId. Null entries are skipped.
    [[nodiscard]] bool
    Upload_glyph_bitmaps(std::span<OverlayButtonGlyph const *const> glyphs);
    [[nodiscard]] ID2D1Bitmap *
    Toolbar_glyph_bitmap(OverlayToolbarGlyphId glyph) const noexcept;

    // Mark annotations cache (and frozen cache) dirty while retaining valid per-item
    // bitmap uploads across edits/commits/undos.
    void Invalidate_annotations() noexcept;

    // Drops all cached per-annotation bitmaps (used on device loss or draw failure).
    void Clear_annotation_bitmap_caches() noexcept;

    // Mark only the frozen cache dirty (annotations are still valid).
    void Invalidate_frozen() noexcept;

    // Marks the caches an overlay controller action makes stale. The window and the
    // render bench both apply actions through this.
    void Apply_overlay_action(core::OverlayAction action) noexcept;

    // Release all device-dependent resources except factory and dwrite_factory.
    void Release_device_resources();

    // Release everything including factories.
    void Release_all();
};

} // namespace greenflame
