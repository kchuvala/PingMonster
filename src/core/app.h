/**
 * @file src/core/app.h
 * @brief Everything the two user interfaces share: the settings file, monitoring, and what to display.
 */
#pragma once
#include "config.h"
#include "monitor.h"
#include "scan.h"
#include <filesystem>
#include <map>

namespace pm {

constexpr int kColumns = 6;                ///< Number of columns in the host list.
extern const char* const kColumnTitles[kColumns];   ///< Column titles of the host list.

/** @brief One row of the host list: a group heading or a host. */
struct Row {
    bool isGroup = false;                  ///< True for a group heading.
    std::string group;                     ///< Group name; empty for ungrouped hosts.
    int hostId = 0;                        ///< Host id; 0 for a group heading.
    bool collapsed = false;                ///< True if this is the heading of a folded group.
    State state = State::Waiting;          ///< State of the host.
    std::string cells[kColumns];           ///< Text of each column.
};

/** @brief One always-visible host. */
struct Tile {
    int hostId = 0;                        ///< Host id.
    State state = State::Waiting;          ///< State, which selects the color.
    std::string name;                      ///< Name of the host.
    std::string status;                    ///< Response time if online, else the name of the state.
    std::string tip;                       ///< Tooltip text; has several lines.
};

/** @brief Everything the main window shows. */
struct View {
    std::vector<Tile> tiles;               ///< Always-visible hosts.
    std::vector<Row> rows;                 ///< Other hosts, under group headings.
    std::string summary;                   ///< Text of the status bar.
    std::string shape;                     ///< Changes when rows or tiles are added, removed or moved.
};

/** @brief Position and size of the tiles, in pixels. */
struct TileLayout {
    int cols = 1;                          ///< Number of columns.
    int tileW = 0;                         ///< Tile width.
    int tileH = 0;                         ///< Tile height.
    int gap = 0;                           ///< Space around tiles.
    int height = 0;                        ///< Total height, including gaps.
    bool compact = false;                  ///< True for one-line tiles.
    double scale = 1;                      ///< Scale used, where 1 means 96 DPI and the system font size.
    void rect(int i, int& x, int& y) const;
    int hit(int px, int py, int count) const;
};
TileLayout layoutTiles(int count, int width, int maxHeight, double scale = 1, double zoom = 1);

/** @brief Parsed command line. */
struct CommandLine {
    bool valid = true;                     ///< False if the arguments make no sense.
    bool help = false;                     ///< True if help was requested.
    std::filesystem::path file;            ///< Settings file to use; empty for the default.
};
CommandLine parseCommandLine(const std::vector<std::string>& args);
extern const char* const kUsage;           ///< Command line help.

/** @brief The application without its user interface. Use from one thread only. */
class App {
public:
    Config cfg;                            ///< Current settings.
    Monitor monitor;                       ///< Pings the hosts in App::cfg.
    bool pauseAll = false;                 ///< True while all pinging is paused; not saved.
    bool keepsLog = false;                 ///< True if Config::log applies. Set before open() by programs that stay open.

    App() = default;
    App(const App&) = delete;
    App& operator=(const App&) = delete;
    /** @brief Ends the log and stops pinging. */
    ~App() { stopLog(); }

    static std::filesystem::path defaultPath(const std::filesystem::path& exeDir);

    std::vector<std::string> open(const std::filesystem::path& file);
    /**
     * @brief Gets the path of the settings file.
     *
     * @return The path given to open().
     */
    const std::filesystem::path& file() const { return file_; }

    /**
     * @brief Tests whether the settings file could be read.
     *
     * @return False if it could not, in which case it is never written either.
     */
    bool readable() const { return !readOnly_; }

    std::string openOther(const std::filesystem::path& file, std::vector<std::string>& warnings);
    std::string saveAs(const std::filesystem::path& file);
    std::string title() const;

    std::string save();
    std::string saveOnExit();
    void apply();
    std::filesystem::path logPath(const std::string& name) const;
    std::string logProblem() const;
    void stopLog();
    std::string commit(const Config& c);
    bool changedOnDisk() const;
    bool pollReload(std::vector<std::string>& warnings);

    bool knowsAddress(const std::string& ip) const;
    size_t newFirst(std::vector<FoundHost>& hosts) const;
    View view(bool skipCollapsed) const;

private:
    /** @brief Modification time and size of a file. */
    using Stamp = std::pair<std::filesystem::file_time_type, std::uintmax_t>;
    static std::string read(const std::filesystem::path& p, std::string& text);
    static bool stamp(const std::filesystem::path& p, Stamp& out);
    std::vector<std::string> load();
    std::string write();
    void logError(const std::string& text);
    std::shared_ptr<Log> log_;             ///< The log; empty if logging is off.
    std::string lastError_;                ///< Last error that was logged, so that it is not repeated.
    std::filesystem::path file_;           ///< Path of the settings file.
    bool haveStamp_ = false;               ///< True if stamp_ is valid.
    bool havePending_ = false;             ///< True if pending_ is valid.
    bool readOnly_ = false;                ///< True if the file could not be read and must not be overwritten.
    Stamp stamp_;                          ///< The file as last read or saved.
    Stamp pending_;                        ///< The changed file as seen by the last pollReload().
};

} // namespace pm
