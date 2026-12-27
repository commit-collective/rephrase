// While one lives, the log is written by a thread of its own (base/Log.h). At its end every line that waits is written.
#pragma once

#include "base/os/Thread.h"
#include "base/threads/ThreadMap.h"

namespace base::threads
{
class LogWriter
{
public:
    explicit LogWriter(const ThreadMap& map);
    ~LogWriter();
    LogWriter(const LogWriter&) = delete;
    LogWriter& operator=(const LogWriter&) = delete;

private:
    os::Thread thread_;
};
} // namespace base::threads
