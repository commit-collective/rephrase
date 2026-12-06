// Files written off the frame loop, and what became of them (app/FileWriter.h)
#include "app/FileWriter.h"
#include "base/os/Fpu.h"

#include <cstdio>
#include <string>
#include <sys/stat.h>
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
    (void) ::unlink(path.c_str());
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.replace(path, "# kept\na=1\n");
    w.edit(path, {{"a", "2"}, {"b", "3"}});
    CHECK(w.flush().empty());
    CHECK(read(path) == "# kept\na=2\nb=3\n");
    app::FileWriter::Result r;
    CHECK(w.popResult(r) && r.ok && w.popResult(r) && r.ok && ! w.popResult(r));
    (void) ::unlink(path.c_str());
}

// A write that cannot be made says so, and keeps saying so after the UI has read it: a later quit or standby writes
// it again and hears of it until it is written
void failure()
{
    const std::string folder = "build/host-tests/later-folder", path = folder + "/x.conf";
    (void) ::unlink(path.c_str());
    (void) ::rmdir(folder.c_str());
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    w.replace(path, "a=1\n");
    CHECK(! w.flush().empty());
    app::FileWriter::Result r;
    while (w.popResult(r)) // the frame loop takes the result
        CHECK(! r.ok && ! r.error.empty());
    CHECK(w.flush().find(path) == 0); // still not written
    CHECK(::mkdir(folder.c_str(), 0755) == 0);
    CHECK(w.flush().empty());          // written on the retry
    CHECK(read(path) == "a=1\n");
    CHECK(w.flush().empty());
    (void) ::unlink(path.c_str());
    (void) ::rmdir(folder.c_str());
}
} // namespace

int main()
{
    writes();
    failure();
    if (failures == 0)
        std::printf("file writer: all passed\n");
    return failures == 0 ? 0 : 1;
}
