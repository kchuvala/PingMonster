/**
 * @file src/core/ping_win.cpp
 * @brief Ping for Windows, through the IP Helper API.
 *
 * Needs no administrator rights.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <icmpapi.h>
#include "ping.h"
#include <cstdint>
#include <cstring>

namespace pm {

namespace {

/**
 * @brief Formats the subnet to suggest for one of this computer's addresses.
 *
 * @param[in] ip Address in host byte order.
 * @param[in] prefix Prefix length.
 * @return The subnet, or an empty string for loopback, self-assigned and single addresses.
 */
std::string suggestSubnet(uint32_t ip, int prefix) {
    if (ip >> 24 == 127 || ip >> 16 == 0xA9FE || prefix < 1 || prefix > 30) return "";
    if (prefix < 20) prefix = 24;
    in_addr net{};
    net.s_addr = htonl(ip & ~(0xFFFFFFFFu >> prefix));
    char text[INET_ADDRSTRLEN] = "";
    inet_ntop(AF_INET, &net, text, sizeof text);
    return std::string(text) + "/" + std::to_string(prefix);
}

} // namespace

/**
 * Windows: starts Winsock.
 */
void pingInit() {
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
}

/**
 * Windows: uses IcmpSendEcho(). Parameters and result are described in ping.h.
 */
PingResult pingAddress(const std::string& address, int timeoutMs) {
    PingResult r;
    std::string why = checkAddress(address);
    if (!why.empty()) { r.detail = why; return r; }

    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    if (int e = getaddrinfo(address.c_str(), nullptr, &hints, &res)) {
        r.state = State::Unresolved;
        r.detail = e == WSAHOST_NOT_FOUND || e == WSANO_DATA ? "No IPv4 address was found for this name"
                                                             : "Name lookup failed (error " + std::to_string(e) + ")";
        return r;
    }
    in_addr ip = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    char text[INET_ADDRSTRLEN] = "";
    inet_ntop(AF_INET, &ip, text, sizeof text);
    r.ip = text;

    HANDLE h = IcmpCreateFile();
    if (h == INVALID_HANDLE_VALUE) {
        r.detail = "Cannot open ICMP (error " + std::to_string(GetLastError()) + ")";
        return r;
    }
    char payload[32];
    std::memcpy(payload, "PingMonster PingMonster PingMons", sizeof payload);
    alignas(8) char buf[sizeof(ICMP_ECHO_REPLY) + sizeof payload + 64];
    DWORD n = IcmpSendEcho(h, ip.s_addr, payload, sizeof payload, nullptr, buf, sizeof buf, DWORD(timeoutMs));
    DWORD err = GetLastError();
    IcmpCloseHandle(h);

    auto* rep = reinterpret_cast<ICMP_ECHO_REPLY*>(buf);
    DWORD status = n ? rep->Status : err;
    switch (status) {
    case IP_SUCCESS:
        if (n) { r.state = State::Online; r.ms = double(rep->RoundTripTime); }
        else r.state = State::Offline;
        break;
    case IP_REQ_TIMED_OUT:        r.state = State::Offline; break;
    case IP_DEST_NET_UNREACHABLE: r.state = State::Unreachable; r.detail = "Destination network unreachable"; break;
    case IP_DEST_HOST_UNREACHABLE:r.state = State::Unreachable; r.detail = "Destination host unreachable"; break;
    case IP_DEST_PROT_UNREACHABLE:
    case IP_DEST_PORT_UNREACHABLE:r.state = State::Unreachable; r.detail = "Ping refused by the destination"; break;
    case IP_TTL_EXPIRED_TRANSIT:  r.state = State::Unreachable; r.detail = "Routing loop (TTL expired)"; break;
    case IP_BAD_ROUTE:
    case IP_GENERAL_FAILURE:
    case ERROR_NETWORK_UNREACHABLE:
    case ERROR_HOST_UNREACHABLE:  r.state = State::Unreachable; r.detail = "No route from this computer"; break;
    default: r.detail = "Ping failed (error " + std::to_string(status) + ")";
    }
    return r;
}

/**
 * Windows: uses getnameinfo(). Parameters and result are described in ping.h.
 */
std::string reverseName(const std::string& ip) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    char name[NI_MAXHOST] = "";
    if (inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1 ||
        getnameinfo(reinterpret_cast<sockaddr*>(&a), sizeof a, name, sizeof name, nullptr, 0, NI_NAMEREQD)) return "";
    return name;
}

/**
 * Windows: uses GetAdaptersAddresses(). The result is described in ping.h.
 */
std::vector<std::string> localSubnets() {
    std::vector<std::string> out, others;
    const ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 32768, err;
    std::vector<ULONGLONG> buf;                // 8-byte items keep the structures aligned
    IP_ADAPTER_ADDRESSES* list;
    do {
        buf.resize(size / sizeof buf[0] + 1);
        list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
        err = GetAdaptersAddresses(AF_INET, flags, nullptr, list, &size);
    } while (err == ERROR_BUFFER_OVERFLOW && size < 1000000);
    if (err != NO_ERROR) return out;
    for (auto* a = list; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp) continue;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            const uint32_t ip = ntohl(reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.s_addr);
            const std::string s = suggestSubnet(ip, u->OnLinkPrefixLength);
            if (!s.empty()) (a->FirstGatewayAddress ? out : others).push_back(s);
        }
    }
    out.insert(out.end(), others.begin(), others.end());
    return out;
}

/**
 * Windows: uses ResolveIpNetEntry2(), which discards the remembered answer and asks again. If that is not
 * possible, uses SendARP(), which may return a remembered answer. The result is described in ping.h.
 */
bool answersArp(const std::string& ip) {
    in_addr a{};
    MIB_IPFORWARDROW route{};
    if (inet_pton(AF_INET, ip.c_str(), &a) != 1 || GetBestRoute(a.s_addr, 0, &route) != NO_ERROR) return false;
    if (route.dwForwardType != MIB_IPROUTE_TYPE_DIRECT || (ntohl(a.s_addr) >> 24) == 127) return false;    // behind a router
    MIB_IPNET_ROW2 row{};
    row.Address.Ipv4.sin_family = AF_INET;
    row.Address.Ipv4.sin_addr = a;
    row.InterfaceIndex = route.dwForwardIfIndex;
    // Wine has only a placeholder for this function, and calling it would end the program.
    static const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll"), "wine_get_version") != nullptr;
    if (!wine) {
        const auto err = ResolveIpNetEntry2(&row, nullptr);
        if (err == NO_ERROR) return row.PhysicalAddressLength > 0;
        if (err == ERROR_BAD_NET_NAME) return false;           // nobody answered
    }
    ULONG mac[2] = {}, len = 6;
    return SendARP(a.s_addr, 0, mac, &len) == NO_ERROR && len > 0;
}

/**
 * Windows: uses a non-blocking connect(). Parameters and result are described in ping.h.
 */
bool answersTcp(const std::string& ip, int port, int timeoutMs) {
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(u_short(port));
    if (inet_pton(AF_INET, ip.c_str(), &dst.sin_addr) != 1) return false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
    int err = connect(s, reinterpret_cast<sockaddr*>(&dst), sizeof dst) ? WSAGetLastError() : 0;
    if (err == WSAEWOULDBLOCK) {
        fd_set done, failed;                   // a refused connection is reported as an exception
        FD_ZERO(&done);
        FD_ZERO(&failed);
        FD_SET(s, &done);
        FD_SET(s, &failed);
        timeval t{timeoutMs / 1000, timeoutMs % 1000 * 1000};
        int len = sizeof err;
        if (select(0, nullptr, &done, &failed, &t) <= 0 || getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len))
            err = WSAETIMEDOUT;
    }
    closesocket(s);
    return err == 0 || err == WSAECONNREFUSED;
}

} // namespace pm
