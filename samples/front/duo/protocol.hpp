#pragma once
#include "raid.hpp"
#include "sentinel/net/datagram.hpp"

namespace front::duo {
namespace net=sentinel::net;
using net::Bytes;
using net::Endpoint;
using net::Datagram;
enum class Type : unsigned {join=1,controls,leave,snapshot,full};
constexpr unsigned redundancy=8;
struct Request {
    Type type=Type::join;
    unsigned nonce{},session{},time{};
    std::vector<Command> bundle;
};
struct Snapshot {
    Type type=Type::snapshot;
    unsigned nonce{},session{},serial{},echo{},ack{},slot{},mask{};
    State state;
};
Vec quantize(Vec direction);
Bytes encode(const Request& packet);
Bytes encode(const Snapshot& packet);
std::optional<Request> request(std::span<const std::uint8_t> bytes);
std::optional<Snapshot> snapshot(std::span<const std::uint8_t> bytes);
} // namespace front::duo
