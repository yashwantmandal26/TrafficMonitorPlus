// TrafficMonitorPlus - Background GitHub Release Checker
#pragma once
#include "pch.h"
#include "types.h"
#include <thread>

namespace tmp {

struct UpdateInfo {
    bool         check_succeeded = false;
    bool         update_available = false;
    std::wstring latest_version;
    std::wstring release_notes;
    std::wstring download_url;
    std::wstring setup_url;
    std::wstring setup_name;
    std::wstring zip_url;
    std::wstring zip_name;
    std::wstring checksums_url;
};

class Updater {
public:
    Updater() = default;
    ~Updater() { if (m_worker.joinable()) m_worker.join(); }

    /// Checks for updates asynchronously in a background worker thread.
    void CheckForUpdatesAsync(std::function<void(const UpdateInfo&)> on_result);

    /// Synchronous check (used in background thread)
    static UpdateInfo CheckForUpdatesSync();

    /// Parse a GitHub Releases JSON payload against a local version.
    static UpdateInfo ParseReleaseJson(const std::string& json_text, int local_major, int local_minor, int local_patch);

    /// Parse expected SHA-256 hex digest for asset_name from SHA256SUMS.txt content.
    static std::wstring ParseSha256Sums(const std::string& manifest_text, const std::wstring& asset_name);

    /// Validate that an asset download URL uses HTTPS on a trusted GitHub host.
    static bool IsTrustedDownloadUrl(const std::wstring& url);

    /// Download, SHA-256 verify, and stage an update script that applies only the update and relaunches.
    static bool StageAndLaunchUpdate(const UpdateInfo& info, const fs::path& current_exe_path, std::wstring& error_out);

    /// Version comparison helper (public for testing and validation)
    static bool IsNewerVersion(const std::wstring& remote, int local_major, int local_minor, int local_patch);

private:
    std::thread m_worker;
};

} // namespace tmp
