#include "base/Log.h"

#include "base/os/File.h"
#include "base/os/Time.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <utility>

namespace base
{
namespace
{
const char* levelName(LogLevel l) noexcept
{
    switch (l)
    {
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Info:
        return "INFO";
    case LogLevel::Warn:
        return "WARN";
    case LogLevel::Error:
        return "ERROR";
    }
    return "?";
}
} // namespace

Log& Log::instance()
{
    static Log log;
    return log;
}

bool Log::openFile(const std::string& path)
{
    std::FILE* f = std::fopen(path.c_str(), "a");
    std::lock_guard lock(fileMutex_);
    if (file_ != nullptr)
        std::fclose(file_);
    file_ = f;
    return f != nullptr;
}

void Log::closeFile() noexcept
{
    writePending();
    std::lock_guard lock(fileMutex_);
    if (file_ != nullptr)
        std::fclose(file_);
    file_ = nullptr;
}

void Log::sync() noexcept
{
    writePending();
    std::lock_guard lock(fileMutex_);
    if (file_ != nullptr)
        os::syncStdioFile(file_);
}

void Log::setQueued(bool on) noexcept
{
    {
        std::lock_guard lock(mutex_);
        queued_ = on;
    }
    wake_.notify_all();
}

bool Log::writeQueued() noexcept
{
    {
        std::unique_lock lock(mutex_);
        wake_.wait(lock, [this] { return ! pending_.empty() || ! queued_; });
        if (pending_.empty())
            return false;
    }
    writePending();
    return true;
}

void Log::write(LogLevel level, const char* tag, const char* format, ...) noexcept
{
    va_list args;
    va_start(args, format);
    vwrite(level, tag, format, args);
    va_end(args);
}

void Log::vwrite(LogLevel level, const char* tag, const char* format, va_list args) noexcept
{
    if (level < level_)
        return;
    char text[1024];
    std::vsnprintf(text, sizeof text, format, args);
    emit(level, tag, text);
}

void Log::emit(LogLevel level, const char* tag, const char* text) noexcept
{
    const std::int64_t ms = os::monotonicNs() / 1'000'000;
    char line[1200];
    const int n = std::snprintf(line, sizeof line, "%lld.%03lld %s %s: %s\n", static_cast<long long>(ms / 1000),
                                static_cast<long long>(ms % 1000), levelName(level), tag, text);
    if (n <= 0)
        return;
    const auto length = std::min(static_cast<std::size_t>(n), sizeof line - 1);
    bool queued = false;
    {
        std::lock_guard lock(mutex_);
        queued = queued_;
        if (pending_.size() + length > kPendingBytes)
            ++lostLines_;
        else
            try
            {
                pending_.append(line, length);
            }
            catch (const std::bad_alloc&)
            {
                ++lostLines_;
            }
    }
    if (queued)
        wake_.notify_one();
    else
        writePending();
}

void Log::writePending() noexcept
{
    std::lock_guard lock(fileMutex_);
    unsigned lost = 0;
    writing_.clear();
    {
        std::lock_guard pendingLock(mutex_);
        writing_.swap(pending_);
        lost = std::exchange(lostLines_, 0u);
    }
    std::FILE* const outs[] = {stderr_ ? stderr : nullptr, file_};
    for (std::FILE* out : outs)
    {
        if (out == nullptr)
            continue;
        std::fwrite(writing_.data(), 1, writing_.size(), out);
        if (lost > 0)
            std::fprintf(out, "%u log lines lost: the log could not be written in time\n", lost);
        std::fflush(out);
    }
}

void Log::realtime(LogLevel level, const char* tag, const char* format, ...) noexcept
{
    if (level < level_)
        return;
    RtMessage m{};
    m.level = level;
    std::strncpy(m.tag, tag, sizeof m.tag - 1);
    va_list args;
    va_start(args, format);
    std::vsnprintf(m.text, sizeof m.text, format, args);
    va_end(args);
    if (! rtQueue_.push(m))
        dropped_.fetch_add(1, std::memory_order_relaxed);
}

int Log::drainRealtime() noexcept
{
    int n = 0;
    RtMessage m;
    while (rtQueue_.pop(m))
    {
        emit(m.level, m.tag, m.text);
        ++n;
    }
    return n;
}
} // namespace base
