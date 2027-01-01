/**
 * @file src/cli/tui_main.cpp
 * @brief Main screen of the text interface: tiles, host list, keys, mouse and menu.
 */
#include "tui.h"
#include "../core/version.h"
#include <algorithm>
#include <ftxui/component/app.hpp>
#include <ftxui/component/loop.hpp>
#include <ftxui/component/mouse.hpp>
#include <ftxui/screen/terminal.hpp>
#include <thread>

namespace pm {

using Clock = std::chrono::steady_clock;   ///< Clock for polling and double clicks.
constexpr int kMinWidth = 24;              ///< Narrowest screen that is drawn.
constexpr int kMinHeight = 7;              ///< Lowest screen that is drawn.
constexpr auto kDoubleClick = std::chrono::milliseconds(500);   ///< Longest time between two clicks of a double click.

/**
 * @brief Draws text on the color of a state.
 *
 * @param[in] cfg Settings that supply the colors.
 * @param[in] s State.
 * @param[in] text Text from fit() or clean().
 * @return The colored text.
 */
ft::Element stateText(const Config& cfg, State s, const std::string& text) {
    const Color bg = cfg.colors[size_t(s)], fg = textOn(bg);
    return ft::text(text) | ft::color(ft::Color::RGB(fg.r, fg.g, fg.b)) | ft::bgcolor(ft::Color::RGB(bg.r, bg.g, bg.b));
}

/**
 * @brief Creates the screen.
 *
 * @param[in] application Application with an open settings file.
 * @param[in] textStyle How to draw.
 * @param[in] onQuit Called when the user quits.
 */
Tui::Tui(App& application, const Style& textStyle, std::function<void()> onQuit)
    : app(application), style(textStyle),
      size([] { const auto d = ft::Terminal::Size(); return std::make_pair(d.dimx, d.dimy); }), quit_(std::move(onQuit)), view_(app.view(true)) {}

/** @brief Closes the dialogs. */
Tui::~Tui() { DetachAllChildren(); }

/**
 * @brief Gets the part of the screen that receives keys.
 *
 * @return The top dialog, or nullptr if none is open.
 */
ft::Component Tui::ActiveChild() { return dialogs_.empty() ? nullptr : dialogs_.back(); }

/**
 * @brief Tells FTXUI that the screen accepts keys.
 *
 * @return Always true.
 */
bool Tui::Focusable() const { return true; }

/**
 * @brief Opens a dialog on top of the others.
 *
 * @param[in] d Dialog.
 */
void Tui::open(std::shared_ptr<Dialog> d) {
    Add(d);
    dialogs_.push_back(std::move(d));
}

/**
 * @brief Closes the top dialog. It is destroyed later, because one of its buttons may still be running.
 */
void Tui::close() {
    if (dialogs_.empty()) return;
    dialogs_.back()->Detach();
    closed_.push_back(dialogs_.back());
    dialogs_.pop_back();
}

/**
 * @brief Shows a message with an OK button.
 *
 * @param[in] text Message.
 */
void Tui::message(const std::string& text) { open(messageDialog(*this, "PingMonster", {text})); }

/**
 * @brief Asks the user to confirm an action.
 *
 * @param[in] text Question.
 * @param[in] action Label of the button that confirms.
 * @param[in] then Runs if the user confirms.
 */
void Tui::confirm(const std::string& text, const std::string& action, std::function<void()> then) {
    open(confirmDialog(*this, text, action, std::move(then)));
}

/**
 * @brief Applies and saves new settings, and shows a message if saving fails.
 *
 * @param[in] c New settings.
 * @return True if they were saved.
 */
bool Tui::commit(const Config& c) {
    const std::string err = app.commit(c);
    if (!err.empty()) message(err);
    return err.empty();
}

/**
 * @brief Looks for new results and for outside changes to the settings file. Call several times a second.
 *
 * The file is not loaded again while a dialog is open.
 *
 * @return True if the screen must be drawn again.
 */
bool Tui::poll() {
    bool draw = false;
    for (size_t i = 0; i < dialogs_.size(); ++i) draw = dialogs_[i]->tick() || draw;
    if (dialogs_.empty() && Clock::now() >= nextReload_) {
        nextReload_ = Clock::now() + std::chrono::seconds(1);
        std::vector<std::string> w;
        if (app.pollReload(w)) {
            draw = true;
            if (!w.empty()) open(messageDialog(*this, "Settings file", w));
        }
    }
    return app.monitor.version() != seen_ || draw;
}

/**
 * @brief Gets what the selection stands for.
 *
 * @return The selected host or group; empty if there is none.
 */
Tui::Target Tui::target() const {
    Target t;
    const int tiles = int(view_.tiles.size()), row = selected_ - tiles;
    if (selected_ < tiles) t.host = view_.tiles[size_t(selected_)].hostId;
    else if (row < int(view_.rows.size())) {
        const Row& r = view_.rows[size_t(row)];
        t.host = r.hostId;
        t.isGroup = r.isGroup;
        t.group = r.group;
    }
    return t;
}

/**
 * @brief Reads the current state from the application. The selected item stays selected if it still exists.
 */
void Tui::rebuild() {
    const Target t = target();
    const std::string shape = view_.shape;
    seen_ = app.monitor.version();
    view_ = app.view(true);
    const int tiles = int(view_.tiles.size()), rows = int(view_.rows.size());
    if (view_.shape != shape) {
        for (int i = 0; i < tiles; ++i) if (t.host && view_.tiles[size_t(i)].hostId == t.host) selected_ = i;
        for (int i = 0; i < rows; ++i) {
            const Row& r = view_.rows[size_t(i)];
            if (t.isGroup ? r.isGroup && r.group == t.group : t.host && r.hostId == t.host) selected_ = tiles + i;
        }
    }
    selected_ = std::max(0, std::min(selected_, tiles + rows - 1));
}

/**
 * @brief Draws the screen and the open dialogs.
 *
 * @return The screen.
 */
ft::Element Tui::OnRender() {
    rebuild();
    const auto [width, height] = size();
    ft::Elements layers{drawMain(width, height)};
    for (auto& d : dialogs_) layers.push_back(d->Render() | ft::clear_under | ft::center);
    return ft::dbox(std::move(layers));
}

/**
 * @brief Draws the main screen.
 *
 * @param[in] width Screen width in columns.
 * @param[in] height Screen height in lines.
 * @return The screen.
 */
ft::Element Tui::drawMain(int width, int height) {
    const int tiles = int(view_.tiles.size()), rows = int(view_.rows.size());
    hits_.clear();
    page_ = columns_ = 1;
    if (width < kMinWidth || height < kMinHeight) return ft::text(fit("Window too small", width, style));
    ft::Elements out;
    const auto fitted = [&](const std::string& s, int w, bool right = false) { return ft::text(fit(s, w, style, right)); };

    const std::string flag = app.pauseAll ? " ALL PAUSED " : "";
    const std::string file = app.file().filename().u8string(), hint = width >= 60 ? "M menu  " : "";
    out.push_back(ft::hbox({fitted(" PingMonster  " + file, width - int(flag.size() + hint.size())), ft::text(hint), ft::text(flag) | ft::bold}) | ft::inverted);

    // Always-visible hosts: narrower tiles if there are many, so that they all fit above a short list.
    if (tiles) {
        const int room = height - 6;
        int count = 0;
        for (int tileMin : {30, 24, 18, 12}) {
            columns_ = std::max(1, width / tileMin);
            count = (tiles + columns_ - 1) / columns_;
            if (count <= room) break;
        }
        const int shown = std::min(count, room), w = width / columns_;
        for (int r = 0; r < shown; ++r) {
            ft::Elements line;
            for (int c = 0; c < columns_; ++c) {
                const int i = r * columns_ + c, tw = w - 1, left = tiles - i;
                if (left <= 0) break;
                if (r == shown - 1 && c == columns_ - 1 && left > 1) { line.push_back(fitted("+" + std::to_string(left) + " more", tw)); break; }
                const Tile& t = view_.tiles[size_t(i)];
                const bool on = i == selected_;
                const int sw = std::min(tw / 2, textWidth(t.status));
                ft::Element e = ft::hbox({stateText(app.cfg, t.state, on ? style.unicode ? "\xE2\x96\xBA" : ">" : " "),
                                          stateText(app.cfg, t.state, fit(t.name, tw - sw - 3, style)) | ft::bold,
                                          stateText(app.cfg, t.state, " " + fit(t.status, sw, style, true) + " ")});
                if (on && style.color == ColorMode::None) e = e | ft::inverted;
                line.push_back(e);
                line.push_back(ft::text(" "));
                hits_.push_back({c * w, c * w + tw, int(out.size()), i});
            }
            out.push_back(ft::hbox(std::move(line)));
        }
    }

    // Columns of the list. The less important ones disappear on a narrow screen.
    int cw[kColumns] = {0, 17, 9, width >= 100 ? 32 : 17, 11, 9};
    const auto fixed = [&] { int n = 0; for (int i = 1; i < kColumns; ++i) n += cw[i]; return n; };
    for (int drop : {5, 4, 3, 2}) if (width - fixed() < 20) cw[drop] = 0;
    if (width - fixed() < 8) cw[1] = width / 2;
    cw[0] = width - fixed();
    ft::Elements head;
    for (int i = 0; i < kColumns; ++i) if (cw[i]) head.push_back(fitted((i ? " " : "") + std::string(kColumnTitles[i]), cw[i]));
    out.push_back(ft::hbox(std::move(head)) | ft::underlined);

    page_ = std::max(1, height - int(out.size()) - 2);
    const int row = selected_ - tiles;
    if (row >= 0) top_ = std::max(row - page_ + 1, std::min(top_, row));
    if (row <= 1 && page_ > 1) top_ = 0;                       // shows the first heading again
    top_ = std::max(0, std::min(top_, rows - page_));
    for (int i = 0; i < page_; ++i) {
        const int k = top_ + i;
        if (k >= rows) {
            const bool none = !tiles && !rows && i == 1;
            out.push_back(fitted(none ? " No hosts yet. Press + to add one, or F to scan a subnet." : "", width));
            continue;
        }
        const Row& r = view_.rows[size_t(k)];
        const std::string arrow = style.unicode ? r.collapsed ? "\xE2\x96\xBA " : "\xE2\x96\xBC " : r.collapsed ? "> " : "v ";
        ft::Elements line;
        for (int c = 0; c < kColumns; ++c) {
            if (!cw[c]) continue;
            const std::string text = c ? r.cells[c] : (r.isGroup ? arrow : "    ") + r.cells[0];
            const bool state = c == 1 && !r.isGroup;
            ft::Element e = state ? stateText(app.cfg, r.state, fit(text, cw[c] - 1, style)) : fitted(text, cw[c] - (c ? 1 : 0));
            const bool mark = k == row;
            if (mark && (!state || style.color == ColorMode::None)) e = e | ft::inverted;
            if (c) line.push_back(mark ? ft::text(" ") | ft::inverted : ft::text(" "));
            line.push_back(e);
        }
        ft::Element e = ft::hbox(std::move(line));
        hits_.push_back({0, width, int(out.size()), tiles + k});
        out.push_back(r.isGroup ? e | ft::bold : e);
    }

    std::string summary = view_.summary;
    for (size_t p; (p = summary.find("   |   ")) != std::string::npos;) summary.replace(p, 7, " | ");
    out.push_back(fitted(" " + summary, width));
    const std::string keys = width >= 100 ? " M menu  + add  Enter edit/fold  Del remove  N ping  P pause  F scan  S settings  ? help  Q quit"
                                          : " M menu  + add  Enter edit  N ping  P pause  S settings  Q quit";
    out.push_back(fitted(note_.empty() ? keys : " " + note_, width) | ft::inverted);
    return ft::vbox(std::move(out));
}

/**
 * @brief Handles a key, a mouse action or a request to draw.
 *
 * @param[in] e Event.
 * @return True if the event was used.
 */
bool Tui::OnEvent(ft::Event e) {
    closed_.clear();                       // their handlers have finished by now
    if (e == ft::Event::CtrlC) { quit_(); return true; }
    if (!dialogs_.empty()) {
        const auto top = dialogs_.back();  // keeps it alive while it handles the event
        return top->OnEvent(std::move(e));
    }
    return e.is_mouse() ? onMouse(e) : onKey(e);
}

/**
 * @brief Handles a key on the main screen.
 *
 * @param[in] e Event.
 * @return True if the key has a use.
 */
bool Tui::onKey(const ft::Event& e) {
    if (e == ft::Event::Custom) return false;
    note_.clear();
    const int tiles = int(view_.tiles.size()), last = std::max(0, tiles + int(view_.rows.size()) - 1);
    const bool onTile = selected_ < tiles;
    const Target t = target();
    const auto go = [&](int to) { selected_ = std::max(0, std::min(to, last)); return true; };
    if (e == ft::Event::ArrowUp) return go(onTile ? selected_ < columns_ ? selected_ : selected_ - columns_ : selected_ - 1);
    if (e == ft::Event::ArrowDown) return go(!onTile ? selected_ + 1 : selected_ + columns_ < tiles ? selected_ + columns_ : tiles);
    if (e == ft::Event::PageUp) return go(selected_ - page_);
    if (e == ft::Event::PageDown) return go(selected_ + page_);
    if (e == ft::Event::Home) return go(0);
    if (e == ft::Event::End) return go(last);
    if (e == ft::Event::ArrowLeft) { if (onTile) go(selected_ - 1); else if (t.isGroup) setFold(t.group, true); return true; }
    if (e == ft::Event::ArrowRight) { if (onTile) go(std::min(selected_ + 1, tiles - 1)); else if (t.isGroup) setFold(t.group, false); return true; }
    if (e == ft::Event::Return) { activate(); return true; }
    if (e == ft::Event::Insert) { addHost(); return true; }
    if (e == ft::Event::Delete) { removeTarget(); return true; }
    if (e == ft::Event::F1) { help(); return true; }
    if (e == ft::Event::F5) { app.monitor.pingNow(); return true; }
    if (e == ft::Event::F10) { menu(); return true; }
    if (e == ft::Event::CtrlN) { scan(); return true; }
    if (e == ft::Event::CtrlO) { openFile(); return true; }
    if (e == ft::Event::CtrlS) { saveFile(); return true; }
    if (!e.is_character() || e.character().size() != 1) return false;
    switch (lower(e.character())[0]) {
    case 'q': quit_(); return true;
    case 'm': menu(); return true;
    case '?': case 'h': help(); return true;
    case ' ': if (t.isGroup) activate(); return true;
    case '+': case '=': addHost(); return true;
    case '-': removeTarget(); return true;
    case 'i': details(); return true;
    case 'n': pingTarget(); return true;
    case 'r': app.monitor.pingNow(); return true;
    case 'p': pauseTarget(); return true;
    case 'a': app.pauseAll = !app.pauseAll; app.apply(); return true;
    case 't': pinTarget(); return true;
    case 'e': foldAll(false); return true;
    case 'c': foldAll(true); return true;
    case 'f': scan(); return true;
    case 's': settings(); return true;
    case 'o': openFile(); return true;
    }
    return false;
}

/**
 * @brief Handles the mouse on the main screen: click to select, double-click to open, right-click for the menu.
 *
 * @param[in] e Mouse event.
 * @return True if the action has a use.
 */
bool Tui::onMouse(const ft::Event& e) {
    ft::Event copy = e;
    const ft::Mouse& m = copy.mouse();
    const int last = int(view_.tiles.size() + view_.rows.size()) - 1;
    if (m.button == ft::Mouse::WheelUp) { selected_ = std::max(0, selected_ - 1); return true; }
    if (m.button == ft::Mouse::WheelDown) { selected_ = std::max(0, std::min(last, selected_ + 1)); return true; }
    if (m.motion != ft::Mouse::Pressed || (m.button != ft::Mouse::Left && m.button != ft::Mouse::Right)) return false;
    if (m.y == 0) { menu(); return true; }
    for (auto& h : hits_) {
        if (m.y != h.y || m.x < h.x0 || m.x >= h.x1) continue;
        note_.clear();
        const bool again = selected_ == h.index && Clock::now() - lastClick_ < kDoubleClick;
        selected_ = h.index;
        lastClick_ = again ? Clock::time_point() : Clock::now();
        if (m.button == ft::Mouse::Right) menu();
        else if (again || (target().isGroup && m.x < 2)) activate();
        return true;
    }
    return false;
}

// ---- commands -----------------------------------------------------------------

/** @brief Folds or unfolds the selected group, or edits the selected host. */
void Tui::activate() {
    const Target t = target();
    if (t.isGroup) setFold(t.group, !app.cfg.isCollapsed(t.group));
    else if (t.host) editHost(t.host);
}

/**
 * @brief Folds or unfolds a group. This is saved with the next change or on exit.
 *
 * @param[in] group Group name; empty for the ungrouped hosts.
 * @param[in] collapsed True to fold.
 */
void Tui::setFold(const std::string& group, bool collapsed) { app.cfg.setCollapsed(group, collapsed); }

/**
 * @brief Folds or unfolds every group.
 *
 * @param[in] collapsed True to fold.
 */
void Tui::foldAll(bool collapsed) {
    Config c = app.cfg;
    c.collapseAll(collapsed);
    commit(c);
}

/** @brief Pings the selected host or group now. */
void Tui::pingTarget() {
    const Target t = target();
    if (t.host) app.monitor.pingNow(t.host);
    else if (t.isGroup) for (auto& h : app.cfg.hosts) if (h.group == t.group) app.monitor.pingNow(h.id);
}

/** @brief Pauses or resumes the selected host or group. */
void Tui::pauseTarget() {
    const Target t = target();
    Config c = app.cfg;
    if (Host* h = t.host ? c.findHost(t.host) : nullptr) h->enabled = !h->enabled;
    else if (Group* g = t.isGroup ? c.findGroup(t.group) : nullptr) g->enabled = !g->enabled;
    else return;
    commit(c);
}

/** @brief Moves the selected host to the always-visible tiles, or back to the list. */
void Tui::pinTarget() {
    Config c = app.cfg;
    Host* h = c.findHost(target().host);
    if (!h) return;
    h->pinned = !h->pinned;
    commit(c);
}

/** @brief Removes the selected host after asking. */
void Tui::removeTarget() {
    const int id = target().host;
    const Host* h = app.cfg.findHost(id);
    if (!h) return;
    confirm("Remove " + h->name + " from the list?", "Remove", [this, id] {
        Config c = app.cfg;
        c.removeHost(id);
        commit(c);
    });
}

/** @brief Opens the dialog to add a host. The group of the selection is filled in. */
void Tui::addHost() {
    Host h;
    h.interval = app.cfg.defaultInterval;
    const Target t = target();
    const Host* near = app.cfg.findHost(t.host);
    h.group = near ? near->group : t.group;
    open(hostDialog(*this, app.cfg, h, [this](const Host& added) {
        Config c = app.cfg;
        c.addHost(added);
        commit(c);
    }));
}

/**
 * @brief Opens the dialog to edit a host.
 *
 * @param[in] id Host id.
 */
void Tui::editHost(int id) {
    const Host* h = app.cfg.findHost(id);
    if (!h) return;
    open(hostDialog(*this, app.cfg, *h, [this, id](const Host& changed) {
        Config c = app.cfg;
        if (Host* old = c.findHost(id)) { *old = changed; commit(c); }
    }));
}

/**
 * @brief Opens the dialog to edit a group.
 *
 * @param[in] name Group name.
 */
void Tui::editGroup(const std::string& name) {
    const Group* g = app.cfg.findGroup(name);
    if (!g) return;
    open(groupDialog(*this, app.cfg, *g, [this, name](const Group& changed) {
        Config c = app.cfg;
        c.renameGroup(name, changed.name);
        if (Group* now = c.findGroup(changed.name)) { now->enabled = changed.enabled; commit(c); }
    }));
}

/** @brief Shows everything known about the selected host. */
void Tui::details() {
    const Host* h = app.cfg.findHost(target().host);
    if (!h) return;
    HostStatus s = app.monitor.snapshot()[h->id];
    std::vector<std::string> l{"Address:   " + h->address + (s.ip.empty() || s.ip == h->address ? "" : " (" + s.ip + ")"),
                               "Group:     " + (h->group.empty() ? "Ungrouped" : h->group), "State:     " + std::string(stateName(s.state))};
    if (!s.detail.empty()) l.push_back("           " + s.detail);
    if (s.ms >= 0) l.push_back("Response:  " + (s.ms < 1 ? "<1" : std::to_string(int(s.ms + 0.5))) + " ms");
    l.push_back("Interval:  " + std::to_string(h->interval) + " seconds");
    if (h->tcpPort) l.push_back("TCP port:  " + std::to_string(h->tcpPort));
    if (s.lastSeen) {
        char b[64];
        std::strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", std::localtime(&s.lastSeen));
        l.push_back("Last seen: " + std::string(b));
    }
    open(messageDialog(*this, h->name, l));
}

/** @brief Opens the menu with all commands that fit the selection. */
void Tui::menu() {
    using Item = std::pair<std::string, std::function<void()>>;
    auto items = std::make_shared<std::vector<Item>>();
    const auto add = [&](const std::string& label, const char* key, std::function<void()> run) {
        items->push_back({fit(label, 26, style) + key, std::move(run)});
    };
    const Target t = target();
    if (const Host* h = app.cfg.findHost(t.host)) {
        add("Edit " + h->name, "Enter", [this, id = t.host] { editHost(id); });
        add("Details", "I", [this] { details(); });
        add("Ping now", "N", [this] { pingTarget(); });
        add(h->enabled ? "Pause" : "Resume", "P", [this] { pauseTarget(); });
        add(h->pinned ? "Move to scrolling list" : "Always show", "T", [this] { pinTarget(); });
        add("Remove", "Del", [this] { removeTarget(); });
    } else if (const Group* g = t.isGroup ? app.cfg.findGroup(t.group) : nullptr) {
        add("Edit group " + g->name, "", [this, name = g->name] { editGroup(name); });
        add("Ping group now", "N", [this] { pingTarget(); });
        add(g->enabled ? "Pause group" : "Resume group", "P", [this] { pauseTarget(); });
    }
    add("Add host", "+", [this] { addHost(); });
    add("Scan subnet", "F", [this] { scan(); });
    add("Ping all now", "R", [this] { app.monitor.pingNow(); });
    add(app.pauseAll ? "Resume all" : "Pause all", "A", [this] { app.pauseAll = !app.pauseAll; app.apply(); });
    add("Expand all groups", "E", [this] { foldAll(false); });
    add("Collapse all groups", "C", [this] { foldAll(true); });
    add("Settings", "S", [this] { settings(); });
    add("Open settings file", "O", [this] { openFile(); });
    add("Save", "Ctrl+S", [this] { saveFile(); });
    add("Save as", "", [this] { saveFileAs(); });
    add("Help", "?", [this] { help(); });
    add("Quit", "Q", [this] { quit_(); });
    std::vector<std::string> labels;
    for (auto& i : *items) labels.push_back(i.first);
    open(pickDialog(*this, "Menu", labels, [items](int i) { (*items)[size_t(i)].second(); }));
}

/** @brief Shows the keys. */
void Tui::help() {
    open(messageDialog(*this, std::string("PingMonster ") + kVersion, {
        "Arrows, PgUp, PgDn    Select a host or group",
        "Enter                 Edit a host; fold a group",
        "+ or Ins, Del         Add or remove a host",
        "I                     Details of a host",
        "N, R                  Ping the selection; ping all",
        "P, A                  Pause the selection; pause all",
        "T                     Always show a host at the top",
        "E, C                  Expand or collapse all groups",
        "F                     Scan a subnet for hosts",
        "S                     Settings",
        "O, Ctrl+S             Open or save a settings file",
        "M or F10              Menu with all commands",
        "Q                     Quit",
        "",
        "In a window: Tab moves on, Space checks a box,",
        "Enter confirms and Esc closes. The mouse works too."}));
}

/** @brief Opens the subnet scan. */
void Tui::scan() { open(scanDialog(*this)); }

/** @brief Opens the Settings window. */
void Tui::settings() { open(settingsDialog(*this)); }

/** @brief Switches to another settings file chosen by the user. */
void Tui::openFile() {
    open(fileDialog(*this, false, [this](const std::filesystem::path& file) {
        std::vector<std::string> warnings;
        const std::string err = app.openOther(file, warnings);
        selected_ = top_ = 0;
        if (!err.empty()) message(err);
        else if (!warnings.empty()) open(messageDialog(*this, "Settings file", warnings));
    }));
}

/** @brief Saves the current settings file. Asks first if it was changed by another program. */
void Tui::saveFile() {
    const auto save = [this] {
        const std::string err = app.save();
        if (err.empty()) note_ = "Saved " + app.file().u8string();
        else message(err);
    };
    if (app.changedOnDisk()) confirm("The settings file was changed outside PingMonster. Replace it with the current settings?", "Replace", save);
    else save();
}

/** @brief Saves the settings under a name chosen by the user, and uses that file from now on. */
void Tui::saveFileAs() {
    open(fileDialog(*this, true, [this](const std::filesystem::path& file) {
        const std::string err = app.saveAs(file);
        if (err.empty()) note_ = "Saved " + app.file().u8string();
        else message(err);
    }));
}

/**
 * @brief Runs the text interface until the user quits.
 *
 * @param[in,out] app Application with an open settings file.
 * @param[in] warnings Problems found in the settings file.
 * @param[in] style How to draw.
 * @return Exit code of the program.
 */
int runTui(App& app, const std::vector<std::string>& warnings, const Style& style) {
    ft::App screen = ft::App::Fullscreen();
    screen.ForceHandleCtrlC(false);
    static const ft::Terminal::Color colors[] = {ft::Terminal::Palette1, ft::Terminal::Palette16, ft::Terminal::Palette256, ft::Terminal::TrueColor};
    ft::Terminal::SetColorSupport(colors[size_t(style.color)]);
    {
        auto ui = std::make_shared<Tui>(app, style, screen.ExitLoopClosure());
        if (!warnings.empty()) ui->open(messageDialog(*ui, "Settings file", warnings));
        ft::Loop loop(&screen, ui);
        for (int i = 0; !loop.HasQuitted(); ++i) {
            if (i % 5 == 0 && ui->poll()) screen.PostEvent(ft::Event::Custom);
            loop.RunOnce();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    const std::string err = app.saveOnExit();
    if (!err.empty()) std::fprintf(stderr, "pingmonster-cli: %s\n", clean(err).c_str());
    return err.empty() ? 0 : 2;
}

} // namespace pm
