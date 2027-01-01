/**
 * @file src/win32/ui.h
 * @brief Dialogs and helpers of the Windows user interface.
 */
#pragma once
#define NOMINMAX   ///< Keeps windows.h from defining min and max macros.
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include "../core/app.h"
#include "resource.h"
#include <functional>
#include <string>

std::wstring wide(const std::string& utf8);
std::string utf8(const std::wstring& w);
std::wstring controlText(HWND w);

/**
 * @brief Converts a color to the Windows format.
 *
 * @param[in] c Color.
 * @return The same color as a COLORREF.
 */
inline COLORREF ref(pm::Color c) { return RGB(c.r, c.g, c.b); }
int dpiOf(HWND w);
constexpr int kSystemFontSize = 9;         ///< Size of the user interface font, in points.
LOGFONTW listFontOf(const pm::Config& cfg, double points, int dpi, bool heading);

void message(HWND parent, UINT icon, const std::string& text);
bool confirm(HWND parent, const std::string& text);

bool chooseFile(HWND parent, bool saving, std::filesystem::path& file, bool log = false);
bool hostDialog(HWND parent, const pm::Config& cfg, pm::Host& h);
std::vector<pm::FoundHost> scanDialog(HWND parent, const pm::App& app);
void settingsDialog(HWND parent, pm::App& app, std::function<void()> applied);
