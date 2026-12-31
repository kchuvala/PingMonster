/**
 * @file tests/test_cli.cpp
 * @brief Tests for the console program. The exit code is 0 if every check passes.
 */
#include "../cli/cli.h"
#include <cstdio>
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
 * @brief Removes color and effect sequences.
 *
 * @param[in] s Text from the renderer.
 * @return Only the visible text.
 */
static std::string plain(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != 27) { out += s[i]; continue; }
        while (i < s.size() && s[i] != 'm') ++i;
    }
    return out;
}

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
    CHECK(parseOptions({"--help", "junk"}).help && parseOptions({"--version"}).version);
    for (auto& bad : std::vector<std::vector<std::string>>{{"chekc"}, {"--nope"}, {"--config"}, {"--config", "a", "b.ini"}, {"scan"}, {"scan", "a", "b"},
                                                           {"a.ini", "b.ini"}, {"list", "--add"}, {"--json"}, {""}, {"--config", "a", "--config", "b"}})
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

/**
 * @brief Tests that screens of every size are filled exactly, and that always-visible hosts are shown.
 */
static void screens() {
    App app;
    app.pauseAll = true;
    for (int i = 0; i < 40; ++i) {
        Host h;
        h.name = (i % 3 ? "Host with a rather long name " : "\xE5\xAE\xA2\xE5\x8E\x85 TV ") + std::to_string(i);
        h.address = "10.0.0." + std::to_string(i);
        h.group = i % 2 ? "TV Boxes" : "";
        h.pinned = i < 9;
        app.cfg.addHost(h);
    }
    app.apply();
    const View v = app.view(true);
    bool exact = true;
    for (bool unicode : {true, false})
        for (ColorMode m : {ColorMode::None, ColorMode::Basic, ColorMode::True})
            for (int w = 1; w <= 170; w += 7)
                for (int h = 1; h <= 60; h += 3)
                    for (int sel : {0, 5, 12, 999}) {
                        LiveState s; s.selected = sel; s.title = "x.ini"; s.paused = sel == 5;
                        const Style st{m, unicode};
                        for (auto& lines : {renderFrame(v, app.cfg, s, w, h, st), renderHelp(w, h, st)}) {
                            exact = exact && int(lines.size()) == h;
                            for (auto& l : lines) exact = exact && textWidth(plain(l)) == w;
                        }
                    }
    CHECK(exact);

    LiveState s;
    s.selected = 999;
    auto lines = renderFrame(v, app.cfg, s, 80, 24, Style{});
    std::string all;
    for (auto& l : lines) all += plain(l) + "\n";
    CHECK(s.selected == int(v.tiles.size() + v.rows.size()) - 1 && s.top == int(v.rows.size()) - s.page);
    CHECK(s.columns == 2 && all.find("Paused") != std::string::npos && all.find("10.0.0.38") != std::string::npos && all.find("+") == std::string::npos);
    s.selected = 0; s.top = 0;
    all.clear();
    for (auto& l : renderFrame(v, app.cfg, s, 40, 9, Style{})) all += plain(l) + "\n";
    CHECK(all.find("+") == std::string::npos);                      // nine tiles still fit in three lines
    all.clear();
    for (auto& l : renderFrame(View(), app.cfg, s, 80, 24, Style{})) all += plain(l) + "\n";
    CHECK(all.find("No hosts yet") != std::string::npos && s.selected == 0);
}

/**
 * @brief Runs all tests.
 *
 * @return 0 if every check passed, otherwise 1.
 */
int main() {
    options(); text(); screens();
    std::printf("console: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
