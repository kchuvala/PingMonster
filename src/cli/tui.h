/**
 * @file src/cli/tui.h
 * @brief Full-screen text interface of the console program, built with FTXUI.
 */
#pragma once
#include "cli.h"
#include <chrono>
#include <ftxui/component/component_base.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/box.hpp>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace pm {

namespace ft = ftxui;                      ///< Short name for FTXUI, which has its own App and Color.

class Dialog;

/** @brief The whole screen: the host list, with any open dialogs on top. */
class Tui : public ft::ComponentBase {
public:
    Tui(App& application, const Style& textStyle, std::function<void()> onQuit);
    ~Tui() override;

    ft::Element OnRender() override;
    bool OnEvent(ft::Event e) override;
    ft::Component ActiveChild() override;
    bool Focusable() const override;
    bool poll();

    void open(std::shared_ptr<Dialog> d);
    void close();
    void message(const std::string& text);
    void confirm(const std::string& text, const std::string& action, std::function<void()> then);
    bool commit(const Config& c);

    void addHost();
    void editHost(int id);
    void scan();

    App& app;                              ///< The application.
    const Style style;                     ///< How to draw.
    std::function<std::pair<int, int>()> size;   ///< Gets the screen size in columns and lines.

private:
    /** @brief What the selection stands for. */
    struct Target {
        int host = 0;                      ///< Host id, or 0.
        bool isGroup = false;              ///< True for a group heading.
        std::string group;                 ///< Group of the heading; empty for ungrouped hosts.
    };
    /** @brief Part of the screen that can be clicked. */
    struct Hit {
        int x0 = 0;                        ///< First column.
        int x1 = 0;                        ///< Column after the last one.
        int y = 0;                         ///< Line.
        int index = 0;                     ///< Item that is selected by a click.
    };
    Target target() const;
    void rebuild();
    ft::Element drawMain(int width, int height);
    bool onKey(const ft::Event& e);
    bool onMouse(const ft::Event& e);
    void activate();
    void pingTarget();
    void pauseTarget();
    void pinTarget();
    void removeTarget();
    void editGroup(const std::string& name);
    void details();
    void menu();
    void help();
    void settings();
    void openFile();
    void saveFile();
    void saveFileAs();
    void setFold(const std::string& group, bool collapsed);
    void foldAll(bool collapsed);

    std::function<void()> quit_;           ///< Ends the program.
    std::vector<std::shared_ptr<Dialog>> dialogs_;   ///< Open dialogs; the last one is on top.
    std::vector<std::shared_ptr<Dialog>> closed_;    ///< Closed dialogs that may still be running a handler.
    View view_;                            ///< What is shown.
    uint64_t seen_ = 0;                    ///< Monitor::version() of what is shown.
    int selected_ = 0;                     ///< Selected item: first the tiles, then the rows.
    int top_ = 0;                          ///< First list row on screen.
    int page_ = 1;                         ///< Number of list rows on screen.
    int columns_ = 1;                      ///< Number of tile columns.
    std::vector<Hit> hits_;                ///< Clickable parts of the last screen.
    std::string note_;                     ///< Message shown in place of the key help.
    std::chrono::steady_clock::time_point nextReload_;   ///< When to look at the settings file again.
    std::chrono::steady_clock::time_point lastClick_;    ///< Time of the last click, to notice double clicks.
};

/** @brief A window on top of the screen. Tab and the arrow keys move between its fields. */
class Dialog : public ft::ComponentBase {
public:
    Dialog(Tui& owner, std::string heading, int columns);

    ft::Element OnRender() override;
    bool OnEvent(ft::Event e) override;
    ft::Component ActiveChild() override;
    void SetActiveChild(ft::ComponentBase* child) override;
    bool Focusable() const override;

    /**
     * @brief Called several times a second while the dialog is open.
     *
     * @return True if the screen must be drawn again.
     */
    virtual bool tick() { return false; }

protected:
    /**
     * @brief Draws the contents above the buttons.
     *
     * @return The contents.
     */
    virtual ft::Element body() = 0;

    /** @brief Runs when Enter is pressed in a text field or on a check box. */
    virtual void accept() {}

    ft::Component field(ft::Component c);
    ft::Component input(std::string* text, const std::string& hint = "");
    ft::Component check(const std::string& label, bool* on, std::function<void()> changed = {});
    ft::Component button(const std::string& label, std::function<void()> run);
    ft::Element row(const std::string& label, const ft::Component& c, const std::string& unit = "") const;
    ft::Element line(const std::string& text) const;
    int inner() const;
    ft::Element buttonRow(const std::vector<ft::Component>& list) const;
    void focus(const ft::Component& c);
    bool has(const ft::Component& c) const;

    Tui& ui;                               ///< The screen that shows this dialog.
    std::string title;                     ///< Title in the frame.
    std::string error;                     ///< Problem with the entries, shown above the buttons.
    int width;                             ///< Preferred width in columns.
    std::vector<ft::Component> fields;     ///< Everything that can be focused, in order.
    std::vector<ft::Component> inputs;     ///< Those fields that are text fields.
    std::vector<ft::Component> buttons;    ///< Buttons shown at the bottom.
    size_t focused = 0;                    ///< Index into Dialog::fields.
};

/** @brief A scrolling list in a dialog. */
class ListBox : public ft::ComponentBase {
public:
    /** @brief Draws one item in the given width, without any colors for the selection. */
    using DrawFn = std::function<ft::Element(int item, int width)>;
    ListBox(std::function<int()> itemCount, DrawFn drawItem, int lines);

    ft::Element OnRender() override;
    bool OnEvent(ft::Event e) override;
    bool Focusable() const override;

    int selected = 0;                      ///< Selected item.
    int height;                            ///< Number of lines shown.
    int width = 40;                        ///< Number of columns, set by the dialog before drawing.
    std::function<void()> enter;           ///< Runs when Enter is pressed or an item is double-clicked.
    std::function<bool(const ft::Event&)> key;   ///< Gets other keys; returns true if it used the key.

private:
    std::function<int()> count_;           ///< Gets the number of items.
    DrawFn draw_;                          ///< Draws an item.
    int top_ = 0;                          ///< First item shown.
    ft::Box box_;                          ///< Where the list was drawn.
    std::chrono::steady_clock::time_point lastClick_;    ///< Time of the last click.
};

std::shared_ptr<Dialog> messageDialog(Tui& ui, const std::string& title, const std::vector<std::string>& lines);
std::shared_ptr<Dialog> confirmDialog(Tui& ui, const std::string& text, const std::string& action, std::function<void()> then);
std::shared_ptr<Dialog> pickDialog(Tui& ui, const std::string& title, const std::vector<std::string>& items, std::function<void(int)> then);
std::shared_ptr<Dialog> hostDialog(Tui& ui, const Config& cfg, const Host& h, std::function<void(const Host&)> then);
std::shared_ptr<Dialog> groupDialog(Tui& ui, const Config& cfg, const Group& g, std::function<void(const Group&)> then);
std::shared_ptr<Dialog> fileDialog(Tui& ui, bool saving, std::function<void(const std::filesystem::path&)> then);
std::shared_ptr<Dialog> scanDialog(Tui& ui);
std::shared_ptr<Dialog> settingsDialog(Tui& ui);

std::string readNumber(const std::string& text, int lo, int hi, const std::string& what, int& out);
ft::Element stateText(const Config& cfg, State s, const std::string& text);
int runTui(App& app, const std::vector<std::string>& warnings, const Style& style);

} // namespace pm
