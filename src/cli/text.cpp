/**
 * @file src/cli/text.cpp
 * @brief Text width, colors and JSON for the console program.
 */
#include "cli.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace pm {

const char* const kReset = "\x1b[0m";

namespace {

/**
 * @brief Reads one character of UTF-8 text.
 *
 * @param[in] s Text.
 * @param[in,out] i Position; moved past the character.
 * @return Code point, or U+FFFD for bytes that are not valid.
 */
uint32_t nextChar(const std::string& s, size_t& i) {
    const unsigned char c = (unsigned char)s[i++];
    if (c < 0x80) return c;
    const int more = c >= 0xF0 && c < 0xF5 ? 3 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : 0;
    if (!more) return 0xFFFD;
    uint32_t v = c & (0x3F >> more);
    const size_t start = i;
    for (int k = 0; k < more; ++k) {
        if (i >= s.size() || ((unsigned char)s[i] & 0xC0) != 0x80) { i = start; return 0xFFFD; }
        v = v << 6 | ((unsigned char)s[i++] & 0x3F);
    }
    static const uint32_t smallest[] = {0, 0x80, 0x800, 0x10000};
    if (v < smallest[more] || v > 0x10FFFF || (v >= 0xD800 && v < 0xE000)) return 0xFFFD;
    return v;
}

/**
 * @brief Gets the number of columns a character takes.
 *
 * @param[in] c Code point.
 * @return 0 for marks that combine with the character before, 2 for wide characters, otherwise 1.
 */
int charWidth(uint32_t c) {
    if ((c >= 0x300 && c < 0x370) || (c >= 0x483 && c < 0x48A) || (c >= 0x591 && c < 0x5BE) || (c >= 0x64B && c < 0x660) ||
        (c >= 0x1AB0 && c < 0x1B00) || (c >= 0x1DC0 && c < 0x1E00) || c == 0x200D || (c >= 0x20D0 && c < 0x2100) ||
        (c >= 0xFE00 && c < 0xFE10) || (c >= 0xFE20 && c < 0xFE30) || (c >= 0xE0100 && c < 0xE01F0)) return 0;
    if ((c >= 0x1100 && c < 0x1160) || (c >= 0x2E80 && c < 0x303F) || (c >= 0x3041 && c < 0xA4D0) || (c >= 0xA960 && c < 0xA980) ||
        (c >= 0xAC00 && c < 0xD7A4) || (c >= 0xF900 && c < 0xFB00) || (c >= 0xFE30 && c < 0xFE70) || (c >= 0xFF01 && c < 0xFF61) ||
        (c >= 0xFFE0 && c < 0xFFE7) || (c >= 0x1F300 && c < 0x1F650) || (c >= 0x1F680 && c < 0x1F700) ||
        (c >= 0x1F900 && c < 0x1FB00) || (c >= 0x20000 && c < 0x3FFFE)) return 2;
    return 1;
}

/**
 * @brief Tests for characters that could control the terminal or reorder text.
 *
 * @param[in] c Code point.
 * @return True if the character must not be printed.
 */
bool unsafe(uint32_t c) {
    return c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0x200B || c == 0x200E || c == 0x200F || (c >= 0x2028 && c <= 0x202E) ||
           (c >= 0x2060 && c < 0x2070) || c == 0xFEFF;
}

} // namespace

/**
 * @brief Gets the number of terminal columns that text takes.
 *
 * @param[in] s Text from clean().
 * @return Number of columns.
 */
int textWidth(const std::string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) w += charWidth(nextChar(s, i));
    return w;
}

/**
 * @brief Makes text safe to print.
 *
 * Names can come from other devices through DNS, so characters that could control the terminal are
 * replaced by "?". Invalid UTF-8 is replaced too.
 *
 * @param[in] s Text.
 * @param[in] unicode False to replace everything outside ASCII.
 * @return Safe text.
 */
std::string clean(const std::string& s, bool unicode) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const size_t start = i;
        const uint32_t c = nextChar(s, i);
        if (unsafe(c) || c == 0xFFFD || (!unicode && c > 0x7E)) out += '?';
        else out.append(s, start, i - start);
    }
    return out;
}

/**
 * @brief Makes text exactly fill a number of columns, shortening or padding it as needed.
 *
 * @param[in] s Text; it is made safe to print.
 * @param[in] width Number of columns.
 * @param[in] style Tells whether the ellipsis can be a single character.
 * @param[in] right True to align to the right.
 * @return Text that is @p width columns wide.
 */
std::string fit(const std::string& s, int width, const Style& style, bool right) {
    if (width <= 0) return "";
    std::string t = clean(s, style.unicode);
    int w = textWidth(t);
    if (w > width) {
        const std::string dots = style.unicode ? "\xE2\x80\xA6" : width >= 6 ? "..." : ".";
        const int room = width - textWidth(dots);
        size_t end = 0;
        w = 0;
        for (size_t i = 0; i < t.size();) {
            const int c = charWidth(nextChar(t, i));
            if (w + c > room) break;
            w += c;
            end = i;
        }
        t = t.substr(0, end) + dots;
        w += textWidth(dots);
    }
    const std::string pad(size_t(std::max(0, width - w)), ' ');
    return right ? pad + t : t + pad;
}

/**
 * @brief Gets the escape sequence for a background color with readable text on it.
 *
 * @param[in] c Background color.
 * @param[in] mode Colors that the terminal can show; the nearest one is used.
 * @return Escape sequence; empty for ColorMode::None.
 */
std::string paint(Color c, ColorMode mode) {
    const bool dark = textOn(c) == Color{0, 0, 0};             // dark text
    char b[64] = "";
    const auto away = [&](int r, int g, int bl) { return (c.r - r) * (c.r - r) + (c.g - g) * (c.g - g) + (c.b - bl) * (c.b - bl); };
    if (mode == ColorMode::True) {
        std::snprintf(b, sizeof b, "\x1b[%d;48;2;%d;%d;%dm", dark ? 30 : 97, c.r, c.g, c.b);
    } else if (mode == ColorMode::Palette) {
        static const int level[6] = {0, 95, 135, 175, 215, 255};
        const auto near = [](int v) { return v < 48 ? 0 : v < 115 ? 1 : (v - 35) / 40; };
        const int r = near(c.r), g = near(c.g), bl = near(c.b);
        const int gray = std::min(23, std::max(0, ((c.r + c.g + c.b) / 3 - 3) / 10)), shade = 8 + 10 * gray;
        const bool useGray = away(shade, shade, shade) < away(level[r], level[g], level[bl]);
        std::snprintf(b, sizeof b, "\x1b[38;5;%d;48;5;%dm", dark ? 16 : 231, useGray ? 232 + gray : 16 + 36 * r + 6 * g + bl);
    } else if (mode == ColorMode::Basic) {
        static const int rgb[16][3] = {{0, 0, 0}, {170, 0, 0}, {0, 170, 0}, {170, 85, 0}, {0, 0, 170}, {170, 0, 170}, {0, 170, 170}, {170, 170, 170},
                                       {85, 85, 85}, {255, 85, 85}, {85, 255, 85}, {255, 255, 85}, {85, 85, 255}, {255, 85, 255}, {85, 255, 255}, {255, 255, 255}};
        int best = 0;
        for (int i = 1; i < 16; ++i)
            if (away(rgb[i][0], rgb[i][1], rgb[i][2]) < away(rgb[best][0], rgb[best][1], rgb[best][2])) best = i;
        const Color shown{(unsigned char)rgb[best][0], (unsigned char)rgb[best][1], (unsigned char)rgb[best][2]};
        std::snprintf(b, sizeof b, "\x1b[%d;%dm", textOn(shown) == Color{0, 0, 0} ? 30 : 97, best < 8 ? 40 + best : 92 + best);
    }
    return b;
}

/**
 * @brief Formats text as a JSON string.
 *
 * @param[in] s Text; bytes that are not valid UTF-8 are replaced.
 * @return The string with its quotation marks.
 */
std::string jsonText(const std::string& s) {
    std::string out = "\"";
    for (size_t i = 0; i < s.size();) {
        const size_t start = i;
        const uint32_t c = nextChar(s, i);
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 0x20 || (c >= 0x7F && c < 0xA0)) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", unsigned(c)); out += b; }
        else if (c == 0xFFFD) out += "\\ufffd";
        else out.append(s, start, i - start);
    }
    return out + "\"";
}

} // namespace pm
