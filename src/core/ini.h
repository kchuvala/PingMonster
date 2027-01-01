/**
 * @file src/core/ini.h
 * @brief Small INI reader and writer that keeps comments, unknown keys and ordering.
 */
#pragma once
#include <string>
#include <vector>

namespace pm {

std::string trim(const std::string& s);
std::string lower(std::string s);
bool iequals(const std::string& a, const std::string& b);

/** @brief One line of a section. */
struct IniEntry {
    bool isKey = false;                    ///< True for key = value, false for any other line.
    std::string raw;                       ///< Text of a comment, blank or unrecognized line.
    std::string key;                       ///< Key name, if isKey.
    std::string value;                     ///< Value, if isKey.
};

/** @brief A section and its lines. */
struct IniSection {
    std::string name;                      ///< Name without brackets; empty for text before the first section.
    std::vector<std::string> pre;          ///< Comment lines directly above the section header.
    std::vector<IniEntry> entries;         ///< Lines in file order.

    const std::string* find(const std::string& key) const;
    void set(const std::string& key, const std::string& value);
};

/** @brief A complete INI file. */
struct IniDoc {
    std::vector<IniSection> sections;      ///< Sections in file order.
    static IniDoc parse(const std::string& textIn);
    std::string str(const char* eol = "\n") const;
};

} // namespace pm
