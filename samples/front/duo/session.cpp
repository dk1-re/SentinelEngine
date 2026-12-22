#include "session.hpp"
#include <algorithm>
#include <random>
#include <stdexcept>

namespace front::duo {
Server::Server(const Map& map,unsigned seed):raid_(map),token_(seed){}
unsigned Server::mask() const {return unsigned(slots_[0].ready)+2*unsigned(slots_[1].ready);}
unsigned Server::occupied() const {return unsigned(slots_[0].nonce!=0)+unsigned(slots_[1].nonce!=0);}
void Server::accept(const Datagram& packet) {
    auto r=request(packet.bytes);
    if (!r) return;
    auto it=std::find_if(slots_.begin(),slots_.end(),[&](auto& s){
        return s.nonce && s.address==packet.peer;
    });
    if (r->type==Type::join) {
        if (it!=slots_.end()) return;
        it=std::find_if(slots_.begin(),slots_.end(),[](auto& s){return !s.nonce;});
        if (it==slots_.end() || state().result!=Result::running) {
            if (notices_.size()<8) {
                Snapshot busy;
                busy.type=Type::full;busy.nonce=r->nonce;
                notices_.push_back({packet.peer,encode(busy)});
            }
            return;
        }
        it->nonce=r->nonce;it->address=packet.peer;
        token_=token_*1664525u+1013904223u;
        it->token=token_?token_:1;
    } else {
        if (it==slots_.end() || it->nonce!=r->nonce || it->token!=r->session) return;
        if (r->type==Type::leave) {*it=Slot{};return;}
        it->ready=true;
        for (auto& c:r->bundle) {
            if (c.sequence<=it->ack || c.sequence-it->ack>64 || c.view>state().tick) continue;
            it->queue.try_emplace(c.sequence,c);
        }
    }
    it->last=time_;
    it->echo=std::max(it->echo,r->time);
}
Command Server::pop(Slot& slot) {
    if (slot.queue.empty()) return {};
    // A switch from a delayed link to direct UDP can deliver many old inputs
    // at once. Bound latency by retiring excess commands without moving.
    if (slot.queue.size()>8) {
        while (slot.queue.size()>4) {
            auto oldest=slot.queue.begin();
            skipped_+=oldest->first-slot.ack;
            slot.ack=oldest->first;
            slot.queue.erase(oldest);
        }
        slot.wait=0;
    }
    auto first=slot.queue.begin();
    // Allow two ticks for reordered bundles. Never run more than one input
    // for a player per simulation tick, even when a backlog finally arrives.
    if (first->first>slot.ack+1 && ++slot.wait<=2) return {};
    slot.wait=0;
    skipped_+=first->first-slot.ack-1;
    slot.ack=first->first;
    auto command=first->second;
    slot.queue.erase(first);
    return command;
}
std::vector<Datagram> Server::step() {
    ++time_;
    for (auto& s:slots_) if (s.nonce && time_-s.last>=timeout) s=Slot{};
    if (mask()==3 && state().result==Result::running) {
        raid_.step({pop(slots_[0]),pop(slots_[1])});
    } else for (auto& s:slots_) if (!s.queue.empty()) {
        s.ack=s.queue.rbegin()->first;s.queue.clear();s.wait=0;
    }
    std::vector<Datagram> out;
    out.swap(notices_);
    if (time_%interval==0) for (unsigned i=0;i<2;++i) {
        auto& slot=slots_[i];
        if (!slot.nonce) continue;
        Snapshot p;
        p.nonce=slot.nonce;p.session=slot.token;p.serial=time_;p.echo=slot.echo;
        p.ack=slot.ack;p.slot=i;p.mask=mask();p.state=state();
        out.push_back({slot.address,encode(p)});
    }
    return out;
}
State interpolate(const State& a,const State& b,unsigned target) {
    if (target>=b.tick) return b;
    if (target<=a.tick) return a;
    State s=a;
    s.tick=target;
    const float k=float(target-a.tick)/float(b.tick-a.tick);
    auto blend=[&](Agent& dest,const Agent& next){
        if (dest.alive()!=next.alive()) return;
        dest.pos=dest.pos+(next.pos-dest.pos)*k;
        auto dir=dest.facing*(1-k)+next.facing*k;
        if (length(dir)>.01f) dest.facing=unit(dir);
        if (dest.anim.current==next.anim.current) dest.anim.elapsed+=target-a.tick;
    };
    for (unsigned i=0;i<2;++i) blend(s.pilots[i].body,b.pilots[i].body);
    for (unsigned i=0;i<enemies;++i) blend(s.guards[i],b.guards[i]);
    return s;
}

Client::Client(const Map& map,Endpoint host,unsigned nonce)
    :map_(map),host_(host),nonce_(nonce),display_(Raid(map).state()) {
    if (!nonce || !host.port || !host.ip) throw std::invalid_argument("invalid UDP server or nonce");
}
void Client::accept(const Datagram& packet) {
    if (packet.peer!=host_ || status_==Status::offline || status_==Status::full || status_==Status::finished) return;
    auto p=snapshot(packet.bytes);
    if (!p || p->nonce!=nonce_) return;
    if (p->type==Type::full) {if (!last_.session) status_=Status::full;return;}
    if (last_.session && (p->session!=last_.session || p->slot!=slot())) return;
    if (p->serial<=last_.serial || p->state.tick<last_.state.tick || p->echo>time_ ||
        p->ack<last_.ack || p->ack>next_) {++metrics_.stale;return;}
    auto old=own_.body.pos;
    const bool was_playing=status_==Status::playing;
    heard_=time_;
    auto rtt=float(time_-p->echo)*1000/60;
    metrics_.rtt=metrics_.accepted?metrics_.rtt*.85f+rtt*.15f:rtt;
    ++metrics_.accepted;
    last_=std::move(*p);
    status_=last_.state.result!=Result::running?Status::finished:last_.mask==3?Status::playing:Status::waiting;
    if (!was_playing || status_!=Status::playing) {
        buffer_.clear();
        cursor_=last_.state.tick;
    }
    while (!pending_.empty() && pending_.front().sequence<=last_.ack) pending_.pop_front();
    own_=last_.state.pilots[slot()];
    if (status_==Status::playing) {
        // Normalize only disposable prediction and presentation copies.
        own_.body.facing=unit(own_.body.facing);
        own_.thrust=unit(own_.thrust);
        for (auto& c:pending_) {predict(own_,map_.world,c.input);++metrics_.replays;}
        if (was_playing) {
            metrics_.error=length(own_.body.pos-old);
            metrics_.total_error+=metrics_.error;
            metrics_.peak_error=std::max(metrics_.error,metrics_.peak_error);
            if (metrics_.error>.01f) ++metrics_.corrections;
        }
    } else if (status_==Status::finished) pending_.clear();
    if (buffer_.empty() || buffer_.back().tick<last_.state.tick) {
        auto& render=buffer_.emplace_back(last_.state);
        for (auto& a:render.guards) {a.facing=unit(a.facing);a.lock=unit(a.lock);}
        for (auto& pilot:render.pilots) pilot.body.facing=unit(pilot.body.facing);
    }
    while (buffer_.size()>10) buffer_.pop_front();
    if (status_!=Status::playing) display_=last_.state;
}
std::optional<Datagram> Client::step(Input input,bool bot) {
    ++time_;
    if (status_==Status::finished || status_==Status::full || status_==Status::offline) return {};
    if (time_-heard_>=timeout+60) {status_=Status::offline;return {};}
    Request r;
    r.nonce=nonce_;r.session=last_.session;r.time=time_;
    if (!last_.session) {
        if (time_%15!=1) return {};
    } else {
        r.type=Type::controls;
        if (status_==Status::playing) {
            // Playout normally runs six ticks behind the most recent sample.
            // Coast through short gaps and freeze at the newest known pose.
            const auto newest=buffer_.back().tick;
            if (newest>cursor_+9) cursor_=newest-6;
            else if (newest>cursor_+4 || (newest>cursor_ && time_-heard_>3)) ++cursor_;
            while (buffer_.size()>1 && buffer_[1].tick<=cursor_) buffer_.pop_front();
            if (buffer_.size()>1 && buffer_[0].tick<cursor_) {
                display_=interpolate(buffer_[0],buffer_[1],cursor_);
                ++metrics_.interpolated;
            } else display_=buffer_.front();
            display_.pilots[slot()]=own_;
            if (pending_.size()<48) {
                if (bot) input=automatic(map_,display_,slot());
                input.aim=quantize(input.aim);input.move=quantize(input.move);
                pending_.push_back({++next_,display_.tick,input});
                predict(own_,map_.world,input);
                display_.pilots[slot()]=own_;
                metrics_.peak_pending=std::max(metrics_.peak_pending,pending());
            }
        }
        auto count=std::min(redundancy,pending());
        r.bundle.assign(pending_.end()-count,pending_.end());
    }
    return Datagram{host_,encode(r)};
}
Datagram Client::leave() const {
    return {host_,encode(Request{Type::leave,nonce_,last_.session,time_,{}})};
}
Link::Link(unsigned seed,unsigned mode):up(seed),down(seed^0xeca9103bu),profile(mode) {
    if (mode>=profiles.size()) throw std::invalid_argument("unknown network profile");
}
void Link::send(unsigned now,std::optional<Datagram> packet) {
    if (packet) up.push(now,std::move(*packet),profiles.at(profile));
}
void Link::receive(unsigned now,Datagram packet) {down.push(now,std::move(packet),profiles.at(profile));}
void Link::deliver(Client& client) {
    while (auto p=down.pop(client.time())) client.accept(*p);
}
unsigned nonce(){return std::random_device{}()|1u;}
HostSocket::HostSocket(const Map& map,Endpoint bind_to):socket_(bind_to),server_(map,nonce()){}
void HostSocket::step() {
    for (int budget=64;budget>0;--budget) {
        auto p=socket_.receive();
        if (!p) break;
        server_.accept(*p);
    }
    for (auto& p:server_.step()) socket_.send(p.peer,p.bytes);
}
PlayerSocket::PlayerSocket(const Map& map,Endpoint host,unsigned mode)
    :link(nonce(),mode),socket_({host.ip==Endpoint{}.ip?host.ip:0u,0}),client_(map,host,nonce()){}
PlayerSocket::~PlayerSocket() {
    if (client_.latest().session) {
        auto p=client_.leave();
        socket_.send(p.peer,p.bytes);
    }
}
void PlayerSocket::step(Input input,bool bot) {
    for (int budget=32;budget>0;--budget) {
        auto p=socket_.receive();
        if (!p) break;
        link.receive(client_.time(),std::move(*p));
    }
    link.deliver(client_);
    auto packet=client_.step(input,bot);
    link.send(client_.time(),std::move(packet));
    while (auto p=link.up.pop(client_.time())) socket_.send(p->peer,p->bytes);
}
Match::Match(std::optional<Endpoint> remote,unsigned mode)
    :host_(remote?nullptr:std::make_unique<HostSocket>(map_,Endpoint{})),
     player_(map_,remote?*remote:host_->endpoint(),mode),
     buddy_(remote?nullptr:std::make_unique<PlayerSocket>(map_,host_->endpoint(),mode)){}
void Match::step(Input input,bool bot) {
    player_.step(input,bot);
    if (buddy_) buddy_->step({},true);
    if (host_) host_->step();
}
void Match::profile(unsigned mode) {
    if (mode>=profiles.size()) throw std::invalid_argument("unknown network profile");
    player_.link.profile=mode;
    if (buddy_) buddy_->link.profile=mode;
}
} // namespace front::duo
