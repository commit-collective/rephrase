// The stick's files, off the frame loop: the settings file, the kept layout and the saved sessions. Each file is
// written whole to a temporary file, flushed to the stick and renamed over the old one. A session's takes are many, so
// the stick is synced once for all of them, before the file that makes them a session, and once after it. A
// write can take long on a slow stick, so it runs on a thread of its own (Role::Files) and the frame loop never waits
// for one. The same thread reads files and lists folders for the sessions. The UI thread hands jobs over and reads
// what became of them, each user by its own tag. A settings write that failed is kept until one to the same file
// succeeds: flush() writes it again and waits, for a quit or a standby, and says what is still not written.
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
// Ends the name of a file being written, until it takes the place of the one before
inline constexpr char kNewSuffix[] = ".new";

// Whose jobs they are. 0 is for the settings, the layout and flush().
enum FileTag : int
{
    kSessionsTag = 1,    // the sessions' (app/Sessions.h)
    kSessionInfoTag = 2, // the reads for their list, which wait for nothing
    kMixTag = 3,         // an arrangement's WAV (app/MixFile.h)
    kMixListTag = 4,     // the names of those there
};

class FileWriter
{
public:
    struct Result
    {
        std::string path;
        bool ok = true;
        std::string error;                // why not, when not
        int tag = 0;                      // whose job it was (FileTag)
        std::string data;                 // what a read or a listing found
        std::vector<std::uint64_t> sizes; // of a listing: the bytes of each name in `data`, 0 for a folder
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
    // A file of a session, its folder made first. Not written again when it fails: the result says so. savePart() is
    // for the takes: after a power cut one counts as whole only when a save() came after it.
    void savePart(std::string path, std::string bytes, int tag, bool newFolder = false);
    void save(std::string path, std::string bytes, int tag, bool newFolder = false);
    // A long file, a part at a time: under its name and kNewSuffix, which the results of its parts have, until close()
    // puts `head` over its first bytes and gives it its name, when it is `size` bytes long. Its folder is made with
    // the `first` part.
    void append(std::string path, std::string bytes, int tag, bool first);
    void close(std::string path, std::string head, std::size_t size, int tag);
    // The whole file, up to `maxBytes`, into the result's data
    void read(std::string path, int tag, std::size_t maxBytes);
    // The names in a folder, one a line, into the result's data. A missing folder is an empty one.
    void list(std::string path, int tag);
    // A folder and what is in it, `first` gone and the stick synced before the rest: a session without its
    // session.txt is no longer one. A link, or a folder without `first`, is left alone and the result says so.
    void removeFolder(std::string path, std::string first, int tag);
    // Files of a folder, by name. One that is not there is not a failure.
    void removeFiles(std::string folder, const std::vector<std::string>& names, int tag);
    // What became of a job with this tag, in order
    bool popResult(Result& out, int tag = 0);
    // Writes again what failed, waits until every job is done, and returns the first file still not written
    // ("path: why"), empty when all are
    std::string flush();

private:
    enum class Op
    {
        Write,  // the whole file: `text`
        Edit,   // keys set in the file as it is then
        Part,   // the whole file, its folder made first (and new, with newFolder), not kept when it fails
        Save,   // the same, with every part before it safe on the stick first
        Append, // `text` at its end, the file made new with newFolder
        Close,  // `text` over its start, then its own name
        Read,
        List,
        Remove, // the folder `path`, its file `text` first
        Clean,  // the files `text` names, one a line, from the folder `path`
    };
    struct Job
    {
        std::string path;
        Op op = Op::Write;
        std::string text;
        std::vector<std::pair<std::string, std::string>> keys;
        int tag = 0;
        std::size_t maxBytes = 0; // Close: how many it must have
        bool newFolder = false;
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
