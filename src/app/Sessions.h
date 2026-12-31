// The saved sessions on the stick (app/SessionFile.h has the files): the list PROJECT shows, saving the pads as a new
// session and loading one back. The stick is read and written by the file thread (app/FileWriter.h), one file at a
// time, so the frame loop never waits and only one take's audio is copied at once.
//
// A save writes each take once, the pads' and those only the snapshots hold. It holds a reference to each take's
// asset until its file is made, so an undo or a delete meanwhile does not take the audio away. A load puts each take
// in the pool and holds the session, its pads and snapshots, until Home takes it as an undo step. The stems of a split
// take are files of their own after it. When one cannot be read, its take is loaded without them.
//
// The files saved or loaded in this run are remembered with the asset each came from. As an asset never changes, a
// save names those files again and writes only the other takes, whichever session the files were made for. A file no
// session names any more is deleted after a save or a delete, once every session.txt has been read. When one cannot
// be, all the files stay.
// UI thread.
#pragma once

#include "app/AudioPool.h"
#include "app/FileWriter.h"
#include "app/History.h"
#include "app/SessionFile.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace app
{
// A session read back: the pads and the snapshots, each pad holding a reference to its take's asset
struct LoadedSession
{
    Session pads{};
    Snapshots snapshots{};
    Arrangement arrangement{}; // no events: none
};

class Sessions
{
public:
    // `folder`: where the sessions' folders are, empty when there is no stick to keep them on
    Sessions(std::string folder, FileWriter& files, AudioPool& pool, std::uint32_t rate);
    std::uint32_t rate() const noexcept { return rate_; }
    Sessions(const Sessions&) = delete;
    Sessions& operator=(const Sessions&) = delete;
    ~Sessions();

    bool available() const noexcept { return ! folder_.empty(); }
    // Reads the list again
    void refresh();
    // The number a new session is saved under
    int nextNumber() const noexcept;
    // The saved sessions' numbers, once listed: the last used first, then those never used here, newest first
    const std::vector<int>& numbers() const noexcept { return numbers_; }
    bool listed() const noexcept { return listed_; }
    bool listFailed() const noexcept { return listFailed_; }
    // Something is being written to the stick or deleted from it: no quit and no standby until it is done
    bool writing() const noexcept
    {
        return state_ == State::Saving || state_ == State::Removing || state_ == State::Renaming;
    }
    bool busy() const noexcept { return state_ != State::Idle || loaded_.has_value(); }
    // What is going on, for the page: "SAVING 3/8", "LOADING 2/5", empty when idle
    std::string progress() const;

    // What session `number` holds, null until it is read: one session.txt at a time, in their order, when nothing
    // else goes on. One that could not be read stays null, and is tried again when the list is read again.
    const SessionInfo* info(int number) const;
    bool infoFailed(int number) const { return unread_.count(number) != 0; }
    // Reads what session `number` holds before the others'
    void infoFirst(int number) noexcept { infoFirst_ = number; }
    // Gives session `number` a name, empty to take its name away. False with a reason in note() when it cannot start.
    bool rename(int number, std::string name);

    // Saves `pads`, `snapshots` and `arrangement`, null for none, as a new session, or over session `over` when it is
    // not 0, which keeps its name. The one saved over stays whole on the stick until the new one is. False with a
    // reason in note() when it cannot start.
    bool save(const Session& pads, const Snapshots& snapshots = {}, int over = 0,
              const Arrangement* arrangement = nullptr);
    // The session saved last, or the one the pads were loaded from last: what SAVE OVER writes. 0 when there is none.
    int current() const noexcept;
    // Deletes session `number` from the stick. False with a reason in note() when it cannot start.
    bool remove(int number);
    // Reads session `number`. Once read, loaded() holds it.
    bool load(int number);

    // Once per frame. `sent`: the engine's command count, for the pool. `freeMemory` lets the oldest undo step go,
    // false when there is none.
    void frame(std::uint32_t sent, const std::function<bool()>& freeMemory);

    // A session read whole: its takes are in the pool, one reference for each pad that has one, the snapshots' and the
    // arrangement's takes too, held here. Their ids are 0.
    const LoadedSession* loaded() const noexcept { return state_ == State::Idle && loaded_ ? &*loaded_ : nullptr; }
    int loadedNumber() const noexcept { return number_; }
    // False when a damaged session.txt left a take of it out, or a take came without its stems
    bool loadedAll() const noexcept { return whole_; }
    // Home has the loaded session on the pads: it is the current one. One with something left out is not, as a save
    // over it would delete that.
    void tookLoaded()
    {
        current_ = whole_ ? number_ : 0;
        use(number_);
    }
    // The pads start empty, as no session's
    void startNew() noexcept { current_ = 0; }
    // Lets go of the loaded session's references, once Home holds its own or gives up
    void dropLoaded(std::uint32_t sent);

    // The session a save has just written whole, once, else 0
    int takeSaved() noexcept { return std::exchange(savedNumber_, 0); }
    // The sessions saved or loaded, the last one first, in this run and, set at the start, in those before
    const std::vector<int>& used() const noexcept { return used_; }
    void setUsed(std::vector<int> numbers);
    // Whether session `number` is on the stick
    bool hasNumber(int number) const noexcept;

    // What became of the last save or load, once: "SAVED SESSION 004" or why not
    std::string takeNote() { return std::exchange(note_, {}); }

private:
    enum class State
    {
        Idle,
        Saving,
        Loading,
        Removing,
        Renaming,
    };
    struct Pending
    {
        std::size_t take; // of takesHere_
        AudioPool::Handle asset;
        int stem = -1; // -1: the take itself
    };
    // A take and the file that holds it, its stems beside it when it is split
    struct TakeFile
    {
        AudioPool::Handle asset;
        std::string file; // as a session names it, empty until it has one
        bool split = false;
        int session = 0; // the one in whose folder it is, 0 for a shared one
    };
    struct StemFile
    {
        std::size_t take; // of takeFiles_
        int stem;
    };
    std::string folderOf(int number) const;
    std::string takesFolder() const { return folder_ + "/" + kTakesFolder; }
    // Where a take's file that session `number` names is, or its stem's
    std::string pathOf(int number, const std::string& file) const
    {
        return (sharedTakeNumber(file) > 0 ? folder_ : folderOf(number)) + "/" + file;
    }
    void use(int number);
    void order();
    void result(FileWriter::Result& r, std::uint32_t sent, const std::function<bool()>& freeMemory);
    void describeNext();
    void described(const FileWriter::Result& r);
    void renamed(const FileWriter::Result& r, std::uint32_t sent);
    void saveNext(std::uint32_t sent);
    struct Listed
    {
        std::string name;
        std::uint64_t bytes;
    };
    void saveStep(const FileWriter::Result& r, std::uint32_t sent);
    void removeStep(const FileWriter::Result& r, std::uint32_t sent);
    // The shared takes on the stick, as listed
    void sharedListed(const FileWriter::Result& listing);
    // The files of the session saved over, as listed. False when they are not a session's.
    bool ownListed(const FileWriter::Result& listing);
    // Gives each take the file it has on the stick already, or a new one to write
    void nameTakes(std::uint32_t sent);
    void writeNext(std::uint32_t sent);
    void savedWhole();
    // Notes that `file`, named by session `number`, holds the take
    void remember(AudioPool::Handle asset, std::string file, bool split, int number);
    // Deletes the shared takes no session names. False when there is nothing to do, or a session is not known.
    bool removeUnused();
    // Whether `files` has every file of the take, each of the size it was written with
    bool allThere(const TakeFile& take, const std::vector<Listed>& files) const;
    void loadNext();
    void loadedTake(FileWriter::Result& r, std::uint32_t sent, const std::function<bool()>& freeMemory);
    void loadedStem(FileWriter::Result& r, std::uint32_t sent, const std::function<bool()>& freeMemory);
    // Reads the next file, or ends the load after the last
    void loadOn(std::uint32_t sent);
    std::size_t filesToLoad() const noexcept { return takeFiles_.size() + stemFiles_.size(); }
    void loadedWhole(std::uint32_t sent);
    void stop(std::string note, std::uint32_t sent);

    std::string folder_;
    FileWriter& files_;
    AudioPool& pool_;
    std::uint32_t rate_;
    std::vector<int> numbers_, used_;
    std::map<int, SessionInfo> infos_; // by number, those read, saved or loaded
    // The shared takes each of those names, nothing for one that cannot be told
    std::map<int, std::optional<std::set<int>>> uses_;
    std::set<int> unread_;      // those whose session.txt could not be read, until the list is read again
    int describing_ = 0;        // the session whose session.txt is being read for it, 0 for none
    int infoFirst_ = 0;         // the one to read before the others, 0 for none
    bool allDescribed_ = false; // nothing left to read since the list was
    std::string name_;          // the name of the session being saved, loaded or renamed
    bool listed_ = false;
    int tried_ = 0;           // the last number a save took: a failed one may have left its folder
    bool listFailed_ = false; // no save then: its number could be one already there
    State state_ = State::Idle;
    int number_ = 0, current_ = 0;
    int savedNumber_ = 0; // for takeSaved()
    bool whole_ = true;   // the loaded session has all its takes
    // Where a save is, or a delete, which has the last two after its session's folder is gone
    enum class Step
    {
        ListingOwn,   // the folder of the session saved over
        ListingTakes, // the shared ones
        Writing,
        CleaningOwn,    // the takes the session saved over had in its folder
        CleaningShared, // the shared ones no session names any more
        Undoing,        // a take could not be written: the new ones go, the old session stays
    };
    Step step_ = Step::Writing;
    bool over_ = false;               // the save is over a session
    std::vector<Listed> own_;         // take files in the folder of the session saved over
    std::vector<Listed> shared_;      // the shared takes' files, named as a session does
    int lastShared_ = 0;              // the highest number given to one in this run: none is given twice
    bool waiting_ = false;            // a file job is on the file thread
    std::vector<Pending> pending_;    // the files to write
    std::vector<TakeFile> takesHere_; // every take of the session being saved
    std::vector<TakeFile> onStick_;   // the takes saved or loaded in this run. No reference is held.
    std::size_t next_ = 0;            // the next of pending_, or of takeFiles_ then stemFiles_
    std::vector<SavedPad> saved_;
    std::vector<SavedSnapshot> savedSnapshots_;
    SavedArrangement savedArrangement_;
    std::optional<std::set<int>> usesHere_;    // the shared takes the session being saved names
    std::vector<std::string> takeFiles_;       // a load's take files, each once, read in turn
    std::vector<AudioPool::Handle> takesRead_; // theirs as they are read, one reference each
    std::vector<StemFile> stemFiles_;          // read after the takes, every stem of a take in turn
    std::unique_ptr<float[]> stemsRead_;       // the stems read so far of the take being read
    std::optional<LoadedSession> loaded_;
    std::vector<float> frames_; // a take or a stem as it is read
    std::string note_;
};
} // namespace app
