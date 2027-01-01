/**
 * @file src/win32/main_win.cpp
 * @brief PingMonster for Windows: the Win32 main window and program entry point.
 *
 * All functions here run on the UI thread.
 */
#include "ui.h"
#include <shellapi.h>
#include <algorithm>
#include <iterator>

using namespace pm;

namespace {

/** @brief Ids of child windows and the timer. */
enum {
    ID_TILES = 50,                         ///< Tiles window.
    ID_LIST = 51,                          ///< Host list.
    ID_STATUS = 52,                        ///< Status bar.
    TIMER = 1                              ///< Refresh timer.
};

/** @brief Everything that belongs to the main window. */
struct Ui {
    App app;                               ///< The application.
    HWND win = nullptr;                    ///< Main window.
    HWND tiles = nullptr;                  ///< Window that draws the tiles.
    HWND list = nullptr;                   ///< Host list, a virtual list view fed from Ui::view.
    HWND status = nullptr;                 ///< Status bar.
    HWND empty = nullptr;                  ///< Hint shown when there are no hosts.
    HWND tip = nullptr;                    ///< Tooltip for the tiles.
    HWND buttons[4] = {};                  ///< Toolbar buttons, from left to right.
    HFONT font = nullptr;                  ///< Font of buttons and the status bar.
    HFONT listFont = nullptr;              ///< Font of the host list.
    HFONT listBold = nullptr;              ///< Font of the group headings.
    HFONT tileFont = nullptr;              ///< Font of the tiles.
    HFONT tileBold = nullptr;              ///< Font of the tile names.
    double columnScale = 0;                ///< Scale that the column widths match; 0 before they are set.
    int wheel = 0;                         ///< Mouse wheel movement not yet turned into a font step.
    int saveAt = 0;                        ///< Timer tick at which to save a new font size; 0 for none.
    View view;                             ///< What is currently shown.
    TileLayout layout;                     ///< Current arrangement of the tiles.
    uint64_t seen = 0;                     ///< Monitor::version() of what is shown.
    int ticks = 0;                         ///< Number of timer ticks.
    int dpi = 96;                          ///< Resolution the window is laid out for.
    int tipTile = -1;                      ///< Tile under the pointer, or -1.
    bool busy = false;                     ///< True while a dialog is open.
    int menuHost = 0;                      ///< Host the context menu acts on; 0 for a group.
    std::string menuGroup;                 ///< Group the context menu acts on.
    std::wstring tipText;                  ///< Holds the tooltip text while it is shown.
};

Ui ui;                                     ///< The main window.

/**
 * @brief Scales a length to the resolution of the main window.
 *
 * @param[in] v Length at 96 DPI.
 * @return Length in pixels.
 */
int px(int v) { return MulDiv(v, ui.dpi, 96); }
void refresh(bool force = false);
void place();

/** @brief Marks the window as busy for as long as the object exists. */
struct Busy {
    bool before = ui.busy;                 ///< Value to restore, so that uses can be nested.

    /** @brief Sets Ui::busy. */
    Busy() { ui.busy = true; }

    /** @brief Restores Ui::busy. */
    ~Busy() { ui.busy = before; }
};

/**
 * @brief Updates the window after a change to the settings.
 *
 * @param[in] err Message from saving; shown to the user unless empty.
 */
void changed(const std::string& err) {
    refresh(true);
    if (!err.empty()) message(ui.win, MB_ICONERROR, err);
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
    Busy b;
    message(ui.win, MB_ICONWARNING, t);
}

/**
 * @brief Gets the size of the host list font relative to the system font.
 *
 * @return Zoom factor.
 */
double fontZoom() {
    const int size = ui.app.cfg.listFontSize;
    return size ? double(size) / kSystemFontSize : 1;
}

/**
 * @brief Replaces a font handle.
 *
 * @param[in,out] font Handle to replace; the old font is deleted.
 * @param[in] f Description of the new font.
 */
void replaceFont(HFONT& font, const LOGFONTW& f) {
    HFONT old = font;
    font = CreateFontIndirectW(&f);
    DeleteObject(old);
}

/**
 * @brief Applies the host list font to the list and scales the columns to match.
 */
void applyFont() {
    const double points = kSystemFontSize * fontZoom();
    HFONT old = ui.listFont;               // deleted only when the list no longer uses it
    LOGFONTW f = listFontOf(ui.app.cfg, points, ui.dpi, false);
    ui.listFont = CreateFontIndirectW(&f);
    SendMessageW(ui.list, WM_SETREDRAW, FALSE, 0);         // one repaint instead of one per column
    SendMessageW(ui.list, WM_SETFONT, reinterpret_cast<WPARAM>(ui.listFont), TRUE);
    DeleteObject(old);
    replaceFont(ui.listBold, listFontOf(ui.app.cfg, points, ui.dpi, true));

    static const int widths[kColumns] = {205, 120, 75, 175, 85, 70};
    const double scale = ui.dpi / 96.0 * fontZoom();
    if (scale != ui.columnScale) {
        for (int i = 0; i < kColumns; ++i) {
            const double now = ui.columnScale > 0 ? ListView_GetColumnWidth(ui.list, i) / ui.columnScale : widths[i];
            ListView_SetColumnWidth(ui.list, i, int(now * scale + 0.5));
        }
        ui.columnScale = scale;
    }
    SendMessageW(ui.list, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(ui.list, nullptr, nullptr, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);
}

/**
 * @brief Changes the size of the host list font. It is saved about a second after the last change.
 *
 * @param[in] steps Points to add, negative for a smaller font, or 0 for the system size.
 */
void zoomFont(int steps) {
    if (ui.busy || !ui.app.cfg.zoomFont(steps, kSystemFontSize)) return;
    applyFont();
    place();
    ui.saveAt = ui.ticks + 5;
}

/**
 * @brief Applies the "keep on top" setting and the title to the main window.
 */
void applyWindowOptions() {
    SetWindowPos(ui.win, ui.app.cfg.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowTextW(ui.win, wide(ui.app.title()).c_str());
    applyFont();
    place();
}

/**
 * @brief Copies the window position and size into the settings, ready to be saved.
 */
void captureWindow() {
    WINDOWPLACEMENT p{};
    p.length = sizeof p;
    GetWindowPlacement(ui.win, &p);
    Config& c = ui.app.cfg;
    c.winMaximized = p.showCmd == SW_SHOWMAXIMIZED || (p.showCmd == SW_SHOWMINIMIZED && (p.flags & WPF_RESTORETOMAXIMIZED));
    c.winX = p.rcNormalPosition.left;
    c.winY = p.rcNormalPosition.top;
    c.winPosValid = true;
    // Sizes are stored for 96 DPI so the file works on any screen.
    c.winW = MulDiv(p.rcNormalPosition.right - p.rcNormalPosition.left, 96, ui.dpi);
    c.winH = MulDiv(p.rcNormalPosition.bottom - p.rcNormalPosition.top, 96, ui.dpi);
}

// ---- commands -----------------------------------------------------------------

/**
 * @brief Opens the dialog to add or edit a host, then saves the result.
 *
 * @param[in] id Host id, or 0 to add a host.
 */
void editHost(int id) {                    // 0 = add
    if (ui.busy) return;
    Busy b;
    Config c = ui.app.cfg;
    Host h;
    h.interval = c.defaultInterval;
    if (const Host* old = c.findHost(id)) h = *old;
    if (!hostDialog(ui.win, c, h)) return;
    if (Host* old = c.findHost(id)) *old = h;
    else c.addHost(h);
    changed(ui.app.commit(c));
}

/**
 * @brief Removes a host after asking the user.
 *
 * @param[in] id Host id.
 */
void removeHost(int id) {
    const Host* h = ui.app.cfg.findHost(id);
    if (!h || ui.busy) return;
    Busy b;
    if (!confirm(ui.win, "Remove " + h->name + " from the list?")) return;
    Config c = ui.app.cfg;
    c.removeHost(id);
    changed(ui.app.commit(c));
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
 * @brief Opens the Settings window unless another dialog is open.
 */
void openSettings() {
    if (ui.busy) return;
    Busy b;
    settingsDialog(ui.win, ui.app, [] { applyWindowOptions(); refresh(true); });
    refresh(true);
}

/**
 * @brief Opens another settings file chosen by the user.
 */
void openFile() {
    if (ui.busy) return;
    Busy b;
    std::filesystem::path file = ui.app.file();
    if (chooseFile(ui.win, false, file)) {
        std::vector<std::string> warnings;
        captureWindow();
        const std::string err = ui.app.openOther(file, warnings);
        applyWindowOptions();
        changed(err);
        showWarnings(warnings);
    }
}

/**
 * @brief Saves the current settings file.
 */
void saveFile() {
    if (ui.busy) return;
    Busy b;
    if (!ui.app.changedOnDisk() || confirm(ui.win, "The settings file was changed outside PingMonster. Replace it with the current settings?")) {
        captureWindow();
        changed(ui.app.save());
    }
}

/**
 * @brief Saves the settings under a name chosen by the user, and uses that file from now on.
 */
void saveFileAs() {
    if (ui.busy) return;
    Busy b;
    std::filesystem::path file = ui.app.file();
    if (chooseFile(ui.win, true, file)) {
        captureWindow();
        const std::string err = ui.app.saveAs(file);
        applyWindowOptions();
        changed(err);
    }
}

/**
 * @brief Opens the subnet scan and adds the hosts chosen there.
 */
void scanSubnet() {
    if (ui.busy) return;
    Busy b;
    const std::vector<FoundHost> hosts = scanDialog(ui.win, ui.app);
    if (!hosts.empty()) {
        Config c = ui.app.cfg;
        addScanned(c, hosts);
        changed(ui.app.commit(c));
    }
}

/**
 * @brief Folds or unfolds a group.
 *
 * The change is saved with the next one or on exit.
 *
 * @param[in] group Group name.
 */
void collapse(const std::string& group) {
    ui.app.cfg.setCollapsed(group, !ui.app.cfg.isCollapsed(group));    // saved with the next change or on exit
    refresh(true);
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
 * @brief Carries out a toolbar button, menu item or keyboard shortcut.
 *
 * @param[in] id IDM_* command. Menu commands act on Ui::menuHost or Ui::menuGroup.
 */
void onCommand(int id) {
    switch (id) {
    case IDM_ADD: editHost(0); break;
    case IDM_PINGALL: ui.app.monitor.pingNow(); break;
    case IDM_PAUSEALL: ui.app.pauseAll = !ui.app.pauseAll; ui.app.apply(); refresh(true); break;
    case IDM_SETTINGS: openSettings(); break;
    case IDM_SCAN: scanSubnet(); break;
    case IDM_EXPAND: collapseAll(false); break;
    case IDM_COLLAPSE: collapseAll(true); break;
    case IDM_LARGER: zoomFont(1); break;
    case IDM_SMALLER: zoomFont(-1); break;
    case IDM_FONTSIZE: zoomFont(0); break;
    case IDM_OPEN: openFile(); break;
    case IDM_SAVE: saveFile(); break;
    case IDM_SAVEAS: saveFileAs(); break;
    case IDM_EXIT: PostMessageW(ui.win, WM_CLOSE, 0, 0); break;
    case IDM_PING: ui.app.monitor.pingNow(ui.menuHost); break;
    case IDM_TOGGLE: toggleHost(ui.menuHost, &Host::enabled); break;
    case IDM_PIN: toggleHost(ui.menuHost, &Host::pinned); break;
    case IDM_EDIT: editHost(ui.menuHost); break;
    case IDM_REMOVE: removeHost(ui.menuHost); break;
    case IDM_GROUP: {
        Config c = ui.app.cfg;
        if (Group* g = c.findGroup(ui.menuGroup)) { g->enabled = !g->enabled; changed(ui.app.commit(c)); }
        break;
    }
    }
}

/**
 * @brief Opens the context menu for a host or a group.
 *
 * @param[in] hostId Host id, or 0 for the group menu.
 * @param[in] group Group name; empty for the ungrouped hosts or an empty part of the list. Ignored for a
 *     host.
 * @param[in] at Screen position.
 */
void popup(int hostId, const std::string& group, POINT at) {   // hostId 0 = group menu
    HMENU m = CreatePopupMenu();
    if (!hostId) {
        const Group* g = ui.app.cfg.findGroup(group);
        if (g) {
            AppendMenuW(m, MF_STRING, IDM_GROUP, g->enabled ? L"&Pause group" : L"&Resume group");
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        }
    } else if (const Host* h = ui.app.cfg.findHost(hostId)) {
        AppendMenuW(m, MF_STRING, IDM_PING, L"Ping &now");
        AppendMenuW(m, MF_STRING, IDM_TOGGLE, h->enabled ? L"&Pause" : L"&Resume");
        AppendMenuW(m, MF_STRING, IDM_PIN, h->pinned ? L"Move to &scrolling list" : L"Always &show");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, IDM_EDIT, L"&Edit...");
        AppendMenuW(m, MF_STRING, IDM_REMOVE, L"Re&move...");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(m, MF_STRING, IDM_EXPAND, L"E&xpand all groups");
    AppendMenuW(m, MF_STRING, IDM_COLLAPSE, L"&Collapse all groups");
    ui.menuHost = hostId;
    ui.menuGroup = group;
    if (GetMenuItemCount(m) > 0) {
        int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, ui.win, nullptr);
        if (cmd) onCommand(cmd);
    }
    DestroyMenu(m);
}

// ---- layout and refresh -------------------------------------------------------

/**
 * @brief Arranges the child windows.
 *
 * The tiles get their space first and the list takes what is left.
 */
void place() {
    RECT r;
    GetClientRect(ui.win, &r);
    const int pad = px(6), bh = px(26);
    int x = pad;
    const int widths[4] = {px(92), px(100), px(92), px(92)};
    for (int i = 0; i < 4; ++i) {
        MoveWindow(ui.buttons[i], i == 3 ? std::max(x, int(r.right) - pad - widths[3]) : x, pad, widths[i], bh, TRUE);
        x += widths[i] + pad;
    }
    SendMessageW(ui.status, WM_SIZE, 0, 0);
    RECT s;
    GetWindowRect(ui.status, &s);
    const int top = bh + 2 * pad, bottom = std::max(top, int(r.bottom - (s.bottom - s.top)));
    // Always-visible tiles get their space first; the list takes what is left.
    const int n = int(ui.view.tiles.size());
    ui.layout = layoutTiles(n, r.right, std::max(0, bottom - top - px(110)), ui.dpi / 96.0, fontZoom());
    const double points = kSystemFontSize * ui.layout.scale * 96 / ui.dpi;
    replaceFont(ui.tileFont, listFontOf(ui.app.cfg, points, ui.dpi, false));
    replaceFont(ui.tileBold, listFontOf(ui.app.cfg, points, ui.dpi, true));
    const int th = n ? std::min(ui.layout.height, bottom - top) : 0;
    MoveWindow(ui.tiles, 0, top, r.right, th, TRUE);
    InvalidateRect(ui.tiles, nullptr, FALSE);
    MoveWindow(ui.list, 0, top + th, r.right, bottom - top - th, TRUE);
    MoveWindow(ui.empty, 0, top + th + px(60), r.right, px(50), TRUE);
}

/**
 * @brief Gets the selected list row.
 *
 * @return Index into View::rows, or -1.
 */
int selectedRow() { return ListView_GetNextItem(ui.list, -1, LVNI_SELECTED); }

/**
 * @brief Updates the window if any status has changed.
 *
 * The selected row stays selected if it still exists.
 *
 * @param[in] force True to update even if no status has changed.
 */
void refresh(bool force) {
    const uint64_t v = ui.app.monitor.version();
    if (!force && v == ui.seen) return;
    ui.seen = v;
    const std::string oldShape = ui.view.shape;
    const size_t oldTiles = ui.view.tiles.size();
    const int sel = selectedRow();
    Row old;
    if (sel >= 0 && sel < int(ui.view.rows.size())) old = ui.view.rows[sel];
    ui.view = ui.app.view(true);

    if (ui.view.shape != oldShape || oldShape.empty()) {
        ListView_SetItemCountEx(ui.list, int(ui.view.rows.size()), LVSICF_NOSCROLL);
        ListView_SetItemState(ui.list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        if (sel >= 0)
            for (size_t i = 0; i < ui.view.rows.size(); ++i) {
                const Row& r = ui.view.rows[i];
                if (r.isGroup == old.isGroup && r.hostId == old.hostId && r.group == old.group)
                    ListView_SetItemState(ui.list, int(i), LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            }
    }
    InvalidateRect(ui.list, nullptr, FALSE);
    if (ui.view.tiles.size() != oldTiles) place();
    InvalidateRect(ui.tiles, nullptr, FALSE);
    SetWindowTextW(ui.status, wide(ui.view.summary).c_str());
    SetWindowTextW(ui.buttons[2], ui.app.pauseAll ? L"&Resume all" : L"&Pause all");
    ShowWindow(ui.empty, ui.app.cfg.hosts.empty() ? SW_SHOW : SW_HIDE);
}

/**
 * @brief Creates the fonts for the current screen resolution.
 */
void makeFonts() {
    ui.dpi = dpiOf(ui.win);
    replaceFont(ui.font, listFontOf(Config(), kSystemFontSize, ui.dpi, false));
    for (HWND w : {ui.buttons[0], ui.buttons[1], ui.buttons[2], ui.buttons[3], ui.status, ui.empty})
        SendMessageW(w, WM_SETFONT, reinterpret_cast<WPARAM>(ui.font), TRUE);
    applyFont();
}

// ---- tiles --------------------------------------------------------------------

/**
 * @brief Paints the tiles through an off-screen bitmap, to avoid flicker.
 *
 * @param[in] w Tiles window.
 */
void paintTiles(HWND w) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(w, &ps);
    RECT r;
    GetClientRect(w, &r);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, std::max(1L, r.right), std::max(1L, r.bottom));
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    FillRect(mem, &r, GetSysColorBrush(COLOR_BTNFACE));
    SetBkMode(mem, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(mem, ui.tileBold), oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
    const TileLayout& t = ui.layout;
    const auto sz = [&](int v) { return int(v * t.scale); };
    for (size_t i = 0; i < ui.view.tiles.size(); ++i) {
        const Tile& tile = ui.view.tiles[i];
        const Color bg = ui.app.cfg.colors[int(tile.state)];
        int x, y;
        t.rect(int(i), x, y);
        HBRUSH b = CreateSolidBrush(ref(bg));
        HGDIOBJ oldBrush = SelectObject(mem, b);
        RoundRect(mem, x, y, x + t.tileW + 1, y + t.tileH + 1, sz(8), sz(8));
        SelectObject(mem, oldBrush);
        DeleteObject(b);
        SetTextColor(mem, ref(textOn(bg)));
        const UINT flags = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
        const std::wstring name = wide(tile.name), st = wide(tile.status);
        if (t.compact) {
            RECT s{x + t.tileW / 2, y, x + t.tileW - sz(8), y + t.tileH}, m = s;
            SelectObject(mem, ui.tileFont);
            DrawTextW(mem, st.c_str(), -1, &s, flags | DT_RIGHT);
            DrawTextW(mem, st.c_str(), -1, &m, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
            const int used = std::min<int>(m.right - m.left, s.right - s.left);
            RECT n{x + sz(8), y, x + t.tileW - used - sz(16), y + t.tileH};
            SelectObject(mem, ui.tileBold);
            DrawTextW(mem, name.c_str(), -1, &n, flags);
        } else {
            RECT n{x + sz(10), y + sz(4), x + t.tileW - sz(10), y + t.tileH / 2}, s{n.left, y + t.tileH / 2, n.right, y + t.tileH - sz(4)};
            SelectObject(mem, ui.tileBold);
            DrawTextW(mem, name.c_str(), -1, &n, flags);
            SelectObject(mem, ui.tileFont);
            DrawTextW(mem, st.c_str(), -1, &s, flags);
        }
    }
    BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldFont);
    SelectObject(mem, oldPen);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(w, &ps);
}

/**
 * @brief Finds the tile at a point.
 *
 * @param[in] x Horizontal position in the tiles window.
 * @param[in] y Vertical position in the tiles window.
 * @return Tile index, or -1.
 */
int tileAt(int x, int y) { return ui.layout.hit(x, y, int(ui.view.tiles.size())); }

/**
 * @brief Window procedure of the tiles window.
 *
 * @param[in] w Window.
 * @param[in] m Message.
 * @param[in] wp First message parameter.
 * @param[in] lp Second message parameter.
 * @return Result that depends on the message.
 */
LRESULT CALLBACK tilesProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT: paintTiles(w); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDBLCLK: {
        int i = tileAt(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (i >= 0) editHost(ui.view.tiles[i].hostId);
        return 0;
    }
    case WM_CONTEXTMENU: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, c = p;
        ScreenToClient(w, &c);
        int i = tileAt(c.x, c.y);
        if (i >= 0) popup(ui.view.tiles[i].hostId, "", p);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int i = tileAt(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (i != ui.tipTile) { ui.tipTile = i; SendMessageW(ui.tip, TTM_POP, 0, 0); }
        break;
    }
    case WM_NOTIFY: {
        auto* n = reinterpret_cast<NMTTDISPINFOW*>(lp);
        if (n->hdr.code == TTN_GETDISPINFOW && ui.tipTile >= 0 && ui.tipTile < int(ui.view.tiles.size())) {
            ui.tipText = wide(ui.view.tiles[ui.tipTile].tip);
            n->lpszText = ui.tipText.data();
        }
        return 0;
    }
    }
    return DefWindowProcW(w, m, wp, lp);
}

// ---- list ---------------------------------------------------------------------

/**
 * @brief Draws the arrow of a group heading. It is a shape, not a character, so it works in any font.
 *
 * @param[in] dc Device context of the list.
 * @param[in] row Row number.
 * @param[in] collapsed True for a folded group.
 */
void drawArrow(HDC dc, int row, bool collapsed) {
    RECT r;
    ListView_GetItemRect(ui.list, row, &r, LVIR_LABEL);
    const int h = r.bottom - r.top, a = std::max(3, h / 4);         // half the width of the arrow
    const int x = r.left + a + px(3), y = r.top + h / 2;
    const POINT right[3] = {{x - a / 2, y - a}, {x - a / 2, y + a}, {x + a / 2 + 1, y}};
    const POINT down[3] = {{x - a, y - a / 2}, {x + a, y - a / 2}, {x, y + a / 2 + 1}};
    const bool lit = (ListView_GetItemState(ui.list, row, LVIS_SELECTED) & LVIS_SELECTED) && GetFocus() == ui.list;
    HGDIOBJ brush = SelectObject(dc, GetSysColorBrush(lit ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT));
    HGDIOBJ pen = SelectObject(dc, GetStockObject(NULL_PEN));
    Polygon(dc, collapsed ? right : down, 3);
    SelectObject(dc, pen);
    SelectObject(dc, brush);
}

/**
 * @brief Handles notifications from the host list: text, colors, clicks and keys.
 *
 * @param[in] n Notification header.
 * @return Result that depends on the notification.
 */
LRESULT onListNotify(NMHDR* n) {
    const auto rowOf = [](int i) -> const Row* { return i >= 0 && i < int(ui.view.rows.size()) ? &ui.view.rows[i] : nullptr; };
    switch (n->code) {
    case LVN_GETDISPINFOW: {
        LVITEMW& it = reinterpret_cast<NMLVDISPINFOW*>(n)->item;
        const Row* r = rowOf(it.iItem);
        if (r && (it.mask & LVIF_TEXT) && it.cchTextMax > 0) {
            std::wstring t = wide(r->cells[it.iSubItem]);
            if (it.iSubItem == 0) t = (r->isGroup ? L"    " : L"      ") + t;
            lstrcpynW(it.pszText, t.c_str(), it.cchTextMax);
        }
        return 0;
    }
    case NM_CUSTOMDRAW: {
        auto* d = reinterpret_cast<NMLVCUSTOMDRAW*>(n);
        const Row* r = rowOf(int(d->nmcd.dwItemSpec));
        switch (d->nmcd.dwDrawStage) {
        case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
            if (r && r->isGroup) {
                SelectObject(d->nmcd.hdc, ui.listBold);
                d->clrTextBk = GetSysColor(COLOR_BTNFACE);
                d->clrText = GetSysColor(COLOR_BTNTEXT);
                return CDRF_NEWFONT | CDRF_NOTIFYPOSTPAINT;
            }
            return CDRF_NOTIFYSUBITEMDRAW;
        case CDDS_ITEMPOSTPAINT:
            if (r && r->isGroup) drawArrow(d->nmcd.hdc, int(d->nmcd.dwItemSpec), r->collapsed);
            return CDRF_DODEFAULT;
        case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
            if (r && d->iSubItem == 1) {
                // Drawn here so the state color also shows on the selected row.
                const Color bg = ui.app.cfg.colors[int(r->state)];
                RECT c;
                ListView_GetSubItemRect(ui.list, int(d->nmcd.dwItemSpec), 1, LVIR_BOUNDS, &c);
                HBRUSH b = CreateSolidBrush(ref(bg));
                FillRect(d->nmcd.hdc, &c, b);
                DeleteObject(b);
                c.left += px(6);
                SelectObject(d->nmcd.hdc, ui.listFont);
                SetBkMode(d->nmcd.hdc, TRANSPARENT);
                SetTextColor(d->nmcd.hdc, ref(textOn(bg)));
                DrawTextW(d->nmcd.hdc, wide(r->cells[1]).c_str(), -1, &c, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                return CDRF_SKIPDEFAULT;
            }
            d->clrText = GetSysColor(COLOR_WINDOWTEXT);
            d->clrTextBk = GetSysColor(COLOR_WINDOW);
            return CDRF_DODEFAULT;
        }
        return CDRF_DODEFAULT;
    }
    case NM_CLICK: {
        const Row* r = rowOf(reinterpret_cast<NMITEMACTIVATE*>(n)->iItem);
        if (r && r->isGroup) { const std::string g = r->group; collapse(g); }
        return 0;
    }
    case NM_DBLCLK: {
        const Row* r = rowOf(reinterpret_cast<NMITEMACTIVATE*>(n)->iItem);
        if (r && r->isGroup) { const std::string g = r->group; collapse(g); }     // second click of a fast pair
        else if (r) editHost(r->hostId);
        return 0;
    }
    case LVN_KEYDOWN: {
        const Row* r = rowOf(selectedRow());
        const WORD k = reinterpret_cast<NMLVKEYDOWN*>(n)->wVKey;
        if (!r) return 0;
        if (r->isGroup && ((k == VK_LEFT && !r->collapsed) || (k == VK_RIGHT && r->collapsed) || k == VK_SPACE)) { const std::string g = r->group; collapse(g); }
        else if (!r->isGroup && k == VK_DELETE) removeHost(r->hostId);
        return 0;
    }
    }
    return 0;
}

/**
 * @brief Stores the window position and size, then saves the settings.
 */
void saveWindow() {
    captureWindow();
    std::string err = ui.app.saveOnExit();
    if (!err.empty()) message(ui.win, MB_ICONERROR, err);
}

/**
 * @brief Creates the controls of the main window.
 *
 * @param[in] w Main window.
 */
void create(HWND w) {
    ui.win = w;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    const wchar_t* labels[4] = {L"&Add host...", L"Ping all &now", L"&Pause all", L"&Settings..."};
    for (int i = 0; i < 4; ++i)
        ui.buttons[i] = CreateWindowExW(0, L"BUTTON", labels[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, w,
                                        reinterpret_cast<HMENU>(INT_PTR(IDM_ADD + i)), inst, nullptr);
    ui.tiles = CreateWindowExW(0, L"PingMonsterTiles", L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, w, reinterpret_cast<HMENU>(ID_TILES), inst, nullptr);
    ui.list = CreateWindowExW(0, WC_LISTVIEWW, L"Hosts", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                              0, 0, 0, 0, w, reinterpret_cast<HMENU>(ID_LIST), inst, nullptr);
    ListView_SetExtendedListViewStyle(ui.list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    for (int i = 0; i < kColumns; ++i) {
        std::wstring t = wide(kColumnTitles[i]);
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        c.pszText = t.data();
        c.cx = 100;
        c.iSubItem = i;
        SendMessageW(ui.list, LVM_INSERTCOLUMNW, i, reinterpret_cast<LPARAM>(&c));
    }
    ui.empty = CreateWindowExW(0, L"STATIC", L"No hosts yet.\nChoose \"Add host\", or use Tools > Scan subnet to find some.", WS_CHILD | SS_CENTER, 0, 0, 0, 0, w, nullptr, inst, nullptr);
    SetWindowPos(ui.empty, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    ui.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, w, reinterpret_cast<HMENU>(ID_STATUS), inst, nullptr);
    ui.tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, w, nullptr, inst, nullptr);
    TOOLINFOW ti{};
    ti.cbSize = TTTOOLINFOW_V1_SIZE;
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = ui.tiles;
    ti.uId = reinterpret_cast<UINT_PTR>(ui.tiles);
    ti.lpszText = LPSTR_TEXTCALLBACKW;
    SendMessageW(ui.tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    SendMessageW(ui.tip, TTM_SETMAXTIPWIDTH, 0, 500);          // allows several lines
    makeFonts();
}

/**
 * @brief Window procedure of the main window.
 *
 * @param[in] w Window.
 * @param[in] m Message.
 * @param[in] wp First message parameter.
 * @param[in] lp Second message parameter.
 * @return Result that depends on the message.
 */
LRESULT CALLBACK mainProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE: create(w); return 0;
    case WM_SIZE: if (wp != SIZE_MINIMIZED) place(); return 0;
    case WM_GETMINMAXINFO: {
        if (!ui.status) break;
        RECT c, o, s;
        GetClientRect(w, &c);
        GetWindowRect(w, &o);
        GetWindowRect(ui.status, &s);
        const int frame = (o.bottom - o.top) - c.bottom;
        const int need = ui.view.tiles.empty() ? 0 : layoutTiles(int(ui.view.tiles.size()), std::max(px(400), int(c.right)), 0, ui.dpi / 96.0, fontZoom()).height;
        auto* i = reinterpret_cast<MINMAXINFO*>(lp);
        i->ptMinTrackSize = {px(420), std::min<LONG>(frame + px(38) + need + (s.bottom - s.top) + px(40), i->ptMaxSize.y)};
        return 0;
    }
    case WM_DPICHANGED: {
        makeFonts();
        const RECT* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        place();
        return 0;
    }
    case WM_TIMER:
        ++ui.ticks;
        if (!ui.busy && ui.saveAt && ui.ticks >= ui.saveAt) {
            ui.saveAt = 0;
            const std::string err = ui.app.saveOnExit();   // skipped if the file was just edited elsewhere
            if (!err.empty()) changed(err);
        }
        if (!ui.busy && ui.ticks % 5 == 0) {
            std::vector<std::string> warn;
            if (ui.app.pollReload(warn)) { applyWindowOptions(); refresh(true); showWarnings(warn); }
        }
        refresh();
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == 1) {
            // Enter in the list opens the selected host or folds the group.
            if (LOWORD(wp) == IDOK && GetFocus() == ui.list) {
                int i = selectedRow();
                if (i >= 0 && i < int(ui.view.rows.size())) {
                    const Row r = ui.view.rows[i];
                    if (r.isGroup) collapse(r.group); else editHost(r.hostId);
                }
            } else onCommand(LOWORD(wp));
        }
        return 0;
    case WM_CONTEXTMENU:
        if (reinterpret_cast<HWND>(wp) == ui.list) {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            int i = selectedRow();
            if (p.x == -1 && p.y == -1) {                      // keyboard
                if (i < 0) return 0;
                RECT r;
                ListView_GetItemRect(ui.list, i, &r, LVIR_LABEL);
                p = {r.left + px(20), r.bottom};
                ClientToScreen(ui.list, &p);
            } else {
                LVHITTESTINFO h{};
                h.pt = p;
                ScreenToClient(ui.list, &h.pt);
                i = int(SendMessageW(ui.list, LVM_SUBITEMHITTEST, 0, reinterpret_cast<LPARAM>(&h)));
            }
            if (i < 0 || i >= int(ui.view.rows.size())) { popup(0, "", p); return 0; }      // below the last row
            const Row r = ui.view.rows[i];
            popup(r.isGroup ? 0 : r.hostId, r.group, p);
            return 0;
        }
        break;
    case WM_NOTIFY:
        if (reinterpret_cast<NMHDR*>(lp)->idFrom == ID_LIST) return onListNotify(reinterpret_cast<NMHDR*>(lp));
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && ui.list && !ui.busy) SetFocus(ui.list);
        return 0;
    case WM_CLOSE: saveWindow(); DestroyWindow(w); return 0;
    case WM_ENDSESSION: if (wp) { saveWindow(); ui.app.stopLog(); } return 0;
    case WM_DESTROY: KillTimer(w, TIMER); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

} // namespace

/**
 * @brief Starts the Windows program.
 *
 * Accepts a settings file on the command line.
 *
 * @param[in] inst Program instance.
 * @param[in] show How to show the main window.
 * @return 0 on a normal exit, 1 if the main window cannot be created, 2 if the
 *         arguments are not valid.
 */
int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int show) {
    INITCOMMONCONTROLSEX ic{sizeof ic, ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_UPDOWN_CLASS | ICC_TAB_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&ic);
    pingInit();

    std::vector<std::string> list;
    int argc = 0;
    if (wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; ++i) list.push_back(utf8(argv[i]));
        LocalFree(argv);
    }
    const CommandLine args = parseCommandLine(list);
    if (args.help || !args.valid) {
        message(nullptr, args.help && args.valid ? MB_ICONINFORMATION : MB_ICONERROR, kUsage);
        return args.help && args.valid ? 0 : 2;
    }
    std::filesystem::path file = args.file;
    if (file.empty()) {
        std::wstring exe(32768, L'\0');
        exe.resize(GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size())));
        file = App::defaultPath(std::filesystem::path(exe).parent_path());
    }
    ui.app.keepsLog = true;
    std::vector<std::string> warnings = ui.app.open(file);

    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.hInstance = inst;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = tilesProc;
    c.lpszClassName = L"PingMonsterTiles";
    RegisterClassExW(&c);
    c.style = 0;
    c.lpfnWndProc = mainProc;
    c.lpszClassName = L"PingMonster";
    c.lpszMenuName = MAKEINTRESOURCEW(IDR_MENU);
    c.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    c.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    RegisterClassExW(&c);

    const Config& cfg = ui.app.cfg;
    const int dpi = dpiOf(nullptr), ww = MulDiv(cfg.winW, dpi, 96), wh = MulDiv(cfg.winH, dpi, 96);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    RECT want{cfg.winX, cfg.winY, cfg.winX + ww, cfg.winY + MulDiv(40, dpi, 96)};
    if (cfg.winPosValid && MonitorFromRect(&want, MONITOR_DEFAULTTONULL)) { x = cfg.winX; y = cfg.winY; }   // skip if that screen is gone
    HWND w = CreateWindowExW(WS_EX_CONTROLPARENT, L"PingMonster", L"PingMonster", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, ww, wh, nullptr, nullptr, inst, nullptr);
    if (!w) return 1;
    applyWindowOptions();
    refresh(true);
    ShowWindow(w, cfg.winMaximized && show != SW_SHOWMINIMIZED && show != SW_SHOWMINNOACTIVE ? SW_SHOWMAXIMIZED : show);
    SetTimer(w, TIMER, 200, nullptr);
    showWarnings(warnings);

    ACCEL keys[] = {{FVIRTKEY, VK_OEM_PLUS, IDM_LARGER}, {FVIRTKEY | FSHIFT, VK_OEM_PLUS, IDM_LARGER},
                    {FVIRTKEY | FCONTROL, VK_OEM_PLUS, IDM_LARGER}, {FVIRTKEY | FCONTROL | FSHIFT, VK_OEM_PLUS, IDM_LARGER},
                    {FVIRTKEY, VK_ADD, IDM_LARGER}, {FVIRTKEY | FCONTROL, VK_ADD, IDM_LARGER},
                    {FVIRTKEY, VK_OEM_MINUS, IDM_SMALLER}, {FVIRTKEY | FCONTROL, VK_OEM_MINUS, IDM_SMALLER},
                    {FVIRTKEY, VK_SUBTRACT, IDM_SMALLER}, {FVIRTKEY | FCONTROL, VK_SUBTRACT, IDM_SMALLER},
                    {FVIRTKEY | FCONTROL, '0', IDM_FONTSIZE}, {FVIRTKEY | FCONTROL, VK_NUMPAD0, IDM_FONTSIZE},
                    {FVIRTKEY | FCONTROL, 'N', IDM_SCAN}, {FVIRTKEY | FCONTROL, 'O', IDM_OPEN}, {FVIRTKEY | FCONTROL, 'S', IDM_SAVE},
                    {FVIRTKEY | FCONTROL | FSHIFT, 'S', IDM_SAVEAS},
                    {FVIRTKEY, VK_F5, IDM_PINGALL}, {FVIRTKEY | FCONTROL, VK_OEM_COMMA, IDM_SETTINGS}};
    HACCEL acc = CreateAcceleratorTableW(keys, int(std::size(keys)));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM(msg.wParam) & MK_CONTROL) && (msg.hwnd == w || IsChild(w, msg.hwnd))) {
            ui.wheel += GET_WHEEL_DELTA_WPARAM(msg.wParam);
            if (const int steps = ui.wheel / WHEEL_DELTA) { ui.wheel -= steps * WHEEL_DELTA; zoomFont(steps); }
            continue;
        }
        if (TranslateAcceleratorW(w, acc, &msg) || IsDialogMessageW(w, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
