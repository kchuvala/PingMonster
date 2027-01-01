/**
 * @file src/core/scan.h
 * @brief Finds hosts by pinging every address of a subnet.
 */
#pragma once
#include "monitor.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace pm {

constexpr int kMinPrefix = 16;             ///< Largest subnet that may be scanned (65,534 addresses).
constexpr int kScanTimeoutMs = 1000;       ///< Longest wait for each reply during a scan, in milliseconds.
constexpr int kScanAttempts = 2;           ///< Pings sent to an address before giving up on it.
constexpr size_t kScanThreads = 64;        ///< Largest number of addresses pinged at the same time.
extern const char* const kScannedGroup;    ///< Name of the group that receives the hosts found.

/** @brief A range of IPv4 addresses. Addresses are numbers in host byte order. */
struct Subnet {
    uint32_t first = 0;                    ///< First address to ping.
    uint32_t count = 0;                    ///< Number of addresses to ping.
};
std::string parseSubnet(const std::string& textIn, Subnet& out);
std::string ipText(uint32_t ip);

/** @brief A host that answered during a scan. */
struct FoundHost {
    uint32_t ip = 0;                       ///< Address in host byte order.
    std::string name;                      ///< Name from reverse DNS; empty if it has none.
    double ms = -1;                        ///< Round-trip time in milliseconds, or -1 if it did not answer pings.
    std::string via;                       ///< What it answered instead of a ping, such as "ARP"; else empty.
};

/** @brief State of a scan. */
struct ScanProgress {
    uint32_t total = 0;                    ///< Number of addresses in the scan.
    uint32_t done = 0;                     ///< Number of addresses finished.
    bool running = false;                  ///< True until every address is finished or the scan is stopped.
    std::vector<FoundHost> found;          ///< Hosts found so far, in address order.
    std::string error;                     ///< First local error, such as a missing permission; empty if none.
};

/** @brief Scans a subnet on background threads. */
class Scanner {
public:
    /** @brief Finds the name of an address; returns an empty string if it has none. */
    using NameFn = std::function<std::string(const std::string&)>;
    explicit Scanner(Monitor::PingFn ping = pingAddress, NameFn name = reverseName,
                     Monitor::ConfirmFn confirm = confirmOnline);
    ~Scanner();

    void start(const Subnet& net, bool arp);
    void stop();
    ScanProgress progress() const;

private:
    struct Shared;
    static void worker(std::shared_ptr<Shared> s);
    Monitor::PingFn ping_;                 ///< Performs one ping.
    NameFn name_;                          ///< Performs one name lookup.
    Monitor::ConfirmFn confirm_;           ///< Checks an address that did not answer pings.
    std::shared_ptr<Shared> s_;            ///< State of the current scan; nullptr before the first.
};

std::string scanNote(const FoundHost& f, bool isNew);
std::string scanSummary(const ScanProgress& p, size_t fresh, bool stopped);
int addScanned(Config& cfg, const std::vector<FoundHost>& hosts);

} // namespace pm
