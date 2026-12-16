// TrafficMonitorPlus - Background GitHub Release Checker & In-App Updater
#include "pch.h"
#include "config/updater.h"
#include "utils/string_utils.h"
#include "../lib/json.hpp"
#include <winhttp.h>
#include <bcrypt.h>

namespace tmp {

using json = nlohmann::json;

namespace {

std::optional<std::array<int, 3>> ParseVersion(std::wstring_view tag) {
    if (!tag.empty() && (tag.front() == L'v' || tag.front() == L'V')) tag.remove_prefix(1);
    std::array<int, 3> version{};
    for (size_t i = 0; i < version.size(); ++i) {
        if (tag.empty() || tag.front() < L'0' || tag.front() > L'9') return std::nullopt;
        while (!tag.empty() && tag.front() >= L'0' && tag.front() <= L'9') {
            const int digit = tag.front() - L'0';
            if (version[i] > (INT_MAX - digit) / 10) return std::nullopt;
            version[i] = version[i] * 10 + digit;
            tag.remove_prefix(1);
        }
        if (tag.empty()) return i == 0 ? std::nullopt : std::optional{version};
        if (tag.front() != L'.') return std::nullopt;
        tag.remove_prefix(1);
    }
    return std::nullopt;
}


std::wstring ToLowerAscii(std::wstring text) {
    for (auto& c : text) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
    }
    return text;
}

bool EndsWithInsensitive(const std::wstring& value, const std::wstring& suffix) {
    if (value.size() < suffix.size()) return false;
    return _wcsicmp(value.c_str() + (value.size() - suffix.size()), suffix.c_str()) == 0;
}

std::wstring EscapePsSingleQuoted(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size() + 8);
    for (wchar_t c : text) {
        if (c == L'\'') out += L"''";
        else out += c;
    }
    return out;
}

bool IsCurrentProcessElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

bool DownloadUrlImpl(const std::wstring& url, std::string* out_bytes, const fs::path* out_file, std::wstring& error_out) {
    if (!Updater::IsTrustedDownloadUrl(url)) {
        error_out = L"Untrusted update download URL.";
        return false;
    }

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = _countof(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = _countof(path);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        error_out = L"Invalid update URL.";
        return false;
    }

    HINTERNET hSession = WinHttpOpen(
        L"TrafficMonitorPlus-Updater/2.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        error_out = L"Could not initialize HTTP session.";
        return false;
    }

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        error_out = L"Could not connect to GitHub.";
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        error_out = L"Could not open update request.";
        return false;
    }

    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));
    WinHttpAddRequestHeaders(
        hRequest,
        L"User-Agent: TrafficMonitorPlus\r\n",
        -1L, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    WinHttpSetTimeouts(hRequest, 5000, 5000, 15000, 30000);

    bool ok = false;
    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD status_code = 0;
        DWORD status_size = sizeof(status_code);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size, WINHTTP_NO_HEADER_INDEX);
        if (status_code == 200) {
            std::ofstream file;
            if (out_file) {
                file.open(*out_file, std::ios::binary | std::ios::trunc);
                if (!file.is_open()) {
                    error_out = L"Could not write temporary update file.";
                }
            }
            if (!out_file || file.is_open()) {
                ok = true;
                DWORD bytes_available = 0;
                while (WinHttpQueryDataAvailable(hRequest, &bytes_available) && bytes_available > 0) {
                    std::vector<char> buffer(bytes_available);
                    DWORD bytes_read = 0;
                    if (!WinHttpReadData(hRequest, buffer.data(), bytes_available, &bytes_read)) {
                        ok = false;
                        break;
                    }
                    if (bytes_read > 0) {
                        if (out_bytes) out_bytes->append(buffer.data(), bytes_read);
                        if (out_file) {
                            file.write(buffer.data(), static_cast<std::streamsize>(bytes_read));
                            if (!file.good()) {
                                ok = false;
                                break;
                            }
                        }
                    }
                }
                if (out_file) {
                    file.flush();
                    if (!file.good()) ok = false;
                    file.close();
                }
            }
        } else {
            error_out = L"Server returned HTTP " + std::to_wstring(status_code) + L".";
        }
    } else {
        error_out = L"Could not download update from GitHub.";
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

std::wstring ComputeFileSha256(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return {};

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return {};

    DWORD hash_len = 0, cb_data = 0;
    if (BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_len), sizeof(hash_len), &cb_data, 0) != 0 ||
        hash_len != 32) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return {};
    }

    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return {};
    }

    std::vector<char> buf(65536);
    bool read_ok = true;
    while (file.read(buf.data(), static_cast<std::streamsize>(buf.size())) || file.gcount() > 0) {
        const ULONG chunk = static_cast<ULONG>(file.gcount());
        if (chunk > 0 && BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()), chunk, 0) != 0) {
            read_ok = false;
            break;
        }
        if (file.eof()) break;
    }

    std::array<BYTE, 32> digest{};
    if (read_ok && BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) == 0) {
        BCryptDestroyHash(hash);
        BCryptCloseAlgorithmProvider(alg, 0);
        static constexpr wchar_t hex[] = L"0123456789abcdef";
        std::wstring out;
        out.reserve(64);
        for (BYTE b : digest) {
            out.push_back(hex[(b >> 4) & 0xF]);
            out.push_back(hex[b & 0xF]);
        }
        return out;
    }

    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    return {};
}

} // namespace

void Updater::CheckForUpdatesAsync(std::function<void(const UpdateInfo&)> on_result) {
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::thread([on_result = std::move(on_result)]() {
        UpdateInfo info = CheckForUpdatesSync();
        if (on_result) {
            on_result(info);
        }
    });
}

bool Updater::IsTrustedDownloadUrl(const std::wstring& url) {
    if (url.empty() || !url.starts_with(L"https://")) return false;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = _countof(host);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) return false;
    const std::wstring lower = ToLowerAscii(host);
    return lower == L"github.com" || lower == L"api.github.com" || EndsWithInsensitive(lower, L".githubusercontent.com");
}

std::wstring Updater::ParseSha256Sums(const std::string& manifest_text, const std::wstring& asset_name) {
    const std::wstring target = ToLowerAscii(asset_name);
    std::istringstream stream(manifest_text);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 66) continue;
        bool hex_ok = true;
        for (size_t i = 0; i < 64; ++i) {
            const char ch = line[i];
            const bool is_hex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
            if (!is_hex) { hex_ok = false; break; }
        }
        if (!hex_ok || (line[64] != ' ' && line[64] != '\t')) continue;
        size_t name_pos = 65;
        while (name_pos < line.size() && (line[name_pos] == ' ' || line[name_pos] == '\t' || line[name_pos] == '*')) {
            ++name_pos;
        }
        std::wstring file = ToLowerAscii(Utf8ToWide(line.substr(name_pos)));
        if (file.starts_with(L"./") || file.starts_with(L".\\")) file = file.substr(2);
        if (file == target) {
            return ToLowerAscii(Utf8ToWide(line.substr(0, 64)));
        }
    }
    return {};
}

UpdateInfo Updater::ParseReleaseJson(const std::string& json_text, int local_major, int local_minor, int local_patch) {
    UpdateInfo result{};
    if (json_text.empty()) return result;
    try {
        json j = json::parse(json_text, nullptr, false);
        if (j.is_discarded() || !j.contains("tag_name") || !j["tag_name"].is_string()) return result;

        result.latest_version = Utf8ToWide(j["tag_name"].get<std::string>());
        if (!ParseVersion(result.latest_version)) return {};
        result.check_succeeded = true;
        if (j.contains("html_url") && j["html_url"].is_string()) {
            result.download_url = Utf8ToWide(j["html_url"].get<std::string>());
        }
        if (j.contains("body") && j["body"].is_string()) {
            result.release_notes = Utf8ToWide(j["body"].get<std::string>());
        }
        if (j.contains("assets") && j["assets"].is_array()) {
            for (const auto& asset : j["assets"]) {
                if (!asset.is_object() || !asset.contains("name") || !asset.contains("browser_download_url")) continue;
                if (!asset["name"].is_string() || !asset["browser_download_url"].is_string()) continue;
                const std::wstring name = Utf8ToWide(asset["name"].get<std::string>());
                const std::wstring url = Utf8ToWide(asset["browser_download_url"].get<std::string>());
                if (!IsTrustedDownloadUrl(url)) continue;
                if (EndsWithInsensitive(name, L"Setup-x64.exe")) {
                    result.setup_name = name;
                    result.setup_url = url;
                } else if (EndsWithInsensitive(name, L"-windows-x64.zip")) {
                    result.zip_name = name;
                    result.zip_url = url;
                } else if (_wcsicmp(name.c_str(), L"SHA256SUMS.txt") == 0) {
                    result.checksums_url = url;
                }
            }
        }
        result.update_available = IsNewerVersion(result.latest_version, local_major, local_minor, local_patch);
    } catch (...) {
        return UpdateInfo{};
    }
    return result;
}

UpdateInfo Updater::CheckForUpdatesSync() {
    UpdateInfo result{};

    HINTERNET hSession = WinHttpOpen(
        L"TrafficMonitorPlus-Updater/2.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0
    );
    if (!hSession) return result;

    HINTERNET hConnect = WinHttpConnect(
        hSession, L"api.github.com",
        INTERNET_DEFAULT_HTTPS_PORT, 0
    );
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return result;
    }

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect, L"GET",
        L"/repos/yashwantmandal26/TrafficMonitorPlus/releases/latest",
        nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE
    );

    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    // GitHub API requires a User-Agent header
    WinHttpAddRequestHeaders(
        hRequest,
        L"User-Agent: TrafficMonitorPlus\r\nAccept: application/vnd.github.v3+json\r\n",
        -1L, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE
    );

    // 5-second connection & receive timeouts to prevent hangs
    WinHttpSetTimeouts(hRequest, 3000, 3000, 5000, 5000);

    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, nullptr)) {

        DWORD status = 0;
        DWORD size = sizeof(status);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                nullptr, &status, &size, nullptr) && status == 200) {
            std::string response_data;
            std::array<char, 8192> buffer{};
            DWORD read = 0;
            constexpr size_t max_response = 4 * 1024 * 1024;
            while (WinHttpReadData(hRequest, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
                if (read == 0) {
                    result = ParseReleaseJson(response_data, VERSION_MAJOR, VERSION_MINOR, VERSION_PATCH);
                    break;
                }
                if (response_data.size() + read > max_response) break;
                response_data.append(buffer.data(), read);
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return result;
}

bool Updater::StageAndLaunchUpdate(const UpdateInfo& info, const fs::path& current_exe_path, std::wstring& error_out) {
    if (!info.update_available) {
        error_out = L"No newer update is available.";
        return false;
    }

    const fs::path exe_dir = current_exe_path.parent_path();
    const bool is_setup_install = fs::exists(exe_dir / L"unins000.exe");
    const bool use_setup = is_setup_install && !info.setup_url.empty();
    const std::wstring asset_url = use_setup ? info.setup_url : (!info.zip_url.empty() ? info.zip_url : info.setup_url);
    const std::wstring asset_name = use_setup ? info.setup_name : (!info.zip_url.empty() ? info.zip_name : info.setup_name);
    const bool running_setup = use_setup || (info.zip_url.empty() && !info.setup_url.empty());

    if (asset_url.empty() || asset_name.empty()) {
        error_out = L"No downloadable update package was found in the GitHub release.";
        return false;
    }
    if (info.checksums_url.empty()) {
        error_out = L"Release checksums (SHA256SUMS.txt) are missing; aborting update for safety.";
        return false;
    }

    std::string sums_text;
    if (!DownloadUrlImpl(info.checksums_url, &sums_text, nullptr, error_out)) {
        return false;
    }
    const std::wstring expected_hash = ParseSha256Sums(sums_text, asset_name);
    if (expected_hash.empty()) {
        error_out = L"Could not find SHA-256 checksum for " + asset_name + L".";
        return false;
    }

    std::error_code ec;
    const fs::path temp_dir = fs::temp_directory_path(ec) / (L"TrafficMonitorPlus-Update-" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(temp_dir, ec);
    const fs::path pkg_path = temp_dir / asset_name;

    if (!DownloadUrlImpl(asset_url, nullptr, &pkg_path, error_out)) {
        fs::remove_all(temp_dir, ec);
        return false;
    }

    const std::wstring actual_hash = ComputeFileSha256(pkg_path);
    if (actual_hash.empty() || actual_hash != expected_hash) {
        fs::remove_all(temp_dir, ec);
        error_out = L"SHA-256 verification failed for the downloaded update.";
        return false;
    }

    const fs::path script_path = temp_dir / L"apply-update.ps1";
    const DWORD pid = GetCurrentProcessId();
    std::wostringstream ps;
    ps << L"$ErrorActionPreference = 'Stop'\r\n"
       << L"$targetPid = " << pid << L"\r\n"
       << L"$tempDir = '" << EscapePsSingleQuoted(temp_dir.wstring()) << L"'\r\n"
       << L"$pkg = '" << EscapePsSingleQuoted(pkg_path.wstring()) << L"'\r\n"
       << L"$exe = '" << EscapePsSingleQuoted(current_exe_path.wstring()) << L"'\r\n"
       << L"$appDir = '" << EscapePsSingleQuoted(exe_dir.wstring()) << L"'\r\n"
       << L"for ($i = 0; $i -lt 80; $i++) {\r\n"
       << L"  if (!(Get-Process -Id $targetPid -ErrorAction SilentlyContinue)) { break }\r\n"
       << L"  Start-Sleep -Milliseconds 250\r\n"
       << L"}\r\n";

    if (running_setup) {
        ps << L"$proc = Start-Process -FilePath $pkg -ArgumentList '/SILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS' -Wait -PassThru\r\n"
           << L"if ($proc.ExitCode -notin @(0, 3010)) { throw \"Update setup exited with code $($proc.ExitCode)\" }\r\n";
    } else {
        ps << L"$extract = Join-Path $tempDir 'extracted'\r\n"
           << L"Expand-Archive -LiteralPath $pkg -DestinationPath $extract -Force\r\n"
           << L"Get-ChildItem -LiteralPath $extract -Force | Where-Object { $_.Name -ne 'prerequisites' } | ForEach-Object {\r\n"
           << L"  Copy-Item -LiteralPath $_.FullName -Destination $appDir -Recurse -Force\r\n"
           << L"}\r\n";
    }

    ps << L"if (Test-Path -LiteralPath $exe) {\r\n"
       << L"  Start-Process -FilePath $exe -WorkingDirectory $appDir\r\n"
       << L"}\r\n"
       << L"Remove-Item -LiteralPath $tempDir -Recurse -Force -ErrorAction SilentlyContinue\r\n";

    {
        std::ofstream script_file(script_path, std::ios::binary | std::ios::trunc);
        if (!script_file.is_open()) {
            fs::remove_all(temp_dir, ec);
            error_out = L"Could not create update script.";
            return false;
        }
        const std::string utf8_script = WideToUtf8(ps.str());
        script_file.write(utf8_script.data(), static_cast<std::streamsize>(utf8_script.size()));
        script_file.flush();
        if (!script_file.good()) {
            fs::remove_all(temp_dir, ec);
            error_out = L"Could not write update script.";
            return false;
        }
    }

    const std::wstring ps_args = L"-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" + script_path.wstring() + L"\"";
    SHELLEXECUTEINFOW sh{sizeof(sh)};
    sh.lpVerb = IsCurrentProcessElevated() ? L"open" : L"runas";
    sh.lpFile = L"powershell.exe";
    sh.lpParameters = ps_args.c_str();
    sh.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sh)) {
        fs::remove_all(temp_dir, ec);
        error_out = L"Update elevation was cancelled or PowerShell could not start.";
        return false;
    }

    return true;
}

bool Updater::IsNewerVersion(const std::wstring& remote, int local_major, int local_minor, int local_patch) {
    const auto version = ParseVersion(remote);
    return version && *version > std::array{local_major, local_minor, local_patch};
}

} // namespace tmp
