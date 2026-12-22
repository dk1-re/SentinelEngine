#include "console.hpp"
#include "canvas.hpp"
#include <cstdio>

namespace front {
using namespace overlay;
namespace {
constexpr Color purple=IM_COL32(199,165,255,255);
constexpr std::array map_names{"环形工厂","狭道车站","棱镜阵列","封闭西门","双门修正"};
constexpr std::array script_names{"随机","突击","守点","决斗"};
constexpr std::array policy_names{"初始","中期","最终","导入"};
constexpr std::array verbs{"抢点","追击","闪避","开火","反射","脉冲"};
std::string percent(float v) {
    char s[32]{};
    std::snprintf(s,sizeof s,"%.1f%%",100.*v);
    return s;
}
bool tapped(ImGuiKey k){return ui::IsKeyPressed(k,false);}
}
void Game::academy(const fs::path& policy,const fs::path& file) {
    lab_=std::make_unique<league::Lab>(policies_,policy,file);
    page_=Page::academy;
    view_=gfx::View::lit;
    stage_->gpu(true);
}
void Game::league_command(std::chrono::nanoseconds delta) {
    auto& lab=*lab_;
    if (tapped(ImGuiKey_Escape)) {lab_.reset();page_=Page::hangar;return;}
    if (!lab.recorded) {
        if (tapped(ImGuiKey_M)) {lab.rules.map=(lab.rules.map+1)%league::maps;lab.simulate(true);}
        if (tapped(ImGuiKey_T)) {lab.rival=league::Script((int(lab.rival)+1)%4);lab.simulate(true);}
        if (tapped(ImGuiKey_R)) {++lab.rules.seed;lab.simulate(false);}
        for (int i=0;i<int(lab.policies.size());++i)
            if (tapped(ImGuiKey(int(ImGuiKey_1)+i))) {lab.checkpoint=i;lab.simulate(false);}
    }
    if (tapped(ImGuiKey_Space)) {
        if (lab.ended()) lab.seek(0);
        lab.paused=!lab.paused;
    }
    if (tapped(ImGuiKey_Home)) lab.seek(0);
    if (tapped(ImGuiKey_End)) lab.seek(int(lab.log.size())-1);
    if (ui::IsKeyPressed(ImGuiKey_LeftArrow)) lab.seek(int(lab.cursor)-1);
    if (ui::IsKeyPressed(ImGuiKey_RightArrow)) lab.seek(int(lab.cursor)+1);
    if (tapped(ImGuiKey_F)) lab.speed=lab.speed==1?2.f:lab.speed==2?.5f:1.f;
    if (tapped(ImGuiKey_X) && !save_path_.empty()) {
        try {lab.save(save_path_.parent_path()/"replays");}
        catch (const std::exception&) {lab.message="回放保存失败，请检查目录权限。";}
    }
    lab.advance(std::chrono::duration<float>(delta).count());
}

void Game::league_hud(ImFont* title) {
    Canvas c{title};
    auto& lab=*lab_;
    auto& f=lab.frame();
    auto& state=f.state;
    auto& t=f.turn;
    const auto n=[](auto v){return std::to_string(v);};
    const float right=c.w-408.f;
    const float mid=right*.5f;
    const float bottom=c.h-146;
    const float x=right+25;
    const float top=(c.h-1000)*.5f;
    const bool replay=lab.recorded;
    const auto& info=lab.log[std::max(std::size_t(1),lab.cursor)].info[0];
    auto& prior=lab.log[lab.cursor?lab.cursor-1:0].state;
    c.rect(0,0,c.w,102,carbon);
    c.rule(0,101,c.w,101,line,2);
    c.logo(29,32);
    c.text(83,19,25,chalk,"AI 练兵场");
    c.text(83,57,17,mint,replay?"R E P L A Y":"P P O    /    1 1");
    c.rule(248,21,248,80,line);
    for (int i=0;i<2;++i) {
        auto& m=state.mech[i];
        auto col=i?purple:mint;
        float px=mid-322+float(i)*370;
        std::string name=i?"紫方":"青方";
        if (!replay) name+="    "+std::string(i?script_names[int(lab.rival)]:policy_names[lab.checkpoint])+(i?"脚本":"策略");
        c.text(px,21,20,col,name);
        c.text(px+274,21,19,chalk,n(m.hp)+" / 12",1);
        c.bar(px,58,274,float(m.hp)/12,col,10);
        for (int j=1;j<12;++j) c.rect(px+float(j)*274/12-1,58,2,10,carbon);
    }
    c.text(mid,15,17,soft,"占点",.5f);
    c.text(mid,45,26,chalk,n(state.mech[0].score)+" - "+n(state.mech[1].score),.5f);
    c.rule(right-231,21,right-231,80,line);
    c.text(right-28,20,20,chalk,map_names[state.rules.map],1);
    c.text(right-28,54,17,soft,"种子   "+n(state.rules.seed),1);
    c.rect(right,0,408,c.h,carbon);
    c.rule(right,0,right,c.h,line,2);
    c.text(x,top+27,24,chalk,replay?"回放检查":"策略对照");
    c.text(x+355,top+31,18,ice,replay?"已逐帧校验":"C++   /   CPU",1);
    c.rule(x,top+83,x+355,top+83,line);
    if (!replay) {
        c.text(x,top+110,18,soft,"当前地图   /   "+std::string(script_names[int(lab.rival)])+"脚本   /   换边 256 局");
        for (int i=0;i<int(lab.scores.size());++i) {
            auto& stats=lab.scores[i];
            float sy=top+151+float(i)*55;
            bool selected=i==lab.checkpoint;
            bool hot=c.hot(x-6,sy-4,365,52);
            if (hot || selected) c.rect(x-6,sy-4,367,49,selected?IM_COL32(24,63,70,255):panel,5);
            c.text(x+8,sy+8,19,selected?mint:soft,n(i+1)+"  "+policy_names[i]);
            float fraction=float(stats.wins)/float(stats.games());
            c.bar(x+105,sy+17,148,fraction,selected?mint:ice,8);
            c.text(x+345,sy+8,19,selected?mint:chalk,percent(fraction),1);
            if (hot) ui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (hot && ui::IsMouseClicked(0)) {lab.checkpoint=i;lab.simulate(false);return;}
        }
        auto& r=lab.scores.at(lab.checkpoint);
        c.text(x,top+380,18,soft,"胜  "+n(r.wins)+"      平  "+n(r.draws)+"      负  "+n(r.losses));
    } else {
        auto& last=lab.log.back().state;
        c.text(x,top+111,19,soft,"动作记录   /   "+n(last.turn)+" 个回合");
        int shots=0,blocks=0,relocations=0;
        for (std::size_t i=1;i<=lab.cursor;++i) {
            auto& event=lab.log[i].turn;
            for(int j=0;j<2;++j) {
                shots+=event.actions[j]==league::Move::fire;
                blocks+=event.reflected[j];
            }
            relocations+=event.relocated;
        }
        c.text(x,top+165,20,chalk,"开火次数      "+n(shots));
        c.text(x,top+220,20,chalk,"反射成功      "+n(blocks));
        c.text(x,top+275,20,chalk,"目标转移      "+n(relocations));
        c.text(x,top+336,18,soft,"记录仅包含动作和校验值。");
        c.text(x,top+371,18,soft,"读取回放无需原始模型。");
    }
    c.rule(x,top+422,x+355,top+422,line);
    c.text(x,top+450,22,chalk,replay?"行动记录":"青方动作概率");
    c.text(x+355,top+454,18,soft,"回合  "+n(std::max(1,state.turn)),1);
    if (!replay) {
        const auto mask=league::legal(prior,0);
        for (int i=0;i<league::moves;++i) {
            auto k=top+506+float(i)*42;
            float probability=info.probability[i];
            auto col=int(info.action)==i?mint:mask[i]?soft:line;
            c.text(x,k,18,col,verbs[i]);
            c.bar(x+70,k+9,197,probability,col,6);
            c.text(x+353,k,18,mask[i]?col:soft,mask[i]?percent(probability):"不可用",1);
        }
    } else {
        for (int i=0;i<6;++i) {
            int at=state.turn-5+i;
            if (at<=0) continue;
            auto& actions=lab.log[at].turn.actions;
            float y0=top+506+float(i)*42;
            c.text(x,y0,19,soft,n(at));c.text(x+118,y0,19,mint,verbs[int(actions[0])]);
            c.text(x+279,y0,19,purple,verbs[int(actions[1])]);
        }
    }
    c.rule(x,top+772,x+355,top+772,line);
    c.text(x,top+798,18,soft,"本回合行动");
    c.text(x,top+834,21,mint,lab.cursor?verbs[int(t.actions[0])]:"待命");
    c.text(x+175,top+835,17,soft,"VS",.5f);
    c.text(x+355,top+834,21,purple,lab.cursor?verbs[int(t.actions[1])]:"待命",1);
    std::string note="独占金色区域，每回合得 1 分。";
    if (lab.cursor) {
        if (t.reflected[0] || t.reflected[1]) note=std::string(t.reflected[0]?"青方":"紫方")+"反射来袭炮火，对手损失 1 点耐久。";
        else if (t.collision) note="双方路径冲突，本回合均停在原地。";
        else if (t.damage[0] || t.damage[1]) note="耐久损失      青方  "+n(t.damage[0])+"      紫方  "+n(t.damage[1]);
        else if (t.points[0] || t.points[1]) note=std::string(t.points[0]?"青方":"紫方")+"独占目标，本回合得 1 分。";
        else if (t.relocated) note="目标已转移，重新规划前往金色区域。";
    }
    c.text(x,top+885,17,chalk,note);
    c.text(x,top+936,17,soft,"先得 "+n(state.rules.goal)+" 分或击毁对手获胜。");
    c.rect(0,bottom,right,146,carbon);c.rule(0,bottom,right,bottom,line,2);
    c.text(30,bottom+19,20,chalk,"回合  "+n(state.turn)+" / "+n(lab.log.size()-1));
    c.text(210,bottom+19,18,lab.paused?amber:mint,lab.ended()?"已结束":lab.paused?"已暂停":"播放中");
    c.text(303,bottom+19,18,soft,lab.speed==1?"1.0x":lab.speed==2?"2.0x":"0.5x");
    c.text(right-31,bottom+19,17,soft,"空格  播放      方向键  逐回合      F  倍速      X  保存回放      Esc  机库",1);
    float bar_width=right-63;
    float stride=bar_width/float(lab.log.size()-1);
    for (std::size_t i=0;i<lab.log.size();++i) {
        const auto& turn=lab.log[i].turn;
        float u=31+float(i)*stride;
        if (i+1<lab.log.size()) c.rule(u,bottom+71,u+stride,bottom+71,i<lab.cursor?mint:line,3);
        bool block=turn.reflected[0] || turn.reflected[1];
        bool hit=turn.damage[0] || turn.damage[1];
        c.rect(u-3,bottom+62,6,18,block?amber:hit?burn:soft,2);
        if (i==lab.cursor) c.list->AddCircleFilled(Point(u,bottom+71)*c.scale,8*c.scale,mint,20);
    }
    if (c.hot(24,bottom+49,bar_width+15,43)) {
        ui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ui::IsMouseDown(0)) lab.seek(int(std::round((ui::GetIO().MousePos.x/c.scale-31)/stride)));
    }
    if (!lab.message.empty()) c.text(31,bottom+103,16,mint,lab.message);
    else c.text(31,bottom+103,17,soft,replay?"Home  首回合      End  末回合      单击时间轴跳转":
        "数字键  切换策略       M  地图       T  对手       R  下一局       Home  开头");
    c.text(right-155,bottom+103,17,burn,"造成伤害",1);
    c.text(right-32,bottom+103,17,amber,"反射成功",1);
    if (lab.ended()) {
        c.rect(mid-236,top+422,472,128,carbon,8);
        const auto who=state.outcome;
        auto color=who==league::Outcome::blue?mint:who==league::Outcome::violet?purple:amber;
        c.rect(mid-236,top+422,472,4,color);
        c.text(mid,top+441,31,color,who==league::Outcome::blue?"青方获胜":who==league::Outcome::violet?"紫方获胜":"平局",.5f);
        c.text(mid,top+504,18,soft,"空格重播    /    单击时间轴检查任意回合",.5f);
    }
}
} // namespace front
