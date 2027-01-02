// Host tests of a saved session's files (scripts/host-tests.sh): session.txt and a take's WAV give back what was
// saved, a title with a comment mark or spaces at its ends keeps them, and a pad out of range or a file that is not
// Rephrase's own is left out.
#include "app/History.h"
#include "app/SessionFile.h"

#include <cstdio>
#include <cstring>
#include <vector>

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
    } while (0)

app::SavedPad pad(int n)
{
    app::SavedPad p;
    p.pad = n;
    p.file = "take" + std::to_string(n + 1) + ".wav";
    p.name = "take 120 " + std::to_string(n + 1);
    p.source = {" Track #1 50% ", 121.5, 2, 3, 4711};
    p.cutBeats = 4;
    p.cutFramesPerBeat = 44100.0 * 60 / 121.37;
    p.controls = {-35, -1200, 7, 8, 2, -300, {engine::Warp::Slice, 1, engine::SliceGap::PingPong}};
    p.controls.fx = {engine::freshFx(engine::FxType::Echo), {}, engine::freshFx(engine::FxType::LoFi)};
    p.controls.groove = {{4, 0, 2, 1}, 15, 16};
    p.countBeats = 8;
    return p;
}

void names()
{
    CHECK(app::sharedTakeFile(7) == "takes/take000007.wav" && app::isSharedTake("takes/take000007.wav"));
    CHECK(app::isSharedTake(app::sharedTakeFile(12345678)) && ! app::isSharedTake("TAKES/TAKE000007.WAV"));
    CHECK(app::sharedTakeNumber("TAKES/TAKE000007.WAV") == 7 && app::sharedTakeNumber("takes/take000007.wav.new") == 7);
    CHECK(app::stemFileName(app::sharedTakeFile(7), 3) == "takes/take000007-other.wav");
    CHECK(app::sharedTakeNumber("takes/take000007-other.wav") == 7 &&
          ! app::isSharedTake("takes/take000007-other.wav"));
    for (const char* other : {"", "takes/", "take000007.wav", "takes/take7.wav", "takes/take000000.wav",
                              "takes/take-00007.wav", "takes/take000007.txt", "takes/../take000007.wav"})
        CHECK(app::sharedTakeNumber(other) == 0);
    for (const char* own :
         {"take01.wav", "take16.wav", "SNAP16-TAKE01.WAV", "v12-snap02-take05.wav", "v2-take01.wav.new",
          "v2-take01-other.wav", "SNAP01-TAKE02-DRUMS.WAV", "take01-bass.wav.new", "arr012.wav", "v2-arr012-drums.wav"})
        CHECK(app::isOwnTakeFile(own));
    for (const char* other :
         {"session.txt", "session.txt.new", "take17.wav", "take00.wav", "v1-take01.wav", "v2-", "", "my take01.wav",
          "v2-notes.txt", "v-3-take01.wav", "take01-guitar.wav", "arr12.wav", "arr000.wav", "take000001.wav"})
        CHECK(! app::isOwnTakeFile(other));
    CHECK(app::sessionFolderName(7) == "0007");
    CHECK(app::sessionNumber("0007") == 7);
    CHECK(app::sessionNumber("abc") == 0);
    CHECK(app::sessionNumber("007") == 0);
    CHECK(app::sessionNumber("0000") == 0);
}

void text()
{
    const std::vector<app::SavedPad> pads{pad(0), pad(4), pad(15)};
    const auto back = app::parseSession(app::sessionText(pads));
    CHECK(back.format == app::kPlainSessionFormat);
    CHECK(back.pads == pads);

    // A pad without its file, beats or tempo is left out, an unknown line is skipped
    auto t = app::sessionText({pad(1), pad(2), pad(3)});
    t += "pad.3.frames_per_beat=0\npad.4.file=\npad.9.level=0\nlater=1\npad.17.file=x.wav\n";
    const auto some = app::parseSession(t);
    CHECK(some.pads.size() == 1 && some.pads[0] == pad(1));
    CHECK(app::parseSession("pad.1.file=take01.wav\npad.1.beats=4\n").format == 0); // no format line
    // A session saved before WARP: its takes on REPITCH
    const auto old = app::parseSession("format=1\npad.1.file=take01.wav\npad.1.beats=4\n"
                                       "pad.1.frames_per_beat=22050\n");
    CHECK(old.pads.size() == 1 && old.pads[0].controls.warp == engine::TakeWarp{});
    CHECK(! old.pads[0].controls.groove.on());
    for (const char* bad : {"5 0 0 0 0", "1 0 0 0 16", "1 0 0 0", "1 0 0 0 0 0", "1 0 0 0 x"})
    {
        const auto p = app::parseSession("format=1\npad.1.file=take01.wav\npad.1.beats=4\n"
                                         "pad.1.frames_per_beat=22050\npad.1.groove=" +
                                         std::string(bad) + "\n");
        CHECK(p.pads.size() == 1 && p.pads[0].controls.groove == engine::Groove{});
    }
    // A damaged setting is at its default, and the take and its other settings stay
    auto kept = pad(1);
    kept.controls = {};
    kept.controls.level10 = -35;
    const auto damaged = app::parseSession("format=1\npad.2.file=take02.wav\npad.2.beats=4\n"
                                           "pad.2.frames_per_beat=22050\npad.2.level=-35\npad.2.marker=3\n"
                                           "pad.2.warp=2\npad.2.slice_gap=x\npad.2.pitch=-2147483648\n"
                                           "pad.2.count_beats=-1\npad.2.deck=?\n");
    CHECK(damaged.pads.size() == 1 && damaged.pads[0].controls == kept.controls && damaged.pads[0].countBeats == 0);
    // STEP: kept with the take, left out while it follows MARKER, and a size it does not have is none
    auto stepped = pad(1);
    stepped.controls.stepQuarters = 0;
    CHECK(app::sessionText({stepped}).find(".step=") == std::string::npos);
    const auto oddStep = app::parseSession(app::sessionText({stepped}) + "pad.2.step=3\n");
    CHECK(oddStep.pads.size() == 1 && oddStep.pads[0] == stepped);
    stepped.controls.stepQuarters = 4;
    CHECK(app::parseSession(app::sessionText({stepped})).pads == std::vector{stepped});
    // An effect of a later version: the pad keeps its take, without it
    const auto later = app::parseSession(app::sessionText({pad(1)}) + "pad.2.fx1=granular 1 2 3 4 5\n");
    CHECK(later.pads.size() == 1 && later.pads[0].controls.fx[0] == engine::FxSlot{});
    auto escape = pad(0);
    escape.file = "../x.wav";
    CHECK(app::parseSession(app::sessionText({escape})).pads.empty());
}

void snapshots()
{
    auto held = pad(3);
    held.file = "snap01-take04.wav";
    const std::vector<app::SavedSnapshot> snaps{{0, 0x9, {pad(0), held}, {32, 24}}, {15, 0, {}, {}}};
    const auto back = app::parseSession(app::sessionText({pad(0)}, snaps));
    CHECK(back.pads.size() == 1 && back.pads[0] == pad(0));
    CHECK(back.snapshots == snaps);
    // A loop there cannot be is none, and the snapshot stays
    for (const char* bad : {"", "32", "33 0", "3 0", "136 0", "32 97", "32 -1", "0 4", "a b", "32 0 0"})
    {
        const auto s = app::parseSession("format=1\nsnapshot.1.main=1\nsnapshot.1.loop=" + std::string(bad) + "\n");
        CHECK(s.whole && s.snapshots.size() == 1 && ! s.snapshots[0].loop.on());
    }

    // A snapshot without its main line is not one, nor one out of range
    const auto some = app::parseSession(app::sessionText({pad(0)}) + "snapshot.2.pad.1.file=take01.wav\nsnapshot." +
                                        std::to_string(app::kSnapshots + 1) + ".main=1\n");
    CHECK(some.snapshots.empty() && some.pads.size() == 1);

    // 16 pads and every snapshot full, every title as long as a deck's and all escaped, fit what a load reads
    auto full = pad(0);
    full.source.title = std::string(300, '#');
    full.name = std::string(app::kLongestTakeName, 'n');
    std::vector<app::SavedPad> pads;
    for (int n = 0; n < 16; ++n)
    {
        full.pad = n;
        pads.push_back(full);
    }
    std::vector<app::SavedSnapshot> all;
    for (int s = 0; s < app::kSnapshots; ++s)
        all.push_back({s, 0xffff, pads});
    const auto text = app::sessionText(pads, all);
    CHECK(text.size() < app::kSessionTextBytes / 2);
    CHECK(app::parseSession(text).snapshots == all);
}

// The levels of a take's stems come back. Damaged ones are full, and a take at full has no line of them.
void stemLevels()
{
    auto p = pad(0);
    p.split = true;
    CHECK(app::sessionText({p}, {}).find("stem_levels") == std::string::npos);
    p.controls.stems = 7;
    p.controls.stemLevels = {-15, 0, -200, -380};
    auto text = app::sessionText({p}, {});
    CHECK(app::parseSession(text).pads == std::vector{p});
    const auto at = text.find("-15 0 -200 -380");
    CHECK(at != std::string::npos);
    for (const char* bad : {"-15 0 -200", "-15 0 -200 -400", "10 0 0 0", "0 0 0 0 0", "x", ""})
    {
        auto damaged = text;
        damaged.replace(at, 15, bad);
        const auto back = app::parseSession(damaged);
        CHECK(back.pads.size() == 1 && back.pads[0].controls.stemLevels == engine::StemLevels{} &&
              back.pads[0].controls.stems == 7);
    }
}

// The arrangement's takes and changes come back as they were, one that lost its take is left out, and the list skips it
void arrangement()
{
    app::SavedArrangement a{16, true, {pad(0), pad(1)}, {}};
    app::Arrangement::Event e{0, 3, 1, true, {}, 8, false};
    a.events.push_back(e);
    e.beat = 6.125;
    e.on = false;
    e.controls.level10 = -30;
    e.controls.stems = 5;
    e.controls.stemLevels = {-60, 0, -395, 0};
    e.controls.warp.mode = engine::Warp::Slice;
    a.events.push_back(e);
    e.beat = 8;
    e.on = e.restart = true;
    a.events.push_back(e);
    const auto text = app::sessionText({pad(0)}, {}, "x", a);
    const auto back = app::parseSession(text);
    CHECK(back.whole && back.arrangement == a);
    CHECK(app::describeSession(text).takes == 1);
    const auto lost = app::parseSession(text + "arrangement.event=2|1|9|1\n");
    CHECK(! lost.whole && lost.arrangement == a);

    // An older Rephrase must refuse it, as saving it there would lose the arrangement
    CHECK(back.format == app::kArrangedSessionFormat && app::kArrangedSessionFormat > app::kPlainSessionFormat);
    CHECK(app::parseSession(app::sessionText({pad(0)}, {})).format == app::kPlainSessionFormat);
    // And one with a shared take, which it would leave out, wherever that is
    auto sharing = pad(1);
    sharing.file = app::sharedTakeFile(12);
    auto arranged = a;
    arranged.takes.back().file = app::sharedTakeFile(3);
    for (const auto& t : {app::sessionText({pad(0), sharing}), app::sessionText({pad(0)}, {{2, 0, {sharing}, {}}}),
                          app::sessionText({sharing}, {}, "x", arranged)})
    {
        const auto read = app::parseSession(t);
        CHECK(read.whole && read.format == app::kSessionFormat && app::kSessionFormat > app::kArrangedSessionFormat);
        CHECK(app::sharedTakesOf(t).value_or(std::set<int>{}).contains(t.find("name=x") != std::string::npos ? 3 : 12));
        for (std::size_t cut = 0; cut + 1 < t.size(); ++cut) // names may be missing
            CHECK(! app::sharedTakesOf(t.substr(0, cut)));
    }
    CHECK(app::sharedTakesOf(app::sessionText({pad(0)})) == std::set<int>{});
    CHECK(! app::sharedTakesOf("format=4\n") && ! app::sharedTakesOf("") &&
          ! app::sharedTakesOf("format=3\npad.1.file=takes/other.wav\nend=1\n"));
    const auto past = app::parseSession(text + "arrangement.event=16|1|1|1\n");
    CHECK(! past.whole && past.arrangement == a);
    for (const char* beats : {"0.0001", "6", "-4", "nan", "1e300"}) // damaged: no arrangement, the pads still there
    {
        const auto bad = app::parseSession(text + "arrangement.beats=" + beats + "\n");
        CHECK(! bad.whole && bad.arrangement.events.empty() && bad.pads.size() == 1);
    }
}

// A name is kept whatever its characters, changed in place, and an older file without one takes one
void described()
{
    auto a = pad(0), b = pad(3), c = pad(5);
    a.source.title = "Faded";
    b.source.title = "Faded";
    c.source.title.clear();
    const auto text = app::sessionText({a, b, c}, {{2, 1, {pad(7)}}}, " Friday #1 ");
    CHECK(app::parseSession(text).name == " Friday #1 ");
    const app::SessionInfo want{" Friday #1 ", {"Faded", c.name}, 3};
    CHECK(app::describeSession(text) == want);

    const auto renamed = app::renamedSession(text, "50% = half");
    CHECK(app::parseSession(renamed).name == "50% = half" &&
          app::parseSession(renamed).pads == app::parseSession(text).pads);
    CHECK(app::parseSession(renamed).snapshots == app::parseSession(text).snapshots);
    CHECK(app::renamedSession(renamed, " Friday #1 ") == text);
    CHECK(app::parseSession(app::renamedSession(text, "")).name.empty());

    auto old = text;
    old.erase(old.find("name="), old.find('\n', old.find("name=")) - old.find("name=") + 1);
    CHECK(app::parseSession(old).name.empty() && app::parseSession(old).pads.size() == 3);
    CHECK(app::parseSession(app::renamedSession(old, "Late")).name == "Late");
    CHECK(app::describeSession("not a session").takes == 0);
}

void wav()
{
    std::vector<float> frames;
    for (int i = 0; i < 2 * 1000; ++i)
        frames.push_back(static_cast<float>(i) / 3000.0f - 0.25f);
    const auto bytes = app::wavBytes(frames.data(), 1000, 44100);
    CHECK(bytes.size() == 44 + 8000);
    std::vector<float> back;
    std::uint32_t rate = 0;
    const auto* b = reinterpret_cast<const std::byte*>(bytes.data());
    CHECK(app::readWav({b, bytes.size()}, back, rate));
    CHECK(rate == 44100 && back == frames);
    CHECK(! app::readWav({b, 40}, back, rate)); // cut short
    auto mono = bytes;
    mono[22] = 1; // one channel
    CHECK(! app::readWav({reinterpret_cast<const std::byte*>(mono.data()), mono.size()}, back, rate));
    auto pcm = bytes;
    pcm[20] = 1; // whole numbers of 32 bits
    CHECK(app::readWav(std::as_bytes(std::span(pcm)), back, rate) && back.size() == frames.size());
    pcm[20] = 2; // a compressed kind
    CHECK(! app::readWav(std::as_bytes(std::span(pcm)), back, rate));
}

// Files of other programs: 16 and 24 bits, and a format given as extensible
void wholeNumbers()
{
    std::vector<float> back;
    std::uint32_t rate = 0;
    const std::vector<float> half{0.5f, -0.5f, -1.0f, 0.0f};
    auto deep = app::mixHeader(2, 48000);
    deep.append({'\0', '\0', '\x40', '\0', '\0', '\xc0', '\0', '\0', '\x80', '\0', '\0', '\0'});
    CHECK(app::readWav(std::as_bytes(std::span(deep)), back, rate) && rate == 48000 && back == half);
    CHECK(! app::readWav(std::as_bytes(std::span(deep)).first(deep.size() - 1), back, rate)); // cut short

    auto extensible = deep;
    extensible.replace(16, 4, std::string{'\x28', '\0', '\0', '\0'}); // a format of 40 bytes
    extensible.replace(20, 2, "\xfe\xff");
    extensible.insert(36, std::string(8, '\0') + '\x01' + std::string(15, '\0'));
    CHECK(app::readWav(std::as_bytes(std::span(extensible)), back, rate) && back == half);

    auto plain = app::mixHeader(2, 44100);
    plain[32] = 4;  // bytes a frame
    plain[34] = 16; // bits
    plain[40] = 8;  // bytes of audio
    plain.append({'\0', '\x40', '\0', '\xc0', '\0', '\x80', '\0', '\0'});
    CHECK(app::readWav(std::as_bytes(std::span(plain)), back, rate) && rate == 44100 && back == half);
}
} // namespace

int main()
{
    names();
    text();
    snapshots();
    stemLevels();
    arrangement();
    described();
    wav();
    wholeNumbers();
    if (failures == 0)
        std::printf("session_file_test: ok\n");
    return failures == 0 ? 0 : 1;
}
