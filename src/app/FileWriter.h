// Files written off the frame loop: the settings file and the kept layout. Each is written whole to a temporary file,
// flushed to the stick and renamed over the old one, then the stick is synced. A write can take long on a slow stick,
// so it runs on a thread of its own (Role::Files) and the frame loop never waits for one. The UI thread hands jobs
// over and reads what became of them. A write that failed is kept until one to the same file succeeds: flush() writes
// it again and waits, for a quit or a standby, and says what is still not written.
#pragma once

#include "base/os/Thread.h"
#include "base/threads/ThreadMap.h"

#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace app
{
class FileWriter
{
public:
    struct Result
    {
        std::string path;
        bool ok = true;
        std::string error; // why not, when not
    };

    // writeDelayMs: each write waits that long first, a fault for the checks (app/Faults.h)
    explicit FileWriter(const base::threads::ThreadMap& map, int writeDelayMs = 0);
    ~FileWriter();
    FileWriter(const FileWriter&) = delete;
    FileWriter& operator=(const FileWriter&) = delete;

    // The whole file, as given
    void replace(std::string path, std::string text);
    // Keys set in the file as it is then, its other lines kept (app/SettingsList.h setConfigLine). A file that
    // cannot be read to its end is left alone.
    void edit(std::string path, std::vector<std::pair<std::string, std::string>> keys);
    // What became of a job, in order
    bool popResult(Result& out);
    // Writes again what failed, waits until every job is done, and returns the first file still not written
    // ("path: why"), empty when all are
    std::string flush();

private:
    struct Job
    {
        std::string path;
        bool whole = true;
        std::string text;
        std::vector<std::pair<std::string, std::string>> keys;
    };
    void run();
    void push(Job job);
    static Result perform(const Job& job);
    void finish(const Job& job, Result r); // under the lock: kept as failed or cleared, then handed to the UI
    void retryFailed();                    // under the lock

    std::mutex mutex_;
    std::condition_variable wake_, done_;
    std::deque<Job> jobs_;
    std::deque<Result> results_;
    std::map<std::string, std::pair<Job, std::string>> failed_; // by path: the last write that failed and why
    std::string writing_;                                       // the file the thread writes now, empty when none
    bool stop_ = false;
    base::os::Thread thread_;
    bool threaded_ = false; // false when no thread could start: jobs are written at once
    int writeDelayMs_ = 0;
};
} // namespace app
