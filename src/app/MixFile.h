// The arrangement as a WAV file on the stick: 24-bit stereo at the engine's rate, cut on its first and its last beat.
// It takes the engine's blocks as they play (engine/MixBlock.h) and hands them to the file thread a second at a time.
// The file has its name only once it is whole. One that is given up is deleted.
//
// UI thread. Plain code, tested on the host (tests/mix_file_test.cpp).
#pragma once

#include "app/FileWriter.h"
#include "engine/MixBlock.h"

#include <cstdint>
#include <optional>
#include <string>

namespace app
{
inline constexpr char kArrangementsFolder[] = "arrangements"; // on the stick, beside the sessions' folder

class MixFile
{
public:
    // Files 0001.wav and on in `folder`, empty for nowhere
    MixFile(std::string folder, FileWriter& files, std::uint32_t rate);
    ~MixFile(); // cancels
    MixFile(const MixFile&) = delete;
    MixFile& operator=(const MixFile&) = delete;

    // Whether there is a place to write to
    bool available() const noexcept { return ! folder_.empty(); }
    // From beat `from` of the clock the blocks are given with, `beats` long
    void start(double from, double beats);
    // Takes blocks, from start() until the last beat
    bool running() const noexcept { return state_ == State::Waits || state_ == State::Runs; }
    // The next block. `now` is the clock's beat, right to within two beats: the block's own beat makes it exact.
    void add(const engine::MixBlock& block, double now);
    // Gives it up and deletes what was written. False when it is all there and only its name is missing: it stays.
    bool cancel();
    // How much is there, 0 to 1, or -1 when no file is being made
    float share() const noexcept;

    struct Outcome
    {
        std::string name;  // the file's, when it is whole
        std::string error; // why not, otherwise
    };
    // Once a frame: hands over what waits. Something once the file is whole or given up.
    std::optional<Outcome> update();

private:
    enum class State
    {
        Off,
        Waits, // for its first beat
        Runs,
        Whole,  // every frame is here
        Closes, // the file thread has them all
        Lost,   // a block is missing
        TooLong,
    };
    std::string path() const { return folder_ + "/" + name_; }

    std::string folder_;
    FileWriter& files_;
    std::uint32_t rate_;
    State state_ = State::Off;
    double from_ = 0, beats_ = 0;
    bool placed_ = false;      // the last block's beat is known
    double next_ = 0;          // the clock's beat the next block starts on
    double done_ = 0;          // how many beats are in it
    std::uint64_t frame_ = 0;  // the number of that block's first frame
    std::uint32_t frames_ = 0; // in the file and in waiting_
    std::string waiting_;      // samples the file thread has not been given
    std::string name_;         // empty until the folder was listed
    int listings_ = 0;         // asked for and not answered
    bool begun_ = false;       // the file is there
};
} // namespace app
