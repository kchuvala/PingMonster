/**
 * @file core/monitor.cpp
 * @brief Implementation of the background pinger.
 *
 * A small pool of threads shares one list. Each idle thread waits for whichever host is due next.
 */
#include "monitor.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace pm {

using Clock = std::chrono::steady_clock;   ///< Clock for scheduling; not affected by time changes.
using std::chrono::seconds;
using std::chrono::milliseconds;

/** @brief Scheduling data of one host. */
struct Item {
    int id = 0;                            ///< Host id.
    std::string address;                   ///< Hostname or IPv4 address.
    int interval = 30;                     ///< Time between pings, in seconds.
    bool paused = false;                   ///< True if the host must not be pinged.
    bool busy = false;                     ///< True while a ping is in flight.
    int misses = 0;                        ///< Failed pings in a row.
    uint64_t epoch = 0;                    ///< Changes on edit or pause; results for an older value are dropped.
    Clock::time_point due;                 ///< Time of the next ping.
    Clock::time_point started;             ///< Time the last ping was sent.
    HostStatus st;                         ///< Status shown to the user.
};

/** @brief State shared by the monitor and its threads. Everything except Shared::ping is guarded by the mutex. */
struct Monitor::Shared {
    mutable std::mutex m;                  ///< Guards the other members.
    std::condition_variable cv;            ///< Wakes workers when the schedule changes.
    std::vector<Item> items;               ///< One entry per host.
    PingFn ping;                           ///< Performs a ping; set once, before any thread starts.
    int timeoutMs = 2000;                  ///< Longest wait for a reply, in milliseconds.
    int maxMisses = 2;                     ///< Failed pings in a row before a state change.
    bool stop = false;                     ///< Tells the workers to exit.
    size_t threads = 0;                    ///< Number of threads started.
    uint64_t version = 1;                  ///< See Monitor::version().
    uint64_t epoch = 0;                    ///< Last value given to Item::epoch.
};

/**
 * @brief Creates an idle monitor.
 *
 * Threads are started by update().
 *
 * @param[in] fn Function that performs one ping. It runs on worker threads, so it must be
 *     thread-safe.
 */
Monitor::Monitor(PingFn fn) : s_(std::make_shared<Shared>()) { s_->ping = std::move(fn); }

/**
 * @brief Tells the workers to stop and returns at once.
 *
 * Pings in flight finish in the background and their results are dropped.
 */
Monitor::~Monitor() {
    std::lock_guard<std::mutex> l(s_->m);
    s_->stop = true;
    s_->cv.notify_all();
}

/**
 * @brief Applies new settings.
 *
 * Hosts whose id and address are unchanged keep their status. New, edited and resumed hosts are
 * pinged right away, slightly staggered. Threads are added as needed, up to 32.
 *
 * @param[in] cfg Current settings; the needed parts are copied.
 * @param[in] pauseAll True to pause every host.
 */
void Monitor::update(const Config& cfg, bool pauseAll) {
    std::lock_guard<std::mutex> l(s_->m);
    const auto now = Clock::now();
    std::vector<Item> next;
    int fresh = 0;
    for (auto& h : cfg.hosts) {
        const Group* g = h.group.empty() ? nullptr : cfg.findGroup(h.group);
        const bool groupOff = g && !g->enabled;
        const bool paused = pauseAll || groupOff || !h.enabled;
        auto old = std::find_if(s_->items.begin(), s_->items.end(), [&](const Item& i) { return i.id == h.id; });
        const bool known = old != s_->items.end();
        const bool keep = known && old->address == h.address;
        Item it;
        if (keep) it = *old;
        it.id = h.id;
        it.address = h.address;
        it.interval = h.interval;
        if (!keep || it.paused != paused) {
            it.epoch = ++s_->epoch;
            it.busy = false;
            it.misses = 0;
            it.st.pinging = false;
            it.st.state = paused ? State::Paused : State::Waiting;
            it.st.ms = -1;
            it.due = now + milliseconds(15 * fresh++);   // avoid one big burst
        } else {
            it.due = std::min(it.due, now + seconds(h.interval));
        }
        it.paused = paused;
        if (paused) it.st.detail = !h.enabled ? "This host is paused" : groupOff ? "The group is paused" : "All pinging is paused";
        else if (it.st.state == State::Waiting) it.st.detail.clear();
        next.push_back(std::move(it));
    }
    s_->items = std::move(next);
    s_->timeoutMs = cfg.timeoutMs;
    s_->maxMisses = cfg.misses;
    ++s_->version;
    const size_t want = std::min<size_t>(32, s_->items.size());
    for (; s_->threads < want; ++s_->threads) std::thread(worker, s_).detach();
    s_->cv.notify_all();
}

/**
 * @brief Makes hosts due immediately.
 *
 * Paused hosts are not pinged.
 *
 * @param[in] id Host id, or -1 for every host.
 */
void Monitor::pingNow(int id) {
    std::lock_guard<std::mutex> l(s_->m);
    for (auto& i : s_->items) if (id < 0 || i.id == id) i.due = Clock::now();
    s_->cv.notify_all();
}

/**
 * @brief Gets a counter that changes whenever any status changes, so callers can poll cheaply.
 *
 * @return The counter value.
 */
uint64_t Monitor::version() const {
    std::lock_guard<std::mutex> l(s_->m);
    // Most pings finish too fast to be seen, so "pinging" ends here rather than with the reply.
    const auto limit = Clock::now() - milliseconds(kPingingMs);
    for (auto& i : s_->items)
        if (i.st.pinging && !i.busy && i.started <= limit) { i.st.pinging = false; ++s_->version; }
    return s_->version;
}

/**
 * @brief Copies the current status of every host.
 *
 * @return Statuses by host id.
 */
std::map<int, HostStatus> Monitor::snapshot() const {
    std::lock_guard<std::mutex> l(s_->m);
    std::map<int, HostStatus> out;
    for (auto& i : s_->items) out[i.id] = i.st;
    return out;
}

/**
 * @brief Thread body: repeatedly takes the host that is due first and pings it.
 *
 * The lock is released while a ping is in flight. A result is dropped if the host was removed,
 * edited or paused in the meantime. A failed ping below the miss limit leaves the state alone and
 * schedules a retry within one second.
 *
 * @param[in] s Shared state; owning a reference lets the thread outlive the Monitor.
 */
void Monitor::worker(std::shared_ptr<Shared> s) {
    std::unique_lock<std::mutex> l(s->m);
    while (!s->stop) {
        Item* next = nullptr;
        for (auto& i : s->items)
            if (!i.paused && !i.busy && (!next || i.due < next->due)) next = &i;
        if (!next) { s->cv.wait(l); continue; }
        const auto start = Clock::now();
        if (next->due > start) { const auto due = next->due; s->cv.wait_until(l, due); continue; }

        next->busy = true;
        next->started = start;
        next->st.pinging = true;
        ++s->version;
        next->due = start + seconds(next->interval);
        const uint64_t epoch = next->epoch;
        const std::string address = next->address;
        const int timeout = s->timeoutMs;
        l.unlock();
        PingResult r = s->ping(address, timeout);
        l.lock();
        if (s->stop) break;

        auto it = std::find_if(s->items.begin(), s->items.end(), [&](const Item& i) { return i.epoch == epoch; });
        if (it == s->items.end()) continue;          // removed, edited or paused meanwhile
        it->busy = false;
        s->cv.notify_one();                          // this host needs a waiter for its next turn
        if (!r.ip.empty()) it->st.ip = r.ip;
        if (r.state == State::Online) {
            it->misses = 0;
            it->st.lastSeen = std::time(nullptr);
        } else if (r.state != State::Error && ++it->misses < s->maxMisses) {
            // Might be one lost packet: keep the current state and look again soon.
            it->due = std::min(it->due, Clock::now() + seconds(1));
            continue;
        }
        it->st.state = r.state;
        it->st.ms = r.ms;
        it->st.detail = r.detail;
        ++s->version;
    }
}

} // namespace pm
