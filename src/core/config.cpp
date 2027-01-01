/**
 * @file src/core/config.cpp
 * @brief Implementation of the settings model and address checks.
 */
#include "config.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>

namespace pm {

namespace {
/** @brief Fixed properties of a state. */
struct StateInfo {
    const char* name;                      ///< Name shown to the user.
    const char* key;                       ///< Key in the [Colors] section.
    const char* help;                      ///< One-line explanation.
    Color color;                           ///< Default color.
};

/** @brief Properties of each state, indexed by State. */
const StateInfo kStates[kStateCount] = {
    {"Online",         "online",      "Replied to the last ping",                  {0x2E, 0x8B, 0x57}},
    {"Online (no ping)", "online_no_ping", "Ignores pings, but answered ARP or TCP", {0x8B, 0xC3, 0x4A}},
    {"Offline",        "offline",     "No reply before the timeout",               {0xC6, 0x28, 0x28}},
    {"Unreachable",    "unreachable", "The network reported no route to the host", {0xE6, 0x7E, 0x22}},
    {"Name not found", "unresolved",  "The hostname has no IPv4 address",          {0x8E, 0x44, 0xAD}},
    {"Error",          "error",       "The ping could not be sent",                {0x5D, 0x40, 0x37}},
    {"Waiting",        "waiting",     "Not checked yet",                           {0x5B, 0x8D, 0xB8}},
    {"Pinging...",     "pinging",     "A ping is in progress",                     {0x00, 0xFF, 0xFF}},
    {"Paused",         "paused",      "Pinging is turned off",                     {0x9E, 0x9E, 0x9E}},
};

/**
 * @brief Parses yes/no, true/false, on/off or 1/0, ignoring case.
 *
 * @param[in] s Text to parse.
 * @param[out] out Result; unchanged on failure.
 * @return True if @p s was recognized.
 */
bool parseBool(const std::string& s, bool& out) {
    std::string v = lower(trim(s));
    if (v == "1" || v == "yes" || v == "true" || v == "on") { out = true; return true; }
    if (v == "0" || v == "no" || v == "false" || v == "off") { out = false; return true; }
    return false;
}

/** @brief Reads typed values from a section and reports invalid ones. */
struct Reader {
    const IniSection& s;                   ///< Section to read.
    std::vector<std::string>& warn;        ///< Receives warnings.

    /**
     * @brief Records a warning about an invalid value.
     *
     * @param[in] key Key name.
     * @param[in] v The rejected value.
     */
    void bad(const char* key, const std::string& v) {
        warn.push_back("[" + s.name + "] " + key + " = " + v + " is not valid; using the default.");
    }

    /**
     * @brief Reads a yes/no value.
     *
     * @param[in] key Key name.
     * @param[in,out] out Receives the value; keeps its default if the key is absent or invalid.
     */
    void get(const char* key, bool& out) {
        if (auto* v = s.find(key)) if (!parseBool(*v, out)) bad(key, *v);
    }

    /**
     * @brief Reads a whole number and checks its range.
     *
     * @param[in] key Key name.
     * @param[in,out] out Receives the value; keeps its default if the key is absent or invalid.
     * @param[in] lo Smallest valid value.
     * @param[in] hi Largest valid value.
     */
    void get(const char* key, int& out, int lo, int hi) {
        auto* v = s.find(key);
        if (!v) return;
        char* end = nullptr;
        errno = 0;
        long n = std::strtol(v->c_str(), &end, 10);
        if (v->empty() || *end || errno || n < lo || n > hi) bad(key, *v);
        else out = int(n);
    }

    /**
     * @brief Reads a text value.
     *
     * @param[in] key Key name.
     * @param[in,out] out Receives the value; keeps its default if the key is absent.
     */
    void get(const char* key, std::string& out) { if (auto* v = s.find(key)) out = *v; }
};

/**
 * @brief Formats a flag for the settings file.
 *
 * @param[in] b Flag.
 * @return "yes" or "no".
 */
const char* yn(bool b) { return b ? "yes" : "no"; }

/**
 * @brief Tests for a section name such as "Host", "Host 3" or "Host.x".
 *
 * @param[in] name Section name.
 * @param[in] word Expected first word, in lower case.
 * @return True if @p name is that word, alone or followed by a space, dot or digit.
 */
bool isNumbered(const std::string& name, const char* word) {
    std::string n = lower(name), w = word;
    return n.compare(0, w.size(), w) == 0 &&
           (n.size() == w.size() || n[w.size()] == ' ' || n[w.size()] == '.' ||
            (n[w.size()] >= '0' && n[w.size()] <= '9'));
}
} // namespace

/**
 * @brief Gets the name of a state as shown to the user.
 *
 * @param[in] s State.
 * @return Static string.
 */
const char* stateName(State s) { return kStates[int(s)].name; }

/**
 * @brief Gets the key for a state in the [Colors] section.
 *
 * @param[in] s State.
 * @return Static string.
 */
const char* stateKey(State s) { return kStates[int(s)].key; }

/**
 * @brief Gets a one-line explanation of a state.
 *
 * @param[in] s State.
 * @return Static string.
 */
const char* stateHelp(State s) { return kStates[int(s)].help; }

/**
 * @brief Gets the built-in color of a state.
 *
 * @param[in] s State.
 * @return The default color.
 */
Color defaultColor(State s) { return kStates[int(s)].color; }

/**
 * @brief Formats a color as \#RRGGBB.
 *
 * @param[in] c Color.
 * @return The formatted text.
 */
std::string colorHex(Color c) {
    char b[8];
    std::snprintf(b, sizeof b, "#%02X%02X%02X", c.r, c.g, c.b);
    return b;
}

/**
 * @brief Parses a color written as \#RRGGBB or RRGGBB.
 *
 * @param[in] in Text to parse.
 * @param[out] out Result; unchanged on failure.
 * @return True if @p in is a valid color.
 */
bool parseColor(const std::string& in, Color& out) {
    std::string s = trim(in);
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.size() != 6 || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
    unsigned long v = std::strtoul(s.c_str(), nullptr, 16);
    out = {(unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v};
    return true;
}

/**
 * @brief Chooses black or white text for a background, whichever reads better.
 *
 * @param[in] c Background color.
 * @return Black or white.
 */
Color textOn(Color c) {
    // Perceived brightness; the threshold favors white on mid-tones.
    double y = 0.299 * c.r + 0.587 * c.g + 0.114 * c.b;
    return y > 150 ? Color{0, 0, 0} : Color{255, 255, 255};
}

/**
 * @brief Creates a host id that is unique while the program runs.
 *
 * Call only from the UI thread.
 *
 * @return The new id, starting at 1.
 */
int newHostId() { static int next = 1; return next++; }

/**
 * @brief Creates default settings with no hosts or groups.
 */
Config::Config() {
    for (int i = 0; i < kStateCount; ++i) colors[i] = defaultColor(State(i));
}

/**
 * @brief Creates the settings for a first run, with three example groups.
 *
 * @return The new settings.
 */
Config Config::firstRun() {
    Config c;
    for (const char* n : {"TV Boxes", "Phones", "IoT Devices"}) {
        Group g; g.name = n; c.groups.push_back(g);
    }
    return c;
}

/**
 * @brief Tests whether text looks like a PingMonster settings file.
 *
 * Used to avoid opening, and later overwriting, a file that belongs to something else.
 *
 * @param[in] text Complete file contents.
 * @return True if it has a known section, or holds nothing but blank lines and comments.
 */
bool Config::recognizes(const std::string& text) {
    bool blank = true;
    for (auto& s : IniDoc::parse(text).sections) {
        if (iequals(s.name, "General") || iequals(s.name, "Window") || iequals(s.name, "Colors") ||
            isNumbered(s.name, "group") || isNumbered(s.name, "host")) return true;
        if (!s.name.empty()) blank = false;
        for (auto& e : s.entries)
            if (e.isKey || (!e.raw.empty() && e.raw[0] != ';' && e.raw[0] != '#')) blank = false;
    }
    return blank;
}

/**
 * @brief Reads settings from INI text.
 *
 * Invalid values are replaced by defaults and reported. Sections that are not recognized are kept
 * so that str() can write them back.
 *
 * @param[in] text Complete file contents.
 * @param[in,out] warnings One message is appended for each problem found.
 * @return The settings, already normalized.
 */
Config Config::parse(const std::string& text, std::vector<std::string>& warnings) {
    Config c;
    IniDoc doc = IniDoc::parse(text);
    for (auto& s : doc.sections) {
        if (iequals(s.name, "General")) {
            Reader r{s, warnings};
            r.get("default_interval", c.defaultInterval, kMinInterval, kMaxInterval);
            r.get("timeout_ms", c.timeoutMs, kMinTimeout, kMaxTimeout);
            r.get("misses_before_offline", c.misses, kMinMisses, kMaxMisses);
            r.get("arp_check", c.arpCheck);
            r.get("log", c.log);
            r.get("log_pings", c.logPings);
            r.get("log_file", c.logFile);
            r.get("always_on_top", c.alwaysOnTop);
            r.get("ungrouped_collapsed", c.ungroupedCollapsed);
            r.get("list_font", c.listFont);
            r.get("list_font_size", c.listFontSize, 0, kMaxFontSize);
            if (c.listFontSize) c.listFontSize = std::max(c.listFontSize, kMinFontSize);
            r.get("list_font_bold", c.listFontBold);
            r.get("list_font_italic", c.listFontItalic);
        }
    }
    for (auto& s : doc.sections) {
        Reader r{s, warnings};
        if (s.name.empty()) c.preamble_ = s;
        else if (iequals(s.name, "General")) c.general_ = s;
        else if (iequals(s.name, "Window")) {
            c.window_ = s;
            r.get("width", c.winW, 100, 20000);
            r.get("height", c.winH, 100, 20000);
            r.get("maximized", c.winMaximized);
            c.winPosValid = s.find("x") && s.find("y");
            r.get("x", c.winX, -30000, 30000);
            r.get("y", c.winY, -30000, 30000);
        } else if (iequals(s.name, "Colors")) {
            c.colorsSec_ = s;
            for (int i = 0; i < kStateCount; ++i)
                if (auto* v = s.find(kStates[i].key))
                    if (!parseColor(*v, c.colors[i])) r.bad(kStates[i].key, *v);
        } else if (isNumbered(s.name, "group")) {
            Group g;
            g.src = s;
            r.get("name", g.name);
            r.get("enabled", g.enabled);
            r.get("collapsed", g.collapsed);
            if (g.name.empty()) warnings.push_back("[" + s.name + "] has no name; ignored.");
            else if (c.findGroup(g.name)) warnings.push_back("[" + s.name + "] repeats the group \"" + g.name + "\"; ignored.");
            else c.groups.push_back(g);
        } else if (isNumbered(s.name, "host")) {
            Host h;
            h.id = newHostId();
            h.src = s;
            h.interval = c.defaultInterval;
            r.get("name", h.name);
            r.get("address", h.address);
            r.get("group", h.group);
            r.get("interval", h.interval, kMinInterval, kMaxInterval);
            r.get("tcp_port", h.tcpPort, 0, 65535);
            r.get("enabled", h.enabled);
            r.get("always_visible", h.pinned);
            std::string why = checkAddress(h.address);
            if (h.name.empty()) h.name = h.address;
            if (h.address.empty()) { warnings.push_back("[" + s.name + "] has no address; ignored."); continue; }
            if (!why.empty()) warnings.push_back("[" + s.name + "] " + h.address + ": " + why);
            c.hosts.push_back(h);
        } else c.other_.push_back(s);
    }
    c.normalize();
    return c;
}

/**
 * @brief Writes the settings as INI text, keeping the user's comments and unknown keys.
 *
 * Group and host sections are renumbered in their current order.
 *
 * @param[in] eol Line ending to use.
 * @return The complete file contents.
 */
std::string Config::str(const char* eol) const {
    IniDoc d;
    IniSection p = preamble_;
    if (p.entries.empty())
        for (const char* t : {"; PingMonster settings. You can edit this file by hand, even while",
                              "; PingMonster is running. Your own comments are kept."}) {
            IniEntry e; e.raw = t; p.entries.push_back(e);
        }
    d.sections.push_back(p);

    IniSection g = general_;
    if (g.name.empty()) g.name = "General";
    g.set("default_interval", std::to_string(defaultInterval));
    g.set("timeout_ms", std::to_string(timeoutMs));
    g.set("misses_before_offline", std::to_string(misses));
    g.set("arp_check", yn(arpCheck));
    g.set("log", yn(log));
    g.set("log_pings", yn(logPings));
    g.set("log_file", logFile);
    g.set("always_on_top", yn(alwaysOnTop));
    g.set("ungrouped_collapsed", yn(ungroupedCollapsed));
    g.set("list_font", listFont);
    g.set("list_font_size", std::to_string(listFontSize));
    g.set("list_font_bold", yn(listFontBold));
    g.set("list_font_italic", yn(listFontItalic));
    d.sections.push_back(g);

    IniSection w = window_;
    if (w.name.empty()) w.name = "Window";
    w.set("width", std::to_string(winW));
    w.set("height", std::to_string(winH));
    w.set("maximized", yn(winMaximized));
    if (winPosValid) { w.set("x", std::to_string(winX)); w.set("y", std::to_string(winY)); }
    d.sections.push_back(w);

    IniSection col = colorsSec_;
    if (col.name.empty()) col.name = "Colors";
    for (int i = 0; i < kStateCount; ++i) col.set(kStates[i].key, colorHex(colors[i]));
    d.sections.push_back(col);

    int n = 0;
    for (auto& gr : groups) {
        IniSection s = gr.src;
        s.name = "Group " + std::to_string(++n);
        s.set("name", gr.name);
        s.set("enabled", yn(gr.enabled));
        s.set("collapsed", yn(gr.collapsed));
        d.sections.push_back(s);
    }
    n = 0;
    for (auto& h : hosts) {
        IniSection s = h.src;
        s.name = "Host " + std::to_string(++n);
        s.set("name", h.name);
        s.set("address", h.address);
        s.set("group", h.group);
        s.set("interval", std::to_string(h.interval));
        s.set("tcp_port", std::to_string(h.tcpPort));
        s.set("enabled", yn(h.enabled));
        s.set("always_visible", yn(h.pinned));
        d.sections.push_back(s);
    }
    for (auto& s : other_) d.sections.push_back(s);
    return d.str(eol);
}

/**
 * @brief Finds a group by name, ignoring case.
 *
 * @param[in] name Group name.
 * @return The group, or nullptr. Valid until the group list changes.
 */
const Group* Config::findGroup(const std::string& name) const {
    for (auto& g : groups) if (iequals(g.name, name)) return &g;
    return nullptr;
}

/**
 * @brief Finds a group by name for modification, ignoring case.
 *
 * @param[in] n Group name.
 * @return The group, or nullptr. Valid until the group list changes.
 */
Group* Config::findGroup(const std::string& n) {
    return const_cast<Group*>(static_cast<const Config*>(this)->findGroup(n));
}

/**
 * @brief Finds a host by id.
 *
 * @param[in] id Host id.
 * @return The host, or nullptr. Valid until the host list changes.
 */
const Host* Config::findHost(int id) const {
    for (auto& h : hosts) if (h.id == id) return &h;
    return nullptr;
}

/**
 * @brief Finds a host by id for modification.
 *
 * @param[in] id Host id.
 * @return The host, or nullptr. Valid until the host list changes.
 */
Host* Config::findHost(int id) {
    return const_cast<Host*>(static_cast<const Config*>(this)->findHost(id));
}

/**
 * @brief Adds a host, giving it a new id and creating its group if needed.
 *
 * @param[in] h Host to add; its id is ignored.
 * @return The new id.
 */
int Config::addHost(Host h) {
    h.id = newHostId();
    hosts.push_back(h);
    normalize();
    return h.id;
}

/**
 * @brief Removes a host.
 *
 * Does nothing if the id is unknown.
 *
 * @param[in] id Host id.
 */
void Config::removeHost(int id) {
    hosts.erase(std::remove_if(hosts.begin(), hosts.end(), [&](const Host& h) { return h.id == id; }), hosts.end());
}

/**
 * @brief Renames a group and updates the hosts in it.
 *
 * Does nothing if the group is unknown.
 *
 * @param[in] from Current name.
 * @param[in] to New name; the caller checks that it is not already used.
 */
void Config::renameGroup(const std::string& from, const std::string& to) {
    Group* g = findGroup(from);
    if (!g) return;
    const std::string old = g->name;      // "from" may alias g->name
    g->name = to;
    for (auto& h : hosts) if (iequals(h.group, old)) h.group = to;
}

/**
 * @brief Removes a group.
 *
 * Its hosts are kept and become ungrouped.
 *
 * @param[in] nameIn Group name.
 */
void Config::removeGroup(const std::string& nameIn) {
    const std::string name = nameIn;
    for (auto& h : hosts) if (iequals(h.group, name)) h.group.clear();
    groups.erase(std::remove_if(groups.begin(), groups.end(),
                 [&](const Group& g) { return iequals(g.name, name); }), groups.end());
    normalize();
}

/**
 * @brief Moves a host one place within its group.
 *
 * @param[in] id Host id.
 * @param[in] dir -1 for up, 1 for down.
 * @return True if the host moved; false at the edge of the group or if the id is unknown.
 */
bool Config::moveHost(int id, int dir) {
    for (size_t i = 0; i < hosts.size(); ++i) {
        if (hosts[i].id != id) continue;
        size_t j = i + dir;               // wraps below zero to a huge value
        if (j >= hosts.size() || hosts[j].group != hosts[i].group) return false;
        std::swap(hosts[i], hosts[j]);
        return true;
    }
    return false;
}

/**
 * @brief Moves a group, with its hosts, one place.
 *
 * @param[in] name Group name.
 * @param[in] dir -1 for up, 1 for down.
 * @return True if the group moved.
 */
bool Config::moveGroup(const std::string& name, int dir) {
    for (size_t i = 0; i < groups.size(); ++i) {
        if (!iequals(groups[i].name, name)) continue;
        size_t j = i + dir;
        if (j >= groups.size()) return false;
        std::swap(groups[i], groups[j]);
        normalize();
        return true;
    }
    return false;
}

/**
 * @brief Creates any group that a host names but that does not exist, then orders hosts by group.
 *
 * Hosts keep their relative order within a group. Ungrouped hosts go last.
 */
void Config::normalize() {
    for (auto& h : hosts) {
        h.group = trim(h.group);
        if (h.group.empty()) continue;
        if (Group* g = findGroup(h.group)) { h.group = g->name; continue; }
        Group g; g.name = h.group;
        groups.push_back(g);
    }
    auto rank = [&](const Host& h) {
        for (size_t i = 0; i < groups.size(); ++i) if (groups[i].name == h.group) return i;
        return groups.size();             // ungrouped last
    };
    std::stable_sort(hosts.begin(), hosts.end(), [&](const Host& a, const Host& b) { return rank(a) < rank(b); });
}

/**
 * @brief Tests whether a group is folded.
 *
 * @param[in] name Group name, or an empty string for the ungrouped hosts.
 * @return True if it is folded; false if it is not or if the group is unknown.
 */
bool Config::isCollapsed(const std::string& name) const {
    if (name.empty()) return ungroupedCollapsed;
    const Group* g = findGroup(name);
    return g && g->collapsed;
}

/**
 * @brief Folds or unfolds a group. Does nothing if the group is unknown.
 *
 * @param[in] name Group name, or an empty string for the ungrouped hosts.
 * @param[in] collapsed True to fold.
 */
void Config::setCollapsed(const std::string& name, bool collapsed) {
    if (name.empty()) ungroupedCollapsed = collapsed;
    else if (Group* g = findGroup(name)) g->collapsed = collapsed;
}

/**
 * @brief Folds or unfolds every group, including the ungrouped hosts.
 *
 * @param[in] collapsed True to fold.
 */
void Config::collapseAll(bool collapsed) {
    ungroupedCollapsed = collapsed;
    for (auto& g : groups) g.collapsed = collapsed;
}

/**
 * @brief Makes the host list font larger or smaller, within kMinFontSize and kMaxFontSize.
 *
 * @param[in] steps Points to add; negative for a smaller font, 0 to return to the system size.
 * @param[in] systemSize Size of the system font in points, the starting point if no size is set.
 * @return True if the size changed.
 */
bool Config::zoomFont(int steps, int systemSize) {
    const int now = listFontSize ? listFontSize : systemSize;
    const int next = steps ? std::min(std::max(now + steps, kMinFontSize), kMaxFontSize) : 0;
    const bool changed = steps ? next != now : listFontSize != 0;
    if (changed) listFontSize = next;
    return changed;
}

/**
 * @brief Reuses the ids of hosts that match an earlier configuration, so that a reload keeps their
 *     live status.
 *
 * @param[in] old Earlier settings; hosts match on name and address.
 */
void Config::keepIdsFrom(const Config& old) {
    std::vector<bool> used(old.hosts.size());
    for (auto& h : hosts)
        for (size_t i = 0; i < old.hosts.size(); ++i)
            if (!used[i] && old.hosts[i].address == h.address && old.hosts[i].name == h.name) {
                h.id = old.hosts[i].id; used[i] = true; break;
            }
}

/**
 * @brief Tests for a dotted IPv4 address: four numbers from 0 to 255 without leading zeros.
 *
 * @param[in] s Text to test.
 * @return True if @p s is a valid address.
 */
bool isIPv4(const std::string& s) {
    int parts = 0;
    size_t i = 0;
    while (true) {
        size_t start = i; int v = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9' && i - start < 3) v = v * 10 + (s[i++] - '0');
        if (i == start || v > 255 || (i - start > 1 && s[start] == '0')) return false;
        if (++parts == 4) return i == s.size();
        if (i >= s.size() || s[i++] != '.') return false;
    }
}

/**
 * @brief Checks a hostname or IPv4 address entered by the user.
 *
 * @param[in] a Address to check.
 * @return An empty string if valid, otherwise a message to show the user.
 */
std::string checkAddress(const std::string& a) {
    if (a.empty()) return "Enter a hostname or an IPv4 address.";
    if (isIPv4(a)) return "";
    if (a.find(':') != std::string::npos)
        return "Use a hostname or IPv4 address without a port. IPv6 is not supported.";
    if (a.find_first_not_of("0123456789.") == std::string::npos)
        return "That is not a valid IPv4 address. Use four numbers from 0 to 255 without leading zeros, like 192.168.1.20.";
    if (a.size() > 253) return "That hostname is too long.";
    std::string h = a;
    if (h.back() == '.') h.pop_back();
    size_t start = 0;
    while (true) {
        size_t dot = h.find('.', start);
        std::string label = h.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        bool ok = !label.empty() && label.size() <= 63 && label.front() != '-' && label.back() != '-';
        for (char c : label)
            ok = ok && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_');
        if (!ok) return "That is not a valid hostname. Use letters, digits, hyphens and dots, like living-room-tv.local.";
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return "";
}

} // namespace pm
