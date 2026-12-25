#include "app/StemSplitter.h"

#include "app/SessionFile.h"
#include "app/StemAudio.h"

#include "base/os/Tcp.h"
#include "base/threads/Spawn.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <new>
#include <span>
#include <utility>
#include <vector>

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
        places_.emplace_back();
        jobs_.push_back(std::move(job));
    }
    wake_.notify_all();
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
        wake_.wait(lock, [this] { return stop_ || ! jobs_.empty(); });
        if (stop_)
            return;
        const Job job = std::move(jobs_.front());
        jobs_.pop_front();
        progress_ = {job.asset, -1};
        lock.unlock();
        Result r{job.asset, nullptr, {}};
        try
        {
            r = perform(service, job);
        }
        catch (const std::bad_alloc&) // the take plays on whole. Nothing from here on allocates
        {
            r.noMemory = true;
        }
        lock.lock();
        progress_ = {};
        places_.front() = std::move(r);
        results_.splice(results_.end(), places_, places_.begin());
    }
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
        std::string head = "DJST";
        head += static_cast<char>(kVersion);
        head += static_cast<char>(engine::kStems);
        putText(head, service.token);
        putText(head, job.name);
        put32(head, static_cast<std::uint32_t>(file.size()));
        if (! x.send(head) || ! x.send(file))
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
            r.error = "THE STEMS COMPUTER SAYS " + upper(text);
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
                const auto samples = wavSamples(file, rate);
                if (rate != job.rate || ! putStem(stems.get(), static_cast<int>(stem), samples, job.length))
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
