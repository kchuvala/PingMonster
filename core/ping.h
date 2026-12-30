/**
 * @file core/ping.h
 * @brief Sends a single ping and looks up network details. Each platform has its own implementation.
 *
 * See ping_win.cpp and ping_linux.cpp.
 */
#pragma once
#include "config.h"
#include <string>
#include <vector>

namespace pm {

/** @brief Outcome of one ping. */
struct PingResult {
    State state = State::Error;            ///< Online, Offline, Unreachable, Unresolved or Error.
    double ms = -1;                        ///< Round-trip time in milliseconds, or -1.
    std::string ip;                        ///< Address that was pinged; empty if the lookup failed.
    std::string detail;                    ///< Extra explanation for the user; may be empty.
};

/**
 * @brief Prepares the system for pinging. Call once, before the first ping.
 */
void pingInit();

/**
 * @brief Looks up a host and sends it one ping.
 *
 * Blocks until there is a reply, an error or a timeout. Safe to call from several threads. The name
 * lookup is not limited by the timeout.
 *
 * @param[in] address Hostname or IPv4 address.
 * @param[in] timeoutMs Longest time to wait for the reply, in milliseconds.
 * @return The outcome, with the round-trip time if the host replied.
 */
PingResult pingAddress(const std::string& address, int timeoutMs);

/**
 * @brief Finds the name of an address through reverse DNS. Blocks; safe to call from several threads.
 *
 * @param[in] ip Dotted IPv4 address.
 * @return The name, or an empty string if it has none.
 */
std::string reverseName(const std::string& ip);

/**
 * @brief Lists the IPv4 subnets this computer is connected to, to suggest what to scan.
 *
 * A subnet with more than 4,094 addresses is reduced to the /24 around this computer's address.
 *
 * @return Subnets such as "192.168.1.0/24". Those that lead to the internet come first.
 */
std::vector<std::string> localSubnets();

} // namespace pm
