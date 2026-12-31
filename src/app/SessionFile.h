// A saved session on the stick: a folder per session under <data>/sessions, numbered 0001, 0002 and on, with
//
//   session.txt   the pads' settings, key=value lines as in rephrase.conf: pad.<n>.<field>=<value>, and the
//                 snapshots': snapshot.<s>.main=<pads on MAIN, one bit each> and snapshot.<s>.pad.<n>.<field>=<value>,
//                 with snapshot.<s>.loop=<length> <start> for a loop on MAIN, in eighths of a beat
//                 The arrangement's: arrangement.beats, .loop, .pad.<n>.<field> for its take <n> and a line
//                 arrangement.event=<beat>|<pad>|<take>|<on MAIN>|<field>=<value>... for each change of a pad
//
// and the takes of all the sessions in <data>/sessions/takes, each written once however many sessions have it:
//
//   take000001.wav  a take, 32-bit float stereo at the engine's rate. A session names it takes/take000001.wav.
//   take000001-drums.wav, -bass, -vocals, -other  the stems of a take that is split, in the same format
//
// A take's file is never written over. A changed take gets a new number, so every session on the stick stays whole
// while another is saved. A file goes when no session names it.
//
// Before v0.18.0 a session kept its takes in its own folder: takeNN.wav for pad NN, snapSS-takeNN.wav for a take only
// snapshots hold, arrNNN.wav for one only the arrangement holds, each with v2- and on before it once saved over. Such
// a session is read as it is, and a save over it leaves the files it still uses there.
//
// This file makes and reads their contents. Writing and reading the stick is FileWriter's and the caller's. Plain
// code, tested on the host (tests/session_file_test.cpp).
#pragma once

#include "app/Arrangement.h"
#include "app/TakeName.h"
#include "engine/Looper.h"
#include "engine/TakeVoice.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace app
{
inline constexpr char kSessionsFolder[] = "sessions";
inline constexpr char kSessionText[] = "session.txt";
inline constexpr std::uint32_t kMixFrameBytes = 6;
inline constexpr int kSessionDigits = 4; // a session's folder name: its number, 0001 to 9999
inline constexpr int kSessionsMax = 9999;
// The most of a session.txt read: 16 pads, every snapshot full and a full arrangement, with long titles, take less than
// half of it
inline constexpr std::size_t kSessionTextBytes = 16 * 1024 * 1024;
// session.txt's `format`: the newest read, raised when a reader of an older one would err. A session is written as the
// oldest that has what it needs: shared takes, an arrangement, or neither.
inline constexpr int kSessionFormat = 3;
inline constexpr int kArrangedSessionFormat = 2;
inline constexpr int kPlainSessionFormat = 1;
inline constexpr char kTakesFolder[] = "takes";  // the shared ones', beside the sessions' folders
inline constexpr double kArrangementBeats = 1e6; // the longest arrangement read, days of it

// A pad as session.txt keeps it
struct SavedPad
{
    int pad = 0;      // 0 to 15
    std::string file; // in the session's folder, or a shared one's: takes/take000001.wav
    std::string name;
    TakeSource source;
    int cutBeats = 0;
    double cutFramesPerBeat = 0;
    engine::TakeControls controls{};
    int countBeats = 0; // the beats the knobs were set in, 0 for its cut beats
    bool split = false; // its stems are beside its file
    bool operator==(const SavedPad&) const = default;
};

// A snapshot as session.txt keeps it
struct SavedSnapshot
{
    int index = 0;          // from 0, under kSnapshots
    std::uint32_t main = 0; // the pads on MAIN, one bit each
    std::vector<SavedPad> pads;
    engine::LoopSpec loop{}; // MAIN's
    bool operator==(const SavedSnapshot&) const = default;
};
// The arrangement as session.txt keeps it, its takes' `pad` their place
struct SavedArrangement
{
    double beats = 0; // 0: none
    bool loop = false;
    std::vector<SavedPad> takes;
    std::vector<Arrangement::Event> events;
    bool operator==(const SavedArrangement&) const = default;
};
struct SavedSession
{
    int format = 0; // 0: not a session file
    std::string name;
    std::vector<SavedPad> pads;
    std::vector<SavedSnapshot> snapshots;
    SavedArrangement arrangement;
    bool whole = true; // no pad, snapshot or change it names was left out
};

// What tells a session apart in a list
struct SessionInfo
{
    std::string name;                // given by the DJ, empty for none
    std::vector<std::string> titles; // its takes' tracks, each once, in the order of the pads
    int takes = 0;                   // on its pads
    bool operator==(const SessionInfo&) const = default;
};

// The shared take numbered `number`, from 1, as a session names it: takes/take000001.wav
std::string sharedTakeFile(int number);
// Whether `file` is such a name
bool isSharedTake(std::string_view file);
// The number of the shared take whose file, stem or half-written file `file` is, 0 for any other. The stick may give
// names in capitals.
int sharedTakeNumber(std::string_view file);
// The numbers of the shared takes a session.txt names, or nothing when it cannot be told: a newer Rephrase's, or
// damaged
std::optional<std::set<int>> sharedTakesOf(std::string_view text);
// The file name of stem `stem` of the take in `file`: take01-drums.wav
std::string stemFileName(const std::string& file, int stem);
// Whether a file of a session's own folder is a take's, a stem's, or what a failed write left of one
bool isOwnTakeFile(std::string_view name);
// Whether two names are the same file's on the stick, which may give them in capitals
bool sameFileName(std::string_view a, std::string_view b);
// Whether a file is a session's text, whose name the stick may give in capitals too
bool isSessionText(std::string_view name);
// A session's folder name: 0001 to 9999
std::string sessionFolderName(int number);
// The number of a session's folder name, 0 when it is not one
int sessionNumber(std::string_view folder);

std::string sessionText(const std::vector<SavedPad>& pads, const std::vector<SavedSnapshot>& snapshots = {},
                        std::string_view name = {}, const SavedArrangement& arrangement = {});
// The name, pads, snapshots and arrangement of a session.txt. A line it does not know is skipped, a setting out of its
// range is at its default, and a pad without its file, its beats or their tempo is left out.
SavedSession parseSession(std::string_view text);
// The same session.txt with another name, empty for none
std::string renamedSession(std::string_view text, std::string_view name);
SessionInfo sessionInfo(std::string name, const std::vector<SavedPad>& pads);
// The same from a session.txt, its snapshots and arrangement skipped
SessionInfo describeSession(std::string_view text);

// A WAV file of `frames` stereo frames, interleaved
std::string wavBytes(const float* interleaved, std::uint32_t frames, std::uint32_t rate);
std::uint64_t wavSize(std::uint32_t frames) noexcept; // how many bytes that is
// What comes before the samples of a 24-bit one, kMixFrameBytes a frame
std::string mixHeader(std::uint32_t frames, std::uint32_t rate);
// Where the samples of a WAV file as wavBytes makes it are in `bytes`, empty when it is not one
std::span<const std::byte> wavSamples(std::span<const std::byte> bytes, std::uint32_t& rate);
// Its stereo frames, interleaved, or false when it is not one
bool readWav(std::span<const std::byte> bytes, std::vector<float>& interleaved, std::uint32_t& rate);
} // namespace app
