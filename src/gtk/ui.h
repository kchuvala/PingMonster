/**
 * @file src/gtk/ui.h
 * @brief Dialogs and helpers of the Linux user interface.
 */
#pragma once
#include "../core/app.h"
#include <functional>
#include <gtk/gtk.h>
#include <string>

void message(GtkWindow* parent, GtkMessageType type, const std::string& text);
bool confirm(GtkWindow* parent, const std::string& text, const char* action);

void onSignal(GtkWidget* w, const char* signal, std::function<void()> fn);

PangoFontDescription* listFontOf(const pm::Config& cfg);
int systemFontSize();
bool chooseFile(GtkWindow* parent, bool saving, std::filesystem::path& file, bool log = false);
bool hostDialog(GtkWindow* parent, const pm::Config& cfg, pm::Host& h);
std::vector<pm::FoundHost> scanDialog(GtkWindow* parent, const pm::App& app);
void settingsDialog(GtkWindow* parent, pm::App& app, std::function<void()> applied);
