/**
 * @file src/cli/term_linux.cpp
 * @brief Terminal access for Linux.
 */
#include "cli.h"
#include <clocale>
#include <cstdlib>
#include <cstring>
#include <langinfo.h>
#include <unistd.h>

namespace pm {

/**
 * Linux: uses isatty(). Described in cli.h.
 */
bool isTerminal(Stream s) { return isatty(s == Stream::Out ? STDOUT_FILENO : STDERR_FILENO); }

/**
 * Linux: also needs a usable TERM. Described in cli.h.
 */
bool canRunLive() {
    const char* t = std::getenv("TERM");
    return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO) && t && *t && std::strcmp(t, "dumb");
}

/**
 * Linux: uses the locale, TERM and COLORTERM. Described in cli.h.
 */
Style terminalStyle() {
    Style s;
    std::setlocale(LC_CTYPE, "");
    const char* set = nl_langinfo(CODESET);
    s.unicode = set && !std::strcmp(set, "UTF-8");
    const auto env = [](const char* n) { const char* v = std::getenv(n); return std::string(v ? v : ""); };
    const std::string term = env("TERM"), depth = env("COLORTERM");
    if (!env("NO_COLOR").empty() || term.empty() || term == "dumb") s.color = ColorMode::None;
    else if (depth == "truecolor" || depth == "24bit") s.color = ColorMode::True;
    else if (term.find("256color") != std::string::npos) s.color = ColorMode::Palette;
    else s.color = ColorMode::Basic;
    return s;
}

/**
 * Linux: uses the arguments given to main(). Described in cli.h.
 */
std::vector<std::string> programArguments(int argc, char** argv) {
    return argc > 1 ? std::vector<std::string>(argv + 1, argv + argc) : std::vector<std::string>();
}

/**
 * Linux: follows /proc/self/exe. Described in cli.h.
 */
std::filesystem::path programFolder() {
    std::error_code ec;
    return std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
}

} // namespace pm
