// Reading a file from a player's SD or USB, as a player reads a linked track: ONC RPC over UDP (RFC 1057), the
// portmapper, MOUNT version 1 and NFS version 2 (RFC 1094), read only. What the players take, as Deep Symmetry's Crate
// Digger found it and the decks on the link confirmed: no credentials, the SD mounted as /B/ and the USB as /C/, every
// name in UTF-16LE, one lookup for each part of a path, and reads of 2048 bytes. A device that is not a player reads
// this way too, where the players' database server answers only players. Blocking calls, for a worker thread
// (link/Titles.h). Tested on the host against a fake player (tests/titles_test.cpp).
#pragma once

#include "base/Result.h"
#include "base/os/Udp.h"

#include <atomic>
#include <cstdint>
#include <string_view>
#include <vector>

namespace prolink
{
inline constexpr int kSlotSd = 2, kSlotUsb = 3; // a status's slot of the track

class NfsClient
{
public:
    // Talks to the player at `player` from the address `bind` (empty: any), so the answers come back on the link.
    // `cancel`, when set, ends a call early.
    NfsClient(base::os::Ipv4 bind, base::os::Ipv4 player, std::uint16_t portmapPort = 111,
              const std::atomic<bool>* cancel = nullptr);

    struct File
    {
        std::vector<std::uint8_t> handle;
        std::uint32_t size = 0, mtime = 0; // bytes, and when it last changed in seconds
    };
    // The file at `path` ("PIONEER/rekordbox/export.pdb") on the slot's media. A drive formatted HFS+ hides PIONEER
    // as .PIONEER, which is tried when PIONEER is not there.
    base::Result<File> open(int slot, std::string_view path);
    // Its bytes, refused over `limit`.
    base::Result<std::vector<std::uint8_t>> read(const File& file, std::size_t limit);
    // `count` of its bytes from `at`, all of them inside it.
    base::Result<std::vector<std::uint8_t>> readPart(const File& file, std::uint32_t at, std::size_t count);

    int timeoutMs = 250, tries = 6; // a call is sent again after timeoutMs, doubled each time up to 2 s

private:
    using Bytes = std::vector<std::uint8_t>;
    // The calls' results, in order, WINDOW of them in flight. An error when one goes unanswered or is refused.
    base::Result<std::vector<Bytes>> calls(std::uint16_t port, std::uint32_t prog, std::uint32_t vers,
                                           std::uint32_t proc, const std::vector<Bytes>& args);
    base::Result<std::uint16_t> port(std::uint32_t prog, std::uint32_t vers);
    base::Result<File> lookup(const Bytes& folder, std::string_view name, bool& missing);

    base::os::Ipv4 player_;
    std::uint16_t portmapPort_;
    const std::atomic<bool>* cancel_;
    base::os::UdpSocket socket_;
    std::uint32_t xid_;
    std::uint16_t mountPort_ = 0, nfsPort_ = 0;
};

// The RPC framing, for the tests' fake player too.
namespace rpc
{
void put32(std::vector<std::uint8_t>& out, std::uint32_t v);
std::uint32_t get32(const std::uint8_t* p);
// A name as the players take it: UTF-16LE (from UTF-8), as XDR opaque data.
void putName(std::vector<std::uint8_t>& out, std::string_view name);
} // namespace rpc
} // namespace prolink
