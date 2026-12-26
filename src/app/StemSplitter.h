// Takes split into their stems by stemd, the stems' service on a computer of the same network
// (github.com/commit-collective/djs1000-stems). The unit sends the take as a WAV file and gets a WAV file back for
// each stem, over TCP on a thread of its own (Role::Stems), as a split takes seconds to minutes. One take is split at
// a time, the others wait their turn. The UI thread hands them over and reads how far it is and what became of them.
//
// A take can also be sent ahead of time, for the service to split and keep. It is sent slowly, only when nothing else
// is asked for. split() is the same either way: the service knows the file again and answers with the stems it kept, or
// splits it then. forget() lets it free the stems of a take that is gone.
//
// The exchange, its numbers big-endian. The unit sends "DJST", a version (1), the number of stems, the token and the
// take's name (each 2 bytes of length, then UTF-8), then the file (4 bytes of length). The answers are records of a
// letter and what follows it: P and a text (how far it is, every few seconds), S with a name and a file (a stem), E
// and a text (refused), D (done). Version 2 is the same request for a take to split ahead, answered with K and its key.
// With 0 stems and no file it frees the take whose key is in the name's place.
#pragma once

#include "app/AudioPool.h"
#include "base/os/Thread.h"
#include "base/os/Udp.h"
#include "base/threads/ThreadMap.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace app
{
// Where the service is, from the settings stems_host ("192.168.1.20" or "192.168.1.20:4790") and stems_token
struct StemService
{
    static constexpr std::uint16_t kPort = 4790;
    base::os::Ipv4 address;
    std::uint16_t port = kPort;
    std::string token;
    static std::optional<StemService> parse(std::string_view host, std::string token);
};

// How far a split is, from a text of the service such as "separating, 42%, 12 s": the number just before the "%", or
// -1 when it has none
int splitPercent(std::string_view text) noexcept;

class StemSplitter
{
public:
    static constexpr int kMaxSeconds = 64; // the longest take the service splits
    static constexpr char kNoMemory[] = "NOT ENOUGH MEMORY FOR THE STEMS";

    struct Job
    {
        AudioPool::Handle asset;
        // The asset's audio, stereo. Whoever hands it over holds the asset until the result is read.
        const float* frames = nullptr;
        std::uint32_t length = 0, rate = 0;
        std::string name;
    };
    struct Result
    {
        AudioPool::Handle asset;
        std::unique_ptr<float[]> stems; // engine::kStemChannels a frame, nullptr when it failed
        std::string error;              // why, to show
        bool ahead = false;             // of sendAhead(): it brings no stems, and without an error it is kept there
        bool noMemory = false;          // the worker's word for kNoMemory: it has no memory for the text either
    };
    struct Progress
    {
        AudioPool::Handle asset; // none when nothing is being split
        int percent = -1;        // -1: not said yet
    };

    StemSplitter(const base::threads::ThreadMap& map, std::optional<StemService> service);
    // Gives up on what is being split
    ~StemSplitter();
    StemSplitter(const StemSplitter&) = delete;
    StemSplitter& operator=(const StemSplitter&) = delete;

    bool available() const noexcept { return service_.has_value() && threaded_; }
    void split(Job job);
    // Has the service split a take before its stems are asked for. Its result says when the asset may go.
    void sendAhead(Job job);
    // The asset of a take sent ahead is gone
    void forget(AudioPool::Handle asset);
    Progress progress();
    bool popResult(Result& out);

private:
    void run(const StemService& service);
    Result perform(const StemService& service, const Job& job);
    Result keep(const StemService& service, const Job& job);
    void free(const StemService& service, AudioPool::Handle asset);
    void finish(Result r); // with mutex_ held. It never allocates

    const std::optional<StemService> service_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;                // asked for, done first
    std::deque<Job> ahead_;               // to send ahead
    std::vector<AudioPool::Handle> gone_; // to forget
    // The service's key for each take it keeps, only for the worker
    std::vector<std::pair<AudioPool::Handle, std::string>> keys_;
    std::string noAhead_; // why the service takes nothing ahead, once it said so. Also only for the worker
    // Each job's place for its result is made with the job, so that the worker can always hand one over
    std::list<Result> places_, results_;
    Progress progress_;
    std::atomic<bool> stop_{false};
    base::os::Thread thread_;
    bool threaded_ = false;
};
} // namespace app
