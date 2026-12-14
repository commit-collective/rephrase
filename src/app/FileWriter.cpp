#include "app/FileWriter.h"

#include "app/SettingsList.h"
#include "base/os/File.h"
#include "base/threads/Spawn.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <thread>

namespace app
{
namespace
{
// The whole file, an empty text when there is none yet, or false when it could not be read to its end: a file read
// in part is never the base of a rewrite, which would lose its other lines.
bool readAll(const std::string& path, std::string& out)
{
    out.clear();
    std::error_code ec;
    if (! std::filesystem::exists(path, ec))
        return ! ec;
    const auto bytes = base::os::readFile(path);
    if (! bytes)
        return false;
    out.assign(reinterpret_cast<const char*>(bytes.value().data()), bytes.value().size());
    return true;
}

// Through a temporary file, flushed to the stick, then renamed over the old one
FileWriter::Result writeWhole(const std::string& path, const std::string& text)
{
    FileWriter::Result r{path, true, {}};
    const std::string temp = path + ".new";
    std::FILE* f = std::fopen(temp.c_str(), "wb");
    bool ok = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f != nullptr)
    {
        ok = base::os::syncStdioFileFully(f) && ok;
        ok = std::fclose(f) == 0 && ok;
    }
    if (ok && std::rename(temp.c_str(), path.c_str()) == 0)
    {
        base::os::syncAllFileSystems();
        return r;
    }
    r.ok = false;
    r.error = std::strerror(errno);
    return r;
}
} // namespace

FileWriter::Result FileWriter::perform(const Job& job)
{
    std::string text = job.text;
    if (! job.whole && ! readAll(job.path, text))
        return {job.path, false, "the file could not be read"};
    for (const auto& [key, value] : job.keys)
        text = setConfigLine(text, key, value);
    return writeWhole(job.path, text);
}

FileWriter::FileWriter(const base::threads::ThreadMap& map, int writeDelayMs) : writeDelayMs_(writeDelayMs)
{
    auto t = base::threads::spawn(map, base::threads::Role::Files, [this] { run(); }, "files");
    if (t)
    {
        thread_ = std::move(t.value());
        threaded_ = true;
    }
}

FileWriter::~FileWriter()
{
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (threaded_)
        thread_.join();
}

void FileWriter::replace(std::string path, std::string text)
{
    push({std::move(path), true, std::move(text), {}});
}

void FileWriter::edit(std::string path, std::vector<std::pair<std::string, std::string>> keys)
{
    push({std::move(path), false, {}, std::move(keys)});
}

void FileWriter::push(Job job)
{
    {
        const std::lock_guard lock(mutex_);
        // A newer job for the same whole file makes a waiting one pointless
        if (job.whole)
            for (auto it = jobs_.begin(); it != jobs_.end();)
                it = it->whole && it->path == job.path ? jobs_.erase(it) : it + 1;
        jobs_.push_back(std::move(job));
    }
    if (threaded_)
        wake_.notify_one();
    else
        (void)flush();
}

bool FileWriter::popResult(Result& out)
{
    const std::lock_guard lock(mutex_);
    if (results_.empty())
        return false;
    out = std::move(results_.front());
    results_.pop_front();
    return true;
}

void FileWriter::finish(const Job& job, Result r)
{
    if (r.ok)
        failed_.erase(job.path);
    else
        failed_[job.path] = {job, r.error};
    results_.push_back(std::move(r));
}

// A failed write goes again unless a newer one of that file waits or is being written
void FileWriter::retryFailed()
{
    for (const auto& entry : failed_)
    {
        const std::string& path = entry.first;
        if (path != writing_ && std::none_of(jobs_.begin(), jobs_.end(), [&](const Job& j) { return j.path == path; }))
            jobs_.push_back(entry.second.first);
    }
}

std::string FileWriter::flush()
{
    std::unique_lock lock(mutex_);
    retryFailed();
    if (! threaded_) // no thread: written here
        while (! jobs_.empty())
        {
            Job job = std::move(jobs_.front());
            jobs_.pop_front();
            lock.unlock();
            Result r = perform(job);
            lock.lock();
            finish(job, std::move(r));
        }
    else
    {
        wake_.notify_one();
        done_.wait(lock, [this] { return jobs_.empty() && writing_.empty(); });
    }
    return failed_.empty() ? std::string{} : failed_.begin()->first + ": " + failed_.begin()->second.second;
}

void FileWriter::run()
{
    std::unique_lock lock(mutex_);
    for (;;)
    {
        wake_.wait(lock, [this] { return stop_ || ! jobs_.empty(); });
        if (jobs_.empty()) // stopping, nothing left
            return;
        Job job = std::move(jobs_.front());
        jobs_.pop_front();
        writing_ = job.path;
        lock.unlock();
        if (writeDelayMs_ > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(writeDelayMs_));
        Result r = perform(job);
        lock.lock();
        finish(job, std::move(r));
        writing_.clear();
        if (jobs_.empty())
            done_.notify_all();
    }
}
} // namespace app
