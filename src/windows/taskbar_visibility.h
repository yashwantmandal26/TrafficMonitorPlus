#pragma once
#include "pch.h"
#include <string_view>
#include <initializer_list>

namespace tmp::detail {
inline bool IsTaskbarFullyExposed(const RECT& taskbar, const RECT& monitor, UINT dpi) {
    RECT visible{};
    if (!IntersectRect(&visible, &taskbar, &monitor)) return false;

    // Explorer can leave a thin activation strip at any edge of the monitor.
    // Allow minor rounding at scaled display boundaries, but wait for the bar itself.
    const LONG width = taskbar.right - taskbar.left;
    const LONG height = taskbar.bottom - taskbar.top;
    const LONG visible_thickness = width >= height ? visible.bottom - visible.top : visible.right - visible.left;
    return visible_thickness >= MulDiv(10, dpi, 96) &&
           (std::min)(width, height) - visible_thickness <= MulDiv(2, dpi, 96);
}

// Shell panels can use a monitor-sized input/dismiss surface even though only
// the small flyout is painted. Their window bounds do not mean fullscreen video.
inline bool IsShellSurface(std::wstring_view window_class,std::wstring_view process_name_lower={}) {
    for(const auto name:{
        L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",L"NotifyIconOverflowWindow",
        L"TopLevelWindowForOverflowXamlIsland",L"#32768",L"Progman",L"WorkerW",
        L"MultitaskingViewFrame",L"XamlExplorerHostIslandWindow",L"ForegroundStaging",
        L"TaskSwitcherWnd",L"TaskListThumbnailWnd",L"EdgeUiInputTopWndClass",
        L"EdgeUiInputWndClass",L"Shell_LightDismissOverlay",L"LivePreview",
        L"ControlCenterWindow"
    })if(window_class==name)return true;

    // Shell hosting processes use both CoreWindow and composition-bridge hosts.
    // Do not restrict their exclusion to one UI framework's window class.
    for(const auto process:{L"shellexperiencehost.exe",L"shellhost.exe",
        L"startmenuexperiencehost.exe",L"searchhost.exe",L"searchapp.exe",L"textinputhost.exe"
    })if(process_name_lower==process)return true;

    // Explorer's file windows (including F11) remain ordinary application
    // windows. Only its shell CoreWindow surface is excluded here.
    return window_class==L"Windows.UI.Core.CoreWindow"&&process_name_lower==L"explorer.exe";
}
}
