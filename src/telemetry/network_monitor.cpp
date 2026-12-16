// TrafficMonitorPlus - Network Monitor Implementation
#include "pch.h"
#include "telemetry/network_monitor.h"

#include <ws2tcpip.h>
#include <netioapi.h>

namespace tmp {

// ---------------------------------------------------------------------------
// Interfaces eligible for Auto's link-level counters.
static bool IsLinkAdapter(const MIB_IF_ROW2& row) {
    return row.Type == IF_TYPE_ETHERNET_CSMACD || row.Type == IF_TYPE_IEEE80211 ||
           row.Type == IF_TYPE_GIGABITETHERNET || row.Type == IF_TYPE_WWANPP ||
           row.Type == IF_TYPE_WWANPP2;
}

static bool IsActive(const MIB_IF_ROW2& row) {
    return row.InterfaceIndex != 0 && row.OperStatus == IfOperStatusUp;
}

static std::wstring InterfaceId(const MIB_IF_ROW2& row) {
    wchar_t id[39]{};
    return StringFromGUID2(row.InterfaceGuid, id, _countof(id)) ? id : L"";
}

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------
NetworkMonitor::NetworkMonitor(const std::wstring& adapter_filter)
    : m_adapter_filter(adapter_filter)
    , m_is_manual_selection(!adapter_filter.empty())
{
}

// ---------------------------------------------------------------------------
// SetAdapterFilter
// ---------------------------------------------------------------------------
void NetworkMonitor::SetAdapterFilter(const std::wstring& name) {
    if (m_adapter_filter == name) return;
    m_adapter_filter = name;
    m_is_manual_selection = !name.empty();
    m_adapter_index = 0;
    m_adapter_luid = {};
    m_adapter_connected = false;
    m_initialized   = false;
    m_download_bps  = -1.0;
    m_upload_bps    = -1.0;
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// ResetBaseline - clean counter reset on connect or adapter change
// ---------------------------------------------------------------------------
void NetworkMonitor::ResetBaseline(const MIB_IF_ROW2& row, std::chrono::steady_clock::time_point now) {
    m_prev_in_bytes  = row.InOctets;
    m_prev_out_bytes = row.OutOctets;
    m_prev_time      = now;
    m_download_bps   = -1.0;
    m_upload_bps     = -1.0;
    m_initialized    = true;
}

// ---------------------------------------------------------------------------
// ComputeRates - calculate instantaneous rate and accumulate session bytes
// ---------------------------------------------------------------------------
void NetworkMonitor::ComputeRates(const MIB_IF_ROW2& row, std::chrono::steady_clock::time_point now) {
    const double elapsed_sec = std::chrono::duration<double>(now - m_prev_time).count();
    if (elapsed_sec > 0.001) {
        const uint64_t in_bytes  = row.InOctets;
        const uint64_t out_bytes = row.OutOctets;

        const uint64_t in_delta  = (in_bytes  >= m_prev_in_bytes)  ? (in_bytes  - m_prev_in_bytes)  : 0;
        const uint64_t out_delta = (out_bytes >= m_prev_out_bytes) ? (out_bytes - m_prev_out_bytes) : 0;

        m_download_bps = in_bytes>=m_prev_in_bytes?static_cast<double>(in_delta)/elapsed_sec:-1.0;
        m_upload_bps   = out_bytes>=m_prev_out_bytes?static_cast<double>(out_delta)/elapsed_sec:-1.0;

        m_total_download_bytes += in_delta;
        m_total_upload_bytes   += out_delta;

        m_prev_in_bytes  = in_bytes;
        m_prev_out_bytes = out_bytes;
        m_prev_time      = now;
    }
}

// ---------------------------------------------------------------------------
// MarkDisconnected - mark current adapter as unavailable
// ---------------------------------------------------------------------------
void NetworkMonitor::MarkDisconnected() {
    m_adapter_index = 0;
    m_adapter_luid = {};
    m_adapter_connected = false;
    m_download_bps = -1.0;
    m_upload_bps   = -1.0;
    m_adapter_name = m_adapter_filter.empty() ? L"No active network" : (m_adapter_filter + L" (Disconnected)");
}

// ---------------------------------------------------------------------------
// Init
// ---------------------------------------------------------------------------
void NetworkMonitor::Init() {
    PMIB_IF_TABLE2 table = nullptr;
    DWORD result = GetIfTable2(&table);
    if (result != NO_ERROR || !table) {
        m_download_bps = m_upload_bps = -1.0;
        m_initialized = false;
        m_adapter_connected = false;
        return;
    }

    PollWithTable(table, std::chrono::steady_clock::now());
    FreeMibTable(table);
    UpdateLocalIP();
}

const MIB_IF_ROW2* NetworkMonitor::SelectAdapter(const MIB_IF_TABLE2& table) const {
    if (m_is_manual_selection) {
        GUID guid{};
        const bool by_id = m_adapter_filter.front() == L'{' &&
            SUCCEEDED(CLSIDFromString(m_adapter_filter.c_str(), &guid));
        const MIB_IF_ROW2* description_match = nullptr;
        const MIB_IF_ROW2* partial_match = nullptr;
        bool ambiguous_description = false;
        bool ambiguous_partial = false;
        auto lower = [](std::wstring value) {
            if (!value.empty()) CharLowerBuffW(value.data(), static_cast<DWORD>(value.size()));
            return value;
        };
        const std::wstring legacy_filter = by_id ? L"" : lower(m_adapter_filter);
        for (ULONG i = 0; i < table.NumEntries; ++i) {
            const auto& row = table.Table[i];
            if (by_id) {
                if (IsEqualGUID(guid, row.InterfaceGuid)) return &row;
                continue;
            }
            if (_wcsicmp(row.Alias, m_adapter_filter.c_str()) == 0) return &row;
            if (_wcsicmp(row.Description, m_adapter_filter.c_str()) == 0) {
                ambiguous_description |= description_match != nullptr;
                description_match = &row;
            }
            if (lower(row.Description).find(legacy_filter) != std::wstring::npos ||
                lower(row.Alias).find(legacy_filter) != std::wstring::npos) {
                ambiguous_partial |= partial_match != nullptr;
                partial_match = &row;
            }
        }
        if (description_match) return ambiguous_description ? nullptr : description_match;
        return ambiguous_partial ? nullptr : partial_match;
    }

    // Use the active route when it leads to a supported link. Falling back to
    // a link keeps tunnel traffic measured at the underlying adapter.
    for (const auto& [family, address] : {std::pair{AF_INET, L"8.8.8.8"},
                                         std::pair{AF_INET6, L"2001:4860:4860::8888"}}) {
        SOCKADDR_INET destination{};
        destination.si_family = static_cast<ADDRESS_FAMILY>(family);
        void* target = family == AF_INET
            ? static_cast<void*>(&destination.Ipv4.sin_addr)
            : static_cast<void*>(&destination.Ipv6.sin6_addr);
        if (InetPtonW(family, address, target) != 1) continue;
        MIB_IPFORWARD_ROW2 route{};
        SOCKADDR_INET source{};
        if (GetBestRoute2(nullptr, 0, nullptr, &destination, 0, &route, &source) != NO_ERROR) continue;
        for (ULONG i = 0; i < table.NumEntries; ++i) {
            const auto& row = table.Table[i];
            if (row.InterfaceIndex == route.InterfaceIndex && IsActive(row) && IsLinkAdapter(row)) return &row;
        }
    }
    for (ULONG i = 0; i < table.NumEntries; ++i) {
        const auto& row = table.Table[i];
        if (IsActive(row) && IsLinkAdapter(row)) return &row;
    }
    return nullptr;
}

void NetworkMonitor::PollWithTable(PMIB_IF_TABLE2 table, std::chrono::steady_clock::time_point now) {
    const auto* row = table ? SelectAdapter(*table) : nullptr;
    if (!row || !IsActive(*row)) {
        MarkDisconnected();
        return;
    }
    if (!m_initialized || !m_adapter_connected || row->InterfaceIndex != m_adapter_index ||
        row->InterfaceLuid.Value != m_adapter_luid.Value) {
        ResetBaseline(*row, now);
    } else {
        ComputeRates(*row, now);
    }
    m_adapter_index = row->InterfaceIndex;
    m_adapter_luid = row->InterfaceLuid;
    m_adapter_name = row->Description[0] ? row->Description : row->Alias;
    m_adapter_connected = true;
}

// ---------------------------------------------------------------------------
// Poll - compute current network rates
// ---------------------------------------------------------------------------
void NetworkMonitor::Poll() {
    PMIB_IF_TABLE2 table = nullptr;
    DWORD result = GetIfTable2(&table);
    if (result != NO_ERROR || !table) {
        MarkDisconnected();
        UpdateLocalIP();
        return;
    }

    PollWithTable(table, std::chrono::steady_clock::now());
    FreeMibTable(table);
    UpdateLocalIP();
}

// ---------------------------------------------------------------------------
// UpdateLocalIP - resolve the IP address of the active adapter
// ---------------------------------------------------------------------------
void NetworkMonitor::UpdateLocalIP() {
    const auto now = std::chrono::steady_clock::now();
    if (m_ip_adapter_index == m_adapter_index && now - m_ip_refresh < std::chrono::seconds(5)) return;
    m_ip_adapter_index = m_adapter_index;
    m_ip_refresh = now;
    m_local_ip.clear();

    if (m_adapter_index == 0)
        return;

    // Query unicast address table
    PMIB_UNICASTIPADDRESS_TABLE addr_table = nullptr;
    DWORD result = GetUnicastIpAddressTable(AF_UNSPEC, &addr_table);
    if (result != NO_ERROR || !addr_table)
        return;

    for (ULONG i = 0; i < addr_table->NumEntries; ++i) {
        const MIB_UNICASTIPADDRESS_ROW& addr = addr_table->Table[i];
        if (addr.InterfaceLuid.Value != m_adapter_luid.Value) continue;
        wchar_t buf[64]{};
        if (addr.Address.si_family == AF_INET &&
            InetNtopW(AF_INET, &addr.Address.Ipv4.sin_addr, buf, _countof(buf))) {
            m_local_ip = buf;
            break;
        }
        if (m_local_ip.empty() && addr.Address.si_family == AF_INET6 &&
            InetNtopW(AF_INET6, &addr.Address.Ipv6.sin6_addr, buf, _countof(buf))) {
            m_local_ip = buf;
        }
    }

    FreeMibTable(addr_table);
}

std::vector<NetworkAdapterOption> NetworkMonitor::GetAvailableAdapters() {
    std::vector<NetworkAdapterOption> list;
    PMIB_IF_TABLE2 table = nullptr;
    if (GetIfTable2(&table) == NO_ERROR && table) {
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            const auto& row = table->Table[i];
            if (!IsLinkAdapter(row) || IsEqualGUID(row.InterfaceGuid, GUID{})) continue;
            list.push_back({InterfaceId(row), row.Alias[0] ? row.Alias : row.Description, IsActive(row)});
        }
        FreeMibTable(table);
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
        if (a.connected != b.connected) return a.connected;
        return a.label < b.label;
    });
    return list;
}

} // namespace tmp
