#pragma once
#include "protocol.hpp"
#include <map>

namespace front::duo {
constexpr std::array<net::LinkProfile,3> profiles{{{0,0,0},{3,1,5},{6,2,12}}};
constexpr unsigned timeout=240,interval=3;
class Server {
public:
    explicit Server(const Map& map,unsigned seed);
    void accept(const Datagram& packet);
    std::vector<Datagram> step();
    const State& state() const {return raid_.state();}
    unsigned mask() const;
    unsigned occupied() const;
    unsigned time() const {return time_;}
    unsigned skipped() const {return skipped_;}
private:
    struct Slot {
        Endpoint address;
        unsigned nonce{},token{},echo{},last{},ack{},wait{};
        bool ready{};
        std::map<unsigned,Command> queue;
    };
    Command pop(Slot& slot);
    Raid raid_;
    std::array<Slot,2> slots_;
    unsigned time_{},token_,skipped_{};
    std::vector<Datagram> notices_;
};
enum class Status {joining,waiting,playing,finished,full,offline};
struct Metrics {
    unsigned accepted{},stale{},replays{},corrections{},interpolated{},peak_pending{};
    float rtt{},error{},peak_error{};
    double total_error{};
};
State interpolate(const State& a,const State& b,unsigned target);
class Client {
public:
    Client(const Map& map,Endpoint host,unsigned nonce);
    void accept(const Datagram& packet);
    std::optional<Datagram> step(Input input={},bool bot=false);
    Datagram leave() const;
    Status status() const {return status_;}
    const auto& display() const {return display_;}
    const auto& latest() const {return last_;}
    const auto& metrics() const {return metrics_;}
    unsigned slot() const {return last_.slot;}
    unsigned pending() const {return unsigned(pending_.size());}
    unsigned time() const {return time_;}
private:
    const Map& map_;
    Endpoint host_;
    unsigned nonce_,time_{},heard_{},next_{},cursor_{};
    Status status_=Status::joining;
    Snapshot last_;
    std::deque<Command> pending_;
    std::deque<State> buffer_;
    Pilot own_;
    State display_;
    Metrics metrics_;
};
struct Link {
    Link(unsigned seed,unsigned mode);
    void send(unsigned now,std::optional<Datagram> packet);
    void receive(unsigned now,Datagram packet);
    void deliver(Client& client);
    net::DelayLine up,down;
    unsigned profile{};
};
unsigned nonce();
class HostSocket {
public:
    HostSocket(const Map& map,Endpoint bind_to);
    void step();
    Endpoint endpoint() const {return socket_.local();}
    const Server& server() const {return server_;}
private:
    net::Udp socket_;
    Server server_;
};
class PlayerSocket {
public:
    PlayerSocket(const Map& map,Endpoint host,unsigned mode);
    ~PlayerSocket();
    void step(Input input,bool bot);
    const Client& client() const {return client_;}
    Link link;
private:
    net::Udp socket_;
    Client client_;
};
// The in-game practice session uses the same socket path as separate processes.
class Match {
public:
    explicit Match(std::optional<Endpoint> remote={},unsigned mode=0);
    void step(Input input,bool bot);
    const Client& client() const {return player_.client();}
    const auto& link() const {return player_.link;}
    const auto& map() const {return map_;}
    bool local() const {return bool(host_);}
    void profile(unsigned mode);
private:
    Map map_;
    std::unique_ptr<HostSocket> host_;
    PlayerSocket player_;
    std::unique_ptr<PlayerSocket> buddy_;
};
std::string trace();
std::string summary(const State& state);
} // namespace front::duo
