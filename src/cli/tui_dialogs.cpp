/**
 * @file src/cli/tui_dialogs.cpp
 * @brief Dialog base class, its controls, and all dialogs of the text interface except Settings.
 */
#include "tui.h"
#include <algorithm>
#include <ftxui/component/component.hpp>
#include <ftxui/component/component_options.hpp>
#include <ftxui/component/mouse.hpp>

namespace pm {

using Clock = std::chrono::steady_clock;   ///< Clock for double clicks.

namespace {

/** @brief A push button or a check box. */
class Press : public ft::ComponentBase {
public:
    /**
     * @brief Creates the control.
     *
     * @param[in] text Label.
     * @param[in] box Value of a check box, or nullptr for a button.
     * @param[in] action Runs when it is pressed; may be empty.
     */
    Press(std::string text, bool* box, std::function<void()> action) : label_(std::move(text)), on_(box), run_(std::move(action)) {}

    /**
     * @brief Draws the control.
     *
     * @return The element, inverted while it has the focus.
     */
    ft::Element OnRender() override {
        const bool now = Focused();
        ft::Element e = ft::text(on_ ? std::string(*on_ ? "[x] " : "[ ] ") + label_ : "[ " + label_ + " ]");
        if (now) e = e | ft::inverted | ft::focus;
        return e | ft::reflect(box_);
    }

    /**
     * @brief Handles Enter, Space and clicks.
     *
     * @param[in] e Event.
     * @return True if the event was used.
     */
    bool OnEvent(ft::Event e) override {
        if (e.is_mouse()) {
            const ft::Mouse& m = e.mouse();
            if (m.button != ft::Mouse::Left || m.motion != ft::Mouse::Pressed || !box_.Contain(m.x, m.y)) return false;
            TakeFocus();
        } else if (e != ft::Event::Character(' ') && (on_ || e != ft::Event::Return)) return false;
        if (on_) *on_ = !*on_;
        if (run_) { const auto run = run_; run(); }            // the copy survives if this closes the dialog
        return true;
    }

    /**
     * @brief Tells FTXUI that the control accepts keys.
     *
     * @return Always true.
     */
    bool Focusable() const override { return true; }

private:
    std::string label_;                    ///< Label.
    bool* on_;                             ///< Value of a check box, or nullptr.
    std::function<void()> run_;            ///< Action.
    ft::Box box_;                          ///< Where the control was drawn.
};

} // namespace

/**
 * @brief Reads a whole number from a text field and checks its range.
 *
 * @param[in] text Entered text.
 * @param[in] lo Smallest valid value.
 * @param[in] hi Largest valid value.
 * @param[in] what Name of the field, used to begin the message.
 * @param[out] out Receives the value; unchanged on failure.
 * @return An empty string on success, otherwise a message for the user.
 */
std::string readNumber(const std::string& text, int lo, int hi, const std::string& what, int& out) {
    const std::string t = trim(text);
    if (!t.empty() && t.size() <= 9 && t.find_first_not_of("0123456789") == std::string::npos) {
        const int v = std::stoi(t);
        if (v >= lo && v <= hi) { out = v; return ""; }
    }
    return what + " must be a number from " + std::to_string(lo) + " to " + std::to_string(hi) + ".";
}

// ---- dialog -------------------------------------------------------------------

/**
 * @brief Creates an empty dialog.
 *
 * @param[in] owner Screen that will show it.
 * @param[in] heading Title.
 * @param[in] columns Preferred width; less is used on a narrow screen.
 */
Dialog::Dialog(Tui& owner, std::string heading, int columns) : ui(owner), title(std::move(heading)), width(columns) {}

/**
 * @brief Draws the dialog with its frame, error message and buttons.
 *
 * @return The dialog.
 */
ft::Element Dialog::OnRender() {
    const auto screen = ui.size();
    const int w = std::min(width, screen.first);
    ft::Elements all{body() | ft::yframe | ft::yflex};
    if (!error.empty()) all.push_back(ft::paragraph("! " + clean(error, ui.style.unicode)) | ft::bold);
    all.push_back(ft::text(""));
    all.push_back(buttonRow(buttons));
    ft::Element inner = ft::hbox({ft::text(" "), ft::vbox(std::move(all)) | ft::xflex, ft::text(" ")});
    const std::string name = " " + fit(title, std::min(textWidth(clean(title, ui.style.unicode)), std::max(1, w - 6)), ui.style) + " ";
    ft::Element e = ui.style.unicode
        ? ft::window(ft::text(name) | ft::bold, inner, ft::LIGHT)
        : ft::vbox({ft::text(fit(name, w, ui.style)) | ft::inverted, inner, ft::text(std::string(size_t(w), '-'))});
    return e | ft::size(ft::WIDTH, ft::EQUAL, w) | ft::size(ft::HEIGHT, ft::LESS_THAN, screen.second);
}

/**
 * @brief Handles a key or mouse action: the focused field first, then moving between fields and closing.
 *
 * @param[in] e Event.
 * @return Always true for keys, so that nothing reaches the screen below.
 */
bool Dialog::OnEvent(ft::Event e) {
    if (e == ft::Event::Custom) return false;
    if (e.is_mouse()) {
        const auto all = fields;           // a click can change the list
        for (auto& f : all) if (f->OnEvent(e)) return true;
        return true;
    }
    if (e == ft::Event::Escape) { ui.close(); return true; }
    if (e.is_character() || e == ft::Event::Backspace || e == ft::Event::Delete) error.clear();      // the entries are being corrected
    if (fields.empty()) return true;
    const size_t n = fields.size();
    const auto next = [&] { focused = (focused + 1) % n; };
    const auto back = [&] { focused = (focused + n - 1) % n; };
    if (e == ft::Event::Tab) { next(); return true; }
    if (e == ft::Event::TabReverse) { back(); return true; }
    const ft::Component now = fields[std::min(focused, n - 1)];
    if (e == ft::Event::Return && std::find(inputs.begin(), inputs.end(), now) != inputs.end()) { accept(); return true; }
    if (now->OnEvent(e)) return true;
    if (e == ft::Event::Return) accept();
    if (e == ft::Event::ArrowDown || e == ft::Event::ArrowRight) next();
    else if (e == ft::Event::ArrowUp || e == ft::Event::ArrowLeft) back();
    return true;
}

/**
 * @brief Gets the field that receives keys.
 *
 * @return The focused field, or nullptr if there are none.
 */
ft::Component Dialog::ActiveChild() { return focused < fields.size() ? fields[focused] : nullptr; }

/**
 * @brief Gives a field the focus, for example after a click.
 *
 * @param[in] child Field.
 */
void Dialog::SetActiveChild(ft::ComponentBase* child) {
    for (size_t i = 0; i < fields.size(); ++i) if (fields[i].get() == child) focused = i;
}

/**
 * @brief Tells FTXUI that the dialog accepts keys.
 *
 * @return Always true.
 */
bool Dialog::Focusable() const { return true; }

/**
 * @brief Adds a field at the end of the order.
 *
 * @param[in] c Field.
 * @return The same field.
 */
ft::Component Dialog::field(ft::Component c) {
    Add(c);
    fields.push_back(c);
    return c;
}

/**
 * @brief Adds a text field.
 *
 * @param[in,out] text Text to edit; must outlive the dialog.
 * @param[in] hint Text shown while the field is empty.
 * @return The field.
 */
ft::Component Dialog::input(std::string* text, const std::string& hint) {
    ft::InputOption o;
    o.content = text;
    o.placeholder = hint;
    o.multiline = false;
    o.cursor_position = int(text->size());
    const bool gray = ui.style.color != ColorMode::None;
    o.transform = [gray](ft::InputState s) {
        ft::Element e = s.is_placeholder ? gray ? s.element | ft::color(ft::Color::GrayDark) : s.element | ft::dim : s.element;
        ft::Element left = ft::text("["), right = ft::text("]");
        if (s.focused) { left = left | ft::inverted; right = right | ft::inverted; }
        return ft::hbox({left, e | ft::xflex, right});
    };
    ft::Component c = field(ft::Input(o));
    inputs.push_back(c);
    return c;
}

/**
 * @brief Adds a check box.
 *
 * @param[in] label Label.
 * @param[in,out] on Value; must outlive the dialog.
 * @param[in] changed Runs after each change; may be empty.
 * @return The check box.
 */
ft::Component Dialog::check(const std::string& label, bool* on, std::function<void()> changed) {
    return field(std::make_shared<Press>(label, on, std::move(changed)));
}

/**
 * @brief Adds a button. Buttons to be shown at the bottom must also be added to Dialog::buttons.
 *
 * @param[in] label Label.
 * @param[in] run Action.
 * @return The button.
 */
ft::Component Dialog::button(const std::string& label, std::function<void()> run) {
    return field(std::make_shared<Press>(label, nullptr, std::move(run)));
}

/**
 * @brief Draws a labeled field.
 *
 * @param[in] label Label.
 * @param[in] c Field.
 * @param[in] unit Text after the field; if empty, the field fills the line.
 * @return The line.
 */
ft::Element Dialog::row(const std::string& label, const ft::Component& c, const std::string& unit) const {
    const int room = std::min(width, ui.size().first), lw = room >= 60 ? 19 : 11;
    ft::Element f = unit.empty() ? c->Render() | ft::xflex : c->Render() | ft::size(ft::WIDTH, ft::EQUAL, 9);
    return ft::hbox({ft::text(fit(label, lw, ui.style)), f, ft::text(unit.empty() ? "" : " " + unit)});
}

/**
 * @brief Draws a line of text.
 *
 * @param[in] text Text; made safe to print.
 * @return The line.
 */
ft::Element Dialog::line(const std::string& text) const { return ft::text(clean(text, ui.style.unicode)); }

/**
 * @brief Gets the space inside the frame.
 *
 * @return Width in columns.
 */
int Dialog::inner() const { return std::max(1, std::min(width, ui.size().first) - (ui.style.unicode ? 4 : 2)); }

/**
 * @brief Draws buttons side by side, on more lines if needed.
 *
 * @param[in] list Buttons.
 * @return The buttons.
 */
ft::Element Dialog::buttonRow(const std::vector<ft::Component>& list) const {
    ft::Elements all;
    for (auto& b : list) all.push_back(ft::hbox({b->Render(), ft::text(" ")}));
    return ft::hflow(std::move(all));
}

/**
 * @brief Moves the focus to a field.
 *
 * @param[in] c Field.
 */
void Dialog::focus(const ft::Component& c) { SetActiveChild(c.get()); }

/**
 * @brief Tests whether a field has the focus.
 *
 * @param[in] c Field.
 * @return True if it is the focused field of the dialog.
 */
bool Dialog::has(const ft::Component& c) const { return focused < fields.size() && fields[focused] == c; }

// ---- list ---------------------------------------------------------------------

/**
 * @brief Creates a list.
 *
 * @param[in] itemCount Gets the number of items.
 * @param[in] drawItem Draws an item.
 * @param[in] lines Number of lines to show.
 */
ListBox::ListBox(std::function<int()> itemCount, DrawFn drawItem, int lines) : height(lines), count_(std::move(itemCount)), draw_(std::move(drawItem)) {}

/**
 * @brief Draws the visible items.
 *
 * @return The list.
 */
ft::Element ListBox::OnRender() {
    const int n = count_();
    selected = std::max(0, std::min(selected, n - 1));
    top_ = std::max(selected - height + 1, std::min(top_, selected));
    top_ = std::max(0, std::min(top_, n - height));
    ft::Elements out;
    for (int i = top_; i < top_ + height; ++i) {
        if (i >= n) { out.push_back(ft::text("")); continue; }
        const bool on = i == selected, now = on && Focused();
        const std::string more = i == top_ && top_ > 0 ? "^" : i == top_ + height - 1 && i < n - 1 ? "v" : " ";     // there is more to scroll
        ft::Element e = ft::hbox({ft::text(on ? ">" : " "), draw_(i, std::max(1, width - 2)), ft::text(more)});
        out.push_back(now ? e | ft::inverted : e);
    }
    ft::Element e = ft::vbox(std::move(out)) | ft::size(ft::HEIGHT, ft::EQUAL, height) | ft::size(ft::WIDTH, ft::EQUAL, width) | ft::reflect(box_);
    return Focused() ? e | ft::focus : e;
}

/**
 * @brief Handles keys that move the selection, and the mouse.
 *
 * @param[in] e Event.
 * @return True if the event was used. Up on the first item and Down on the last are not, so that the focus moves on.
 */
bool ListBox::OnEvent(ft::Event e) {
    const int n = count_();
    const auto go = [&](int to) { const int old = selected; selected = std::max(0, std::min(to, n - 1)); return selected != old; };
    if (e.is_mouse()) {
        const ft::Mouse& m = e.mouse();
        if (!box_.Contain(m.x, m.y)) return false;
        if (m.button == ft::Mouse::WheelUp) { go(selected - 1); return true; }
        if (m.button == ft::Mouse::WheelDown) { go(selected + 1); return true; }
        if (m.button != ft::Mouse::Left || m.motion != ft::Mouse::Pressed) return false;
        TakeFocus();
        const int i = top_ + m.y - box_.y_min;
        if (i >= n) return true;
        const bool again = i == selected && Clock::now() - lastClick_ < std::chrono::milliseconds(500);
        selected = i;
        lastClick_ = again ? Clock::time_point() : Clock::now();
        if (again && enter) { const auto run = enter; run(); }
        return true;
    }
    if (e == ft::Event::ArrowUp) return go(selected - 1);
    if (e == ft::Event::ArrowDown) return go(selected + 1);
    if (e == ft::Event::PageUp) { go(selected - height); return true; }
    if (e == ft::Event::PageDown) { go(selected + height); return true; }
    if (e == ft::Event::Home) { go(0); return true; }
    if (e == ft::Event::End) { go(n - 1); return true; }
    if (e == ft::Event::Return && enter && n) { const auto run = enter; run(); return true; }
    return key && key(e);
}

/**
 * @brief Tells FTXUI that the list accepts keys.
 *
 * @return Always true.
 */
bool ListBox::Focusable() const { return true; }

// ---- simple dialogs -----------------------------------------------------------

namespace {

/** @brief Shows lines of text, with OK or a choice. */
class TextDialog : public Dialog {
public:
    /**
     * @brief Creates the dialog.
     *
     * @param[in] owner Screen.
     * @param[in] heading Title.
     * @param[in] text Lines to show.
     * @param[in] action Label of the confirming button; empty for a message with only OK.
     * @param[in] then Runs on confirmation.
     */
    TextDialog(Tui& owner, const std::string& heading, std::vector<std::string> text, const std::string& action, std::function<void()> then)
        : Dialog(owner, heading, 60), lines_(std::move(text)) {
        if (action.empty()) buttons.push_back(button("OK", [this] { ui.close(); }));
        else {
            buttons.push_back(button("Cancel", [this] { ui.close(); }));
            buttons.push_back(button(action, [this, then] { const auto run = then; ui.close(); run(); }));
        }
    }

private:
    /**
     * @brief Draws the text.
     *
     * @return The text; lines with extra spaces keep them, others are wrapped.
     */
    ft::Element body() override {
        ft::Elements all;
        for (auto& l : lines_) all.push_back(l.empty() || l.find("  ") != std::string::npos ? line(l) : ft::paragraph(clean(l, ui.style.unicode)));
        return ft::vbox(std::move(all));
    }
    std::vector<std::string> lines_;       ///< Lines to show.
};

/** @brief Lets the user choose from a list. */
class PickDialog : public Dialog {
public:
    /**
     * @brief Creates the dialog.
     *
     * @param[in] owner Screen.
     * @param[in] heading Title.
     * @param[in] items Items to choose from.
     * @param[in] then Runs with the index of the chosen item.
     */
    PickDialog(Tui& owner, const std::string& heading, std::vector<std::string> items, std::function<void(int)> then)
        : Dialog(owner, heading, 42), items_(std::move(items)) {
        for (auto& i : items_) width = std::max(width, std::min(76, textWidth(clean(i)) + 8));
        list_ = std::make_shared<ListBox>([this] { return int(items_.size()); }, [this](int i, int w) { return ft::text(fit(items_[size_t(i)], w, ui.style)); }, 5);
        list_->enter = [this, then] { const int i = list_->selected; const auto run = then; ui.close(); run(i); };
        field(list_);
        buttons.push_back(button("Cancel", [this] { ui.close(); }));
    }

private:
    /**
     * @brief Draws the list, as high as the screen allows.
     *
     * @return The list.
     */
    ft::Element body() override {
        list_->height = std::max(1, std::min(int(items_.size()), ui.size().second - 4));
        list_->width = inner();
        return list_->Render();
    }
    std::vector<std::string> items_;       ///< Items.
    std::shared_ptr<ListBox> list_;        ///< List of the items.
};

// ---- host, group and file -------------------------------------------------------

/** @brief Adds or edits a host. */
class HostDialog : public Dialog {
public:
    /**
     * @brief Creates the dialog.
     *
     * @param[in] owner Screen.
     * @param[in] cfg Settings that supply the groups.
     * @param[in] h Host to edit; an empty address means a new host.
     * @param[in] then Runs with the edited host.
     */
    HostDialog(Tui& owner, const Config& cfg, const Host& h, std::function<void(const Host&)> then)
        : Dialog(owner, h.address.empty() ? "Add host" : "Edit host", 66), host_(h), then_(std::move(then)),
          name_(h.name), address_(h.address), group_(h.group), interval_(std::to_string(h.interval)), port_(std::to_string(h.tcpPort)) {
        for (auto& g : cfg.groups) groups_.push_back(g.name);
        nameField_ = input(&name_, "Living Room TV");
        addressField_ = input(&address_, "192.168.1.20 or tv.local");
        groupField_ = input(&group_, "Ungrouped");
        choose_ = button("Choose", [this] {
            std::vector<std::string> items{"(Ungrouped)"};
            items.insert(items.end(), groups_.begin(), groups_.end());
            ui.open(pickDialog(ui, "Group", items, [this](int i) { group_ = i ? groups_[size_t(i - 1)] : ""; focus(intervalField_); }));
        });
        intervalField_ = input(&interval_);
        portField_ = input(&port_);
        pinned_ = check("Always show, above the scrolling list", &host_.pinned);
        enabled_ = check("Ping this host", &host_.enabled);
        buttons.push_back(button("OK", [this] { accept(); }));
        buttons.push_back(button("Cancel", [this] { ui.close(); }));
    }

private:
    /**
     * @brief Draws the fields.
     *
     * @return The fields.
     */
    ft::Element body() override {
        return ft::vbox({row("Name", nameField_), row("Address", addressField_),
                         ft::hbox({row("Group", groupField_) | ft::xflex, ft::text(" "), choose_->Render()}),
                         row("Ping every", intervalField_, "seconds"), row("TCP port", portField_, "if a ping fails; 0 = none"),
                         pinned_->Render(), enabled_->Render()});
    }

    /** @brief Checks the entries and hands over the host. */
    void accept() override {
        Host h = host_;
        h.address = trim(address_);
        h.name = trim(name_).empty() ? h.address : trim(name_);
        h.group = trim(group_);
        error = checkAddress(h.address);
        if (!error.empty()) { focus(addressField_); return; }
        error = readNumber(interval_, kMinInterval, kMaxInterval, "The interval", h.interval);
        if (!error.empty()) { focus(intervalField_); return; }
        error = readNumber(port_, 0, 65535, "The TCP port", h.tcpPort);
        if (!error.empty()) { focus(portField_); return; }
        const auto run = then_;
        ui.close();
        run(h);
    }

    Host host_;                            ///< Host with the check box values.
    std::function<void(const Host&)> then_;   ///< Receives the result.
    std::string name_, address_, group_, interval_, port_;    ///< Texts of the fields.
    std::vector<std::string> groups_;      ///< Names of the existing groups.
    ft::Component nameField_, addressField_, groupField_, choose_, intervalField_, portField_, pinned_, enabled_;   ///< Fields.
};

/** @brief Adds or edits a group. */
class GroupDialog : public Dialog {
public:
    /**
     * @brief Creates the dialog.
     *
     * @param[in] owner Screen.
     * @param[in] cfg Settings, to reject duplicate names. Copied.
     * @param[in] g Group to edit; an empty name means a new group.
     * @param[in] then Runs with the edited group.
     */
    GroupDialog(Tui& owner, const Config& cfg, const Group& g, std::function<void(const Group&)> then)
        : Dialog(owner, g.name.empty() ? "Add group" : "Edit group", 54), group_(g), old_(g.name), name_(g.name), then_(std::move(then)) {
        for (auto& x : cfg.groups) names_.push_back(x.name);
        nameField_ = input(&name_, "TV Boxes");
        enabled_ = check("Ping hosts in this group", &group_.enabled);
        buttons.push_back(button("OK", [this] { accept(); }));
        buttons.push_back(button("Cancel", [this] { ui.close(); }));
    }

private:
    /**
     * @brief Draws the fields.
     *
     * @return The fields.
     */
    ft::Element body() override { return ft::vbox({row("Name", nameField_), enabled_->Render()}); }

    /** @brief Checks the name and hands over the group. */
    void accept() override {
        group_.name = trim(name_);
        const bool taken = !iequals(group_.name, old_) && std::any_of(names_.begin(), names_.end(), [&](const std::string& n) { return iequals(n, group_.name); });
        error = group_.name.empty() ? "Enter a name for the group." : taken ? "There is already a group with that name." : "";
        if (!error.empty()) { focus(nameField_); return; }
        const auto run = then_;
        const Group g = group_;
        ui.close();
        run(g);
    }

    Group group_;                          ///< Group with the check box value.
    std::string old_;                      ///< Name before editing.
    std::string name_;                     ///< Text of the name field.
    std::vector<std::string> names_;       ///< Names in use.
    std::function<void(const Group&)> then_;   ///< Receives the result.
    ft::Component nameField_, enabled_;    ///< Fields.
};

/** @brief Asks for a settings file to open or save. */
class FileDialog : public Dialog {
public:
    /**
     * @brief Creates the dialog.
     *
     * @param[in] owner Screen.
     * @param[in] saving True to choose a file to save to.
     * @param[in] then Runs with the path.
     */
    FileDialog(Tui& owner, bool saving, std::function<void(const std::filesystem::path&)> then)
        : Dialog(owner, saving ? "Save as" : "Open settings file", 72), saving_(saving), then_(std::move(then)) {
        folder_ = owner.app.file().parent_path();
        path_ = saving ? owner.app.file().u8string() : "";
        std::error_code ec;
        for (std::filesystem::directory_iterator i(folder_, ec), end; !ec && i != end; i.increment(ec))
            if (iequals(i->path().extension().u8string(), ".ini")) files_.push_back(i->path().filename().u8string());
        std::sort(files_.begin(), files_.end());
        pathField_ = input(&path_, "Path of an .ini file");
        list_ = std::make_shared<ListBox>([this] { return int(files_.size()); }, [this](int i, int w) { return ft::text(fit(files_[size_t(i)], w, ui.style)); }, 6);
        list_->enter = [this] { path_ = (folder_ / std::filesystem::u8path(files_[size_t(list_->selected)])).u8string(); accept(); };
        if (!files_.empty()) field(list_);
        buttons.push_back(button(saving ? "Save" : "Open", [this] { accept(); }));
        buttons.push_back(button("Cancel", [this] { ui.close(); }));
    }

private:
    /**
     * @brief Draws the path field and the files next to the current one.
     *
     * @return The contents.
     */
    ft::Element body() override {
        ft::Elements all{pathField_->Render()};
        if (!files_.empty()) {
            all.push_back(line("In " + folder_.u8string() + ":"));
            list_->width = inner();
            all.push_back(list_->Render());
        }
        return ft::vbox(std::move(all));
    }

    /** @brief Checks the path and hands it over. Asks before replacing a file. */
    void accept() override {
        error = trim(path_).empty() ? "Enter the path of a settings file." : "";
        if (!error.empty()) { focus(pathField_); return; }
        std::filesystem::path p = std::filesystem::u8path(trim(path_));
        if (p.is_relative()) p = folder_ / p;
        if (saving_ && !p.has_extension()) p += ".ini";
        const auto run = [this, then = then_, p] { ui.close(); then(p); };
        std::error_code ec;
        if (saving_ && p != ui.app.file() && std::filesystem::exists(p, ec)) ui.confirm(p.filename().u8string() + " already exists. Replace it?", "Replace", run);
        else run();
    }

    bool saving_;                          ///< True to save, false to open.
    std::function<void(const std::filesystem::path&)> then_;   ///< Receives the path.
    std::filesystem::path folder_;         ///< Folder of the current settings file.
    std::string path_;                     ///< Text of the path field.
    std::vector<std::string> files_;       ///< Settings files in the folder.
    ft::Component pathField_;              ///< Path field.
    std::shared_ptr<ListBox> list_;        ///< List of the files.
};

// ---- scan -----------------------------------------------------------------------

/** @brief Scans a subnet and adds the hosts found. */
class ScanDialog : public Dialog {
public:
    /**
     * @brief Creates the dialog.
     *
     * @param[in] owner Screen.
     */
    explicit ScanDialog(Tui& owner) : Dialog(owner, "Scan subnet", 72), nets_(localSubnets()) {
        if (!nets_.empty()) subnet_ = nets_[0];
        subnetField_ = input(&subnet_, "192.168.1.0/24");
        if (nets_.size() > 1) networks_ = button("Networks", [this] {
            ui.open(pickDialog(ui, "Networks of this computer", nets_, [this](int i) { subnet_ = nets_[size_t(i)]; focus(subnetField_); }));
        });
        scan_ = button("Scan", [this] { accept(); });
        stop_ = button("Stop", [this] { scanner_.stop(); stopped_ = true; tick(); });
        list_ = std::make_shared<ListBox>([this] { return int(state_.found.size()); }, [this](int i, int w) { return drawFound(i, w); }, 10);
        list_->key = [this](const ft::Event& e) { if (e != ft::Event::Character(' ')) return false; toggle(); return true; };
        list_->enter = [this] { toggle(); };
        field(list_);
        add_ = button("Add selected", [this] { addSelected(); });
        buttons = {add_, button("Close", [this] { ui.close(); })};
        fields.erase(std::find(fields.begin(), fields.end(), stop_));
    }

    /**
     * @brief Shows the progress of the scan.
     *
     * @return True while a scan is running.
     */
    bool tick() override {
        if (!started_ || (!state_.running && !stopped_)) return false;
        const bool was = state_.running;
        const size_t before = state_.found.size();
        const uint32_t ip = list_->selected < int(before) ? state_.found[size_t(list_->selected)].ip : 0;
        state_ = scanner_.progress();
        fresh_ = ui.app.newFirst(state_.found);
        if (state_.found.size() != before && has(list_))       // keep the cursor on the same host
            for (size_t i = 0; i < state_.found.size(); ++i) if (state_.found[i].ip == ip) list_->selected = int(i);
        if (was && !state_.running) {
            swap(stop_, scan_);
            if (fresh_ && has(scan_)) focus(list_);
        }
        return true;
    }

private:
    /**
     * @brief Shows one button in the place of another.
     *
     * @param[in] out Button to hide.
     * @param[in] in Button to show.
     */
    void swap(const ft::Component& out, const ft::Component& in) { std::replace(fields.begin(), fields.end(), out, in); }

    /** @brief Starts the scan. */
    void accept() override {
        if (state_.running) return;
        Subnet net;
        error = parseSubnet(trim(subnet_), net);
        if (!error.empty()) { focus(subnetField_); return; }
        skipped_.clear();
        list_->selected = 0;
        started_ = true;
        stopped_ = false;
        scanner_.start(net, ui.app.cfg.arpCheck);
        state_ = scanner_.progress();
        state_.running = true;             // even if it is over already, so that tick() still handles the results
        fresh_ = 0;
        focus(scan_);
        swap(scan_, stop_);
    }

    /** @brief Checks or unchecks the selected host. */
    void toggle() {
        const size_t i = size_t(list_->selected);
        if (i >= fresh_) return;           // already in the list
        const uint32_t ip = state_.found[i].ip;
        if (!skipped_.erase(ip)) skipped_.insert(ip);
    }

    /** @brief Adds the checked hosts and closes the dialog. */
    void addSelected() {
        std::vector<FoundHost> chosen;
        for (size_t i = 0; i < fresh_; ++i) if (!skipped_.count(state_.found[i].ip)) chosen.push_back(state_.found[i]);
        error = state_.running ? "Wait for the scan to finish, or stop it." : chosen.empty() ? "There are no new hosts to add." : "";
        if (!error.empty()) return;
        Config c = ui.app.cfg;
        addScanned(c, chosen);
        ui.close();
        ui.commit(c);
    }

    /**
     * @brief Draws a host that was found.
     *
     * @param[in] i Index.
     * @param[in] w Width in columns.
     * @return The line.
     */
    ft::Element drawFound(int i, int w) {
        const FoundHost& f = state_.found[size_t(i)];
        const bool isNew = size_t(i) < fresh_;
        const std::string box = !isNew ? "    " : skipped_.count(f.ip) ? "[ ] " : "[x] ";
        const int note = std::min(24, w / 3);
        return ft::text(box + fit(ipText(f.ip), 16, ui.style) + fit(f.name, w - 20 - note, ui.style) + fit(scanNote(f, isNew), note, ui.style));
    }

    /**
     * @brief Draws the dialog.
     *
     * @return The contents.
     */
    ft::Element body() override {
        ft::Elements first{row("Subnet", subnetField_) | ft::xflex, ft::text(" ")};
        if (networks_) { first.push_back(networks_->Render()); first.push_back(ft::text(" ")); }
        first.push_back((state_.running ? stop_ : scan_)->Render());
        const int w = std::max(1, inner() - 2);
        list_->width = inner();
        const int full = state_.total ? int(double(state_.done) / state_.total * w) : 0;
        list_->height = std::max(3, std::min(10, ui.size().second - 10));
        return ft::vbox({ft::hbox(std::move(first)),
                         ft::text("[" + std::string(size_t(full), '#') + std::string(size_t(w - full), ' ') + "]"),
                         line(started_ ? scanSummary(state_, fresh_, stopped_) : "Press Enter to scan. Space checks or unchecks a host."),
                         list_->Render(), line(std::string("Checked hosts are added to the group \"") + kScannedGroup + "\".")});
    }

    Scanner scanner_;                      ///< Performs the scan.
    ScanProgress state_;                   ///< Latest results, new hosts first.
    size_t fresh_ = 0;                     ///< Number of new hosts in the results.
    std::set<uint32_t> skipped_;           ///< New hosts that the user has unchecked.
    bool started_ = false;                 ///< True once a scan has been started.
    bool stopped_ = false;                 ///< True if the user stopped the scan.
    std::vector<std::string> nets_;        ///< Networks of this computer.
    std::string subnet_;                   ///< Text of the subnet field.
    ft::Component subnetField_, networks_, scan_, stop_, add_;    ///< Fields.
    std::shared_ptr<ListBox> list_;        ///< List of the hosts found.
};

} // namespace

/**
 * @brief Creates a message with an OK button.
 *
 * @param[in] ui Screen.
 * @param[in] title Title.
 * @param[in] lines Text.
 * @return The dialog.
 */
std::shared_ptr<Dialog> messageDialog(Tui& ui, const std::string& title, const std::vector<std::string>& lines) {
    return std::make_shared<TextDialog>(ui, title, lines, "", nullptr);
}

/**
 * @brief Creates a question. Cancel has the focus.
 *
 * @param[in] ui Screen.
 * @param[in] text Question.
 * @param[in] action Label of the button that confirms.
 * @param[in] then Runs if the user confirms.
 * @return The dialog.
 */
std::shared_ptr<Dialog> confirmDialog(Tui& ui, const std::string& text, const std::string& action, std::function<void()> then) {
    return std::make_shared<TextDialog>(ui, "PingMonster", std::vector<std::string>{text}, action, std::move(then));
}

/**
 * @brief Creates a list to choose from.
 *
 * @param[in] ui Screen.
 * @param[in] title Title.
 * @param[in] items Items.
 * @param[in] then Runs with the index of the chosen item, after the dialog has closed.
 * @return The dialog.
 */
std::shared_ptr<Dialog> pickDialog(Tui& ui, const std::string& title, const std::vector<std::string>& items, std::function<void(int)> then) {
    return std::make_shared<PickDialog>(ui, title, items, std::move(then));
}

/**
 * @brief Creates the dialog to add or edit a host.
 *
 * @param[in] ui Screen.
 * @param[in] cfg Settings that supply the groups.
 * @param[in] h Host; an empty address means a new host.
 * @param[in] then Runs with the edited host if the user chooses OK.
 * @return The dialog.
 */
std::shared_ptr<Dialog> hostDialog(Tui& ui, const Config& cfg, const Host& h, std::function<void(const Host&)> then) {
    return std::make_shared<HostDialog>(ui, cfg, h, std::move(then));
}

/**
 * @brief Creates the dialog to add or edit a group.
 *
 * @param[in] ui Screen.
 * @param[in] cfg Settings, to reject duplicate names.
 * @param[in] g Group; an empty name means a new group.
 * @param[in] then Runs with the edited group if the user chooses OK.
 * @return The dialog.
 */
std::shared_ptr<Dialog> groupDialog(Tui& ui, const Config& cfg, const Group& g, std::function<void(const Group&)> then) {
    return std::make_shared<GroupDialog>(ui, cfg, g, std::move(then));
}

/**
 * @brief Creates the dialog to choose a settings file.
 *
 * @param[in] ui Screen.
 * @param[in] saving True to choose a file to save to.
 * @param[in] then Runs with the path if the user chooses one.
 * @return The dialog.
 */
std::shared_ptr<Dialog> fileDialog(Tui& ui, bool saving, std::function<void(const std::filesystem::path&)> then) {
    return std::make_shared<FileDialog>(ui, saving, std::move(then));
}

/**
 * @brief Creates the subnet scan.
 *
 * @param[in] ui Screen.
 * @return The dialog.
 */
std::shared_ptr<Dialog> scanDialog(Tui& ui) { return std::make_shared<ScanDialog>(ui); }

} // namespace pm
