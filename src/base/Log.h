// Logging. Normal threads format a line into a buffer in memory. While a threads::LogWriter lives, its thread writes
// that buffer to stderr and the log file, so a slow stick never holds up the thread that logs. Without one, the line
// is written at once. Real-time threads must not format here: they call realtime(), which copies a short fixed-size
// message into a lock-free queue, and the UI loop calls drainRealtime() to pass those on. Messages are plain text
// lines "<time> <level> <tag>: <text>".
#pragma once

#include "base/Compiler.h"
#include "base/rt/MpscQueue.h"

#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

namespace base
{
enum class LogLevel : std::uint8_t
{
    Debug,
    Info,
    Warn,
    Error,
};

class Log
{
public:
    static Log& instance(); // the process log (the one global of base/: logging must work before composition)

    void setLevel(LogLevel l) noexcept { level_ = l; }
    LogLevel level() const noexcept { return level_; }
    void setStderr(bool on) noexcept { stderr_ = on; }
    // Appends to `path` from now on (the previous file, if any, is closed). sync() writes what waits and makes the
    // file durable.
    bool openFile(const std::string& path);
    void closeFile() noexcept; // writes what waits first. Later lines go to stderr only.
    void sync() noexcept;

    // For threads::LogWriter: lines wait in memory from now on, or are written at once again.
    void setQueued(bool on) noexcept;
    // Waits for lines and writes them. False once lines are not queued any more and none is left.
    bool writeQueued() noexcept;

    void write(LogLevel level, const char* tag, const char* format, ...) noexcept APP_PRINTF_FORMAT(4, 5);
    void vwrite(LogLevel level, const char* tag, const char* format, va_list args) noexcept APP_PRINTF_FORMAT(4, 0);

    // Real-time safe: formats into a fixed buffer on the caller's stack (vsnprintf does not allocate for %d/%s/%f
    // conversions with glibc) and enqueues it. Dropped (and counted) when the queue is full.
    void realtime(LogLevel level, const char* tag, const char* format, ...) noexcept APP_PRINTF_FORMAT(4, 5);
    // Writes the queued real-time messages. Returns how many were written.
    int drainRealtime() noexcept;
    std::uint64_t droppedRealtime() const noexcept { return dropped_.load(std::memory_order_relaxed); }

private:
    Log() = default;
    void emit(LogLevel level, const char* tag, const char* text) noexcept;
    void writePending() noexcept;

    struct RtMessage
    {
        LogLevel level;
        char tag[15];
        char text[110];
    };

    LogLevel level_ = LogLevel::Info;
    bool stderr_ = true;
    static constexpr std::size_t kPendingBytes = 256 * 1024; // what may wait for the stick
    std::mutex fileMutex_;                                   // around the writing, taken before mutex_
    std::FILE* file_ = nullptr;
    std::string writing_;
    std::mutex mutex_; // around what waits: never held while something is written
    std::condition_variable wake_;
    std::string pending_;
    unsigned lostLines_ = 0; // lines that found the buffer full since the last write
    bool queued_ = false;
    rt::MpscQueue<RtMessage, 256> rtQueue_;
    std::atomic<std::uint64_t> dropped_{0};
};

#define APP_LOG_INFO(tag, ...) ::base::Log::instance().write(::base::LogLevel::Info, tag, __VA_ARGS__)
#define APP_LOG_WARN(tag, ...) ::base::Log::instance().write(::base::LogLevel::Warn, tag, __VA_ARGS__)
#define APP_LOG_ERROR(tag, ...) ::base::Log::instance().write(::base::LogLevel::Error, tag, __VA_ARGS__)
#define APP_LOG_DEBUG(tag, ...) ::base::Log::instance().write(::base::LogLevel::Debug, tag, __VA_ARGS__)
#define APP_RTLOG(tag, ...) ::base::Log::instance().realtime(::base::LogLevel::Info, tag, __VA_ARGS__)
} // namespace base
