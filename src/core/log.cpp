/**
 * @file src/core/log.cpp
 * @brief Implementation of the log file.
 */
#include "log.h"
#include <cctype>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace pm {

namespace {
/**
 * @brief Gets the word that marks a kind of event.
 *
 * @param[in] e Kind of event.
 * @return Word of five characters.
 */
const char* word(LogEvent e) {
    switch (e) {
    case LogEvent::Start: return "START";
    case LogEvent::Stop: return "STOP ";
    case LogEvent::State: return "STATE";
    case LogEvent::Ping: return "PING ";
    case LogEvent::Error: break;
    }
    return "ERROR";
}

/**
 * @brief Formats a line of the log.
 *
 * @param[in] l Event.
 * @return The line, without a line ending. Control characters in the text are replaced by spaces.
 */
std::string format(const LogLine& l) {
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &l.when);
#else
    localtime_r(&l.when, &t);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &t);
    std::string s = std::string(stamp) + "  " + word(l.event) + "  " + l.text;
    for (char& c : s) if ((unsigned char)c < 0x20 || c == 0x7F) c = ' ';
    return s;
}

/**
 * @brief Adds text to the end of a file with a single write, so that two programs can share the file.
 *
 * @param[in] file File; created if it does not exist.
 * @param[in] text Text to add.
 * @return True on success.
 */
bool addTo(const fs::path& file, const std::string& text) {
#ifdef _WIN32
    // Streams move to the end and then write, which can overwrite a line of the other program.
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ | FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    OVERLAPPED mark{};                     // locks a byte far behind the end, only as a signal between programs
    mark.OffsetHigh = 0x7FFFFFFF;
    LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &mark);
    DWORD n = 0;
    const bool ok = WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size();
    UnlockFileEx(h, 0, 1, 0, &mark);
    CloseHandle(h);
    return ok;
#else
    std::ofstream out(file, std::ios::binary | std::ios::app);
    out.write(text.data(), std::streamsize(text.size()));
    out.close();
    return bool(out);
#endif
}
} // namespace

/**
 * @brief Creates a log. Nothing is written before open().
 *
 * @param[in] file Path of the log file.
 * @param[in] maxBytes Largest size of a file.
 */
Log::Log(const fs::path& file, std::uintmax_t maxBytes) : file_(file), maxBytes_(maxBytes) {}

/**
 * @brief Gets the name that a full log file is renamed to.
 *
 * @param[in] file Path of the log file.
 * @param[in] n Age, where 1 is the newest.
 * @return Path such as "PingMonster.1.log".
 */
fs::path Log::oldName(const fs::path& file, int n) {
    fs::path name = file.stem();
    name += "." + std::to_string(n);
    name += file.extension();
    return file.parent_path() / name;
}

/**
 * @brief Tests whether the file can be used as a log, so that a wrong path cannot damage another file.
 *
 * @return True if the file is missing or empty, or starts with a line of this log.
 */
bool Log::ours() const {
    std::error_code ec;
    if (!fs::exists(file_, ec)) return true;
    if (!fs::is_regular_file(file_, ec)) return false;
    std::ifstream in(file_, std::ios::binary);
    char head[27] = {};
    in.read(head, 26);
    if (in.gcount() == 0) return in.eof();
    const std::string form = "0000-00-00 00:00:00  ";
    for (size_t i = 0; i < form.size(); ++i)
        if (form[i] == '0' ? !std::isdigit((unsigned char)head[i]) : head[i] != form[i]) return false;
    const std::string w(head + form.size(), 5);
    for (LogEvent e : {LogEvent::Start, LogEvent::Stop, LogEvent::State, LogEvent::Ping, LogEvent::Error}) if (w == word(e)) return true;
    return false;
}

/**
 * @brief Starts logging.
 *
 * If the path names a file that is not a PingMonster log, the log stays closed and the file is left alone.
 * After any other failure the log is open, and later writes try again.
 *
 * @param[in] about Text of the first line.
 * @return An empty string on success, otherwise a message to show the user.
 */
std::string Log::open(const std::string& about) {
    std::lock_guard<std::mutex> l(m_);
    std::error_code ec;
    if (!file_.parent_path().empty()) fs::create_directories(file_.parent_path(), ec);
    if (!ours()) {
        problem_ = file_.u8string() + " is not a PingMonster log, so nothing is logged to it. Choose another log file.";
        return problem_;
    }
    open_ = true;
    append({{LogEvent::Start, about}});
    return problem_;
}

/**
 * @brief Writes events. Does nothing if the log is not open.
 *
 * @param[in] lines Events, oldest first.
 */
void Log::write(const std::vector<LogLine>& lines) {
    std::lock_guard<std::mutex> l(m_);
    if (open_ && !lines.empty()) append(lines);
}

/**
 * @brief Writes a last line and ends logging. Later writes do nothing.
 *
 * @param[in] why Text of the last line.
 */
void Log::close(const std::string& why) {
    std::lock_guard<std::mutex> l(m_);
    if (open_) append({{LogEvent::Stop, why}});
    open_ = false;
}

/**
 * @brief Gets what is wrong with the log.
 *
 * @return Message for the user, or an empty string if the last write worked.
 */
std::string Log::problem() const {
    std::lock_guard<std::mutex> l(m_);
    return problem_;
}

/**
 * @brief Starts a new file if the current one would become too large. The oldest file is deleted.
 *
 * If the file cannot be renamed, it keeps growing rather than losing events.
 *
 * @param[in] more Number of bytes about to be written.
 */
void Log::rotate(std::uintmax_t more) {
    std::error_code ec;
    const auto size = fs::file_size(file_, ec);
    if (ec || size == 0 || size + more <= maxBytes_) return;
    fs::remove(oldName(file_, kOldLogs), ec);
    for (int n = kOldLogs - 1; n >= 1; --n) fs::rename(oldName(file_, n), oldName(file_, n + 1), ec);
    fs::rename(file_, oldName(file_, 1), ec);
}

/**
 * @brief Appends events to the file with a single write. The caller holds the mutex.
 *
 * @param[in] lines Events.
 */
void Log::append(const std::vector<LogLine>& lines) {
    std::string all;
    for (auto& l : lines) {
        all += format(l);
#ifdef _WIN32
        all += "\r\n";
#else
        all += "\n";
#endif
    }
    rotate(all.size());
    problem_ = addTo(file_, all) ? """" : "Cannot write the log file " + file_.u8string() + ". Check that the folder is writable and the disk is not full.";
}

} // namespace pm
