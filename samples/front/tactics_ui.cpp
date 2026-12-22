#include "console.hpp"
#include "canvas.hpp"
#include <cstdio>

namespace front {
using namespace overlay;
namespace {
constexpr std::array mode_names{"传统","旁路观察","混合战术","自适应"};
constexpr std::array pilot_names{"见习","常规","王牌"};
constexpr std::array tactics_names{"角色分工","近身压制","双翼包抄","规避来弹","集火中枢"};
constexpr std::array colors{soft,burn,ice,mint,amber};
constexpr std::array labels{"沿用原有角色逻辑","等待下一波敌人","模型不可用，按角色行动",
                           "中枢危急，优先集火","置信度低，按角色行动","采纳策略网络建议"};
std::string percentage(float p) {
    char s[24];std::snprintf(s,sizeof s,"%.1f%%",double(p)*100.0);
    return s;
}
}
void Game::tactics_trial(const fs::path& policy) {
    trial_=std::make_unique<TacticalRun>();
    trial_->custom=!policy.empty();
    trial_->brain=tactics::Brain::load(policy.empty()?policies_/"squad.policy":policy);
    demo_=true;
    restart_trial(1,tactics::Mode::adaptive,tactics::Pilot::cadet,7300000);
}
void Game::restart_trial(unsigned sector,tactics::Mode mode,tactics::Pilot pilot,unsigned seed) {
    sector_=sector;
    current_=std::make_unique<Battle>(tactics::variant(levels_.at(sector),seed));
    trial_->director=tactics::Director(mode);
    trial_->pilot=tactics::Driver{pilot,seed};
    reset_meter();
    clock_=sentinel::FixedClock{};
    practice_=true;
    page_=Page::live;
    dash_=emp_=trigger_=false;
    routes_=false;
    view_=gfx::View::lit;
    finished_=0;
}

bool Game::trial_keys() {
    auto key=[](ImGuiKey k){return ui::IsKeyPressed(k,false);};
    auto mode=trial_->director.mode();
    auto sector=sector_,seed=trial_->pilot.seed;
    auto skill=trial_->pilot.skill;
    bool restart=key(ImGuiKey_R);
    for (int i=0;i<4;++i) if (key(ImGuiKey(int(ImGuiKey_1)+i))) {
        mode=tactics::Mode(i);restart=true;
    }
    if (key(ImGuiKey_M)) {sector=(sector+1)%3;restart=true;}
    if (key(ImGuiKey_T)) {skill=tactics::Pilot((int(skill)+1)%3);restart=true;demo_=true;}
    if (key(ImGuiKey_Y)) {seed=seed==2147483647u?1:seed+1;restart=true;}
    if (restart) {restart_trial(sector,mode,skill,seed);return true;}
    if (key(ImGuiKey_F)) {
        demo_=!demo_;
        trial_->pilot.next=0;
        trigger_=dash_=emp_=false;
    }
    if (page_==Page::paused && (key(ImGuiKey_N) || key(ImGuiKey_B))) {
        auto t=battle().tick();
        const auto count=key(ImGuiKey_N)?1u:1+(tactics::interval-t%tactics::interval)%tactics::interval;
        page_=Page::live;
        advance(count);
        if (page_==Page::live) page_=Page::paused;
        return true;
    }
    return false;
}
void Game::trial_hud(ImFont* title) {
    Canvas c{title};
    const auto dock=c.w-TacticalRun::panel_width,x=dock+26,end=c.w-26;
    auto& trial=*trial_;
    const auto& ai=trial.director;
    const auto& d=ai.last();
    const auto& s=ai.stats();
    const auto mode=ai.mode();
    const auto& pilot=trial.pilot;
    bool off=!trial.brain.policy;
    auto num=[](auto value){return std::to_string(value);};
    c.rect(dock,0,TacticalRun::panel_width,c.h,carbon);
    c.rule(dock,0,dock,c.h,line);
    c.text(x,24,26,chalk,"敌方战术台");
    c.text(end,31,17,off?burn:mint,off?(trial.brain.missing?"未找到模型":"模型格式错误"):
           trial.custom?"导入策略   /   CPU":"PPO   /   CPU",1);
    c.rule(x,79,end,79,line);
    c.text(x,97,17,soft,"切换模式后，同一种子重新开局");
    for (int i=0;i<4;++i) {
        float bx=x+float(i%2)*190,by=131+float(i/2)*52;
        bool selected=int(mode)==i;
        bool hot=c.hot(bx,by,179,43);
        c.rect(bx,by,179,43,selected?IM_COL32(21,74,78,255):hot?line:panel,5);
        if (selected) c.rect(bx,by+6,3,31,mint);
        c.text(bx+15,by+10,17,selected?mint:soft,num(i+1));
        c.text(bx+49,by+9,19,selected?mint:chalk,mode_names[i]);
        if (hot) ui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (hot && ui::IsMouseClicked(0)) {
            restart_trial(sector_,tactics::Mode(i),pilot.skill,pilot.seed);
            return;
        }
    }
    c.text(x,252,17,soft,"行为树  /  下达指令");
    c.text(end,252,16,soft,"采样帧  "+num(d.tick),1);
    const int tactic=int(d.applied.tactic);
    const bool shadow=mode==tactics::Mode::shadow;
    c.text(x,285,30,colors[tactic],s.samples?tactics_names[tactic]:"等待采样");
    c.text(end,292,17,ice,"可见  "+num(d.scene.visible)+" / "+num(d.scene.active),1);
    std::string why=labels[int(d.reason)];
    if (shadow && (d.reason==tactics::Reason::actor || d.reason==tactics::Reason::critical))
        why="仅记录建议    /    "+std::string(tactics_names[int(d.proposal.tactic)]);
    c.text(x,334,17,d.reason==tactics::Reason::unsure || off?amber:soft,s.samples?why:"每 24 帧更新一次");
    c.rule(x,375,end,375,line);
    c.text(x,394,19,chalk,"动作概率");
    c.text(end,397,16,soft,"采纳门槛  40%",1);
    for (unsigned i=0;i<5;++i) {
        const auto y=437+float(i)*39;
        bool legal=d.scene.mask[i]!=0;
        const auto weight=d.prediction.probability[i];
        bool top=d.inferred && d.prediction.action==i;
        c.text(x,y,17,top?colors[i]:soft,tactics_names[i]);
        c.bar(x+99,y+9,188,weight,top?colors[i]:ice,7);
        c.text(end,y,17,top?colors[i]:soft,!s.samples?"-":!legal?"禁用":d.inferred?percentage(weight):"-",1);
    }
    c.rule(x,638,end,638,line);
    c.text(x,659,18,chalk,"最近指令");
    c.text(end,661,16,soft,"采纳 "+num(s.committed)+"   /   回退 "+num(s.fallback),1);
    for (unsigned i=0;i<24;++i) {
        const int v=ai.history()[i];
        c.rect(x+float(i)*15.5f,697,12,20,v?colors[v-1]:line,2);
    }
    const auto tempo=d.applied.tempo;
    auto color=tempo<0?mint:tempo>0?amber:chalk;
    c.text(x,744,18,soft,"攻击节奏");
    c.text(end,744,19,color,tempo<0?"减压   /   预警 +5 帧":tempo>0?"加压   /   预警 -5 帧":"标准预警",1);
    c.text(x,782,16,soft,mode==tactics::Mode::adaptive && !off?
           "上个窗口机体与中枢损伤    "+num(ai.regulator().damage):"当前模式不调整攻击节奏");
    c.rule(x,826,end,826,line);
    c.text(x,845,18,mint,demo_?std::string(pilot_names[int(pilot.skill)])+"驾驶员":"手动控制");
    c.text(end,847,16,soft,"种子   "+num(pilot.seed),1);
    c.text(x,887,17,chalk,"M   战区      T   驾驶员      Y   换种子");
    c.text(x,924,17,chalk,"R   重试      空格   暂停      Esc   机库");
    c.text(x,c.h-42,16,soft,"战术试炼    /    练习不写入通关存档");
}
} // namespace front
