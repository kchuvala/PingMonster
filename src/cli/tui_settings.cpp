/**
 * @file src/cli/tui_settings.cpp
 * @brief Settings window of the text interface.
 */
#include "tui.h"
#include <algorithm>

namespace pm {

namespace {

/** @brief Edits the color of a state. */
class ColorDialog : public Dialog {
public:
    /**
     * @brief Creates the dialog.
     *
     * @param[in] owner Screen.
     * @param[in] s State.
     * @param[in] c Current color.
     * @param[in] then Runs with the chosen color.
     */
    ColorDialog(Tui& owner, State s, Color c, std::function<void(Color)> then)
        : Dialog(owner, std::string(stateName(s)) + " color", 46), state_(s), text_(colorHex(c)), then_(std::move(then)) {
        field_ = input(&text_, "#RRGGBB");
        list_ = std::make_shared<ListBox>([] { return int(std::size(kNamed)); }, [this](int i, int w) {
            Config show;
            show.colors[size_t(state_)] = kNamed[i].color;
            return ft::hbox({stateText(show, state_, " Sample "), ft::text(fit(std::string("  ") + kNamed[i].name, w - 8, ui.style))});
        }, 8);
        list_->enter = [this] { text_ = colorHex(kNamed[list_->selected].color); accept(); };
        list_->key = [this](const ft::Event& e) { if (e != ft::Event::Character(' ')) return false; text_ = colorHex(kNamed[list_->selected].color); return true; };
        field(list_);
        buttons = {button("OK", [this] { accept(); }), button("Default", [this] { text_ = colorHex(defaultColor(state_)); }), button("Cancel", [this] { ui.close(); })};
    }

private:
    /** @brief A color with a name. */
    struct Named {
        const char* name;                  ///< Name.
        Color color;                       ///< Color.
    };
    static constexpr Named kNamed[] = {
        {"Green", {0x2E, 0x8B, 0x57}}, {"Light green", {0x8B, 0xC3, 0x4A}}, {"Cyan", {0x00, 0xFF, 0xFF}}, {"Teal", {0x00, 0x89, 0x7B}},
        {"Blue", {0x1E, 0x66, 0xD0}}, {"Light blue", {0x5B, 0x8D, 0xB8}}, {"Purple", {0x8E, 0x44, 0xAD}}, {"Pink", {0xD8, 0x5A, 0x9A}},
        {"Red", {0xC6, 0x28, 0x28}}, {"Orange", {0xE6, 0x7E, 0x22}}, {"Yellow", {0xF4, 0xC4, 0x30}}, {"Brown", {0x5D, 0x40, 0x37}},
        {"Gray", {0x9E, 0x9E, 0x9E}}, {"Dark gray", {0x42, 0x42, 0x42}}, {"White", {0xFF, 0xFF, 0xFF}}, {"Black", {0x00, 0x00, 0x00}}};   ///< Colors to choose from.

    /**
     * @brief Draws the color field with a sample, and the named colors.
     *
     * @return The contents.
     */
    ft::Element body() override {
        Color c;
        Config show;
        const bool ok = parseColor(text_, c);
        if (ok) show.colors[size_t(state_)] = c;
        list_->height = std::max(2, std::min(8, ui.size().second - 7));
        list_->width = inner();
        return ft::vbox({ft::hbox({ft::text("Color "), field_->Render() | ft::size(ft::WIDTH, ft::EQUAL, 11), ft::text(" "),
                                   ok ? stateText(show, state_, std::string(" ") + stateName(state_) + " ") : ft::text("not valid")}),
                         list_->Render()});
    }

    /** @brief Checks the color and hands it over. */
    void accept() override {
        Color c;
        error = parseColor(text_, c) ? "" : "Enter a color as #RRGGBB, for example #2E8B57.";
        if (!error.empty()) { focus(field_); return; }
        const auto run = then_;
        ui.close();
        run(c);
    }

    State state_;                          ///< State whose color is edited.
    std::string text_;                     ///< Text of the color field.
    std::function<void(Color)> then_;      ///< Receives the result.
    ft::Component field_;                  ///< Color field.
    std::shared_ptr<ListBox> list_;        ///< List of the named colors.
};

/** @brief Tabs of the Settings window. */
class Tabs : public ft::ComponentBase {
public:
    /**
     * @brief Creates the tabs.
     *
     * @param[in] names Titles.
     * @param[in] onChange Runs when another tab is chosen.
     */
    Tabs(std::vector<std::string> names, std::function<void()> onChange) : names_(std::move(names)), changed_(std::move(onChange)), boxes_(names_.size()) {}

    /**
     * @brief Draws the titles.
     *
     * @return The titles; the current one is in brackets.
     */
    ft::Element OnRender() override {
        ft::Elements all;
        for (size_t i = 0; i < names_.size(); ++i) {
            const bool on = int(i) == selected;
            ft::Element e = ft::text(on ? "[" + names_[i] + "]" : " " + names_[i] + " ");
            if (on) e = e | ft::bold;
            if (on && Focused()) e = e | ft::inverted | ft::focus;
            all.push_back(e | ft::reflect(boxes_[i]));
            all.push_back(ft::text(" "));
        }
        return ft::hbox(std::move(all));
    }

    /**
     * @brief Handles Left, Right and clicks.
     *
     * @param[in] e Event.
     * @return True if the event was used.
     */
    bool OnEvent(ft::Event e) override {
        int to = selected;
        if (e.is_mouse()) {
            const ft::Mouse& m = e.mouse();
            if (m.button != ft::Mouse::Left || m.motion != ft::Mouse::Pressed) return false;
            to = -1;
            for (size_t i = 0; i < boxes_.size(); ++i) if (boxes_[i].Contain(m.x, m.y)) to = int(i);
            if (to < 0) return false;
            TakeFocus();
        } else if (e == ft::Event::ArrowLeft) to = std::max(0, selected - 1);
        else if (e == ft::Event::ArrowRight) to = std::min(int(names_.size()) - 1, selected + 1);
        else return false;
        if (to != selected) { selected = to; changed_(); }
        return true;
    }

    /**
     * @brief Tells FTXUI that the tabs accept keys.
     *
     * @return Always true.
     */
    bool Focusable() const override { return true; }

    int selected = 0;                      ///< Current tab.

private:
    std::vector<std::string> names_;       ///< Titles.
    std::function<void()> changed_;        ///< Runs when another tab is chosen.
    std::vector<ft::Box> boxes_;           ///< Where the titles were drawn.
};

/** @brief The Settings window. Changes are made to a copy until they are applied. */
class SettingsDialog : public Dialog {
public:
    /**
     * @brief Creates the window.
     *
     * @param[in] owner Screen.
     */
    explicit SettingsDialog(Tui& owner)
        : Dialog(owner, "Settings", 78), edit_(owner.app.cfg), interval_(std::to_string(edit_.defaultInterval)),
          timeout_(std::to_string(edit_.timeoutMs)), misses_(std::to_string(edit_.misses)), logFile_(edit_.logFile) {
        tabs_ = std::make_shared<Tabs>(std::vector<std::string>{"Hosts", "Groups", "Colors", "General"}, [this] { showTab(); });
        field(tabs_);

        hosts_ = std::make_shared<ListBox>([this] { return int(edit_.hosts.size()); }, [this](int i, int w) { return drawHost(i, w); }, 8);
        hosts_->enter = [this] { editHost(); };
        hosts_->key = [this](const ft::Event& e) {
            if (e == ft::Event::Character(' ')) { mark(); return true; }
            if (e == ft::Event::Insert || e == ft::Event::Character('+')) { addHost(); return true; }
            if (e == ft::Event::Delete || e == ft::Event::Character('-')) { removeHosts(); return true; }
            return false;
        };
        page_[0] = {field(hosts_), button("Add", [this] { addHost(); }), button("Edit", [this] { editHost(); }), button("Remove", [this] { removeHosts(); }),
                    button("Pause/Resume", [this] { toggle(&Host::enabled); }), button("Always show", [this] { toggle(&Host::pinned); }),
                    button("Up", [this] { moveHost(-1); }), button("Down", [this] { moveHost(1); })};

        groups_ = std::make_shared<ListBox>([this] { return int(edit_.groups.size()); }, [this](int i, int w) { return drawGroup(i, w); }, 8);
        groups_->enter = [this] { editGroup(); };
        groups_->key = [this](const ft::Event& e) {
            if (e == ft::Event::Insert || e == ft::Event::Character('+')) { addGroup(); return true; }
            if (e == ft::Event::Delete || e == ft::Event::Character('-')) { removeGroup(); return true; }
            return false;
        };
        page_[1] = {field(groups_), button("Add", [this] { addGroup(); }), button("Edit", [this] { editGroup(); }), button("Remove", [this] { removeGroup(); }),
                    button("Up", [this] { moveGroup(-1); }), button("Down", [this] { moveGroup(1); })};

        colors_ = std::make_shared<ListBox>([] { return kStateCount; }, [this](int i, int w) { return drawColor(i, w); }, kStateCount);
        colors_->enter = [this] { editColor(); };
        page_[2] = {field(colors_), button("Change", [this] { editColor(); }),
                    button("Restore defaults", [this] { for (int i = 0; i < kStateCount; ++i) edit_.colors[size_t(i)] = defaultColor(State(i)); })};

        page_[3] = {input(&interval_), input(&timeout_), input(&misses_), check("If a ping fails, try ARP (finds hosts that ignore pings)", &edit_.arpCheck),
                    check("Write a log of state changes and errors", &edit_.log), check("Also log every ping", &edit_.logPings),
                    input(&logFile_, clean(ui.app.logPath("").u8string(), ui.style.unicode))};

        buttons = {button("OK", [this] { apply([this] { ui.close(); }); }), button("Apply", [this] { apply([] {}); }), button("Cancel", [this] { ui.close(); })};
        showTab();
    }

private:
    /** @brief Makes only the fields of the current tab reachable. */
    void showTab() {
        error.clear();
        fields = {tabs_};
        const auto& p = page_[size_t(tabs_->selected)];
        fields.insert(fields.end(), p.begin(), p.end());
        fields.insert(fields.end(), buttons.begin(), buttons.end());
        focused = 0;
    }

    /**
     * @brief Draws the current tab.
     *
     * @return The contents.
     */
    ft::Element body() override {
        const auto& p = page_[size_t(tabs_->selected)];
        const int room = ui.size().second - 9;
        ft::Elements all{tabs_->Render(), ft::text("")};
        if (tabs_->selected == 3) {
            all.push_back(row("New hosts: every", p[0], "seconds"));
            all.push_back(row("Wait for a reply", p[1], "milliseconds"));
            all.push_back(row("Failed pings", p[2], "in a row before a host changes state"));
            for (int i = 3; i < 6; ++i) all.push_back(p[size_t(i)]->Render());
            all.push_back(ft::hbox({ft::text("Log file "), p[6]->Render() | ft::flex}));
            if (room > 9) all.push_back(ft::text(""));
            all.push_back(line("Settings file:"));
            all.push_back(ft::paragraph(clean(ui.app.file().u8string(), ui.style.unicode)));
            return ft::vbox(std::move(all));
        }
        ListBox& list = tabs_->selected == 0 ? *hosts_ : tabs_->selected == 1 ? *groups_ : *colors_;
        const int w = std::max(1, inner() - 2);
        list.width = inner();
        if (tabs_->selected == 0) all.push_back(ft::text(" " + hostLine("Name", "Address", "Group", "Every", "Shown", "Pinging", w)) | ft::underlined);
        if (tabs_->selected == 1) all.push_back(ft::text(" " + groupLine("Name", "Hosts", "Pinging", w)) | ft::underlined);
        list.height = std::max(3, std::min(tabs_->selected == 2 ? kStateCount : 12, room - 1));
        all.push_back(list.Render());
        if (tabs_->selected == 0) all.push_back(line(marked_.empty() ? "Space marks several hosts for the buttons below." : std::to_string(marked_.size()) + " marked."));
        all.push_back(buttonRow({p.begin() + 1, p.end()}));
        return ft::vbox(std::move(all));
    }

    /**
     * @brief Formats a line of the host list. Columns that do not fit are left out.
     *
     * @param[in] name Name, with its mark.
     * @param[in] address Address.
     * @param[in] group Group.
     * @param[in] every Interval.
     * @param[in] shown Whether it is always shown.
     * @param[in] ping Whether it is pinged.
     * @param[in] w Width in columns.
     * @return The line.
     */
    std::string hostLine(const std::string& name, const std::string& address, const std::string& group, const std::string& every,
                         const std::string& shown, const std::string& ping, int w) const {
        const bool wide = w >= 66;
        const int fixed = 17 + 8 + (wide ? 13 + 8 + 7 : 0);
        return fit(name, std::max(4, w - fixed), ui.style) + " " + fit(address, 16, ui.style) +
               (wide ? " " + fit(group, 12, ui.style) + " " + fit(every, 7, ui.style) + " " + fit(shown, 6, ui.style) : "") + " " + fit(ping, 7, ui.style);
    }

    /**
     * @brief Formats a line of the group list.
     *
     * @param[in] name Name.
     * @param[in] hosts Number of hosts.
     * @param[in] ping Whether it is pinged.
     * @param[in] w Width in columns.
     * @return The line.
     */
    std::string groupLine(const std::string& name, const std::string& hosts, const std::string& ping, int w) const {
        return fit(name, std::max(4, w - 16), ui.style) + " " + fit(hosts, 7, ui.style) + " " + fit(ping, 7, ui.style);
    }

    /**
     * @brief Draws a host.
     *
     * @param[in] i Index.
     * @param[in] w Width in columns.
     * @return The line.
     */
    ft::Element drawHost(int i, int w) {
        const Host& h = edit_.hosts[size_t(i)];
        const Group* g = h.group.empty() ? nullptr : edit_.findGroup(h.group);
        return ft::text(hostLine((marked_.count(h.id) ? "*" : " ") + h.name, h.address, h.group, std::to_string(h.interval) + " s", h.pinned ? "yes" : "",
                                 h.enabled && (!g || g->enabled) ? "on" : "paused", w));
    }

    /**
     * @brief Draws a group.
     *
     * @param[in] i Index.
     * @param[in] w Width in columns.
     * @return The line.
     */
    ft::Element drawGroup(int i, int w) {
        const Group& g = edit_.groups[size_t(i)];
        const auto n = std::count_if(edit_.hosts.begin(), edit_.hosts.end(), [&](const Host& h) { return h.group == g.name; });
        return ft::text(groupLine(g.name, std::to_string(n), g.enabled ? "on" : "paused", w));
    }

    /**
     * @brief Draws a color.
     *
     * @param[in] i State.
     * @param[in] w Width in columns.
     * @return The line.
     */
    ft::Element drawColor(int i, int w) {
        const State s = State(i);
        return ft::hbox({stateText(edit_, s, " " + fit(stateName(s), 17, ui.style)), ft::text("  " + colorHex(edit_.colors[size_t(i)]) + "  "),
                         ft::text(fit(stateHelp(s), std::max(0, w - 29), ui.style))});
    }

    /**
     * @brief Gets the hosts that a button acts on: the marked ones, or else the selected one.
     *
     * @return Host ids.
     */
    std::vector<int> targets() const {
        std::vector<int> ids;
        for (auto& h : edit_.hosts) if (marked_.count(h.id)) ids.push_back(h.id);
        if (ids.empty() && hosts_->selected < int(edit_.hosts.size())) ids.push_back(edit_.hosts[size_t(hosts_->selected)].id);
        return ids;
    }

    /**
     * @brief Selects a host in the list.
     *
     * @param[in] id Host id.
     */
    void select(int id) { for (size_t i = 0; i < edit_.hosts.size(); ++i) if (edit_.hosts[i].id == id) hosts_->selected = int(i); }

    /**
     * @brief Gets the selected group.
     *
     * @return Group name, or an empty string if there are no groups.
     */
    std::string group() const { return groups_->selected < int(edit_.groups.size()) ? edit_.groups[size_t(groups_->selected)].name : ""; }

    /** @brief Marks or unmarks the selected host and moves on. */
    void mark() {
        if (hosts_->selected >= int(edit_.hosts.size())) return;
        const int id = edit_.hosts[size_t(hosts_->selected)].id;
        if (!marked_.erase(id)) marked_.insert(id);
        ++hosts_->selected;
    }

    /** @brief Adds a host. */
    void addHost() {
        Host h;
        if (!readNumber(interval_, kMinInterval, kMaxInterval, "", h.interval).empty()) h.interval = edit_.defaultInterval;
        ui.open(hostDialog(ui, edit_, h, [this](const Host& x) { select(edit_.addHost(x)); }));
    }

    /** @brief Edits the selected host. */
    void editHost() {
        if (hosts_->selected >= int(edit_.hosts.size())) return;
        ui.open(hostDialog(ui, edit_, edit_.hosts[size_t(hosts_->selected)], [this](const Host& x) {
            if (Host* h = edit_.findHost(x.id)) { *h = x; edit_.normalize(); select(x.id); }
        }));
    }

    /** @brief Removes the marked or selected hosts. */
    void removeHosts() {
        for (int id : targets()) edit_.removeHost(id);
        marked_.clear();
    }

    /**
     * @brief Switches a flag of the marked or selected hosts. If they differ, all are switched on first.
     *
     * @param[in] flag Flag to switch.
     */
    void toggle(bool Host::*flag) {
        const auto ids = targets();
        const bool all = std::all_of(ids.begin(), ids.end(), [&](int id) { return edit_.findHost(id)->*flag; });
        for (int id : ids) edit_.findHost(id)->*flag = !all;
    }

    /**
     * @brief Moves the selected host within its group.
     *
     * @param[in] dir -1 for up, 1 for down.
     */
    void moveHost(int dir) {
        if (hosts_->selected >= int(edit_.hosts.size())) return;
        const int id = edit_.hosts[size_t(hosts_->selected)].id;
        if (edit_.moveHost(id, dir)) select(id);
    }

    /** @brief Adds a group. */
    void addGroup() {
        ui.open(groupDialog(ui, edit_, Group(), [this](const Group& g) { edit_.groups.push_back(g); groups_->selected = int(edit_.groups.size()) - 1; }));
    }

    /** @brief Edits the selected group. */
    void editGroup() {
        const std::string name = group();
        const Group* g = edit_.findGroup(name);
        if (!g) return;
        ui.open(groupDialog(ui, edit_, *g, [this, name](const Group& x) {
            edit_.renameGroup(name, x.name);
            if (Group* now = edit_.findGroup(x.name)) now->enabled = x.enabled;
        }));
    }

    /** @brief Removes the selected group. Asks first if it has hosts. */
    void removeGroup() {
        const std::string name = group();
        if (name.empty()) return;
        const auto remove = [this, name] { edit_.removeGroup(name); };
        if (std::any_of(edit_.hosts.begin(), edit_.hosts.end(), [&](const Host& h) { return h.group == name; }))
            ui.confirm("Remove the group " + name + "? Its hosts are kept and become ungrouped.", "Remove", remove);
        else remove();
    }

    /**
     * @brief Moves the selected group.
     *
     * @param[in] dir -1 for up, 1 for down.
     */
    void moveGroup(int dir) { if (edit_.moveGroup(group(), dir)) groups_->selected += dir; }

    /** @brief Edits the selected color. */
    void editColor() {
        const size_t i = size_t(colors_->selected);
        ui.open(std::make_shared<ColorDialog>(ui, State(i), edit_.colors[i], [this, i](Color c) { edit_.colors[i] = c; }));
    }

    /** @brief Applies the settings and closes the window when Enter is pressed in a text field. */
    void accept() override { apply([this] { ui.close(); }); }

    /**
     * @brief Checks, applies and saves the settings. Asks first if the file was changed by another program.
     *
     * @param[in] then Runs after the settings have been applied.
     */
    void apply(const std::function<void()>& then) {
        std::string why = readNumber(interval_, kMinInterval, kMaxInterval, "The interval for new hosts", edit_.defaultInterval);
        if (why.empty()) why = readNumber(timeout_, kMinTimeout, kMaxTimeout, "The reply time", edit_.timeoutMs);
        if (why.empty()) why = readNumber(misses_, kMinMisses, kMaxMisses, "The number of failed pings", edit_.misses);
        if (!why.empty()) {
            if (tabs_->selected != 3) { tabs_->selected = 3; showTab(); }
            error = why;
            return;
        }
        edit_.logFile = trim(logFile_);
        error.clear();
        const auto save = [this, then] {
            const std::string err = ui.app.commit(edit_);
            then();
            if (!err.empty()) ui.message(err);
        };
        if (ui.app.changedOnDisk())
            ui.confirm("The settings file was changed outside PingMonster while Settings was open. Replace it with the settings shown here?", "Replace", save);
        else save();
    }

    Config edit_;                          ///< Edited copy of the settings.
    std::string interval_, timeout_, misses_;    ///< Texts of the number fields.
    std::string logFile_;                  ///< Text of the log file field.
    std::set<int> marked_;                 ///< Ids of the marked hosts.
    std::shared_ptr<Tabs> tabs_;           ///< Tabs.
    std::shared_ptr<ListBox> hosts_, groups_, colors_;    ///< Lists.
    std::vector<ft::Component> page_[4];   ///< Fields of each tab.
};

} // namespace

/**
 * @brief Creates the Settings window.
 *
 * @param[in] ui Screen.
 * @return The window.
 */
std::shared_ptr<Dialog> settingsDialog(Tui& ui) { return std::make_shared<SettingsDialog>(ui); }

} // namespace pm
