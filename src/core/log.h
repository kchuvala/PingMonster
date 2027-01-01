/**
 * @file src/core/log.h
 * @brief Text log of state changes, pings and errors.
 */
#pragma once
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace pm {

constexpr std::uintmax_t kMaxLogBytes = 1000000;   ///< A new log file is started before one grows beyond this size.
constexpr int kOldLogs = 5;                ///< Number of full log files that are kept.

/** @brief Kind of a log line. */
enum class LogEvent {
    Start,                                 ///< Logging started.
    Stop,                                  ///< Logging ended.
    State,                                 ///< A host changed state.
    Ping,                                  ///< Result of a single ping.
    Error                                  ///< Something went wrong.
};

/** @brief One event to be logged. */
struct LogLine {
    LogEvent event = LogEvent::State;      ///< Kind of event.
    std::string text;                      ///< Description.
    std::time_t when = std::time(nullptr); ///< Time of the event.
};

/**
 * @brief A log file. All functions may be called from any thread.
 *
 * The file is opened for each write, so it can be moved or deleted at any time and two programs can share it.
 */
class Log {
public:
    explicit Log(const std::filesystem::path& file, std::uintmax_t maxBytes = kMaxLogBytes);

    std::string open(const std::string& about);
    void write(const std::vector<LogLine>& lines);
    void close(const std::string& why);
    std::string problem() const;

    /**
     * @brief Gets the path of the log file.
     *
     * @return The path given to the constructor.
     */
    const std::filesystem::path& file() const { return file_; }

    static std::filesystem::path oldName(const std::filesystem::path& file, int n);

private:
    bool ours() const;
    void rotate(std::uintmax_t more);
    void append(const std::vector<LogLine>& lines);

    const std::filesystem::path file_;     ///< Path of the log file.
    const std::uintmax_t maxBytes_;        ///< Largest size of a file.
    mutable std::mutex m_;                 ///< Guards the other members and the file.
    bool open_ = false;                    ///< True between open() and close().
    std::string problem_;                  ///< Why the last write failed; empty if it worked.
};

} // namespace pm
