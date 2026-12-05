// TrafficMonitorPlus - Guard against accidentally terminating critical Windows processes/services
// Copyright (C) 2026 Yashwant Mandal
#pragma once
#include <algorithm>
#include <cwctype>
#include <string>
#include <string_view>

namespace tmp {

inline bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

inline bool ContainsIgnoreCase(std::wstring_view haystack, std::wstring_view needle) {
    if (needle.empty() || haystack.size() < needle.size()) return false;
    auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
        [](wchar_t c1, wchar_t c2) { return std::towlower(c1) == std::towlower(c2); });
    return it != haystack.end();
}

inline std::wstring_view BasenameOf(std::wstring_view path) {
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring_view::npos ? path : path.substr(pos + 1);
}

inline bool IsSystemCriticalProcess(std::wstring_view name,
                                    std::wstring_view executable_path = {},
                                    bool is_service = false) {
    if (is_service) return true;

    const std::wstring_view exe = BasenameOf(name.empty() ? executable_path : name);
    if (exe.empty()) return false;

    // Benign interactive tools inside Windows folders should not trigger system-crash warnings.
    static constexpr const wchar_t* kInteractiveAllowed[] = {
        L"notepad.exe", L"calc.exe", L"mspaint.exe", L"cmd.exe", L"powershell.exe",
        L"pwsh.exe", L"wt.exe", L"snippingtool.exe", L"write.exe"
    };
    for (const auto* ok : kInteractiveAllowed) {
        if (EqualsIgnoreCase(exe, ok)) return false;
    }

    static constexpr const wchar_t* kCriticalNames[] = {
        L"System", L"Registry", L"Memory Compression", L"Idle",
        L"smss.exe", L"csrss.exe", L"wininit.exe", L"services.exe", L"lsass.exe",
        L"lsaiso.exe", L"winlogon.exe", L"fontdrvhost.exe", L"dwm.exe", L"svchost.exe",
        L"sihost.exe", L"taskhostw.exe", L"ctfmon.exe", L"conhost.exe", L"dllhost.exe",
        L"rundll32.exe", L"WmiPrvSE.exe", L"dashost.exe", L"audiodg.exe", L"spoolsv.exe",
        L"wlanext.exe", L"slui.exe", L"sppsvc.exe", L"explorer.exe", L"ShellHost.exe",
        L"ShellExperienceHost.exe", L"StartMenuExperienceHost.exe", L"SearchHost.exe",
        L"SearchIndexer.exe", L"SearchApp.exe", L"TextInputHost.exe", L"RuntimeBroker.exe",
        L"ApplicationFrameHost.exe", L"LockApp.exe", L"SystemSettings.exe",
        L"Widgets.exe", L"WidgetService.exe", L"AggregatorHost.exe", L"backgroundTaskHost.exe",
        L"MsMpEng.exe", L"NisSrv.exe", L"SecurityHealthService.exe", L"SecurityHealthSystray.exe",
        L"smartscreen.exe", L"MpDefenderCoreService.exe", L"TiWorker.exe",
        L"TrustedInstaller.exe", L"MoUsoCoreWorker.exe", L"UsoClient.exe", L"wuauclt.exe",
        L"WerFault.exe", L"wermgr.exe", L"nvdisplay.container.exe", L"atiesrxx.exe",
        L"atieclxx.exe", L"amdrsserv.exe", L"igfxCUIService.exe", L"igfxEM.exe",
        L"RtkAudUService64.exe", L"vmmem", L"vmmemWSL", L"wslservice.exe",
        L"ntoskrnl.exe", L"taskmgr.exe"
    };
    for (const auto* crit : kCriticalNames) {
        if (EqualsIgnoreCase(exe, crit)) return true;
    }

    if (!executable_path.empty()) {
        static constexpr const wchar_t* kSystemFolders[] = {
            L"\\Windows\\System32\\",
            L"\\Windows\\SysWOW64\\",
            L"\\Windows\\SystemApps\\",
            L"\\Windows\\WinSxS\\",
            L"\\Windows\\servicing\\",
            L"\\ProgramData\\Microsoft\\Windows Defender\\"
        };
        for (const auto* folder : kSystemFolders) {
            if (ContainsIgnoreCase(executable_path, folder)) return true;
        }
    }

    return false;
}

} // namespace tmp
