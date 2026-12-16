// TrafficMonitorPlus - AutoStart Registry Management
#pragma once
#include "../pch.h"
#include <taskschd.h>

namespace tmp {

// Standard per-user startup and optional administrator-approved sensor startup.
class AutoStart {
public:
    // Check whether the startup task is enabled.
    static bool IsEnabled();

    // Preserve an existing matching elevated task or configure standard startup.
    static bool Enable(const std::wstring& exe_path, bool elevated = false);
    // Start this executable through its already-approved elevated task.
    static bool RunElevated();

    // Remove startup task and any legacy Run entry.
    static bool Disable();

    // Returns the full path of the currently running executable.
    static std::wstring GetCurrentExePath();

    // Check whether an existing Task Scheduler task matches the desired configuration and executable path.
    // Memory safe (RAII BSTR management, no double-free).
    static bool IsMatchingTask(IRegisteredTask* existing, const std::wstring& exe_path);

    // Returns the per-user scheduled task name.
    static std::wstring GetTaskName();

    // Returns the current user's string SID.
    static std::wstring GetCurrentUserSid();
};

} // namespace tmp
