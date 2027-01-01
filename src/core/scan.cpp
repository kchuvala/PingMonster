/**
 * @file src/core/scan.cpp
 * @brief Implementation of the subnet scan.
 */
#include "scan.h"
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <thread>

namespace pm {

const char* const kScannedGroup = "Scanned";

namespace {

/**
 * @brief Converts a dotted IPv4 address to a number.
 *
 * @param[in] s Address; must be valid according to isIPv4().
 * @return The address in host byte order.
 */
uint32_t ipNumber(const std::string& s) {
    unsigned a = 0, b = 0, c = 0, d = 0;
    std::sscanf(s.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d);
    return a << 24 | b << 16 | c << 8 | d;
}

} // namespace

/**
 * @brief Formats an address in dotted form.
 *
 * @param[in] ip Address in host byte order.
 * @return Text such as "192.168.1.20".
 */
std::string ipText(uint32_t ip) {
    return std::to_string(ip >> 24) + "." + std::to_string(ip >> 16 & 255) + "." +
           std::to_string(ip >> 8 & 255) + "." + std::to_string(ip & 255);
}

/**
 * @brief Reads a subnet entered by the user.
 *
 * Accepts a prefix length (192.168.1.0/24) or a mask (192.168.1.0/255.255.255.0). Any address of the
 * subnet may be given. The network and broadcast addresses are left out, except in /31 and /32 subnets,
 * which have none.
 *
 * @param[in] textIn Text to parse.
 * @param[out] out Receives the addresses to scan; unchanged on failure.
 * @return An empty string on success, otherwise a message to show the user.
 */
std::string parseSubnet(const std::string& textIn, Subnet& out) {
    const std::string form = "Enter a subnet as an address and a prefix length, like 192.168.1.0/24.";
    const size_t slash = textIn.find('/');
    if (slash == std::string::npos) return form;
    const std::string addr = trim(textIn.substr(0, slash)), size = trim(textIn.substr(slash + 1));
    if (!isIPv4(addr)) return form;
    int prefix = 0;
    if (isIPv4(size)) {
        const uint32_t mask = ipNumber(size);
        while (prefix < 32 && (mask << prefix & 0x80000000u)) ++prefix;
        if (prefix < 32 && mask << prefix) return "That is not a valid subnet mask. Use one like 255.255.255.0.";
    } else {
        if (size.empty() || size.size() > 2 || size.find_first_not_of("0123456789") != std::string::npos) return form;
        prefix = std::stoi(size);
        if (prefix > 32) return "The prefix length can be at most 32.";
    }
    if (prefix < kMinPrefix)
        return "That subnet is too large to scan. Use a prefix length of " + std::to_string(kMinPrefix) + " or more.";
    const uint32_t hosts = prefix == 32 ? 0 : 0xFFFFFFFFu >> prefix;     // bits that vary
    const uint32_t base = ipNumber(addr) & ~hosts;
    if (prefix >= 31) out = {base, hosts + 1};
    else out = {base + 1, hosts - 1};
    return "";
}

/** @brief State of one scan, shared with its threads. The mutex guards everything below it. */
struct Scanner::Shared {
    Monitor::PingFn ping;                  ///< Performs one ping; not changed after the start.
    NameFn name;                           ///< Performs one name lookup; not changed after the start.
    Monitor::ConfirmFn confirm;            ///< Checks a silent address; not changed after the start.
    bool arp = true;                       ///< True to try ARP; not changed after the start.
    Subnet net;                            ///< Addresses to scan; not changed after the start.
    mutable std::mutex m;                  ///< Guards the members below.
    uint32_t next = 0;                     ///< Index of the next address to ping.
    bool stop = false;                     ///< Tells the workers to exit.
    ScanProgress progress;                 ///< Results so far.
};

/**
 * @brief Creates an idle scanner.
 *
 * @param[in] ping Function that performs one ping; must be thread-safe.
 * @param[in] name Function that finds the name of an address; must be thread-safe.
 * @param[in] confirm Function that checks an address that did not answer pings; must be thread-safe.
 */
Scanner::Scanner(Monitor::PingFn ping, NameFn name, Monitor::ConfirmFn confirm)
    : ping_(std::move(ping)), name_(std::move(name)), confirm_(std::move(confirm)) {}

/**
 * @brief Stops the scan and returns at once. Pings in flight finish in the background.
 */
Scanner::~Scanner() { stop(); }

/**
 * @brief Starts a scan, replacing the current one.
 *
 * @param[in] net Addresses to scan, from parseSubnet().
 * @param[in] arp True to try ARP on addresses that do not answer pings.
 */
void Scanner::start(const Subnet& net, bool arp) {
    stop();
    s_ = std::make_shared<Shared>();
    s_->ping = ping_;
    s_->name = name_;
    s_->confirm = confirm_;
    s_->arp = arp;
    s_->net = net;
    s_->progress.total = net.count;
    s_->progress.running = net.count > 0;
    const size_t threads = std::min<size_t>(kScanThreads, net.count);
    for (size_t i = 0; i < threads; ++i) std::thread(worker, s_).detach();
}

/**
 * @brief Stops the scan. Hosts found so far are kept.
 */
void Scanner::stop() {
    if (!s_) return;
    std::lock_guard<std::mutex> l(s_->m);
    s_->stop = true;
    s_->progress.running = false;
}

/**
 * @brief Copies the state of the scan.
 *
 * @return The current state.
 */
ScanProgress Scanner::progress() const {
    if (!s_) return {};
    std::lock_guard<std::mutex> l(s_->m);
    return s_->progress;
}

/**
 * @brief Thread body: takes addresses one by one until none are left or the scan is stopped.
 *
 * @param[in] s Shared state; owning a reference lets the thread outlive the Scanner.
 */
void Scanner::worker(std::shared_ptr<Shared> s) {
    std::unique_lock<std::mutex> l(s->m);
    while (!s->stop && s->next < s->net.count) {
        FoundHost h;
        h.ip = s->net.first + s->next++;
        const std::string address = ipText(h.ip);
        PingResult r;
        for (int i = 0; i < kScanAttempts && !s->stop && r.state != State::Online; ++i) {
            l.unlock();
            r = s->ping(address, kScanTimeoutMs);
            l.lock();
        }
        if (s->arp && !s->stop && (r.state == State::Offline || r.state == State::Unreachable)) {
            l.unlock();
            h.via = s->confirm(address, kScanTimeoutMs, true, 0);
            l.lock();
            if (!h.via.empty()) r.state = State::Online;
        }
        if (r.state == State::Online && !s->stop) {
            h.ms = r.ms;
            l.unlock();
            h.name = s->name(address);
            l.lock();
        }
        if (s->stop) break;
        ScanProgress& p = s->progress;
        if (r.state == State::Online) {
            auto at = std::lower_bound(p.found.begin(), p.found.end(), h.ip,
                                       [](const FoundHost& f, uint32_t ip) { return f.ip < ip; });
            p.found.insert(at, h);
        } else if (r.state == State::Error && p.error.empty()) {
            p.error = r.detail;
        }
        p.running = ++p.done < p.total;
    }
}

/**
 * @brief Describes a host found by a scan.
 *
 * @param[in] f Host.
 * @param[in] isNew True if it is not in the list yet.
 * @return Text such as "New" or "Already in list, no ping".
 */
std::string scanNote(const FoundHost& f, bool isNew) {
    return std::string(isNew ? "New" : "Already in list") + (f.via.empty() ? "" : ", no ping");
}

/**
 * @brief Describes the state of a scan for the user.
 *
 * @param[in] p State of the scan.
 * @param[in] fresh Number of hosts found that are not in the list yet.
 * @param[in] stopped True if the user stopped the scan.
 * @return One or two sentences.
 */
std::string scanSummary(const ScanProgress& p, size_t fresh, bool stopped) {
    const std::string done = std::to_string(p.done) + " of " + std::to_string(p.total) + " addresses. ";
    std::string s = p.running ? "Scanned " + done : stopped ? "Stopped after " + done : "Finished. ";
    if (p.found.empty() && !p.running) s += p.error.empty() ? "No hosts answered." : "No hosts answered. " + p.error;
    else s += std::to_string(p.found.size()) + " found, " + std::to_string(fresh) + " new.";
    return s;
}

/**
 * @brief Adds hosts found by a scan to the group named by pm::kScannedGroup, creating it if needed.
 *
 * Hosts whose address is already in the settings are skipped. A host without a name is named after its
 * address.
 *
 * @param[in,out] cfg Settings to add to.
 * @param[in] hosts Hosts to add.
 * @return Number of hosts added.
 */
int addScanned(Config& cfg, const std::vector<FoundHost>& hosts) {
    int added = 0;
    for (auto& f : hosts) {
        Host h;
        h.address = ipText(f.ip);
        if (std::any_of(cfg.hosts.begin(), cfg.hosts.end(), [&](const Host& x) { return x.address == h.address; })) continue;
        h.name = f.name.empty() ? h.address : f.name;
        h.group = kScannedGroup;
        h.interval = cfg.defaultInterval;
        cfg.addHost(h);
        ++added;
    }
    return added;
}

} // namespace pm
