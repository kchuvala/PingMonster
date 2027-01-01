/**
 * @file src/core/probe.cpp
 * @brief Checks whether a host that ignores pings is online anyway.
 */
#include "ping.h"

namespace pm {

/**
 * @brief Looks for other signs of life from a host that did not answer a ping.
 *
 * Tries ARP first, then a TCP connection. Blocks; safe to call from several threads.
 *
 * @param[in] ip Dotted IPv4 address.
 * @param[in] timeoutMs Longest time to wait for the TCP connection, in milliseconds.
 * @param[in] arp True to try ARP.
 * @param[in] tcpPort TCP port to try, or 0 for none.
 * @return What the host answered, "ARP" or for example "TCP 443"; empty if it stayed silent.
 */
std::string confirmOnline(const std::string& ip, int timeoutMs, bool arp, int tcpPort) {
    if (arp && answersArp(ip)) return "ARP";
    if (tcpPort && answersTcp(ip, tcpPort, timeoutMs)) return "TCP " + std::to_string(tcpPort);
    return "";
}

} // namespace pm
