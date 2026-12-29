#include "greenflame_core/selection_wheel.h"

namespace greenflame::core {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegreesToRadians = kPi / 180.0f;
constexpr PointPx kWheelCenter{400, 300};
constexpr float kMidRadiusPx =
    (static_cast<float>(kSelectionWheelOuterDiameterPx) / 2.0f +
     (static_cast<float>(kSelectionWheelOuterDiameterPx) / 2.0f -
      kSelectionWheelWidthPx)) /
    2.0f;
constexpr float kSixOClockDegrees = 90.0f;

[[nodiscard]] PointPx Point_at_polar(PointPx center, float radius,
                                     float angle_degrees) noexcept {
    float const rad = angle_degrees * kDegreesToRadians;
    return PointPx{
        center.x + static_cast<int32_t>(std::lround(radius * std::cos(rad))),
        center.y + static_cast<int32_t>(std::lround(radius * std::sin(rad))),
    };
}

} // namespace

TEST(SelectionWheelTests, NineSlotRingAnchorsCustomSlotAtSixOClock) {
    SelectionWheelSegmentGeometry const custom_geo =
        Get_selection_wheel_segment_geometry(kAnnotationWheelCustomSlotIndex,
                                             kAnnotationWheelSegmentCount);
    EXPECT_NEAR(custom_geo.center_angle_degrees, kSixOClockDegrees, 0.01f);

    for (size_t seg = 0; seg < kAnnotationWheelSegmentCount; ++seg) {
        SelectionWheelSegmentGeometry const geo =
            Get_selection_wheel_segment_geometry(seg, kAnnotationWheelSegmentCount);
        PointPx const pt =
            Point_at_polar(kWheelCenter, kMidRadiusPx, geo.center_angle_degrees);
        EXPECT_EQ(Hit_test_selection_wheel_segment(kWheelCenter, pt,
                                                   kAnnotationWheelSegmentCount),
                  std::optional<size_t>{seg});
    }
}

TEST(SelectionWheelTests, SixSlotHighlighterRingHitTestsCleanly) {
    for (size_t seg = 0; seg < kHighlighterColorSlotCount; ++seg) {
        SelectionWheelSegmentGeometry const geo =
            Get_selection_wheel_segment_geometry(seg, kHighlighterColorSlotCount);
        PointPx const pt =
            Point_at_polar(kWheelCenter, kMidRadiusPx, geo.center_angle_degrees);
        EXPECT_EQ(Hit_test_selection_wheel_segment(kWheelCenter, pt,
                                                   kHighlighterColorSlotCount),
                  std::optional<size_t>{seg});
    }

    // Center hole does not hit any ring segment.
    EXPECT_EQ(Hit_test_selection_wheel_segment(kWheelCenter, kWheelCenter,
                                               kHighlighterColorSlotCount),
              std::nullopt);
}

TEST(SelectionWheelTests, SegmentVisualMetricsInflateSelectedAndHovered) {
    SelectionWheelSegmentVisualMetrics const normal =
        Get_selection_wheel_segment_visual_metrics(0, 1u, 2u);
    SelectionWheelSegmentVisualMetrics const selected =
        Get_selection_wheel_segment_visual_metrics(1, 1u, 2u);
    SelectionWheelSegmentVisualMetrics const hovered =
        Get_selection_wheel_segment_visual_metrics(2, 1u, 2u);

    EXPECT_EQ(normal.state, SelectionWheelSegmentVisualState::Normal);
    EXPECT_EQ(selected.state, SelectionWheelSegmentVisualState::Selected);
    EXPECT_EQ(hovered.state, SelectionWheelSegmentVisualState::Hovered);
    EXPECT_GT(selected.outer_radius_px, normal.outer_radius_px);
    EXPECT_GT(hovered.outer_radius_px, selected.outer_radius_px);
    EXPECT_LT(hovered.inner_radius_px, normal.inner_radius_px);
}

TEST(SelectionWheelTests, CustomActionTabsHugSixOClockAndHitTest) {
    CustomWheelTabVisualMetrics const picker =
        Get_custom_wheel_tab_visual_metrics(CustomWheelActionTab::ColorPicker);
    CustomWheelTabVisualMetrics const eyedropper =
        Get_custom_wheel_tab_visual_metrics(CustomWheelActionTab::Eyedropper);

    float const picker_mid_r = (picker.inner_radius_px + picker.outer_radius_px) / 2.0f;
    float const drop_mid_r =
        (eyedropper.inner_radius_px + eyedropper.outer_radius_px) / 2.0f;

    PointPx const picker_pt =
        Point_at_polar(kWheelCenter, picker_mid_r, picker.center_angle_degrees);
    PointPx const drop_pt =
        Point_at_polar(kWheelCenter, drop_mid_r, eyedropper.center_angle_degrees);

    EXPECT_EQ(Hit_test_custom_wheel_tab(kWheelCenter, picker_pt),
              std::optional<CustomWheelActionTab>{CustomWheelActionTab::ColorPicker});
    EXPECT_EQ(Hit_test_custom_wheel_tab(kWheelCenter, drop_pt),
              std::optional<CustomWheelActionTab>{CustomWheelActionTab::Eyedropper});
    EXPECT_EQ(Hit_test_custom_wheel_tab(kWheelCenter, kWheelCenter), std::nullopt);
}

} // namespace greenflame::core
