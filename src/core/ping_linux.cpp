/**
 * @file src/core/ping_linux.cpp
 * @brief Ping for Linux.
 *
 * Tries, in order: an unprivileged ping socket, a raw socket (needs CAP_NET_RAW), and the system "ping" command.
 */
#include "ping.h"
#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <ifaddrs.h>
#include <linux/errqueue.h>
#include <linux/neighbour.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/ip_icmp.h>
#include <poll.h>
#include <set>
#include <sstream>
#include <sys/socket.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

namespace pm {
namespace {

using Clock = std::chrono::steady_clock;   ///< Clock for measuring round trips.

/**
 * @brief Computes the Internet checksum (RFC 1071).
 *
 * @param[in] data Bytes to sum.
 * @param[in] len Number of bytes.
 * @return Checksum in network byte order.
 */
uint16_t checksum(const void* data, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint32_t sum = 0;
    for (size_t i = 0; i + 1 < len; i += 2) sum += uint32_t(p[i] << 8 | p[i + 1]);
    if (len & 1) sum += uint32_t(p[len - 1] << 8);
    while (sum >> 16) sum = (sum & 0xffff) + (sum >> 16);
    return htons(uint16_t(~sum));
}

/**
 * @brief Tests whether an errno value means that the host or network cannot be reached.
 *
 * @param[in] e errno value.
 * @return True for an unreachable condition.
 */
bool unreachableErrno(int e) {
    return e == ENETUNREACH || e == EHOSTUNREACH || e == EHOSTDOWN || e == ENETDOWN ||
           e == ECONNREFUSED || e == ENOPROTOOPT;
}

/**
 * @brief Records a socket error as an Unreachable or Error result.
 *
 * @param[out] r Result to fill in.
 * @param[in] e errno value.
 * @param[in] what Description used when the error has no message of its own.
 */
void fail(PingResult& r, int e, const char* what) {
    r.state = unreachableErrno(e) ? State::Unreachable : State::Error;
    switch (e) {
    case EHOSTUNREACH: r.detail = "Destination host unreachable"; break;
    case ENETUNREACH:  r.detail = "Destination network unreachable"; break;
    case ECONNREFUSED: r.detail = "Ping refused by the destination"; break;
    default: r.detail = std::string(what) + ": " + std::generic_category().message(e);
    }
}

/**
 * @brief Pings through the system "ping" command, for accounts that may not open an ICMP socket.
 *
 * @param[in,out] r On entry, holds the numeric address in PingResult::ip. Receives the outcome.
 * @param[in] timeoutMs Longest time to wait, in milliseconds; rounded up to whole seconds.
 */
void systemPing(PingResult& r, int timeoutMs) {
    // r.ip came from inet_ntop, so it is safe to place in a command line.
    std::string cmd = "LC_ALL=C ping -n -c 1 -W " + std::to_string((timeoutMs + 999) / 1000) + " " + r.ip + " 2>&1";
    FILE* f = popen(cmd.c_str(), "r");
    if (!f) { r.detail = "Cannot run the ping command"; return; }
    std::string out;
    char buf[512];
    while (size_t n = fread(buf, 1, sizeof buf, f)) out.append(buf, n);
    int st = pclose(f);
    int code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    size_t t = out.find("time=");
    if (code == 0) {
        r.state = State::Online;
        r.ms = t == std::string::npos ? -1 : std::strtod(out.c_str() + t + 5, nullptr);
    } else if (out.find("nreachable") != std::string::npos) {
        r.state = State::Unreachable;
        r.detail = "Destination unreachable";
    } else if (code == 1) {
        r.state = State::Offline;
    } else {
        r.detail = "This account may not send pings, and the system ping command failed. See README.md.";
    }
}

/** @brief Owns a file descriptor. */
struct Fd {
    int fd;                                ///< The descriptor, or a negative number if none.

    /** @brief Closes the descriptor. */
    ~Fd() { if (fd >= 0) close(fd); }
};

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

/**
 * @brief Tests whether a connection was refused by a router or firewall instead of the host itself.
 *
 * @param[in] fd Socket whose connection was refused; needs the IP_RECVERR option.
 * @param[in] ip Address of the host in network byte order.
 * @return True if the refusal was an ICMP message from another address.
 */
bool refusedByOther(int fd, in_addr_t ip) {
    char ctl[512], body[128];
    iovec iov{body, sizeof body};
    msghdr m{};
    m.msg_iov = &iov; m.msg_iovlen = 1;
    m.msg_control = ctl; m.msg_controllen = sizeof ctl;
    if (recvmsg(fd, &m, MSG_ERRQUEUE | MSG_DONTWAIT) < 0) return false;       // refused by TCP itself
    for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
        if (c->cmsg_level != SOL_IP || c->cmsg_type != IP_RECVERR) continue;
        auto* e = reinterpret_cast<sock_extended_err*>(CMSG_DATA(c));
        auto* from = reinterpret_cast<sockaddr_in*>(SO_EE_OFFENDER(e));
        if (e->ee_origin == SO_EE_ORIGIN_ICMP && from->sin_family == AF_INET && from->sin_addr.s_addr != ip) return true;
    }
    return false;
}

/**
 * @brief Looks up an address in the kernel's neighbor (ARP) table.
 *
 * @param[in] ip Address in network byte order.
 * @return NUD_* state of the entry, or 0 if there is none.
 */
int neighborState(in_addr_t ip) {
    Fd s{socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE)};
    if (s.fd < 0) return 0;
    timeval limit{1, 0};
    setsockopt(s.fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    struct { nlmsghdr h; ndmsg n; } req{};
    req.h.nlmsg_len = sizeof req;
    req.h.nlmsg_type = RTM_GETNEIGH;
    req.h.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    req.n.ndm_family = AF_INET;
    if (send(s.fd, &req, sizeof req, 0) < 0) return 0;
    int state = 0;
    alignas(nlmsghdr) char buf[32768];
    while (true) {
        const ssize_t n = recv(s.fd, buf, sizeof buf, 0);
        if (n <= 0) return state;
        int len = int(n);
        for (auto* h = reinterpret_cast<nlmsghdr*>(buf); NLMSG_OK(h, unsigned(len)); h = NLMSG_NEXT(h, len)) {
            if (h->nlmsg_type == NLMSG_DONE || h->nlmsg_type == NLMSG_ERROR) return state;
            if (h->nlmsg_type != RTM_NEWNEIGH) continue;
            auto* m = static_cast<ndmsg*>(NLMSG_DATA(h));
            int left = int(h->nlmsg_len) - int(NLMSG_LENGTH(sizeof *m));
            for (auto* a = reinterpret_cast<rtattr*>(reinterpret_cast<char*>(m) + NLMSG_ALIGN(sizeof *m)); RTA_OK(a, left); a = RTA_NEXT(a, left))
                if (a->rta_type == NDA_DST && RTA_PAYLOAD(a) == sizeof ip && !std::memcmp(RTA_DATA(a), &ip, sizeof ip)) state |= m->ndm_state;
        }
    }
}

} // namespace

/**
 * Linux: does nothing; present to match the Windows version.
 */
void pingInit() {}

/**
 * Linux: tries a ping socket, then a raw socket, then the system "ping" command. Parameters and
 * result are described in ping.h.
 */
PingResult pingAddress(const std::string& address, int timeoutMs) {
    PingResult r;
    std::string why = checkAddress(address);
    if (!why.empty()) { r.detail = why; return r; }

    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (int e = getaddrinfo(address.c_str(), nullptr, &hints, &res)) {
        r.state = State::Unresolved;
        r.detail = gai_strerror(e);
        return r;
    }
    sockaddr_in dst = *reinterpret_cast<sockaddr_in*>(res->ai_addr);
    freeaddrinfo(res);
    dst.sin_port = 0;
    char text[INET_ADDRSTRLEN] = "";
    inet_ntop(AF_INET, &dst.sin_addr, text, sizeof text);
    r.ip = text;

    bool raw = false;
    Fd s{socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_ICMP)};
    if (s.fd < 0) {
        raw = true;
        s.fd = socket(AF_INET, SOCK_RAW | SOCK_CLOEXEC, IPPROTO_ICMP);
    }
    if (s.fd < 0) { systemPing(r, timeoutMs); return r; }

    int on = 1;
    setsockopt(s.fd, SOL_IP, IP_RECVERR, &on, sizeof on);
    if (connect(s.fd, reinterpret_cast<sockaddr*>(&dst), sizeof dst) < 0) {
        fail(r, errno, "No route from this computer");
        return r;
    }

    static std::atomic<uint16_t> counter{0};
    const uint16_t seq = htons(++counter), id = htons(uint16_t(getpid()));
    struct { icmphdr h; char data[32]; } pkt{};
    pkt.h.type = ICMP_ECHO;
    pkt.h.un.echo.id = id;
    pkt.h.un.echo.sequence = seq;
    std::memcpy(pkt.data, "PingMonster PingMonster PingMons", sizeof pkt.data);
    pkt.h.checksum = checksum(&pkt, sizeof pkt);

    const auto start = Clock::now();
    const auto deadline = start + std::chrono::milliseconds(timeoutMs);
    if (send(s.fd, &pkt, sizeof pkt, 0) < 0) { fail(r, errno, "Cannot send"); return r; }

    while (true) {
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (left < 0) break;
        pollfd p{s.fd, POLLIN, 0};
        int n = poll(&p, 1, int(left) + 1);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) continue;                       // the deadline check above ends the loop

        if (p.revents & POLLERR) {                  // an ICMP error came back
            char ctl[512];
            char body[128];
            iovec iov{body, sizeof body};
            msghdr m{};
            m.msg_iov = &iov; m.msg_iovlen = 1;
            m.msg_control = ctl; m.msg_controllen = sizeof ctl;
            if (recvmsg(s.fd, &m, MSG_ERRQUEUE | MSG_DONTWAIT) >= 0) {
                for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
                    if (c->cmsg_level != SOL_IP || c->cmsg_type != IP_RECVERR) continue;
                    sock_extended_err e;
                    std::memcpy(&e, CMSG_DATA(c), sizeof e);
                    fail(r, int(e.ee_errno), "Destination unreachable");
                    if (e.ee_origin == SO_EE_ORIGIN_ICMP) r.state = State::Unreachable;
                    return r;
                }
            }
        }
        char buf[1500];
        ssize_t len = recv(s.fd, buf, sizeof buf, MSG_DONTWAIT);
        if (len < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
            fail(r, errno, "Destination unreachable");
            return r;
        }
        size_t off = 0;
        if (raw) {
            if (len < ssize_t(sizeof(iphdr))) continue;
            off = size_t(reinterpret_cast<iphdr*>(buf)->ihl) * 4;
        }
        if (size_t(len) < off + sizeof(icmphdr)) continue;
        icmphdr h;
        std::memcpy(&h, buf + off, sizeof h);
        if (h.type != ICMP_ECHOREPLY || h.un.echo.sequence != seq || (raw && h.un.echo.id != id)) continue;
        r.state = State::Online;
        r.ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        return r;
    }
    r.state = State::Offline;
    return r;
}

/**
 * Linux: uses getnameinfo(). Parameters and result are described in ping.h.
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
 * Linux: uses getifaddrs(), and /proc/net/route to find the default route. The result is described in
 * ping.h.
 */
std::vector<std::string> localSubnets() {
    std::set<std::string> routed;              // interfaces with a default route
    std::ifstream routes("/proc/net/route");
    std::string line, name, dest;
    while (std::getline(routes, line)) {
        std::istringstream in(line);
        if (in >> name >> dest && dest == "00000000") routed.insert(name);
    }
    std::vector<std::string> out, others;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list)) return out;
    for (ifaddrs* i = list; i; i = i->ifa_next) {
        if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP)) continue;
        const uint32_t ip = ntohl(reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr);
        uint32_t mask = ntohl(reinterpret_cast<sockaddr_in*>(i->ifa_netmask)->sin_addr.s_addr);
        int prefix = 0;
        for (; mask & 0x80000000u; mask <<= 1) ++prefix;
        const std::string s = suggestSubnet(ip, prefix);
        if (!s.empty()) (routed.count(i->ifa_name) ? out : others).push_back(s);
    }
    freeifaddrs(list);
    out.insert(out.end(), others.begin(), others.end());
    return out;
}

/**
 * Linux: lets the kernel do the asking and reads the outcome from its neighbor table, which needs no
 * special rights. The result is described in ping.h. An old entry is checked again by the kernel, which
 * takes it up to eight seconds. An answer less than about a minute old is accepted as it is.
 */
bool answersArp(const std::string& ip) {
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(9);                   // "discard"; any packet makes the kernel check the neighbor
    if (inet_pton(AF_INET, ip.c_str(), &dst.sin_addr) != 1) return false;
    if (!neighborState(dst.sin_addr.s_addr)) return false;     // the failed ping would have left an entry
    Fd s{socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)};
    if (s.fd >= 0) sendto(s.fd, "", 0, 0, reinterpret_cast<sockaddr*>(&dst), sizeof dst);
    const auto deadline = Clock::now() + std::chrono::seconds(9);
    while (true) {
        const int state = neighborState(dst.sin_addr.s_addr);
        if (state & NUD_REACHABLE) return true;
        if (!(state & (NUD_INCOMPLETE | NUD_STALE | NUD_DELAY | NUD_PROBE)) || Clock::now() > deadline) return false;
        usleep(200000);
    }
}

/**
 * Linux: uses a non-blocking connect(). Parameters and result are described in ping.h.
 */
bool answersTcp(const std::string& ip, int port, int timeoutMs) {
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(uint16_t(port));
    if (inet_pton(AF_INET, ip.c_str(), &dst.sin_addr) != 1) return false;
    Fd s{socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)};
    if (s.fd < 0) return false;
    int on = 1;
    setsockopt(s.fd, SOL_IP, IP_RECVERR, &on, sizeof on);      // for refusedByOther()
    int err = connect(s.fd, reinterpret_cast<sockaddr*>(&dst), sizeof dst) ? errno : 0;
    if (err == EINPROGRESS) {
        pollfd p{s.fd, POLLOUT, 0};
        const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
        int n;
        do {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            n = poll(&p, 1, int(std::max<long long>(0, left)));
        } while (n < 0 && errno == EINTR);
        socklen_t len = sizeof err;
        if (n <= 0 || getsockopt(s.fd, SOL_SOCKET, SO_ERROR, &err, &len)) return false;
    }
    return err == 0 || (err == ECONNREFUSED && !refusedByOther(s.fd, dst.sin_addr.s_addr));
}

} // namespace pm
