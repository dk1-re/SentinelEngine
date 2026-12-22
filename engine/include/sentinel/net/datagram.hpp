#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace sentinel::net {
// IPv4 stored in host order. Keep datagrams small enough for ordinary Ethernet.
struct Endpoint {
    std::uint32_t ip=0x7f000001;
    std::uint16_t port{};
    bool operator==(const Endpoint&) const=default;
};
Endpoint endpoint(std::string_view ip,std::string_view port);
using Bytes=std::vector<std::uint8_t>;
struct Datagram {Endpoint peer; Bytes bytes;};
constexpr std::size_t mtu=1200;

class Udp {
public:
    explicit Udp(Endpoint bind_to={});
    ~Udp();
    Endpoint local() const;
    bool send(Endpoint to,std::span<const std::uint8_t> bytes);
    std::optional<Datagram> receive();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Both directions use the same clock but independent random streams.
struct LinkProfile {unsigned delay{},jitter{},loss_percent{};};
struct Counters {std::uint64_t offered{},dropped{},delivered{},bytes{};};
class DelayLine {
public:
    explicit DelayLine(unsigned seed=1):random_(seed?seed:1){}
    void push(unsigned now,Datagram packet,LinkProfile profile);
    std::optional<Datagram> pop(unsigned now);
    auto counters() const {return counters_;}
    auto size() const {return queue_.size();}
private:
    struct Entry {unsigned due; Datagram packet;};
    std::deque<Entry> queue_;
    unsigned random_;
    unsigned next();
    Counters counters_;
};
} // namespace sentinel::net
