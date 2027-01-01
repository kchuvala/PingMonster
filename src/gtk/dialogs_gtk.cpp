/**
 * @file src/gtk/dialogs_gtk.cpp
 * @brief Linux dialogs: add and edit hosts and groups, and the Settings window.
 */
#include "ui.h"
#include <set>

using namespace pm;

/**
 * @brief Shows a message and waits for the user to close it.
 *
 * @param[in] parent Window to appear over.
 * @param[in] type Kind of message, which selects the icon.
 * @param[in] text Message text in UTF-8.
 */
void message(GtkWindow* parent, GtkMessageType type, const std::string& text) {
    GtkWidget* d = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, type, GTK_BUTTONS_OK, "%s", text.c_str());
    gtk_window_set_title(GTK_WINDOW(d), "PingMonster");
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

/**
 * @brief Asks the user to confirm an action.
 *
 * Cancel is the default.
 *
 * @param[in] parent Window to appear over.
 * @param[in] text Question in UTF-8.
 * @param[in] action Label of the button that confirms.
 * @return True if the user confirmed.
 */
bool confirm(GtkWindow* parent, const std::string& text, const char* action) {
    GtkWidget* d = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", text.c_str());
    gtk_window_set_title(GTK_WINDOW(d), "PingMonster");
    gtk_dialog_add_buttons(GTK_DIALOG(d), "Cancel", GTK_RESPONSE_CANCEL, action, GTK_RESPONSE_OK, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_CANCEL);
    bool ok = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK;
    gtk_widget_destroy(d);
    return ok;
}

/**
 * @brief Connects a signal without extra arguments to a C++ callable.
 *
 * The callable is copied to the heap and deleted when the signal is disconnected.
 *
 * @param[in] w Widget that emits the signal.
 * @param[in] signal Signal name. Its handler type must be void (widget, user_data).
 * @param[in] fn Function to call.
 */
void onSignal(GtkWidget* w, const char* signal, std::function<void()> fn) {
    auto* f = new std::function<void()>(std::move(fn));
    g_signal_connect_data(w, signal, G_CALLBACK(+[](GtkWidget*, gpointer p) { (*static_cast<std::function<void()>*>(p))(); }),
                          f, +[](gpointer p, GClosure*) { delete static_cast<std::function<void()>*>(p); }, GConnectFlags(0));
}

/**
 * @brief Gets the font of the host list, with the system font filling in what is not set.
 *
 * @param[in] cfg Settings.
 * @return New font description; the caller frees it with pango_font_description_free().
 */
PangoFontDescription* listFontOf(const Config& cfg) {
    char* name = nullptr;
    g_object_get(gtk_settings_get_default(), "gtk-font-name", &name, nullptr);
    PangoFontDescription* f = pango_font_description_from_string(name ? name : "Sans 10");
    g_free(name);
    if (pango_font_description_get_size(f) <= 0 || pango_font_description_get_size_is_absolute(f))
        pango_font_description_set_size(f, 10 * PANGO_SCALE);
    if (!cfg.listFont.empty()) pango_font_description_set_family(f, cfg.listFont.c_str());
    if (cfg.listFontSize) pango_font_description_set_size(f, cfg.listFontSize * PANGO_SCALE);
    if (cfg.listFontBold) pango_font_description_set_weight(f, PANGO_WEIGHT_BOLD);
    if (cfg.listFontItalic) pango_font_description_set_style(f, PANGO_STYLE_ITALIC);
    return f;
}

/**
 * @brief Gets the size of the system font.
 *
 * @return Size in points.
 */
int systemFontSize() {
    PangoFontDescription* f = listFontOf(Config());
    const int size = pango_font_description_get_size(f) / PANGO_SCALE;
    pango_font_description_free(f);
    return size;
}

namespace {

/**
 * @brief Reads a text field.
 *
 * @param[in] e GtkEntry.
 * @return Its text without white space at the ends.
 */
std::string entryText(GtkWidget* e) { return trim(gtk_entry_get_text(GTK_ENTRY(e))); }

/**
 * @brief Adds a padded grid for labeled fields.
 *
 * @param[in] parent Container to put the grid in.
 * @return The new GtkGrid.
 */
GtkWidget* form(GtkWidget* parent) {
    GtkWidget* g = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(g), 8);
    gtk_grid_set_column_spacing(GTK_GRID(g), 12);
    gtk_container_set_border_width(GTK_CONTAINER(g), 12);
    gtk_container_add(GTK_CONTAINER(parent), g);
    return g;
}

/**
 * @brief Adds a labeled field to a grid.
 *
 * @param[in] grid Grid from form().
 * @param[in] row Row number.
 * @param[in] label Label text, with an underscore before the access key.
 * @param[in] w Field widget.
 * @param[in] unit Text shown after the field, or nullptr to let the field fill the width.
 */
void addRow(GtkWidget* grid, int row, const char* label, GtkWidget* w, const char* unit = nullptr) {
    GtkWidget* l = gtk_label_new_with_mnemonic(label);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_mnemonic_widget(GTK_LABEL(l), w);
    gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), w, 1, row, unit ? 1 : 2, 1);
    if (unit) {
        GtkWidget* u = gtk_label_new(unit);
        gtk_label_set_xalign(GTK_LABEL(u), 0);
        gtk_grid_attach(GTK_GRID(grid), u, 2, row, 1, 1);
    } else gtk_widget_set_hexpand(w, TRUE);
}

/**
 * @brief Creates a number field.
 *
 * @param[in] lo Smallest value.
 * @param[in] hi Largest value.
 * @param[in] value Initial value.
 * @return The new GtkSpinButton.
 */
GtkWidget* spin(int lo, int hi, int value) {
    GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, 1);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s), TRUE);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), value);
    gtk_entry_set_activates_default(GTK_ENTRY(s), TRUE);
    return s;
}

/**
 * @brief Reads a number field, including text that has been typed but not yet confirmed.
 *
 * @param[in] s GtkSpinButton.
 * @return The value, within the field's range.
 */
int spinValue(GtkWidget* s) {
    gtk_spin_button_update(GTK_SPIN_BUTTON(s));
    return gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(s));
}

/**
 * @brief Creates a check box.
 *
 * @param[in] text Label, with an underscore before the access key.
 * @param[in] on Initial state.
 * @return The new GtkCheckButton.
 */
GtkWidget* check(const char* text, bool on) {
    GtkWidget* c = gtk_check_button_new_with_mnemonic(text);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), on);
    return c;
}

/**
 * @brief Reads a check box.
 *
 * @param[in] c GtkCheckButton.
 * @return True if it is checked.
 */
bool checked(GtkWidget* c) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(c)); }

/**
 * @brief Creates a modal dialog with Cancel and OK buttons.
 *
 * @param[in] parent Window to appear over.
 * @param[in] title Dialog title.
 * @return The new GtkDialog; the caller destroys it.
 */
GtkWidget* okCancel(GtkWindow* parent, const char* title) {
    GtkWidget* d = gtk_dialog_new_with_buttons(title, parent, GTK_DIALOG_MODAL, "Cancel", GTK_RESPONSE_CANCEL, "OK", GTK_RESPONSE_OK, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
    return d;
}

/**
 * @brief Shows the dialog to add or edit a group.
 *
 * @param[in] parent Window to appear over.
 * @param[in] cfg Settings used to reject duplicate names.
 * @param[in] oldName Current name, or an empty string to add a group.
 * @param[in,out] g Initial values; receives the edited values if the user chooses OK.
 * @return True if the user chose OK.
 */
bool groupDialog(GtkWindow* parent, const Config& cfg, const std::string& oldName, Group& g) {
    GtkWidget* d = okCancel(parent, oldName.empty() ? "Add group" : "Edit group");
    GtkWidget* grid = form(gtk_dialog_get_content_area(GTK_DIALOG(d)));
    GtkWidget* name = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(name), g.name.c_str());
    gtk_entry_set_activates_default(GTK_ENTRY(name), TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(name), 28);
    addRow(grid, 0, "_Name", name);
    GtkWidget* on = check("_Ping hosts in this group", g.enabled);
    gtk_grid_attach(GTK_GRID(grid), on, 1, 1, 2, 1);
    gtk_widget_show_all(d);
    bool ok = false;
    while (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
        std::string n = entryText(name), why;
        if (n.empty()) why = "Enter a name for the group.";
        else if (!iequals(n, oldName) && cfg.findGroup(n)) why = "There is already a group with that name.";
        if (!why.empty()) { message(GTK_WINDOW(d), GTK_MESSAGE_WARNING, why); gtk_widget_grab_focus(name); continue; }
        g.name = n;
        g.enabled = checked(on);
        ok = true;
        break;
    }
    gtk_widget_destroy(d);
    return ok;
}

// ---- scan -------------------------------------------------------------------

/** @brief Columns of the list in the scan dialog. */
enum {
    SCAN_ADD,                              ///< Whether to add the host.
    SCAN_NEW,                              ///< Whether the host is not in the list yet.
    SCAN_ADDRESS,                          ///< Address.
    SCAN_NAME,                             ///< Name.
    SCAN_NOTE,                             ///< Status from scanNote().
    SCAN_IP,                               ///< Address as a number.
    SCAN_COUNT                             ///< Number of columns.
};

/** @brief The scan dialog while it is open. */
struct ScanUi {
    const App& app;                        ///< Application, used to recognize known hosts.
    Scanner scanner{};                     ///< Performs the scan.
    std::set<uint32_t> skipped{};          ///< New hosts that the user has unchecked.
    std::vector<FoundHost> fresh{};        ///< Hosts found that are not in the list yet.
    size_t shown = 0;                      ///< Number of hosts in the list widget.
    bool started = false;                  ///< True once a scan has been started.
    bool stopped = false;                  ///< True if the user stopped the scan.
    GtkWidget* dlg = nullptr;              ///< The dialog.
    GtkWidget* subnet = nullptr;           ///< Subnet field.
    GtkWidget* button = nullptr;           ///< Scan or Stop button.
    GtkWidget* bar = nullptr;              ///< Progress bar.
    GtkWidget* status = nullptr;           ///< Status text.
    GtkListStore* store = nullptr;         ///< Model of the result list.

    void toggleScan();
    void update();
};

/**
 * @brief Starts a scan of the subnet entered, or stops the current scan.
 */
void ScanUi::toggleScan() {
    if (scanner.progress().running) {
        scanner.stop();
        stopped = true;
    } else {
        Subnet net;
        const std::string why = parseSubnet(entryText(subnet), net);
        if (!why.empty()) { message(GTK_WINDOW(dlg), GTK_MESSAGE_WARNING, why); gtk_widget_grab_focus(subnet); return; }
        skipped.clear();
        fresh.clear();
        shown = 0;
        gtk_list_store_clear(store);
        started = true;
        stopped = false;
        scanner.start(net, app.cfg.arpCheck);
    }
    update();
}

/**
 * @brief Shows the current state of the scan.
 */
void ScanUi::update() {
    ScanProgress p = scanner.progress();
    if (p.found.size() != shown) {
        shown = p.found.size();
        gtk_list_store_clear(store);
        const size_t news = app.newFirst(p.found);
        fresh.assign(p.found.begin(), p.found.begin() + news);
        for (size_t i = 0; i < p.found.size(); ++i) {
            const FoundHost& f = p.found[i];
            const bool isNew = i < news;
            GtkTreeIter it;
            gtk_list_store_append(store, &it);
            gtk_list_store_set(store, &it, SCAN_ADD, isNew && !skipped.count(f.ip), SCAN_NEW, isNew,
                               SCAN_ADDRESS, ipText(f.ip).c_str(), SCAN_NAME, f.name.c_str(),
                               SCAN_NOTE, scanNote(f, isNew).c_str(), SCAN_IP, f.ip, -1);
        }
    }
    gtk_button_set_label(GTK_BUTTON(button), p.running ? "Stop" : "Scan");
    gtk_widget_set_sensitive(subnet, !p.running);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar), p.total ? double(p.done) / p.total : 0);
    gtk_label_set_text(GTK_LABEL(status), !started ? "" : scanSummary(p, fresh.size(), stopped).c_str());
    gtk_dialog_set_response_sensitive(GTK_DIALOG(dlg), GTK_RESPONSE_OK, !p.running && fresh.size() > skipped.size());
}

// ---- settings ---------------------------------------------------------------

/** @brief The Settings window while it is open. Changes are made to a copy until they are applied. */
struct Settings {
    App& app;                              ///< Application whose settings are edited.
    Config edit;                           ///< Edited copy of the settings.
    std::function<void()> applied;         ///< Called after settings have been applied.
    GtkWidget* dlg = nullptr;              ///< The dialog.
    GtkWidget* hosts = nullptr;            ///< List on the Hosts tab.
    GtkWidget* groups = nullptr;           ///< List on the Groups tab.
    GtkListStore* hostStore = nullptr;     ///< Model of the host list.
    GtkListStore* groupStore = nullptr;    ///< Model of the group list.
    GtkWidget* hostBtns[7] = {};           ///< Buttons on the Hosts tab, from top to bottom.
    GtkWidget* groupBtns[5] = {};          ///< Buttons on the Groups tab, from top to bottom.
    GtkWidget* colors[kStateCount] = {};   ///< Color buttons, indexed by State.
    GtkWidget* interval = nullptr;         ///< Interval for new hosts.
    GtkWidget* timeout = nullptr;          ///< Reply timeout.
    GtkWidget* misses = nullptr;           ///< Failed pings before a state change.
    GtkWidget* font = nullptr;             ///< Host list font.
    GtkWidget* arp = nullptr;              ///< "Use ARP" check box.
    GtkWidget* top = nullptr;              ///< "Keep on top" check box.
    GtkWidget* log = nullptr;              ///< "Write a log" check box.
    GtkWidget* logPings = nullptr;         ///< "Log every ping" check box.
    GtkWidget* logFile = nullptr;          ///< Path of the log file.

    /**
     * @brief Gets the Settings dialog as a window.
     *
     * @return The dialog, for use as a parent.
     */
    GtkWindow* window() { return GTK_WINDOW(dlg); }
    std::vector<int> selectedHosts();
    std::string selectedGroup();
    void fill(std::vector<int> selHosts, std::string selGroup);

    /**
     * @brief Refills both lists, keeping the current selection.
     */
    void fill() { fill(selectedHosts(), selectedGroup()); }
    void enableButtons();
    void editHost(bool add);
    void editGroup(bool add);
    void toggle(bool Host::*field);
    void moveHosts(int dir);
    bool apply();
};

/**
 * @brief Gets the hosts selected in the Hosts tab.
 *
 * @return Host ids in list order.
 */
std::vector<int> Settings::selectedHosts() {
    std::vector<int> ids;
    GtkTreeModel* m;
    GList* l = gtk_tree_selection_get_selected_rows(gtk_tree_view_get_selection(GTK_TREE_VIEW(hosts)), &m);
    for (GList* i = l; i; i = i->next) {
        GtkTreeIter it;
        int id;
        gtk_tree_model_get_iter(m, &it, static_cast<GtkTreePath*>(i->data));
        gtk_tree_model_get(m, &it, 6, &id, -1);
        ids.push_back(id);
    }
    g_list_free_full(l, reinterpret_cast<GDestroyNotify>(gtk_tree_path_free));
    return ids;
}

/**
 * @brief Gets the group selected in the Groups tab.
 *
 * @return Group name, or an empty string if none is selected.
 */
std::string Settings::selectedGroup() {
    GtkTreeModel* m;
    GtkTreeIter it;
    std::string out;
    if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(groups)), &m, &it)) {
        char* s;
        gtk_tree_model_get(m, &it, 0, &s, -1);
        out = s;
        g_free(s);
    }
    return out;
}

/**
 * @brief Refills both lists from the edited settings.
 *
 * @param[in] selHosts Ids of the hosts to select. The first one is scrolled into view.
 * @param[in] selGroup Name of the group to select, or an empty string.
 */
void Settings::fill(std::vector<int> selHosts, std::string selGroup) {
    GtkTreeSelection* hs = gtk_tree_view_get_selection(GTK_TREE_VIEW(hosts));
    GtkTreeSelection* gs = gtk_tree_view_get_selection(GTK_TREE_VIEW(groups));
    GtkTreeIter it;
    gtk_list_store_clear(hostStore);
    for (auto& h : edit.hosts) {
        const Group* g = edit.findGroup(h.group);
        gtk_list_store_append(hostStore, &it);
        gtk_list_store_set(hostStore, &it, 0, h.name.c_str(), 1, h.address.c_str(), 2, h.group.c_str(),
                           3, (std::to_string(h.interval) + " s").c_str(), 4, h.pinned ? "Yes" : "",
                           5, !h.enabled ? "Paused" : g && !g->enabled ? "Group paused" : "On", 6, h.id, -1);
        for (int id : selHosts) if (id == h.id) {
            gtk_tree_selection_select_iter(hs, &it);
            if (id == selHosts.front()) {
                GtkTreePath* p = gtk_tree_model_get_path(GTK_TREE_MODEL(hostStore), &it);
                gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(hosts), p, nullptr, FALSE, 0, 0);
                gtk_tree_path_free(p);
            }
        }
    }
    gtk_list_store_clear(groupStore);
    for (auto& g : edit.groups) {
        int n = 0;
        for (auto& h : edit.hosts) n += h.group == g.name;
        gtk_list_store_append(groupStore, &it);
        gtk_list_store_set(groupStore, &it, 0, g.name.c_str(), 1, std::to_string(n).c_str(), 2, g.enabled ? "On" : "Paused", -1);
        if (iequals(g.name, selGroup)) gtk_tree_selection_select_iter(gs, &it);
    }
    enableButtons();
}

/**
 * @brief Enables the buttons that suit the current selection.
 */
void Settings::enableButtons() {
    const size_t n = selectedHosts().size();
    for (int i = 1; i < 7; ++i) gtk_widget_set_sensitive(hostBtns[i], i == 1 || i >= 5 ? n == 1 : n > 0);
    const bool g = !selectedGroup().empty();
    for (int i = 1; i < 5; ++i) gtk_widget_set_sensitive(groupBtns[i], g);
}

/**
 * @brief Adds a host or edits the selected one.
 *
 * @param[in] add True to add.
 */
void Settings::editHost(bool add) {
    auto sel = selectedHosts();
    Host h;
    h.interval = spinValue(interval);
    if (!add) {
        if (sel.size() != 1) return;
        h = *edit.findHost(sel[0]);
    }
    if (!hostDialog(window(), edit, h)) return;
    if (add) sel = {edit.addHost(h)};
    else { *edit.findHost(h.id) = h; edit.normalize(); }
    fill(sel, selectedGroup());
}

/**
 * @brief Adds a group or edits the selected one.
 *
 * @param[in] add True to add.
 */
void Settings::editGroup(bool add) {
    std::string name = add ? "" : selectedGroup();
    Group g;
    if (const Group* old = edit.findGroup(name)) g = *old;
    else if (!add) return;
    if (!groupDialog(window(), edit, name, g)) return;
    if (add) edit.groups.push_back(g);
    else { edit.renameGroup(name, g.name); edit.findGroup(g.name)->enabled = g.enabled; }
    fill(selectedHosts(), g.name);
}

/**
 * @brief Switches a flag for the selected hosts.
 *
 * If their values differ, all are switched on first.
 *
 * @param[in] field Flag to switch.
 */
void Settings::toggle(bool Host::*field) {     // if they differ, switch all on first
    auto sel = selectedHosts();
    bool all = true;
    for (int id : sel) all = all && edit.findHost(id)->*field;
    for (int id : sel) edit.findHost(id)->*field = !all;
    fill();
}

/**
 * @brief Moves the selected host within its group.
 *
 * Does nothing unless exactly one is selected.
 *
 * @param[in] dir -1 for up, 1 for down.
 */
void Settings::moveHosts(int dir) {
    auto sel = selectedHosts();
    if (sel.size() == 1 && edit.moveHost(sel[0], dir)) fill();
}

/**
 * @brief Applies and saves the edited settings.
 *
 * Asks first if the file was changed outside the program.
 *
 * @return True if the settings were saved; false if the user declined or saving failed.
 */
bool Settings::apply() {
    if (app.changedOnDisk() &&
        !confirm(window(), "The settings file was changed outside PingMonster while Settings was open. Replace it with the settings shown here?", "Replace"))
        return false;
    edit.defaultInterval = spinValue(interval);
    edit.timeoutMs = spinValue(timeout);
    edit.misses = spinValue(misses);
    edit.arpCheck = checked(arp);
    edit.alwaysOnTop = checked(top);
    edit.log = checked(log);
    edit.logPings = checked(logPings);
    edit.logFile = trim(gtk_entry_get_text(GTK_ENTRY(logFile)));
    for (int i = 0; i < kStateCount; ++i) {
        GdkRGBA c;
        gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(colors[i]), &c);
        auto b = [](double v) { return (unsigned char)(v * 255 + 0.5); };
        edit.colors[i] = {b(c.red), b(c.green), b(c.blue)};
    }
    std::string err = app.commit(edit);
    applied();
    if (!err.empty()) { message(window(), GTK_MESSAGE_ERROR, err); return false; }
    return true;
}

/**
 * @brief Creates a list view with text columns.
 *
 * @param[in] store Model; column N of the view shows column N of the model.
 * @param[in] cols Title and width in pixels of each column.
 * @param[in] expand Index of the column that takes spare width.
 * @return The new GtkTreeView.
 */
GtkWidget* makeList(GtkListStore* store, std::vector<std::pair<const char*, int>> cols, int expand) {
    GtkWidget* t = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    for (size_t i = 0; i < cols.size(); ++i) {
        GtkCellRenderer* r = gtk_cell_renderer_text_new();
        g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_END, nullptr);
        GtkTreeViewColumn* c = gtk_tree_view_column_new_with_attributes(cols[i].first, r, "text", int(i), nullptr);
        gtk_tree_view_column_set_resizable(c, TRUE);
        gtk_tree_view_column_set_min_width(c, 40);
        gtk_tree_view_column_set_fixed_width(c, cols[i].second);
        gtk_tree_view_column_set_expand(c, int(i) == expand);
        gtk_tree_view_append_column(GTK_TREE_VIEW(t), c);
    }
    return t;
}

/**
 * @brief Adds a notebook page that has a list with a column of buttons beside it.
 *
 * @param[in] book GtkNotebook to add to.
 * @param[in] title Page title.
 * @param[in] list List widget.
 * @param[in] buttons Label and action of each button.
 * @param[out] out Array that receives the button widgets; needs room for all of them.
 * @return The page widget.
 */
GtkWidget* listPage(GtkWidget* book, const char* title, GtkWidget* list, std::vector<std::pair<const char*, std::function<void()>>> buttons, GtkWidget** out) {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(row), 12);
    GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(sw), FALSE);
    gtk_container_add(GTK_CONTAINER(sw), list);
    gtk_box_pack_start(GTK_BOX(row), sw, TRUE, TRUE, 0);
    GtkWidget* col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    for (size_t i = 0; i < buttons.size(); ++i) {
        out[i] = gtk_button_new_with_label(buttons[i].first);
        onSignal(out[i], "clicked", buttons[i].second);
        gtk_box_pack_start(GTK_BOX(col), out[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(row), col, FALSE, FALSE, 0);
    gtk_notebook_append_page(GTK_NOTEBOOK(book), row, gtk_label_new(title));
    return row;
}

/**
 * @brief Sets the color shown by a color button.
 *
 * @param[in] b GtkColorButton.
 * @param[in] c Color to show.
 */
void setSwatch(GtkWidget* b, Color c) {
    GdkRGBA rgba{c.r / 255.0, c.g / 255.0, c.b / 255.0, 1};
    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(b), &rgba);
}

} // namespace

/**
 * @brief Lets the user choose a settings file to open or save, or a log file.
 *
 * When saving, adds ".ini" or ".log" to a name without an extension and asks before replacing a settings
 * file. An existing log file is added to, so there is no question for it.
 *
 * @param[in] parent Window to appear over.
 * @param[in] saving True to choose a file to save to, false to open one.
 * @param[in,out] file On entry, the current file, whose folder is shown first. Receives the choice.
 * @param[in] log True to choose a log file.
 * @return True if the user chose a file.
 */
bool chooseFile(GtkWindow* parent, bool saving, std::filesystem::path& file, bool log) {
    GtkFileChooserNative* d = gtk_file_chooser_native_new(log ? "Choose a log file" : saving ? "Save settings as" : "Open settings", parent,
        saving ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN, log ? "_Choose" : saving ? "_Save" : "_Open", "_Cancel");
    GtkFileChooser* c = GTK_FILE_CHOOSER(d);
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(d), TRUE);
    gtk_file_chooser_set_do_overwrite_confirmation(c, !log);
    gtk_file_chooser_set_current_folder(c, file.parent_path().c_str());
    if (saving) gtk_file_chooser_set_current_name(c, file.filename().c_str());
    const std::pair<const char*, const char*> kinds = log ? std::make_pair("Log files (*.log)", "*.log") : std::make_pair("Settings files (*.ini)", "*.ini");
    for (auto& f : {kinds, {"All files", "*"}}) {
        GtkFileFilter* filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, f.first);
        gtk_file_filter_add_pattern(filter, f.second);
        gtk_file_chooser_add_filter(c, filter);
    }
    bool ok = gtk_native_dialog_run(GTK_NATIVE_DIALOG(d)) == GTK_RESPONSE_ACCEPT;
    if (ok) {
        char* name = gtk_file_chooser_get_filename(c);
        ok = name != nullptr;
        if (name) file = name;
        g_free(name);
    }
    g_object_unref(d);
    if (ok && saving && !file.has_extension()) {
        file += log ? ".log" : ".ini";
        std::error_code ec;
        if (!log && std::filesystem::exists(file, ec))
            ok = confirm(parent, file.filename().u8string() + " already exists. Replace it?", "Replace");
    }
    return ok;
}

/**
 * @brief Shows the dialog to add or edit a host.
 *
 * It stays open until the address is valid or the user cancels.
 *
 * @param[in] parent Window to appear over.
 * @param[in] cfg Settings that supply the list of groups.
 * @param[in,out] h Initial values; an empty address means a new host. Receives the edited values if
 *     the user chooses OK.
 * @return True if the user chose OK.
 */
bool hostDialog(GtkWindow* parent, const Config& cfg, Host& h) {
    GtkWidget* d = okCancel(parent, h.address.empty() ? "Add host" : "Edit host");
    GtkWidget* grid = form(gtk_dialog_get_content_area(GTK_DIALOG(d)));
    auto entry = [](const std::string& text, const char* hint) {
        GtkWidget* e = gtk_entry_new();
        gtk_entry_set_text(GTK_ENTRY(e), text.c_str());
        gtk_entry_set_placeholder_text(GTK_ENTRY(e), hint);
        gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
        gtk_entry_set_width_chars(GTK_ENTRY(e), 32);
        return e;
    };
    GtkWidget* name = entry(h.name, "Living Room TV");
    GtkWidget* addr = entry(h.address, "192.168.1.20 or living-room-tv.local");
    GtkWidget* group = gtk_combo_box_text_new_with_entry();
    for (auto& g : cfg.groups) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(group), g.name.c_str());
    GtkWidget* groupEntry = gtk_bin_get_child(GTK_BIN(group));
    gtk_entry_set_text(GTK_ENTRY(groupEntry), h.group.c_str());
    gtk_entry_set_placeholder_text(GTK_ENTRY(groupEntry), "Ungrouped (type a name to create a group)");
    gtk_entry_set_activates_default(GTK_ENTRY(groupEntry), TRUE);
    GtkWidget* every = spin(kMinInterval, kMaxInterval, h.interval);
    GtkWidget* pinned = check("Always _show, above the scrolling list", h.pinned);
    GtkWidget* on = check("_Ping this host", h.enabled);
    addRow(grid, 0, "_Name", name);
    addRow(grid, 1, "_Hostname or IPv4 address", addr);
    addRow(grid, 2, "_Group", group);
    addRow(grid, 3, "Ping _every", every, "seconds");
    GtkWidget* port = spin(0, 65535, h.tcpPort);
    addRow(grid, 4, "_TCP port", port, "tried if a ping fails; 0 for none");
    gtk_grid_attach(GTK_GRID(grid), pinned, 1, 5, 2, 1);
    gtk_grid_attach(GTK_GRID(grid), on, 1, 6, 2, 1);
    gtk_widget_show_all(d);
    bool ok = false;
    while (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
        std::string a = entryText(addr), why = checkAddress(a);
        if (!why.empty()) { message(GTK_WINDOW(d), GTK_MESSAGE_WARNING, why); gtk_widget_grab_focus(addr); continue; }
        h.address = a;
        h.name = entryText(name);
        if (h.name.empty()) h.name = a;
        h.group = entryText(groupEntry);
        h.interval = spinValue(every);
        h.tcpPort = spinValue(port);
        h.pinned = checked(pinned);
        h.enabled = checked(on);
        ok = true;
        break;
    }
    gtk_widget_destroy(d);
    return ok;
}

/**
 * @brief Shows the subnet scan dialog and waits until it is closed.
 *
 * @param[in] parent Window to appear over.
 * @param[in] app Application, used to recognize hosts that are already in the list.
 * @return The new hosts the user chose to add; empty if the dialog was closed without adding any.
 */
std::vector<FoundHost> scanDialog(GtkWindow* parent, const App& app) {
    ScanUi s{app};
    s.dlg = gtk_dialog_new_with_buttons("Scan subnet", parent, GTK_DIALOG_MODAL, "Close", GTK_RESPONSE_CANCEL, "Add selected", GTK_RESPONSE_OK, nullptr);
    gtk_window_set_default_size(GTK_WINDOW(s.dlg), 560, 460);
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(s.dlg))), box, TRUE, TRUE, 0);

    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
    GtkWidget* combo = gtk_combo_box_text_new_with_entry();
    for (auto& n : localSubnets()) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), n.c_str());
    s.subnet = gtk_bin_get_child(GTK_BIN(combo));
    gtk_entry_set_placeholder_text(GTK_ENTRY(s.subnet), "192.168.1.0/24");
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
    GtkWidget* label = gtk_label_new_with_mnemonic("Sub_net");
    gtk_label_set_mnemonic_widget(GTK_LABEL(label), s.subnet);
    gtk_box_pack_start(GTK_BOX(row), label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), combo, TRUE, TRUE, 0);
    s.button = gtk_button_new_with_label("Scan");
    gtk_widget_set_size_request(s.button, 80, -1);
    gtk_box_pack_start(GTK_BOX(row), s.button, FALSE, FALSE, 0);
    onSignal(s.button, "clicked", [&] { s.toggleScan(); });
    onSignal(s.subnet, "activate", [&] { s.toggleScan(); });

    s.bar = gtk_progress_bar_new();
    gtk_box_pack_start(GTK_BOX(box), s.bar, FALSE, FALSE, 0);
    s.status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(s.status), 0);
    gtk_label_set_line_wrap(GTK_LABEL(s.status), TRUE);
    gtk_box_pack_start(GTK_BOX(box), s.status, FALSE, FALSE, 0);

    s.store = gtk_list_store_new(SCAN_COUNT, G_TYPE_BOOLEAN, G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT);
    GtkWidget* list = gtk_tree_view_new_with_model(GTK_TREE_MODEL(s.store));
    GtkCellRenderer* mark = gtk_cell_renderer_toggle_new();
    gtk_tree_view_append_column(GTK_TREE_VIEW(list), gtk_tree_view_column_new_with_attributes("Add", mark, "active", SCAN_ADD, "activatable", SCAN_NEW, "sensitive", SCAN_NEW, nullptr));
    g_signal_connect(mark, "toggled", G_CALLBACK(+[](GtkCellRendererToggle*, char* path, gpointer p) {
        auto& u = *static_cast<ScanUi*>(p);
        GtkTreeIter it;
        gboolean on;
        guint ip;
        if (!gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(u.store), &it, path)) return;
        gtk_tree_model_get(GTK_TREE_MODEL(u.store), &it, SCAN_ADD, &on, SCAN_IP, &ip, -1);
        gtk_list_store_set(u.store, &it, SCAN_ADD, !on, -1);
        if (on) u.skipped.insert(ip); else u.skipped.erase(ip);
        u.update();
    }), &s);
    const std::pair<const char*, int> cols[] = {{"Address", 130}, {"Name", 190}, {"Status", 160}};
    for (int i = 0; i < 3; ++i) {
        GtkCellRenderer* text = gtk_cell_renderer_text_new();
        g_object_set(text, "ellipsize", PANGO_ELLIPSIZE_END, nullptr);
        GtkTreeViewColumn* c = gtk_tree_view_column_new_with_attributes(cols[i].first, text, "text", SCAN_ADDRESS + i, nullptr);
        gtk_tree_view_column_set_fixed_width(c, cols[i].second);
        gtk_tree_view_column_set_resizable(c, TRUE);
        gtk_tree_view_column_set_expand(c, i == 1);
        gtk_tree_view_append_column(GTK_TREE_VIEW(list), c);
    }
    GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(sw), FALSE);
    gtk_container_add(GTK_CONTAINER(sw), list);
    gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 0);
    GtkWidget* note = gtk_label_new((std::string("Checked hosts are added to the group \"") + kScannedGroup + "\".").c_str());
    gtk_label_set_xalign(GTK_LABEL(note), 0);
    gtk_box_pack_start(GTK_BOX(box), note, FALSE, FALSE, 0);

    s.update();
    gtk_widget_show_all(s.dlg);
    const guint timer = g_timeout_add(200, +[](gpointer p) -> gboolean {
        auto& u = *static_cast<ScanUi*>(p);
        if (u.started && !u.stopped) u.update();
        return G_SOURCE_CONTINUE;
    }, &s);
    std::vector<FoundHost> out;
    if (gtk_dialog_run(GTK_DIALOG(s.dlg)) == GTK_RESPONSE_OK)
        for (auto& f : s.fresh) if (!s.skipped.count(f.ip)) out.push_back(f);
    g_source_remove(timer);
    gtk_widget_destroy(s.dlg);
    g_object_unref(s.store);
    return out;
}

/**
 * @brief Shows the Settings window and waits until it is closed.
 *
 * @param[in] parent Window to appear over.
 * @param[in,out] app Application whose settings are edited.
 * @param[in] applied Called each time settings have been applied.
 */
void settingsDialog(GtkWindow* parent, App& app, std::function<void()> applied) {
    Settings s{app, app.cfg, std::move(applied)};
    s.dlg = gtk_dialog_new_with_buttons("PingMonster Settings", parent, GTK_DIALOG_MODAL, "Cancel", GTK_RESPONSE_CANCEL,
                                        "Apply", GTK_RESPONSE_APPLY, "OK", GTK_RESPONSE_OK, nullptr);
    gtk_window_set_default_size(GTK_WINDOW(s.dlg), 840, 480);
    GtkWidget* book = gtk_notebook_new();
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(s.dlg))), book, TRUE, TRUE, 0);

    s.hostStore = gtk_list_store_new(7, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
    s.hosts = makeList(s.hostStore, {{"Name", 130}, {"Address", 130}, {"Group", 95}, {"Interval", 65}, {"Always shown", 100}, {"Pinging", 95}}, 0);
    gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(s.hosts)), GTK_SELECTION_MULTIPLE);
    listPage(book, "Hosts", s.hosts, {
        {"Add\xE2\x80\xA6", [&] { s.editHost(true); }},
        {"Edit\xE2\x80\xA6", [&] { s.editHost(false); }},
        {"Remove", [&] { for (int id : s.selectedHosts()) s.edit.removeHost(id); s.fill(); }},
        {"Pause / Resume", [&] { s.toggle(&Host::enabled); }},
        {"Always show", [&] { s.toggle(&Host::pinned); }},
        {"Move up", [&] { s.moveHosts(-1); }},
        {"Move down", [&] { s.moveHosts(1); }}}, s.hostBtns);

    s.groupStore = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
    s.groups = makeList(s.groupStore, {{"Name", 200}, {"Hosts", 70}, {"Pinging", 90}}, 0);
    listPage(book, "Groups", s.groups, {
        {"Add\xE2\x80\xA6", [&] { s.editGroup(true); }},
        {"Edit\xE2\x80\xA6", [&] { s.editGroup(false); }},
        {"Remove", [&] {
            const std::string g = s.selectedGroup();
            int n = 0;
            for (auto& h : s.edit.hosts) n += h.group == g;
            if (n && !confirm(s.window(), "Remove the group " + g + "? Its hosts are kept and become ungrouped.", "Remove")) return;
            s.edit.removeGroup(g);
            s.fill();
        }},
        {"Move up", [&] { s.edit.moveGroup(s.selectedGroup(), -1); s.fill(); }},
        {"Move down", [&] { s.edit.moveGroup(s.selectedGroup(), 1); s.fill(); }}}, s.groupBtns);
    for (GtkWidget* t : {s.hosts, s.groups})
        g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(t)), "changed",
                         G_CALLBACK(+[](GtkTreeSelection*, gpointer p) { static_cast<Settings*>(p)->enableButtons(); }), &s);
    g_signal_connect(s.hosts, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath*, GtkTreeViewColumn*, gpointer p) { static_cast<Settings*>(p)->editHost(false); }), &s);
    g_signal_connect(s.groups, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath*, GtkTreeViewColumn*, gpointer p) { static_cast<Settings*>(p)->editGroup(false); }), &s);

    GtkWidget* colorBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* g = form(colorBox);
    for (int i = 0; i < kStateCount; ++i) {
        s.colors[i] = gtk_color_button_new();
        setSwatch(s.colors[i], s.edit.colors[i]);
        gtk_widget_set_size_request(s.colors[i], 90, -1);
        addRow(g, i, stateName(State(i)), s.colors[i], stateHelp(State(i)));
    }
    GtkWidget* reset = gtk_button_new_with_label("Restore default colors");
    onSignal(reset, "clicked", [&] { for (int i = 0; i < kStateCount; ++i) setSwatch(s.colors[i], defaultColor(State(i))); });
    gtk_widget_set_halign(reset, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(g), reset, 1, kStateCount, 2, 1);
    gtk_notebook_append_page(GTK_NOTEBOOK(book), colorBox, gtk_label_new("Colors"));

    GtkWidget* genBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    g = form(genBox);
    s.interval = spin(kMinInterval, kMaxInterval, s.edit.defaultInterval);
    s.timeout = spin(kMinTimeout, kMaxTimeout, s.edit.timeoutMs);
    gtk_spin_button_set_increments(GTK_SPIN_BUTTON(s.timeout), 100, 1000);
    s.misses = spin(kMinMisses, kMaxMisses, s.edit.misses);
    s.top = check("Keep the PingMonster window on _top", s.edit.alwaysOnTop);
    addRow(g, 0, "Interval for _new hosts", s.interval, "seconds");
    addRow(g, 1, "Wait for a _reply up to", s.timeout, "milliseconds");
    addRow(g, 2, "Failed pings _before a host changes state", s.misses, "in a row, retried after one second");
    GtkWidget* fontRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    s.font = gtk_font_button_new();
    auto showFont = [&] {
        PangoFontDescription* f = listFontOf(s.edit);
        gtk_font_chooser_set_font_desc(GTK_FONT_CHOOSER(s.font), f);
        pango_font_description_free(f);
    };
    showFont();
    onSignal(s.font, "font-set", [&] {
        PangoFontDescription* f = gtk_font_chooser_get_font_desc(GTK_FONT_CHOOSER(s.font));
        if (!f) return;
        const char* family = pango_font_description_get_family(f);
        s.edit.listFont = family ? family : "";
        s.edit.listFontSize = std::min(std::max(pango_font_description_get_size(f) / PANGO_SCALE, kMinFontSize), kMaxFontSize);
        s.edit.listFontBold = pango_font_description_get_weight(f) >= PANGO_WEIGHT_SEMIBOLD;
        s.edit.listFontItalic = pango_font_description_get_style(f) != PANGO_STYLE_NORMAL;
        pango_font_description_free(f);
        showFont();                        // shows the size after limiting it
    });
    GtkWidget* fontReset = gtk_button_new_with_label("Use system font");
    onSignal(fontReset, "clicked", [&] {
        s.edit.listFont.clear();
        s.edit.listFontSize = 0;
        s.edit.listFontBold = s.edit.listFontItalic = false;
        showFont();
    });
    gtk_box_pack_start(GTK_BOX(fontRow), s.font, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fontRow), fontReset, FALSE, FALSE, 0);
    addRow(g, 3, "Host list _font", fontRow);
    s.arp = check("If a ping fails, try _ARP (finds hosts on this network that ignore pings)", s.edit.arpCheck);
    gtk_grid_attach(GTK_GRID(g), s.arp, 0, 4, 3, 1);
    gtk_grid_attach(GTK_GRID(g), s.top, 0, 5, 3, 1);
    GtkWidget* path = gtk_label_new(("Settings file: " + app.file().u8string()).c_str());
    gtk_label_set_xalign(GTK_LABEL(path), 0);
    gtk_label_set_selectable(GTK_LABEL(path), TRUE);
    gtk_label_set_line_wrap(GTK_LABEL(path), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(path), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(path), 70);
    s.log = check("Write a _log of state changes and errors", s.edit.log);
    s.logPings = check("Also log _every ping", s.edit.logPings);
    gtk_grid_attach(GTK_GRID(g), s.log, 0, 6, 1, 1);
    gtk_grid_attach(GTK_GRID(g), s.logPings, 1, 6, 2, 1);
    GtkWidget* logRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    s.logFile = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(s.logFile), s.edit.logFile.c_str());
    gtk_entry_set_placeholder_text(GTK_ENTRY(s.logFile), app.logPath("").u8string().c_str());
    gtk_entry_set_activates_default(GTK_ENTRY(s.logFile), TRUE);
    GtkWidget* browse = gtk_button_new_with_mnemonic("Bro_wse\xE2\x80\xA6");
    onSignal(browse, "clicked", [&] {
        std::filesystem::path file = app.logPath(trim(gtk_entry_get_text(GTK_ENTRY(s.logFile))));
        if (chooseFile(s.window(), true, file, true)) gtk_entry_set_text(GTK_ENTRY(s.logFile), file.u8string().c_str());
    });
    gtk_box_pack_start(GTK_BOX(logRow), s.logFile, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(logRow), browse, FALSE, FALSE, 0);
    addRow(g, 7, "Log file", logRow);
    auto enableLog = [&] { for (GtkWidget* w : {s.logPings, logRow}) gtk_widget_set_sensitive(w, checked(s.log)); };
    enableLog();
    onSignal(s.log, "toggled", enableLog);
    gtk_grid_attach(GTK_GRID(g), path, 0, 8, 3, 1);
    gtk_notebook_append_page(GTK_NOTEBOOK(book), genBox, gtk_label_new("General"));

    s.fill({}, "");
    gtk_widget_show_all(s.dlg);
    for (;;) {
        int r = gtk_dialog_run(GTK_DIALOG(s.dlg));
        if (r == GTK_RESPONSE_OK && s.apply()) break;
        if (r == GTK_RESPONSE_APPLY) s.apply();
        if (r != GTK_RESPONSE_OK && r != GTK_RESPONSE_APPLY) break;
    }
    gtk_widget_destroy(s.dlg);
    g_object_unref(s.hostStore);
    g_object_unref(s.groupStore);
}
