/**
 * @file cli/term_win.cpp
 * @brief Terminal access for Windows 10 and later.
 */
#define NOMINMAX   ///< Keeps windows.h from defining min and max macros.
#include <windows.h>
#include <shellapi.h>
#include "cli.h"
#include <atomic>
#include <cstdlib>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004   ///< Missing from older headers.
#endif

namespace pm {

namespace {

DWORD inBefore = 0;                        ///< Input mode to restore.
UINT pageBefore = 0;                       ///< Output code page to restore; 0 if unchanged.
std::atomic<bool> closing{false};          ///< Set when the console asks the program to end.
std::atomic<bool> restored{true};          ///< False while the live view owns the console.

/**
 * @brief Converts UTF-16 to UTF-8.
 *
 * @param[in] w Zero-terminated UTF-16 text.
 * @return The converted text.
 */
std::string utf8(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n > 0 ? n : 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    s.pop_back();
    return s;
}

/**
 * @brief Turns on escape sequences for a console.
 *
 * @param[in] h Output handle.
 * @return True if the console understands them.
 */
bool enableEscapes(HANDLE h) {
    DWORD mode;
    return GetConsoleMode(h, &mode) && SetConsoleMode(h, mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}

/**
 * @brief Runs when the console is closed or Ctrl+Break is pressed.
 *
 * @param[in] event Kind of event.
 * @return TRUE, because the event is handled.
 */
BOOL WINAPI onConsoleEvent(DWORD event) {
    closing = true;
    // Windows ends the program when this returns for a closing window, so give the live view time to save.
    if (event == CTRL_CLOSE_EVENT || event == CTRL_LOGOFF_EVENT || event == CTRL_SHUTDOWN_EVENT)
        for (int i = 0; i < 30 && !restored; ++i) Sleep(100);
    return TRUE;
}

} // namespace

/**
 * Windows: switches to the alternate screen and to reading single keys.
 */
Terminal::Terminal() {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    GetConsoleMode(in, &inBefore);
    SetConsoleMode(in, ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT);       // Ctrl+C arrives as a key
    restored = false;
    SetConsoleCtrlHandler(onConsoleEvent, TRUE);
    write("\x1b[?1049h\x1b[?25l\x1b[?7l");
}

/**
 * Windows: restores the screen and the console settings.
 */
Terminal::~Terminal() {
    write("\x1b[?7h\x1b[?25h\x1b[?1049l");
    SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), inBefore | ENABLE_EXTENDED_FLAGS);
    if (pageBefore) SetConsoleOutputCP(pageBefore);
    restored = true;
}

/**
 * Windows: reads the size of the visible part of the console. Described in cli.h.
 */
void Terminal::size(int& width, int& height) const {
    CONSOLE_SCREEN_BUFFER_INFO i;
    const bool ok = GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &i);
    width = ok ? i.srWindow.Right - i.srWindow.Left + 1 : 80;
    height = ok ? i.srWindow.Bottom - i.srWindow.Top + 1 : 24;
}

/**
 * Windows: reads key events. Described in cli.h.
 */
int Terminal::key(int waitMs) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (closing) return KeyQuit;
    const DWORD wait = WaitForSingleObject(in, DWORD(waitMs));
    if (closing || wait == WAIT_FAILED) return KeyQuit;
    if (wait != WAIT_OBJECT_0) return KeyNone;
    INPUT_RECORD r;
    DWORD n = 0;
    if (!ReadConsoleInputW(in, &r, 1, &n)) return KeyQuit;
    if (!n || r.EventType != KEY_EVENT || !r.Event.KeyEvent.bKeyDown) return KeyNone;
    switch (r.Event.KeyEvent.wVirtualKeyCode) {
    case VK_UP: return KeyUp;
    case VK_DOWN: return KeyDown;
    case VK_LEFT: return KeyLeft;
    case VK_RIGHT: return KeyRight;
    case VK_PRIOR: return KeyPageUp;
    case VK_NEXT: return KeyPageDown;
    case VK_HOME: return KeyHome;
    case VK_END: return KeyEnd;
    case VK_F5: return KeyF5;
    }
    const wchar_t c = r.Event.KeyEvent.uChar.UnicodeChar;
    return c == 3 ? int(KeyQuit) : c > 0 && c < 0x80 ? int(c) : int(KeyOther);
}

/**
 * Windows: uses WriteFile(); the console is set to UTF-8. Described in cli.h.
 */
void Terminal::write(const std::string& s) {
    DWORD n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s.data(), DWORD(s.size()), &n, nullptr);
}

/**
 * Windows: tests for a console handle. Described in cli.h.
 */
bool isTerminal(Stream s) {
    DWORD mode;
    return GetConsoleMode(GetStdHandle(s == Stream::Out ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE), &mode);
}

/**
 * Windows: needs Windows 10 or later. Described in cli.h.
 */
bool canRunLive() {
    DWORD mode;
    return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) && enableEscapes(GetStdHandle(STD_OUTPUT_HANDLE));
}

/**
 * Windows: sets the console to UTF-8 until the program ends. Described in cli.h.
 */
Style terminalStyle() {
    Style s;
    if (isTerminal(Stream::Out) || isTerminal(Stream::Err)) {
        pageBefore = GetConsoleOutputCP();
        SetConsoleOutputCP(CP_UTF8);
        std::atexit([] { if (pageBefore) SetConsoleOutputCP(pageBefore); });
    }
    const wchar_t* off = _wgetenv(L"NO_COLOR");
    s.color = enableEscapes(GetStdHandle(STD_OUTPUT_HANDLE)) && !(off && *off) ? ColorMode::True : ColorMode::None;
    return s;
}

/**
 * Windows: reads the command line again, because main() does not get Unicode. Described in cli.h.
 */
std::vector<std::string> programArguments(int, char**) {
    std::vector<std::string> out;
    int n = 0;
    if (wchar_t** list = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = 1; i < n; ++i) out.push_back(utf8(list[i]));
        LocalFree(list);
    }
    return out;
}

/**
 * Windows: uses GetModuleFileNameW(). Described in cli.h.
 */
std::filesystem::path programFolder() {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size())));
    return std::filesystem::path(exe).parent_path();
}

} // namespace pm
