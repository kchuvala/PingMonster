/**
 * @file src/win32/dialogs_win.cpp
 * @brief Windows dialogs: add and edit hosts and groups, and the Settings property sheet.
 */
#include "ui.h"
#include <algorithm>
#include <commdlg.h>
#include <prsht.h>
#include <set>
#include <vector>

using namespace pm;

/**
 * @brief Converts UTF-8 to UTF-16.
 *
 * @param[in] s UTF-8 text.
 * @return The converted text.
 */
std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

/**
 * @brief Converts UTF-16 to UTF-8.
 *
 * @param[in] w UTF-16 text.
 * @return The converted text.
 */
std::string utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

/**
 * @brief Reads the text of a window or control.
 *
 * @param[in] w Window handle.
 * @return Its text.
 */
std::wstring controlText(HWND w) {
    std::wstring t(GetWindowTextLengthW(w) + 1, L'\0');
    t.resize(GetWindowTextW(w, t.data(), int(t.size())));
    return t;
}

/**
 * @brief Gets the screen resolution that applies to a window.
 *
 * Uses GetDpiForWindow() where Windows has it (10 version 1607 and later), else the system
 * resolution.
 *
 * @param[in] w Window handle, or nullptr for the system resolution.
 * @return Dots per inch; 96 means 100% scaling.
 */
int dpiOf(HWND w) {
    // GetDpiForWindow exists from Windows 10 1607 on.
    using Fn = UINT(WINAPI*)(HWND);
    static Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32"), "GetDpiForWindow")));
    if (fn && w) if (UINT d = fn(w)) return int(d);
    HDC dc = GetDC(nullptr);
    int d = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    return d;
}

/**
 * @brief Describes the font of the host list for Windows.
 *
 * @param[in] cfg Settings that supply the family and style.
 * @param[in] points Size in points.
 * @param[in] dpi Screen resolution.
 * @param[in] heading True for the bold variant used by headings and tile names.
 * @return Font description for CreateFontIndirectW().
 */
LOGFONTW listFontOf(const Config& cfg, double points, int dpi, bool heading) {
    LOGFONTW f{};
    f.lfHeight = -std::max(1L, long(points * dpi / 72 + 0.5));
    f.lfWeight = cfg.listFontBold ? FW_BOLD : heading ? FW_SEMIBOLD : FW_NORMAL;
    f.lfItalic = cfg.listFontItalic;
    f.lfCharSet = DEFAULT_CHARSET;
    f.lfQuality = CLEARTYPE_QUALITY;
    lstrcpynW(f.lfFaceName, cfg.listFont.empty() ? L"Segoe UI" : wide(cfg.listFont).c_str(), LF_FACESIZE);
    return f;
}

/**
 * @brief Shows a message and waits for the user to close it.
 *
 * @param[in] parent Window to appear over.
 * @param[in] icon MB_ICON* flag.
 * @param[in] text Message text in UTF-8.
 */
void message(HWND parent, UINT icon, const std::string& text) {
    MessageBoxW(parent, wide(text).c_str(), L"PingMonster", MB_OK | icon);
}

/**
 * @brief Asks the user to confirm an action.
 *
 * Cancel is the default.
 *
 * @param[in] parent Window to appear over.
 * @param[in] text Question in UTF-8.
 * @return True if the user chose OK.
 */
bool confirm(HWND parent, const std::string& text) {
    return MessageBoxW(parent, wide(text).c_str(), L"PingMonster", MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) == IDOK;
}

namespace {

/**
 * @brief Reads a dialog field.
 *
 * @param[in] d Dialog.
 * @param[in] id Control id.
 * @return Its text in UTF-8, without white space at the ends.
 */
std::string itemText(HWND d, int id) { return trim(utf8(controlText(GetDlgItem(d, id)))); }

/**
 * @brief Sets the text of a dialog control.
 *
 * @param[in] d Dialog.
 * @param[in] id Control id.
 * @param[in] s Text in UTF-8.
 */
void setText(HWND d, int id, const std::string& s) { SetDlgItemTextW(d, id, wide(s).c_str()); }

/**
 * @brief Sets up a number field through its up-down control.
 *
 * @param[in] d Dialog.
 * @param[in] ud Id of the up-down control.
 * @param[in] lo Smallest value.
 * @param[in] hi Largest value.
 * @param[in] value Initial value.
 */
void setSpin(HWND d, int ud, int lo, int hi, int value) {
    SendDlgItemMessageW(d, ud, UDM_SETRANGE32, lo, hi);
    SendDlgItemMessageW(d, ud, UDM_SETPOS32, 0, value);
}

/**
 * @brief Reads and checks a number field.
 *
 * If it is not valid, tells the user and selects the field.
 *
 * @param[in] d Dialog.
 * @param[in] id Id of the edit control.
 * @param[in] lo Smallest valid value.
 * @param[in] hi Largest valid value.
 * @param[in] what Name of the field, used to begin the message.
 * @param[out] out Receives the value; unchanged on failure.
 * @return True if the value is valid.
 */
bool getNumber(HWND d, int id, int lo, int hi, const char* what, int& out) {
    BOOL ok = FALSE;
    UINT v = GetDlgItemInt(d, id, &ok, FALSE);
    if (ok && v >= UINT(lo) && v <= UINT(hi)) { out = int(v); return true; }
    message(d, MB_ICONWARNING, std::string(what) + " must be a number from " + std::to_string(lo) + " to " + std::to_string(hi) + ".");
    SetFocus(GetDlgItem(d, id));
    SendDlgItemMessageW(d, id, EM_SETSEL, 0, -1);
    return false;
}

/**
 * @brief Runs a modal dialog from the program's resources.
 *
 * @param[in] parent Owner window.
 * @param[in] id Dialog template id.
 * @param[in] proc Dialog procedure.
 * @param[in] data Pointer passed to WM_INITDIALOG.
 * @return The value given to EndDialog().
 */
INT_PTR runDialog(HWND parent, int id, DLGPROC proc, void* data) {
    return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), parent, proc, reinterpret_cast<LPARAM>(data));
}

/**
 * @brief Gets the data pointer stored in a dialog.
 *
 * @tparam T Type of the data.
 * @param[in] d Dialog.
 * @return The pointer, or nullptr before it has been stored.
 */
template <class T> T* dataOf(HWND d) { return reinterpret_cast<T*>(GetWindowLongPtrW(d, DWLP_USER)); }

// ---- host and group dialogs ---------------------------------------------------

/** @brief Data for hostProc(). */
struct HostData {
    const Config& cfg;                     ///< Settings that supply the list of groups.
    Host& h;                               ///< Host being edited.
};

/**
 * @brief Dialog procedure for adding or editing a host.
 *
 * @param[in] d Dialog.
 * @param[in] m Message.
 * @param[in] w First message parameter.
 * @param[in] l Second message parameter; a HostData pointer for WM_INITDIALOG.
 * @return TRUE if the message was handled.
 */
INT_PTR CALLBACK hostProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) {
        SetWindowLongPtrW(d, DWLP_USER, l);
        auto* x = reinterpret_cast<HostData*>(l);
        SetWindowTextW(d, x->h.address.empty() ? L"Add host" : L"Edit host");
        SendDlgItemMessageW(d, IDC_NAME, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Living Room TV"));
        SendDlgItemMessageW(d, IDC_ADDRESS, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"192.168.1.20 or living-room-tv.local"));
        SendDlgItemMessageW(d, IDC_GROUP, CB_SETCUEBANNER, 0, reinterpret_cast<LPARAM>(L"Ungrouped (type a name to create)"));
        setText(d, IDC_NAME, x->h.name);
        setText(d, IDC_ADDRESS, x->h.address);
        for (auto& g : x->cfg.groups)
            SendDlgItemMessageW(d, IDC_GROUP, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(g.name).c_str()));
        setText(d, IDC_GROUP, x->h.group);
        setSpin(d, IDC_EVERYUD, kMinInterval, kMaxInterval, x->h.interval);
        SetDlgItemInt(d, IDC_TCPPORT, UINT(x->h.tcpPort), FALSE);
        CheckDlgButton(d, IDC_PINNED, x->h.pinned);
        CheckDlgButton(d, IDC_ENABLED, x->h.enabled);
        return TRUE;
    }
    if (m != WM_COMMAND) return FALSE;
    if (LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
    if (LOWORD(w) != IDOK) return FALSE;
    Host& h = dataOf<HostData>(d)->h;
    const std::string a = itemText(d, IDC_ADDRESS), why = checkAddress(a);
    if (!why.empty()) {
        message(d, MB_ICONWARNING, why);
        SetFocus(GetDlgItem(d, IDC_ADDRESS));
        return TRUE;
    }
    int every, port = 0;
    if (!getNumber(d, IDC_EVERY, kMinInterval, kMaxInterval, "The interval", every)) return TRUE;
    if (!itemText(d, IDC_TCPPORT).empty() && !getNumber(d, IDC_TCPPORT, 0, 65535, "The TCP port", port)) return TRUE;
    h.address = a;
    h.name = itemText(d, IDC_NAME);
    if (h.name.empty()) h.name = a;
    h.group = itemText(d, IDC_GROUP);
    h.interval = every;
    h.tcpPort = port;
    h.pinned = IsDlgButtonChecked(d, IDC_PINNED);
    h.enabled = IsDlgButtonChecked(d, IDC_ENABLED);
    EndDialog(d, 1);
    return TRUE;
}

/** @brief Data for groupProc(). */
struct GroupData {
    const Config& cfg;                     ///< Settings used to reject duplicate names.
    std::string oldName;                   ///< Name before editing; empty for a new group.
    Group& g;                              ///< Group being edited.
};

/**
 * @brief Dialog procedure for adding or editing a group.
 *
 * @param[in] d Dialog.
 * @param[in] m Message.
 * @param[in] w First message parameter.
 * @param[in] l Second message parameter; a GroupData pointer for WM_INITDIALOG.
 * @return TRUE if the message was handled.
 */
INT_PTR CALLBACK groupProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) {
        SetWindowLongPtrW(d, DWLP_USER, l);
        auto* x = reinterpret_cast<GroupData*>(l);
        SetWindowTextW(d, x->oldName.empty() ? L"Add group" : L"Edit group");
        setText(d, IDC_NAME, x->g.name);
        CheckDlgButton(d, IDC_ENABLED, x->g.enabled);
        return TRUE;
    }
    if (m != WM_COMMAND) return FALSE;
    if (LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
    if (LOWORD(w) != IDOK) return FALSE;
    auto* x = dataOf<GroupData>(d);
    std::string n = itemText(d, IDC_NAME), why;
    if (n.empty()) why = "Enter a name for the group.";
    else if (!iequals(n, x->oldName) && x->cfg.findGroup(n)) why = "There is already a group with that name.";
    if (!why.empty()) { message(d, MB_ICONWARNING, why); SetFocus(GetDlgItem(d, IDC_NAME)); return TRUE; }
    x->g.name = n;
    x->g.enabled = IsDlgButtonChecked(d, IDC_ENABLED);
    EndDialog(d, 1);
    return TRUE;
}

// ---- settings -----------------------------------------------------------------

/** @brief The Settings window while it is open. Changes are made to a copy until they are applied. */
struct Settings {
    App& app;                              ///< Application whose settings are edited.
    Config edit;                           ///< Edited copy of the settings.
    std::function<void()> applied;         ///< Called after settings have been applied.
    HWND hostsPage = nullptr;              ///< Hosts page, once it has been shown.
    HWND groupsPage = nullptr;             ///< Groups page, once it has been shown.
    bool filling = false;                  ///< True while the program itself changes a list.
    COLORREF custom[16] = {};              ///< Custom colors of the color picker.
};

/**
 * @brief Sets up the list of a Settings page or dialog.
 *
 * @param[in] page Page that contains IDC_LIST.
 * @param[in] cols Title and width of each column, as a percentage of the list width.
 */
void listColumns(HWND page, std::vector<std::pair<const wchar_t*, int>> cols) {
    HWND list = GetDlgItem(page, IDC_LIST);
    ListView_SetExtendedListViewStyleEx(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    RECT r;
    GetClientRect(list, &r);
    const int width = r.right - GetSystemMetrics(SM_CXVSCROLL);
    for (size_t i = 0; i < cols.size(); ++i) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        c.pszText = const_cast<wchar_t*>(cols[i].first);
        c.cx = width * cols[i].second / 100;
        c.iSubItem = int(i);
        SendMessageW(list, LVM_INSERTCOLUMNW, i, reinterpret_cast<LPARAM>(&c));
    }
}

/**
 * @brief Adds a row to a list.
 *
 * @param[in] list List view.
 * @param[in] row Row number.
 * @param[in] param Value stored with the row.
 * @param[in] cells Text of each column in UTF-8.
 */
void listRow(HWND list, int row, LPARAM param, const std::vector<std::string>& cells) {
    for (size_t i = 0; i < cells.size(); ++i) {
        std::wstring t = wide(cells[i]);
        LVITEMW it{};
        it.mask = LVIF_TEXT | (i ? 0 : LVIF_PARAM);
        it.iItem = row;
        it.iSubItem = int(i);
        it.pszText = t.data();
        it.lParam = param;
        SendMessageW(list, i ? LVM_SETITEMW : LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&it));
    }
}

/**
 * @brief Gets the selected rows of a Settings page.
 *
 * @param[in] page Page that contains IDC_LIST.
 * @return Host ids on the Hosts page, or indexes into Config::groups on the Groups page.
 */
std::vector<int> selection(HWND page) {    // host ids, or group indexes
    HWND list = GetDlgItem(page, IDC_LIST);
    std::vector<int> out;
    for (int i = -1; (i = ListView_GetNextItem(list, i, LVNI_SELECTED)) >= 0;) {
        LVITEMW it{};
        it.mask = LVIF_PARAM;
        it.iItem = i;
        SendMessageW(list, LVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&it));
        out.push_back(int(it.lParam));
    }
    return out;
}

/**
 * @brief Enables the buttons that suit the current selection.
 *
 * @param[in] s Settings being edited.
 * @param[in] page Hosts or Groups page.
 */
void enableButtons(Settings& s, HWND page) {
    const size_t n = selection(page).size();
    const bool hosts = page == s.hostsPage;
    for (int id : {IDC_EDIT, IDC_UP, IDC_DOWN}) EnableWindow(GetDlgItem(page, id), n == 1);
    EnableWindow(GetDlgItem(page, IDC_REMOVE), n > 0);
    if (hosts) for (int id : {IDC_TOGGLE, IDC_PIN}) EnableWindow(GetDlgItem(page, id), n > 0);
}

/**
 * @brief Refills the Hosts page.
 *
 * Does nothing until that page has been shown.
 *
 * @param[in,out] s Settings being edited.
 * @param[in] sel Ids of the hosts to select. The first one is scrolled into view.
 */
void fillHosts(Settings& s, const std::vector<int>& sel) {
    if (!s.hostsPage) return;
    HWND list = GetDlgItem(s.hostsPage, IDC_LIST);
    s.filling = true;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    int row = 0, show = -1;
    for (auto& h : s.edit.hosts) {
        const Group* g = s.edit.findGroup(h.group);
        listRow(list, row, h.id, {h.name, h.address, h.group, std::to_string(h.interval) + " s", h.pinned ? "Yes" : "",
                                  !h.enabled ? "Paused" : g && !g->enabled ? "Group paused" : "On"});
        for (int id : sel) if (id == h.id) {
            ListView_SetItemState(list, row, LVIS_SELECTED | (show < 0 ? LVIS_FOCUSED : 0), LVIS_SELECTED | LVIS_FOCUSED);
            if (show < 0) show = row;
        }
        ++row;
    }
    if (show >= 0) ListView_EnsureVisible(list, show, FALSE);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
    s.filling = false;
    enableButtons(s, s.hostsPage);
}

/**
 * @brief Refills the Groups page.
 *
 * Does nothing until that page has been shown.
 *
 * @param[in,out] s Settings being edited.
 * @param[in] sel Name of the group to select, or an empty string.
 */
void fillGroups(Settings& s, const std::string& sel) {
    if (!s.groupsPage) return;
    HWND list = GetDlgItem(s.groupsPage, IDC_LIST);
    s.filling = true;
    ListView_DeleteAllItems(list);
    int row = 0;
    for (auto& g : s.edit.groups) {
        int n = 0;
        for (auto& h : s.edit.hosts) n += h.group == g.name;
        listRow(list, row, row, {g.name, std::to_string(n), g.enabled ? "On" : "Paused"});
        if (iequals(g.name, sel)) {
            ListView_SetItemState(list, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(list, row, FALSE);
        }
        ++row;
    }
    s.filling = false;
    enableButtons(s, s.groupsPage);
}

/**
 * @brief Refills both list pages.
 *
 * @param[in,out] s Settings being edited.
 * @param[in] hosts Ids of the hosts to select.
 * @param[in] group Name of the group to select, or an empty string.
 */
void refill(Settings& s, const std::vector<int>& hosts, const std::string& group) {
    fillHosts(s, hosts);
    fillGroups(s, group);
}

/**
 * @brief Gets the group selected on the Groups page.
 *
 * @param[in] s Settings being edited.
 * @return Group name, or an empty string.
 */
std::string selectedGroup(Settings& s) {
    if (!s.groupsPage) return "";
    auto sel = selection(s.groupsPage);
    return sel.empty() ? "" : s.edit.groups[sel[0]].name;
}

/**
 * @brief Carries out a button of the Hosts page.
 *
 * @param[in,out] s Settings being edited.
 * @param[in] d Hosts page.
 * @param[in] id Button id.
 */
void hostCommand(Settings& s, HWND d, int id) {
    std::vector<int> sel = selection(d);
    if (id == IDC_ADD || id == IDC_EDIT) {
        Host h;
        h.interval = s.edit.defaultInterval;
        if (id == IDC_EDIT) { if (sel.size() != 1) return; h = *s.edit.findHost(sel[0]); }
        if (!hostDialog(GetParent(d), s.edit, h)) return;
        if (id == IDC_ADD) sel = {s.edit.addHost(h)};
        else { *s.edit.findHost(h.id) = h; s.edit.normalize(); }
    } else if (sel.empty()) return;
    else if (id == IDC_REMOVE) { for (int i : sel) s.edit.removeHost(i); }
    else if (id == IDC_TOGGLE || id == IDC_PIN) {        // if they differ, switch all on first
        bool Host::*f = id == IDC_PIN ? &Host::pinned : &Host::enabled;
        bool all = true;
        for (int i : sel) all = all && s.edit.findHost(i)->*f;
        for (int i : sel) s.edit.findHost(i)->*f = !all;
    } else if (id == IDC_UP || id == IDC_DOWN) {
        if (sel.size() != 1 || !s.edit.moveHost(sel[0], id == IDC_UP ? -1 : 1)) return;
    } else return;
    refill(s, sel, selectedGroup(s));
    PropSheet_Changed(GetParent(d), d);
}

/**
 * @brief Carries out a button of the Groups page.
 *
 * @param[in,out] s Settings being edited.
 * @param[in] d Groups page.
 * @param[in] id Button id.
 */
void groupCommand(Settings& s, HWND d, int id) {
    std::string name = id == IDC_ADD ? "" : selectedGroup(s);
    if (id == IDC_ADD || id == IDC_EDIT) {
        Group g;
        if (const Group* old = s.edit.findGroup(name)) g = *old;
        else if (id == IDC_EDIT) return;
        GroupData x{s.edit, name, g};
        if (runDialog(GetParent(d), IDD_GROUP, groupProc, &x) != 1) return;
        if (id == IDC_ADD) s.edit.groups.push_back(g);
        else { s.edit.renameGroup(name, g.name); s.edit.findGroup(g.name)->enabled = g.enabled; }
        name = g.name;
    } else if (name.empty()) return;
    else if (id == IDC_REMOVE) {
        int n = 0;
        for (auto& h : s.edit.hosts) n += h.group == name;
        if (n && !confirm(GetParent(d), "Remove the group " + name + "? Its hosts are kept and become ungrouped.")) return;
        s.edit.removeGroup(name);
    } else if (id == IDC_UP || id == IDC_DOWN) {
        if (!s.edit.moveGroup(name, id == IDC_UP ? -1 : 1)) return;
    } else return;
    refill(s, s.hostsPage ? selection(s.hostsPage) : std::vector<int>{}, name);
    PropSheet_Changed(GetParent(d), d);
}

/**
 * @brief Applies and saves the edited settings in answer to PSN_APPLY.
 *
 * Runs for every page that has been shown; repeating it is harmless. Asks first if the file was
 * changed outside the program. The outcome is returned to the property sheet through
 * DWLP_MSGRESULT.
 *
 * @param[in,out] s Settings being edited.
 * @param[in] d Page that received the notification.
 */
void commit(Settings& s, HWND d) {
    LRESULT result = PSNRET_NOERROR;
    if (s.app.changedOnDisk() &&
        !confirm(d, "The settings file was changed outside PingMonster while Settings was open. Replace it with the settings shown here?"))
        result = PSNRET_INVALID;
    else {
        std::string err = s.app.commit(s.edit);
        s.applied();
        if (!err.empty()) { message(d, MB_ICONERROR, err); result = PSNRET_INVALID; }
    }
    SetWindowLongPtrW(d, DWLP_MSGRESULT, result);
}

/**
 * @brief Stores the shared Settings pointer in a page.
 *
 * @param[in] d Page.
 * @param[in] l PROPSHEETPAGEW pointer from WM_INITDIALOG.
 * @return The Settings pointer.
 */
Settings* attach(HWND d, LPARAM l) {
    auto* s = reinterpret_cast<Settings*>(reinterpret_cast<PROPSHEETPAGEW*>(l)->lParam);
    SetWindowLongPtrW(d, DWLP_USER, reinterpret_cast<LONG_PTR>(s));
    return s;
}

/**
 * @brief Dialog procedure shared by the Hosts and Groups pages.
 *
 * @param[in] d Page.
 * @param[in] m Message.
 * @param[in] w First message parameter.
 * @param[in] l Second message parameter.
 * @return TRUE if the message was handled.
 */
INT_PTR CALLBACK listPageProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    Settings* s = dataOf<Settings>(d);
    switch (m) {
    case WM_INITDIALOG: {
        s = attach(d, l);
        const bool hosts = GetDlgItem(d, IDC_PIN) != nullptr;
        if (hosts) {
            s->hostsPage = d;
            listColumns(d, {{L"Name", 22}, {L"Address", 21}, {L"Group", 16}, {L"Interval", 11}, {L"Always shown", 16}, {L"Pinging", 14}});
            fillHosts(*s, {});
        } else {
            s->groupsPage = d;
            listColumns(d, {{L"Name", 60}, {L"Hosts", 20}, {L"Pinging", 20}});
            fillGroups(*s, "");
        }
        return TRUE;
    }
    case WM_COMMAND:
        if (HIWORD(w) == BN_CLICKED) (d == s->hostsPage ? hostCommand : groupCommand)(*s, d, LOWORD(w));
        return TRUE;
    case WM_NOTIFY: {
        auto* n = reinterpret_cast<NMHDR*>(l);
        if (n->code == PSN_APPLY) { commit(*s, d); return TRUE; }
        if (n->idFrom != IDC_LIST) return FALSE;
        if (n->code == LVN_ITEMCHANGED && !s->filling) enableButtons(*s, d);
        if (n->code == NM_DBLCLK && reinterpret_cast<NMITEMACTIVATE*>(l)->iItem >= 0)
            (d == s->hostsPage ? hostCommand : groupCommand)(*s, d, IDC_EDIT);
        if (n->code == LVN_KEYDOWN && reinterpret_cast<NMLVKEYDOWN*>(l)->wVKey == VK_DELETE)
            (d == s->hostsPage ? hostCommand : groupCommand)(*s, d, IDC_REMOVE);
        return FALSE;
    }
    }
    return FALSE;
}

// ---- scan ---------------------------------------------------------------------

/** @brief The scan dialog while it is open. */
struct ScanUi {
    const App& app;                        ///< Application, used to recognize known hosts.
    Scanner scanner{};                     ///< Performs the scan.
    std::set<uint32_t> skipped{};          ///< New hosts that the user has unchecked.
    std::vector<FoundHost> fresh{};        ///< Hosts found that are not in the list yet.
    size_t shown = 0;                      ///< Number of hosts in the list view.
    bool started = false;                  ///< True once a scan has been started.
    bool stopped = false;                  ///< True if the user stopped the scan.
    bool filling = false;                  ///< True while the program itself changes the list.
};

/**
 * @brief Shows the current state of the scan.
 *
 * @param[in,out] s Scan dialog data.
 * @param[in] d Dialog.
 */
void updateScan(ScanUi& s, HWND d) {
    ScanProgress p = s.scanner.progress();
    if (p.found.size() != s.shown) {
        HWND list = GetDlgItem(d, IDC_LIST);
        const int top = ListView_GetTopIndex(list);
        s.shown = p.found.size();
        const size_t news = s.app.newFirst(p.found);
        s.fresh.assign(p.found.begin(), p.found.begin() + news);
        s.filling = true;
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(list);
        int row = 0;
        for (auto& f : p.found) {
            const bool isNew = size_t(row) < news;
            listRow(list, row, LPARAM(f.ip), {ipText(f.ip), f.name, scanNote(f, isNew)});
            if (isNew) { ListView_SetCheckState(list, row, !s.skipped.count(f.ip)); }
            else ListView_SetItemState(list, row, INDEXTOSTATEIMAGEMASK(0), LVIS_STATEIMAGEMASK);     // no check box
            ++row;
        }
        if (top > 0) ListView_EnsureVisible(list, std::min(row - 1, top + ListView_GetCountPerPage(list) - 1), FALSE);
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
        s.filling = false;
    }
    if (s.started) setText(d, IDC_STATUS, scanSummary(p, s.fresh.size(), s.stopped));
    SetDlgItemTextW(d, IDC_SCAN, p.running ? L"&Stop" : L"&Scan");
    EnableWindow(GetDlgItem(d, IDC_SUBNET), !p.running);
    SendDlgItemMessageW(d, IDC_PROGRESS, PBM_SETRANGE32, 0, std::max<LPARAM>(1, p.total));
    SendDlgItemMessageW(d, IDC_PROGRESS, PBM_SETPOS, p.done, 0);
    EnableWindow(GetDlgItem(d, IDOK), !p.running && s.fresh.size() > s.skipped.size());
    if (!p.running) KillTimer(d, 1);
}

/**
 * @brief Dialog procedure for scanning a subnet.
 *
 * @param[in] d Dialog.
 * @param[in] m Message.
 * @param[in] w First message parameter.
 * @param[in] l Second message parameter; a ScanUi pointer for WM_INITDIALOG.
 * @return TRUE if the message was handled.
 */
INT_PTR CALLBACK scanProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    ScanUi* s = dataOf<ScanUi>(d);
    switch (m) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(d, DWLP_USER, l);
        s = reinterpret_cast<ScanUi*>(l);
        for (auto& n : localSubnets()) SendDlgItemMessageW(d, IDC_SUBNET, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(n).c_str()));
        SendDlgItemMessageW(d, IDC_SUBNET, CB_SETCUEBANNER, 0, reinterpret_cast<LPARAM>(L"192.168.1.0/24"));
        SendDlgItemMessageW(d, IDC_SUBNET, CB_SETCURSEL, 0, 0);
        ListView_SetExtendedListViewStyleEx(GetDlgItem(d, IDC_LIST), LVS_EX_CHECKBOXES, LVS_EX_CHECKBOXES);
        listColumns(d, {{L"Address", 30}, {L"Name", 38}, {L"Status", 32}});
        setText(d, IDC_NOTE, std::string("Checked hosts are added to the group \"") + kScannedGroup + "\".");
        updateScan(*s, d);
        return TRUE;
    case WM_TIMER: updateScan(*s, d); return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
        if (LOWORD(w) == IDOK) { EndDialog(d, 1); return TRUE; }
        if (LOWORD(w) != IDC_SCAN) return FALSE;
        if (s->scanner.progress().running) {
            s->scanner.stop();
            s->stopped = true;
        } else {
            Subnet net;
            const std::string why = parseSubnet(itemText(d, IDC_SUBNET), net);
            if (!why.empty()) { message(d, MB_ICONWARNING, why); SetFocus(GetDlgItem(d, IDC_SUBNET)); return TRUE; }
            s->skipped.clear();
            s->fresh.clear();
            s->shown = 0;
            ListView_DeleteAllItems(GetDlgItem(d, IDC_LIST));
            s->started = true;
            s->stopped = false;
            s->scanner.start(net, s->app.cfg.arpCheck);
            SetTimer(d, 1, 200, nullptr);
        }
        updateScan(*s, d);
        return TRUE;
    case WM_NOTIFY: {
        auto* n = reinterpret_cast<NMLISTVIEW*>(l);
        if (n->hdr.idFrom != IDC_LIST || !s || s->filling) return FALSE;
        const UINT was = (n->uOldState & LVIS_STATEIMAGEMASK) >> 12, now = (n->uNewState & LVIS_STATEIMAGEMASK) >> 12;
        if (n->hdr.code == LVN_ITEMCHANGING && was == 0 && now != 0) {       // a known host has no check box
            SetWindowLongPtrW(d, DWLP_MSGRESULT, TRUE);
            return TRUE;
        }
        if (n->hdr.code == LVN_ITEMCHANGED && was && now && was != now) {
            if (now == 1) s->skipped.insert(uint32_t(n->lParam)); else s->skipped.erase(uint32_t(n->lParam));
            updateScan(*s, d);
        }
        return FALSE;
    }
    }
    return FALSE;
}

/**
 * @brief Dialog procedure for the Colors page.
 *
 * @param[in] d Page.
 * @param[in] m Message.
 * @param[in] w First message parameter.
 * @param[in] l Second message parameter.
 * @return TRUE if the message was handled.
 */
INT_PTR CALLBACK colorsProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    Settings* s = dataOf<Settings>(d);
    switch (m) {
    case WM_INITDIALOG:
        attach(d, l);
        for (int i = 0; i < kStateCount; ++i) {
            setText(d, IDC_LABEL0 + i, stateName(State(i)));
            setText(d, IDC_HELP0 + i, stateHelp(State(i)));
            setText(d, IDC_COLOR0 + i, std::string(stateName(State(i))) + " color");   // read by screen readers
        }
        return TRUE;
    case WM_DRAWITEM: {
        auto* di = reinterpret_cast<DRAWITEMSTRUCT*>(l);
        const int i = int(di->CtlID) - IDC_COLOR0;
        if (i < 0 || i >= kStateCount) return FALSE;
        const Color c = s->edit.colors[i];
        RECT r = di->rcItem;
        HBRUSH b = CreateSolidBrush(ref(c));
        FillRect(di->hDC, &r, b);
        DeleteObject(b);
        FrameRect(di->hDC, &r, GetSysColorBrush(COLOR_WINDOWFRAME));
        SetBkMode(di->hDC, TRANSPARENT);
        SetTextColor(di->hDC, ref(textOn(c)));
        DrawTextW(di->hDC, wide(colorHex(c)).c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (di->itemState & ODS_FOCUS) { InflateRect(&r, -3, -3); DrawFocusRect(di->hDC, &r); }
        return TRUE;
    }
    case WM_COMMAND: {
        const int i = LOWORD(w) - IDC_COLOR0;
        if (LOWORD(w) == IDC_RESET) {
            for (int k = 0; k < kStateCount; ++k) s->edit.colors[k] = defaultColor(State(k));
        } else if (i >= 0 && i < kStateCount && HIWORD(w) == BN_CLICKED) {
            CHOOSECOLORW c{};
            c.lStructSize = sizeof c;
            c.hwndOwner = GetParent(d);
            c.rgbResult = ref(s->edit.colors[i]);
            c.lpCustColors = s->custom;
            c.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (!ChooseColorW(&c)) return TRUE;
            s->edit.colors[i] = {GetRValue(c.rgbResult), GetGValue(c.rgbResult), GetBValue(c.rgbResult)};
        } else return FALSE;
        for (int k = 0; k < kStateCount; ++k) InvalidateRect(GetDlgItem(d, IDC_COLOR0 + k), nullptr, TRUE);
        PropSheet_Changed(GetParent(d), d);
        return TRUE;
    }
    case WM_NOTIFY:
        if (reinterpret_cast<NMHDR*>(l)->code == PSN_APPLY) { commit(*s, d); return TRUE; }
        return FALSE;
    }
    return FALSE;
}

/**
 * @brief Shows the name of the host list font on the General page.
 *
 * @param[in] d Page.
 * @param[in] c Settings being edited.
 */
void showFont(HWND d, const Config& c) {
    std::string t = c.listFont.empty() ? "Segoe UI" : c.listFont;
    t += ", " + std::to_string(c.listFontSize ? c.listFontSize : kSystemFontSize) + " pt";
    if (c.listFontBold) t += ", bold";
    if (c.listFontItalic) t += ", italic";
    setText(d, IDC_FONTNAME, t);
}

/**
 * @brief Makes the log options on the General page available only while logging is on.
 *
 * @param[in] d Page.
 */
void enableLog(HWND d) {
    for (int id : {IDC_LOGPINGS, IDC_LOGFILE, IDC_LOGBROWSE}) EnableWindow(GetDlgItem(d, id), IsDlgButtonChecked(d, IDC_LOG));
}

/**
 * @brief Dialog procedure for the General page.
 *
 * @param[in] d Page.
 * @param[in] m Message.
 * @param[in] w First message parameter.
 * @param[in] l Second message parameter.
 * @return TRUE if the message was handled.
 */
INT_PTR CALLBACK generalProc(HWND d, UINT m, WPARAM w, LPARAM l) {
    Settings* s = dataOf<Settings>(d);
    switch (m) {
    case WM_INITDIALOG: {
        s = reinterpret_cast<Settings*>(reinterpret_cast<PROPSHEETPAGEW*>(l)->lParam);
        setSpin(d, IDC_EVERYUD, kMinInterval, kMaxInterval, s->edit.defaultInterval);
        setSpin(d, IDC_TIMEOUTUD, kMinTimeout, kMaxTimeout, s->edit.timeoutMs);
        setSpin(d, IDC_MISSESUD, kMinMisses, kMaxMisses, s->edit.misses);
        UDACCEL a{0, 100};
        SendDlgItemMessageW(d, IDC_TIMEOUTUD, UDM_SETACCEL, 1, reinterpret_cast<LPARAM>(&a));
        CheckDlgButton(d, IDC_TOP, s->edit.alwaysOnTop);
        CheckDlgButton(d, IDC_ARP, s->edit.arpCheck);
        CheckDlgButton(d, IDC_LOG, s->edit.log);
        CheckDlgButton(d, IDC_LOGPINGS, s->edit.logPings);
        setText(d, IDC_LOGFILE, s->edit.logFile);
        SendDlgItemMessageW(d, IDC_LOGFILE, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(s->app.logPath("").c_str()));
        enableLog(d);
        SetDlgItemTextW(d, IDC_PATH, s->app.file().c_str());
        showFont(d, s->edit);
        attach(d, l);                      // last, so filling the fields does not count as a change
        return TRUE;
    }
    case WM_COMMAND:
        if (s && LOWORD(w) == IDC_FONT) {
            Config& c = s->edit;
            LOGFONTW f = listFontOf(c, c.listFontSize ? c.listFontSize : kSystemFontSize, dpiOf(nullptr), false);
            CHOOSEFONTW cf{};
            cf.lStructSize = sizeof cf;
            cf.hwndOwner = GetParent(d);
            cf.lpLogFont = &f;
            cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_LIMITSIZE | CF_NOVERTFONTS | CF_NOSCRIPTSEL;
            cf.nSizeMin = kMinFontSize;
            cf.nSizeMax = kMaxFontSize;
            if (!ChooseFontW(&cf)) return TRUE;
            c.listFont = utf8(f.lfFaceName);
            c.listFontSize = std::min(std::max((cf.iPointSize + 5) / 10, kMinFontSize), kMaxFontSize);
            c.listFontBold = f.lfWeight >= FW_SEMIBOLD;
            c.listFontItalic = f.lfItalic != 0;
        } else if (s && LOWORD(w) == IDC_FONTRESET) {
            s->edit.listFont.clear();
            s->edit.listFontSize = 0;
            s->edit.listFontBold = s->edit.listFontItalic = false;
        }
        if (s && (LOWORD(w) == IDC_FONT || LOWORD(w) == IDC_FONTRESET)) {
            showFont(d, s->edit);
            PropSheet_Changed(GetParent(d), d);
        }
        if (s && LOWORD(w) == IDC_LOG) enableLog(d);
        if (s && LOWORD(w) == IDC_LOGBROWSE) {
            std::filesystem::path file = s->app.logPath(itemText(d, IDC_LOGFILE));
            if (chooseFile(GetParent(d), true, file, true)) SetDlgItemTextW(d, IDC_LOGFILE, file.c_str());
        }
        if (s && (HIWORD(w) == EN_CHANGE || LOWORD(w) == IDC_TOP || LOWORD(w) == IDC_ARP || LOWORD(w) == IDC_LOG || LOWORD(w) == IDC_LOGPINGS)) PropSheet_Changed(GetParent(d), d);
        return TRUE;
    case WM_NOTIFY: {
        const UINT code = reinterpret_cast<NMHDR*>(l)->code;
        if (!s || (code != PSN_APPLY && code != PSN_KILLACTIVE)) return FALSE;
        Config& c = s->edit;
        const bool ok = getNumber(d, IDC_EVERY, kMinInterval, kMaxInterval, "The interval for new hosts", c.defaultInterval) &&
                        getNumber(d, IDC_TIMEOUT, kMinTimeout, kMaxTimeout, "The reply time", c.timeoutMs) &&
                        getNumber(d, IDC_MISSES, kMinMisses, kMaxMisses, "The number of failed pings", c.misses);
        c.alwaysOnTop = IsDlgButtonChecked(d, IDC_TOP);
        c.arpCheck = IsDlgButtonChecked(d, IDC_ARP);
        c.log = IsDlgButtonChecked(d, IDC_LOG);
        c.logPings = IsDlgButtonChecked(d, IDC_LOGPINGS);
        c.logFile = itemText(d, IDC_LOGFILE);
        if (code == PSN_KILLACTIVE) SetWindowLongPtrW(d, DWLP_MSGRESULT, ok ? FALSE : TRUE);
        else if (!ok) SetWindowLongPtrW(d, DWLP_MSGRESULT, PSNRET_INVALID);
        else commit(*s, d);
        return TRUE;
    }
    }
    return FALSE;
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
bool chooseFile(HWND parent, bool saving, std::filesystem::path& file, bool log) {
    const std::wstring folder = file.parent_path().wstring();
    std::vector<wchar_t> name(32768);
    if (saving) lstrcpynW(name.data(), file.filename().c_str(), int(name.size()));
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = parent;
    o.lpstrFilter = log ? L"Log files (*.log)\0*.log\0All files\0*.*\0" : L"Settings files (*.ini)\0*.ini\0All files\0*.*\0";
    o.lpstrFile = name.data();
    o.nMaxFile = DWORD(name.size());
    o.lpstrInitialDir = folder.c_str();
    o.lpstrDefExt = log ? L"log" : L"ini";
    o.lpstrTitle = log ? L"Choose a log file" : saving ? L"Save settings as" : L"Open settings";
    o.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST | (log ? 0 : saving ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!(saving ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o))) return false;
    file = name.data();
    return true;
}

/**
 * @brief Shows the dialog to add or edit a host.
 *
 * It stays open until the entries are valid or the user cancels.
 *
 * @param[in] parent Window to appear over.
 * @param[in] cfg Settings that supply the list of groups.
 * @param[in,out] h Initial values; an empty address means a new host. Receives the edited values if
 *     the user chooses OK.
 * @return True if the user chose OK.
 */
bool hostDialog(HWND parent, const Config& cfg, Host& h) {
    HostData x{cfg, h};
    return runDialog(parent, IDD_HOST, hostProc, &x) == 1;
}

/**
 * @brief Shows the subnet scan dialog and waits until it is closed.
 *
 * @param[in] parent Window to appear over.
 * @param[in] app Application, used to recognize hosts that are already in the list.
 * @return The new hosts the user chose to add; empty if the dialog was closed without adding any.
 */
std::vector<FoundHost> scanDialog(HWND parent, const App& app) {
    ScanUi s{app};
    std::vector<FoundHost> out;
    if (runDialog(parent, IDD_SCAN, scanProc, &s) == 1)
        for (auto& f : s.fresh) if (!s.skipped.count(f.ip)) out.push_back(f);
    return out;
}

/**
 * @brief Shows the Settings property sheet and waits until it is closed.
 *
 * @param[in] parent Window to appear over.
 * @param[in,out] app Application whose settings are edited.
 * @param[in] applied Called each time settings have been applied.
 */
void settingsDialog(HWND parent, App& app, std::function<void()> applied) {
    Settings s{app, app.cfg, std::move(applied)};
    PROPSHEETPAGEW pages[4] = {};
    const std::pair<int, DLGPROC> defs[4] = {{IDD_HOSTS, listPageProc}, {IDD_GROUPS, listPageProc}, {IDD_COLORS, colorsProc}, {IDD_GENERAL, generalProc}};
    for (int i = 0; i < 4; ++i) {
        pages[i].dwSize = sizeof pages[i];
        pages[i].hInstance = GetModuleHandleW(nullptr);
        pages[i].pszTemplate = MAKEINTRESOURCEW(defs[i].first);
        pages[i].pfnDlgProc = defs[i].second;
        pages[i].lParam = reinterpret_cast<LPARAM>(&s);
    }
    PROPSHEETHEADERW h{};
    h.dwSize = sizeof h;
    h.dwFlags = PSH_PROPSHEETPAGE | PSH_NOCONTEXTHELP;
    h.hwndParent = parent;
    h.hInstance = GetModuleHandleW(nullptr);
    h.pszCaption = L"PingMonster Settings";
    h.nPages = 4;
    h.ppsp = pages;
    PropertySheetW(&h);
}
