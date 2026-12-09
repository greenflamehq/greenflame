#pragma once

namespace greenflame {

inline constexpr float kByteMax = 255.f; // Largest 8-bit channel value.

[[nodiscard]] constexpr D2D1_COLOR_F
Make_d2d_color(uint8_t red, uint8_t green, uint8_t blue, float alpha = 1.f) noexcept {
    constexpr float d2d_color_scale = 1.f / kByteMax;
    return {static_cast<float>(red) * d2d_color_scale,
            static_cast<float>(green) * d2d_color_scale,
            static_cast<float>(blue) * d2d_color_scale, alpha};
}

// Brand palette, matching the Greenflame website (greenflamehq.github.io).
inline constexpr uint8_t kBrandGreenRed = 119; // #77ca00, accent
inline constexpr uint8_t kBrandGreenGreen = 202;
inline constexpr uint8_t kBrandGreenBlue = 0;
inline constexpr D2D1_COLOR_F kBrandGreen =
    Make_d2d_color(kBrandGreenRed, kBrandGreenGreen, kBrandGreenBlue);
inline constexpr D2D1_COLOR_F kBrandPaper = Make_d2d_color(238, 236, 223);    // #eeecdf
inline constexpr D2D1_COLOR_F kBrandInk = Make_d2d_color(26, 27, 23);         // #1a1b17
inline constexpr D2D1_COLOR_F kBrandCallout = Make_d2d_color(226, 224, 211);  // #e2e0d3
inline constexpr D2D1_COLOR_F kBrandRule = Make_d2d_color(192, 192, 178);     // #c0c0b2
inline constexpr D2D1_COLOR_F kBrandBackdrop = Make_d2d_color(220, 218, 207); // #dcdacf
// Ink one third toward paper, for icon strokes.
inline constexpr D2D1_COLOR_F kBrandInkSoft = Make_d2d_color(96, 96, 89);

// Back to 8-bit channels, for the GDI palette.
[[nodiscard]] constexpr uint8_t Channel_to_byte(float channel) noexcept {
    return static_cast<uint8_t>(channel * kByteMax + 0.5f);
}

[[nodiscard]] constexpr COLORREF Brand_colorref(D2D1_COLOR_F color) noexcept {
    return RGB(Channel_to_byte(color.r), Channel_to_byte(color.g),
               Channel_to_byte(color.b));
}

// Shared Direct2D overlay palette.
inline constexpr D2D1_COLOR_F kBorderColor =
    kBrandGreen; // Selection border, crosshair, help accent
inline constexpr D2D1_COLOR_F kCoordTooltipBg = kBrandPaper;
inline constexpr D2D1_COLOR_F kCoordTooltipText = kBrandInk; // Tooltip text + border
inline constexpr float kCoordTooltipAlpha = 1.f;
inline constexpr D2D1_COLOR_F kOverlayButtonFillColor = kCoordTooltipBg;
inline constexpr D2D1_COLOR_F kOverlayButtonOutlineColor = kBrandInkSoft;
inline constexpr D2D1_COLOR_F kMagnifierCheckerDark = Make_d2d_color(168, 168, 168);
inline constexpr D2D1_COLOR_F kMagnifierCheckerLight = Make_d2d_color(224, 224, 224);

// GDI/GDI+ toast palette.
inline constexpr COLORREF kToastBackground = Brand_colorref(kBrandPaper);
inline constexpr COLORREF kToastTitleText = Brand_colorref(kBrandInk);
inline constexpr COLORREF kToastBodyText = Brand_colorref(kBrandInk);
inline constexpr COLORREF kToastBorder = Brand_colorref(kBrandRule);
inline constexpr COLORREF kToastCloseHover = Brand_colorref(kBrandCallout);
inline constexpr COLORREF kToastClosePressed = Brand_colorref(kBrandBackdrop);
inline constexpr COLORREF kToastAccentInfo =
    RGB(kBrandGreenRed, kBrandGreenGreen, kBrandGreenBlue);
inline constexpr COLORREF kToastAccentWarning = RGB(240, 173, 78);
inline constexpr COLORREF kToastAccentError = RGB(217, 83, 79);
inline constexpr COLORREF kToastIconGlyphInfo = Brand_colorref(kBrandInk);
inline constexpr COLORREF kToastIconGlyphLight = RGB(255, 255, 255);
inline constexpr COLORREF kToastIconGlyphWarning = RGB(64, 48, 0);
inline constexpr COLORREF kToastLinkText = RGB(0, 102, 204);

} // namespace greenflame
