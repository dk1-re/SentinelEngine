#include "sentinel/net/datagram.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <stdexcept>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace sentinel::net {
namespace {
#ifdef _WIN32
using Handle=SOCKET;
using Size=int;
constexpr Handle invalid=INVALID_SOCKET;
struct Winsock {
    Winsock(){
        WSADATA info{};
        if (WSAStartup(MAKEWORD(2,2),&info)!=0) throw std::runtime_error("Winsock unavailable");
    }
    ~Winsock(){WSACleanup();}
};
#else
using Handle=int;
using Size=socklen_t;
constexpr Handle invalid=-1;
#endif
sockaddr_in address(Endpoint ep) {
    sockaddr_in a{};
    a.sin_family=AF_INET;
    a.sin_addr.s_addr=htonl(ep.ip);
    a.sin_port=htons(ep.port);
    return a;
}
Endpoint unpack(sockaddr_in a) {return {ntohl(a.sin_addr.s_addr),ntohs(a.sin_port)};}
unsigned number(std::string_view s,unsigned limit) {
    unsigned v{};
    if (s.empty()) throw std::invalid_argument("missing IPv4 field");
    auto end=s.data()+s.size();
    auto parsed=std::from_chars(s.data(),end,v);
    if (parsed.ec!=std::errc{} || parsed.ptr!=end || v>limit) throw std::invalid_argument("invalid IPv4 or port");
    return v;
}
}
Endpoint endpoint(std::string_view ip,std::string_view port) {
    auto p=number(port,65535);
    if (!p) throw std::invalid_argument("port is zero");
    std::uint32_t host{};
    for (int i=0;i<4;++i) {
        auto dot=ip.find('.');
        if ((dot==ip.npos)!=(i==3)) throw std::invalid_argument("expected dotted IPv4");
        host=(host<<8)|number(ip.substr(0,dot),255);
        if (i<3) ip.remove_prefix(dot+1);
    }
    if (host>=0xe0000000) throw std::invalid_argument("expected unicast IPv4");
    return {host,std::uint16_t(p)};
}
struct Udp::Impl {
#ifdef _WIN32
    Winsock winsock;
#endif
    Handle fd=invalid;
    Endpoint local;
    ~Impl(){
        if (fd==invalid) return;
#ifdef _WIN32
        closesocket(fd);
#else
        close(fd);
#endif
    }
};
Udp::~Udp()=default;
Udp::Udp(Endpoint bind_to):impl_(std::make_unique<Impl>()) {
    const auto fd=impl_->fd=::socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if (fd==invalid) throw std::runtime_error("cannot create UDP socket");
#ifdef _WIN32
    u_long nonblocking=1;
    if (ioctlsocket(fd,FIONBIO,&nonblocking)!=0)
#else
    if (fcntl(fd,F_SETFL,O_NONBLOCK)<0)
#endif
        throw std::runtime_error("cannot configure non-blocking socket");
    auto a=address(bind_to);
    Size size=sizeof(a);
    if (::bind(fd,reinterpret_cast<sockaddr*>(&a),size)!=0 ||
        getsockname(fd,reinterpret_cast<sockaddr*>(&a),&size)!=0)
        throw std::runtime_error("cannot bind UDP endpoint");
    impl_->local=unpack(a);
}
Endpoint Udp::local() const {return impl_->local;}
bool Udp::send(Endpoint to,std::span<const std::uint8_t> bytes) {
    if (!to.port || !to.ip || bytes.empty() || bytes.size()>mtu) return false;
    auto a=address(to);
    auto n=sendto(impl_->fd,reinterpret_cast<const char*>(bytes.data()),int(bytes.size()),0,
                  reinterpret_cast<sockaddr*>(&a),sizeof a);
    return n==int(bytes.size());
}
std::optional<Datagram> Udp::receive() {
    std::array<std::uint8_t,mtu+1> buf;
    sockaddr_in source{};
    Size size=sizeof source;
    auto n=recvfrom(impl_->fd,reinterpret_cast<char*>(buf.data()),int(buf.size()),0,
                    reinterpret_cast<sockaddr*>(&source),&size);
    if (n<=0 || n>int(mtu)) return {};
    return Datagram{unpack(source),Bytes(buf.begin(),buf.begin()+n)};
}
unsigned DelayLine::next(){
    random_^=random_<<13;
    random_^=random_>>17;
    random_^=random_<<5;
    return random_;
}
void DelayLine::push(unsigned now,Datagram packet,LinkProfile profile) {
    if (profile.delay>600 || profile.jitter>profile.delay || profile.loss_percent>100 ||
        packet.bytes.size()>mtu) throw std::invalid_argument("invalid link profile or packet");
    ++counters_.offered;
    if (queue_.size()>=256 || next()%100<profile.loss_percent) {++counters_.dropped;return;}
    unsigned due=now+profile.delay-profile.jitter+next()%(profile.jitter*2+1);
    auto it=std::upper_bound(queue_.begin(),queue_.end(),due,[](unsigned t,const Entry& e){return t<e.due;});
    queue_.insert(it,{due,std::move(packet)});
}
std::optional<Datagram> DelayLine::pop(unsigned now) {
    if (queue_.empty() || queue_.front().due>now) return {};
    auto packet=std::move(queue_.front().packet);
    queue_.pop_front();
    ++counters_.delivered;
    counters_.bytes+=packet.bytes.size();
    return packet;
}
} // namespace sentinel::net
