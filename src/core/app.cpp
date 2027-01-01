/**
 * @file src/core/app.cpp
 * @brief Implementation of the shared application logic.
 */
#include "app.h"
#include "version.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace pm {

const char* const kColumnTitles[kColumns] = {"Host", "State", "Response", "Address", "Last seen", "Interval"};

// ---- tiles ----------------------------------------------------------------

/**
 * @brief Gets the top left corner of a tile.
 *
 * @param[in] i Tile index.
 * @param[out] x Left edge in pixels.
 * @param[out] y Top edge in pixels.
 */
void TileLayout::rect(int i, int& x, int& y) const {
    x = gap + (i % cols) * (tileW + gap);
    y = gap + (i / cols) * (tileH + gap);
}

/**
 * @brief Finds the tile at a point.
 *
 * @param[in] px Horizontal position in pixels.
 * @param[in] py Vertical position in pixels.
 * @param[in] count Number of tiles.
 * @return Tile index, or -1 if there is no tile there.
 */
int TileLayout::hit(int px, int py, int count) const {
    for (int i = 0; i < count; ++i) {
        int x, y;
        rect(i, x, y);
        if (px >= x && px < x + tileW && py >= y && py < y + tileH) return i;
    }
    return -1;
}

/**
 * @brief Arranges tiles in columns, using two-line tiles if they fit and one-line tiles otherwise.
 *
 * If one-line tiles do not fit either, an enlarged zoom is reduced step by step, down to 1.
 *
 * @param[in] count Number of tiles.
 * @param[in] width Available width in pixels.
 * @param[in] maxHeight Preferred height limit in pixels. The smallest tiles may still exceed it; pass 0
 *     to get the smallest height that shows every tile.
 * @param[in] scale Screen scale, where 1 means 96 DPI.
 * @param[in] zoom Font size relative to the system font.
 * @return The layout; its height is 0 if there are no tiles.
 */
TileLayout layoutTiles(int count, int width, int maxHeight, double scale, double zoom) {
    TileLayout t;
    t.scale = scale * zoom;
    if (count <= 0) return t;
    const double smallest = std::min(zoom, 1.0);
    for (int pass = 0;; ++pass) {
        t.compact = pass > 0;
        if (pass > 1) zoom = std::max(smallest, zoom * 0.9);
        t.scale = scale * zoom;
        t.gap = std::max(2, int((t.compact ? 4 : 6) * t.scale));
        t.tileH = int((t.compact ? 26 : 50) * t.scale);
        const int minW = int((t.compact ? 150 : 170) * t.scale);
        t.cols = std::max(1, (width - t.gap) / (minW + t.gap));
        t.tileW = std::max(1, (width - t.gap) / t.cols - t.gap);
        t.height = t.gap + (count + t.cols - 1) / t.cols * (t.tileH + t.gap);
        if (t.height <= maxHeight || (t.compact && zoom <= smallest)) return t;
    }
}

// ---- command line ---------------------------------------------------------

const char* const kUsage =
    "Usage: pingmonster [FILE.ini]\n"
    "\n"
    "FILE.ini is the settings file to use instead of the default one. It is created if it does not exist.\n"
    "\"--config FILE.ini\" does the same.\n";

/**
 * @brief Parses the command line.
 *
 * @param[in] args Arguments in UTF-8, without the program name.
 * @return What was asked for. The path is absolute.
 */
CommandLine parseCommandLine(const std::vector<std::string>& args) {
    CommandLine c;
    std::string file;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        const bool config = a == "--config";
        if (a == "--help" || a == "-h") { c.help = true; continue; }
        if (config && ++i == args.size()) { c.valid = false; break; }
        if ((!config && !a.empty() && a[0] == '-') || args[i].empty() || !file.empty()) { c.valid = false; break; }
        file = args[i];
    }
    if (c.valid && !file.empty()) c.file = fs::absolute(fs::u8path(file));
    return c;
}

// ---- files ----------------------------------------------------------------

/**
 * @brief Chooses the settings file: PingMonster.ini next to the program if it exists, else the
 *     per-user one.
 *
 * @param[in] exeDir Folder that holds the program.
 * @return Path of the settings file, which may not exist yet.
 */
fs::path App::defaultPath(const fs::path& exeDir) {
    std::error_code ec;
    if (!exeDir.empty() && fs::exists(exeDir / "PingMonster.ini", ec)) return exeDir / "PingMonster.ini";
#ifdef _WIN32
    const wchar_t* base = _wgetenv(L"APPDATA");
    return base && *base ? fs::path(base) / "PingMonster" / "PingMonster.ini" : exeDir / "PingMonster.ini";
#else
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) return fs::path(x) / "pingmonster" / "PingMonster.ini";
    const char* home = std::getenv("HOME");
    return fs::path(home && *home ? home : ".") / ".config" / "pingmonster" / "PingMonster.ini";
#endif
}

/**
 * @brief Reads the time and size used to notice changes to a file.
 *
 * @param[in] p File to examine.
 * @param[out] out Receives the time and size.
 * @return True if both could be read.
 */
bool App::stamp(const fs::path& p, Stamp& out) {
    std::error_code a, b;
    out.first = fs::last_write_time(p, a);
    out.second = fs::file_size(p, b);
    return !a && !b;
}

/**
 * @brief Reads a file and checks that it is a settings file.
 *
 * @param[in] p File to read.
 * @param[out] text Receives the contents.
 * @return An empty string on success, otherwise a message to show the user.
 */
std::string App::read(const fs::path& p, std::string& text) {
    std::error_code ec;
    std::ifstream in;
    if (fs::is_regular_file(p, ec)) in.open(p, std::ios::binary);
    if (!in.is_open()) return "Cannot read " + p.u8string() + ".";
    std::ostringstream all;
    if (in.peek() != std::ifstream::traits_type::eof()) all << in.rdbuf();
    if (in.bad() || all.fail()) return "Cannot read " + p.u8string() + ".";
    text = all.str();
    if (!Config::recognizes(text)) return p.u8string() + " is not a PingMonster settings file.";
    return "";
}

/**
 * @brief Opens the settings file, creating it on a first run, and starts monitoring.
 *
 * @param[in] file Path of the settings file.
 * @return Messages to show the user; empty if all is well.
 */
std::vector<std::string> App::open(const fs::path& file) {
    file_ = file;
    std::error_code ec;
    if (!fs::exists(file_, ec) && !ec) {
        cfg = Config::firstRun();
        std::string err = save();
        apply();
        logError(err);
        return err.empty() ? std::vector<std::string>{} : std::vector<std::string>{err};
    }
    return load();
}

/**
 * @brief Reads the settings file and applies it.
 *
 * If the file cannot be read, saving is disabled so that it is never overwritten. If it has invalid
 * values, a .bak copy is made first.
 *
 * @return Messages to show the user; empty if all is well.
 */
std::vector<std::string> App::load() {
    Stamp st;
    haveStamp_ = stamp(file_, st);
    stamp_ = st;
    std::string text;
    const std::string err = read(file_, text);
    if (!err.empty()) {
        readOnly_ = true;                  // never overwrite what could not be read
        apply();
        logError(err);
        return {err + " Changes will not be saved."};
    }
    readOnly_ = false;
    std::vector<std::string> warnings;
    Config next = Config::parse(text, warnings);
    next.keepIdsFrom(cfg);
    cfg = std::move(next);
    if (!warnings.empty()) {
        fs::path bak = file_;
        bak += ".bak";
        std::error_code ec;
        fs::copy_file(file_, bak, fs::copy_options::overwrite_existing, ec);
        if (!ec) warnings.push_back("A copy of the original file was saved as " + bak.filename().u8string() + ".");
    }
    apply();
    for (auto& w : warnings) logError(w);
    const std::string bad = logProblem();
    if (!bad.empty()) warnings.push_back(bad);
    return warnings;
}

/**
 * @brief Switches to another settings file.
 *
 * The file is checked first, so on failure the current file stays in use.
 *
 * @param[in] file Path of an existing settings file.
 * @param[out] warnings Problems found in the file; empty if there are none.
 * @return An empty string on success, otherwise a message to show the user.
 */
std::string App::openOther(const fs::path& file, std::vector<std::string>& warnings) {
    std::string text;
    const std::string err = read(file, text);
    if (!err.empty()) return err;
    saveOnExit();                          // window size and folded groups of the old file
    file_ = file;
    havePending_ = false;
    warnings = load();
    return "";
}

/**
 * @brief Saves the settings under a new name and uses that file from now on.
 *
 * @param[in] file Path to write; an existing file is replaced.
 * @return An empty string on success, otherwise a message to show the user. If the settings could not
 *         be written, the current file stays in use.
 */
std::string App::saveAs(const fs::path& file) {
    const fs::path oldFile = file_;
    const bool oldReadOnly = readOnly_;
    file_ = file;
    readOnly_ = false;
    const std::string err = save();
    if (!err.empty()) { file_ = oldFile; readOnly_ = oldReadOnly; return err; }
    apply();                               // the log may have another name now
    return logProblem();
}

/**
 * @brief Gets the window title, which names the settings file unless it has the usual name.
 *
 * @return Title in UTF-8.
 */
std::string App::title() const {
    const std::string name = file_.filename().u8string();
    return iequals(name, "PingMonster.ini") ? "PingMonster" : name + " - PingMonster";
}

/**
 * @brief Saves the settings by writing a temporary file and renaming it over the old one.
 *
 * @return An empty string on success, otherwise a message to show the user.
 */
std::string App::save() {
    const std::string err = write();
    if (err.empty()) lastError_.clear();
    else logError(err);
    return err;
}

/**
 * @brief Does the work of save().
 *
 * @return An empty string on success, otherwise a message to show the user.
 */
std::string App::write() {
    const std::string bad = "Cannot save " + file_.u8string() + ". ";
    if (readOnly_) return bad + "The existing file could not be read, so it was left alone.";
#ifdef _WIN32
    const std::string text = cfg.str("\r\n");
#else
    const std::string text = cfg.str("\n");
#endif
    std::error_code ec;
    if (file_.has_parent_path()) fs::create_directories(file_.parent_path(), ec);
    fs::path target = file_;
    if (fs::is_symlink(file_, ec)) {       // keep a linked settings file linked
        fs::path real = fs::canonical(file_, ec);
        if (!ec) target = real;
    }
    fs::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) { fs::remove(tmp, ec); return bad + "Check that the folder is writable and the disk is not full."; }
    }
#ifdef _WIN32
    if (!MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        ec = std::error_code(int(GetLastError()), std::system_category());
    else ec.clear();
#else
    fs::rename(tmp, target, ec);
#endif
    if (ec) { std::string why = ec.message(); fs::remove(tmp, ec); return bad + why; }
    haveStamp_ = stamp(file_, stamp_);
    havePending_ = false;
    return "";
}

/**
 * @brief Saves on exit, unless the file could not be read or was edited outside the program.
 *
 * @return An empty string on success or if skipped, otherwise a message to show the user.
 */
std::string App::saveOnExit() { return readOnly_ || changedOnDisk() ? "" : save(); }

/**
 * @brief Replaces the settings, applies them and saves them.
 *
 * @param[in] c New settings.
 * @return An empty string on success, otherwise a message to show the user. The settings apply
 *     either way.
 */
std::string App::commit(const Config& c) {
    cfg = c;
    cfg.normalize();
    apply();
    const std::string err = save(), bad = logProblem();
    return err.empty() || bad.empty() ? err + bad : err + "\n" + bad;
}

/**
 * @brief Passes the current settings to the monitor, and starts or ends the log as they say.
 */
void App::apply() {
    const fs::path want = keepsLog && cfg.log ? logPath(cfg.logFile) : fs::path();
    if (log_ ? log_->file() != want : !want.empty()) {
        if (log_) log_->close(want.empty() ? "Logging was turned off" : "The log continues in " + want.u8string());
        log_ = want.empty() ? nullptr : std::make_shared<Log>(want);
        if (log_) log_->open("PingMonster " + std::string(kVersion) + ", settings file " + file_.u8string());
        monitor.logTo(log_);
        lastError_.clear();
    }
    monitor.update(cfg, pauseAll);
}

/**
 * @brief Gets the path of the log file for a value of Config::logFile.
 *
 * @param[in] name Path as entered by the user; empty for the default.
 * @return Absolute path. The default is the name of the settings file with the extension ".log".
 */
fs::path App::logPath(const std::string& name) const {
    std::error_code ec;
    const fs::path here = fs::absolute(file_, ec);
    try {
        if (!name.empty()) return (here.parent_path() / fs::u8path(name)).lexically_normal();
    } catch (const std::exception&) {}     // not valid UTF-8, after an edit by hand
    fs::path p = here;
    p.replace_extension(".log");
    return p;
}

/**
 * @brief Gets what is wrong with the log.
 *
 * @return Message for the user, or an empty string if all is well or logging is off.
 */
std::string App::logProblem() const { return log_ ? log_->problem() : ""; }

/**
 * @brief Writes the last line of the log. Call when the program ends; calling it again does nothing.
 */
void App::stopLog() { if (log_) log_->close("PingMonster was closed"); }

/**
 * @brief Logs an error unless it repeats the last one.
 *
 * @param[in] text Message; may be empty, in which case nothing happens.
 */
void App::logError(const std::string& text) {
    if (!log_ || text.empty() || text == lastError_) return;
    lastError_ = text;
    log_->write({{LogEvent::Error, text}});
}

/**
 * @brief Tests whether another program has changed the settings file since it was last read or
 *     saved.
 *
 * @return True if it changed; false if it is unchanged or missing.
 */
bool App::changedOnDisk() const {
    Stamp now;
    return haveStamp_ && stamp(file_, now) && now != stamp_;
}

/**
 * @brief Reloads the settings file after an outside edit.
 *
 * Call about once a second. Waits until the file looks the same on two calls in a row, so a
 * half-written file is not read.
 *
 * @param[out] warnings Problems found; set only if the file was reloaded.
 * @return True if the file was reloaded.
 */
bool App::pollReload(std::vector<std::string>& warnings) {
    Stamp now;
    if (!changedOnDisk() || !stamp(file_, now)) { havePending_ = false; return false; }
    if (!havePending_ || pending_ != now) {          // wait until the editor has finished writing
        pending_ = now;
        havePending_ = true;
        return false;
    }
    havePending_ = false;
    warnings = load();
    return true;
}

// ---- view -----------------------------------------------------------------

namespace {
/**
 * @brief Formats a response time.
 *
 * @param[in] ms Time in milliseconds; negative if there is none.
 * @return Text such as "12 ms", or an empty string.
 */
std::string msText(double ms) {
    if (ms < 0) return "";
    if (ms < 1) return "<1 ms";
    char b[32];
    std::snprintf(b, sizeof b, "%.0f ms", ms);
    return b;
}

/**
 * @brief Formats a time in the local time zone, with the date only if it is not today.
 *
 * @param[in] t Time; 0 means never.
 * @return The formatted time, or an empty string.
 */
std::string timeText(std::time_t t) {
    if (!t) return "";
    std::time_t now = std::time(nullptr);
    std::tm a = *std::localtime(&t), b = *std::localtime(&now);
    char buf[64];
    bool today = a.tm_yday == b.tm_yday && a.tm_year == b.tm_year;
    std::strftime(buf, sizeof buf, today ? "%H:%M:%S" : "%Y-%m-%d %H:%M", &a);
    return buf;
}

/**
 * @brief Formats an interval in the largest unit that divides it evenly.
 *
 * @param[in] s Interval in seconds.
 * @return Text such as "90 s", "5 min" or "1 h".
 */
std::string intervalText(int s) {
    if (s % 3600 == 0) return std::to_string(s / 3600) + " h";
    if (s % 60 == 0) return std::to_string(s / 60) + " min";
    return std::to_string(s) + " s";
}
} // namespace

/**
 * @brief Tests whether an address is already in the list, either directly or through a hostname that
 *        was last pinged at it.
 *
 * @param[in] ip Dotted IPv4 address.
 * @return True if a host in the list has this address.
 */
bool App::knowsAddress(const std::string& ip) const {
    const auto snap = monitor.snapshot();
    for (auto& h : cfg.hosts) {
        if (h.address == ip) return true;
        const auto st = snap.find(h.id);
        if (st != snap.end() && st->second.ip == ip) return true;
    }
    return false;
}

/**
 * @brief Moves the hosts that are not in the list yet to the front, otherwise keeping the order.
 *
 * @param[in,out] hosts Hosts found by a scan.
 * @return Number of new hosts.
 */
size_t App::newFirst(std::vector<FoundHost>& hosts) const {
    return size_t(std::stable_partition(hosts.begin(), hosts.end(),
                  [&](const FoundHost& f) { return !knowsAddress(ipText(f.ip)); }) - hosts.begin());
}

/**
 * @brief Builds everything the main window shows from the settings and the live status.
 *
 * @param[in] skipCollapsed True to leave out the hosts of collapsed groups, for lists that cannot
 *     fold rows themselves.
 * @return Tiles, rows and summary text.
 */
View App::view(bool skipCollapsed) const {
    View v;
    auto snap = monitor.snapshot();
    std::array<int, kStateCount> total{};
    std::vector<std::string> names;
    for (auto& g : cfg.groups) names.push_back(g.name);
    names.push_back("");
    for (auto& name : names) {
        const Group* g = name.empty() ? nullptr : cfg.findGroup(name);
        int members = 0, online = 0;
        std::vector<Row> rows;
        for (auto& h : cfg.hosts) {
            if (h.group != name) continue;
            const HostStatus& st = snap[h.id];
            ++members;
            ++total[int(st.state)];
            online += st.state == State::Online || st.state == State::OnlineNoPing;
            const State show = st.pinging ? State::Pinging : st.state;   // totals keep the last result
            if (h.pinned) {
                Tile t;
                t.hostId = h.id;
                t.state = show;
                t.name = h.name;
                t.status = show == State::Online ? msText(st.ms) : "";
                if (t.status.empty()) t.status = stateName(show);
                t.tip = h.name + "\n" + stateName(st.state) + (st.detail.empty() ? "" : ": " + st.detail) +
                        "\n" + h.address + (st.ip.empty() || st.ip == h.address ? "" : " (" + st.ip + ")") +
                        (name.empty() ? "" : "\n" + name) +
                        "\nPinged every " + intervalText(h.interval) +
                        (st.lastSeen ? "\nLast seen " + timeText(st.lastSeen) : "");
                v.tiles.push_back(t);
                v.shape += "p" + std::to_string(h.id);
                continue;
            }
            Row r;
            r.group = name;
            r.hostId = h.id;
            r.state = show;
            r.cells[0] = h.name;
            r.cells[1] = stateName(show);
            r.cells[2] = st.via.empty() ? msText(st.ms) : st.via;
            r.cells[3] = h.address + (st.ip.empty() || st.ip == h.address ? "" : " (" + st.ip + ")");
            r.cells[4] = timeText(st.lastSeen);
            r.cells[5] = intervalText(h.interval);
            rows.push_back(r);
        }
        if (rows.empty() && (!members || name.empty())) continue;   // nothing to show or to pause
        Row head;
        head.isGroup = true;
        head.group = name;
        head.collapsed = cfg.isCollapsed(name);
        head.cells[0] = name.empty() ? "Ungrouped" : name;
        head.cells[1] = g && !g->enabled ? "Paused" : std::to_string(online) + " of " + std::to_string(members) + " online";
        if (rows.empty()) head.cells[3] = "All shown above";
        v.rows.push_back(head);
        v.shape += "g" + name + (head.collapsed ? "-" : "+");
        if (skipCollapsed && head.collapsed) continue;
        for (auto& r : rows) { v.rows.push_back(r); v.shape += "h" + std::to_string(r.hostId); }
    }
    v.summary = std::to_string(cfg.hosts.size()) + (cfg.hosts.size() == 1 ? " host" : " hosts");
    for (int i = 0; i < kStateCount; ++i)
        if (total[i]) v.summary += "   |   " + std::string(stateName(State(i))) + ": " + std::to_string(total[i]);
    if (!logProblem().empty()) v.summary += "   |   Cannot write the log";
    return v;
}

} // namespace pm
