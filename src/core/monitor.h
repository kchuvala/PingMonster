/**
 * @file src/core/monitor.h
 * @brief Background pinger that checks each host at its own interval.
 */
#pragma once
#include "config.h"
#include "log.h"
#include "ping.h"
#include <cstdint>
#include <ctime>
#include <functional>
#include <map>
#include <memory>

namespace pm {

constexpr int kPingingMs = 500;            ///< Shortest time that a ping is reported as in progress, in milliseconds.

/** @brief Live status of a host. */
struct HostStatus {
    State state = State::Waiting;          ///< Current state.
    double ms = -1;                        ///< Last round-trip time in milliseconds, or -1.
    std::string ip;                        ///< Address the host was last pinged at.
    std::string via;                       ///< What it answered when State::OnlineNoPing, such as "ARP".
    std::string detail;                    ///< Extra explanation of the state; may be empty.
    bool pinging = false;                  ///< True while a ping is in progress, for at least kPingingMs.
    std::time_t lastSeen = 0;              ///< Time of the last reply in this session; 0 if none.
};

/** @brief Pings hosts on background threads. All public functions may be called from any thread. */
class Monitor {
public:
    /** @brief Performs one ping of an address with a timeout in milliseconds. */
    using PingFn = std::function<PingResult(const std::string&, int)>;
    /** @brief Checks a host that did not answer a ping; see confirmOnline(). */
    using ConfirmFn = std::function<std::string(const std::string&, int, bool, int)>;
    explicit Monitor(PingFn fn = pingAddress, ConfirmFn confirm = confirmOnline);
    ~Monitor();

    void logTo(std::shared_ptr<Log> log);
    void update(const Config& cfg, bool pauseAll);
    void pingNow(int id = -1);
    uint64_t version() const;
    std::map<int, HostStatus> snapshot() const;

private:
    struct Shared;
    static void worker(std::shared_ptr<Shared> s);
    std::shared_ptr<Shared> s_;            ///< State shared with the worker threads.
};

} // namespace pm
