#pragma once

#include "greenflame_core/text_annotation_types.h"

namespace greenflame::core {

inline constexpr size_t kAnnotationColorSlotCount = 8;
inline constexpr size_t kHighlighterColorSlotCount = 6;

using AnnotationColorPalette = std::array<COLORREF, kAnnotationColorSlotCount>;
using HighlighterColorPalette = std::array<COLORREF, kHighlighterColorSlotCount>;

[[nodiscard]] constexpr COLORREF Make_colorref(uint8_t red, uint8_t green,
                                               uint8_t blue) noexcept {
    return static_cast<COLORREF>(red) | (static_cast<COLORREF>(green) << 8u) |
           (static_cast<COLORREF>(blue) << 16u);
}

inline constexpr AnnotationColorPalette kDefaultAnnotationColorPalette = {
    {Make_colorref(0x00, 0x00, 0x00), Make_colorref(0xFF, 0x00, 0x00),
     Make_colorref(0x00, 0xFF, 0x00), Make_colorref(0x00, 0x00, 0xFF),
     Make_colorref(0xFF, 0xFF, 0x00), Make_colorref(0xFF, 0x00, 0xFF),
     Make_colorref(0x00, 0xFF, 0xFF), Make_colorref(0xFF, 0xFF, 0xFF)}};

inline constexpr HighlighterColorPalette kDefaultHighlighterColorPalette = {
    {Make_colorref(0xF7, 0xEB, 0x62), Make_colorref(0x7F, 0xE3, 0x6A),
     Make_colorref(0xFF, 0xB4, 0x4D), Make_colorref(0xFF, 0x79, 0xB9),
     Make_colorref(0x64, 0xC7, 0xFF), Make_colorref(0xC3, 0x8C, 0xFF)}};

inline constexpr COLORREF kDefaultCustomAnnotationColor =
    Make_colorref(0xFF, 0x80, 0x00); // Orange (distinct from all 8 presets)

inline constexpr int32_t kDefaultAnnotationColorIndex = 0;
inline constexpr int32_t kDefaultHighlighterColorIndex = 0;
inline constexpr int32_t kDefaultHighlighterOpacityPercent = 33;
inline constexpr std::array<int32_t, 5> kHighlighterOpacityPresets = {
    {25, 33, 50, 66, 75}};

[[nodiscard]] constexpr size_t Text_font_choice_index(TextFontChoice choice) noexcept {
    switch (choice) {
    case TextFontChoice::Sans:
        return 0;
    case TextFontChoice::Serif:
        return 1;
    case TextFontChoice::Mono:
        return 2;
    case TextFontChoice::Art:
        return 3;
    }
    return 0;
}

[[nodiscard]] constexpr int32_t Clamp_color_index(int32_t index,
                                                  size_t slot_count) noexcept {
    if (slot_count == 0) {
        return 0;
    }
    return std::clamp(index, 0, static_cast<int32_t>(slot_count) - 1);
}

[[nodiscard]] constexpr int32_t Clamp_annotation_color_index(int32_t index) noexcept {
    return Clamp_color_index(index, kAnnotationColorSlotCount);
}

[[nodiscard]] constexpr int32_t Clamp_highlighter_color_index(int32_t index) noexcept {
    return Clamp_color_index(index, kHighlighterColorSlotCount);
}

[[nodiscard]] constexpr size_t
Closest_highlighter_opacity_preset_index(int32_t opacity_percent) noexcept {
    size_t best_index = 0;
    int32_t best_distance = std::numeric_limits<int32_t>::max();
    for (size_t i = 0; i < kHighlighterOpacityPresets.size(); ++i) {
        int32_t const preset = kHighlighterOpacityPresets[i];
        int32_t const distance = preset >= opacity_percent ? (preset - opacity_percent)
                                                           : (opacity_percent - preset);
        if (distance < best_distance) {
            best_distance = distance;
            best_index = i;
        }
    }
    return best_index;
}

} // namespace greenflame::core
