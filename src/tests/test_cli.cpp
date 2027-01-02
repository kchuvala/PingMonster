/**
 * @file src/tests/test_cli.cpp
 * @brief Tests for the console program. The exit code is 0 if every check passes.
 */
#include "../cli/tui.h"
#include <cstdio>
#include <fstream>
#include <ftxui/screen/screen.hpp>
#include <ftxui/screen/terminal.hpp>
#include <thread>
using namespace pm;
static int fails = 0;                      ///< Number of failed checks.
static int checks = 0;                     ///< Number of checks made.

/**
 * @brief Counts a check and reports the line if the condition is false.
 *
 * @param[in] x Condition that should be true.
 */
#define CHECK(x) do { ++checks; if (!(x)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/**
 * @brief Tests the command line.
 */
static void options() {
    CHECK(parseOptions({}).command == Command::Live && parseOptions({}).error.empty());
    CHECK(parseOptions({"lab.ini"}).file == std::filesystem::absolute("lab.ini"));
    CHECK(parseOptions({"--config", "lab"}).file == std::filesystem::absolute("lab"));
    Options o = parseOptions({"check", "TV Boxes", "--json", "--config", "a.ini", "--no-color", "--", "-odd"});
    CHECK(o.error.empty() && o.command == Command::Check && o.json && !o.color && o.names.size() == 2 && o.names[1] == "-odd" && o.file.filename() == "a.ini");
    o = parseOptions({"scan", "10.0.0.0/24", "--add", "--no-arp"});
    CHECK(o.error.empty() && o.command == Command::Scan && o.add && !o.arp && o.subnet == "10.0.0.0/24");
    o = parseOptions({"check", "10.0.0.5", "nas.local", "--add"});
    CHECK(o.error.empty() && o.command == Command::Check && o.add && o.names.size() == 2);
    CHECK(parseOptions({"--help", "junk"}).help && parseOptions({"--version"}).version);
    for (auto& bad : std::vector<std::vector<std::string>>{{"chekc"}, {"--nope"}, {"--config"}, {"--config", "a", "b.ini"}, {"scan"}, {"scan", "a", "b"},
                                                           {"a.ini", "b.ini"}, {"list", "--add"}, {"list", "a", "--add"}, {"check", "--add"}, {"check", "a", "--no-arp"}, {"--add"}, {"--json"}, {""}, {"--config", "a", "--config", "b"}})
        CHECK(!parseOptions(bad).error.empty());
}

/**
 * @brief Tests text width, shortening, unsafe characters, colors and JSON.
 */
static void text() {
    Style u, a;
    a.unicode = false;
    CHECK(textWidth("abc") == 3 && textWidth("T\xC3\xA9l\xC3\xA9") == 4 && textWidth("\xE5\xAE\xA2\xE5\x8E\x85") == 4 && textWidth("e\xCC\x81") == 1);
    CHECK(fit("abc", 5, u) == "abc  " && fit("abc", 5, u, true) == "  abc" && fit("abcdef", 4, u) == "abc\xE2\x80\xA6" && fit("abcdefgh", 6, a) == "abc...");
    CHECK(fit("abc", 0, u).empty() && textWidth(fit("\xE5\xAE\xA2\xE5\x8E\x85\xE5\xAE\xA2", 4, u)) == 4 && fit("abcdef", 1, u) == "\xE2\x80\xA6");
    CHECK(clean("a\x1b[31mb\nc\x7f") == "a?[31mb?c?" && clean("x\xFFy\xC2") == "x?y?" && clean("\xC2\x9B" "31m") == "?31m" && clean("a\xE2\x80\xAE" "b") == "a?b");
    CHECK(clean("T\xC3\xA9", false) == "T?" && clean("T\xC3\xA9") == "T\xC3\xA9");
    CHECK(jsonText("a\"b\\c\n\xC3\xA9\xFF") == "\"a\\\"b\\\\c\\u000a\xC3\xA9\\ufffd\"");
    CHECK(paint({0, 255, 255}, ColorMode::True) == "\x1b[30;48;2;0;255;255m" && paint({1, 2, 3}, ColorMode::None).empty());
    CHECK(paint({0, 255, 255}, ColorMode::Palette) == "\x1b[38;5;16;48;5;51m" && paint({0x9E, 0x9E, 0x9E}, ColorMode::Palette) == "\x1b[38;5;16;48;5;247m");
    CHECK(paint({200, 40, 40}, ColorMode::Basic) == "\x1b[97;41m");
}

/** @brief The text interface on a screen in memory, with keys typed by the test. */
struct Desk {
    App app;                               ///< Application; nothing is pinged.
    std::filesystem::path file;            ///< Its settings file.
    bool quit = false;                     ///< True once the interface has asked to end.
    int w = 100;                           ///< Screen width.
    int h = 30;                            ///< Screen height.
    std::shared_ptr<Tui> ui;               ///< The interface.

    /**
     * @brief Opens a settings file and the interface.
     *
     * @param[in] ini Contents of the settings file.
     * @param[in] style How to draw.
     */
    explicit Desk(const std::string& ini, const Style& style = Style{ColorMode::True, true}) {
        const auto dir = std::filesystem::temp_directory_path() / "pm_tui";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        file = dir / "PingMonster.ini";
        std::ofstream(file, std::ios::binary) << ini;
        app.pauseAll = true;
        app.open(file);
        ui = std::make_shared<Tui>(app, style, [this] { quit = true; });
        ui->size = [this] { return std::make_pair(w, h); };
    }

    /**
     * @brief Draws the screen.
     *
     * @return Its text, one line per row.
     */
    std::string show() {
        auto s = ft::Screen::Create(ft::Dimension::Fixed(w), ft::Dimension::Fixed(h));
        ft::Render(s, ui->Render());
        std::string out;
        for (int y = 0; y < h; ++y) { for (int x = 0; x < w; ++x) out += s.at(x, y); out += "\n"; }
        return out;
    }

    /**
     * @brief Tests whether the screen shows a text.
     *
     * @param[in] t Text.
     * @return True if it does.
     */
    bool sees(const std::string& t) { return show().find(t) != std::string::npos; }

    /**
     * @brief Presses a key.
     *
     * @param[in] e Key.
     * @param[in] times How often.
     * @return This object, so that calls can be chained.
     */
    Desk& key(const ft::Event& e, int times = 1) { while (times--) { ui->OnEvent(e); show(); } return *this; }

    /**
     * @brief Types text.
     *
     * @param[in] t ASCII text.
     * @return This object.
     */
    Desk& type(const std::string& t) { for (char c : t) key(ft::Event::Character(c)); return *this; }

    /**
     * @brief Clicks on the first place where the screen shows a text.
     *
     * @param[in] t Text.
     * @param[in] button Mouse button.
     * @return True if the text is there.
     */
    bool click(const std::string& t, ft::Mouse::Button button = ft::Mouse::Left) {
        const std::string all = show();
        const size_t at = all.find(t);
        if (at == std::string::npos) return false;
        const size_t line = at ? all.rfind('\n', at - 1) : std::string::npos;
        const std::string before = line == std::string::npos ? all.substr(0, at) : all.substr(line + 1, at - line - 1);
        ft::Mouse m;
        m.button = button;
        m.motion = ft::Mouse::Pressed;
        m.x = textWidth(before);
        for (size_t i = 0; i < at; ++i) m.y += all[i] == '\n';
        ui->OnEvent(ft::Event::Mouse("", m));
        m.motion = ft::Mouse::Released;
        ui->OnEvent(ft::Event::Mouse("", m));
        return true;
    }
};

/** @brief Settings used by the tests of the text interface. */
static const char* const kSample =
    "[General]\ndefault_interval = 60\n[Group 1]\nname = TV Boxes\n[Group 2]\nname = Phones\n"
    "[Host 1]\nname = Living Room\naddress = 127.0.0.1\ngroup = TV Boxes\nalways_visible = yes\n"
    "[Host 2]\nname = Bedroom\naddress = 127.0.0.2\ngroup = TV Boxes\n"
    "[Host 3]\nname = Tablet\naddress = 127.0.0.3\ngroup = Phones\n"
    "[Host 4]\nname = Router\naddress = 127.0.0.4\n";

/**
 * @brief Tests the main screen: keys, menu, mouse, and adding, editing and removing hosts.
 */
static void mainScreen() {
    using E = ft::Event;
    Desk d(kSample);
    CHECK(d.sees("PingMonster  PingMonster.ini") && d.sees("ALL PAUSED") && d.sees("Living Room") && d.sees("TV Boxes") && d.sees("4 hosts"));
    const auto host = [&](const char* name) -> const Host* { for (auto& h : d.app.cfg.hosts) if (h.name == name) return &h; return nullptr; };

    // add: a bad address keeps the dialog open; the group can be chosen from a list
    d.key(E::Character('+')).type("New TV").key(E::Tab).type("10.0.0.300").key(E::Return);
    CHECK(d.sees("Add host") && d.sees("not a valid IPv4"));
    d.key(E::Backspace);
    CHECK(!d.sees("not a valid IPv4"));
    d.key(E::Tab, 2).key(E::Return);
    CHECK(d.sees("(Ungrouped)"));
    d.key(E::ArrowDown, 2).key(E::Return).key(E::Tab, 2).key(E::Character(' ')).key(E::Return);
    CHECK(!d.sees("Add host") && host("New TV") && host("New TV")->group == "Phones" && host("New TV")->pinned && host("New TV")->interval == 60);
    { std::ifstream f(d.file); std::string all((std::istreambuf_iterator<char>(f)), {}); CHECK(all.find("name = New TV") != std::string::npos); }

    // edit with a new group, wrong numbers, cancel
    CHECK(d.click("Bedroom"));
    d.key(E::Return);
    CHECK(d.sees("Edit host"));
    d.type(" 2").key(E::Tab, 2).key(E::Backspace, 8).type("Lab").key(E::Tab, 2).key(E::Backspace, 3).type("0").key(E::Return);
    CHECK(d.sees("The interval must be"));
    d.key(E::Backspace).type("15").key(E::Tab).key(E::Backspace).type("443").key(E::Return);
    CHECK(host("Bedroom 2") && host("Bedroom 2")->group == "Lab" && host("Bedroom 2")->interval == 15 && host("Bedroom 2")->tcpPort == 443 && d.app.cfg.findGroup("Lab"));
    d.key(E::Return).type("xyz").key(E::Escape);
    CHECK(host("Bedroom 2") && !d.sees("Edit host"));

    // keys on the selected host and group
    d.key(E::Character('p')); CHECK(!host("Bedroom 2")->enabled);
    d.key(E::Character('t')); CHECK(host("Bedroom 2")->pinned);
    d.key(E::Character('t')); CHECK(!host("Bedroom 2")->pinned);
    d.key(E::Character('i')); CHECK(d.sees("127.0.0.2") && d.sees("TCP port:  443"));
    d.key(E::Return);
    CHECK(d.click("Phones")); d.key(E::Character('p')); CHECK(!d.app.cfg.findGroup("Phones")->enabled);
    d.key(E::Character(' ')); CHECK(d.app.cfg.isCollapsed("Phones") && !d.sees("Tablet"));
    d.key(E::Character('e')); CHECK(d.sees("Tablet"));
    d.key(E::Character('c')); CHECK(!d.sees("Tablet") && !d.sees("Router"));
    d.key(E::Character('E'));
    d.key(E::Character('a')); CHECK(!d.app.pauseAll); d.key(E::Character('a'));

    // remove: Cancel is the default
    CHECK(d.click("Router")); d.key(E::Delete); CHECK(d.sees("Remove Router"));
    d.key(E::Return); CHECK(host("Router"));
    d.key(E::Delete).key(E::Tab).key(E::Return); CHECK(!host("Router"));

    // menu by key and right click; double click edits
    d.key(E::Character('m')); CHECK(d.sees("Collapse all groups"));
    d.key(E::Escape); CHECK(!d.sees("Collapse all groups"));
    CHECK(d.click("Tablet", ft::Mouse::Right) && d.sees("Edit Tablet"));
    d.key(E::ArrowDown).key(E::Return); CHECK(d.sees("Address:   127.0.0.3")); d.key(E::Escape);
    CHECK(d.click("Phones", ft::Mouse::Right) && d.sees("Edit group Phones"));
    d.key(E::Return).type("!").key(E::Return); CHECK(d.app.cfg.findGroup("Phones!") && host("Tablet")->group == "Phones!");
    CHECK(d.click("Tablet") && d.click("Tablet") && d.sees("Edit host"));
    CHECK(d.click("[ Cancel ]") && !d.sees("Edit host"));
    d.key(E::Character('?')); CHECK(d.sees("Scan a subnet")); d.key(E::Return);
    CHECK(!d.quit); d.key(E::Escape); CHECK(!d.quit); d.key(E::Character('q')); CHECK(d.quit);

    // an edit from outside is loaded, but not while a dialog is open
    std::ofstream(d.file, std::ios::app) << "[Host 90]\naddress = 127.0.0.90\nname = Outside\n";
    d.key(E::Character('+'));
    for (int i = 0; i < 24; ++i) { d.ui->poll(); std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
    CHECK(!host("Outside")); d.key(E::Escape);
    for (int i = 0; i < 24; ++i) { d.ui->poll(); std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
    CHECK(host("Outside") && d.sees("Outside"));
}

/**
 * @brief Tests the Settings window.
 */
static void settings() {
    using E = ft::Event;
    Desk d(kSample);
    Config& c = d.app.cfg;
    d.w = 78; d.h = 20;                    // no part of the main screen beside the window
    d.key(E::Character('s'));
    CHECK(d.sees("[Hosts]") && d.sees("Bedroom") && d.sees("Always show"));
    // mark two hosts and pause them; nothing changes until Apply
    d.key(E::Tab).key(E::Character(' '), 2); CHECK(d.sees("2 marked"));
    CHECK(d.click("[ Pause/Resume ]") && c.hosts[0].enabled);
    CHECK(d.click("[ Apply ]") && !c.hosts[0].enabled && !c.hosts[1].enabled && c.hosts[2].enabled && d.sees("[Hosts]"));
    // move, add, remove
    CHECK(d.click("*Bedroom")); CHECK(d.click("[ Up ]")); CHECK(d.click("[ Add ]") && d.sees("Add host"));
    d.type("Extra").key(E::Tab).type("extra.local").key(E::Return); CHECK(d.sees("Extra"));
    CHECK(d.click("[ Apply ]") && c.hosts.size() == 5 && c.hosts[0].name == "Bedroom");
    // groups
    CHECK(d.click(" Groups ") && d.sees("[Groups]"));
    CHECK(d.click("[ Add ]")); d.type("Phones").key(E::Return); CHECK(d.sees("already a group"));
    d.key(E::Backspace, 6).type("Lab").key(E::Return); CHECK(d.sees("Lab"));
    CHECK(d.click("[ Up ]"));
    CHECK(d.click(" TV Boxes")); CHECK(d.click("[ Remove ]") && d.sees("Remove the group TV Boxes"));
    d.key(E::Tab).key(E::Return);
    // colors
    CHECK(d.click(" Colors ") && d.sees("#2E8B57")); d.key(E::Tab).key(E::Return); CHECK(d.sees("Online color"));
    d.key(E::Backspace, 7).type("zz").key(E::Return); CHECK(d.sees("Enter a color"));
    d.key(E::Backspace, 2).type("#102030").key(E::Return); CHECK(d.sees("#102030"));
    d.key(E::ArrowDown).key(E::Return).key(E::Tab).key(E::ArrowDown, 2).key(E::Return);
    // general: a wrong number brings that tab to the front
    CHECK(d.click(" General ") && d.sees("60")); d.key(E::Tab).key(E::Backspace, 2).type("0");
    CHECK(d.click(" Hosts ") && d.click("[ OK ]") && d.sees("[General]") && d.sees("must be a number"));
    d.key(E::Tab).key(E::Backspace).type("90").key(E::Tab, 3).key(E::Character(' ')); CHECK(d.sees("[ ] If a ping fails"));
    CHECK(d.click("[ OK ]") && !d.sees("[General]"));
    CHECK(c.defaultInterval == 90 && !c.arpCheck && (c.colors[0] == Color{0x10, 0x20, 0x30}) && (c.colors[1] == Color{0, 255, 255}));
    // the log
    d.app.keepsLog = true;
    d.key(E::Character('s')).key(E::ArrowRight, 3); CHECK(d.sees("[ ] Write a log") && d.sees("PingMonster.log"));
    d.key(E::Tab, 5).key(E::Character(' ')).key(E::Tab, 2).type("my.log").key(E::Return);
    CHECK(c.log && !c.logPings && c.logFile == "my.log" && std::filesystem::exists(d.file.parent_path() / "my.log") && !d.sees("[General]"));
    d.key(E::Character('s')).key(E::ArrowRight, 3).key(E::Tab, 7).key(E::Backspace, 6).type("PingMonster.ini").key(E::Return);
    CHECK(!d.app.logProblem().empty() && !d.sees("PING now") && d.sees("log file")); d.key(E::Return);
    d.key(E::Character('s')).key(E::ArrowRight, 3).key(E::Tab, 5).key(E::Character(' ')).key(E::Return); CHECK(!c.log);
    CHECK(!c.findGroup("TV Boxes") && c.groups.size() == 2 && c.groups[0].name == "Lab" && c.hosts.size() == 5);
    // Cancel changes nothing
    d.key(E::Character('s')).key(E::Tab).key(E::Delete); CHECK(d.click("[ Cancel ]") && c.hosts.size() == 5);
    std::vector<std::string> w;
    App again; again.pauseAll = true; again.open(d.file); CHECK(again.cfg.str() == c.str());
}

/**
 * @brief Tests opening and saving files, and the subnet scan on this computer.
 */
static void filesAndScan() {
    using E = ft::Event;
    Desk d(kSample);
    const auto dir = d.file.parent_path();
    d.key(E::Character('m')).key(E::End).key(E::ArrowUp, 2).key(E::Return); CHECK(d.sees("Save as"));
    d.key(E::Backspace, 200).type("copy").key(E::Return);
    CHECK(d.app.file() == dir / "copy.ini" && std::filesystem::exists(dir / "copy.ini") && d.sees("Saved"));
    std::ofstream(dir / "other.ini") << "[boot]\nx = 1\n";
    d.key(E::Character('o')); CHECK(d.sees("PingMonster.ini") && d.sees("other.ini"));
    d.type("other.ini").key(E::Return); CHECK(d.sees("is not a PingMonster") && d.app.file() == dir / "copy.ini"); d.key(E::Return);
    d.key(E::CtrlO).key(E::Tab).key(E::Home).key(E::Return); CHECK(d.app.file() == dir / "PingMonster.ini");
    d.key(E::Character('m')).key(E::End).key(E::ArrowUp, 2).key(E::Return).key(E::Backspace, 200).type("copy.ini").key(E::Return);
    CHECK(d.sees("already exists")); d.key(E::Return); CHECK(d.app.file() == dir / "PingMonster.ini"); d.key(E::Escape);

    d.key(E::Character('f')); CHECK(d.sees("Scan subnet"));
    d.key(E::Backspace, 40).type("127.0.0.0").key(E::Return); CHECK(d.sees("Enter a subnet"));
    d.key(E::Backspace, 40).type("127.0.0.0/29").key(E::Return);
    for (int i = 0; i < 100 && d.ui->poll(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(d.sees("6 found, 2 new") && d.sees("[x] 127.0.0.5"));
    d.key(E::Home).key(E::Character(' ')); CHECK(d.sees("[ ] 127.0.0.5"));
    CHECK(d.click("[ Add selected ]") && d.app.cfg.hosts.size() == 5 && d.app.cfg.hosts.back().address != "127.0.0.5" && d.app.cfg.findGroup("Scanned"));
}

/**
 * @brief Draws every window on screens of many sizes, with and without color and Unicode.
 */
static void sizes() {
    using E = ft::Event;
    for (const Style& st : {Style{ColorMode::True, true}, Style{ColorMode::None, false}}) {
        Desk d(kSample, st);
        bool ascii = true;
        for (const char* open : {"", "m", "+", "s", "f", "o", "?"}) {
            if (*open) d.key(E::Character(open[0]));
            for (int tab = 0; tab < (*open == 's' ? 4 : 1); ++tab) {
                for (int w : {1, 10, 23, 24, 30, 40, 60, 80, 132}) for (int h : {1, 6, 7, 10, 16, 24, 50}) {
                    d.w = w; d.h = h;
                    const std::string s = d.show();
                    if (!st.unicode) for (char c : s) ascii = ascii && (unsigned char)c < 0x80;
                }
                if (*open == 's') { if (tab == 0) d.key(E::TabReverse).key(E::Tab); d.key(E::ArrowRight); }
            }
            if (*open) d.key(E::Escape);
        }
        CHECK(st.unicode || ascii);
        d.w = 80; d.h = 24;
        d.key(E::Character('s')); CHECK(d.sees("Settings") && d.sees("[ OK ]") && d.sees("[ Cancel ]"));
        d.key(E::ArrowRight, 2); CHECK(d.sees("Paused") && d.sees("[ Restore defaults ]") && d.sees("[ OK ]"));
    }
}

/**
 * @brief Runs all tests.
 *
 * @return 0 if every check passed, otherwise 1.
 */
int main() {
    options(); text(); mainScreen(); settings(); filesAndScan(); sizes();
    std::printf("console: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
