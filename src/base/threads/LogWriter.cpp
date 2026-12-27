#include "base/threads/LogWriter.h"

#include "base/Log.h"
#include "base/threads/Spawn.h"

#include <utility>

namespace base::threads
{
LogWriter::LogWriter(const ThreadMap& map)
{
    auto& log = Log::instance();
    log.setQueued(true);
    auto t = spawn(
        map, Role::Files,
        []
        {
            while (Log::instance().writeQueued())
            {
            }
        },
        "log");
    if (t)
        thread_ = std::move(t.value());
    else
        log.setQueued(false); // written at once, as before
}

LogWriter::~LogWriter()
{
    Log::instance().setQueued(false);
    if (thread_.joinable())
        thread_.join();
    Log::instance().sync();
}
} // namespace base::threads
