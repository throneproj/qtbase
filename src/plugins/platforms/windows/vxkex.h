// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

#ifndef VXKEX_H
#define VXKEX_H

#include <QtCore/qt_windows.h>
#include <shellscalingapi.h>

#include <initializer_list>

// Stand-ins for the per-DPI functions of Windows 8.1 and 10 where they are missing.
// GetSystemMetrics() and SystemParametersInfo() report a DPI-aware process values
// scaled to the system DPI, so that is the baseline to scale from.

namespace vxkex {

inline UINT WINAPI GetDpiForSystem()
{
    if (!IsProcessDPIAware())
        return USER_DEFAULT_SCREEN_DPI;
    static const UINT systemDpi = [] {
        UINT result = USER_DEFAULT_SCREEN_DPI;
        if (const HDC hdc = GetDC(nullptr)) {
            if (const int dpi = GetDeviceCaps(hdc, LOGPIXELSX); dpi > 0)
                result = UINT(dpi);
            ReleaseDC(nullptr, hdc);
        }
        return result;
    }();
    return systemDpi;
}

inline UINT WINAPI GetDpiForWindow(HWND hwnd)
{
    return IsWindow(hwnd) ? vxkex::GetDpiForSystem() : 0;
}

inline HRESULT WINAPI GetDpiForMonitor(HMONITOR, MONITOR_DPI_TYPE dpiType, UINT *dpiX, UINT *dpiY)
{
    if (dpiType < MDT_EFFECTIVE_DPI || dpiType > MDT_RAW_DPI || !dpiX || !dpiY)
        return E_INVALIDARG;
    *dpiX = *dpiY = vxkex::GetDpiForSystem();
    return S_OK;
}

inline int scaleFromSystemDpi(int value, UINT dpi)
{
    return MulDiv(value, int(dpi), int(vxkex::GetDpiForSystem()));
}

inline int WINAPI GetSystemMetricsForDpi(int index, UINT dpi)
{
    const int value = GetSystemMetrics(index);
    switch (index) {
    case SM_CXVSCROLL:
    case SM_CYHSCROLL:
    case SM_CYCAPTION:
    case SM_CYVTHUMB:
    case SM_CXHTHUMB:
    case SM_CXICON:
    case SM_CYICON:
    case SM_CXCURSOR:
    case SM_CYCURSOR:
    case SM_CYMENU:
    case SM_CYVSCROLL:
    case SM_CXHSCROLL:
    case SM_CXSIZE:
    case SM_CYSIZE:
    case SM_CXFRAME:
    case SM_CYFRAME:
    case SM_CXICONSPACING:
    case SM_CYICONSPACING:
    case SM_CXSMICON:
    case SM_CYSMICON:
    case SM_CYSMCAPTION:
    case SM_CXSMSIZE:
    case SM_CYSMSIZE:
    case SM_CXMENUSIZE:
    case SM_CYMENUSIZE:
    case SM_CXMENUCHECK:
    case SM_CYMENUCHECK:
    case SM_CXPADDEDBORDER:
        return vxkex::scaleFromSystemDpi(value, dpi);
    default:
        break;
    }
    return value;
}

inline void scaleLogFont(LOGFONT *logFont, UINT dpi)
{
    logFont->lfHeight = vxkex::scaleFromSystemDpi(logFont->lfHeight, dpi);
    logFont->lfWidth = vxkex::scaleFromSystemDpi(logFont->lfWidth, dpi);
}

inline BOOL WINAPI SystemParametersInfoForDpi(UINT action, UINT param, PVOID data, UINT winIni,
                                              UINT dpi)
{
    switch (action) {
    case SPI_GETICONTITLELOGFONT:
        if (!SystemParametersInfo(action, param, data, winIni))
            return FALSE;
        vxkex::scaleLogFont(static_cast<LOGFONT *>(data), dpi);
        return TRUE;
    case SPI_GETICONMETRICS: {
        if (!SystemParametersInfo(action, param, data, winIni))
            return FALSE;
        auto *metrics = static_cast<ICONMETRICS *>(data);
        metrics->iHorzSpacing = vxkex::scaleFromSystemDpi(metrics->iHorzSpacing, dpi);
        metrics->iVertSpacing = vxkex::scaleFromSystemDpi(metrics->iVertSpacing, dpi);
        vxkex::scaleLogFont(&metrics->lfFont, dpi);
        return TRUE;
    }
    case SPI_GETNONCLIENTMETRICS: {
        if (!SystemParametersInfo(action, param, data, winIni))
            return FALSE;
        auto *metrics = static_cast<NONCLIENTMETRICS *>(data);
        for (int *value : { &metrics->iBorderWidth, &metrics->iScrollWidth,
                            &metrics->iScrollHeight, &metrics->iCaptionWidth,
                            &metrics->iCaptionHeight, &metrics->iSmCaptionWidth,
                            &metrics->iSmCaptionHeight, &metrics->iMenuWidth,
                            &metrics->iMenuHeight }) {
            *value = vxkex::scaleFromSystemDpi(*value, dpi);
        }
        for (LOGFONT *logFont : { &metrics->lfCaptionFont, &metrics->lfSmCaptionFont,
                                  &metrics->lfMenuFont, &metrics->lfStatusFont,
                                  &metrics->lfMessageFont }) {
            vxkex::scaleLogFont(logFont, dpi);
        }
        if (metrics->cbSize >= sizeof(NONCLIENTMETRICS))
            metrics->iPaddedBorderWidth = vxkex::scaleFromSystemDpi(metrics->iPaddedBorderWidth, dpi);
        return TRUE;
    }
    default:
        break;
    }
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

// The non-client area is not DPI-scaled before Windows 10 1607, so the frame
// keeps the size it has at the system DPI.
inline BOOL WINAPI AdjustWindowRectExForDpi(LPRECT rect, DWORD style, BOOL menu, DWORD exStyle,
                                            UINT)
{
    return AdjustWindowRectEx(rect, style, menu, exStyle);
}

} // namespace vxkex

#endif // VXKEX_H
