/**
 * @file src/cli/main_cli.cpp
 * @brief PingMonster for the console: program entry point and the list, check and scan commands.
 */
#include "tui.h"
#include "../core/version.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>

using namespace pm;

namespace {

constexpr int kOk = 0;                     ///< Exit code for success.
constexpr int kNotOnline = 1;              ///< Exit code if a host is not online or a scan found nothing.
constexpr int kFailed = 2;                 ///< Exit code for errors.

/**
 * @brief Prints an error message.
 *
 * @param[in] text Message.
 * @return kFailed, for use as the exit code.
 */
int fail(const std::string& text) {
    std::fprintf(stderr, "pingmonster-cli: %s\n", clean(text).c_str());
    return kFailed;
}

/** @brief One line of a printed table. */
struct Line {
    std::vector<std::string> cells;        ///< Text of each column.
    int state = -1;                        ///< State that colors the "State" column, or -1.
};

/**
 * @brief Prints a table with columns as wide as their longest text.
 *
 * @param[in] titles Column titles.
 * @param[in] lines Table contents.
 * @param[in] cfg Settings that supply the colors.
 * @param[in] style How to print.
 */
void printTable(const std::vector<std::string>& titles, const std::vector<Line>& lines, const Config& cfg, const Style& style) {
    std::vector<int> w;
    for (size_t c = 0; c < titles.size(); ++c) {
        int n = textWidth(titles[c]);
        for (auto& l : lines) n = std::max(n, textWidth(clean(l.cells[c], style.unicode)));
        w.push_back(n);
    }
    const auto print = [&](const std::vector<std::string>& cells, int state) {
        std::string s;
        for (size_t c = 0; c < cells.size(); ++c) {
            const std::string t = fit(cells[c], w[c], style);
            const std::string on = state >= 0 && titles[c] == "State" ? paint(cfg.colors[size_t(state)], style.color) : "";
            s += on + t + (on.empty() ? "" : kReset) + (c + 1 < cells.size() ? "  " : "");
        }
        while (!s.empty() && s.back() == ' ') s.pop_back();
        std::printf("%s\n", s.c_str());
    };
    print(titles, -1);
    for (auto& l : lines) print(l.cells, l.state);
}

/**
 * @brief Formats a number for JSON.
 *
 * @param[in] ms Time in milliseconds; negative if there is none.
 * @return The number, or "null".
 */
std::string jsonMs(double ms) {
    char b[32];
    std::snprintf(b, sizeof b, "%lld.%03d", (long long)ms, int(ms * 1000) % 1000);     // not affected by the locale
    return ms < 0 ? "null" : b;
}

/**
 * @brief Formats a response for a table.
 *
 * @param[in] ms Time in milliseconds; negative if there is none.
 * @param[in] via What the host answered instead of a ping; may be empty.
 * @return Text such as "12 ms" or "ARP".
 */
std::string response(double ms, const std::string& via) {
    if (!via.empty() || ms < 0) return via;
    return ms < 1 ? "<1 ms" : std::to_string((long long)(ms + 0.5)) + " ms";
}

/**
 * @brief Prints JSON objects as a list named "hosts", followed by other values.
 *
 * @param[in] items The objects.
 * @param[in] rest More members, starting with a comma; may be empty.
 */
void printJson(const std::vector<std::string>& items, const std::string& rest) {
    std::printf("{\"hosts\": [");
    for (size_t i = 0; i < items.size(); ++i) std::printf("%s\n  %s", i ? "," : "", items[i].c_str());
    std::printf("%s]%s}\n", items.empty() ? "" : "\n", rest.c_str());
}

/**
 * @brief Keeps only the hosts that match the names on the command line.
 *
 * @param[in,out] cfg Settings to reduce.
 * @param[in] names Names or addresses of hosts, or names of groups; empty to keep all.
 * @return An empty string on success, otherwise an error message.
 */
std::string selectHosts(Config& cfg, const std::vector<std::string>& names) {
    if (names.empty()) return "";
    std::vector<bool> keep(cfg.hosts.size());
    for (auto& n : names) {
        bool any = cfg.findGroup(n) != nullptr;
        for (size_t i = 0; i < cfg.hosts.size(); ++i) {
            const Host& h = cfg.hosts[i];
            if (iequals(h.name, n) || iequals(h.address, n) || (!n.empty() && iequals(h.group, n))) keep[i] = any = true;
        }
        if (!any) return "No host or group is named \"" + n + "\".";
    }
    std::vector<Host> kept;
    for (size_t i = 0; i < keep.size(); ++i) if (keep[i]) kept.push_back(cfg.hosts[i]);
    cfg.hosts = kept;
    return "";
}

/**
 * @brief Waits until every host has a result or is paused.
 *
 * @param[in] app Application whose hosts are being pinged.
 */
void waitForResults(const App& app) {
    while (true) {
        const auto all = app.monitor.snapshot();
        if (std::none_of(all.begin(), all.end(), [](const auto& s) { return s.second.state == State::Waiting; })) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

/**
 * @brief Carries out the "list" command.
 *
 * @param[in] app Application with the selected hosts.
 * @param[in] o Command line options.
 * @param[in] style How to print.
 * @return Exit code.
 */
int runList(const App& app, const Options& o, const Style& style) {
    std::vector<Line> lines;
    std::vector<std::string> items;
    for (auto& h : app.cfg.hosts) {
        const Group* g = app.cfg.findGroup(h.group);
        const bool on = h.enabled && (h.group.empty() || !g || g->enabled);
        lines.push_back({{h.name, h.group, h.address, std::to_string(h.interval) + " s", h.pinned ? "yes" : "", on ? "" : "yes"}});
        items.push_back("{\"name\": " + jsonText(h.name) + ", \"address\": " + jsonText(h.address) + ", \"group\": " + jsonText(h.group) +
                        ", \"interval\": " + std::to_string(h.interval) + ", \"tcp_port\": " + std::to_string(h.tcpPort) +
                        ", \"always_visible\": " + (h.pinned ? "true" : "false") + ", \"paused\": " + (on ? "false" : "true") + "}");
    }
    if (o.json) printJson(items, "");
    else if (lines.empty()) std::printf("No hosts.\n");
    else printTable({"Host", "Group", "Address", "Interval", "Always shown", "Paused"}, lines, app.cfg, style);
    return kOk;
}

/**
 * @brief Carries out the "check" command.
 *
 * @param[in,out] app Application with the selected hosts; pinging starts here.
 * @param[in] o Command line options.
 * @param[in] style How to print.
 * @return Exit code.
 */
int runCheck(App& app, const Options& o, const Style& style) {
    app.pauseAll = false;
    app.apply();
    waitForResults(app);
    auto all = app.monitor.snapshot();
    std::vector<Line> lines;
    std::vector<std::string> items;
    int online = 0, paused = 0;
    for (auto& h : app.cfg.hosts) {
        const HostStatus& s = all[h.id];
        const bool up = s.state == State::Online || s.state == State::OnlineNoPing;
        online += up;
        paused += s.state == State::Paused;
        lines.push_back({{h.name, h.group, stateName(s.state), response(s.ms, s.via), h.address + (s.ip.empty() || s.ip == h.address ? "" : " (" + s.ip + ")")}, int(s.state)});
        items.push_back("{\"name\": " + jsonText(h.name) + ", \"address\": " + jsonText(h.address) + ", \"group\": " + jsonText(h.group) +
                        ", \"state\": " + jsonText(stateKey(s.state)) + ", \"online\": " + (up ? "true" : "false") +
                        ", \"response_ms\": " + jsonMs(s.ms) + ", \"answered\": " + (s.via.empty() ? up ? "\"ping\"" : "null" : jsonText(s.via)) +
                        ", \"ip\": " + (s.ip.empty() ? "null" : jsonText(s.ip)) + ", \"detail\": " + jsonText(s.detail) + "}");
    }
    const int total = int(lines.size());
    if (o.json) printJson(items, ", \"total\": " + std::to_string(total) + ", \"online\": " + std::to_string(online) + ", \"paused\": " + std::to_string(paused));
    else if (lines.empty()) std::printf("No hosts.\n");
    else {
        printTable({"Host", "Group", "State", "Response", "Address"}, lines, app.cfg, style);
        std::printf("\n%d of %d online%s\n", online, total, paused ? (", " + std::to_string(paused) + " paused").c_str() : "");
    }
    return online + paused == total ? kOk : kNotOnline;
}

/**
 * @brief Carries out the "scan" command.
 *
 * @param[in,out] app Application; its settings file is open unless there is none.
 * @param[in] o Command line options.
 * @param[in] net Addresses to scan.
 * @param[in] style How to print.
 * @return Exit code.
 */
int runScan(App& app, const Options& o, const Subnet& net, const Style& style) {
    Scanner scanner;
    scanner.start(net, o.arp && app.cfg.arpCheck);
    const bool show = isTerminal(Stream::Err);
    ScanProgress p;
    while ((p = scanner.progress()).running) {
        if (show) std::fprintf(stderr, "\rScanned %u of %u addresses, %u found ", unsigned(p.done), unsigned(p.total), unsigned(p.found.size()));
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if (show) std::fprintf(stderr, "\r%60s\r", "");
    waitForResults(app);                   // finds the addresses of hosts that are listed by name
    const size_t fresh = app.newFirst(p.found);
    int added = 0;
    if (o.add && fresh) {
        Config c = app.cfg;
        added = addScanned(c, std::vector<FoundHost>(p.found.begin(), p.found.begin() + std::ptrdiff_t(fresh)));
        const std::string err = app.commit(c);
        if (!err.empty()) return fail(err);
    }
    std::vector<Line> lines;
    std::vector<std::string> items;
    for (size_t i = 0; i < p.found.size(); ++i) {
        const FoundHost& f = p.found[i];
        lines.push_back({{ipText(f.ip), f.name, response(f.ms, f.via), i < fresh ? "new" : "already in list"}});
        items.push_back("{\"address\": " + jsonText(ipText(f.ip)) + ", \"name\": " + jsonText(f.name) + ", \"response_ms\": " + jsonMs(f.ms) +
                        ", \"answered\": " + (f.via.empty() ? "\"ping\"" : jsonText(f.via)) + ", \"new\": " + (i < fresh ? "true" : "false") + "}");
    }
    if (o.json) printJson(items, ", \"scanned\": " + std::to_string(p.total) + ", \"added\": " + std::to_string(added));
    else {
        if (!lines.empty()) { printTable({"Address", "Name", "Response", "Status"}, lines, app.cfg, style); std::printf("\n"); }
        std::printf("%s%s\n", clean(scanSummary(p, fresh, false)).c_str(), added ? (" Added " + std::to_string(added) + " to the group \"" + kScannedGroup + "\".").c_str() : "");
    }
    if (p.found.empty() && !p.error.empty()) return kFailed;
    return p.found.empty() ? kNotOnline : kOk;
}

} // namespace

/**
 * @brief Starts the console program.
 *
 * @param[in] argc Number of arguments.
 * @param[in] argv Arguments; see kCliUsage.
 * @return Exit code; see kCliUsage.
 */
int main(int argc, char** argv) {
    const Options o = parseOptions(programArguments(argc, argv));
    if (!o.error.empty()) { fail(o.error); std::fprintf(stderr, "Use --help for help.\n"); return kFailed; }
    if (o.help) { std::fputs(kCliUsage, stdout); return kOk; }
    if (o.version) { std::printf("PingMonster %s\n", kVersion); return kOk; }
    Style style = terminalStyle();
    if (!o.color) style.color = ColorMode::None;
    const bool live = o.command == Command::Live, scan = o.command == Command::Scan;
    if (live && !canRunLive()) return fail("The text interface needs a terminal. Use \"list\" or \"check\" to print to a file or another program.");
    if (!live && !isTerminal(Stream::Out)) { style.color = ColorMode::None; style.unicode = true; }
    Subnet net;
    if (scan) { const std::string why = parseSubnet(o.subnet, net); if (!why.empty()) return fail(why); }

    pingInit();
    const std::filesystem::path file = o.file.empty() ? App::defaultPath(programFolder()) : o.file;
    std::error_code ec;
    const bool exists = std::filesystem::exists(file, ec);
    if (!exists && !live && !(scan && (o.add || o.file.empty())))
        return fail("There is no settings file at " + file.u8string() + ".");
    App app;
    app.keepsLog = live;
    app.pauseAll = !live && !scan;         // "list" and "check" select hosts before any are pinged
    std::vector<std::string> warnings;
    if (exists || live || o.add) warnings = app.open(file);
    if (live) return runTui(app, warnings, style);
    for (auto& w : warnings) std::fprintf(stderr, "pingmonster-cli: %s\n", clean(w).c_str());
    if (!app.readable()) return kFailed;
    if (scan) return runScan(app, o, net, style);
    const std::string why = selectHosts(app.cfg, o.names);
    if (!why.empty()) return fail(why);
    return o.command == Command::List ? runList(app, o, style) : runCheck(app, o, style);
}
