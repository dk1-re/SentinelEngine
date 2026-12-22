#include "console.hpp"
#include "canvas.hpp"
#include <cstdio>

namespace front {
using namespace overlay;
using duo::Status;
namespace {
constexpr Color lilac=IM_COL32(197,160,255,255);
constexpr std::array labels{"直连","轻度弱网","重度弱网"};
bool pressed(ImGuiKey key){return ui::IsKeyPressed(key,false);}
std::string decimal(double v) {
    char s[40]{};
    std::snprintf(s,sizeof s,"%.1f",v);
    return s;
}
void graph(Canvas& c,const Meter::History& history,float x,float y,Color tint,float limit) {
    c.rect(x,y,278,66,IM_COL32(8,17,27,240),3);
    for (float k:{.25f,.5f,.75f}) c.rule(x,y+66*k,x+278,y+66*k,IM_COL32(36,56,76,220));
    const auto n=history.size();
    auto point=[&](std::size_t i) {
        return Point(x+278-276.f*float(n-1-i)/149.f,y+63-60*std::min(1.f,history[i]/limit));
    };
    for (std::size_t i=1;i<n;++i) {
        auto p=point(i-1),q=point(i);
        c.rule(p.x,p.y,q.x,q.y,tint,2);
    }
}
}
void Game::coop(std::optional<duo::Endpoint> remote,bool bot,unsigned profile) {
    try {match_=std::make_unique<duo::Match>(remote,profile);}
    catch (const std::exception&) {
        page_=Page::hangar;
        match_.reset();
        message_="无法打开 UDP 套接字，请检查本机网络权限。";
        return;
    }
    page_=Page::duo;
    remote_=remote;
    demo_=bot;
    dash_=emp_=trigger_=false;
    latency_={};backlog_={};traffic_=0;throughput_=0;
    clock_=sentinel::FixedClock{};
    view_=gfx::View::lit;
    stage_->gpu(true);
}
void Game::link_command(std::chrono::nanoseconds delta,int width,int height) {
    if (pressed(ImGuiKey_Escape)) {match_.reset();page_=Page::hangar;return;}
    const auto& client=match_->client();
    if (pressed(ImGuiKey_R) && (match_->local() || client.status()==Status::offline || client.status()==Status::full)) {
        coop(remote_,demo_,match_->link().profile);return;
    }
    if (pressed(ImGuiKey_F3)) network_panel_=!network_panel_;
    if (pressed(ImGuiKey_F9)) match_->profile((match_->link().profile+1)%3);
    if (pressed(ImGuiKey_F6)) demo_=!demo_;
    auto down=[](ImGuiKey key){return float(ui::IsKeyDown(key));};
    Vec move{down(ImGuiKey_D)-down(ImGuiKey_A),down(ImGuiKey_S)-down(ImGuiKey_W)};
    dash_|=pressed(ImGuiKey_LeftShift) || pressed(ImGuiKey_RightShift);
    emp_|=pressed(ImGuiKey_Q) || ui::IsMouseClicked(1);
    trigger_|=ui::IsMouseClicked(0);
    if (length(move)>0 || dash_ || emp_ || trigger_) demo_=false;
    const auto pointer=ui::GetIO().MousePos;
    const auto size=ui::GetIO().DisplaySize;
    bool valid=ui::IsMousePosValid(&pointer) && pointer.x>=0 && pointer.y>=0 &&
        pointer.x<size.x && pointer.y<size.y;
    const auto pixel=pointer*ui::GetIO().DisplayFramebufferScale;
    const auto aim=valid?stage_->ground({pixel.x,pixel.y},{float(width),float(height)}):Vec{};
    auto plan=clock_.consume(delta);
    for (unsigned i=0;i<plan.steps;++i) {
        auto& p=client.display().pilots[client.slot()].body;
        match_->step({move,valid?aim-p.pos:p.facing,trigger_ || ui::IsMouseDown(0),dash_,emp_},demo_);
        trigger_=emp_=dash_=false;
        if (client.status()!=Status::playing) continue;
        latency_.push(client.metrics().rtt);
        backlog_.push(client.pending());
        if (client.time()%60==0) {
            const auto bytes=match_->link().up.counters().bytes+match_->link().down.counters().bytes;
            throughput_=float(bytes-traffic_)/1000;
            traffic_=bytes;
        }
    }
}
void Game::link_hud(ImFont* title) {
    Canvas c{title};
    auto& client=match_->client();
    const auto& s=client.display();
    const auto& stats=client.metrics();
    const auto& link=match_->link();
    const auto slot=client.slot();
    const auto mode=link.profile;
    const auto state=client.status();
    const bool playing=state==Status::playing;
    const auto mid=c.w*.5f;
    const auto tint=slot?lilac:mint;
    const auto number=[](auto v){return std::to_string(v);};
    const auto pilot_color=[](unsigned i){return i?lilac:mint;};
    auto at=[&](const Agent& a,float height) {
        auto pos=stage_->frame().project({a.pos.x,height,a.pos.z},{c.w,c.h});
        return Point(pos.x,std::clamp(pos.y,135.f,c.h-147));
    };
    c.rect(0,0,c.w,100,carbon);
    c.rule(0,99,c.w,99,line,2);
    c.logo(35,34);
    c.text(91,17,29,chalk,"双星熔炉");
    c.text(92,58,17,mint,"C O - O P     /     0 1");
    c.rule(256,23,256,76,line);
    c.text(282,22,20,soft,match_->local()?"本机协作":"专用服务器");
    c.text(282,53,19,tint,demo_?"自动驾驶":"手动驾驶");
    const auto& boss=s.guards[0];
    c.text(mid-262,18,21,chalk,"守门者");
    c.text(mid,19,19,s.shield()?amber:mint,s.shield()?"先击破护卫    "+number(s.escorts()):"护盾解除    集火首领",.5f);
    c.text(mid+262,20,19,soft,number(boss.hp)+" / "+number(boss.maximum),1);
    c.bar(mid-262,57,524,float(boss.hp)/float(boss.maximum),s.shield()?amber:burn,11);
    for (int j=1;j<12;++j) c.rect(mid-263+float(j)*524/12,57,3,11,carbon);
    c.text(c.w-411,23,18,soft,"协同增伤");
    c.text(c.w-411,51,23,chalk,number(s.combos)+" 次");
    c.text(c.w-264,23,18,soft,"剩余时间");
    unsigned left=(duo::deadline-s.tick+59)/60;
    c.text(c.w-265,52,22,left<=15?burn:chalk,number(left)+" s");
    c.rect(c.w-143,26,108,48,IM_COL32(28,52,64,254),5);
    c.text(c.w-89,39,19,mode?amber:mint,labels[mode],.5f);
    for (const auto& a:s.guards) if (a.alive() && a.id) {
        auto p=at(a,1.95f);
        c.rect(p.x-38,p.y-3,76,11,carbon,2);
        c.bar(p.x-35,p.y,70,float(a.hp)/float(a.maximum),a.stun?ice:burn,5);
        if (a.windup) {
            c.rect(p.x-27,p.y-30,54,25,carbon,3);
            c.text(p.x,p.y-29,17,burn,"锁定",.5f);
        }
    }
    for (unsigned i=0;i<2;++i) {
        const auto& p=s.pilots[i];
        const auto& a=p.body;
        auto point=at(a,2.35f);
        auto x=point.x;
        auto y=point.y;
        const auto color=pilot_color(i);
        c.rect(x-53,y-16,106,36,carbon,4);
        c.text(x,y-14,17,color,!a.alive()?"靠近救援":"P"+number(i+1)+(slot==i?"  自己":"  队友"),.5f);
        c.bar(x-46,y+10,92,a.alive()?float(a.hp)/180:float(p.repair)/duo::repair_time,color,5);
    }
    if (network_panel_) {
        const auto x=c.w-344;
        const auto y=(c.h-740)*.5f-7;
        c.rect(x,y,320,740,carbon,8);
        c.rect(x,y,320,4,tint);
        c.text(x+21,y+23,22,chalk,"网络监控");
        c.text(x+299,y+26,17,mint,"UDP   /   F3",1);
        c.rule(x+21,y+66,x+299,y+66,line);
        auto row=[&](float dy,const std::string& a,const std::string& b,Color color=chalk) {
            c.text(x+21,y+dy,18,soft,a);
            c.text(x+299,y+dy,19,color,b,1);
        };
        row(83,"往返延迟",decimal(stats.rtt)+" ms",mint);
        graph(c,latency_,x+21,y+117,mint,300);
        row(199,"待确认输入",number(client.pending())+" 帧",lilac);
        graph(c,backlog_,x+21,y+233,lilac,36);
        auto up=link.up.counters(),down=link.down.counters();
        double loss=100.*double(up.dropped+down.dropped)/double(std::max<std::uint64_t>(1,up.offered+down.offered));
        row(321,"模拟丢包",decimal(loss)+" %",mode?amber:chalk);
        row(361,"双向流量",decimal(throughput_)+" kB/s");
        row(401,"已收快照",number(stats.accepted));
        row(441,"过期快照",number(stats.stale));
        c.rule(x+21,y+486,x+299,y+486,line);
        row(505,"输入重放",number(stats.replays)+" 次");
        row(545,"位置修正",number(stats.corrections)+" 次");
        row(585,"插值渲染",number(stats.interpolated)+" 帧");
        row(625,"射击回溯",number(s.rewinds)+" 次");
        c.rect(x+21,y+676,278,42,panel,4);
        c.text(x+160,y+687,17,ice,"模拟 60 Hz     /     快照 20 Hz",.5f);
    }
    const float low=c.h-108;
    c.rect(0,low,c.w,108,carbon);
    c.rule(0,low,c.w,low,line,2);
    for (unsigned i=0;i<2;++i) {
        auto x=35.f+310*float(i);
        auto& p=s.pilots[i];
        c.text(x,low+19,20,pilot_color(i),"P"+number(i+1)+(i==slot?"   自己":"   队友"));
        c.text(x+265,low+19,19,chalk,number(p.body.hp)+" / 180",1);
        c.bar(x,low+52,265,float(p.body.hp)/180,pilot_color(i),8);
        c.text(x,low+70,17,soft,"伤害   "+number(p.damage)+"       命中   "+number(p.hits)+" / "+number(p.shots));
    }
    auto ability=[&](float x,const std::string& label,int steps,int total){
        c.text(x,low+22,19,soft,label);
        c.text(x,low+59,19,steps?soft:tint,steps?decimal(double(steps)/60)+" s":"就绪");
        c.bar(x+61,low+68,82,1-float(steps)/float(total),tint,5);
    };
    ability(681,"Shift   冲刺",s.pilots[slot].dash,dash_delay);
    ability(853,"Q   脉冲",s.pilots[slot].pulse,pulse_delay);
    c.text(c.w-35,low+22,19,chalk,"F3  监控        F6  自动驾驶        F9  切换网络",1);
    c.text(c.w-35,low+61,18,soft,match_->local()?"WASD  移动      左键  射击      R  重开      Esc  机库":"WASD  移动       左键  射击       Esc  离开",1);
    if (playing) {
        if (!demo_) {
            auto p=ui::GetIO().MousePos;
            if (ui::IsMousePosValid(&p)) {
                ui::SetMouseCursor(ImGuiMouseCursor_None);
                c.list->AddCircle(p,13*c.scale,tint,32,1.8f);
                c.list->AddCircleFilled(p,2.1f,chalk);
            }
        }
        return;
    }
    bool won=s.result==Result::won;
    bool finished=state==Status::finished;
    c.rect(0,0,c.w,c.h,IM_COL32(3,12,20,144));
    float y=c.h*.5f-148;
    c.rect(mid-342,y,684,296,carbon,9);
    c.rect(mid-342,y,684,4,finished && !won?burn:tint);
    c.text(mid,y+28,19,tint,"S E N T I N E L      /      C O - O P",.5f);
    std::string message=finished?(won?"双星熔炉已肃清":"行动受阻"):
        state==Status::joining?"正在连接服务器":state==Status::full?"队伍已满":
        state==Status::waiting?"等待队友接入":"服务器连接超时";
    c.text(mid,y+78,38,chalk,message,.5f);
    std::string info=finished?"用时  "+decimal(double(s.tick)/60)+" s        集火  "+number(s.combos)+
        " 次        团队伤害  "+number(s.pilots[0].damage+s.pilots[1].damage):
        state==Status::waiting?"你是 P"+number(slot+1)+"，两名驾驶员到齐后战斗自动开始。":
        "请确认服务器地址和 UDP 端口。";
    c.text(mid,y+151,21,soft,info,.5f);
    c.text(mid,y+225,20,tint,match_->local()?"R   再来一局          Esc   机库":
        state==Status::full || state==Status::offline?"R   重连          Esc   机库":"Esc   返回机库",.5f);
}
} // namespace front
