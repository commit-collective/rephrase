// Sessions saved on the stick and loaded back (app/Sessions.h), through the file thread
#include "app/Sessions.h"
#include "app/StemAudio.h"
#include "base/Log.h"
#include "base/os/Fpu.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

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

constexpr std::uint32_t kRate = 44100;
const std::string kFolder = "build/host-tests/sessions";

// Frames until nothing is on its way
void settle(app::Sessions& s, app::FileWriter& w)
{
    for (int i = 0; i < 100; ++i)
    {
        s.frame(0, [] { return false; });
        (void)w.flush();
    }
}

// The shared take numbered `n`, or what comes after its number
std::string shared(int n, const std::string& end = ".wav")
{
    const auto file = app::sharedTakeFile(n);
    return kFolder + "/" + file.substr(0, file.size() - 4) + end;
}
bool isShared(int n, const std::string& end = ".wav")
{
    return std::filesystem::exists(shared(n, end));
}
// How many files the shared takes have
int sharedFiles()
{
    namespace fs = std::filesystem;
    const fs::path folder = kFolder + "/takes";
    return fs::exists(folder)
               ? static_cast<int>(std::distance(fs::directory_iterator(folder), fs::directory_iterator()))
               : 0;
}
std::string readText(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void age(const std::string& path) // a file written again is not this old
{
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - std::chrono::hours(24));
}
bool old(const std::string& path)
{
    return std::filesystem::exists(path) && std::filesystem::last_write_time(path) <
                                                std::filesystem::file_time_type::clock::now() - std::chrono::hours(12);
}
// Session `number` as a Rephrase before v0.18.0 kept it: shared take <n> in its own folder under names[n - 1]
void toOwnFolder(int number, const std::vector<std::string>& names)
{
    namespace fs = std::filesystem;
    const std::string folder = kFolder + "/" + app::sessionFolderName(number) + "/";
    std::string text = readText(folder + "session.txt");
    const auto swap = [&text](const std::string& from, const std::string& to)
    {
        for (std::size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size())
            text.replace(at, from.size(), to);
    };
    swap("format=3", "format=1");
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        const int n = static_cast<int>(i) + 1;
        swap("=" + app::sharedTakeFile(n), "=" + names[i]);
        fs::rename(shared(n), folder + names[i]);
        for (int stem = 0; stem < engine::kStems; ++stem)
            if (const auto from = kFolder + "/" + app::stemFileName(app::sharedTakeFile(n), stem); fs::exists(from))
                fs::rename(from, folder + app::stemFileName(names[i], stem));
    }
    std::ofstream(folder + "session.txt", std::ios::binary) << text;
}
// The loaded session's pads, with references of their own, as Home takes them
app::Session takeLoaded(app::Sessions& s, app::AudioPool& pool)
{
    app::Session pads{};
    if (s.loaded() != nullptr)
        pads = s.loaded()->pads;
    for (const auto& p : pads)
        if (! p.empty())
            pool.retain(p.asset);
    s.tookLoaded();
    s.dropLoaded(0);
    return pads;
}

app::PadTake take(app::AudioPool& pool, float value, std::uint32_t frames)
{
    std::vector<float> audio(2 * static_cast<std::size_t>(frames), value);
    audio[1] = -value; // the right channel apart
    app::PadTake p;
    p.asset = pool.add(audio.data(), frames);
    p.cutBeats = 4;
    p.cutFramesPerBeat = frames / 4.0;
    p.controls.level10 = 7;
    p.countBeats = 8;
    p.name = "TAKE " + std::to_string(static_cast<int>(value * 10));
    return p;
}

// Two pads saved, listed as session 0001 then 0002, and back as they were: the audio, the knobs and the name
void roundTrip()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    CHECK(s.listed() && s.numbers().empty());

    app::Session pads{};
    CHECK(! s.save(pads) && s.takeNote() == "NO TAKES TO SAVE" && s.takeSaved() == 0);
    pads[2] = take(pool, 0.5f, 1000);
    pads[9] = take(pool, 0.25f, 400);
    CHECK(s.save(pads));
    pool.release(pads[2].asset, 0); // an undo meanwhile: the save holds its own
    pool.collect({});
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0001");
    CHECK(s.takeSaved() == 1 && s.takeSaved() == 0 && s.hasNumber(1));
    CHECK(isShared(1) && isShared(2) && sharedFiles() == 2);
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(s.numbers() == std::vector<int>({2, 1}));
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(s.used() == std::vector<int>({1, 2}) && s.numbers() == s.used()); // saved over: the last used all the same
    CHECK(s.nextNumber() == 3);

    app::Sessions again(kFolder, w, pool, kRate); // another start
    again.refresh();
    settle(again, w);
    CHECK(again.numbers() == std::vector<int>({2, 1}));
    again.setUsed({7, 2}); // 7 is gone from the stick
    CHECK(again.numbers() == std::vector<int>({2, 1}) && again.nextNumber() == 3);
    CHECK(again.load(1));
    again.frame(0, [] { return false; });
    (void)w.flush();
    again.frame(0, [] { return false; }); // session.txt read, the takes not yet
    CHECK(again.loaded() == nullptr && again.busy());
    settle(again, w);
    const auto* l = again.loaded();
    CHECK(l != nullptr && again.busy());
    if (l == nullptr)
        return;
    const auto& p = l->pads[9];
    CHECK(! p.empty() && pool.length(p.asset) == 400 && pool.frames(p.asset)[0] == 0.25f &&
          pool.frames(p.asset)[1] == -0.25f);
    CHECK(p.cutBeats == 4 && p.cutFramesPerBeat == 100 && p.controls.level10 == 7 && p.countBeats == 8 &&
          p.name == "TAKE 2" && p.id == 0);
    CHECK(l->pads[2].name == "TAKE 5" && pool.length(l->pads[2].asset) == 1000);
    CHECK(l->pads[0].empty() && l->pads[15].empty());
    CHECK(std::all_of(l->snapshots.begin(), l->snapshots.end(), [](const auto& snap) { return snap == nullptr; }));
    again.dropLoaded(0);
    CHECK(! again.busy());
}

// Snapshots saved with the pads: a take only a snapshot holds gets a file of its own, one the pads have is not
// written twice, and each comes back once, shared
void snapshots()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[2] = take(pool, 0.5f, 1000);
    app::Snapshot held;
    held.pads[2] = pads[2];
    held.pads[4] = take(pool, 0.75f, 600);
    held.main = 0x14;
    app::Snapshots snaps{};
    snaps[1] = std::make_shared<const app::Snapshot>(held);
    CHECK(! s.save({}) && s.takeNote() == "NO TAKES TO SAVE");
    CHECK(s.save({}, snaps)); // a snapshot alone is worth saving
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0001");
    CHECK(s.save(pads, snaps));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0002");
    CHECK(sharedFiles() == 2); // both sessions name the same two

    CHECK(s.load(2));
    settle(s, w);
    const auto* l = s.loaded();
    CHECK(l != nullptr);
    if (l == nullptr)
        return;
    const auto& snap = l->snapshots[1];
    CHECK(snap != nullptr && l->snapshots[0] == nullptr);
    if (snap == nullptr)
        return;
    CHECK(snap->main == 0x14 && snap->pads[2].asset == l->pads[2].asset && snap->pads[2].name == "TAKE 5");
    CHECK(pool.length(snap->pads[4].asset) == 600 && pool.frames(snap->pads[4].asset)[0] == 0.75f);
    const auto shared = l->pads[2].asset, own = snap->pads[4].asset;
    s.dropLoaded(0);
    pool.collect({});
    CHECK(pool.frames(shared) == nullptr && pool.frames(own) == nullptr); // every reference let go

    // A snapshot of empty pads alone, a scene that stops them all, loads back
    app::Snapshots silent{};
    silent[3] = std::make_shared<const app::Snapshot>();
    CHECK(s.save({}, silent));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0003" && s.load(3));
    settle(s, w);
    l = s.loaded();
    CHECK(l != nullptr && l->snapshots[3] != nullptr && l->snapshots[3]->main == 0);
    s.dropLoaded(0);
    std::filesystem::remove_all(kFolder);
}

// An arrangement saved with the pads: a take only it holds gets a file of its own, and its changes come back
void arrangement()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[2] = take(pool, 0.5f, 1000);
    app::Arrangement a;
    a.takes = {pads[2], take(pool, 0.75f, 600)};
    a.beats = 8;
    a.events = {{0, 2, 0, true, {}, 0, true}, {4, 5, 1, true, {}, 0, true}};
    a.events[1].controls.stems = 0b0101; // of a take without stems
    a.events[1].controls.stemLevels[0] = -60;
    CHECK(s.save(pads, {}, 0, &a));
    settle(s, w);
    CHECK(sharedFiles() == 2);
    CHECK(s.save(pads, {}, 1, &a)); // over itself: the files stay
    settle(s, w);
    CHECK(isShared(2) && sharedFiles() == 2 && s.load(1));
    settle(s, w);
    const auto* l = s.loaded();
    CHECK(l != nullptr);
    if (l == nullptr)
        return;
    const auto& b = l->arrangement;
    CHECK(b.beats == 8 && b.events.size() == 2 && b.takes.size() == 2 && b.takes[0].asset == l->pads[2].asset);
    const auto own = b.takes[1].asset;
    CHECK(pool.length(own) == 600 && b.events[1].take == 1 && b.events[1].beat == 4);
    CHECK(b.events[1].controls.stems == engine::kAllStems && b.events[1].controls.stemLevels == engine::StemLevels{});
    s.dropLoaded(0);
    pool.collect({});
    CHECK(pool.frames(own) == nullptr);
    std::filesystem::remove_all(kFolder);
}

// A split take keeps its stems and which of them are on. One stem that cannot be read leaves the take whole.
void stems()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    pads[1] = take(pool, 0.25f, 400);
    auto split = app::makeStems(1000);
    for (int stem = 0; stem < engine::kStems; ++stem)
    {
        const std::vector<float> samples(2000, 0.1f * static_cast<float>(stem + 1));
        CHECK(app::putStem(split.get(), stem, samples, 1000));
    }
    CHECK(pool.attachStems(pads[0].asset, std::move(split)));
    pads[0].controls.stems = 0b0101;
    pads[2] = pads[0]; // the same take on another pad, written once
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(isShared(1, "-vocals.wav") && ! isShared(2, "-vocals.wav") && sharedFiles() == 2 + engine::kStems);

    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && s.loadedAll());
    if (s.loaded() == nullptr)
        return;
    const auto& back = s.loaded()->pads;
    const float* read = pool.stems(back[0].asset);
    CHECK(read != nullptr && read != pool.stems(pads[0].asset) && back[0].asset == back[2].asset);
    CHECK(read != nullptr && read[0] == 0.1f && read[7999] == 0.4f && back[0].controls.stems == 0b0101);
    CHECK(pool.stems(back[1].asset) == nullptr && back[1].controls.stems == engine::kAllStems);
    s.dropLoaded(0);

    CHECK(s.save(pads, {}, 1)); // over it: the files stay
    settle(s, w);
    CHECK(sharedFiles() == 2 + engine::kStems);
    fs::remove(shared(1, "-bass.wav"));
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && ! s.loadedAll() && ! s.loaded()->pads[0].empty() &&
          pool.stems(s.loaded()->pads[0].asset) == nullptr);
    CHECK(s.loaded() != nullptr && s.loaded()->pads[0].controls.stems == engine::kAllStems); // for a later split
    s.dropLoaded(0);

    std::string whole = app::mixHeader(1000, kRate); // a stem of 24 bits, from another program
    for (int i = 0; i < 2000; ++i)
        whole.append({'\0', '\0', '\x40'}); // half of full scale
    std::ofstream(shared(1, "-bass.wav"), std::ios::binary) << whole;
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && s.loadedAll());
    if (const float* stems = s.loaded() != nullptr ? pool.stems(s.loaded()->pads[0].asset) : nullptr; stems != nullptr)
    {
        std::vector<float> bass(2000);
        app::takeStem(stems, 1, bass.data(), 1000);
        CHECK(bass == std::vector<float>(2000, 0.5f));
    }
    else
        CHECK(false);
    s.dropLoaded(0);

    std::vector<float> broken(2000, 0.1f); // a stem that is not audio is as good as none
    broken[1500] = std::numeric_limits<float>::quiet_NaN();
    std::ofstream(shared(1, "-bass.wav"), std::ios::binary) << app::wavBytes(broken.data(), 1000, kRate);
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && ! s.loadedAll() && pool.stems(s.loaded()->pads[0].asset) == nullptr);
    s.dropLoaded(0);
    fs::remove_all(kFolder);
}

// A session saved over: its number stays, the takes of before are gone, and it is the old one until session.txt is
// written
void savedOver()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session first{}, second{};
    first[0] = take(pool, 0.5f, 1000);
    first[1] = take(pool, 0.25f, 400);
    second[0] = take(pool, 0.75f, 600);
    CHECK(s.current() == 0 && ! s.save(first, {}, 1) && s.takeNote() == "SESSION 0001 IS NOT THERE");
    CHECK(s.save(first));
    settle(s, w);
    CHECK(s.current() == 1 && s.takeNote() == "SAVED SESSION 0001");

    // Stopped half way, as when the stick is pulled: the old session loads as it was
    {
        app::Sessions cut(kFolder, w, pool, kRate);
        cut.refresh();
        settle(cut, w);
        CHECK(cut.current() == 0 && cut.save(second, {}, 1));
        for (int i = 0; i < 5 && ! isShared(3); ++i)
        {
            (void)w.flush();
            cut.frame(0, [] { return false; });
            (void)w.flush();
        }
        CHECK(isShared(3) && isShared(1));
    }
    app::Sessions again(kFolder, w, pool, kRate);
    again.refresh();
    settle(again, w);
    CHECK(again.load(1));
    settle(again, w);
    CHECK(again.loaded() != nullptr && pool.length(again.loaded()->pads[0].asset) == 1000);
    CHECK(again.current() == 0);
    again.tookLoaded();
    again.dropLoaded(0);
    CHECK(again.current() == 1);

    // The next save over it takes numbers of its own and clears what both left
    CHECK(again.save(second, {}, 1));
    settle(again, w);
    CHECK(again.takeNote() == "SAVED SESSION 0001" && again.numbers() == std::vector<int>({1}));
    CHECK(isShared(4) && sharedFiles() == 1);
    CHECK(again.load(1));
    settle(again, w);
    CHECK(again.loaded() != nullptr && pool.length(again.loaded()->pads[0].asset) == 600 &&
          again.loaded()->pads[1].empty());
    again.dropLoaded(0);
    CHECK(again.save(first, {}, 1));
    settle(again, w);
    CHECK(isShared(5) && isShared(6) && sharedFiles() == 2);

    // A take that cannot be written, its name taken by a folder here: the new files go and the old session stays
    second[1] = second[0];
    second[1].asset = pool.add(std::vector<float>(200, 0.1f).data(), 100);
    CHECK(again.save(second, {}, 1));
    for (int i = 0; i < 5 && ! isShared(7); ++i)
    {
        again.frame(0, [] { return false; });
        (void)w.flush();
    }
    CHECK(isShared(7));
    std::filesystem::create_directory(shared(8, ".wav.new"));
    settle(again, w);
    CHECK(! again.busy() && again.takeNote() == "SESSION 0001 NOT SAVED");
    CHECK(isShared(5) && isShared(6) && sharedFiles() == 2);

    CHECK(again.remove(1));
    CHECK(again.numbers().empty()); // off the list at once
    settle(again, w);
    CHECK(again.current() == 0 && again.numbers().empty() && sharedFiles() == 0);
    std::filesystem::remove_all(kFolder);
}

// A take is written once, whichever sessions have it, after a save and after a load. A file goes with the last session
// that names it, and one that is gone or cut short, or a take split since, is written again.
void sharesTakes()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    const auto split = [&pool](app::AudioPool::Handle h)
    {
        CHECK(pool.attachStems(
            h, std::make_unique<float[]>(static_cast<std::size_t>(engine::kStemChannels) * pool.length(h))));
    };
    const auto holds = [&](int number, const std::vector<std::pair<int, std::uint32_t>>& lengths)
    {
        const bool started = s.load(number);
        settle(s, w);
        bool ok = started && s.loadedAll() && s.loaded() != nullptr;
        for (const auto& [pad, length] : lengths)
            ok = ok && pool.length(s.loaded()->pads[static_cast<std::size_t>(pad)].asset) == length;
        s.dropLoaded(0);
        return ok;
    };
    constexpr int kSplit = 1 + engine::kStems; // the files of a split take

    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    pads[1] = take(pool, 0.25f, 400);
    pads[2] = take(pool, 0.125f, 300);
    split(pads[2].asset);
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(sharedFiles() == 2 + kSplit);
    for (const auto& e : fs::directory_iterator(kFolder + "/takes"))
        age(e.path().string());

    // As a new session, with one replaced, one moved to another pad and one with its knobs turned: one file is written
    pads[1] = take(pool, 0.75f, 600);
    pads[4] = std::exchange(pads[0], {});
    pads[2].controls.level10 = 3;
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0002" && sharedFiles() == 3 + kSplit);
    CHECK(old(shared(1)) && old(shared(2)) && old(shared(3, "-bass.wav")) && isShared(4) && ! old(shared(4)));
    CHECK(holds(1, {{0, 1000}, {1, 400}, {2, 300}}) && holds(2, {{4, 1000}, {1, 600}, {2, 300}}));

    // Another start, which has written none of them: loaded, then saved as a third, nothing is written
    {
        age(shared(4));
        app::Sessions next(kFolder, w, pool, kRate);
        next.refresh();
        settle(next, w);
        CHECK(next.load(2));
        settle(next, w);
        const auto loaded = takeLoaded(next, pool);
        CHECK(next.save(loaded));
        settle(next, w);
        CHECK(next.takeNote() == "SAVED SESSION 0003" && sharedFiles() == 3 + kSplit && old(shared(4)));
        // Saved over with one take: what the others still have stays
        app::Session one{};
        one[4] = loaded[4];
        CHECK(next.save(one, {}, 3));
        settle(next, w);
        CHECK(sharedFiles() == 3 + kSplit);
        CHECK(next.remove(2)); // take 4 was only its
        settle(next, w);
        CHECK(next.takeNote() == "SESSION 0002 DELETED" && ! isShared(4) && sharedFiles() == 2 + kSplit);
        CHECK(next.remove(1)); // session 3 still has take 1
        settle(next, w);
        CHECK(isShared(1) && old(shared(1)) && sharedFiles() == 1);
    }
    s.refresh();
    settle(s, w);
    CHECK(holds(3, {{4, 1000}}));

    // The files that went are written again, under numbers never given before
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(old(shared(1)) && ! isShared(4) && isShared(5) && isShared(6) && sharedFiles() == 2 + kSplit);
    CHECK(holds(4, {{4, 1000}, {1, 600}, {2, 300}}));

    // Cut short on the stick, a take or a stem, and split since: written again
    fs::resize_file(shared(5), 100);
    fs::resize_file(shared(6, "-bass.wav"), 100);
    split(pads[4].asset);
    CHECK(s.save(pads, {}, 4));
    settle(s, w);
    CHECK(! isShared(5) && ! isShared(6) && ! isShared(6, "-drums.wav") && old(shared(1))); // session 3 has take 1
    CHECK(sharedFiles() == 2 + 2 * kSplit && holds(4, {{4, 1000}, {1, 600}, {2, 300}}));
    fs::remove_all(kFolder);
}

// What no session names goes only when every session is known: one whose session.txt cannot be read, or is a newer
// Rephrase's, may name it
void keepsWhatMayBeUsed()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Session pads{}, others{};
    pads[0] = take(pool, 0.5f, 1000);
    others[0] = take(pool, 0.25f, 400);
    {
        app::Sessions s(kFolder, w, pool, kRate);
        s.refresh();
        settle(s, w);
        CHECK(s.save(pads));
        settle(s, w);
        CHECK(s.save(others));
        settle(s, w);
    }
    const std::string text = kFolder + "/0001/session.txt";
    const std::string good = readText(text);
    const auto deletes = [&](int number) // in another start
    {
        app::Sessions s(kFolder, w, pool, kRate);
        s.refresh();
        settle(s, w);
        CHECK(s.remove(number));
        settle(s, w);
        CHECK(s.takeNote() == "SESSION " + app::sessionFolderName(number) + " DELETED");
    };
    const auto put = [&](const std::string& t) { std::ofstream(text, std::ios::binary) << t; };
    fs::remove(text);
    deletes(2);
    CHECK(isShared(1) && isShared(2));
    for (const auto& damaged :
         std::vector<std::string>{"format=99\n", "name=no format\n", "format=3\npad.1.file=takes/../x.wav\nend=1\n",
                                  good.substr(0, good.find("pad.1."))})
    {
        fs::create_directories(kFolder + "/0003");
        std::ofstream(kFolder + "/0003/session.txt", std::ios::binary) << "format=1\n";
        put(damaged);
        deletes(3);
        CHECK(isShared(1) && isShared(2));
    }
    fs::create_directories(kFolder + "/0003");
    std::ofstream(kFolder + "/0003/session.txt", std::ios::binary) << "format=1\n";
    std::ofstream(kFolder + "/takes/mine.wav", std::ios::binary) << "x"; // not one of its names
    put(good);
    deletes(3);
    CHECK(isShared(1) && ! isShared(2) && fs::exists(kFolder + "/takes/mine.wav"));
    fs::remove_all(kFolder);
}

// A take whose file holds samples that are not audio plays silence there
void badSamples()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    CHECK(s.save(pads));
    settle(s, w);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> frames(2000, 0.5f);
    frames[3] = nan;
    frames[4] = 1e30f;
    frames[5] = -std::numeric_limits<float>::infinity();
    std::ofstream(shared(1), std::ios::binary) << app::wavBytes(frames.data(), 1000, kRate);
    app::AudioPool other;
    app::Sessions again(kFolder, w, other, kRate);
    again.refresh();
    settle(again, w);
    CHECK(again.load(1));
    settle(again, w);
    CHECK(again.loaded() != nullptr);
    if (again.loaded() == nullptr)
        return;
    const float* a = other.frames(again.loaded()->pads[0].asset);
    CHECK(a[2] == 0.5f && a[3] == 0 && a[4] == 0 && a[5] == 0 && a[6] == 0.5f);
    again.dropLoaded(0);
    fs::remove_all(kFolder);
}

// A session of before v0.18.0, its takes in its own folder: read as it is, and saved over it keeps the files it still
// uses there. The others go. As a new session its takes become shared.
void ownFolder()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    const std::string folder = kFolder + "/0001/";
    {
        app::Sessions s(kFolder, w, pool, kRate);
        s.refresh();
        settle(s, w);
        app::Session pads{};
        pads[0] = take(pool, 0.5f, 1000);
        pads[1] = take(pool, 0.25f, 400);
        pads[2] = take(pool, 0.125f, 300);
        CHECK(pool.attachStems(pads[2].asset, std::make_unique<float[]>(std::size_t{engine::kStemChannels} * 300)));
        CHECK(s.save(pads));
        settle(s, w);
    }
    toOwnFolder(1, {"take01.wav", "v2-take02.wav", "take03.wav"});
    std::ofstream(folder + "v3-take09.wav.new", std::ios::binary) << "x"; // a save cut short left it
    for (const auto* name : {"take01.wav", "take03.wav", "take03-bass.wav"})
        age(folder + name);
    CHECK(sharedFiles() == 0);

    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loadedAll());
    auto pads = takeLoaded(s, pool);
    CHECK(pool.length(pads[0].asset) == 1000 && pool.length(pads[1].asset) == 400 &&
          pool.stems(pads[2].asset) != nullptr);
    CHECK(s.save(pads, {}, 1)); // nothing changed: an older Rephrase still reads it
    settle(s, w);
    CHECK(sharedFiles() == 0 && old(folder + "take01.wav") && old(folder + "take03-bass.wav") &&
          fs::exists(folder + "v2-take02.wav") && ! fs::exists(folder + "v3-take09.wav.new"));
    CHECK(readText(folder + "session.txt").find("format=1\n") != std::string::npos);

    pads[1] = take(pool, 0.75f, 600);
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(old(folder + "take01.wav") && ! fs::exists(folder + "v2-take02.wav") && sharedFiles() == 1);
    CHECK(readText(folder + "session.txt").find("format=3\n") != std::string::npos);
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(s.takeNote() == "SAVED SESSION 0002" && sharedFiles() == 3 + engine::kStems);
    CHECK(s.save(pads, {}, 1)); // the shared ones do for it too
    settle(s, w);
    CHECK(sharedFiles() == 3 + engine::kStems && ! fs::exists(folder + "take01.wav") &&
          ! fs::exists(folder + "take03-bass.wav"));
    for (const int number : {1, 2})
    {
        CHECK(s.load(number));
        settle(s, w);
        CHECK(s.loadedAll() && s.loaded() != nullptr && pool.length(s.loaded()->pads[1].asset) == 600 &&
              pool.length(s.loaded()->pads[0].asset) == 1000 && pool.stems(s.loaded()->pads[2].asset) != nullptr);
        s.dropLoaded(0);
    }
    fs::remove_all(kFolder);
}

// A save over a session keeps what it cannot account for: a take a damaged session.txt left out, and a folder whose
// files could not be listed or that holds no session
void neverLosesTakes()
{
    namespace fs = std::filesystem;
    fs::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    s.refresh();
    settle(s, w);
    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    pads[1] = take(pool, 0.25f, 400);
    CHECK(s.save(pads));
    settle(s, w);
    CHECK(s.current() == 1);

    const std::string text = kFolder + "/0001/session.txt", aside = kFolder + "/aside.txt";
    fs::rename(text, aside);
    CHECK(s.save(pads, {}, 1));
    settle(s, w);
    CHECK(! s.busy() && s.takeNote() == "SESSION 0001 NOT SAVED");
    CHECK(sharedFiles() == 2 && ! fs::exists(text));

    std::ifstream in(aside);
    std::ofstream out(text);
    for (std::string line; std::getline(in, line);)
        if (line.rfind("pad.2.beats", 0) != 0)
            out << line << "\n";
    out.close();
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && ! s.loadedAll() && ! s.loaded()->pads[0].empty() && s.loaded()->pads[1].empty());
    s.tookLoaded();
    s.dropLoaded(0);
    CHECK(s.current() == 0);
    fs::remove_all(kFolder);
}

// A session that is not there, or from a later format, is not loaded and says why
void refused()
{
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Sessions s(kFolder, w, pool, kRate);
    CHECK(s.load(7));
    settle(s, w);
    CHECK(s.loaded() == nullptr && ! s.busy() && s.takeNote() == "SESSION 0007 COULD NOT BE READ");
    std::filesystem::create_directories(kFolder + "/0008");
    if (std::FILE* f = std::fopen((kFolder + "/0008/session.txt").c_str(), "wb"))
    {
        std::fputs("format=99\npad.1.file=take01.wav\n", f);
        std::fclose(f);
    }
    CHECK(s.load(8));
    settle(s, w);
    CHECK(s.loaded() == nullptr && s.takeNote() == "SESSION 0008 IS FROM A NEWER REPHRASE");
    // A beat its audio does not have: counted from the audio again
    std::filesystem::remove_all(kFolder);
    app::Session pads{};
    pads[0] = take(pool, 0.5f, 1000);
    s.refresh();
    settle(s, w);
    CHECK(s.save(pads));
    settle(s, w);
    if (std::FILE* f = std::fopen((kFolder + "/0001/session.txt").c_str(), "ab"))
    {
        std::fputs("pad.1.frames_per_beat=0.000001\n", f);
        std::fclose(f);
    }
    CHECK(s.load(1));
    settle(s, w);
    CHECK(s.loaded() != nullptr && s.loaded()->pads[0].cutFramesPerBeat == 250);
    s.dropLoaded(0);
    app::Sessions none({}, w, pool, kRate);
    CHECK(! none.save({}) && none.takeNote() == "NO STICK TO SAVE TO");
    std::filesystem::remove_all(kFolder);
}
} // namespace

// A session's name stays through a save over it, a fresh start reads it from the stick, and a new session has none
namespace
{
void names()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    app::Session pads{};
    pads[2] = take(pool, 0.5f, 1000);
    pads[2].source.title = "Faded";
    pads[4] = take(pool, 0.25f, 400);
    {
        app::Sessions s(kFolder, w, pool, kRate);
        s.refresh();
        settle(s, w);
        CHECK(s.save(pads));
        settle(s, w);
        (void)s.takeNote();
        const auto* info = s.info(1);
        CHECK(info != nullptr && info->name.empty() && info->takes == 2 && info->titles.size() == 2);
        CHECK(! s.writing());
        CHECK(s.rename(1, "Friday warmup") && s.busy() && s.writing());
        CHECK(! s.save(pads) && s.takeNote() == "WAIT FOR THE LAST ONE");
        settle(s, w);
        CHECK(s.takeNote() == "RENAMED SESSION 0001" && ! s.writing());
        CHECK(info != nullptr && s.info(1)->name == "Friday warmup" && s.info(1)->takes == 2);
        pads[9] = pads[2];
        CHECK(s.save(pads, {}, 1));
        settle(s, w);
        CHECK(s.takeNote() == "SAVED SESSION 0001");
        CHECK(s.info(1)->name == "Friday warmup" && s.info(1)->takes == 3);
        CHECK(s.save(pads));
        settle(s, w);
        (void)s.takeNote();
        CHECK(s.info(2) != nullptr && s.info(2)->name.empty());
        CHECK(! s.rename(3, "x") && s.takeNote() == "SESSION 0003 IS NOT THERE");
    }
    app::Sessions s(kFolder, w, pool, kRate);
    CHECK(s.info(1) == nullptr);
    s.refresh();
    settle(s, w);
    CHECK(s.info(1) != nullptr && s.info(1)->name == "Friday warmup" && s.info(1)->takes == 3);
    CHECK(s.info(2) != nullptr && s.info(2)->titles == (std::vector<std::string>{"Faded", "TAKE 2"}));
    // Loaded, then saved over: its name stays
    CHECK(s.load(1));
    settle(s, w);
    s.tookLoaded();
    s.dropLoaded(0);
    CHECK(s.save(pads, {}, s.current()));
    settle(s, w);
    (void)s.takeNote();
    CHECK(app::describeSession(
              []
              {
                  std::ifstream in(kFolder + "/0001/session.txt");
                  return std::string(std::istreambuf_iterator<char>(in), {});
              }())
              .name == "Friday warmup");
    CHECK(s.remove(1));
    settle(s, w);
    CHECK(s.info(1) == nullptr && s.numbers().size() == 1);
    // A session that lost its text takes no name, and its list row stays
    std::filesystem::remove(kFolder + "/0002/session.txt");
    (void)s.takeNote();
    CHECK(s.rename(2, "Lost"));
    settle(s, w);
    CHECK(s.takeNote() == "SESSION 0002 NOT RENAMED" && s.info(2)->name.empty());
}

void writeText(const std::string& number, const std::string& text)
{
    std::filesystem::create_directories(kFolder + "/" + number);
    std::ofstream(kFolder + "/" + number + "/session.txt", std::ios::binary) << text;
}

// What the sessions hold is read newest first, the one asked for before the others. One that does not read is tried
// again with the list, and a newer format is not renamed.
void infos()
{
    std::filesystem::remove_all(kFolder);
    base::threads::ThreadMap map;
    app::FileWriter w(map);
    app::AudioPool pool;
    for (const auto* n : {"0001", "0002", "0003"})
        writeText(n, "format=1\nname=Set\n");
    std::filesystem::create_directories(kFolder + "/0004"); // without its text
    app::Sessions s(kFolder, w, pool, kRate);
    s.infoFirst(1);
    s.refresh();
    for (int i = 0; i < 100 && s.info(1) == nullptr; ++i)
    {
        (void)w.flush();
        s.frame(0, [] { return false; });
    }
    CHECK(s.info(1) != nullptr && s.info(2) == nullptr && s.info(3) == nullptr);
    settle(s, w);
    CHECK(s.info(2) != nullptr && s.info(3) != nullptr && s.info(4) == nullptr && s.infoFailed(4));
    writeText("0004", "format=99\nname=Later\n");
    settle(s, w);
    CHECK(s.info(4) == nullptr);
    s.refresh();
    settle(s, w);
    CHECK(s.info(4) != nullptr && ! s.infoFailed(4));
    (void)s.takeNote();
    CHECK(s.rename(4, "Mine"));
    settle(s, w);
    CHECK(s.takeNote() == "SESSION 0004 NOT RENAMED");
    CHECK(s.rename(3, "Mine"));
    settle(s, w);
    CHECK(s.takeNote() == "RENAMED SESSION 0003" && s.info(3)->name == "Mine");
}
} // namespace

int main()
{
    base::Log::instance().setStderr(false);
    roundTrip();
    snapshots();
    arrangement();
    stems();
    savedOver();
    sharesTakes();
    keepsWhatMayBeUsed();
    badSamples();
    ownFolder();
    neverLosesTakes();
    refused();
    names();
    infos();
    if (failures == 0)
        std::printf("sessions_test: ok\n");
    return failures == 0 ? 0 : 1;
}
