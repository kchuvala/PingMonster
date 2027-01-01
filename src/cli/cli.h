/**
 * @file src/cli/cli.h
 * @brief Parts of the console program: options, text output and the terminal.
 */
#pragma once
#include "../core/app.h"
#include <string>
#include <vector>

namespace pm {

// ---- options ------------------------------------------------------------------

/** @brief What the console program was asked to do. */
enum class Command {
    Live,                                  ///< Show the text interface.
    List,                                  ///< Print the hosts without pinging them.
    Check,                                 ///< Ping hosts once and print the results.
    Scan                                   ///< Scan a subnet and print the hosts found.
};

/** @brief Parsed command line of the console program. */
struct Options {
    Command command = Command::Live;       ///< What to do.
    std::string error;                     ///< Why the arguments make no sense; empty if they do.
    bool help = false;                     ///< True if help was requested.
    bool version = false;                  ///< True if the version was requested.
    bool json = false;                     ///< True to print JSON instead of a table.
    bool color = true;                     ///< False if color was turned off.
    bool add = false;                      ///< True to add the hosts found by a scan to the settings.
    bool arp = true;                       ///< False to scan without ARP.
    std::filesystem::path file;            ///< Settings file to use; empty for the default.
    std::vector<std::string> names;        ///< Hosts, addresses or groups to list or check; empty for all.
    std::string subnet;                    ///< Subnet to scan.
};
Options parseOptions(const std::vector<std::string>& args);
extern const char* const kCliUsage;        ///< Command line help of the console program.

// ---- text ---------------------------------------------------------------------

/** @brief Colors that a terminal can show. */
enum class ColorMode {
    None,                                  ///< No colors.
    Basic,                                 ///< The 16 standard colors.
    Palette,                               ///< The 256-color palette.
    True                                   ///< Any color.
};

/** @brief How to draw text on the terminal. */
struct Style {
    ColorMode color = ColorMode::None;     ///< Colors to use.
    bool unicode = true;                   ///< False if the terminal shows only ASCII.
};
int textWidth(const std::string& s);
std::string clean(const std::string& s, bool unicode = true);
std::string fit(const std::string& s, int width, const Style& style, bool right = false);
std::string paint(Color background, ColorMode mode);
std::string jsonText(const std::string& s);
extern const char* const kReset;           ///< Escape sequence that ends all colors and effects.

// ---- terminal -----------------------------------------------------------------

/** @brief Output stream of the program. */
enum class Stream {
    Out,                                   ///< Standard output.
    Err                                    ///< Standard error.
};
/**
 * @brief Tests whether a stream goes to a terminal rather than a file or another program.
 *
 * @param[in] s Stream.
 * @return True for a terminal.
 */
bool isTerminal(Stream s);
/**
 * @brief Tests whether the text interface can run here.
 *
 * @return True if input and output are a terminal that understands escape sequences.
 */
bool canRunLive();
/**
 * @brief Finds out what the terminal can show. Call once, at the start.
 *
 * Follows the NO_COLOR convention (https://no-color.org).
 *
 * @return Style for output to the terminal.
 */
Style terminalStyle();
/**
 * @brief Gets the command line arguments.
 *
 * @param[in] argc Number of arguments given to main().
 * @param[in] argv Arguments given to main().
 * @return Arguments in UTF-8, without the program name.
 */
std::vector<std::string> programArguments(int argc, char** argv);
/**
 * @brief Gets the folder that holds the program.
 *
 * @return The folder, or an empty path if it is not known.
 */
std::filesystem::path programFolder();

} // namespace pm
