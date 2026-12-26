// app/StemSplitter against a stand-in for the stems' service on this machine: a take there and its stems back, what a
// refusal or a lost connection says, and giving up when the app quits.
#include "app/SessionFile.h"
#include "app/StemAudio.h"
#include "app/StemSplitter.h"
#include "base/os/Fpu.h"

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <mutex>
#include <netinet/in.h>
#include <new>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

// Its real one needs CMSIS, for the unit's processor: a floating-point mode this test does not need
void base::os::setDenormalsFlushToZero(bool) noexcept {}

namespace
{
std::atomic<std::size_t> largestBlock{SIZE_MAX}; // a bigger one finds no memory
}
void* operator new(std::size_t n)
{
    void* p = n > largestBlock ? nullptr : std::malloc(n);
    if (p == nullptr)
        throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept
{
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}

namespace
{
int failures = 0;

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (c))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

constexpr std::uint32_t kRate = 44100;
constexpr std::uint32_t kFrames = 30000; // more than a socket takes at once

std::string be(std::size_t v, int bytes)
{
    std::string s;
    for (int i = bytes - 1; i >= 0; --i)
        s += static_cast<char>(v >> (8 * i));
    return s;
}
std::string text(char kind, const std::string& s)
{
    return kind + be(s.size(), 2) + s;
}

// The service: takes one connection after the other and answers each with `answer`, given what it was sent
class Service
{
public:
    using Answer = std::function<void(int fd, const std::string& token, const std::string& file)>;

    explicit Service(Answer answer, std::string aheadAnswer = "")
        : listening_(::socket(AF_INET, SOCK_STREAM, 0)), answer_(std::move(answer)),
          aheadAnswer_(std::move(aheadAnswer))
    {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof a;
        CHECK(::bind(listening_, reinterpret_cast<sockaddr*>(&a), n) == 0 && ::listen(listening_, 4) == 0);
        CHECK(::getsockname(listening_, reinterpret_cast<sockaddr*>(&a), &n) == 0);
        port_ = ntohs(a.sin_port);
        thread_ = std::thread([this] { run(); });
    }
    ~Service()
    {
        ::shutdown(listening_, SHUT_RDWR);
        thread_.join();
        ::close(listening_);
    }
    // The requests to split ahead and to forget, as "4 VERSE" and "0 its key"
    std::vector<std::string> aheadAsked() const
    {
        const std::lock_guard lock(mutex_);
        return asked_;
    }
    std::string host() const { return "127.0.0.1:" + std::to_string(port_); }

    static std::string take(int fd, std::size_t n)
    {
        std::string s(n, '\0');
        for (std::size_t got = 0; got < n;)
        {
            const auto r = ::recv(fd, s.data() + got, n - got, 0);
            if (r <= 0)
                return s.substr(0, got);
            got += static_cast<std::size_t>(r);
        }
        return s;
    }
    static std::size_t number(int fd, std::size_t bytes)
    {
        std::size_t v = 0;
        for (const char c : take(fd, bytes))
            v = v << 8 | static_cast<unsigned char>(c);
        return v;
    }
    static void put(int fd, const std::string& s)
    {
        for (std::size_t sent = 0; sent < s.size();)
        {
            const auto r = ::send(fd, s.data() + sent, s.size() - sent, MSG_NOSIGNAL);
            if (r <= 0)
                return;
            sent += static_cast<std::size_t>(r);
        }
    }

private:
    void run()
    {
        for (int fd = 0; (fd = ::accept(listening_, nullptr, nullptr)) >= 0; ::close(fd))
        {
            const std::string head = take(fd, 6);
            if (head.empty())
                continue; // it gave up before it asked
            CHECK(head.starts_with("DJST") && head.size() == 6);
            const std::string token = take(fd, number(fd, 2));
            const std::string name = take(fd, number(fd, 2));
            const std::string file = take(fd, number(fd, 4));
            if (head[4] == 2)
            {
                CHECK(token == "word" && (head[5] == 4 ? file.size() > kFrames : head[5] == 0 && file.empty()));
                const std::lock_guard lock(mutex_);
                asked_.push_back(std::to_string(head[5]) + " " + name);
                put(fd, head[5] == 0 ? "D" : aheadAnswer_);
                continue;
            }
            CHECK(head == std::string("DJST\x01\x04", 6) && name == "VERSE");
            answer_(fd, token, file);
        }
    }

    int listening_;
    std::uint16_t port_ = 0;
    Answer answer_;
    std::string aheadAnswer_;
    mutable std::mutex mutex_;
    std::vector<std::string> asked_;
    std::thread thread_;
};

const std::vector<float>& audio()
{
    static const std::vector<float> a = []
    {
        std::vector<float> v(std::size_t{2} * kFrames);
        for (std::size_t i = 0; i < v.size(); ++i)
            v[i] = static_cast<float>(i % 1000) / 1000.0f;
        return v;
    }();
    return a;
}

app::StemSplitter::Result split(const std::string& host, const std::string& token = "word",
                                const std::function<void(app::StemSplitter&)>& meanwhile = {})
{
    base::threads::ThreadMap map;
    app::StemSplitter s(map, app::StemService::parse(host, token));
    CHECK(s.available());
    s.split({{3, 5}, audio().data(), kFrames, kRate, "VERSE"});
    app::StemSplitter::Result r;
    for (int i = 0; i < 3000; ++i)
    {
        if (s.popResult(r))
            return r;
        if (meanwhile)
            meanwhile(s);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(! "a result in time");
    return r;
}

// The file with every sample times `gain`, as a separator would give a part of it
std::string stemOf(const std::string& file, float gain)
{
    std::vector<float> a;
    std::uint32_t rate = 0;
    CHECK(app::readWav(std::as_bytes(std::span(file)), a, rate) && rate == kRate && a == audio());
    for (float& x : a)
        x *= gain;
    return app::wavBytes(a.data(), static_cast<std::uint32_t>(a.size() / 2), rate);
}
std::string stemRecord(const std::string& name, const std::string& file)
{
    return text('S', name) + be(file.size(), 4) + file;
}

void thereAndBack()
{
    bool told = false;
    std::atomic<bool> seen{false};
    const Service service(
        [&](int fd, const std::string& token, const std::string& file)
        {
            CHECK(token == "word");
            Service::put(fd, text('P', "loading the model") + text('P', "separating, 42%, 12 s"));
            for (int i = 0; i < 1000 && ! seen; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            for (const char* name : {"other", "drums", "vocals", "bass"}) // in any order
                Service::put(fd, stemRecord(name, stemOf(file, name[0] == 'd' ? 0.5f : name[0] == 'o' ? 0.25f : 0)));
            Service::put(fd, "D");
        });
    const auto r = split(service.host(), "word",
                         [&](app::StemSplitter& s)
                         {
                             const auto p = s.progress();
                             if (p.percent == 42 && p.asset == app::AudioPool::Handle{3, 5})
                                 told = seen = true;
                         });
    CHECK(told && r.error.empty() && r.stems != nullptr && r.asset == (app::AudioPool::Handle{3, 5}));
    if (r.stems == nullptr)
        return;
    const std::size_t last = std::size_t{engine::kStemChannels} * (kFrames - 1);
    const float right = audio().back();
    CHECK(r.stems[last + 1] == right * 0.5f && r.stems[last + 3] == 0 && r.stems[last + 7] == right * 0.25f);
}

void refusals()
{
    using Fd = int;
    const auto says = [](const std::string& answer)
    {
        const Service service([&](Fd fd, const std::string&, const std::string&) { Service::put(fd, answer); });
        const auto r = split(service.host());
        CHECK(r.stems == nullptr);
        return r.error;
    };
    const std::string garbled = "THE STEMS COMPUTER'S ANSWER IS NOT UNDERSTOOD";
    CHECK(says(text('E', "wrong token")) == "THE STEMS COMPUTER SAYS WRONG TOKEN");
    CHECK(says(text('P', "separating, 5%")) == "THE STEMS COMPUTER IS GONE");
    CHECK(says("HTTP/1.1 400 Bad Request") == garbled);
    CHECK(says("D") == garbled); // done without its stems
    CHECK(says(stemRecord("guitar", "x")) == garbled);
    CHECK(says(stemRecord("drums", app::wavBytes(audio().data(), 100, kRate))) == garbled); // not the take's length
    CHECK(says(text('S', "drums") + be(0xFFFFFFFF, 4)) == garbled);                         // no room is made for it
    auto broken = audio();
    broken[2 * kFrames - 1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(says(stemRecord("drums", app::wavBytes(broken.data(), kFrames, kRate))) == garbled);
    std::string nobody;
    {
        const Service service([](Fd, const std::string&, const std::string&) {});
        nobody = service.host();
    }
    CHECK(split(nobody).error == "NO STEMS COMPUTER AT 127.0.0.1");
}

void allStems(int fd, const std::string&, const std::string& file)
{
    for (const char* name : {"drums", "bass", "vocals", "other"})
        Service::put(fd, stemRecord(name, stemOf(file, 0.25f)));
    Service::put(fd, "D");
}
app::StemSplitter::Result next(app::StemSplitter& s)
{
    app::StemSplitter::Result r;
    int i = 0;
    while (! s.popResult(r) && i++ < 3000)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(i < 3000);
    return r;
}
constexpr app::AudioPool::Handle kFirst{3, 5}, kSecond{4, 1};
app::StemSplitter::Job job(app::AudioPool::Handle asset)
{
    return {asset, audio().data(), kFrames, kRate, "VERSE"};
}

// A take sent ahead brings no stems until they are asked for. The service forgets it when it is gone, but not after it
// gave its stems, as it freed them then.
void ahead()
{
    const Service service(allStems, text('K', "a-key") + "D");
    base::threads::ThreadMap map;
    app::StemSplitter s(map, app::StemService::parse(service.host(), "word"));
    for (const auto asset : {kFirst, kSecond})
    {
        s.sendAhead(job(asset));
        const auto r = next(s);
        CHECK(r.ahead && r.error.empty() && r.stems == nullptr && r.asset == asset);
    }
    s.split(job(kFirst));
    const auto r = next(s);
    CHECK(! r.ahead && r.error.empty() && r.stems != nullptr && r.asset == kFirst);
    s.forget(kFirst);
    s.forget(kSecond);
    for (int i = 0; i < 1000 && service.aheadAsked().size() < 3; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    s.split(job(kFirst)); // both were forgotten once this is back
    (void)next(s);
    CHECK((service.aheadAsked() == std::vector<std::string>{"4 VERSE", "4 VERSE", "0 a-key"}));
}

// A take asked for before it was sent ahead is only sent once, and goes before the others
void askedFirst()
{
    std::atomic<bool> go{false}, got{false};
    const Service service(
        [&](int fd, const std::string& token, const std::string& file)
        {
            got = true;
            for (int i = 0; i < 1000 && ! go; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            allStems(fd, token, file);
        },
        text('K', "a-key") + "D");
    base::threads::ThreadMap map;
    app::StemSplitter s(map, app::StemService::parse(service.host(), "word"));
    constexpr app::AudioPool::Handle kThird{5, 1};
    s.split(job(kFirst));
    for (int i = 0; i < 1000 && ! got; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    s.sendAhead(job(kSecond));
    s.sendAhead(job(kThird));
    s.split(job(kThird));
    const auto dropped = next(s);
    CHECK(dropped.ahead && dropped.error.empty() && dropped.asset == kThird);
    go = true;
    for (const auto asset : {kFirst, kThird})
    {
        const auto r = next(s);
        CHECK(! r.ahead && r.stems != nullptr && r.asset == asset);
    }
    const auto r = next(s);
    CHECK(r.ahead && r.asset == kSecond);
    CHECK(service.aheadAsked().size() == 1);
}

// A service that cannot split ahead is asked once, and still splits what is asked for
void noneAhead()
{
    const std::pair<std::string, std::string> answers[] = {
        {"not understood (version 2)", "UPDATE STEMD TO SPLIT TAKES AHEAD"},
        {"not split ahead here", "STEMD IS SET NOT TO SPLIT AHEAD"}};
    for (const auto& [answer, says] : answers)
    {
        const Service service(allStems, text('E', answer));
        base::threads::ThreadMap map;
        app::StemSplitter s(map, app::StemService::parse(service.host(), "word"));
        for (int i = 0; i < 2; ++i)
        {
            s.sendAhead(job(kFirst));
            const auto r = next(s);
            CHECK(r.ahead && r.error == says);
        }
        CHECK(service.aheadAsked().size() == 1);
        s.split(job(kFirst));
        CHECK(next(s).stems != nullptr);
    }
}

// Memory that runs out in the middle of a split fails the split, and the next one works
void noMemory()
{
    const Service service([](int fd, const std::string&, const std::string&)
                          { Service::put(fd, text('E', "wrong token")); });
    base::threads::ThreadMap map;
    app::StemSplitter s(map, app::StemService::parse(service.host(), "word"));
    const auto again = [&]
    {
        s.split({{3, 5}, audio().data(), kFrames, kRate, "VERSE"});
        app::StemSplitter::Result r;
        for (int i = 0; i < 3000 && ! s.popResult(r); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return r;
    };
    largestBlock = 100000; // the take's file is more
    const auto r = again();
    largestBlock = SIZE_MAX;
    CHECK(r.stems == nullptr && r.error == "NOT ENOUGH MEMORY FOR THE STEMS");
    CHECK(r.asset == (app::AudioPool::Handle{3, 5}));
    CHECK(again().error == "THE STEMS COMPUTER SAYS WRONG TOKEN");
}

// Quitting does not wait for the service
void quits()
{
    std::atomic<bool> got{false}, done{false};
    const Service service(
        [&](int, const std::string&, const std::string&)
        {
            got = true;
            for (int i = 0; i < 2000 && ! done; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
        });
    const auto from = [&]
    {
        base::threads::ThreadMap map;
        app::StemSplitter s(map, app::StemService::parse(service.host(), ""));
        s.split({{0, 1}, audio().data(), kFrames, kRate, "VERSE"});
        for (int i = 0; i < 1000 && ! got; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return std::chrono::steady_clock::now();
    }();
    CHECK(got && std::chrono::steady_clock::now() - from < std::chrono::seconds(1));
    done = true;
}

void settings()
{
    const auto s = app::StemService::parse("192.168.1.20", "word");
    CHECK(s && s->address.text() == "192.168.1.20" && s->port == 4790 && s->token == "word");
    const auto p = app::StemService::parse("10.0.0.2:5000", "");
    CHECK(p && p->port == 5000);
    for (const char* wrong : {"", "studio-pc", "10.0.0.2:", "10.0.0.2:0", "10.0.0.2:70000", "10.0.0.2:5x", ":4790"})
        CHECK(! app::StemService::parse(wrong, ""));
    base::threads::ThreadMap map;
    CHECK(! app::StemSplitter(map, std::nullopt).available());
    CHECK(app::splitPercent("separating, 42%, 12 s") == 42 && app::splitPercent("100%") == 100);
    CHECK(app::splitPercent("loading") == -1 && app::splitPercent("%") == -1 && app::splitPercent("999%") == 100);
}
} // namespace

int main()
{
    settings();
    thereAndBack();
    refusals();
    ahead();
    askedFirst();
    noneAhead();
    noMemory();
    quits();
    if (failures == 0)
        std::printf("stem_splitter_test: ok\n");
    return failures == 0 ? 0 : 1;
}
