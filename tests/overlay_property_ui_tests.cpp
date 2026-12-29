#include "fake_text_layout_engine.h"
#include "greenflame_core/annotation_hit_test.h"
#include "greenflame_core/app_config.h"
#include "greenflame_core/app_config_json.h"
#include "greenflame_core/overlay_controller.h"
#include "greenflame_core/overlay_property_ui.h"

using namespace greenflame::core;

namespace {

constexpr int32_t kMonitorWidthPx = 1920;
constexpr int32_t kMonitorHeightPx = 1080;
constexpr int32_t kNormalSelLeft = 300;
constexpr int32_t kNormalSelTop = 200;
constexpr int32_t kNormalSelRight = 1100;
constexpr int32_t kNormalSelBottom = 800;
constexpr int32_t kNarrowSelLeft = 400;
constexpr int32_t kNarrowSelTop = 200;
constexpr int32_t kNarrowSelRight = 600;
constexpr int32_t kNarrowSelBottom = 500;
constexpr int32_t kTargetLeft = 500;
constexpr int32_t kTargetTop = 400;
constexpr int32_t kTargetRight = 720;
constexpr int32_t kTargetBottom = 460;
constexpr int32_t kColorBlueHex = 0x00FF0000;
constexpr int32_t kColorGreenHex = 0x0000FF00;
constexpr int32_t kLineStartX = 200;
constexpr int32_t kLineStartY = 300;
constexpr int32_t kLineEndX = 400;
constexpr int32_t kLineEndY = 300;
constexpr int32_t kNearEdgeCoord = 6;
constexpr int32_t kOpacityHalf = 50;
constexpr int32_t kDisplaySizePx = 4;
constexpr int32_t kDisplaySizePt = 18;
constexpr size_t kCollapsedToolCount = 8;
constexpr size_t kExpandedShapeToolCount = 9;
constexpr size_t kStandardStripItemCount = 11; // 8 presets + custom + picker + dropper
constexpr size_t kHighlighterStripItemCount = 6;

[[nodiscard]] RectPx Standard_monitor() noexcept {
    return RectPx::From_ltrb(0, 0, kMonitorWidthPx, kMonitorHeightPx);
}

class OpaqueTextLayoutEngine final : public ITextLayoutEngine {
  public:
    [[nodiscard]] int32_t Line_ascent(TextAnnotationBaseStyle const &s) override {
        return inner_.Line_ascent(s);
    }
    [[nodiscard]] DraftTextLayoutResult Build_draft_layout(TextDraftBuffer const &buf,
                                                           PointPx origin) override {
        return inner_.Build_draft_layout(buf, origin);
    }
    [[nodiscard]] int32_t Hit_test_point(TextDraftBuffer const &buf, PointPx origin,
                                         PointPx point) override {
        return inner_.Hit_test_point(buf, origin, point);
    }
    [[nodiscard]] int32_t Move_vertical(TextDraftBuffer const &buf, PointPx origin,
                                        int32_t offset, int delta_lines,
                                        int32_t preferred_x_px) override {
        return inner_.Move_vertical(buf, origin, offset, delta_lines, preferred_x_px);
    }
    void Rasterize(TextAnnotation &annotation) override {
        inner_.Rasterize(annotation);
        annotation.premultiplied_bgra.Assign(
            static_cast<size_t>(annotation.bitmap_row_bytes) *
                static_cast<size_t>(annotation.bitmap_height_px),
            0xFF);
    }
    void Rasterize_bubble(BubbleAnnotation &annotation) override {
        inner_.Rasterize_bubble(annotation);
    }

  private:
    FakeTextLayoutEngine inner_;
};

struct OverlayFixture final {
    OverlayController controller;

    OverlayFixture() : controller({MonitorWithBounds{.bounds = Standard_monitor()}}) {
        controller.Set_final_selection(RectPx::From_ltrb(
            kNormalSelLeft, kNormalSelTop, kNormalSelRight, kNormalSelBottom));
    }
    OverlayFixture(OverlayFixture const &) = delete;
    OverlayFixture &operator=(OverlayFixture const &) = delete;
    OverlayFixture(OverlayFixture &&) = delete;
    OverlayFixture &operator=(OverlayFixture &&) = delete;
};

} // namespace

TEST(OverlayPropertyUiTests, InlineRectangleAndEllipseRailsExpandAndRememberVariant) {
    AnnotationController controller;
    EXPECT_EQ(controller.Build_toolbar_button_views().size(), kCollapsedToolCount);

    // Activating Rectangle expands inline into Outlined + Filled (8 -> 9 buttons).
    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::Rectangle));
    std::vector<AnnotationToolbarButtonView> const rect_views =
        controller.Build_toolbar_button_views();
    ASSERT_EQ(rect_views.size(), kExpandedShapeToolCount);
    EXPECT_EQ(rect_views[3].id, AnnotationToolId::Rectangle);
    EXPECT_EQ(rect_views[3].inline_group_id, kRectangleInlineToolbarGroup);
    EXPECT_TRUE(rect_views[3].active);
    EXPECT_EQ(rect_views[4].id, AnnotationToolId::FilledRectangle);
    EXPECT_EQ(rect_views[4].inline_group_id, kRectangleInlineToolbarGroup);
    EXPECT_FALSE(rect_views[4].active);

    // Switching to FilledRectangle updates rect_filled_ and keeps rail expanded.
    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::FilledRectangle));
    EXPECT_TRUE(controller.Rect_filled());
    std::vector<AnnotationToolbarButtonView> const filled_rect_views =
        controller.Build_toolbar_button_views();
    ASSERT_EQ(filled_rect_views.size(), kExpandedShapeToolCount);
    EXPECT_FALSE(filled_rect_views[3].active);
    EXPECT_TRUE(filled_rect_views[4].active);

    // Clicking active FilledRectangle disarms and collapses back to 8 buttons,
    // remembering FilledRectangle as the collapsed variant.
    ASSERT_TRUE(controller.Toggle_tool(AnnotationToolId::FilledRectangle));
    EXPECT_FALSE(controller.Active_tool().has_value());
    std::vector<AnnotationToolbarButtonView> const collapsed_after_filled =
        controller.Build_toolbar_button_views();
    ASSERT_EQ(collapsed_after_filled.size(), kCollapsedToolCount);
    EXPECT_EQ(collapsed_after_filled[3].id, AnnotationToolId::FilledRectangle);
    EXPECT_EQ(collapsed_after_filled[3].glyph, AnnotationToolbarGlyph::FilledRectangle);

    // Same behavior for Ellipse (Shift+E -> FilledEllipse).
    ASSERT_TRUE(controller.Toggle_tool_by_hotkey(L'E', true));
    EXPECT_TRUE(controller.Ellipse_filled());
    std::vector<AnnotationToolbarButtonView> const ell_views =
        controller.Build_toolbar_button_views();
    ASSERT_EQ(ell_views.size(), kExpandedShapeToolCount);
    EXPECT_EQ(ell_views[4].id, AnnotationToolId::Ellipse);
    EXPECT_EQ(ell_views[4].inline_group_id, kEllipseInlineToolbarGroup);
    EXPECT_FALSE(ell_views[4].active);
    EXPECT_EQ(ell_views[5].id, AnnotationToolId::FilledEllipse);
    EXPECT_EQ(ell_views[5].inline_group_id, kEllipseInlineToolbarGroup);
    EXPECT_TRUE(ell_views[5].active);
}

TEST(OverlayPropertyUiTests, ConfigJsonRoundTripsShapeFilledAndFontFamilyFields) {
    AppConfig config{};
    config.rect_filled = true;
    config.ellipse_filled = true;
    config.text_font_family = L"JetBrains Mono";
    config.bubble_font_family = L"Segoe UI";

    std::string const json = Serialize_app_config_json(config);
    AppConfigParseResult const parsed = Parse_app_config_json_with_diagnostics(json);
    ASSERT_FALSE(parsed.Has_error());
    EXPECT_TRUE(parsed.config.rect_filled);
    EXPECT_TRUE(parsed.config.ellipse_filled);
    EXPECT_EQ(parsed.config.text_font_family, L"JetBrains Mono");
    EXPECT_EQ(parsed.config.bubble_font_family, L"Segoe UI");

    // Legacy configs without the new keys parse cleanly with empty defaults.
    AppConfigParseResult const legacy =
        Parse_app_config_json_with_diagnostics(R"({"tools":{"rect":{"size":4}}})");
    ASSERT_FALSE(legacy.Has_error());
    EXPECT_FALSE(legacy.config.rect_filled);
    EXPECT_TRUE(legacy.config.text_font_family.empty());
}

TEST(OverlayPropertyUiTests, CreationPillDocksOutsideBorderAndOmitsRailDuplicates) {
    std::array<RectPx, 1> const monitors = {{Standard_monitor()}};
    RectPx const selection = RectPx::From_ltrb(kNormalSelLeft, kNormalSelTop,
                                               kNormalSelRight, kNormalSelBottom);
    RectPx const bottom_toolbar = RectPx::From_ltrb(
        kNormalSelLeft, kNormalSelBottom + kPropertyPillDockGapPx, kNormalSelRight,
        kNormalSelBottom + kPropertyPillHeightPx * 2);

    // Line creation pill: docks at top, has color + size, NO arrow presets.
    PillBuildParams line_params{};
    line_params.subject = PropertyPillSubjectKind::CreationTool;
    line_params.selection = selection;
    line_params.toolbar_bounds = bottom_toolbar;
    line_params.available_monitors = monitors;
    line_params.creation_tool = AnnotationToolId::Line;
    line_params.display_size_value = kDisplaySizePx;
    PillLayout const line_pill = Compute_pill_layout(line_params);
    ASSERT_TRUE(line_pill.visible);
    EXPECT_EQ(line_pill.placement, PillPlacementMode::DockedTop);
    EXPECT_LE(line_pill.bounds.bottom, selection.top);
    EXPECT_NE(line_pill.Find_control(PillControlKind::ColorSwatch), nullptr);
    EXPECT_NE(line_pill.Find_control(PillControlKind::SizeValue), nullptr);
    EXPECT_EQ(line_pill.Find_control(PillControlKind::LineArrowEnd), nullptr);

    // FilledRectangle creation pill: color only, no size chip or filled toggle.
    PillBuildParams filled_params = line_params;
    filled_params.creation_tool = AnnotationToolId::FilledRectangle;
    PillLayout const filled_pill = Compute_pill_layout(filled_params);
    ASSERT_TRUE(filled_pill.visible);
    EXPECT_NE(filled_pill.Find_control(PillControlKind::ColorSwatch), nullptr);
    EXPECT_EQ(filled_pill.Find_control(PillControlKind::SizeValue), nullptr);
    EXPECT_EQ(filled_pill.Find_control(PillControlKind::ShapeFilled), nullptr);
}

TEST(OverlayPropertyUiTests, SelectionPillFloatsFlipsAutoDocksAndExcludesBubble) {
    std::array<RectPx, 1> const monitors = {{Standard_monitor()}};
    RectPx const selection = RectPx::From_ltrb(kNormalSelLeft, kNormalSelTop,
                                               kNormalSelRight, kNormalSelBottom);
    RectPx const target =
        RectPx::From_ltrb(kTargetLeft, kTargetTop, kTargetRight, kTargetBottom);

    PillBuildParams params{};
    params.subject = PropertyPillSubjectKind::SelectedAnnotation;
    params.selection = selection;
    params.target_bounds = target;
    params.available_monitors = monitors;
    params.selected_kind = AnnotationKind::Line;
    params.selected_line_arrow_mode = LineArrowMode::Both;
    params.display_size_value = kDisplaySizePx;

    // Normal capture: floats 10 px above target, left-anchored to target.left, with all
    // 4 arrow toggles.
    PillLayout const floating = Compute_pill_layout(params);
    ASSERT_TRUE(floating.visible);
    EXPECT_EQ(floating.placement, PillPlacementMode::FloatingAbove);
    EXPECT_EQ(floating.bounds.left, target.left);
    EXPECT_EQ(floating.bounds.bottom, target.top - kPropertyPillFloatGapPx);
    EXPECT_NE(floating.Find_control(PillControlKind::LineArrowBoth), nullptr);
    EXPECT_TRUE(floating.Find_control(PillControlKind::LineArrowBoth)->active);

    // Switching Line/Arrow mode changes target visual_bounds (arrowhead wings),
    // but locked_anchor pins the pill at the exact same (left, top) with zero jitter.
    constexpr int32_t arrow_wing_pad_y = 6;
    PillBuildParams switched_line = params;
    switched_line.selected_line_arrow_mode = LineArrowMode::None;
    switched_line.target_bounds =
        RectPx::From_ltrb(target.left + 8, target.top + arrow_wing_pad_y,
                          target.right - 8, target.bottom - arrow_wing_pad_y);
    switched_line.locked_anchor = PillAnchor{
        .left = floating.bounds.left,
        .top = floating.bounds.top,
        .placement = floating.placement,
    };
    PillLayout const switched_line_pill = Compute_pill_layout(switched_line);
    ASSERT_TRUE(switched_line_pill.visible);
    EXPECT_EQ(switched_line_pill.bounds, floating.bounds);
    EXPECT_EQ(switched_line_pill.placement, floating.placement);

    // Target near top edge: flips below target.
    PillBuildParams near_top = params;
    near_top.target_bounds = RectPx::From_ltrb(kTargetLeft, kNearEdgeCoord,
                                               kTargetRight, kNearEdgeCoord + 32);
    PillLayout const flipped = Compute_pill_layout(near_top);
    ASSERT_TRUE(flipped.visible);
    EXPECT_EQ(flipped.placement, PillPlacementMode::FloatingBelow);
    EXPECT_EQ(flipped.bounds.left, near_top.target_bounds.left);
    EXPECT_EQ(flipped.bounds.top,
              near_top.target_bounds.bottom + kPropertyPillFloatGapPx);

    // Narrow capture (< 280 px): auto-docks outside capture border, left-anchored to
    // selection.left.
    PillBuildParams narrow = params;
    narrow.selection = RectPx::From_ltrb(kNarrowSelLeft, kNarrowSelTop, kNarrowSelRight,
                                         kNarrowSelBottom);
    PillLayout const docked = Compute_pill_layout(narrow);
    ASSERT_TRUE(docked.visible);
    EXPECT_EQ(docked.placement, PillPlacementMode::DockedTop);
    EXPECT_EQ(docked.bounds.left, narrow.selection.left);
    EXPECT_LE(docked.bounds.bottom, narrow.selection.top);

    // Bubble annotation: never shows an edit pill.
    PillBuildParams bubble = params;
    bubble.selected_kind = AnnotationKind::Bubble;
    EXPECT_FALSE(Compute_pill_layout(bubble).visible);

    // Filled <-> Outlined Rectangle: pill gains/loses size stepper on the right, while
    // left edge and Color/Outline/Filled controls stay fixed at target.left.
    PillBuildParams rect_filled = params;
    rect_filled.selected_kind = AnnotationKind::Rectangle;
    rect_filled.selected_shape_filled = true;
    PillLayout const rect_filled_pill = Compute_pill_layout(rect_filled);
    ASSERT_TRUE(rect_filled_pill.visible);
    EXPECT_EQ(rect_filled_pill.bounds.left, target.left);
    EXPECT_NE(rect_filled_pill.Find_control(PillControlKind::ShapeFilled), nullptr);
    EXPECT_TRUE(rect_filled_pill.Find_control(PillControlKind::ShapeFilled)->active);
    EXPECT_EQ(rect_filled_pill.Find_control(PillControlKind::SizeValue), nullptr);

    PillBuildParams rect_outlined = rect_filled;
    rect_outlined.selected_shape_filled = false;
    rect_outlined.locked_anchor = PillAnchor{
        .left = rect_filled_pill.bounds.left,
        .top = rect_filled_pill.bounds.top,
        .placement = rect_filled_pill.placement,
    };
    PillLayout const rect_outlined_pill = Compute_pill_layout(rect_outlined);
    ASSERT_TRUE(rect_outlined_pill.visible);
    EXPECT_EQ(rect_outlined_pill.bounds.left, rect_filled_pill.bounds.left);
    EXPECT_EQ(rect_outlined_pill.bounds.top, rect_filled_pill.bounds.top);
    EXPECT_GT(rect_outlined_pill.bounds.Width(), rect_filled_pill.bounds.Width());
    ASSERT_NE(rect_outlined_pill.Find_control(PillControlKind::ShapeOutlined), nullptr);
    ASSERT_NE(rect_filled_pill.Find_control(PillControlKind::ShapeOutlined), nullptr);
    EXPECT_EQ(rect_outlined_pill.Find_control(PillControlKind::ShapeOutlined)->bounds,
              rect_filled_pill.Find_control(PillControlKind::ShapeOutlined)->bounds);
    ASSERT_NE(rect_outlined_pill.Find_control(PillControlKind::ShapeFilled), nullptr);
    ASSERT_NE(rect_filled_pill.Find_control(PillControlKind::ShapeFilled), nullptr);
    EXPECT_EQ(rect_outlined_pill.Find_control(PillControlKind::ShapeFilled)->bounds,
              rect_filled_pill.Find_control(PillControlKind::ShapeFilled)->bounds);

    // Near right monitor edge: switching Outlined -> Filled keeps clamped left edge
    // pinned instead of jumping rightward.
    constexpr int32_t right_edge_left = 1760;
    constexpr int32_t right_edge_right = 1880;
    PillBuildParams right_outlined = rect_outlined;
    right_outlined.locked_anchor = std::nullopt;
    right_outlined.target_bounds =
        RectPx::From_ltrb(right_edge_left, kTargetTop, right_edge_right, kTargetBottom);
    PillLayout const right_outlined_pill = Compute_pill_layout(right_outlined);
    ASSERT_TRUE(right_outlined_pill.visible);
    EXPECT_LT(right_outlined_pill.bounds.left, right_edge_left);

    PillBuildParams right_filled = right_outlined;
    right_filled.selected_shape_filled = true;
    right_filled.locked_anchor = PillAnchor{
        .left = right_outlined_pill.bounds.left,
        .top = right_outlined_pill.bounds.top,
        .placement = right_outlined_pill.placement,
    };
    PillLayout const right_filled_pill = Compute_pill_layout(right_filled);
    ASSERT_TRUE(right_filled_pill.visible);
    EXPECT_EQ(right_filled_pill.bounds.left, right_outlined_pill.bounds.left);

    // Live text edit: left-anchored to target.left and appends B I U S toggles.
    PillBuildParams live_text = params;
    live_text.subject = PropertyPillSubjectKind::LiveTextEdit;
    live_text.font_family_label = L"Arial";
    live_text.display_size_value = kDisplaySizePt;
    live_text.live_text_style_flags = {.bold = true, .underline = true};
    PillLayout const text_pill = Compute_pill_layout(live_text);
    ASSERT_TRUE(text_pill.visible);
    EXPECT_EQ(text_pill.bounds.left, target.left);
    ASSERT_NE(text_pill.Find_control(PillControlKind::TextBold), nullptr);
    EXPECT_TRUE(text_pill.Find_control(PillControlKind::TextBold)->active);
    ASSERT_NE(text_pill.Find_control(PillControlKind::TextItalic), nullptr);
    EXPECT_FALSE(text_pill.Find_control(PillControlKind::TextItalic)->active);
    ASSERT_NE(text_pill.Find_control(PillControlKind::TextUnderline), nullptr);
    EXPECT_TRUE(text_pill.Find_control(PillControlKind::TextUnderline)->active);
}

TEST(OverlayPropertyUiTests, SwatchStripSupportsStandardHighlighterAndKeyboardNav) {
    std::array<RectPx, 1> const monitors = {{Standard_monitor()}};

    SwatchStripBuildParams std_params{};
    std_params.is_highlighter = false;
    std_params.anchor_cursor = PointPx{kTargetLeft, kTargetTop};
    std_params.available_monitors = monitors;
    SwatchStripLayout const std_strip = Compute_swatch_strip_layout(std_params);
    ASSERT_TRUE(std_strip.visible);
    EXPECT_EQ(std_strip.items.size(), kStandardStripItemCount);
    EXPECT_EQ(std_strip.items[8].kind, SwatchStripItemKind::CustomColor);
    EXPECT_TRUE(std_strip.items[8].divider_before);
    EXPECT_EQ(std_strip.items[9].kind, SwatchStripItemKind::ColorPicker);
    EXPECT_TRUE(std_strip.items[9].divider_before);
    EXPECT_EQ(std_strip.items[10].kind, SwatchStripItemKind::Eyedropper);

    // Digit keys 1..9 map to 8 presets + custom slot.
    EXPECT_EQ(Swatch_strip_index_for_digit_key(std_strip, L'1'),
              std::optional<size_t>{0});
    EXPECT_EQ(Swatch_strip_index_for_digit_key(std_strip, L'9'),
              std::optional<size_t>{8});

    // Keyboard wrap navigation.
    EXPECT_EQ(Navigate_swatch_strip(std_strip.items.size(), 0u, -1),
              std::optional<size_t>{kStandardStripItemCount - 1});
    EXPECT_EQ(
        Navigate_swatch_strip(std_strip.items.size(), kStandardStripItemCount - 1, 1),
        std::optional<size_t>{0});

    // Highlighter strip has 6 slots, no custom/picker/eyedropper, digit 7 ignored.
    SwatchStripBuildParams hi_params = std_params;
    hi_params.is_highlighter = true;
    SwatchStripLayout const hi_strip = Compute_swatch_strip_layout(hi_params);
    ASSERT_TRUE(hi_strip.visible);
    EXPECT_EQ(hi_strip.items.size(), kHighlighterStripItemCount);
    EXPECT_EQ(Swatch_strip_index_for_digit_key(hi_strip, L'6'),
              std::optional<size_t>{5});
    EXPECT_EQ(Swatch_strip_index_for_digit_key(hi_strip, L'7'), std::nullopt);

    // Clamps cleanly inside monitor when triggered near top-left edge.
    SwatchStripBuildParams edge_params = std_params;
    edge_params.anchor_cursor = PointPx{0, 0};
    SwatchStripLayout const clamped = Compute_swatch_strip_layout(edge_params);
    EXPECT_GE(clamped.bounds.left, 0);
    EXPECT_GE(clamped.bounds.top, 0);
}

TEST(OverlayPropertyUiTests, FontComboBoxOpensAwayFromTextAndFiltersSystemFonts) {
    FontComboModel model;
    std::array<std::wstring_view, 4> const defaults = {
        {L"Arial", L"Times New Roman", L"Courier New", L"Comic Sans MS"}};
    std::vector<std::wstring> const system_fonts = {
        L"Segoe UI", L"Roboto",    L"JetBrains Mono", L"Georgia",
        L"Consolas", L"Calibri",   L"Arial",          L"Verdana",
        L"Tahoma",   L"Trebuchet", L"Cascadia Mono",  L"Bahnschrift",
    };
    model.Set_fonts(defaults, system_fonts);
    model.Open(L"Courier New");
    ASSERT_TRUE(model.Is_open());

    // First 4 entries are configured defaults, entry 4 starts A-Z with divider.
    ASSERT_GE(model.Filtered_entries().size(), 16u);
    EXPECT_EQ(model.Filtered_entries()[0].family, L"Arial");
    EXPECT_EQ(model.Filtered_entries()[2].family, L"Courier New");
    EXPECT_TRUE(model.Filtered_entries()[4].divider_before);
    EXPECT_EQ(model.Filtered_entries()[4].family, L"Arial");
    EXPECT_EQ(model.Highlighted_index(), std::optional<size_t>{2});

    // Type-to-filter ranks prefix matches before substring matches and deduplicates.
    model.Set_filter(L"mono");
    ASSERT_EQ(model.Filtered_entries().size(), 2u);
    EXPECT_EQ(model.Filtered_entries()[0].family, L"Cascadia Mono");
    EXPECT_EQ(model.Filtered_entries()[1].family, L"JetBrains Mono");

    model.Set_filter(L"");
    std::array<RectPx, 1> const monitors = {{Standard_monitor()}};
    RectPx const pill_above = RectPx::From_ltrb(
        kTargetLeft, kTargetTop - kPropertyPillFloatGapPx - kPropertyPillHeightPx,
        kTargetLeft + kPropertyPillFontComboWidthPx + 100,
        kTargetTop - kPropertyPillFloatGapPx);
    RectPx const combo_btn = RectPx::From_ltrb(
        pill_above.left + 32, pill_above.top + 4,
        pill_above.left + 32 + kPropertyPillFontComboWidthPx, pill_above.bottom - 4);

    // FloatingAbove pill opens dropdown UPWARD (away from text below pill!).
    FontDropdownLayout const upward = Compute_font_dropdown_layout({
        .model = &model,
        .combo_button_bounds = combo_btn,
        .pill_bounds = pill_above,
        .pill_placement = PillPlacementMode::FloatingAbove,
        .available_monitors = monitors,
    });
    ASSERT_TRUE(upward.visible);
    EXPECT_TRUE(upward.opens_upward);
    EXPECT_LE(upward.bounds.bottom, pill_above.top);
    EXPECT_FALSE(upward.scrollbar_thumb.Is_empty());

    // DockedTop pill opens dropdown DOWNWARD.
    FontDropdownLayout const downward = Compute_font_dropdown_layout({
        .model = &model,
        .combo_button_bounds = combo_btn,
        .pill_bounds = pill_above,
        .pill_placement = PillPlacementMode::DockedTop,
        .available_monitors = monitors,
    });
    ASSERT_TRUE(downward.visible);
    EXPECT_FALSE(downward.opens_upward);
    EXPECT_GE(downward.bounds.top, pill_above.bottom);
}

TEST(OverlayPropertyUiTests, LiveTextDraftBaseStyleSyncsOnlyForNewDraftNotReEdit) {
    OverlayFixture fixture;
    OverlayController &controller = fixture.controller;
    OpaqueTextLayoutEngine layout_engine;
    controller.Set_text_layout_engine(&layout_engine);

    ASSERT_TRUE(controller.Set_brush_annotation_color(kColorBlueHex));
    ASSERT_TRUE(controller.Set_text_current_font(TextFontChoice::Sans));
    int32_t const initial_step = controller.Tool_size_step(AnnotationToolId::Text);

    // Start new text draft and modify its base style live.
    ASSERT_EQ(controller.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    SnapEdges const empty_edges{};
    OverlayModifierState const no_mods{};
    PointPx const click_pt{kTargetLeft, kTargetTop};
    ASSERT_NE(controller.On_primary_press(no_mods, click_pt, click_pt, std::nullopt, 0,
                                          std::nullopt, Standard_monitor(), empty_edges,
                                          0, 0),
              OverlayAction::None);
    ASSERT_NE(controller.Active_text_edit(), nullptr);
    controller.Active_text_edit()->On_text_input(L"Hello");

    EXPECT_TRUE(controller.Set_active_text_draft_color(kColorGreenHex));
    EXPECT_TRUE(controller.Set_active_text_draft_font_family(L"JetBrains Mono"));
    EXPECT_TRUE(controller.Adjust_active_text_draft_size(2).has_value());
    EXPECT_TRUE(controller.Toggle_active_text_draft_style(TextStyleToggle::Bold));
    EXPECT_TRUE(controller.Active_text_edit()->Active_style_flags().bold);

    // New draft syncs creation defaults!
    EXPECT_EQ(controller.Brush_annotation_color(),
              static_cast<COLORREF>(kColorGreenHex));
    EXPECT_EQ(controller.Text_current_font_family(), L"JetBrains Mono");
    EXPECT_EQ(controller.Tool_size_step(AnnotationToolId::Text), initial_step + 2);

    ASSERT_TRUE(controller.Commit_active_text_edit());
    ASSERT_EQ(controller.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    ASSERT_EQ(controller.Annotations().size(), 1u);

    // Now select and double-click to re-edit that committed text annotation.
    RectPx const bounds =
        std::get<TextAnnotation>(controller.Annotations()[0].data).visual_bounds;
    PointPx const inside{bounds.left + 2, bounds.top + 2};
    (void)controller.On_primary_press(no_mods, inside, inside, std::nullopt, 0,
                                      std::nullopt, Standard_monitor(), empty_edges, 0,
                                      0);
    (void)controller.On_primary_release(no_mods, inside);
    ASSERT_EQ(controller.On_primary_double_press(inside),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_TRUE(controller.Editing_annotation_id().has_value());

    // Editing live re-edit draft MUST NOT mutate creation defaults!
    EXPECT_TRUE(controller.Set_active_text_draft_color(kColorBlueHex));
    EXPECT_TRUE(controller.Set_active_text_draft_font_family(L"Georgia"));
    EXPECT_TRUE(controller.Adjust_active_text_draft_size(-1).has_value());
    EXPECT_EQ(controller.Brush_annotation_color(),
              static_cast<COLORREF>(kColorGreenHex));
    EXPECT_EQ(controller.Text_current_font_family(), L"JetBrains Mono");
    EXPECT_EQ(controller.Tool_size_step(AnnotationToolId::Text), initial_step + 2);

    ASSERT_TRUE(controller.Commit_active_text_edit());
    auto const &re_edited = std::get<TextAnnotation>(controller.Annotations()[0].data);
    EXPECT_EQ(re_edited.base_style.color, static_cast<COLORREF>(kColorBlueHex));
    EXPECT_EQ(re_edited.base_style.font_family, L"Georgia");
    EXPECT_EQ(re_edited.base_style.point_size,
              Text_point_size_from_step(initial_step + 1));
}

TEST(OverlayPropertyUiTests, DirectEndpointArrowheadCapsOffsetAndHitTestCleanly) {
    LineAnnotation line{};
    line.start = PointPx{kLineStartX, kLineStartY};
    line.end = PointPx{kLineEndX, kLineEndY};
    line.arrow_start = false;
    line.arrow_end = true;

    LineArrowCapGeometry const start_cap =
        Compute_line_arrow_cap(line, AnnotationLineEndpoint::Start, Standard_monitor());
    LineArrowCapGeometry const end_cap =
        Compute_line_arrow_cap(line, AnnotationLineEndpoint::End, Standard_monitor());

    EXPECT_EQ(start_cap.center,
              (PointPx{kLineStartX - kLineArrowCapOffsetPx, kLineStartY}));
    EXPECT_EQ(end_cap.center, (PointPx{kLineEndX + kLineArrowCapOffsetPx, kLineEndY}));
    EXPECT_FALSE(start_cap.has_arrow);
    EXPECT_TRUE(end_cap.has_arrow);

    EXPECT_EQ(Hit_test_line_arrow_caps(line, start_cap.center, Standard_monitor()),
              std::optional<AnnotationLineEndpoint>{AnnotationLineEndpoint::Start});
    EXPECT_EQ(Hit_test_line_arrow_caps(line, end_cap.center, Standard_monitor()),
              std::optional<AnnotationLineEndpoint>{AnnotationLineEndpoint::End});
    // Midpoint and endpoint drag handle itself must NOT trigger arrow caps.
    EXPECT_EQ(Hit_test_line_arrow_caps(line, line.start, Standard_monitor()),
              std::nullopt);
    EXPECT_EQ(Hit_test_line_arrow_caps(line, line.end, Standard_monitor()),
              std::nullopt);

    // Near monitor edge: cap nudges perpendicularly inside bounds instead of clipping.
    LineAnnotation edge_line = line;
    edge_line.start = PointPx{kNearEdgeCoord, kLineStartY};
    LineArrowCapGeometry const edge_cap = Compute_line_arrow_cap(
        edge_line, AnnotationLineEndpoint::Start, Standard_monitor());
    EXPECT_GE(edge_cap.center.x - kLineArrowCapDiameterPx / 2, 0);
    EXPECT_NE(edge_cap.center, edge_line.start);
    // Curved spline: endpoint caps follow the spline's outward endpoint tangents
    // rather than the horizontal straight chord between start and end.
    LineAnnotation spline = line;
    spline.control_points.push_back(
        PointPx{(kLineStartX + kLineEndX) / 2, kLineStartY - 100});
    LineArrowCapGeometry const spline_start_cap = Compute_line_arrow_cap(
        spline, AnnotationLineEndpoint::Start, Standard_monitor());
    LineArrowCapGeometry const spline_end_cap =
        Compute_line_arrow_cap(spline, AnnotationLineEndpoint::End, Standard_monitor());
    EXPECT_LT(spline_start_cap.dir_x, 0.0F);
    EXPECT_GT(spline_start_cap.dir_y, 0.0F);
    EXPECT_GT(spline_end_cap.dir_x, 0.0F);
    EXPECT_GT(spline_end_cap.dir_y, 0.0F);
    EXPECT_GT(spline_start_cap.center.y, spline.start.y);
    EXPECT_GT(spline_end_cap.center.y, spline.end.y);
    EXPECT_EQ(
        Hit_test_line_arrow_caps(spline, spline_start_cap.center, Standard_monitor()),
        std::optional<AnnotationLineEndpoint>{AnnotationLineEndpoint::Start});
    EXPECT_EQ(
        Hit_test_line_arrow_caps(spline, spline_end_cap.center, Standard_monitor()),
        std::optional<AnnotationLineEndpoint>{AnnotationLineEndpoint::End});
}

TEST(OverlayPropertyUiTests, OpacityPresetClosestMatchWorksAcrossRange) {
    EXPECT_EQ(Closest_highlighter_opacity_preset_index(kOpacityHalf), 2u);
    EXPECT_EQ(Closest_highlighter_opacity_preset_index(1), 0u);
    EXPECT_EQ(Closest_highlighter_opacity_preset_index(100),
              kHighlighterOpacityPresets.size() - 1);
}
