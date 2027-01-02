/**
 * @file src/cli/options.cpp
 * @brief Command line of the console program.
 */
#include "cli.h"

namespace pm {

const char* const kCliUsage =
    "PingMonster for the console\n"
    "\n"
    "Usage:\n"
    "  pingmonster-cli [FILE.ini]             Text interface (press M for the menu, ? for help)\n"
    "  pingmonster-cli list [NAME...]         List hosts without pinging them\n"
    "  pingmonster-cli check [NAME...]        Ping hosts once and print the results\n"
    "  pingmonster-cli check ADDRESS... --add Also add hosts that are not in the list\n"
    "  pingmonster-cli scan SUBNET [--add]    Find hosts, for example in 192.168.1.0/24\n"
    "\n"
    "NAME is the name or address of a host, or the name of a group. Without one, all hosts are used.\n"
    "check also pings hostnames and IPv4 addresses that are not in the list.\n"
    "\n"
    "Options:\n"
    "  --config FILE.ini   Use this settings file instead of the default one\n"
    "  --json              Print JSON (list, check and scan)\n"
    "  --add               Add new hosts to the group \"Scanned\" (check and scan)\n"
    "  --no-arp            Scan with pings only\n"
    "  --no-color          Do not use colors\n"
    "  --version           Print the version\n"
    "  --help              Print this help\n"
    "\n"
    "Exit codes:\n"
    "  0  success; for \"check\", every host that is not paused is online\n"
    "  1  \"check\": at least one host is not online; \"scan\": no hosts found\n"
    "  2  an error, such as an invalid address or a settings file that cannot be read\n";

/**
 * @brief Parses the command line of the console program.
 *
 * @param[in] args Arguments in UTF-8, without the program name.
 * @return What was asked for. If Options::error is set, the rest should be ignored.
 */
Options parseOptions(const std::vector<std::string>& args) {
    Options o;
    std::vector<std::string> words;
    std::string file;
    bool plain = false;                    // after "--", everything is a word
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (plain || a.empty() || a[0] != '-') words.push_back(a);
        else if (a == "--") plain = true;
        else if (a == "--help" || a == "-h") o.help = true;
        else if (a == "--version") o.version = true;
        else if (a == "--json") o.json = true;
        else if (a == "--no-color") o.color = false;
        else if (a == "--add") o.add = true;
        else if (a == "--no-arp") o.arp = false;
        else if (a == "--config") {
            if (++i == args.size() || args[i].empty()) { o.error = "--config needs a file name."; return o; }
            if (!file.empty()) { o.error = "Only one settings file can be used."; return o; }
            file = args[i];
        } else { o.error = "Unknown option: " + a; return o; }
    }
    if (o.help || o.version) return o;

    const std::string first = words.empty() ? "" : words[0];
    if (first == "list") o.command = Command::List;
    else if (first == "check") o.command = Command::Check;
    else if (first == "scan") o.command = Command::Scan;
    if (o.command == Command::Live) {
        if (words.size() > 1 || (!words.empty() && first.empty())) o.error = "Unknown command: " + first;
        else if (!words.empty() && !file.empty()) o.error = "Only one settings file can be used.";
        else if (!words.empty()) {
            // A mistyped command must not create a settings file with that name.
            if (first.find_first_of("./\\") == std::string::npos) o.error = "Unknown command: " + first + ". To open a file with that name, use --config.";
            else file = first;
        }
        if (o.error.empty() && o.json) o.error = "--json needs a command: list, check or scan.";
    } else if (o.command == Command::Scan) {
        if (words.size() != 2) o.error = "scan needs one subnet, like 192.168.1.0/24.";
        else o.subnet = words[1];
    } else o.names.assign(words.begin() + 1, words.end());
    if (o.error.empty() && !o.arp && o.command != Command::Scan) o.error = "--no-arp can only be used with scan.";
    if (o.error.empty() && o.add && o.command != Command::Scan && o.command != Command::Check) o.error = "--add can only be used with check or scan.";
    if (o.error.empty() && o.add && o.command == Command::Check && o.names.empty()) o.error = "check --add needs the address of at least one host.";
    if (o.error.empty() && !file.empty()) o.file = std::filesystem::absolute(std::filesystem::u8path(file));
    return o;
}

} // namespace pm
