/**
 * @file cli/live.cpp
 * @brief The live status screen of the console program.
 */
#include "cli.h"
#include "../core/version.h"
#include <algorithm>
#include <chrono>

namespace pm {

namespace {

const char* const kBold = "\x1b[1m";       ///< Escape sequence for bold text.
const char* const kInverse = "\x1b[7m";    ///< Escape sequence that swaps text and background color.
constexpr int kMinWidth = 24;              ///< Narrowest screen that is drawn.
constexpr int kMinHeight = 7;              ///< Lowest screen that is drawn.

/**
 * @brief Fills a screen that is too small to use.
 *
 * @param[in] width Screen width.
 * @param[in] height Screen height.
 * @param[in] style How to draw.
 * @return Lines of the screen.
 */
std::vector<std::string> tooSmall(int width, int height, const Style& style) {
    std::vector<std::string> out(size_t(std::max(0, height)), fit("", width, style));
    if (!out.empty()) out[0] = fit("Window too small", width, style);
    return out;
}

} // namespace

/**
 * @brief Draws the status screen.
 *
 * @param[in] v What to show.
 * @param[in] cfg Settings that supply the colors.
 * @param[in,out] s State of the screen. The selection and scroll position are corrected if needed.
 * @param[in] width Screen width in columns.
 * @param[in] height Screen height in lines.
 * @param[in] style How to draw.
 * @return One string per line, each exactly @p width columns wide.
 */
std::vector<std::string> renderFrame(const View& v, const Config& cfg, LiveState& s, int width, int height, const Style& style) {
    const int tiles = int(v.tiles.size()), rows = int(v.rows.size());
    s.selected = std::max(0, std::min(s.selected, tiles + rows - 1));
    s.page = 1;
    s.columns = 1;
    if (width < kMinWidth || height < kMinHeight) return tooSmall(width, height, style);
    std::vector<std::string> out;
    const auto color = [&](State st) { return paint(cfg.colors[int(st)], style.color); };

    const std::string flag = s.paused ? " ALL PAUSED " : "";
    out.push_back(kInverse + fit(" PingMonster  " + s.title, width - int(flag.size()), style) + flag + kReset);

    // Always-visible hosts: narrower tiles if there are many, so that they all fit above a short list.
    if (tiles) {
        const int room = height - 6;
        int count = 0;
        for (int tileMin : {30, 24, 18, 12}) {
            s.columns = std::max(1, width / tileMin);
            count = (tiles + s.columns - 1) / s.columns;
            if (count <= room) break;
        }
        const int shown = std::min(count, room), w = width / s.columns;
        for (int r = 0; r < shown; ++r) {
            std::string line;
            for (int c = 0; c < s.columns; ++c) {
                const int i = r * s.columns + c, tw = w - 1;
                if (i >= tiles) { line += std::string(size_t(w), ' '); continue; }
                const int left = tiles - i;
                if (r == shown - 1 && c == s.columns - 1 && left > 1) {
                    line += fit("+" + std::to_string(left) + " more", tw, style) + " ";
                    continue;
                }
                const Tile& t = v.tiles[size_t(i)];
                const int sw = std::min(tw / 2, textWidth(t.status));
                const std::string mark = i == s.selected ? style.unicode ? "\xE2\x96\xBA" : ">" : " ";
                line += color(t.state) + (i == s.selected && style.color == ColorMode::None ? kInverse : "") + mark + kBold +
                        fit(t.name, tw - sw - 3, style) + " " + fit(t.status, sw, style, true) + " " + kReset + " ";
            }
            out.push_back(line + std::string(size_t(width - w * s.columns), ' '));
        }
    }

    // Columns of the list. The less important ones disappear on a narrow screen.
    int cw[kColumns] = {0, 17, 9, 0, 11, 9};
    const auto fixed = [&] { int n = 0; for (int i = 1; i < kColumns; ++i) n += cw[i]; return n; };
    cw[3] = width >= 100 ? 32 : 17;
    for (int drop : {5, 4, 3, 2}) if (width - fixed() < 20) cw[drop] = 0;
    if (width - fixed() < 8) cw[1] = width / 2;
    cw[0] = width - fixed();
    std::string head;
    for (int i = 0; i < kColumns; ++i) if (cw[i]) head += (i ? " " : "") + fit(kColumnTitles[i], cw[i] - (i ? 1 : 0), style);
    out.push_back("\x1b[4m" + head + kReset);

    s.page = std::max(1, height - int(out.size()) - 2);
    const int row = s.selected - tiles;
    if (row >= 0) s.top = std::max(row - s.page + 1, std::min(s.top, row));
    if (row <= 1 && s.page > 1) s.top = 0;                      // shows the first heading again
    s.top = std::max(0, std::min(s.top, rows - s.page));
    for (int i = 0; i < s.page; ++i) {
        const int k = s.top + i;
        if (k >= rows) {
            const bool hint = !tiles && !rows && i == 1;
            out.push_back(fit(hint ? " No hosts yet. Add some to the settings file, or use \"scan SUBNET --add\"." : "", width, style));
            continue;
        }
        const Row& r = v.rows[size_t(k)];
        const std::string base = std::string(k == row ? kInverse : "") + (r.isGroup ? kBold : "");
        const std::string arrow = style.unicode ? r.collapsed ? "\xE2\x96\xBA " : "\xE2\x96\xBC " : r.collapsed ? "> " : "v ";
        std::string line = base;
        for (int c = 0; c < kColumns; ++c) {
            if (!cw[c]) continue;
            const std::string text = c ? r.cells[c] : (r.isGroup ? arrow : "    ") + r.cells[0];
            if (c == 1 && !r.isGroup && style.color != ColorMode::None)
                line += " " + std::string(kReset) + color(r.state) + fit(text, cw[c] - 1, style) + kReset + base;
            else line += (c ? " " : "") + fit(text, cw[c] - (c ? 1 : 0), style);
        }
        out.push_back(line + kReset);
    }

    std::string summary = v.summary;
    for (size_t p; (p = summary.find("   |   ")) != std::string::npos;) summary.replace(p, 7, " | ");
    out.push_back(fit(" " + summary, width, style));
    const std::string keys = width >= 100 ? " Q quit  ? help  N ping  R ping all  P pause  A pause all  T always show  Enter fold/details"
                                          : " Q quit  ? help  N ping  R all  P pause  Enter fold";
    out.push_back(kInverse + fit(s.message.empty() ? keys : " " + s.message, width, style) + kReset);
    return out;
}

/**
 * @brief Draws the screen that lists the keys.
 *
 * @param[in] width Screen width in columns.
 * @param[in] height Screen height in lines.
 * @param[in] style How to draw.
 * @return One string per line, each exactly @p width columns wide.
 */
std::vector<std::string> renderHelp(int width, int height, const Style& style) {
    if (width < kMinWidth || height < kMinHeight) return tooSmall(width, height, style);
    static const char* const lines[] = {
        "Up, Down, PgUp, PgDn    Select a host or group",
        "Home, End               First or last",
        "Enter, Space            Fold a group, or show details of a host",
        "Left, Right             Fold or unfold a group; move between tiles",
        "N                       Ping the selected host or group now",
        "R, F5                   Ping everything now",
        "P                       Pause or resume the selected host or group",
        "A                       Pause or resume everything (not saved)",
        "T                       Always show the host at the top, or stop",
        "E, C                    Expand or collapse all groups",
        "Q, Esc, Ctrl+C          Quit",
        "",
        "Edit hosts, groups and colors in the settings file. Changes load by themselves.",
    };
    std::vector<std::string> out;
    out.push_back(kInverse + fit(" PingMonster " + std::string(kVersion) + "  Keys", width, style) + kReset);
    for (const char* l : lines) if (int(out.size()) < height - 1) out.push_back(fit(std::string(" ") + l, width, style));
    while (int(out.size()) < height - 1) out.push_back(fit("", width, style));
    out.push_back(kInverse + fit(" Press any key to go back", width, style) + kReset);
    return out;
}

/**
 * @brief Runs the status screen until the user quits.
 *
 * @param[in,out] app Application with an open settings file.
 * @param[in] warnings Problems found in the settings file.
 * @param[in] style How to draw.
 * @return Exit code of the program.
 */
int runLive(App& app, const std::vector<std::string>& warnings, const Style& style) {
    using Clock = std::chrono::steady_clock;
    Terminal term;
    LiveState s;
    const auto warn = [&](const std::vector<std::string>& w) {
        s.message = w.empty() ? "" : w[0] + (w.size() > 1 ? "  (and " + std::to_string(w.size() - 1) + " more)" : "");
    };
    s.title = app.file().u8string();
    warn(warnings);

    View v = app.view(true);
    std::vector<std::string> shown;
    uint64_t seen = 0;
    int width = 0, height = 0;
    bool help = false, dirty = true;
    auto nextPoll = Clock::now();
    // Rebuilds the view. The selected item stays selected if it still exists.
    const auto rebuild = [&] {
        const int tiles = int(v.tiles.size());
        int host = 0;
        std::string group;
        bool isGroup = false;
        if (s.selected < tiles) host = v.tiles[size_t(s.selected)].hostId;
        else if (s.selected - tiles < int(v.rows.size())) {
            const Row& r = v.rows[size_t(s.selected - tiles)];
            host = r.hostId; group = r.group; isGroup = r.isGroup;
        }
        const std::string shape = v.shape;
        v = app.view(true);
        if (v.shape == shape) return;
        const int now = int(v.tiles.size());
        for (int i = 0; i < now; ++i) if (host && v.tiles[size_t(i)].hostId == host) s.selected = i;
        for (int i = 0; i < int(v.rows.size()); ++i) {
            const Row& r = v.rows[size_t(i)];
            if (isGroup ? r.isGroup && r.group == group : host && r.hostId == host) s.selected = now + i;
        }
    };
    const auto save = [&](const Config& c) { const std::string err = app.commit(c); if (!err.empty()) s.message = err; dirty = true; };

    for (bool first = true;; first = false) {
        const int key = first ? int(KeyNone) : term.key(100);
        if (key == KeyQuit) break;
        if (key != KeyNone && key != KeyOther) {
            dirty = true;
            s.message.clear();
            const int tiles = int(v.tiles.size()), last = tiles + int(v.rows.size()) - 1;
            const bool onTile = s.selected < tiles;
            const Row* row = !onTile && s.selected <= last ? &v.rows[size_t(s.selected - tiles)] : nullptr;
            const int host = onTile ? v.tiles[size_t(s.selected)].hostId : row ? row->hostId : 0;
            const std::string group = row ? row->group : "";
            const bool onGroup = row && row->isGroup;
            const auto fold = [&](bool on) { app.cfg.setCollapsed(group, on); };       // saved with the next change or on exit
            Config c = app.cfg;
            if (help) help = false;
            else switch (key) {
            case 'q': case 'Q': case KeyEscape: app.saveOnExit(); return 0;
            case '?': case 'h': case 'H': help = true; break;
            case KeyUp: case 'k': s.selected -= onTile ? s.columns : 1; if (onTile && s.selected < 0) s.selected += s.columns; break;
            case KeyDown: case 'j':
                // From the last row of tiles, go to the first list row.
                if (onTile) s.selected = s.selected + s.columns < tiles ? s.selected + s.columns : std::min(tiles, last);
                else ++s.selected;
                break;
            case KeyLeft: if (onTile) --s.selected; else if (onGroup) fold(true); break;
            case KeyRight: if (onTile) s.selected = std::min(s.selected + 1, tiles - 1); else if (onGroup) fold(false); break;
            case KeyPageUp: s.selected -= s.page; break;
            case KeyPageDown: s.selected += s.page; break;
            case KeyHome: s.selected = 0; break;
            case KeyEnd: s.selected = last; break;
            case KeyEnter: case ' ':
                if (onGroup) fold(!app.cfg.isCollapsed(group));
                else if (host) {
                    const HostStatus st = app.monitor.snapshot()[host];
                    const Host* h = app.cfg.findHost(host);
                    s.message = (h ? h->name + " (" + h->address + "): " : "") + stateName(st.state) + (st.detail.empty() ? "" : ". " + st.detail);
                }
                break;
            case 'n': case 'N':
                if (host) app.monitor.pingNow(host);
                else if (onGroup) for (auto& h : app.cfg.hosts) if (h.group == group) app.monitor.pingNow(h.id);
                break;
            case 'r': case 'R': case KeyF5: app.monitor.pingNow(); break;
            case 'p': case 'P':
                if (Host* h = host ? c.findHost(host) : nullptr) { h->enabled = !h->enabled; save(c); }
                else if (Group* g = onGroup ? c.findGroup(group) : nullptr) { g->enabled = !g->enabled; save(c); }
                break;
            case 't': case 'T': if (Host* h = host ? c.findHost(host) : nullptr) { h->pinned = !h->pinned; save(c); } break;
            case 'e': case 'E': c.collapseAll(false); save(c); break;
            case 'c': case 'C': c.collapseAll(true); save(c); break;
            case 'a': case 'A': app.pauseAll = !app.pauseAll; app.apply(); break;
            default: break;
            }
        }
        if (Clock::now() >= nextPoll) {
            nextPoll = Clock::now() + std::chrono::seconds(1);
            std::vector<std::string> w;
            if (app.pollReload(w)) { warn(w); dirty = true; }
        }
        const uint64_t version = app.monitor.version();
        if (version != seen) { seen = version; dirty = true; }
        int w, h;
        term.size(w, h);
        if (w != width || h != height) { width = w; height = h; shown.clear(); dirty = true; }
        if (!dirty) continue;
        dirty = false;
        rebuild();
        s.paused = app.pauseAll;
        const auto lines = help ? renderHelp(width, height, style) : renderFrame(v, app.cfg, s, width, height, style);
        std::string text = shown.empty() ? "\x1b[2J" : "";
        for (size_t i = 0; i < lines.size(); ++i)
            if (i >= shown.size() || shown[i] != lines[i]) text += "\x1b[" + std::to_string(i + 1) + ";1H" + lines[i];
        term.write(text);
        shown = lines;
    }
    app.saveOnExit();
    return 0;
}

} // namespace pm
