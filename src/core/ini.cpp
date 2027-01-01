/**
 * @file src/core/ini.cpp
 * @brief Implementation of the INI reader and writer.
 */
#include "ini.h"
#include <sstream>

namespace pm {

/**
 * @brief Removes white space from both ends of a string.
 *
 * @param[in] s Text to trim.
 * @return The trimmed copy; empty if @p s is only white space.
 */
std::string trim(const std::string& s) {
    const char* ws = " \t\r\n\v\f";
    size_t a = s.find_first_not_of(ws);
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(ws) - a + 1);
}

/**
 * @brief Converts ASCII letters to lower case.
 *
 * Other bytes, including UTF-8 sequences, are unchanged.
 *
 * @param[in] s Text to convert.
 * @return The converted copy.
 */
std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

/**
 * @brief Compares two strings, ignoring the case of ASCII letters.
 *
 * @param[in] a First string.
 * @param[in] b Second string.
 * @return True if they are equal.
 */
bool iequals(const std::string& a, const std::string& b) { return lower(a) == lower(b); }

/**
 * @brief Looks up a key, ignoring case.
 *
 * @param[in] key Key name.
 * @return Pointer to the value, or nullptr if the key is absent. Valid until the section is
 *     modified.
 */
const std::string* IniSection::find(const std::string& key) const {
    for (auto& e : entries) if (e.isKey && iequals(e.key, key)) return &e.value;
    return nullptr;
}

/**
 * @brief Sets a key, updating it in place or adding it after the last existing key.
 *
 * Line breaks in the value become spaces so that it always fits on one line.
 *
 * @param[in] key Key name; matched ignoring case.
 * @param[in] value New value.
 */
void IniSection::set(const std::string& key, const std::string& value) {
    std::string v = value;
    for (char& c : v) if (c == '\n' || c == '\r') c = ' ';
    v = trim(v);
    size_t insertAt = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (!entries[i].isKey) continue;
        if (iequals(entries[i].key, key)) { entries[i].value = v; return; }
        insertAt = i + 1;
    }
    IniEntry e;
    e.isKey = true; e.key = key; e.value = v;
    entries.insert(entries.begin() + insertAt, e);
}

/**
 * @brief Parses INI text.
 *
 * Accepts LF or CRLF line ends and an optional UTF-8 byte order mark. Lines that are neither a
 * section header nor key = value are kept as raw text. A comment block directly above a header is
 * attached to that section.
 *
 * @param[in] textIn Complete file contents.
 * @return The parsed document.
 */
IniDoc IniDoc::parse(const std::string& textIn) {
    std::string text = textIn;
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    IniDoc doc;
    doc.sections.emplace_back();
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.size() >= 2 && t.front() == '[' && t.back() == ']') {
            IniSection next;
            next.name = trim(t.substr(1, t.size() - 2));
            // A comment block touching the header belongs to the new section.
            auto& prev = doc.sections.back().entries;
            while (!prev.empty() && !prev.back().isKey && !prev.back().raw.empty()) {
                next.pre.insert(next.pre.begin(), prev.back().raw);
                prev.pop_back();
            }
            while (!prev.empty() && !prev.back().isKey && prev.back().raw.empty()) prev.pop_back();
            doc.sections.push_back(next);
            continue;
        }
        IniEntry e;
        size_t eq = t.find('=');
        if (t.empty() || t[0] == ';' || t[0] == '#' || eq == std::string::npos || eq == 0) {
            e.raw = t;
        } else {
            e.isKey = true;
            e.key = trim(t.substr(0, eq));
            e.value = trim(t.substr(eq + 1));
        }
        doc.sections.back().entries.push_back(e);
    }
    auto& last = doc.sections.back().entries;
    while (!last.empty() && !last.back().isKey && last.back().raw.empty()) last.pop_back();
    return doc;
}

/**
 * @brief Writes the document as INI text, with one blank line between sections.
 *
 * @param[in] eol Line ending to use.
 * @return The complete file contents.
 */
std::string IniDoc::str(const char* eol) const {
    std::string out;
    for (auto& s : sections) {
        if (s.name.empty() && s.entries.empty()) continue;
        if (!out.empty()) out += eol;
        for (auto& c : s.pre) out += c + eol;
        if (!s.name.empty()) out += "[" + s.name + "]" + eol;
        for (auto& e : s.entries)
            out += (e.isKey ? e.key + " = " + e.value : e.raw) + eol;
    }
    return out;
}

} // namespace pm
