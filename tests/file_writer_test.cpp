// Files written off the frame loop, and what became of them (app/FileWriter.h), and the faults file that slows
// them down (app/Faults.h)
#include "app/Faults.h"
#include "app/FileWriter.h"
#include "base/os/Fpu.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

// The unit's FPU switch (base/os/posix/Fpu.cpp is ARM's): nothing to switch for a file thread on the host
void base::os::setDenormalsFlushToZero(bool) noexcept {}

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

std::string read(const std::string& path)
{
    std::string out;
    if (std::FILE* f = std::fopen(path.c_str(), "rb"))
    {
        char chunk[256];
        for (std::size_t n; (n = std::fread(chunk, 1, sizeof chunk, f)) > 0;)
            out.append(chunk, n);
        std::fclose(f);
    }
    return out;
}

void writes()
{
    const std::string path = "build/host-tests/file_writer.conf";
    (void)::unlink(path.c_str());
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.replace(path, "# kept\na=1\n");
    w.edit(path, {{"a", "2"}, {"b", "3"}});
    CHECK(w.flush().empty());
    CHECK(read(path) == "# kept\na=2\nb=3\n");
    app::FileWriter::Result r;
    CHECK(w.popResult(r) && r.ok && w.popResult(r) && r.ok && ! w.popResult(r));
    (void)::unlink(path.c_str());
}

// A new session's folder is made for it: one already there is never written into
void newFolder()
{
    const std::string folder = "build/host-tests/file_writer_new";
    const std::string path = folder + "/take01.wav";
    (void)::unlink(path.c_str());
    (void)::rmdir(folder.c_str());
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.save(path, "one", 1, true);
    w.save(path, "two", 1, true);
    CHECK(w.flush().empty());
    app::FileWriter::Result r;
    CHECK(w.popResult(r, 1) && r.ok && w.popResult(r, 1) && ! r.ok);
    CHECK(read(path) == "one");
    (void)::unlink(path.c_str());
    (void)::rmdir(folder.c_str());
}

// Only a folder with its marker file is removed: one the app did not make is left with what is in it
void removeFolder()
{
    const std::string folder = "build/host-tests/file_writer_remove";
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.save(folder + "/take01.wav", "one", 1);
    CHECK(w.flush().empty());
    w.removeFolder(folder, "session.txt", 1);
    CHECK(w.flush().empty());
    app::FileWriter::Result r;
    CHECK(w.popResult(r, 1) && r.ok && w.popResult(r, 1) && ! r.ok);
    CHECK(read(folder + "/take01.wav") == "one");
    w.save(folder + "/session.txt", "pads", 1);
    w.removeFolder(folder, "session.txt", 1);
    CHECK(w.flush().empty());
    CHECK(w.popResult(r, 1) && r.ok && w.popResult(r, 1) && r.ok);
    CHECK(read(folder + "/take01.wav").empty() && ::rmdir(folder.c_str()) != 0);
}

// A write that cannot be made says so, and keeps saying so after the UI has read it: a later quit or standby writes
// it again and hears of it until it is written
void failure()
{
    const std::string folder = "build/host-tests/later-folder", path = folder + "/x.conf";
    (void)::unlink(path.c_str());
    (void)::rmdir(folder.c_str());
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.replace(path, "a=1\n");
    CHECK(! w.flush().empty());
    app::FileWriter::Result r;
    while (w.popResult(r)) // the frame loop takes the result
        CHECK(! r.ok && ! r.error.empty());
    CHECK(w.flush().find(path) == 0); // still not written
    CHECK(::mkdir(folder.c_str(), 0755) == 0);
    CHECK(w.flush().empty()); // written on the retry
    CHECK(read(path) == "a=1\n");
    CHECK(w.flush().empty());
    (void)::unlink(path.c_str());
    (void)::rmdir(folder.c_str());
}
// A folder of its own under /tmp: a FIFO cannot be made on every disk (not on a Windows one under WSL)
std::string tempFolder()
{
    char name[] = "/tmp/file-writer-XXXXXX";
    return ::mkdtemp(name) != nullptr ? name : "build/host-tests";
}

// Holds a write in flight: the file is a FIFO, so an edit of it waits in its read until the test gives it the text
struct Held
{
    std::string path;
    int fd = -1;
    explicit Held(std::string p) : path(std::move(p))
    {
        (void)::unlink(path.c_str());
        CHECK(::mkfifo(path.c_str(), 0644) == 0);
    }
    void waitRead() { fd = ::open(path.c_str(), O_WRONLY); } // returns once the writer reads it
    void release(const std::string& text)
    {
        CHECK(::write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size()));
        ::close(fd);
    }
};

// Calls flush on a thread of its own, long enough before the held write ends that it has queued its retries
struct Flushing
{
    std::string result;
    std::thread thread;
    explicit Flushing(app::FileWriter& w) : thread([this, &w] { result = w.flush(); })
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    std::string join()
    {
        thread.join();
        return result;
    }
};

// A save that failed is not written again over a newer one of the same file that was being written as the stick
// came back, however often it failed
void staleRetry()
{
    const std::string temp = tempFolder(), folder = temp + "/later", path = folder + "/x.conf";
    (void)::unlink(path.c_str());
    (void)::rmdir(folder.c_str());
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.replace(path, "a=1\n");
    CHECK(! w.flush().empty());
    w.replace(path, "a=2\n");
    CHECK(! w.flush().empty());
    CHECK(::mkdir(folder.c_str(), 0755) == 0);
    Held held(path);
    w.edit(path, {{"b", "3"}});
    held.waitRead();
    Flushing flushing(w);
    held.release("a=4\n");
    CHECK(flushing.join().empty());
    CHECK(read(path) == "a=4\nb=3\n");
    CHECK(w.flush().empty());
    CHECK(read(path) == "a=4\nb=3\n");
    (void)::unlink(path.c_str());
    (void)::rmdir(folder.c_str());
    (void)::rmdir(temp.c_str());
}

// A failed file is written again while another file is in flight
void independentFiles()
{
    const std::string temp = tempFolder(), folder = temp + "/later", failing = folder + "/x.conf",
                      held = temp + "/held.conf";
    (void)::unlink(failing.c_str());
    (void)::rmdir(folder.c_str());
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.replace(failing, "x=1\n");
    CHECK(! w.flush().empty());
    CHECK(::mkdir(folder.c_str(), 0755) == 0);
    Held fifo(held);
    w.edit(held, {{"y", "2"}});
    fifo.waitRead();
    Flushing flushing(w);
    fifo.release("y=1\n");
    CHECK(flushing.join().empty());
    CHECK(read(failing) == "x=1\n");
    CHECK(read(held) == "y=2\n");
    (void)::unlink(failing.c_str());
    (void)::unlink(held.c_str());
    (void)::rmdir(folder.c_str());
    (void)::rmdir(temp.c_str());
}

// A write waits the fault's delay on the file thread: the UI thread hands the job over at once
void slowWrite()
{
    const std::string path = "build/host-tests/file_writer_slow.conf";
    (void)::unlink(path.c_str());
    base::threads::ThreadMap map;
    app::FileWriter w(map, 150);
    const auto t0 = std::chrono::steady_clock::now();
    w.replace(path, "a=1\n");
    CHECK(read(path).empty()); // handed over: the thread still waits
    CHECK(w.flush().empty());
    CHECK(std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(150));
    CHECK(read(path) == "a=1\n");
    (void)::unlink(path.c_str());
}

// A folder that is not there has no names, and one that cannot be looked into is a failure
void lists()
{
    const std::string loop = "build/host-tests/file_writer_loop";
    (void)::unlink(loop.c_str());
    CHECK(::symlink("file_writer_loop", loop.c_str()) == 0);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.list(loop + "/0001", 1);
    w.list("build/host-tests/file_writer_nowhere", 1);
    (void)w.flush();
    app::FileWriter::Result r;
    CHECK(w.popResult(r, 1) && ! r.ok && ! r.error.empty());
    CHECK(w.popResult(r, 1) && r.ok && r.data.empty());
    (void)::unlink(loop.c_str());
}

void faultsFile()
{
    const app::Faults none = app::parseFaults("");
    CHECK(! none.any() && none.uiStallEveryMs == 5000);
    const app::Faults f = app::parseFaults("# slow stick\nWRITE_DELAY_MS = 800\nui_stall_ms=300 # a long frame\n"
                                           "ui_stall_every_ms=2000\nother=1\n");
    CHECK(f.any() && f.writeDelayMs == 800 && f.uiStallMs == 300 && f.uiStallEveryMs == 2000);
    const app::Faults bad =
        app::parseFaults("write_delay_ms=-5\nui_stall_ms=2x\nui_stall_every_ms=0\nui_stall_ms=99999");
    CHECK(! bad.any() && bad.uiStallEveryMs == 5000);
}
} // namespace

int main()
{
    writes();
    newFolder();
    removeFolder();
    failure();
    staleRetry();
    independentFiles();
    slowWrite();
    lists();
    faultsFile();
    if (failures == 0)
        std::printf("file writer: all passed\n");
    return failures == 0 ? 0 : 1;
}
