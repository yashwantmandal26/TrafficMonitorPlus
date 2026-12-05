// TrafficMonitorPlus - Interactive Quick Panel Dashboard Window Implementation
// Copyright (C) 2026 Yashwant Mandal
#include "pch.h"
#include "windows/flyout_window.h"
#include "telemetry/system_process_guard.h"
#include "utils/string_utils.h"
#include "rendering/dpi_helper.h"
#include <winsvc.h>

namespace tmp {

static constexpr const wchar_t* kFlyoutClassName = L"TrafficMonitorPlusFlyout";
static constexpr UINT kStorageReady = WM_APP + 72;
static constexpr int kOverviewTop = 198;
static constexpr int kProcessesTop = 236;
static constexpr int kStorageTop = 222;
static constexpr int kViewportBottom = 550;
static constexpr int kContentRight = 452;
static constexpr int kProcessRowStep = 46;
static constexpr int kDriveRowStep = 76;
static constexpr int kNetworkBottom = 548;
static constexpr int kSystemGroupHeight = 154;

static bool MatchesNetworkProcess(HANDLE process, const std::wstring& path, uint64_t created) {
    wchar_t actual[32768]{};DWORD size=_countof(actual);
    FILETIME birth{},exit{},kernel{},user{};
    return process && created && QueryFullProcessImageNameW(process,0,actual,&size) &&
        _wcsicmp(actual,path.c_str())==0 && GetProcessTimes(process,&birth,&exit,&kernel,&user) &&
        ((uint64_t(birth.dwHighDateTime)<<32)|birth.dwLowDateTime)==created;
}

void FlyoutWindow::PrepareNetworkClose(const std::wstring& id) {
    m_pending_targets.clear();m_service_options.clear();m_service_picker=false;m_service_page=0;
    const auto entry=std::find_if(m_live_network.entries.begin(),m_live_network.entries.end(),[&](const auto& e){return e.id==id;});
    if(entry==m_live_network.entries.end() || !fs::path(id).is_absolute()) {m_notice=L"No verified running app is available.";return;}
    std::map<DWORD,uint64_t> active;
    for(const auto& p:entry->processes){
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,p.pid);
        if(MatchesNetworkProcess(process,id,p.created))active[p.pid]=p.created;
        if(process)CloseHandle(process);
    }
    if(active.empty()){m_notice=L"This app has exited or its identity changed. Wait for a fresh reading.";return;}
    // Resolve actual SCM service identities. Never terminate a shared service host.
    SC_HANDLE scm=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_ENUMERATE_SERVICE);
    if(!scm){m_notice=L"Unable to verify service identities. Try running as administrator.";return;}
    DWORD needed=0,count=0,resume=0;
    EnumServicesStatusExW(scm,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_ACTIVE,nullptr,0,&needed,&count,&resume,nullptr);
    std::vector<BYTE> buffer(needed);resume=0;
    const bool enumerated=needed&&EnumServicesStatusExW(scm,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_ACTIVE,buffer.data(),DWORD(buffer.size()),&needed,&count,&resume,nullptr);
    CloseServiceHandle(scm);
    if(!enumerated){m_notice=L"Unable to read running services. No app was closed.";return;}
    const auto services=reinterpret_cast<const ENUM_SERVICE_STATUS_PROCESSW*>(buffer.data());
    for(DWORD i=0;i<count;++i){const auto& svc=services[i];
        const auto it=active.find(svc.ServiceStatusProcess.dwProcessId);
        if(it!=active.end())m_service_options.push_back({entry->name,svc.lpDisplayName,it->first,true,svc.lpServiceName,it->second,id,true});
    }
    if(!m_service_options.empty()){
        m_service_picker=true;m_confirm_active=true;m_focus=0;
        m_pending_kill={entry->name,entry->name,0,true,L"",0,id,true};return;
    }
    if(_wcsicmp(entry->name.c_str(),L"svchost.exe")==0){m_notice=L"No verified service can be stopped for this host.";return;}
    // App rows aggregate executable instances (e.g. a browser's network workers).
    // Freeze the exact path, PID and creation time of each instance for confirmation.
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32W pe{};pe.dwSize=sizeof(pe);
    if(snapshot!=INVALID_HANDLE_VALUE){
        if(Process32FirstW(snapshot,&pe))do{
            if(pe.th32ProcessID<=4 || pe.th32ProcessID==GetCurrentProcessId())continue;
            HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pe.th32ProcessID);
            wchar_t path[32768]{};DWORD length=_countof(path);FILETIME birth{},exit{},kernel{},user{};
            if(process&&QueryFullProcessImageNameW(process,0,path,&length)&&_wcsicmp(path,id.c_str())==0&&GetProcessTimes(process,&birth,&exit,&kernel,&user))
                m_pending_targets.push_back({pe.szExeFile,entry->name,pe.th32ProcessID,false,L"",(uint64_t(birth.dwHighDateTime)<<32)|birth.dwLowDateTime,id,IsSystemCriticalProcess(pe.szExeFile,id,false)});
            if(process)CloseHandle(process);
        }while(Process32NextW(snapshot,&pe));CloseHandle(snapshot);
    }
    if(m_pending_targets.empty()){m_notice=L"No running app instances can be closed.";return;}
    m_pending_kill=m_pending_targets.front();m_confirm_active=true;m_focus=1;
}

FlyoutWindow::FlyoutWindow() {
    m_theme.Init(true); // Default dark Fluent appearance
}

FlyoutWindow::~FlyoutWindow() {
    if (m_storage_worker.valid()) {
        try { m_storage_worker.wait(); } catch (...) {}
    }
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

bool FlyoutWindow::Init(HINSTANCE hInstance) {
    if (m_hwnd) return true;
    m_hInstance = hInstance;

    if (!m_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize        = sizeof(WNDCLASSEXW);
        wc.style         = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc   = FlyoutWindow::WndProc;
        wc.hInstance     = hInstance;
        wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr; // Direct2D paints
        wc.lpszClassName = kFlyoutClassName;

        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        m_registered = true;
    }

    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kFlyoutClassName,
        L"Quick Panel",
        WS_POPUP,
        100, 100, m_width, m_height,
        nullptr, nullptr, hInstance, this
    );

    if (!m_hwnd) return false;

    // Windows 11 Rounded Corners
    DWORD corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(m_hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));

    m_renderer = std::make_unique<D2DRenderer>();
    if (!m_renderer->Init(m_hwnd)) return false;
    m_renderer->SetFont(L"Segoe UI", 12.0f, false);

    return true;
}

void FlyoutWindow::Show(POINT anchor, bool above_anchor) {
    if (!m_hwnd) return;

    m_notice.clear();
    m_confirm_active = false;
    m_hover = m_focus = -1;
    if (network_usage_provider) {
        m_cached_net_usage = network_usage_provider(false);
        m_last_network_refresh = std::chrono::steady_clock::now();
    }
    // Scale dimensions based on current monitor DPI
    HMONITOR monitor = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(monitor, &mi);
    UINT dpi = DpiHelper::GetDpiForWindow(m_hwnd);
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        using GetMonitorDpi = HRESULT(WINAPI*)(HMONITOR,int,UINT*,UINT*);
        auto getDpi = reinterpret_cast<GetMonitorDpi>(GetProcAddress(shcore,"GetDpiForMonitor"));
        UINT dy = 96; if (getDpi) getDpi(monitor, 0, &dpi, &dy);
        FreeLibrary(shcore);
    }
    float scale = static_cast<float>(dpi) / 96.0f;
    scale = (std::min)(scale, (std::min)((mi.rcWork.right - mi.rcWork.left - 16) / static_cast<float>(m_width),
                                        (mi.rcWork.bottom - mi.rcWork.top - 16) / static_cast<float>(m_height)));
    int scaled_w = static_cast<int>(m_width * scale);
    int scaled_h = static_cast<int>(m_height * scale);

    // Calculate position relative to taskbar anchor
    int x = anchor.x - (scaled_w / 2);
    int y = above_anchor ? (anchor.y - scaled_h - 12) : (anchor.y + 12);

    // Clamp to primary screen work area
    RECT rcWork = mi.rcWork;
    if (x < rcWork.left + 8) x = rcWork.left + 8;
    if (x + scaled_w > rcWork.right - 8) x = rcWork.right - scaled_w - 8;
    if (y < rcWork.top + 8) y = rcWork.top + 8;
    if (y + scaled_h > rcWork.bottom - 8) y = rcWork.bottom - scaled_h - 8;

    SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, scaled_w, scaled_h, SWP_SHOWWINDOW);
    SetForegroundWindow(m_hwnd);
    if (on_shown) on_shown();
    if (m_page == 2) {
        RefreshStorageAsync();
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void FlyoutWindow::Hide() {
    if (m_hwnd && IsWindowVisible(m_hwnd)) {
        ShowWindow(m_hwnd, SW_HIDE);
        m_confirm_active = false;
        if (on_dismissed) on_dismissed();
    }
}

void FlyoutWindow::Toggle(POINT anchor, bool above_anchor) {
    if (IsVisible()) {
        Hide();
    } else {
        Show(anchor, above_anchor);
    }
}

bool FlyoutWindow::IsVisible() const {
    return (m_hwnd && IsWindowVisible(m_hwnd));
}

void FlyoutWindow::UpdateData(const TelemetryData& data, const std::vector<ProcessInfo>& top_processes, const std::wstring& local_ip) {
    m_latest_data = data;
    m_top_processes = top_processes;
    m_has_data = true;

    if (!local_ip.empty()) {
        m_cached_ip = local_ip;
    } else if (ip_provider) {
        m_cached_ip = ip_provider();
    }

    // Feed real-time sparklines
    m_net_sparkline.Push(data.download_bytes_per_sec);
    m_upload_sparkline.Push(data.upload_bytes_per_sec);
    m_cpu_sparkline.Push(data.cpu_usage_percent);
    m_ram_sparkline.Push(data.ram_usage_percent);

    auto now = std::chrono::steady_clock::now();
    if (IsVisible() && m_page == 0 && network_usage_provider && now - m_last_network_refresh >= std::chrono::seconds(15)) {
        m_cached_net_usage = network_usage_provider(false);
        m_last_network_refresh = now;
    }
    if (IsVisible() && m_page == 2 && now - m_last_storage_refresh >= std::chrono::seconds(5)) {
        RefreshStorageAsync();
    }

    if (IsVisible()) {
        NormalizePage();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void FlyoutWindow::UpdateNetworkReport(const NetworkUsageReport& report) {
    m_cached_net_usage = report;
    if (IsVisible()) {
        NormalizePage();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void FlyoutWindow::UpdateLiveNetwork(const LiveNetworkSnapshot& snapshot) {
    m_live_network = snapshot;
    if (IsVisible()) InvalidateRect(m_hwnd, nullptr, FALSE);
}

void FlyoutWindow::RefreshNetworkUsage() {
    if (on_retry_live_network) on_retry_live_network();
    if (network_usage_provider) {
        m_cached_net_usage = network_usage_provider(true);
        m_last_network_refresh = std::chrono::steady_clock::now();
        if (IsVisible()) {
            NormalizePage();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    }
}

bool FlyoutWindow::TerminateTarget(const KillTarget& target, std::wstring& out_message) {
    const auto label = target.display_name.empty() ? target.name : target.display_name;
    auto fail = [&](const std::wstring& reason) { out_message = reason; return false; };
    // SRUM identifiers may be paths/package IDs, never shell commands or service names.
    if (target.is_service) {
        if (target.service_name.empty()) return fail(L"No verified service identifier available.");
        SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
        if (!manager) return fail(L"Unable to access Service Manager.");
        SC_HANDLE service = OpenServiceW(manager, target.service_name.c_str(), SERVICE_STOP | SERVICE_QUERY_STATUS);
        if (!service) { CloseServiceHandle(manager); return fail(L"Service unavailable or access denied."); }
        if(target.created){
            SERVICE_STATUS_PROCESS current{};DWORD bytes=0;
            HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,target.pid);
            const bool same=QueryServiceStatusEx(service,SC_STATUS_PROCESS_INFO,reinterpret_cast<BYTE*>(&current),sizeof(current),&bytes)&&
                current.dwProcessId==target.pid&&MatchesNetworkProcess(process,target.executable_path,target.created);
            if(process)CloseHandle(process);
            if(!same){CloseServiceHandle(service);CloseServiceHandle(manager);return fail(L"Service identity changed. Refresh and try again.");}
        }
        SERVICE_STATUS status{};
        const bool sent = ControlService(service, SERVICE_CONTROL_STOP, &status) != FALSE;
        const DWORD error = sent ? ERROR_SUCCESS : GetLastError();
        CloseServiceHandle(service); CloseServiceHandle(manager);
        if (!sent) return fail(std::format(L"Service stop failed (Windows error {}).", error));
        out_message = L"Stop requested: " + label;
    } else {
        if (target.pid <= 4 || target.pid == GetCurrentProcessId()) return fail(L"Protected or unavailable process.");
        for (const auto* name : { L"csrss.exe", L"smss.exe", L"services.exe", L"lsass.exe", L"wininit.exe", L"winlogon.exe" })
            if (_wcsicmp(target.name.c_str(), name) == 0) return fail(L"Protected Windows process.");
        HANDLE process = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, target.pid);
        if (!process) return fail(L"Process has exited or access was denied.");
        wchar_t path[32768]{}; DWORD length = _countof(path); BOOL critical = FALSE;
        const bool verified = QueryFullProcessImageNameW(process, 0, path, &length) &&
            _wcsicmp(fs::path(path).filename().c_str(), fs::path(target.name).filename().c_str()) == 0 &&
            (target.executable_path.empty() || MatchesNetworkProcess(process,target.executable_path,target.created)) &&
            IsProcessCritical(process, &critical) && !critical;
        if (!verified) { CloseHandle(process); return fail(L"Process identity changed or process is protected."); }
        const bool killed = TerminateProcess(process, 1) != FALSE;
        const DWORD error = killed ? ERROR_SUCCESS : GetLastError();
        CloseHandle(process);
        if (!killed) return fail(std::format(L"Close failed (Windows error {}).", error));
        std::erase_if(m_top_processes, [&](const ProcessInfo& p) { return p.pid == target.pid; });
        out_message = L"Close requested: " + label;
    }
    if (on_kill_target) on_kill_target(target.name, target.pid, target.is_service);
    return true;
}

std::vector<DiskInfo> FlyoutWindow::SampleDrives() {
    if (storage_provider) return storage_provider();
    std::vector<DiskInfo> drives;
    std::set<std::wstring> volumes;
    const DWORD driveMask = GetLogicalDrives();
    for (char c = 'A'; c <= 'Z'; ++c) {
        if (driveMask & (1 << (c - 'A'))) {
            wchar_t root[] = { (wchar_t)c, L':', L'\\', 0 };
            const UINT type = GetDriveTypeW(root);
            if (type == DRIVE_FIXED || type == DRIVE_REMOVABLE) {
                ULARGE_INTEGER freeCaller{}, totalBytes{}, freeBytes{};
                if (GetDiskFreeSpaceExW(root, &freeCaller, &totalBytes, &freeBytes) && totalBytes.QuadPart > 0) {
                    if (freeCaller.QuadPart > totalBytes.QuadPart) continue;
                    wchar_t volume[MAX_PATH]{};
                    if (GetVolumeNameForVolumeMountPointW(root, volume, MAX_PATH) && !volumes.insert(volume).second) continue;
                    DiskInfo d{};
                    d.letter = (wchar_t)c;
                    d.total = totalBytes.QuadPart;
                    d.free = freeCaller.QuadPart;
                    d.used = (d.total > d.free) ? (d.total - d.free) : 0;
                    d.used_pct = (static_cast<double>(d.used) / static_cast<double>(d.total)) * 100.0;
                    wchar_t vol[MAX_PATH + 1]{};
                    if (GetVolumeInformationW(root, vol, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0) && vol[0] != 0) {
                        d.label = vol;
                    } else {
                        d.label = (type == DRIVE_REMOVABLE) ? L"Removable" : L"Local Disk";
                    }
                    drives.push_back(std::move(d));
                }
            }
        }
    }
    return drives;
}

void FlyoutWindow::RefreshStorageSnapshot() {
    if (m_storage_refreshing) return;
    m_cached_drives = SampleDrives();
    m_last_storage_refresh = std::chrono::steady_clock::now();
}

void FlyoutWindow::RefreshStorageAsync() {
    if (m_storage_refreshing) return;
    m_storage_refreshing = true;
    m_last_storage_refresh = std::chrono::steady_clock::now();
    m_storage_worker = std::async(std::launch::async, [this]() {
        std::vector<DiskInfo> drives;
        try { drives = SampleDrives(); }
        catch (...) { PostMessageW(m_hwnd, kStorageReady, 0, 0); throw; }
        PostMessageW(m_hwnd, kStorageReady, 0, 0);
        return drives;
    });
}

void FlyoutWindow::AcceptStorageSnapshot() {
    if (!m_storage_refreshing || !m_storage_worker.valid()) return;
    try {
        m_cached_drives = m_storage_worker.get();
        m_last_storage_refresh = std::chrono::steady_clock::now();
    } catch (...) {
        m_notice = L"Storage refresh failed. Try Refresh again.";
    }
    m_storage_refreshing = false;
    m_focus = -1;
    NormalizePage();
    if (m_notice == L"Refreshing storage...") m_notice = L"Storage updated.";
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

LRESULT CALLBACK FlyoutWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    FlyoutWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<FlyoutWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<FlyoutWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case kStorageReady:
            self->AcceptStorageSnapshot();
            return 0;

        case WM_NCHITTEST: {
            POINT point{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &point);
            const float scale = self->CanvasScale();
            if (point.y / scale < 68 && self->ControlAt(point.x / scale, point.y / scale) < 0) return HTCAPTION;
            return HTCLIENT;
        }

        case WM_DPICHANGED: {
            auto rect = reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd, nullptr, rect->left, rect->top, rect->right - rect->left,
                rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            self->Render();
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && !self->m_pinned) {
                HWND next = reinterpret_cast<HWND>(lp);
                if (!next || GetWindow(next, GW_OWNER) != hwnd) self->Hide();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            const float scale=self->CanvasScale();
            const float x=GET_X_LPARAM(lp)/scale,y=GET_Y_LPARAM(lp)/scale;
            if (!self->m_confirm_active && self->MaxScroll() > 0 &&
                x >= kContentRight && x < self->m_width && y >= self->ViewportTop() && y < kViewportBottom) {
                const auto thumb = self->ScrollThumb();
                self->m_scroll_grab = y >= thumb.top && y <= thumb.bottom ? y - thumb.top : (thumb.bottom - thumb.top) / 2;
                self->m_scroll_dragging = true;
                SetCapture(hwnd);
                self->DragScrollbar(y);
                return 0;
            }
            break;
        }
        case WM_CAPTURECHANGED:
            self->m_scroll_dragging=false;return 0;
        case WM_LBUTTONUP:
            if(self->m_scroll_dragging){self->m_scroll_dragging=false;ReleaseCapture();return 0;}
            self->OnLButtonUp(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;

        case WM_MOUSEMOVE: {
            const float scale = self->CanvasScale();
            if(self->m_scroll_dragging){self->DragScrollbar(GET_Y_LPARAM(lp)/scale);return 0;}
            const int hover = self->ControlAt(GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale);
            if (hover != self->m_hover) {
                self->m_hover = hover;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hover >= 0 ? IDC_HAND : IDC_ARROW));
            if (!self->m_tracking) {
                TRACKMOUSEEVENT track{ sizeof(track), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&track);
                self->m_tracking = true;
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            self->m_tracking = false;
            self->m_hover = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;

        case WM_MOUSEWHEEL:
            self->m_wheel_remainder+=GET_WHEEL_DELTA_WPARAM(wp);
            while(std::abs(self->m_wheel_remainder)>=WHEEL_DELTA){
                const int direction=self->m_wheel_remainder>0?-1:1;
                self->Scroll(direction);self->m_wheel_remainder+=direction*WHEEL_DELTA;
            }
            return 0;

        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                if (self->m_confirm_active) {
                    self->m_confirm_active = false;
                    self->m_focus = -1;
                    self->NormalizePage();
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else self->Hide();
                return 0;
            }
            if (self->m_confirm_active && wp != VK_TAB && wp != VK_RETURN && wp != VK_SPACE) return 0;
            if (GetKeyState(VK_CONTROL) < 0 && wp >= '1' && wp <= '3') {
                self->ChangePage(static_cast<int>(wp - '1'));
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_TAB && !self->m_controls.empty()) {
                const int count = static_cast<int>(self->m_controls.size());
                const bool back = GetKeyState(VK_SHIFT) < 0;
                self->m_focus = self->m_focus < 0 ? (back ? count - 1 : 0) : (self->m_focus + (back ? count - 1 : 1)) % count;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if ((wp == VK_RETURN || wp == VK_SPACE) && self->m_focus >= 0 && self->m_focus < static_cast<int>(self->m_controls.size())) {
                self->ActivateControl(self->m_controls[self->m_focus].id);
                return 0;
            }
            if(wp==VK_HOME||wp==VK_END){self->m_scroll=wp==VK_HOME?0:self->MaxScroll();self->m_focus=-1;InvalidateRect(hwnd,nullptr,FALSE);return 0;}
            if(wp==VK_NEXT||wp==VK_PRIOR){self->m_scroll=std::clamp(self->m_scroll+(wp==VK_NEXT?320:-320),0,self->MaxScroll());self->m_focus=-1;InvalidateRect(hwnd,nullptr,FALSE);return 0;}
            if(wp==VK_DOWN||wp==VK_UP){self->Scroll(wp==VK_DOWN?1:-1);return 0;}
            break;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

float FlyoutWindow::CanvasScale() const {
    RECT r{};
    GetClientRect(m_hwnd, &r);
    return (std::max)(0.01f, (std::min)(r.right / static_cast<float>(m_width), r.bottom / static_cast<float>(m_height)));
}

int FlyoutWindow::ControlAt(float x, float y) const {
    for (const auto& c : m_controls) {
        if (x >= c.rect.left && x < c.rect.right && y >= c.rect.top && y < c.rect.bottom) return c.id;
    }
    return -1;
}

void FlyoutWindow::ActivateControl(int control) {
    if (m_confirm_active) {
        if(m_service_picker){
            if(control==51){m_confirm_active=false;m_service_picker=false;m_focus=-1;}
            else if(control==80)m_service_page=(std::max)(0,m_service_page-1);
            else if(control==81)m_service_page=(std::min)(int((m_service_options.size()-1)/4),m_service_page+1);
            else if(control>=60&&control<64){
                const size_t index=m_service_page*4+control-60;
                if(index<m_service_options.size()){m_pending_targets={m_service_options[index]};m_pending_kill=m_pending_targets.front();m_service_picker=false;m_focus=1;}
            }
            InvalidateRect(m_hwnd,nullptr,FALSE);return;
        }
        if (control == 50) { // Confirm termination
            std::wstring feedback;
            if(m_pending_targets.empty())m_pending_targets={m_pending_kill};
            size_t succeeded=0;std::wstring failure;
            for(const auto& target:m_pending_targets){if(TerminateTarget(target,feedback))++succeeded;else failure=feedback;}
            m_notice=m_pending_targets.size()==1?feedback:std::format(L"Closed {} / {} app processes. {}",succeeded,m_pending_targets.size(),failure);
            m_confirm_active = false;
            m_focus = -1;
            NormalizePage();
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        } else if (control == 51) { // Cancel termination
            m_confirm_active = false;
            m_focus = -1;
            m_notice = L"Termination cancelled.";
            NormalizePage();
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        } else if (control == 3) {
            m_confirm_active = false;
            Hide();
            return;
        }
        return; // Ignore other controls during confirmation
    }

    if (control == 3) { Hide(); return; }
    if (control == 0 && on_copy_ip) m_notice = on_copy_ip() ? L"IP address copied" : L"IP address unavailable";
    else if (control == 1 && on_data_usage) on_data_usage();
    else if (control == 2 && on_open_task_manager) on_open_task_manager();
    else if (control >= 4 && control <= 6) ChangePage(control - 4);
    else if (control == 7) m_pinned = !m_pinned;
    else if (control == 8 && on_open_settings) on_open_settings();
    else if (control == 9 || control == 10 || control == 16) {
        m_process_sort = control == 10 ? ProcessSort::Memory :
                         control == 16 ? ProcessSort::Gpu : ProcessSort::Cpu;
        m_scroll = 0; m_focus = -1;
    }
    else if (control == 11 || control == 12) Scroll(control == 11 ? -1 : 1);
    else if (control == 13) { RefreshStorageAsync(); m_notice = L"Refreshing storage..."; }
    else if (control == 14) ChangePage(1);
    else if (control == 15) RefreshNetworkUsage();
    else if (control >= 20 && control <= 22) { m_quick_filter = control - 20; m_scroll = 0; m_focus = -1; }
    else if (control >= 30 && control <= 33) {
        constexpr DisplayItem targets[] = {
            DisplayItem::DownloadSpeed, DisplayItem::UploadSpeed, DisplayItem::CpuUsage, DisplayItem::RamUsage
        };
        FocusMetric(targets[control - 30]);
        return;
    }
    else if (control >= 100 && control < 126 && on_open_drive) on_open_drive(static_cast<wchar_t>(L'A' + control - 100));
    else if (control >= 200) {
        for (const auto& ka : m_kill_actions) {
            if (ka.control_id == control) {
                if(!ka.target.executable_path.empty() && !ka.target.created){PrepareNetworkClose(ka.target.executable_path);break;}
                m_pending_targets.clear();m_service_picker=false;
                m_confirm_active = true;
                m_focus = 1; // Cancel is the initial keyboard action.
                m_pending_kill = ka.target;
                InvalidateRect(m_hwnd, nullptr, FALSE);
                break;
            }
        }
    }
    NormalizePage();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void FlyoutWindow::FocusMetric(DisplayItem item) {
    m_confirm_active = false;
    m_hover = m_focus = -1;
    m_notice.clear();
    m_scroll = 0;
    switch (item) {
        case DisplayItem::DownloadSpeed:
        case DisplayItem::UploadSpeed:
            m_page = 0;
            m_quick_filter = 1;
            break;
        case DisplayItem::RamUsage:
            m_page = 1;
            m_process_sort = ProcessSort::Memory;
            break;
        case DisplayItem::GpuUsage:
        case DisplayItem::GpuTemp:
            m_page = 1;
            m_process_sort = ProcessSort::Gpu;
            break;
        case DisplayItem::CpuUsage:
        case DisplayItem::CpuTemp:
        case DisplayItem::CpuFrequency:
        case DisplayItem::BatteryWattage:
            m_page = 1;
            m_process_sort = ProcessSort::Cpu;
            break;
        default:
            m_page = 0;
            m_quick_filter = 0;
            break;
    }
    NormalizePage();
    if (IsVisible()) InvalidateRect(m_hwnd, nullptr, FALSE);
}

void FlyoutWindow::ChangePage(int page) {
    const bool opening_storage = (page == 2 && m_page != 2);
    m_page = page;
    m_scroll = 0;
    m_hover = m_focus = -1;
    m_confirm_active = false;
    m_notice.clear();
    if (opening_storage && IsVisible()) RefreshStorageAsync();
    NormalizePage();
}

void FlyoutWindow::Scroll(int direction) {
    if (m_confirm_active) return;
    m_scroll=std::clamp(m_scroll+direction*64,0,MaxScroll());
    m_hover = m_focus = -1;
    NormalizePage();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void FlyoutWindow::OnLButtonUp(int x, int y) {
    const float scale = CanvasScale();
    ActivateControl(ControlAt(x / scale, y / scale));
}

int FlyoutWindow::ViewportTop() const {
    if (m_page == 1) return kProcessesTop;
    if (m_page == 2) return kStorageTop;
    return kOverviewTop;
}

int FlyoutWindow::ContentExtent() const {
    if (m_page == 1) return (std::max)(1, int(m_top_processes.size())) * kProcessRowStep;
    if (m_page == 2) return (std::max)(1, int(m_cached_drives.size())) * kDriveRowStep;
    if (m_quick_filter == 1) return kNetworkBottom - kOverviewTop;
    if (m_quick_filter == 2) return 6 + 2 * kSystemGroupHeight;
    return kNetworkBottom + 12 - kOverviewTop + 2 * kSystemGroupHeight;
}

int FlyoutWindow::MaxScroll() const {
    return (std::max)(0, ContentExtent() - (kViewportBottom - ViewportTop()));
}

D2D1_RECT_F FlyoutWindow::ScrollThumb() const {
    const float height = float(kViewportBottom - ViewportTop());
    const float size = std::clamp(height * height / ContentExtent(), 32.0f, height);
    const float top = ViewportTop() + (height - size) * m_scroll / (std::max)(1, MaxScroll());
    return D2D1::RectF(463, top, 468, top + size);
}
void FlyoutWindow::NormalizePage() {m_scroll=std::clamp(m_scroll,0,MaxScroll());}

void FlyoutWindow::DragScrollbar(float y) {
    const int maxScroll = MaxScroll();
    if (maxScroll <= 0) return;
    const auto thumb = ScrollThumb();
    const float travel = kViewportBottom - ViewportTop() - (thumb.bottom - thumb.top);
    m_scroll = int(std::clamp((y - ViewportTop() - m_scroll_grab) / travel, 0.0f, 1.0f) * maxScroll);
    m_hover = m_focus = -1;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void FlyoutWindow::Render() {
    if (!m_renderer) return;
    RECT client{};
    GetClientRect(m_hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    m_renderer->Resize(client.right, client.bottom);

    const auto ink = D2D1::ColorF(0xF3F7FF);
    const auto muted = D2D1::ColorF(0x8D9EB8);
    const auto blue = D2D1::ColorF(0x5EB8FF);
    const auto cyan = D2D1::ColorF(0x38BDF8);
    const auto mint = D2D1::ColorF(0x4EE5B8);
    const auto amber = D2D1::ColorF(0xF6BE68);
    const auto coral = D2D1::ColorF(0xFF7B89);
    const auto violet = D2D1::ColorF(0xB894FF);
    const auto line = D2D1::ColorF(0x23314B);

    if (!m_renderer->BeginDraw(D2D1::ColorF(0x0B111E))) return;
    auto* target = m_renderer->GetTarget();
    if (!target) return;
    float dx = 96, dy = 96;
    target->GetDpi(&dx, &dy);
    const float scale = CanvasScale();
    const auto base = D2D1::Matrix3x2F::Scale(scale / (dx / 96), scale / (dy / 96));
    target->SetTransform(base);
    NormalizePage();
    const float viewportTop = float(ViewportTop());
    m_controls.clear();
    m_kill_actions.clear();

    auto fit = [&](std::wstring value, float width) {
        if (m_renderer->MeasureText(value).width <= width) return value;
        while (!value.empty() && m_renderer->MeasureText(value + L"\u2026").width > width) value.pop_back();
        return value + L"\u2026";
    };
    auto text = [&](const std::wstring& value, float x, float y, float width, float size, D2D1_COLOR_F color, bool bold = false) {
        m_renderer->SetFont(L"Segoe UI", size, bold);
        m_renderer->DrawText(fit(value, width), D2D1::RectF(x, y, x + width + 1, y + size * 1.55f + 2), color);
    };
    auto right = [&](const std::wstring& value, float x, float y, float width, float size, D2D1_COLOR_F color, bool bold = false) {
        m_renderer->SetFont(L"Segoe UI", size, bold);
        const auto shown = fit(value, width);
        const float w = m_renderer->MeasureText(shown).width;
        m_renderer->DrawText(shown, D2D1::RectF(x - w, y, x + 1, y + size * 1.55f + 2), color);
    };
    auto surface = [&](D2D1_RECT_F rect, unsigned color = 0x131D2F, float radius = 9) {
        m_renderer->FillRoundedRect(rect, radius, D2D1::ColorF(color));
    };
    auto card = [&](D2D1_RECT_F rect, unsigned color = 0x131D2F, unsigned border_color = 0x22314A, float radius = 9) {
        m_renderer->FillRoundedRect(rect, radius, D2D1::ColorF(color));
        m_renderer->DrawRoundedRect(
            D2D1::RectF(rect.left + 0.5f, rect.top + 0.5f, rect.right - 0.5f, rect.bottom - 0.5f),
            radius, D2D1::ColorF(border_color), 1.0f);
    };
    auto rule = [&](float x1, float x2, float y) {
        m_renderer->DrawLine(D2D1::Point2F(x1, y), D2D1::Point2F(x2, y), line, 1);
    };
    bool body = false;
    auto reg = [&](D2D1_RECT_F rect, int id) {
        const auto drawRect = rect;
        if (body) {
            rect.right = (std::min)(float(kContentRight), rect.right);
            rect.top = (std::max)(viewportTop, rect.top - m_scroll);
            rect.bottom = (std::min)(float(kViewportBottom), rect.bottom - m_scroll);
            if (rect.bottom <= rect.top) return;
        }
        if (m_focus == static_cast<int>(m_controls.size())) {
            m_renderer->DrawRoundedRect(D2D1::RectF(drawRect.left + 1, drawRect.top + 1, drawRect.right - 1, drawRect.bottom - 1), 6, cyan, 1.5f);
        }
        m_controls.push_back({rect, id});
    };
    enum class ButtonStyle { Quiet, Filled, Tab, Destructive, CloseBox, CloseCriticalBox };
    auto button = [&](D2D1_RECT_F rect, int id, const std::wstring& label, ButtonStyle style = ButtonStyle::Quiet,
                      bool selected = false, bool enabled = true, float size = 12.0f) {
        const bool hover = enabled && m_hover == id;
        const bool is_close = (style == ButtonStyle::CloseBox || style == ButtonStyle::CloseCriticalBox);
        if (hover || selected || style == ButtonStyle::Filled || style == ButtonStyle::Destructive || is_close) {
            unsigned fill = hover ? 0x1F2E49 : 0x141F33;
            if (selected) fill = hover ? 0x243D66 : 0x1A2E4F;
            if (style == ButtonStyle::Filled) fill = hover ? 0x26416E : 0x1C3257;
            if (style == ButtonStyle::Destructive) fill = hover ? 0x782D3B : 0x56232E;
            if (style == ButtonStyle::CloseBox) fill = hover ? 0x6A2A37 : 0x19253A;
            if (style == ButtonStyle::CloseCriticalBox) fill = hover ? 0x822838 : 0x421B25;
            surface(rect, fill, 7);
        }
        if (is_close || selected || style == ButtonStyle::Filled || style == ButtonStyle::Destructive) {
            unsigned border_hex = 0x293B59;
            if (selected) border_hex = 0x3A63A1;
            if (style == ButtonStyle::Filled) border_hex = hover ? 0x4A7EC7 : 0x2E4F82;
            if (style == ButtonStyle::Destructive) border_hex = hover ? 0xFF7B89 : 0xB84657;
            if (style == ButtonStyle::CloseBox) border_hex = hover ? 0xE87687 : 0x2D405E;
            if (style == ButtonStyle::CloseCriticalBox) border_hex = hover ? 0xFF6B7D : 0xDC485C;
            m_renderer->DrawRoundedRect(
                D2D1::RectF(rect.left + 0.5f, rect.top + 0.5f, rect.right - 0.5f, rect.bottom - 0.5f),
                7, D2D1::ColorF(border_hex), 1.0f);
        }
        if (style == ButtonStyle::Tab && selected) {
            const float center = (rect.left + rect.right) / 2;
            surface(D2D1::RectF(center - 16, rect.bottom - 3, center + 16, rect.bottom - 1), 0x38BDF8, 1);
        }
        m_renderer->SetFont(L"Segoe UI", size, true);
        const float pad = is_close ? 4.0f : 10.0f;
        const auto shown = fit(label, rect.right - rect.left - pad);
        const float width = m_renderer->MeasureText(shown).width;
        const float x = (rect.left + rect.right - width) / 2;
        const float y = (rect.top + rect.bottom - size * 1.55f) / 2;
        const auto color = !enabled ? muted
                         : style == ButtonStyle::Destructive ? D2D1::ColorF(0xFFD6DA)
                         : style == ButtonStyle::CloseCriticalBox ? (hover ? D2D1::ColorF(0xFFE1E5) : D2D1::ColorF(0xFF8C96))
                         : (style == ButtonStyle::CloseBox && hover) ? D2D1::ColorF(0xFFC2C8)
                         : selected ? D2D1::ColorF(0xBFE6FF) : ink;
        m_renderer->DrawText(shown, D2D1::RectF(x, y, x + width + 1, y + size * 1.55f + 2), color);
        if (enabled) reg(rect, id);
    };
    auto draw_critical_mark = [&](float x, float y) {
        m_renderer->FillRoundedRect(D2D1::RectF(x, y, x + 14.0f, y + 14.0f), 4.0f, D2D1::ColorF(0x521F2A));
        m_renderer->DrawRoundedRect(D2D1::RectF(x + 0.5f, y + 0.5f, x + 13.5f, y + 13.5f), 4.0f, D2D1::ColorF(0xFF5A6B), 1.0f);
        m_renderer->SetFont(L"Segoe UI", 10.0f, true);
        m_renderer->DrawText(L"!", D2D1::RectF(x + 5.0f, y - 0.5f, x + 13.0f, y + 14.0f), D2D1::ColorF(0xFF9AA4));
    };
    auto meter = [&](float x, float y, float width, double percent, D2D1_COLOR_F color) {
        surface(D2D1::RectF(x, y, x + width, y + 4), 0x22304A, 2);
        const float fill = width * float(std::clamp(std::isfinite(percent) ? percent : 0.0, 0.0, 100.0)) / 100;
        if (fill > 0) m_renderer->FillRoundedRect(D2D1::RectF(x, y, x + fill, y + 4), 2, color);
    };
    auto endProcess = [&](float y, const KillTarget& process) {
        if (!process.pid || process.pid == GetCurrentProcessId()) return;
        const int id = 200 + static_cast<int>(m_kill_actions.size());
        button(D2D1::RectF(416, y, 446, y + 30), id, L"\u00D7",
               process.is_critical ? ButtonStyle::CloseCriticalBox : ButtonStyle::CloseBox,
               false, true, 15.0f);
        m_kill_actions.push_back({id, process});
    };

    m_renderer->FillGradientRoundedRect(D2D1::RectF(0, 0, float(m_width), 68), 0, D2D1::ColorF(0x101A2F), D2D1::ColorF(0x0B111E));
    m_renderer->DrawRoundedRect(D2D1::RectF(.5f, .5f, float(m_width) - .5f, float(m_height) - .5f), 13, D2D1::ColorF(0x283957), 1);
    text(L"Quick Panel", 18, 13, 270, 25, ink, true);
    button(D2D1::RectF(352, 14, 416, 46), 7, m_pinned ? L"Pinned" : L"Pin", ButtonStyle::Quiet, m_pinned);
    button(D2D1::RectF(424, 14, 462, 46), 3, L"\u00D7", ButtonStyle::Quiet, false, true, 17);
    const auto minutes = GetTickCount64() / 60000;
    const auto ip = m_cached_ip.empty() || m_cached_ip == L"0.0.0.0" ? L"IP unavailable" : m_cached_ip;
    text(std::format(L"{}  \u00B7  Uptime {}h {}m", ip, minutes / 60, minutes % 60), 19, 46, 302, 11.5f, muted);
    const auto now = std::chrono::steady_clock::now();
    const bool stale = m_has_data && (m_latest_data.timestamp.time_since_epoch().count() == 0 ||
        now - m_latest_data.timestamp > std::chrono::seconds(10));
    right(stale ? L"Delayed" : m_has_data ? L"\u25CF  Live" : L"Waiting for data", 461, 46, 110, 11.5f,
          stale ? amber : m_has_data ? mint : muted, true);

    const auto& d = m_latest_data;
    auto format_mem_with_pct = [&](uint64_t bytes) -> std::wstring {
        if (!bytes) return L"\u2014";
        const auto mem = FormatMemory(bytes);
        if (d.ram_total_bytes > 0) {
            const double pct = (100.0 * static_cast<double>(bytes)) / static_cast<double>(d.ram_total_bytes);
            if (pct >= 10.0) return std::format(L"{} ({:.0f}%)", mem, pct);
            return std::format(L"{} ({:.1f}%)", mem, pct);
        }
        return mem;
    };
    card(D2D1::RectF(18, 71, 462, 123));
    auto usage_color = [&](double pct, double warn_at, double high_at, D2D1_COLOR_F normal) -> D2D1_COLOR_F {
        if (!std::isfinite(pct) || pct < 0.0) return normal;
        if (pct >= high_at) return coral;
        if (pct >= warn_at) return amber;
        return normal;
    };
    const wchar_t* metricLabels[] = {L"Download", L"Upload", L"CPU", L"Memory"};
    const std::wstring metricValues[] = {FormatSpeed(d.download_bytes_per_sec), FormatSpeed(d.upload_bytes_per_sec),
                                         FormatPercent(d.cpu_usage_percent), FormatPercent(d.ram_usage_percent)};
    const D2D1_COLOR_F metricColors[] = {
        cyan,
        mint,
        usage_color(d.cpu_usage_percent, 65.0, 85.0, blue),
        usage_color(d.ram_usage_percent, 75.0, 90.0, mint)
    };
    for (int i = 0; i < 4; ++i) {
        const float left = 18 + i * 111.0f;
        const D2D1_RECT_F cardRect = D2D1::RectF(left + 2, 73, left + 109, 121);
        if (m_hover == 30 + i) surface(cardRect, 0x1D2C45, 7);
        if (i > 0) m_renderer->DrawLine(D2D1::Point2F(left, 83), D2D1::Point2F(left, 111), line, 1);
        text(metricLabels[i], left + 11, 76, 92, 11, muted);
        text(m_has_data ? metricValues[i] : L"\u2014", left + 11, 93, 92, 16, metricColors[i], true);
    }

    const wchar_t* tabs[] = {L"Overview", L"Processes", L"Storage"};
    for (int i = 0; i < 3; ++i) {
        const float x = 18 + i * 150.0f;
        button(D2D1::RectF(x, 132, x + 144, 166), 4 + i, tabs[i], ButtonStyle::Tab, m_page == i, true, 13);
    }
    for (int i = 0; i < 4; ++i) {
        const float left = 18 + i * 111.0f;
        reg(D2D1::RectF(left + 2, 73, left + 109, 121), 30 + i);
    }
    if (m_page == 0) {
        const wchar_t* filters[] = {L"All activity", L"Network", L"CPU & RAM"};
        for (int i = 0; i < 3; ++i) {
            const float x = 18 + i * 100.0f;
            button(D2D1::RectF(x, 172, x + 96, 197), 20 + i, filters[i], ButtonStyle::Quiet, m_quick_filter == i, true, 11.5f);
        }
    } else if (m_page == 1) {
        button(D2D1::RectF(18, 175, 114, 204), 9, L"Highest CPU", ButtonStyle::Quiet, m_process_sort == ProcessSort::Cpu, true, 11.5f);
        button(D2D1::RectF(120, 175, 222, 204), 10, L"Most memory", ButtonStyle::Quiet, m_process_sort == ProcessSort::Memory, true, 11.5f);
        button(D2D1::RectF(228, 175, 326, 204), 16, L"Highest GPU", ButtonStyle::Quiet, m_process_sort == ProcessSort::Gpu, true, 11.5f);
        const auto count = m_top_processes.size();
        right(std::format(L"{} {}", count, count == 1 ? L"process" : L"processes"), kContentRight, 181, 118, 11.5f, muted);
        text(L"Process / PID", 28, 212, 142, 11, muted, true);
        right(L"CPU", 224, 212, 48, 11, m_process_sort == ProcessSort::Cpu ? blue : muted, true);
        right(L"GPU", 278, 212, 48, 11, m_process_sort == ProcessSort::Gpu ? violet : muted, true);
        right(L"Memory", 406, 212, 120, 11, m_process_sort == ProcessSort::Memory ? mint : muted, true);
        rule(18, kContentRight, 231);
    } else {
        uint64_t free = 0;
        for (const auto& disk : m_cached_drives) free += disk.free;
        if (m_cached_drives.empty()) {
            text(L"Drive storage", 18, 176, 310, 17, ink, true);
        } else {
            const auto count = m_cached_drives.size();
            text(FormatMemory(free) + L" available", 18, 173, 310, 17, ink, true);
            text(std::format(L"{} {}", count, count == 1 ? L"drive" : L"drives"), 19, 197, 310, 11.5f, muted);
        }
        button(D2D1::RectF(357, 177, kContentRight, 208), 13, m_storage_refreshing ? L"Reading\u2026" : L"Refresh",
               ButtonStyle::Filled, false, !m_storage_refreshing);
    }

    target->PushAxisAlignedClip(D2D1::RectF(18, viewportTop, kContentRight, kViewportBottom), D2D1_ANTIALIAS_MODE_ALIASED);
    target->SetTransform(D2D1::Matrix3x2F::Translation(0, float(-m_scroll)) * base);
    body = true;
    if (m_page == 0) {
        if (m_quick_filter != 2) {
            const auto& live = m_live_network;
            const bool fresh = live.state == LiveNetworkState::Live && live.sampled_at.time_since_epoch().count() != 0 &&
                now - live.sampled_at < std::chrono::seconds(5);
            std::wstring status = live.message;
            if (live.state == LiveNetworkState::Stopped) status = L"Live tracking stopped";
            if (live.state == LiveNetworkState::Live) {
                status = !fresh ? L"Waiting for a fresh reading" : live.lost_events ? L"Some traffic was missed. Totals are partial."
                                : L"All adapters \u00B7 Updates every second";
            }
            text(L"Live app traffic", 18, 203, 310, 17, ink, true);
            text(status, 19, 226, 332, 11.5f, fresh && !live.lost_events ? muted : amber);
            button(D2D1::RectF(366, 206, kContentRight, 238), 15, L"Refresh", ButtonStyle::Filled);

            auto entries = live.entries;
            for (int kind = 0; kind < 2; ++kind) {
                const float left = kind == 0 ? 18.0f : 240.0f;
                const float edge = left + 212;
                const auto accent = kind == 0 ? mint : cyan;
                card(D2D1::RectF(left, 249, edge, 406));
                text(kind == 0 ? L"\u2191  Uploading now" : L"\u2193  Downloading now", left + 11, 256, 190, 12, accent, true);
                auto rate = [kind](const LiveNetworkEntry& e) { return kind == 0 ? e.upload_bps : e.download_bps; };
                std::sort(entries.begin(), entries.end(), [&](const auto& a, const auto& b) {
                    if (rate(a) != rate(b)) return rate(a) > rate(b);
                    return a.id < b.id;
                });
                int count = 0;
                if (fresh) {
                    for (const auto& entry : entries) {
                        if (count == 3 || rate(entry) <= 0) break;
                        const float row = 278 + count * 41.0f;
                        rule(left + 10, edge - 10, row);
                        const bool identified = !entry.processes.empty() && fs::path(entry.id).is_absolute();
                        const bool critical = IsSystemCriticalProcess(entry.name, entry.id, _wcsicmp(entry.name.c_str(), L"svchost.exe") == 0);
                        if (critical) draw_critical_mark(left + 11.0f, row + 5.0f);
                        const float name_x = critical ? (left + 30.0f) : (left + 11.0f);
                        const float name_w = (identified ? 160.0f : 190.0f) - (critical ? 19.0f : 0.0f);
                        text(entry.name, name_x, row + 3, name_w, 12.5f, ink, true);
                        text(FormatSpeed(rate(entry)), left + 11, row + 21, 160, 12, accent);
                        const int id = 200 + int(m_kill_actions.size());
                        if (identified) button(D2D1::RectF(edge - 37, row + 6, edge - 9, row + 34), id,
                                               L"\u00D7", critical ? ButtonStyle::CloseCriticalBox : ButtonStyle::CloseBox,
                                               false, true, 14.5f);
                        m_kill_actions.push_back({id, {entry.name, entry.name, 0, false, L"", 0, entry.id, critical}});
                        ++count;
                    }
                }
                if (count == 0) {
                    text(fresh ? (kind == 0 ? L"No active uploads" : L"No active downloads") : L"No live reading",
                         left + 11, 284, 190, 13, ink, true);
                    text(L"Adapter speed \u00B7 Last 60 sec", left + 11, 310, 190, 11, muted);
                    const auto& graph = kind == 0 ? m_upload_sparkline : m_net_sparkline;
                    auto shade = accent;
                    shade.a = .12f;
                    graph.Render(m_renderer.get(), D2D1::RectF(left + 11, 337, edge - 11, 390), accent, shade);
                }
            }

            const auto& report = m_cached_net_usage;
            const bool native = report.ready && report.status != ReportStatus::Failed && !report.attribution_failed &&
                report.total_download + report.total_upload > 0 && !report.items.empty();
            text(L"Today's data usage", 18, 418, 222, 17, ink, true);
            if (native) {
                right(L"Windows records", kContentRight, 422, 195, 11.5f, muted);
            } else if (!live.coverage_start.empty()) {
                right(L"Tracked since " + live.coverage_start, kContentRight, 422, 195, 11.5f, muted);
            }
            struct DailyRow { std::wstring name; uint64_t bytes; const wchar_t* category; };
            std::vector<DailyRow> daily;
            if (native) {
                for (const auto& e : report.items) {
                    const bool unknown = e.id == L"__OS_UNATTRIBUTED__" || e.id == L"__ATTR_FAILED__";
                    daily.push_back({e.display_name, e.Combined(), unknown ? L"Unattributed" :
                                    e.category == AppUsageCategory::Service ? L"Service" : L""});
                }
            } else {
                for (const auto& e : live.entries) {
                    daily.push_back({e.name, e.today_download + e.today_upload, e.name == L"System" ? L"System" :
                                    e.id.starts_with(L"pid:") ? L"Process" :
                                    _wcsicmp(e.name.c_str(), L"svchost.exe") == 0 ? L"Service host" : L""});
                }
            }
            std::sort(daily.begin(), daily.end(), [](const auto& a, const auto& b) {
                if (a.bytes != b.bytes) return a.bytes > b.bytes;
                return a.name < b.name;
            });
            card(D2D1::RectF(18, 445, kContentRight, 541));
            int count = 0;
            for (const auto& e : daily) {
                if (count == 3 || !e.bytes) break;
                const float row = 445 + count * 32.0f;
                if (count > 0) rule(28, kContentRight - 10, row);
                const auto label = *e.category ? e.name + L" \u00B7 " + e.category : e.name;
                text(label, 29, row + 7, 302, 12.5f, ink);
                right(FormatMemory(e.bytes), kContentRight - 11, row + 7, 103, 12.5f, ink, true);
                ++count;
            }
            if (count == 0) {
                text(L"Daily totals appear as app traffic is recorded.", 29, 455, 410, 12.5f, ink);
                text(L"Since app start  \u00B7  \u2193 " + FormatMemory(d.total_session_download) + L"   \u2191 " +
                     FormatMemory(d.total_session_upload), 29, 484, 410, 12, muted);
            }
        }
        if (m_quick_filter != 1) {
            const float systemTop = m_quick_filter == 0 ? kNetworkBottom + 12.0f : kOverviewTop + 6.0f;
            auto processes = m_top_processes;
            for (int kind = 0; kind < 2; ++kind) {
                const float top = systemTop + kind * kSystemGroupHeight;
                const auto accent = kind == 0 ? blue : mint;
                std::sort(processes.begin(), processes.end(), [kind](const auto& a, const auto& b) {
                    if (kind == 1 && a.memory_bytes != b.memory_bytes) return a.memory_bytes > b.memory_bytes;
                    if (a.cpu_percent != b.cpu_percent) return a.cpu_percent > b.cpu_percent;
                    if (a.memory_bytes != b.memory_bytes) return a.memory_bytes > b.memory_bytes;
                    return a.pid < b.pid;
                });
                text(kind == 0 ? L"Highest CPU usage" : L"Most memory used", 18, top, 420, 16, ink, true);
                card(D2D1::RectF(18, top + 28, kContentRight, top + 149));
                for (size_t i = 0; i < (std::min)(size_t{3}, processes.size()); ++i) {
                    const auto& p = processes[i];
                    const float row = top + 28 + i * 40.0f;
                    if (i > 0) rule(28, kContentRight - 10, row);
                    const bool critical = p.is_system || IsSystemCriticalProcess(p.name, {}, false);
                    if (critical) draw_critical_mark(29.0f, row + 5.0f);
                    text(p.name, critical ? 48.0f : 29.0f, row + 3, critical ? 225.0f : 244.0f, 12.5f, ink, true);
                    text(std::format(L"PID {}", p.pid), 29, row + 21, 185, 10.5f, muted);
                    right(kind == 0 ? FormatPercent(p.cpu_percent) : format_mem_with_pct(p.memory_bytes), 406, row + 9, 126, 12.0f, accent, true);
                    endProcess(row + 5, {p.name, p.name, p.pid, false, L"", 0, L"", critical});
                }
                if (processes.empty()) text(L"Waiting for running processes\u2026", 29, top + 47, 410, 13, muted);
            }
        }
    } else if (m_page == 1) {
        auto processes = m_top_processes;
        std::sort(processes.begin(), processes.end(), [&](const auto& a, const auto& b) {
            if (m_process_sort == ProcessSort::Memory && a.memory_bytes != b.memory_bytes) return a.memory_bytes > b.memory_bytes;
            if (m_process_sort == ProcessSort::Gpu && a.gpu_percent != b.gpu_percent) return a.gpu_percent > b.gpu_percent;
            if (a.cpu_percent != b.cpu_percent) return a.cpu_percent > b.cpu_percent;
            if (a.memory_bytes != b.memory_bytes) return a.memory_bytes > b.memory_bytes;
            if (a.gpu_percent != b.gpu_percent) return a.gpu_percent > b.gpu_percent;
            return a.pid < b.pid;
        });
        float y = viewportTop;
        for (const auto& p : processes) {
            if (y != viewportTop) rule(28, kContentRight - 10, y);
            const bool critical = p.is_system || IsSystemCriticalProcess(p.name, {}, false);
            if (critical) draw_critical_mark(28.0f, y + 7.0f);
            text(p.name, critical ? 47.0f : 28.0f, y + 5, critical ? 123.0f : 142.0f, 13, ink, true);
            text(std::format(L"PID {}", p.pid), 28, y + 23, 142, 10.5f, muted);
            right(FormatPercent(p.cpu_percent), 224, y + 12, 48, 12.5f,
                  m_process_sort == ProcessSort::Cpu ? blue : ink, m_process_sort == ProcessSort::Cpu);
            right(p.gpu_percent >= 0.05 ? FormatPercent(p.gpu_percent) : L"\u2014", 278, y + 12, 48, 12.5f,
                  m_process_sort == ProcessSort::Gpu ? violet : muted, m_process_sort == ProcessSort::Gpu);
            right(format_mem_with_pct(p.memory_bytes), 406, y + 12, 122, 12.0f,
                  m_process_sort == ProcessSort::Memory ? mint : ink, m_process_sort == ProcessSort::Memory);
            endProcess(y + 8, {p.name, p.name, p.pid, false, L"", 0, L"", critical});
            y += kProcessRowStep;
        }
        if (processes.empty()) text(L"Waiting for running processes\u2026", 28, y + 12, 410, 13, muted);
    } else {
        float y = viewportTop;
        for (const auto& disk : m_cached_drives) {
            const int id = 100 + disk.letter - L'A';
            const bool lowSpace = disk.used_pct >= 90;
            const auto rect = D2D1::RectF(18, y, kContentRight, y + 69);
            card(rect, m_hover == id ? 0x1B2942 : 0x131D2F, m_hover == id ? 0x3A5888 : 0x22314A);
            surface(D2D1::RectF(29, y + 10, 63, y + 44), 0x1E2F4D, 7);
            text(std::wstring(1, disk.letter) + L":", 37, y + 16, 23, 14, blue, true);
            text(disk.label, 75, y + 5, 279, 14, ink, true);
            right(L"Open \u2197", 439, y + 7, 77, 11.5f, blue, true);
            text(std::format(L"{} free of {}", FormatMemory(disk.free), FormatMemory(disk.total)), 75, y + 27, 234, 12, muted);
            right(std::format(L"{:.0f}% used", disk.used_pct), 439, y + 27, 116, 11.5f, lowSpace ? amber : muted, lowSpace);
            meter(75, y + 52, 364, disk.used_pct, lowSpace ? amber : mint);
            if (disk.letter >= L'A' && disk.letter <= L'Z') reg(rect, id);
            y += kDriveRowStep;
        }
        if (m_cached_drives.empty()) {
            text(m_storage_refreshing ? L"Reading drives\u2026" : L"No accessible drives. Try Refresh.",
                 28, y + 12, 410, 13, muted);
        }
    }
    body = false;
    target->SetTransform(base);
    target->PopAxisAlignedClip();
    if (MaxScroll() > 0) {
        surface(D2D1::RectF(463, viewportTop, 468, kViewportBottom), 0x182338, 2.5f);
        surface(ScrollThumb(), m_scroll_dragging ? 0x38BDF8 : 0x4E6991, 2.5f);
    }

    rule(18, 462, 558);
    button(D2D1::RectF(18, 568, 107, 603), 0, L"Copy IP");
    button(D2D1::RectF(113, 568, 218, 603), 1, L"Data usage", ButtonStyle::Filled);
    button(D2D1::RectF(224, 568, 359, 603), 2, L"Task Manager");
    button(D2D1::RectF(365, 568, 462, 603), 8, L"Settings");
    if (!m_notice.empty()) text(m_notice, 19, 608, 442, 11.5f, blue);
    else right(L"Esc to close", 461, 608, 125, 11, muted);

    if (m_confirm_active) {
        m_controls.clear();
        m_renderer->FillRoundedRect(D2D1::RectF(0, 0, float(m_width), float(m_height)), 0, D2D1::ColorF(0x050912, .88f));
        if (m_service_picker) {
            card(D2D1::RectF(20, 96, 460, 534), 0x131D2F, 0xD94B5E);
            text(L"Choose a service to stop", 34, 108, 411, 21, D2D1::ColorF(0xFF8C96), true);
            text(m_pending_kill.display_name, 34, 142, 411, 14.5f, blue, true);
            text(L"Warning: Stopping Windows services can cause issues in your laptop.", 34, 168, 411, 12, D2D1::ColorF(0xFF9AA4), true);
            for (int i = 0; i < 4; ++i) {
                const size_t index = m_service_page * 4 + i;
                if (index >= m_service_options.size()) break;
                const auto& option = m_service_options[index];
                button(D2D1::RectF(34, 206 + i * 44.0f, 446, 244 + i * 44.0f), 60 + i, option.display_name, ButtonStyle::Filled);
            }
            const int pages = (std::max)(1, int((m_service_options.size() + 3) / 4));
            button(D2D1::RectF(34, 405, 136, 441), 80, L"Previous", ButtonStyle::Quiet, false, m_service_page > 0);
            text(std::format(L"Page {} of {}", m_service_page + 1, pages), 205, 414, 94, 12, muted);
            button(D2D1::RectF(344, 405, 446, 441), 81, L"Next", ButtonStyle::Quiet, false, m_service_page + 1 < pages);
            button(D2D1::RectF(324, 472, 446, 514), 51, L"Cancel", ButtonStyle::Quiet, true);
        } else {
            const bool critical_warn = m_pending_kill.is_critical || m_pending_kill.is_service ||
                IsSystemCriticalProcess(m_pending_kill.name, m_pending_kill.executable_path, m_pending_kill.is_service);
            if (critical_warn) {
                const float top = (m_height - 260) / 2.0f;
                card(D2D1::RectF(26, top, 454, top + 260), 0x131D2F, 0xFF5A6B);
                text(L"Warning: Important system item", 42, top + 16, 396, 21, D2D1::ColorF(0xFF7A85), true);
                const auto& name = m_pending_kill.display_name.empty() ? m_pending_kill.name : m_pending_kill.display_name;
                text(name, 42, top + 52, 396, 15.5f, blue, true);
                text(m_pending_targets.size() > 1 ? std::format(L"{} processes will close", m_pending_targets.size()) :
                     m_pending_kill.is_service ? L"Service: " + m_pending_kill.service_name : std::format(L"PID {}", m_pending_kill.pid),
                     42, top + 77, 396, 12.5f, muted);
                surface(D2D1::RectF(42, top + 108, 438, top + 172), 0x3A1A23, 8);
                m_renderer->DrawRoundedRect(D2D1::RectF(42.5f, top + 108.5f, 437.5f, top + 171.5f), 8, D2D1::ColorF(0xD94B5E), 1.0f);
                text(L"Not recommended to close.", 54, top + 116, 372, 13, D2D1::ColorF(0xFF9AA4), true);
                text(L"Closing this can make issues or crashes in your laptop.", 54, top + 139, 372, 12, D2D1::ColorF(0xFFD4D8));
                button(D2D1::RectF(196, top + 196, 316, top + 236), 50, m_pending_kill.is_service ? L"Stop anyway" : L"Close anyway", ButtonStyle::Destructive);
                button(D2D1::RectF(324, top + 196, 438, top + 236), 51, L"Cancel", ButtonStyle::Quiet, true);
            } else {
                const float top = (m_height - 230) / 2.0f;
                card(D2D1::RectF(26, top, 454, top + 230), 0x131D2F, 0x2F4366);
                text(m_pending_kill.is_service ? L"Stop this service?" : L"Force close this app?", 42, top + 16, 396, 22, ink, true);
                const auto& name = m_pending_kill.display_name.empty() ? m_pending_kill.name : m_pending_kill.display_name;
                text(name, 42, top + 55, 396, 16, blue, true);
                text(m_pending_targets.size() > 1 ? std::format(L"{} processes will close", m_pending_targets.size()) :
                     m_pending_kill.is_service ? L"Service: " + m_pending_kill.service_name : std::format(L"PID {}", m_pending_kill.pid),
                     42, top + 82, 396, 13, muted);
                text(L"Unsaved work may be lost.", 42, top + 123, 396, 14, amber);
                button(D2D1::RectF(196, top + 173, 316, top + 213), 50, m_pending_kill.is_service ? L"Stop service" : L"Force close", ButtonStyle::Destructive);
                button(D2D1::RectF(324, top + 173, 438, top + 213), 51, L"Cancel", ButtonStyle::Quiet, true);
            }
        }
    }
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderer->EndDraw();
}

} // namespace tmp
