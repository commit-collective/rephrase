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
#include <sstream>
#include <system_error>
#include <thread>
#include <utility>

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

FileWriter::Result outcome(const std::string& path, bool ok, std::string error = {})
{
    FileWriter::Result r;
    r.path = path;
    r.ok = ok;
    r.error = std::move(error);
    return r;
}

// How much is safe on the stick once a file is written
enum class Durable
{
    Data,       // what is in it, not yet its name and size
    File,       // the file
    Everything, // what was written before it too
};

// Through a temporary file, flushed to the stick, then renamed over the old one
FileWriter::Result writeWhole(const std::string& path, const std::string& text, Durable durable)
{
    FileWriter::Result r = outcome(path, true);
    const std::string temp = path + kNewSuffix;
    std::FILE* f = std::fopen(temp.c_str(), "wb");
    bool ok = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f != nullptr)
    {
        ok = (durable == Durable::Data ? base::os::writeOutStdioFile(f) : base::os::syncStdioFileFully(f)) && ok;
        ok = std::fclose(f) == 0 && ok;
    }
    if (ok && std::rename(temp.c_str(), path.c_str()) == 0)
    {
        if (durable == Durable::Everything)
            base::os::syncAllFileSystems();
        else if (durable == Durable::File)
        {
            const auto folder = std::filesystem::path(path).parent_path();
            if (const auto synced = base::os::syncDirectory(folder.empty() ? "." : folder.string()); ! synced)
                return outcome(path, false, synced.error().message);
        }
        return r;
    }
    r.ok = false;
    r.error = std::strerror(errno);
    return r;
}

// The next part of a long file, on the stick before it returns so that a stick never has minutes of it to write at once
FileWriter::Result appendPart(const std::string& path, const std::string& text, bool first)
{
    std::error_code ec;
    if (first)
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    if (ec)
        return outcome(path, false, ec.message());
    std::FILE* f = std::fopen(path.c_str(), first ? "wb" : "ab");
    if (f == nullptr)
        return outcome(path, false, std::strerror(errno));
    bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = base::os::writeOutStdioFile(f) && ok;
    const int why = errno;
    ok = std::fclose(f) == 0 && ok;
    return outcome(path, ok, ok ? std::string() : std::strerror(why));
}

// `head` over the start of what the parts made, then its own name
FileWriter::Result closeParts(const std::string& path, const std::string& head, std::size_t size)
{
    const std::string temp = path + kNewSuffix;
    std::error_code ec;
    if (const auto there = std::filesystem::file_size(temp, ec); ec || there != size) // a part was not written
        return outcome(path, false, ec ? ec.message() : "a part of it is missing");
    std::FILE* f = std::fopen(temp.c_str(), "r+b");
    if (f == nullptr)
        return outcome(path, false, std::strerror(errno));
    bool ok = std::fwrite(head.data(), 1, head.size(), f) == head.size();
    ok = base::os::syncStdioFileFully(f) && ok;
    ok = std::fclose(f) == 0 && ok;
    ok = ok && std::rename(temp.c_str(), path.c_str()) == 0;
    if (! ok)
        return outcome(path, false, std::strerror(errno));
    base::os::syncAllFileSystems();
    return outcome(path, true);
}

// The names in a folder, one a line, and their sizes. None for a folder that is not there.
FileWriter::Result listFolder(const std::string& path)
{
    FileWriter::Result r = outcome(path, true);
    std::error_code ec;
    if (std::filesystem::exists(path, ec))
        for (std::filesystem::directory_iterator it(path, ec), end; ! ec && it != end; it.increment(ec))
        {
            std::error_code none; // a folder, or a file whose size cannot be read
            const auto bytes = it->file_size(none);
            r.data += it->path().filename().string() + "\n";
            r.sizes.push_back(none ? 0 : bytes);
        }
    if (ec)
    {
        r.ok = false;
        r.error = ec.message();
    }
    return r;
}
} // namespace

FileWriter::Result FileWriter::perform(const Job& job)
{
    Result r;
    switch (job.op)
    {
    case Op::List:
        r = listFolder(job.path);
        break;
    case Op::Append:
        r = appendPart(job.path + kNewSuffix, job.text, job.newFolder);
        break;
    case Op::Close:
        r = closeParts(job.path, job.text, job.maxBytes);
        break;
    case Op::Read:
    {
        r = outcome(job.path, true);
        auto bytes = base::os::readFile(job.path, job.maxBytes);
        if (bytes)
            r.data.assign(reinterpret_cast<const char*>(bytes.value().data()), bytes.value().size());
        else
        {
            r.ok = false;
            r.error = "the file could not be read";
        }
        break;
    }
    case Op::Remove:
    {
        // Only a folder of its own, not a link, that holds the marker file: anything else is not the app's to delete
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path folder(job.path), marker = folder / job.text;
        if (fs::symlink_status(folder, ec).type() != fs::file_type::directory ||
            fs::symlink_status(marker, ec).type() != fs::file_type::regular)
        {
            r = outcome(job.path, false, "not a session folder");
            break;
        }
        if (fs::remove(marker, ec) && ! ec)
        {
            base::os::syncAllFileSystems();
            fs::remove_all(folder, ec);
            base::os::syncAllFileSystems();
        }
        else if (! ec)
            ec = std::make_error_code(std::errc::no_such_file_or_directory);
        r = outcome(job.path, ! ec, ec ? ec.message() : std::string());
        break;
    }
    case Op::Clean:
    {
        std::error_code failed;
        std::istringstream names(job.text);
        for (std::string name; std::getline(names, name);)
        {
            std::error_code ec;
            std::filesystem::remove(std::filesystem::path(job.path) / name, ec);
            if (ec)
                failed = ec;
        }
        base::os::syncAllFileSystems();
        r = outcome(job.path, ! failed, failed ? failed.message() : std::string());
        break;
    }
    case Op::Part:
    case Op::Save:
    {
        std::error_code ec;
        const auto folder = std::filesystem::path(job.path).parent_path();
        if (! job.newFolder)
            std::filesystem::create_directories(folder, ec);
        else if (std::filesystem::create_directories(folder.parent_path(), ec);
                 ! ec && ! std::filesystem::create_directory(folder, ec) && ! ec)
        {
            r = outcome(job.path, false, "the folder is there already");
            break;
        }
        if (ec)
        {
            r = outcome(job.path, false, ec.message());
            break;
        }
        if (job.op == Op::Save)
            base::os::syncAllFileSystems();
        r = writeWhole(job.path, job.text, job.op == Op::Save ? Durable::Everything : Durable::Data);
        break;
    }
    case Op::Write:
    case Op::Edit:
    {
        std::string text = job.text;
        if (job.op == Op::Edit && ! readAll(job.path, text))
        {
            r = outcome(job.path, false, "the file could not be read");
            break;
        }
        for (const auto& [key, value] : job.keys)
            text = setConfigLine(text, key, value);
        r = writeWhole(job.path, text, Durable::File);
        break;
    }
    }
    r.tag = job.tag;
    return r;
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
    push({std::move(path), Op::Write, std::move(text), {}});
}

void FileWriter::edit(std::string path, std::vector<std::pair<std::string, std::string>> keys)
{
    push({std::move(path), Op::Edit, {}, std::move(keys)});
}

void FileWriter::savePart(std::string path, std::string bytes, int tag, bool newFolder)
{
    push({std::move(path), Op::Part, std::move(bytes), {}, tag, 0, newFolder});
}

void FileWriter::save(std::string path, std::string bytes, int tag, bool newFolder)
{
    push({std::move(path), Op::Save, std::move(bytes), {}, tag, 0, newFolder});
}

void FileWriter::append(std::string path, std::string bytes, int tag, bool first)
{
    push({std::move(path), Op::Append, std::move(bytes), {}, tag, 0, first});
}

void FileWriter::close(std::string path, std::string head, std::size_t size, int tag)
{
    push({std::move(path), Op::Close, std::move(head), {}, tag, size});
}

void FileWriter::read(std::string path, int tag, std::size_t maxBytes)
{
    push({std::move(path), Op::Read, {}, {}, tag, maxBytes});
}

void FileWriter::list(std::string path, int tag)
{
    push({std::move(path), Op::List, {}, {}, tag});
}

void FileWriter::removeFolder(std::string path, std::string first, int tag)
{
    push({std::move(path), Op::Remove, std::move(first), {}, tag});
}

void FileWriter::removeFiles(std::string folder, const std::vector<std::string>& names, int tag)
{
    std::string text;
    for (const auto& name : names)
        text += name + "\n";
    push({std::move(folder), Op::Clean, std::move(text), {}, tag});
}

void FileWriter::push(Job job)
{
    {
        const std::lock_guard lock(mutex_);
        // A newer job for the same whole file makes a waiting one pointless
        if (job.op == Op::Write)
            for (auto it = jobs_.begin(); it != jobs_.end();)
                it = it->op == Op::Write && it->path == job.path ? jobs_.erase(it) : it + 1;
        jobs_.push_back(std::move(job));
    }
    if (threaded_)
        wake_.notify_one();
    else
        (void)flush();
}

bool FileWriter::popResult(Result& out, int tag)
{
    const std::lock_guard lock(mutex_);
    const auto it = std::find_if(results_.begin(), results_.end(), [&](const Result& r) { return r.tag == tag; });
    if (it == results_.end())
        return false;
    out = std::move(*it);
    results_.erase(it);
    return true;
}

void FileWriter::finish(const Job& job, Result r)
{
    if (job.op == Op::Write || job.op == Op::Edit) // a session's files are not written again
    {
        if (r.ok)
            failed_.erase(job.path);
        else
            failed_[job.path] = {job, r.error};
    }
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
