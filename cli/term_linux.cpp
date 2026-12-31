/**
 * @file cli/term_linux.cpp
 * @brief Terminal access for Linux.
 */
#include "cli.h"
#include <cerrno>
#include <clocale>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <langinfo.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace pm {

namespace {

termios before;                            ///< Terminal settings to restore.
volatile std::sig_atomic_t closing = 0;    ///< Set when a signal asks the program to end.

/**
 * @brief Waits for input and reads one byte.
 *
 * @param[in] waitMs Longest time to wait, in milliseconds.
 * @return The byte, -1 if there was none in time, or -2 if the input has ended.
 */
int readByte(int waitMs) {
    pollfd p{STDIN_FILENO, POLLIN, 0};
    if (poll(&p, 1, waitMs) <= 0) return -1;
    unsigned char c;
    const ssize_t n = read(STDIN_FILENO, &c, 1);
    return n == 1 ? c : n < 0 && (errno == EINTR || errno == EAGAIN) ? -1 : -2;
}

} // namespace

/**
 * Linux: switches to the alternate screen and to reading single keys.
 */
Terminal::Terminal() {
    tcgetattr(STDIN_FILENO, &before);
    termios raw = before;
    raw.c_lflag &= ~tcflag_t(ICANON | ECHO | ISIG | IEXTEN);
    raw.c_iflag &= ~tcflag_t(IXON | ICRNL);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    struct sigaction a{};
    a.sa_handler = [](int) { closing = 1; };
    for (int sig : {SIGINT, SIGTERM, SIGHUP}) sigaction(sig, &a, nullptr);
    a.sa_handler = [](int) {};             // only wakes poll(), so that the screen is redrawn at once
    sigaction(SIGWINCH, &a, nullptr);
    write("\x1b[?1049h\x1b[?25l\x1b[?7l");
}

/**
 * Linux: restores the screen and the terminal settings.
 */
Terminal::~Terminal() {
    write("\x1b[?7h\x1b[?25h\x1b[?1049l");
    tcsetattr(STDIN_FILENO, TCSANOW, &before);
}

/**
 * Linux: asks the terminal driver. Described in cli.h.
 */
void Terminal::size(int& width, int& height) const {
    winsize w{};
    const bool ok = !ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) && w.ws_col && w.ws_row;
    width = ok ? w.ws_col : 80;
    height = ok ? w.ws_row : 24;
}

/**
 * Linux: decodes the escape sequences of special keys. Described in cli.h.
 */
int Terminal::key(int waitMs) {
    if (closing) return KeyQuit;
    const int c = readByte(waitMs);
    if (closing || c == -2 || c == 3) return KeyQuit;
    if (c == -1) return KeyNone;
    if (c == '\n') return KeyEnter;
    if (c != 27) return c < 0x80 ? c : int(KeyOther);
    int n = readByte(30);                  // a lone Escape is not followed by anything
    if (n < 0) return KeyEscape;
    if (n != '[' && n != 'O') return KeyOther;
    std::string seq;
    while ((n = readByte(30)) >= 0) {
        seq += char(n);
        if ((n >= 'A' && n <= 'Z') || (n >= 'a' && n <= 'z') || n == '~') break;
    }
    static const std::pair<const char*, int> keys[] = {
        {"A", KeyUp}, {"B", KeyDown}, {"C", KeyRight}, {"D", KeyLeft}, {"H", KeyHome}, {"F", KeyEnd}, {"1~", KeyHome}, {"4~", KeyEnd},
        {"7~", KeyHome}, {"8~", KeyEnd}, {"5~", KeyPageUp}, {"6~", KeyPageDown}, {"15~", KeyF5}};
    for (auto& k : keys) if (seq == k.first) return k.second;
    return KeyOther;
}

/**
 * Linux: uses write(). Described in cli.h.
 */
void Terminal::write(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const ssize_t n = ::write(STDOUT_FILENO, s.data() + i, s.size() - i);
        if (n > 0) i += size_t(n);
        else if (errno != EINTR && errno != EAGAIN) return;
    }
}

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
