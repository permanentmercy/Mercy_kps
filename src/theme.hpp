#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>

namespace mercy::theme {

// Monochrome OLED Dark Design Tokens (Single Source of Truth matching core/theme.py)
inline constexpr COLORREF kBgBase = RGB(9, 9, 11);           // #09090B
inline constexpr COLORREF kBgCanvas = RGB(12, 12, 15);       // #0C0C0F
inline constexpr COLORREF kBgFloating = RGB(14, 14, 17);     // #0E0E11 (alpha 242)
inline constexpr COLORREF kBgSurface = RGB(17, 17, 20);      // #111114
inline constexpr COLORREF kBgElevated = RGB(20, 20, 23);     // #141417
inline constexpr COLORREF kBgControl = RGB(24, 24, 27);      // #18181B
inline constexpr COLORREF kBgHover = RGB(34, 34, 38);        // #222226
inline constexpr COLORREF kBgPressed = RGB(15, 15, 18);      // #0F0F12

inline constexpr COLORREF kBorderSubtle = RGB(30, 30, 34);   // #1E1E22
inline constexpr COLORREF kBorderCard = RGB(34, 34, 38);     // #222226
inline constexpr COLORREF kBorderDefault = RGB(39, 39, 42);  // #27272A
inline constexpr COLORREF kBorderFloating = RGB(44, 44, 50); // #2C2C32
inline constexpr COLORREF kBorderStrong = RGB(63, 63, 70);   // #3F3F46
inline constexpr COLORREF kBorderHover = RGB(82, 82, 91);    // #52525B
inline constexpr COLORREF kBorderFocus = RGB(250, 250, 250); // #FAFAFA

inline constexpr COLORREF kTextPrimary = RGB(250, 250, 250); // #FAFAFA
inline constexpr COLORREF kTextSecondary = RGB(228, 228, 231); // #E4E4E7
inline constexpr COLORREF kTextSoft = RGB(212, 212, 216);    // #D4D4D8
inline constexpr COLORREF kTextMuted = RGB(161, 161, 170);   // #A1A1AA
inline constexpr COLORREF kTextDim = RGB(113, 113, 122);     // #71717A
inline constexpr COLORREF kTextSubtle = RGB(82, 82, 91);     // #52525B

inline constexpr COLORREF kAccent = RGB(250, 250, 250);      // #FAFAFA
inline constexpr COLORREF kAccentHover = RGB(228, 228, 231); // #E4E4E7
inline constexpr COLORREF kAccentPressed = RGB(212, 212, 216); // #D4D4D8
inline constexpr COLORREF kAccentFg = RGB(9, 9, 11);         // #09090B

inline constexpr COLORREF kDanger = RGB(239, 68, 68);        // #EF4444
inline constexpr COLORREF kDangerFg = RGB(248, 113, 113);    // #F87171
inline constexpr COLORREF kDangerFgHover = RGB(252, 165, 165); // #FCA5A5
inline constexpr COLORREF kDangerBg = RGB(20, 17, 18);       // #141112
inline constexpr COLORREF kDangerBgHover = RGB(36, 18, 20);  // #241214
inline constexpr COLORREF kDangerBgPressed = RGB(26, 13, 14); // #1A0D0E
inline constexpr COLORREF kDangerBorder = RGB(59, 29, 30);   // #3B1D1E
inline constexpr COLORREF kCloseHover = RGB(220, 38, 38);    // #DC2626
inline constexpr COLORREF kClosePressed = RGB(185, 28, 28);  // #B91C1C

inline constexpr COLORREF kCheckerLight = RGB(72, 72, 76);   // #48484C
inline constexpr COLORREF kCheckerDark = RGB(42, 42, 46);    // #2A2A2E

inline Gdiplus::Color gdip(COLORREF c, BYTE a = 255) {
    return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
}

inline void enable_dwm_rounded_corners(HWND hwnd) {
    if (!hwnd) return;
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    constexpr DWORD kDwmwaBorderColor = 34;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    DWORD pref = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &pref, sizeof(pref));
    COLORREF border = kBorderCard;
    DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &border, sizeof(border));
}

}  // namespace mercy::theme
