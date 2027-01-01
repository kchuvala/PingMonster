/**
 * @file src/gtk/main_gtk.cpp
 * @brief PingMonster for Linux: the GTK 3 main window and program entry point.
 *
 * All functions here run on the UI thread.
 */
#include "ui.h"
#include <cstdio>

using namespace pm;

namespace {

/** @brief Columns of the list model. */
enum {
    COL_CELL0,                             ///< First of the kColumns text columns.
    COL_ID = kColumns,                     ///< Host id.
    COL_GROUP,                             ///< Group name.
    COL_ISGROUP,                           ///< True for a group heading.
    COL_WEIGHT,                            ///< Font weight.
    COL_BG,                                ///< Background of the state cell; unset for a heading.
    COL_FG,                                ///< Text color of the state cell; unset for a heading.
    COL_COUNT                              ///< Number of columns.
};

/** @brief Everything that belongs to the main window. */
struct Ui {
    App app;                               ///< The application.
    GtkWidget* win = nullptr;              ///< Main window; nullptr once it is closed.
    GtkWidget* box = nullptr;              ///< Area shared by the tiles and the list.
    GtkWidget* tiles = nullptr;            ///< Drawing area for the tiles.
    GtkWidget* scroll = nullptr;           ///< Scrolling container of the list.
    GtkWidget* tree = nullptr;             ///< The host list.
    GtkWidget* status = nullptr;           ///< Status bar label.
    GtkWidget* pauseBtn = nullptr;         ///< "Pause all" button.
    GtkWidget* empty = nullptr;            ///< Hint shown when there are no hosts.
    GtkWidget* stack = nullptr;            ///< Shows either Ui::scroll or Ui::empty.
    GtkTreeStore* store = nullptr;         ///< Model of the list.
    View view;                             ///< What is currently shown.
    uint64_t seen = 0;                     ///< Monitor::version() of what is shown.
    int ticks = 0;                         ///< Number of timer ticks.
    bool busy = false;                     ///< True while a dialog is open.
    bool filling = false;                  ///< True while the program itself changes the list.
    int tileMin = -1;                      ///< Smallest height that shows every tile.
    GtkCssProvider* fontCss = nullptr;     ///< Style that sets the font of the list.
    double columnZoom = 1;                 ///< Font zoom that the column widths match.
    double wheel = 0;                      ///< Mouse wheel movement not yet turned into a font step.
    int saveAt = 0;                        ///< Timer tick at which to save a new font size; 0 for none.
};

Ui ui;                                     ///< The main window.

void refresh(bool force = false);

/**
 * @brief Updates the window after a change to the settings.
 *
 * @param[in] err Message from saving; shown to the user unless empty.
 */
void changed(const std::string& err) {
    refresh(true);
    if (!err.empty()) message(GTK_WINDOW(ui.win), GTK_MESSAGE_ERROR, err);
}

/**
 * @brief Shows problems found in the settings file, up to twelve of them.
 *
 * @param[in] w Messages; nothing is shown if empty.
 */
void showWarnings(const std::vector<std::string>& w) {
    if (w.empty()) return;
    std::string t = "There are problems in the settings file:\n";
    for (size_t i = 0; i < w.size() && i < 12; ++i) t += "\n" + w[i];
    if (w.size() > 12) t += "\n(and " + std::to_string(w.size() - 12) + " more)";
    ui.busy = true;
    message(GTK_WINDOW(ui.win), GTK_MESSAGE_WARNING, t);
    ui.busy = false;
}

/**
 * @brief Gets the scale of the screen.
 *
 * @return Scale, where 1 means 96 DPI.
 */
double screenScale() {
    const double dpi = gdk_screen_get_resolution(gdk_screen_get_default());
    return dpi > 0 ? dpi / 96 : 1;
}

/**
 * @brief Gets the size of the host list font relative to the system font.
 *
 * @return Zoom factor.
 */
double fontZoom() {
    const int size = ui.app.cfg.listFontSize, system = systemFontSize();
    return size && system ? double(size) / system : 1;
}

/**
 * @brief Applies the host list font to the list and the tiles, and scales the columns to match.
 */
void applyFont() {
    const Config& c = ui.app.cfg;
    std::string css;
    if (!c.listFont.empty()) {
        std::string family;
        for (char ch : c.listFont) { if (ch == '"' || ch == '\\') family += '\\'; family += ch; }
        css += "font-family: \"" + family + "\";";
    }
    if (c.listFontSize) css += "font-size: " + std::to_string(c.listFontSize) + "pt;";
    if (c.listFontItalic) css += "font-style: italic;";
    gtk_css_provider_load_from_data(ui.fontCss, ("treeview {" + css + "}").c_str(), -1, nullptr);
    const double zoom = fontZoom();
    if (zoom != ui.columnZoom) {
        for (int i = 0; i < kColumns; ++i) {
            GtkTreeViewColumn* col = gtk_tree_view_get_column(GTK_TREE_VIEW(ui.tree), i);
            const int width = gtk_tree_view_column_get_fixed_width(col);
            gtk_tree_view_column_set_fixed_width(col, std::max(20, int(width * zoom / ui.columnZoom + 0.5)));
        }
        ui.columnZoom = zoom;
    }
    gtk_widget_queue_resize(ui.box);
    gtk_widget_queue_draw(ui.tiles);
}

/**
 * @brief Changes the size of the host list font. It is saved about a second after the last change.
 *
 * @param[in] steps Points to add, negative for a smaller font, or 0 for the system size.
 */
void zoomFont(int steps) {
    if (ui.busy || !ui.app.cfg.zoomFont(steps, systemFontSize())) return;
    applyFont();
    ui.saveAt = ui.ticks + 5;
}

/**
 * @brief Changes the font size when the mouse wheel is turned with Ctrl held down ("scroll-event").
 *
 * @param[in] e Scroll event.
 * @return TRUE if the event was used; otherwise the list scrolls as usual.
 */
gboolean onScroll(GtkWidget*, GdkEventScroll* e, gpointer) {
    if (!(e->state & GDK_CONTROL_MASK)) return FALSE;
    if (e->direction == GDK_SCROLL_UP) ui.wheel += 1;
    else if (e->direction == GDK_SCROLL_DOWN) ui.wheel -= 1;
    else if (e->direction == GDK_SCROLL_SMOOTH) ui.wheel -= e->delta_y;
    const int steps = int(ui.wheel);
    if (steps) { ui.wheel -= steps; zoomFont(steps); }
    return TRUE;
}

/**
 * @brief Applies the "keep on top" setting and the title to the main window.
 */
void applyWindowOptions() {
    gtk_window_set_keep_above(GTK_WINDOW(ui.win), ui.app.cfg.alwaysOnTop);
    gtk_window_set_title(GTK_WINDOW(ui.win), ui.app.title().c_str());
    applyFont();
}

/**
 * @brief Copies the window size into the settings, ready to be saved.
 */
void captureWindow() {
    Config& c = ui.app.cfg;
    c.winMaximized = gtk_window_is_maximized(GTK_WINDOW(ui.win));
    if (!c.winMaximized) gtk_window_get_size(GTK_WINDOW(ui.win), &c.winW, &c.winH);
}

// ---- commands ---------------------------------------------------------------

/**
 * @brief Opens the Settings window unless another dialog is open.
 */
void openSettings() {
    if (ui.busy) return;
    ui.busy = true;
    settingsDialog(GTK_WINDOW(ui.win), ui.app, [] { applyWindowOptions(); refresh(true); });
    ui.busy = false;
    refresh(true);
}

/**
 * @brief Opens the dialog to add or edit a host, then saves the result.
 *
 * @param[in] id Host id, or 0 to add a host.
 */
void editHost(int id) {                    // 0 = add
    if (ui.busy) return;
    ui.busy = true;
    Config c = ui.app.cfg;
    Host h;
    h.interval = c.defaultInterval;
    if (const Host* old = c.findHost(id)) h = *old;
    std::string err;
    if (hostDialog(GTK_WINDOW(ui.win), c, h)) {
        if (Host* old = c.findHost(id)) *old = h;
        else c.addHost(h);
        err = ui.app.commit(c);
    }
    changed(err);
    ui.busy = false;
}

/**
 * @brief Removes a host after asking the user.
 *
 * @param[in] id Host id.
 */
void removeHost(int id) {
    const Host* h = ui.app.cfg.findHost(id);
    if (!h || ui.busy) return;
    ui.busy = true;
    if (confirm(GTK_WINDOW(ui.win), "Remove " + h->name + " from the list?", "Remove")) {
        Config c = ui.app.cfg;
        c.removeHost(id);
        changed(ui.app.commit(c));
    }
    ui.busy = false;
}

/**
 * @brief Switches a flag of a host and saves the change.
 *
 * @param[in] id Host id.
 * @param[in] field Flag to switch.
 */
void toggleHost(int id, bool Host::*field) {
    Config c = ui.app.cfg;
    if (Host* h = c.findHost(id)) { h->*field = !(h->*field); changed(ui.app.commit(c)); }
}

/**
 * @brief Pauses or resumes a group and saves the change.
 *
 * @param[in] name Group name.
 */
void toggleGroup(const std::string& name) {
    Config c = ui.app.cfg;
    if (Group* g = c.findGroup(name)) { g->enabled = !g->enabled; changed(ui.app.commit(c)); }
}

/**
 * @brief Opens another settings file chosen by the user.
 */
void openFile() {
    if (ui.busy) return;
    ui.busy = true;
    std::filesystem::path file = ui.app.file();
    if (chooseFile(GTK_WINDOW(ui.win), false, file)) {
        std::vector<std::string> warnings;
        captureWindow();
        const std::string err = ui.app.openOther(file, warnings);
        applyWindowOptions();
        changed(err);
        showWarnings(warnings);
    }
    ui.busy = false;
    refresh(true);
}

/**
 * @brief Saves the current settings file.
 */
void saveFile() {
    if (ui.busy) return;
    ui.busy = true;
    if (!ui.app.changedOnDisk() || confirm(GTK_WINDOW(ui.win), "The settings file was changed outside PingMonster. Replace it with the current settings?", "Replace")) {
        captureWindow();
        changed(ui.app.save());
    }
    ui.busy = false;
    refresh(true);
}

/**
 * @brief Saves the settings under a name chosen by the user, and uses that file from now on.
 */
void saveFileAs() {
    if (ui.busy) return;
    ui.busy = true;
    std::filesystem::path file = ui.app.file();
    if (chooseFile(GTK_WINDOW(ui.win), true, file)) {
        captureWindow();
        const std::string err = ui.app.saveAs(file);
        applyWindowOptions();
        changed(err);
    }
    ui.busy = false;
    refresh(true);
}

/**
 * @brief Opens the subnet scan and adds the hosts chosen there.
 */
void scanSubnet() {
    if (ui.busy) return;
    ui.busy = true;
    const std::vector<FoundHost> hosts = scanDialog(GTK_WINDOW(ui.win), ui.app);
    if (!hosts.empty()) {
        Config c = ui.app.cfg;
        addScanned(c, hosts);
        changed(ui.app.commit(c));
    }
    ui.busy = false;
    refresh(true);
}

/**
 * @brief Adds an item to a menu.
 *
 * @param[in] menu Menu to add to.
 * @param[in] text Item text, with an underscore before the access key.
 * @param[in] fn Function to call when the item is chosen.
 * @return The new item.
 */
GtkWidget* addItem(GtkWidget* menu, const char* text, std::function<void()> fn) {
    GtkWidget* i = gtk_menu_item_new_with_mnemonic(text);
    onSignal(i, "activate", std::move(fn));
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), i);
    return i;
}

/**
 * @brief Folds or unfolds every group and saves the change.
 *
 * @param[in] collapsed True to fold.
 */
void collapseAll(bool collapsed) {
    Config c = ui.app.cfg;
    c.collapseAll(collapsed);
    changed(ui.app.commit(c));
}

/**
 * @brief Opens the context menu for a host or a group.
 *
 * @param[in] id Host id; ignored for a group.
 * @param[in] group Group name; empty for the ungrouped hosts or an empty part of the list. Ignored for a
 *     host.
 * @param[in] isGroup True unless the menu is for a host.
 * @param[in] ev Mouse event that opened the menu, or nullptr if it was opened from the keyboard.
 * @param[in] at Widget to open over when @p ev is nullptr.
 */
void popup(int id, const std::string& group, bool isGroup, GdkEvent* ev, GtkWidget* at) {
    GtkWidget* menu = gtk_menu_new();
    gtk_menu_attach_to_widget(GTK_MENU(menu), ui.win, nullptr);
    if (isGroup) {
        const Group* g = ui.app.cfg.findGroup(group);
        if (g) {
            addItem(menu, g->enabled ? "Pause group" : "Resume group", [group] { toggleGroup(group); });
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
        }
    } else {
        const Host* h = ui.app.cfg.findHost(id);
        if (!h) { gtk_widget_destroy(menu); return; }
        addItem(menu, "Ping now", [id] { ui.app.monitor.pingNow(id); });
        addItem(menu, h->enabled ? "Pause" : "Resume", [id] { toggleHost(id, &Host::enabled); });
        addItem(menu, h->pinned ? "Move to scrolling list" : "Always show", [id] { toggleHost(id, &Host::pinned); });
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
        addItem(menu, "Edit\xE2\x80\xA6", [id] { editHost(id); });
        addItem(menu, "Remove\xE2\x80\xA6", [id] { removeHost(id); });
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    }
    addItem(menu, "Expand all groups", [] { collapseAll(false); });
    addItem(menu, "Collapse all groups", [] { collapseAll(true); });
    gtk_widget_show_all(menu);
    g_signal_connect(menu, "selection-done", G_CALLBACK(+[](GtkWidget* m, gpointer) {
        g_idle_add([](gpointer w) -> gboolean { gtk_widget_destroy(GTK_WIDGET(w)); return G_SOURCE_REMOVE; }, m);
    }), nullptr);
    if (ev) gtk_menu_popup_at_pointer(GTK_MENU(menu), ev);
    else gtk_menu_popup_at_widget(GTK_MENU(menu), at, GDK_GRAVITY_CENTER, GDK_GRAVITY_NORTH_WEST, nullptr);
}

// ---- list -------------------------------------------------------------------

/**
 * @brief Writes one row into the list model.
 *
 * @param[in] it Row to write.
 * @param[in] r Values to show.
 */
void setRow(GtkTreeIter* it, const Row& r) {
    const Color bg = ui.app.cfg.colors[int(r.state)];
    gtk_tree_store_set(ui.store, it,
        0, r.cells[0].c_str(), 1, r.cells[1].c_str(), 2, r.cells[2].c_str(),
        3, r.cells[3].c_str(), 4, r.cells[4].c_str(), 5, r.cells[5].c_str(),
        COL_ID, r.hostId, COL_GROUP, r.group.c_str(), COL_ISGROUP, r.isGroup,
        COL_WEIGHT, r.isGroup || ui.app.cfg.listFontBold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL,
        COL_BG, r.isGroup ? nullptr : colorHex(bg).c_str(), COL_FG, r.isGroup ? nullptr : colorHex(textOn(bg)).c_str(), -1);
}

/**
 * @brief Copies the current view into the list.
 *
 * @param[in] rebuild True to recreate all rows, false to update the existing rows and so keep the
 *     selection and scroll position.
 */
void fillTree(bool rebuild) {
    ui.filling = true;
    GtkTreeModel* m = GTK_TREE_MODEL(ui.store);
    if (rebuild) {
        gtk_tree_store_clear(ui.store);
        GtkTreeIter parent, it;
        for (auto& r : ui.view.rows) {
            gtk_tree_store_append(ui.store, r.isGroup ? &parent : &it, r.isGroup ? nullptr : &parent);
            setRow(r.isGroup ? &parent : &it, r);
        }
        int n = 0;
        for (auto& r : ui.view.rows) {
            if (!r.isGroup) continue;
            GtkTreePath* p = gtk_tree_path_new_from_indices(n++, -1);
            if (!r.collapsed) gtk_tree_view_expand_row(GTK_TREE_VIEW(ui.tree), p, FALSE);
            gtk_tree_path_free(p);
        }
    } else {
        GtkTreeIter parent, it;
        bool haveParent = false, first = true;
        for (auto& r : ui.view.rows) {
            if (r.isGroup) {
                haveParent = haveParent ? gtk_tree_model_iter_next(m, &parent) : gtk_tree_model_get_iter_first(m, &parent);
                if (!haveParent) break;
                setRow(&parent, r);
                first = true;
            } else {
                bool ok = first ? gtk_tree_model_iter_children(m, &it, &parent) : gtk_tree_model_iter_next(m, &it);
                first = false;
                if (ok) setRow(&it, r);
            }
        }
    }
    ui.filling = false;
}

/**
 * @brief Reads what a list row stands for.
 *
 * @param[in] path Row path; may be nullptr.
 * @param[out] id Host id.
 * @param[out] group Group name.
 * @param[out] isGroup True for a group heading.
 * @return True if the row exists; otherwise the outputs are unchanged.
 */
bool rowAt(GtkTreePath* path, int& id, std::string& group, bool& isGroup) {
    GtkTreeIter it;
    if (!path || !gtk_tree_model_get_iter(GTK_TREE_MODEL(ui.store), &it, path)) return false;
    char* g = nullptr;
    gboolean ig = FALSE;
    gtk_tree_model_get(GTK_TREE_MODEL(ui.store), &it, COL_ID, &id, COL_GROUP, &g, COL_ISGROUP, &ig, -1);
    group = g ? g : "";
    isGroup = ig;
    g_free(g);
    return true;
}

/**
 * @brief Remembers that the user folded or unfolded a group.
 *
 * The change is saved with the next one or on exit.
 *
 * @param[in] it Group row.
 * @param[in] collapsed True if it is now folded.
 */
void onExpanded(GtkTreeIter* it, bool collapsed) {
    if (ui.filling) return;
    char* g = nullptr;
    gtk_tree_model_get(GTK_TREE_MODEL(ui.store), it, COL_GROUP, &g, -1);
    ui.app.cfg.setCollapsed(g ? g : "", collapsed);        // saved with the next change or on exit
    g_free(g);
    ui.view = ui.app.view(false);          // keep the shape in step
}

// ---- tiles ------------------------------------------------------------------

constexpr int kMinList = 110;              ///< Height kept for the list before tiles become one line high.

/**
 * @brief Arranges the tiles for the current window size.
 *
 * @param[in] width Width in pixels of the area shared by tiles and list.
 * @param[in] height Height in pixels of that area.
 * @return The layout.
 */
TileLayout currentTiles(int width, int height) {
    return layoutTiles(int(ui.view.tiles.size()), width, std::max(0, height - kMinList), screenScale(), fontZoom());
}

/**
 * @brief Divides the space between tiles and list.
 *
 * The tiles get their space first and the list takes what is left. Runs after GTK has allocated the
 * box, because a normal box cannot offer the tiles a choice between two heights. It also sets the
 * smallest window height that shows every tile.
 */
void placeChildren() {
    GtkAllocation a;
    gtk_widget_get_allocation(ui.box, &a);
    const int n = int(ui.view.tiles.size());
    TileLayout t = currentTiles(a.width, a.height);
    const int h = n ? std::min(t.height, a.height) : 0;
    GtkAllocation top{a.x, a.y, a.width, std::max(1, h)}, rest{a.x, a.y + h, a.width, std::max(1, a.height - h)};
    if (n) gtk_widget_size_allocate(ui.tiles, &top);
    gtk_widget_size_allocate(ui.stack, &rest);

    const int need = n ? layoutTiles(n, a.width, 0, screenScale(), fontZoom()).height : 0;    // smallest height that shows every tile
    if (need != ui.tileMin) {
        ui.tileMin = need;
        g_idle_add([](gpointer) -> gboolean {
            if (ui.win) gtk_widget_set_size_request(ui.tiles, -1, ui.tileMin);
            return G_SOURCE_REMOVE;
        }, nullptr);
    }
}

/**
 * @brief Draws one line of text, shortened with an ellipsis if needed.
 *
 * @param[in] cr Cairo context to draw on.
 * @param[in] w Widget being drawn.
 * @param[in] s Text in UTF-8.
 * @param[in] x Left edge in pixels.
 * @param[in] y Vertical center in pixels.
 * @param[in] width Available width in pixels.
 * @param[in] bold True for bold text.
 * @param[in] scale Font size relative to the system font.
 * @param[in] right True to align the text to the right.
 * @param[out] used Receives the text width in pixels; may be nullptr.
 */
void drawText(cairo_t* cr, GtkWidget* w, const std::string& s, int x, int y, int width, bool bold, double scale, bool right = false, int* used = nullptr) {
    PangoLayout* l = gtk_widget_create_pango_layout(w, s.c_str());
    PangoFontDescription* f = listFontOf(ui.app.cfg);
    if (bold) pango_font_description_set_weight(f, PANGO_WEIGHT_BOLD);
    pango_font_description_set_size(f, int(systemFontSize() * scale * PANGO_SCALE));
    pango_layout_set_font_description(l, f);
    pango_layout_set_width(l, std::max(0, width) * PANGO_SCALE);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_single_paragraph_mode(l, TRUE);
    if (right) pango_layout_set_alignment(l, PANGO_ALIGN_RIGHT);
    int pw, ph;
    pango_layout_get_pixel_size(l, &pw, &ph);
    if (used) *used = pw;
    cairo_move_to(cr, x, y - ph / 2.0);    // y is the vertical center
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
}

/**
 * @brief Draws the tiles ("draw" signal).
 *
 * @param[in] w Drawing area.
 * @param[in] cr Cairo context to draw on.
 * @return FALSE, so that GTK continues as usual.
 */
gboolean onDrawTiles(GtkWidget* w, cairo_t* cr, gpointer) {
    GtkAllocation a;
    gtk_widget_get_allocation(ui.box, &a);
    TileLayout t = currentTiles(a.width, a.height);
    for (size_t i = 0; i < ui.view.tiles.size(); ++i) {
        const Tile& tile = ui.view.tiles[i];
        int x, y;
        t.rect(int(i), x, y);
        const Color bg = ui.app.cfg.colors[int(tile.state)], fg = textOn(bg);
        const double r = 5 * t.scale, font = t.scale / screenScale();
        auto sz = [&](double v) { return int(v * t.scale); };
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + t.tileW - r, y + r, r, -G_PI / 2, 0);
        cairo_arc(cr, x + t.tileW - r, y + t.tileH - r, r, 0, G_PI / 2);
        cairo_arc(cr, x + r, y + t.tileH - r, r, G_PI / 2, G_PI);
        cairo_arc(cr, x + r, y + r, r, G_PI, 1.5 * G_PI);
        cairo_close_path(cr);
        cairo_set_source_rgb(cr, bg.r / 255.0, bg.g / 255.0, bg.b / 255.0);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, fg.r / 255.0, fg.g / 255.0, fg.b / 255.0);
        if (t.compact) {
            int used = 0;
            drawText(cr, w, tile.status, x + t.tileW / 2, y + t.tileH / 2, t.tileW / 2 - sz(8), false, 0.95 * font, true, &used);
            drawText(cr, w, tile.name, x + sz(8), y + t.tileH / 2, t.tileW - used - sz(24), true, 1.05 * font);
        } else {
            drawText(cr, w, tile.name, x + sz(10), y + t.tileH * 3 / 10, t.tileW - sz(20), true, 1.1 * font);
            drawText(cr, w, tile.status, x + sz(10), y + t.tileH * 7 / 10, t.tileW - sz(20), false, font);
        }
    }
    return FALSE;
}

/**
 * @brief Finds the tile under the pointer.
 *
 * @param[in] x Horizontal position in the drawing area.
 * @param[in] y Vertical position in the drawing area.
 * @return Tile index, or -1.
 */
int tileAt(double x, double y) {
    GtkAllocation a;
    gtk_widget_get_allocation(ui.box, &a);
    return currentTiles(a.width, a.height).hit(int(x), int(y), int(ui.view.tiles.size()));
}

// ---- refresh ----------------------------------------------------------------

/**
 * @brief Updates the window if any status has changed.
 *
 * @param[in] force True to update even if no status has changed.
 */
void refresh(bool force) {
    const uint64_t v = ui.app.monitor.version();
    if (!force && v == ui.seen) return;
    ui.seen = v;
    const std::string oldShape = ui.view.shape;
    const size_t oldTiles = ui.view.tiles.size();
    ui.view = ui.app.view(false);
    fillTree(ui.view.shape != oldShape);
    if (ui.view.tiles.size() != oldTiles) gtk_widget_queue_resize(ui.box);
    gtk_widget_set_visible(ui.tiles, !ui.view.tiles.empty());
    gtk_widget_queue_draw(ui.tiles);
    gtk_label_set_text(GTK_LABEL(ui.status), ui.view.summary.c_str());
    gtk_button_set_label(GTK_BUTTON(ui.pauseBtn), ui.app.pauseAll ? "Resume all" : "Pause all");
    gtk_stack_set_visible_child(GTK_STACK(ui.stack), ui.app.cfg.hosts.empty() ? ui.empty : ui.scroll);
}

/**
 * @brief Runs every 200 ms: shows new results and, about once a second, checks the settings file
 *     for outside edits.
 *
 * @return G_SOURCE_CONTINUE, to keep the timer running.
 */
gboolean onTick(gpointer) {
    ++ui.ticks;
    if (!ui.busy && ui.saveAt && ui.ticks >= ui.saveAt) {
        ui.saveAt = 0;
        const std::string err = ui.app.saveOnExit();       // skipped if the file was just edited elsewhere
        if (!err.empty()) changed(err);
    }
    if (!ui.busy && ui.ticks % 5 == 0) {
        std::vector<std::string> w;
        if (ui.app.pollReload(w)) { applyWindowOptions(); refresh(true); showWarnings(w); }
    }
    refresh();
    return G_SOURCE_CONTINUE;
}

/**
 * @brief Pauses or resumes all pinging.
 *
 * This is not saved.
 */
void pauseAll() {
    ui.app.pauseAll = !ui.app.pauseAll;
    ui.app.apply();
    refresh(true);
}

/**
 * @brief Adds a button to the toolbar.
 *
 * @param[in] bar Toolbar box.
 * @param[in] text Label, with an underscore before the access key.
 * @param[in] fn Function to call when clicked.
 * @return The new button.
 */
GtkWidget* toolButton(GtkWidget* bar, const char* text, std::function<void()> fn) {
    GtkWidget* b = gtk_button_new_with_mnemonic(text);
    onSignal(b, "clicked", std::move(fn));
    gtk_box_pack_start(GTK_BOX(bar), b, FALSE, FALSE, 0);
    return b;
}

/**
 * @brief Gives all windows the program icon, from images built into the program so that it also works
 *        when PingMonster is not installed.
 */
void setIcon() {
    GList* icons = nullptr;
    for (const char* size : {"16", "32", "48", "128"}) {
        const std::string path = std::string("/pingmonster/icons/pingmonster-") + size + ".png";
        if (GdkPixbuf* p = gdk_pixbuf_new_from_resource(path.c_str(), nullptr)) icons = g_list_append(icons, p);
    }
    gtk_window_set_default_icon_list(icons);
    g_list_free_full(icons, g_object_unref);
}

/**
 * @brief Creates the main window and connects its signals.
 */
void build() {
    ui.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    setIcon();
    gtk_window_set_default_size(GTK_WINDOW(ui.win), ui.app.cfg.winW, ui.app.cfg.winH);
    if (ui.app.cfg.winMaximized) gtk_window_maximize(GTK_WINDOW(ui.win));

    GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(ui.win), outer);

    GtkAccelGroup* keys = gtk_accel_group_new();
    gtk_window_add_accel_group(GTK_WINDOW(ui.win), keys);
    g_object_unref(keys);
    GtkWidget* menuBar = gtk_menu_bar_new();
    gtk_box_pack_start(GTK_BOX(outer), menuBar, FALSE, FALSE, 0);
    GtkWidget* fileItem = gtk_menu_item_new_with_mnemonic("_File");
    gtk_menu_shell_append(GTK_MENU_SHELL(menuBar), fileItem);
    GtkWidget* fileMenu = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(fileItem), fileMenu);
    const auto ctrl = GDK_CONTROL_MASK, shift = GDK_SHIFT_MASK;
    auto key = [&](GtkWidget* item, guint k, int mods) {
        gtk_widget_add_accelerator(item, "activate", keys, k, GdkModifierType(mods), GTK_ACCEL_VISIBLE);
    };
    key(addItem(fileMenu, "_Open\xE2\x80\xA6", openFile), GDK_KEY_o, ctrl);
    key(addItem(fileMenu, "_Save", saveFile), GDK_KEY_s, ctrl);
    key(addItem(fileMenu, "Save _As\xE2\x80\xA6", saveFileAs), GDK_KEY_s, ctrl | shift);
    gtk_menu_shell_append(GTK_MENU_SHELL(fileMenu), gtk_separator_menu_item_new());
    key(addItem(fileMenu, "_Quit", [] { gtk_window_close(GTK_WINDOW(ui.win)); }), GDK_KEY_q, ctrl);

    GtkWidget* viewItem = gtk_menu_item_new_with_mnemonic("_View");
    gtk_menu_shell_append(GTK_MENU_SHELL(menuBar), viewItem);
    GtkWidget* viewMenu = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(viewItem), viewMenu);
    key(addItem(viewMenu, "_Larger font", [] { zoomFont(1); }), GDK_KEY_plus, 0);
    key(addItem(viewMenu, "_Smaller font", [] { zoomFont(-1); }), GDK_KEY_minus, 0);
    key(addItem(viewMenu, "System font si_ze", [] { zoomFont(0); }), GDK_KEY_0, ctrl);

    gtk_menu_shell_append(GTK_MENU_SHELL(viewMenu), gtk_separator_menu_item_new());
    addItem(viewMenu, "_Expand all groups", [] { collapseAll(false); });
    addItem(viewMenu, "_Collapse all groups", [] { collapseAll(true); });

    GtkWidget* toolsItem = gtk_menu_item_new_with_mnemonic("_Tools");
    gtk_menu_shell_append(GTK_MENU_SHELL(menuBar), toolsItem);
    GtkWidget* toolsMenu = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(toolsItem), toolsMenu);
    key(addItem(toolsMenu, "Scan sub_net\xE2\x80\xA6", scanSubnet), GDK_KEY_n, ctrl);

    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(bar), 6);
    gtk_box_pack_start(GTK_BOX(outer), bar, FALSE, FALSE, 0);
    toolButton(bar, "_Add host\xE2\x80\xA6", [] { editHost(0); });
    toolButton(bar, "Ping all _now", [] { ui.app.monitor.pingNow(); });
    ui.pauseBtn = toolButton(bar, "Pause all", pauseAll);
    GtkWidget* set = gtk_button_new_with_mnemonic("_Settings\xE2\x80\xA6");
    onSignal(set, "clicked", openSettings);
    gtk_box_pack_end(GTK_BOX(bar), set, FALSE, FALSE, 0);

    ui.box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(outer), ui.box, TRUE, TRUE, 0);
    ui.tiles = gtk_drawing_area_new();
    gtk_widget_set_no_show_all(ui.tiles, TRUE);
    gtk_widget_add_events(ui.tiles, GDK_BUTTON_PRESS_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
    g_signal_connect(ui.tiles, "scroll-event", G_CALLBACK(onScroll), nullptr);
    gtk_widget_set_has_tooltip(ui.tiles, TRUE);
    g_signal_connect(ui.tiles, "draw", G_CALLBACK(onDrawTiles), nullptr);
    g_signal_connect(ui.tiles, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* e, gpointer) -> gboolean {
        int i = tileAt(e->x, e->y);
        if (i < 0) return FALSE;
        const int id = ui.view.tiles[i].hostId;
        if (e->type == GDK_BUTTON_PRESS && e->button == 3) popup(id, "", false, reinterpret_cast<GdkEvent*>(e), nullptr);
        else if (e->type == GDK_2BUTTON_PRESS && e->button == 1) editHost(id);
        return TRUE;
    }), nullptr);
    g_signal_connect(ui.tiles, "query-tooltip", G_CALLBACK(+[](GtkWidget*, int x, int y, gboolean, GtkTooltip* tip, gpointer) -> gboolean {
        int i = tileAt(x, y);
        if (i < 0) return FALSE;
        gtk_tooltip_set_text(tip, ui.view.tiles[i].tip.c_str());
        return TRUE;
    }), nullptr);
    gtk_box_pack_start(GTK_BOX(ui.box), ui.tiles, FALSE, FALSE, 0);

    ui.stack = gtk_stack_new();
    gtk_box_pack_start(GTK_BOX(ui.box), ui.stack, TRUE, TRUE, 0);
    ui.scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(ui.scroll), FALSE);
    gtk_container_add(GTK_CONTAINER(ui.stack), ui.scroll);
    ui.empty = gtk_label_new("No hosts yet.\nChoose \"Add host\", or use Tools > Scan subnet to find some.");
    gtk_label_set_justify(GTK_LABEL(ui.empty), GTK_JUSTIFY_CENTER);
    gtk_container_add(GTK_CONTAINER(ui.stack), ui.empty);
    g_signal_connect_after(ui.box, "size-allocate", G_CALLBACK(+[](GtkWidget*, GdkRectangle*, gpointer) { placeChildren(); }), nullptr);

    ui.store = gtk_tree_store_new(COL_COUNT, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                  G_TYPE_INT, G_TYPE_STRING, G_TYPE_BOOLEAN, G_TYPE_INT, G_TYPE_STRING, G_TYPE_STRING);
    ui.tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ui.store));
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(ui.tree), TRUE);
    for (int i = 0; i < kColumns; ++i) {
        GtkCellRenderer* cell = gtk_cell_renderer_text_new();
        GtkTreeViewColumn* c = gtk_tree_view_column_new_with_attributes(kColumnTitles[i], cell, "text", i, "weight", COL_WEIGHT, nullptr);
        if (i == 1) {
            gtk_tree_view_column_add_attribute(c, cell, "cell-background", COL_BG);
            gtk_tree_view_column_add_attribute(c, cell, "foreground", COL_FG);
        }
        gtk_tree_view_column_set_resizable(c, TRUE);
        gtk_tree_view_column_set_sizing(c, GTK_TREE_VIEW_COLUMN_FIXED);
        static const int widths[] = {210, 125, 80, 165, 80, 70};
        gtk_tree_view_column_set_fixed_width(c, widths[i]);
        if (i == 3) gtk_tree_view_column_set_expand(c, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(ui.tree), c);
    }
    gtk_container_add(GTK_CONTAINER(ui.scroll), ui.tree);
    g_signal_connect(ui.tree, "scroll-event", G_CALLBACK(onScroll), nullptr);
    ui.fontCss = gtk_css_provider_new();
    gtk_style_context_add_provider(gtk_widget_get_style_context(ui.tree), GTK_STYLE_PROVIDER(ui.fontCss), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_signal_connect(ui.tree, "row-expanded", G_CALLBACK(+[](GtkTreeView*, GtkTreeIter* it, GtkTreePath*, gpointer) { onExpanded(it, false); }), nullptr);
    g_signal_connect(ui.tree, "row-collapsed", G_CALLBACK(+[](GtkTreeView*, GtkTreeIter* it, GtkTreePath*, gpointer) { onExpanded(it, true); }), nullptr);
    g_signal_connect(ui.tree, "row-activated", G_CALLBACK(+[](GtkTreeView* t, GtkTreePath* p, GtkTreeViewColumn*, gpointer) {
        int id; std::string g; bool ig;
        if (!rowAt(p, id, g, ig)) return;
        if (!ig) editHost(id);
        else if (gtk_tree_view_row_expanded(t, p)) gtk_tree_view_collapse_row(t, p);
        else gtk_tree_view_expand_row(t, p, FALSE);
    }), nullptr);
    g_signal_connect(ui.tree, "button-press-event", G_CALLBACK(+[](GtkWidget* t, GdkEventButton* e, gpointer) -> gboolean {
        if (e->type != GDK_BUTTON_PRESS || e->button != 3 || e->window != gtk_tree_view_get_bin_window(GTK_TREE_VIEW(t))) return FALSE;
        GtkTreePath* p = nullptr;
        if (!gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(t), int(e->x), int(e->y), &p, nullptr, nullptr, nullptr)) {
            popup(0, "", true, reinterpret_cast<GdkEvent*>(e), nullptr);       // below the last row
            return TRUE;
        }
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(t), p, nullptr, FALSE);
        int id; std::string g; bool ig;
        if (rowAt(p, id, g, ig)) popup(id, g, ig, reinterpret_cast<GdkEvent*>(e), nullptr);
        gtk_tree_path_free(p);
        return TRUE;
    }), nullptr);
    g_signal_connect(ui.tree, "popup-menu", G_CALLBACK(+[](GtkWidget* t, gpointer) -> gboolean {
        GtkTreePath* p = nullptr;
        gtk_tree_view_get_cursor(GTK_TREE_VIEW(t), &p, nullptr);
        int id; std::string g; bool ig;
        if (rowAt(p, id, g, ig)) popup(id, g, ig, nullptr, t);
        if (p) gtk_tree_path_free(p);
        return TRUE;
    }), nullptr);

    ui.status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(ui.status), 0);
    gtk_label_set_ellipsize(GTK_LABEL(ui.status), PANGO_ELLIPSIZE_END);
    g_object_set(ui.status, "margin", 6, nullptr);
    gtk_box_pack_end(GTK_BOX(outer), ui.status, FALSE, FALSE, 0);

    g_signal_connect(ui.win, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer) -> gboolean {
        if (!(e->state & GDK_MOD1_MASK)) {
            switch (e->keyval) {
            case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add: zoomFont(1); return TRUE;
            case GDK_KEY_minus: case GDK_KEY_KP_Subtract: zoomFont(-1); return TRUE;
            case GDK_KEY_0: case GDK_KEY_KP_0: if (e->state & GDK_CONTROL_MASK) { zoomFont(0); return TRUE; } break;
            }
        }
        if (e->keyval == GDK_KEY_F5) { ui.app.monitor.pingNow(); return TRUE; }
        if (e->keyval == GDK_KEY_comma && (e->state & GDK_CONTROL_MASK)) { openSettings(); return TRUE; }
        return FALSE;
    }), nullptr);
    g_signal_connect(ui.win, "delete-event", G_CALLBACK(+[](GtkWidget*, GdkEvent*, gpointer) -> gboolean {
        captureWindow();
        std::string err = ui.app.saveOnExit();
        if (!err.empty()) message(GTK_WINDOW(ui.win), GTK_MESSAGE_ERROR, err);
        return FALSE;
    }), nullptr);
    g_signal_connect(ui.win, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer) { ui.win = nullptr; gtk_main_quit(); }), nullptr);
    applyWindowOptions();
}

} // namespace

/**
 * @brief Starts the Linux program.
 *
 * @param[in] argc Number of arguments.
 * @param[in] argv Arguments: GTK options, then an optional settings file, or --help.
 * @return 0 on success, 1 if there is no display, 2 if the arguments are not valid.
 */
int main(int argc, char** argv) {
    const bool haveDisplay = gtk_init_check(&argc, &argv);     // also removes GTK's own options
    const CommandLine args = parseCommandLine(std::vector<std::string>(argv + 1, argv + argc));
    if (args.help || !args.valid) {
        std::fputs(kUsage, args.help && args.valid ? stdout : stderr);
        return args.help && args.valid ? 0 : 2;
    }
    if (!haveDisplay) {
        std::fputs("pingmonster: cannot open a window because no display is available.\n", stderr);
        return 1;
    }
    std::filesystem::path file = args.file;
    pingInit();
    std::error_code ec;
    if (file.empty()) file = App::defaultPath(std::filesystem::read_symlink("/proc/self/exe", ec).parent_path());
    ui.app.keepsLog = true;
    std::vector<std::string> warnings = ui.app.open(file);
    build();
    gtk_widget_show_all(ui.win);
    refresh(true);
    g_timeout_add(200, onTick, nullptr);
    showWarnings(warnings);
    if (ui.win) gtk_main();
    return 0;
}
