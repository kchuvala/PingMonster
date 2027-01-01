/**
 * @file src/cli/term_win.cpp
 * @brief Terminal access for Windows 10 and later.
 */
#define NOMINMAX   ///< Keeps windows.h from defining min and max macros.
#include <windows.h>
#include <shellapi.h>
#include "cli.h"
#include <cstdlib>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004   ///< Missing from older headers.
#endif

namespace pm {

namespace {

UINT pageBefore = 0;                       ///< Output code page to restore; 0 if unchanged.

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

} // namespace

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
