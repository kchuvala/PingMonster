/**
 * @file src/core/config.h
 * @brief Hosts, groups, colors and options, and how they are stored in the settings file.
 */
#pragma once
#include "ini.h"
#include <array>
#include <string>
#include <vector>

namespace pm {

/** @brief State of a host. */
enum class State {
    Online,                                ///< Replied to the last ping.
    OnlineNoPing,                          ///< Ignored the last ping but answered another check.
    Offline,                               ///< No reply before the timeout.
    Unreachable,                           ///< The network reported no route to the host.
    Unresolved,                            ///< The hostname has no IPv4 address.
    Error,                                 ///< The ping could not be sent.
    Waiting,                               ///< Not checked yet.
    Pinging,                               ///< A ping is in progress. Shown in place of the last result.
    Paused,                                ///< Pinging is turned off.
    Count                                  ///< Number of states; not a state itself.
};
constexpr int kStateCount = int(State::Count);   ///< Number of states.

const char* stateName(State s);
const char* stateKey(State s);
const char* stateHelp(State s);

/** @brief An RGB color. */
struct Color {
    unsigned char r = 0;                   ///< Red, 0 to 255.
    unsigned char g = 0;                   ///< Green, 0 to 255.
    unsigned char b = 0;                   ///< Blue, 0 to 255.

    /**
     * @brief Compares two colors.
     *
     * @param[in] o Color to compare with.
     * @return True if they are equal.
     */
    bool operator==(const Color& o) const { return r == o.r && g == o.g && b == o.b; }
};
std::string colorHex(Color c);
bool parseColor(const std::string& in, Color& out);
Color textOn(Color c);
Color defaultColor(State s);

constexpr int kDefaultInterval = 360;      ///< Ping interval unless another is set, in seconds.
constexpr int kMinInterval = 1;            ///< Shortest ping interval, in seconds.
constexpr int kMaxInterval = 86400;        ///< Longest ping interval, in seconds.
constexpr int kMinTimeout = 100;           ///< Shortest reply timeout, in milliseconds.
constexpr int kMaxTimeout = 60000;         ///< Longest reply timeout, in milliseconds.
constexpr int kMinFontSize = 6;            ///< Smallest size of the host list font, in points.
constexpr int kMaxFontSize = 32;           ///< Largest size of the host list font, in points.
constexpr int kMinMisses = 1;              ///< Smallest value of Config::misses.
constexpr int kMaxMisses = 20;             ///< Largest value of Config::misses.

/** @brief A named group of hosts. */
struct Group {
    std::string name;                      ///< Name; unique ignoring case.
    bool enabled = true;                   ///< False while the group is paused.
    bool collapsed = false;                ///< True if folded in the main window.
    IniSection src;                        ///< Section it was read from, kept for its comments.
};

/** @brief A host to ping. */
struct Host {
    int id = 0;                            ///< Identifies the host while the program runs; never saved.
    std::string name;                      ///< Name shown to the user.
    std::string address;                   ///< Hostname or IPv4 address.
    std::string group;                     ///< Name of its group; empty if ungrouped.
    int interval = kDefaultInterval;       ///< Time between pings, in seconds.
    int tcpPort = 0;                       ///< TCP port to try when a ping fails; 0 for none.
    bool enabled = true;                   ///< False while the host is paused.
    bool pinned = false;                   ///< True to show it always, above the scrolling list.
    IniSection src;                        ///< Section it was read from, kept for its comments.
};

/** @brief All settings, as stored in PingMonster.ini. */
struct Config {
    int defaultInterval = kDefaultInterval; ///< Interval given to new hosts, in seconds.
    int timeoutMs = 2000;                  ///< Longest wait for a reply, in milliseconds.
    int misses = 2;                        ///< Failed pings in a row before a host changes state.
    bool arpCheck = true;                  ///< True to try ARP when a ping fails.
    bool log = false;                      ///< True to write a log of state changes and errors.
    bool logPings = false;                 ///< True to log every ping as well.
    std::string logFile;                   ///< Path of the log file, relative to the settings file; empty for the default.
    bool alwaysOnTop = false;              ///< True to keep the main window above others.
    bool ungroupedCollapsed = false;       ///< True if the "Ungrouped" heading is folded.
    std::string listFont;                  ///< Font family of the host list; empty for the system font.
    int listFontSize = 0;                  ///< Size of that font in points; 0 for the system size.
    bool listFontBold = false;             ///< True for a bold host list font.
    bool listFontItalic = false;           ///< True for an italic host list font.
    int winX = 0;                          ///< Left edge of the window; Windows only.
    int winY = 0;                          ///< Top edge of the window; Windows only.
    int winW = 760;                        ///< Window width, at 96 DPI.
    int winH = 560;                        ///< Window height, at 96 DPI.
    bool winPosValid = false;              ///< True if winX and winY have been set.
    bool winMaximized = false;             ///< True if the window is maximized.
    std::array<Color, kStateCount> colors; ///< Color of each state, indexed by State.
    std::vector<Group> groups;             ///< Groups in display order.
    std::vector<Host> hosts;               ///< Hosts, ordered by group.

    Config();
    static Config firstRun();
    static bool recognizes(const std::string& text);
    static Config parse(const std::string& text, std::vector<std::string>& warnings);
    std::string str(const char* eol = "\n") const;

    Group* findGroup(const std::string& n);
    const Group* findGroup(const std::string& name) const;
    Host* findHost(int id);
    const Host* findHost(int id) const;

    int addHost(Host h);
    void removeHost(int id);
    void renameGroup(const std::string& from, const std::string& to);
    void removeGroup(const std::string& nameIn);
    bool moveHost(int id, int dir);
    bool moveGroup(const std::string& name, int dir);
    void normalize();
    bool isCollapsed(const std::string& name) const;
    void setCollapsed(const std::string& name, bool collapsed);
    void collapseAll(bool collapsed);
    bool zoomFont(int steps, int systemSize);
    void keepIdsFrom(const Config& old);

private:
    IniSection preamble_;                  ///< Text before the first section.
    IniSection general_;                   ///< [General] as read.
    IniSection window_;                    ///< [Window] as read.
    IniSection colorsSec_;                 ///< [Colors] as read.
    std::vector<IniSection> other_;        ///< Sections that are not recognized.
};

int newHostId();

std::string checkAddress(const std::string& a);
bool isIPv4(const std::string& s);

} // namespace pm
