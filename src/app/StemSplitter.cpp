#include "app/StemSplitter.h"

#include "app/SessionFile.h"
#include "app/StemAudio.h"

#include "base/os/Tcp.h"
#include "base/threads/Spawn.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <new>
#include <span>
#include <utility>

namespace app
{
namespace
{
using base::os::TcpSocket;

constexpr int kLookUpMs = 100;          // how often a wait looks whether the app quits
constexpr int kConnectMs = 5000;        // for the computer to answer
constexpr int kSilenceMs = 20000;       // the longest the service says nothing
constexpr std::size_t kMaxText = 1024;  // of the exchange, in bytes
constexpr std::size_t kWavHeader = 256; // more than a stem's file has before its audio
constexpr std::uint8_t kVersion = 1;
constexpr std::uint8_t kAheadVersion = 2;
// A take sent ahead goes a piece at a time, about 2 MB a second, to leave the network to the players
constexpr std::size_t kPiece = std::size_t{16} << 10;
constexpr std::chrono::milliseconds kPieceTime{8};

constexpr char kSays[] = "THE STEMS COMPUTER SAYS ";

std::string upper(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
    return s;
}

void put32(std::string& out, std::uint32_t v)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out += static_cast<char>((v >> shift) & 0xFF);
}
void putText(std::string& out, std::string_view text)
{
    text = text.substr(0, kMaxText);
    out += static_cast<char>(text.size() >> 8);
    out += static_cast<char>(text.size() & 0xFF);
    out += text;
}

// One request's connection. The first thing that goes wrong is kept in error(), and every call after it fails.
class Exchange
{
public:
    explicit Exchange(const std::atomic<bool>& stop) : stop_(stop) {}

    bool connect(const StemService& service)
    {
        const std::string nobody = "NO STEMS COMPUTER AT " + service.address.text();
        auto s = TcpSocket::open(service.address, service.port);
        if (! s)
            return fail(nobody);
        socket_ = std::move(s).value();
        return wait(kConnectMs, nobody, [this] { return TcpSocket::Moved{socket_.connected(kLookUpMs)}; }) > 0;
    }
    bool send(std::string_view text)
    {
        auto data = std::as_bytes(std::span(text));
        while (! data.empty())
        {
            const auto n = wait(kSilenceMs, kLost, [&] { return socket_.send(data, kLookUpMs); });
            if (n < 0)
                return false;
            data = data.subspan(static_cast<std::size_t>(n) - 1);
        }
        return true;
    }
    // The request's fields before its file
    bool ask(const StemService& service, std::uint8_t version, int stems, std::string_view name, std::size_t fileSize)
    {
        std::string head = "DJST";
        head += static_cast<char>(version);
        head += static_cast<char>(stems);
        putText(head, service.token);
        putText(head, name);
        put32(head, static_cast<std::uint32_t>(fileSize));
        return send(head);
    }
    bool receive(std::span<std::byte> out)
    {
        while (! out.empty())
        {
            const auto n = wait(kSilenceMs, kLost, [&] { return socket_.receive(out, kLookUpMs); });
            if (n < 0)
                return false;
            out = out.subspan(static_cast<std::size_t>(n) - 1);
        }
        return true;
    }
    // A big-endian number of `bytes` bytes
    bool number(int bytes, std::uint32_t& out)
    {
        std::array<std::byte, 4> b{};
        if (! receive(std::span(b).first(static_cast<std::size_t>(bytes))))
            return false;
        out = 0;
        for (int i = 0; i < bytes; ++i)
            out = out << 8 | std::to_integer<std::uint32_t>(b[static_cast<std::size_t>(i)]);
        return true;
    }
    bool text(std::string& out)
    {
        std::uint32_t n = 0;
        if (! number(2, n))
            return false;
        if (n > kMaxText)
            return fail(kGarbled);
        out.resize(n);
        return receive(std::as_writable_bytes(std::span(out)));
    }
    bool fail(std::string why)
    {
        if (error_.empty())
            error_ = std::move(why);
        return false;
    }
    const std::string& error() const noexcept { return error_; }

    static constexpr char kGarbled[] = "THE STEMS COMPUTER'S ANSWER IS NOT UNDERSTOOD";

private:
    static constexpr char kLost[] = "THE STEMS COMPUTER IS GONE";

    // Tries `io` until it moves something: how many bytes, and one more so that a connection counts, or -1
    template <class F> std::ptrdiff_t wait(int timeoutMs, const std::string& otherwise, F&& io)
    {
        for (int waited = 0; waited < timeoutMs && ! stop_; waited += kLookUpMs)
        {
            const TcpSocket::Moved m = io();
            if (m.io == TcpSocket::Io::Done)
                return static_cast<std::ptrdiff_t>(m.bytes) + 1;
            if (m.io != TcpSocket::Io::Waiting)
                break;
        }
        (void)fail(otherwise);
        return -1;
    }

    const std::atomic<bool>& stop_;
    TcpSocket socket_;
    std::string error_;
};
} // namespace

std::optional<StemService> StemService::parse(std::string_view host, std::string token)
{
    StemService s;
    s.token = std::move(token);
    if (const auto colon = host.find(':'); colon != std::string_view::npos)
    {
        const auto port = host.substr(colon + 1);
        const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), s.port);
        if (error != std::errc{} || end != port.data() + port.size() || s.port == 0)
            return std::nullopt;
        host = host.substr(0, colon);
    }
    const auto address = base::os::Ipv4::parse(host);
    if (! address || address->empty())
        return std::nullopt;
    s.address = *address;
    return s;
}

int splitPercent(std::string_view text) noexcept
{
    const auto sign = text.find('%');
    if (sign == std::string_view::npos)
        return -1;
    auto from = sign;
    while (from > 0 && text[from - 1] >= '0' && text[from - 1] <= '9')
        --from;
    int n = -1;
    (void)std::from_chars(text.data() + from, text.data() + sign, n);
    return n < 0 ? -1 : std::min(n, 100);
}

StemSplitter::StemSplitter(const base::threads::ThreadMap& map, std::optional<StemService> service)
    : service_(std::move(service))
{
    if (! service_)
        return;
    auto t = base::threads::spawn(map, base::threads::Role::Stems, [this, &service = *service_] { run(service); });
    if (t)
    {
        thread_ = std::move(t.value());
        threaded_ = true;
    }
}

StemSplitter::~StemSplitter()
{
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (threaded_)
        thread_.join();
}

void StemSplitter::split(Job job)
{
    {
        const std::lock_guard lock(mutex_);
        // Not sent ahead yet: it need not be any more
        if (const auto at =
                std::find_if(ahead_.begin(), ahead_.end(), [&](const Job& a) { return a.asset == job.asset; });
            at != ahead_.end())
        {
            Result r{at->asset, nullptr, {}};
            r.ahead = true;
            finish(std::move(r));
            ahead_.erase(at);
        }
        places_.emplace_back();
        jobs_.push_back(std::move(job));
    }
    wake_.notify_all();
}

void StemSplitter::sendAhead(Job job)
{
    {
        const std::lock_guard lock(mutex_);
        places_.emplace_back();
        ahead_.push_back(std::move(job));
    }
    wake_.notify_all();
}

void StemSplitter::forget(AudioPool::Handle asset)
{
    {
        const std::lock_guard lock(mutex_);
        gone_.push_back(asset);
    }
    wake_.notify_all();
}

void StemSplitter::finish(Result r)
{
    places_.front() = std::move(r);
    results_.splice(results_.end(), places_, places_.begin());
}

StemSplitter::Progress StemSplitter::progress()
{
    const std::lock_guard lock(mutex_);
    return progress_;
}

bool StemSplitter::popResult(Result& out)
{
    const std::lock_guard lock(mutex_);
    if (results_.empty())
        return false;
    out = std::move(results_.front());
    results_.pop_front();
    if (out.noMemory)
        out.error = kNoMemory;
    return true;
}

void StemSplitter::run(const StemService& service)
{
    std::unique_lock lock(mutex_);
    for (;;)
    {
        wake_.wait(lock, [this] { return stop_ || ! jobs_.empty() || ! ahead_.empty() || ! gone_.empty(); });
        if (stop_)
            return;
        const bool ahead = jobs_.empty();
        if (ahead && ! gone_.empty())
        {
            const auto asset = gone_.back();
            gone_.pop_back();
            lock.unlock();
            free(service, asset);
            lock.lock();
            continue;
        }
        auto& queue = ahead ? ahead_ : jobs_;
        const Job job = std::move(queue.front());
        queue.pop_front();
        if (! ahead)
            progress_ = {job.asset, -1};
        lock.unlock();
        Result r{job.asset, nullptr, {}};
        try
        {
            r = ahead ? keep(service, job) : perform(service, job);
        }
        catch (const std::bad_alloc&) // the take plays on whole. Nothing from here on allocates
        {
            r.noMemory = true;
        }
        r.ahead = ahead;
        if (r.stems != nullptr) // the service freed them once they were sent
            std::erase_if(keys_, [&](const auto& k) { return k.first == job.asset; });
        lock.lock();
        progress_ = {};
        finish(std::move(r));
    }
}

// Sends the take ahead, and remembers the key it is kept under
StemSplitter::Result StemSplitter::keep(const StemService& service, const Job& job)
{
    Result r{job.asset, nullptr, noAhead_};
    if (! noAhead_.empty())
        return r;
    Exchange x(stop_);
    const auto sent = [&]
    {
        if (! x.connect(service))
            return false;
        const std::string file = wavBytes(job.frames, job.length, job.rate);
        if (! x.ask(service, kAheadVersion, engine::kStems, job.name, file.size()))
            return false;
        for (std::size_t at = 0; at < file.size(); at += kPiece)
        {
            if (! x.send(std::string_view(file).substr(at, kPiece)))
                return false;
            std::unique_lock lock(mutex_); // a take that is asked for does not wait for this one's pauses
            wake_.wait_for(lock, kPieceTime, [this] { return stop_ || ! jobs_.empty(); });
        }
        return true;
    };
    std::uint32_t kind = 0;
    std::string text;
    if (sent() && x.number(1, kind) && (kind == 'K' || kind == 'E' || x.fail(Exchange::kGarbled)) && x.text(text))
    {
        if (kind == 'K')
            keys_.emplace_back(job.asset, std::move(text));
        else if (text.starts_with("not understood")) // from before it could split ahead
            r.error = noAhead_ = "UPDATE STEMD TO SPLIT TAKES AHEAD";
        else if (text.starts_with("not split ahead"))
            r.error = noAhead_ = "STEMD IS SET NOT TO SPLIT AHEAD";
        else
            r.error = kSays + upper(text);
    }
    if (r.error.empty())
        r.error = x.error();
    return r;
}

// Has the service free a take that is gone. When it is not there, it frees it by itself later.
void StemSplitter::free(const StemService& service, AudioPool::Handle asset)
{
    const auto at = std::find_if(keys_.begin(), keys_.end(), [&](const auto& k) { return k.first == asset; });
    if (at == keys_.end())
        return;
    const std::string key = std::move(at->second);
    keys_.erase(at);
    Exchange x(stop_);
    std::uint32_t done = 0;
    if (x.connect(service))
    {
        if (x.ask(service, kAheadVersion, 0, key, 0))
            (void)x.number(1, done);
        return;
    }
    const std::lock_guard lock(mutex_); // nobody there: the others need not wait for it in turn
    gone_.clear();
}

StemSplitter::Result StemSplitter::perform(const StemService& service, const Job& job)
{
    Result r{job.asset, nullptr, {}};
    Exchange x(stop_);
    const auto refused = [&]
    {
        r.error = x.error();
        return std::move(r);
    };
    if (! x.connect(service))
        return refused();
    {
        const std::string file = wavBytes(job.frames, job.length, job.rate);
        if (! x.ask(service, kVersion, engine::kStems, job.name, file.size()) || ! x.send(file))
            return refused();
    }
    auto stems = makeStems(job.length);
    if (stems == nullptr)
    {
        r.noMemory = true;
        return r;
    }
    const std::size_t largest = std::size_t{2} * sizeof(float) * job.length + kWavHeader;
    unsigned got = 0; // a bit for each stem that came
    for (;;)
    {
        std::uint32_t kind = 0;
        std::string text;
        if (! x.number(1, kind))
            return refused();
        if (kind == 'D')
            break;
        if ((kind != 'P' && kind != 'S' && kind != 'E') || ! x.text(text))
        {
            (void)x.fail(Exchange::kGarbled);
            return refused();
        }
        if (kind == 'E')
        {
            r.error = kSays + upper(text);
            return r;
        }
        if (kind == 'P')
        {
            if (const int percent = splitPercent(text); percent >= 0)
            {
                const std::lock_guard lock(mutex_);
                progress_.percent = percent;
            }
            continue;
        }
        std::uint32_t size = 0, rate = 0;
        if (! x.number(4, size))
            return refused();
        const auto stem = std::find(kStemNames.begin(), kStemNames.end(), text) - kStemNames.begin();
        std::vector<std::byte> file;
        if (stem == engine::kStems || size > largest)
            (void)x.fail(Exchange::kGarbled);
        else
        {
            file.resize(size);
            if (x.receive(file))
            {
                std::vector<float> samples;
                if (! readWav(file, samples, rate) || rate != job.rate ||
                    ! putStem(stems.get(), static_cast<int>(stem), samples, job.length))
                    (void)x.fail(Exchange::kGarbled);
            }
        }
        if (! x.error().empty())
            return refused();
        got |= 1u << stem;
    }
    if (got == engine::kAllStems)
        r.stems = std::move(stems);
    else
        r.error = Exchange::kGarbled;
    return r;
}
} // namespace app
