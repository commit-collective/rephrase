// The log's own thread (base/threads/LogWriter.h): a file that takes nothing holds up no thread that logs, and no
// line is lost or out of order
#include "base/Log.h"
#include "base/os/Fpu.h"
#include "base/threads/LogWriter.h"

#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

// The unit's FPU switch (base/os/posix/Fpu.cpp is ARM's): nothing to switch for a log thread on the host
void base::os::setDenormalsFlushToZero(bool) noexcept {}

int main()
{
    int failures = 0;
    const auto check = [&failures](bool ok, const char* what)
    {
        if (! ok)
        {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };
    constexpr int kLines = 1500; // about 150 KB: more than a pipe takes
    const std::string path = "/tmp/rephrase-log-test-" + std::to_string(::getpid());
    (void)::mkfifo(path.c_str(), 0600);
    const int reader = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
    check(reader >= 0, "the pipe opens");
    auto& log = base::Log::instance();
    log.setStderr(false);
    check(log.openFile(path), "the log opens");

    std::string text;
    std::thread drain;
    {
        const base::threads::LogWriter writer(base::threads::ThreadMap{});
        const std::string filler(80, 'x');
        const auto from = std::chrono::steady_clock::now();
        for (int i = 0; i < kLines; ++i)
            APP_LOG_INFO("test", "line %d %s", i, filler.c_str());
        const auto took = std::chrono::steady_clock::now() - from;
        check(took < std::chrono::milliseconds(500), "logging does not wait for the file");
        drain = std::thread(
            [&]
            {
                char buffer[4096];
                while (text.find("line " + std::to_string(kLines - 1) + " ") == std::string::npos ||
                       text.back() != '\n')
                {
                    const auto n = ::read(reader, buffer, sizeof buffer);
                    if (n > 0)
                        text.append(buffer, static_cast<std::size_t>(n));
                    else
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            });
    } // the writer ends with every line written
    drain.join();
    std::size_t at = 0;
    bool ordered = true;
    for (int i = 0; i < kLines && ordered; ++i)
    {
        const auto next = text.find("line " + std::to_string(i) + " ", at);
        ordered = next != std::string::npos;
        at = next;
    }
    check(ordered, "every line is there, in order");
    ::close(reader);
    (void)::unlink(path.c_str());
    std::printf("log: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures == 0 ? 0 : 1;
}
