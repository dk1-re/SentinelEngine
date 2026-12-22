#include "console.hpp"
#include "canvas.hpp"
#include <algorithm>
#include <cstdio>
#include <memory>

namespace front {
namespace ui=ImGui;
namespace {
bool key(ImGuiKey k) {return ui::IsKeyPressed(k,false);}
constexpr std::array<std::uint8_t,1> blank{255};
}
Game::Game(const fs::path& root,fs::path save_path,bool testing)
    :save_path_(std::move(save_path)),graphics_(1,blank),can_save_(!testing) {
    sentinel::JobPool jobs(2);
    sentinel::assets::Store store(root,jobs);
    std::vector<sentinel::assets::Ticket> resources;
    for (auto path:{"scene.vert","scene.frag","grade.frag","deck.ppm","front/kestrel.glb","front/sectors.json"})
        resources.push_back(store.request(path));
    auto paint=sentinel::assets::decode_ppm(resources[3].get()->bytes);
    const gfx::Sources inputs{resources[0].get()->bytes,resources[1].get()->bytes,resources[2].get()->bytes,paint};
    pipeline_=std::make_unique<gfx::Pipeline>(inputs);
    stage_=std::make_unique<Stage>(model::load_glb(resources[4].get()->bytes));
    levels_=parse_levels(resources[5].get()->bytes);
    policies_=root/"front"/"policies";
    store.publish(resources);
    // Decoded materials and the mesh own their data after publication.
    resources.clear();
    released_=store.stats().resident_bytes;
    store.trim(0);
    released_-=store.stats().resident_bytes;
    graphics_.profile(true);
    if (can_save_) {
        try {record_=read_save(save_path_);}
        catch (const std::exception&) {can_save_=false;message_="存档无法读取，已保留原文件。本次进度仅在内存中生效。";}
    }
    index_=record_.unlocked()-1;
}
void Game::launch(unsigned sector,bool demo,bool practice) {
    if (sector>=levels_.size() || (!demo && !practice && sector>=record_.unlocked())) return;
    trial_.reset();
    current_=std::make_unique<Battle>(levels_.at(sector));
    sector_=sector;
    page_=Page::live;
    reset_meter();
    clock_=sentinel::FixedClock{};
    routes_=dash_=emp_=trigger_=false;
    demo_=demo;
    practice_=demo || practice;
    view_=gfx::View::lit;
    finished_=0;
}
void Game::step(Input input) {
    if (page_!=Page::live) return;
    if (trial_) {
        const auto orders=trial_->director.advance(battle(),trial_->brain);
        current_->step(demo_?trial_->pilot.act(battle()):input,orders);
    } else current_->step(demo_?current_->automatic():input);
    if (battle().result()==Result::running) return;
    page_=Page::result;
    if (!practice_ && battle().result()==Result::won) {
        record_.complete(sector_,battle().score());
        index_=std::min(sector_+1,2u);
        if (can_save_) {
            try { save(save_path_,record_); }
            catch (const std::exception&) {message_="写入存档失败，请检查目录权限。本次进度已保留。";}
        }
    }
}
void Game::advance(unsigned count) {
    if (page_==Page::range) {
        while(count--) field_->step(solver_,workers_.get());
        return;
    }
    while (count-- && page_==Page::live) step({});
}
void Game::focus_lost() {
    if (page_==Page::academy) lab_->paused=true;
    if (online()) dash_=emp_=trigger_=false;
    if (page_==Page::range) hold_=true;
    if (page_==Page::live) { page_=Page::paused;dash_=emp_=trigger_=false; }
}
void Game::proceed() {
    if (trial_) {
        const auto next=battle().result()==Result::lost?sector_:sector_+1;
        if (next>=levels_.size()) {trial_.reset();page_=Page::hangar;}
        else restart_trial(next,trial_->director.mode(),trial_->pilot.skill,trial_->pilot.seed);
        return;
    }
    if (battle().result()==Result::lost) {launch(sector_,demo_,practice_);return;}
    if (sector_+1<levels_.size()) launch(sector_+1,demo_,practice_);
    else page_=Page::hangar;
}
void Game::command(std::chrono::nanoseconds elapsed,int width,int height) {
    if (page_==Page::academy) {league_command(elapsed);return;}
    if (online()) {link_command(elapsed,width,height);return;}
    if (page_==Page::range) {range_command(elapsed);return;}
    const auto dt=std::chrono::duration<float>(elapsed).count();
    if (page_==Page::hangar) {
        if (key(ImGuiKey_F9)) {tactics_trial();return;}
        if (key(ImGuiKey_F5)) {academy();return;}
        if (key(ImGuiKey_F7)) {coop();return;}
        if (key(ImGuiKey_F8)) {range();return;}
        if (key(ImGuiKey_Tab)) inspect_=!inspect_;
        for (int i=0;i<5;++i) if (key(ImGuiKey(int(ImGuiKey_1)+i))) {
            inspect_=true;
            action_=Action(i);
        }
        if (key(ImGuiKey_LeftArrow) && index_) --index_;
        if (key(ImGuiKey_RightArrow) && index_+1<record_.unlocked()) ++index_;
        if (key(ImGuiKey_Escape)) quit_=true;
        if (key(ImGuiKey_Enter)) launch(index_,false);
        if (key(ImGuiKey_F6)) launch(0,true);
        return;
    }
    if (key(ImGuiKey_Escape)) { trial_.reset();page_=Page::hangar; return; }
    if (trial_ && trial_keys()) return;
    if (!trial_ && key(ImGuiKey_F3)) show_profile_=!show_profile_;
    if (key(ImGuiKey_F4)) {stage_->gpu(!stage_->gpu());reset_meter();}
    if (key(ImGuiKey_R)) { launch(sector_,demo_,practice_); return; }
    if (page_==Page::result) {
        finished_+=dt;
        if (key(ImGuiKey_Enter) || (!trial_ && demo_ && finished_>=2.2f)) proceed();
        return;
    }
    if (key(ImGuiKey_Space)) {
        page_=page_==Page::live?Page::paused:Page::live;
        dash_=emp_=trigger_=false;
        return;
    }
    if (key(ImGuiKey_Tab)) routes_=!routes_;
    if (key(ImGuiKey_F2)) view_=gfx::View((int(view_)+1)%4);
    if (page_!=Page::live) return;
    auto down=[](ImGuiKey k){return float(ui::IsKeyDown(k));};
    const Vec move{down(ImGuiKey_D)-down(ImGuiKey_A),down(ImGuiKey_S)-down(ImGuiKey_W)};
    dash_|=key(ImGuiKey_LeftShift) || key(ImGuiKey_RightShift);
    const auto& io=ui::GetIO();
    const bool panel=trial_ && io.MousePos.x>=io.DisplaySize.x-
        TacticalRun::panel_width*std::min(io.DisplaySize.x/1600.f,io.DisplaySize.y/1000.f);
    emp_|=key(ImGuiKey_Q) || (!panel && ui::IsMouseClicked(1));
    trigger_|=!panel && ui::IsMouseClicked(0);
    if (demo_ && (length(move)>0 || dash_ || emp_ || trigger_)) {
        // Manual takeover is a practice run. Never unlock a sector via autoplay.
        demo_=false;
    }
    const auto pointer=ui::GetIO().MousePos;
    const auto size=ui::GetIO().DisplaySize;
    auto pos=battle().hero().pos+battle().hero().facing;
    if (ui::IsMousePosValid(&pointer) && pointer.x>=0 && pointer.y>=0 &&
        pointer.x<size.x && pointer.y<size.y) {
        const auto pixel=pointer*ui::GetIO().DisplayFramebufferScale;
        pos=stage_->ground({pixel.x,pixel.y},{float(width),float(height)});
    }
    auto plan=clock_.consume(elapsed);
    for (unsigned i=0;i<plan.steps && page_==Page::live;++i) {
        step({move,pos-battle().hero().pos,trigger_ || (!panel && ui::IsMouseDown(0)),dash_,emp_});
        trigger_=emp_=dash_=false;
    }
}
void Game::frame(std::chrono::nanoseconds delta,int w,int h,ImFont* title) {
    using Clock=std::chrono::steady_clock;
    auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
    for (const auto& sample:graphics_.timings()) {
        if (sample.frame<=meter_.after) continue;
        meter_.shadow.push(sample.milliseconds[0]);
        meter_.main.push(sample.milliseconds[1]);
        meter_.post.push(sample.milliseconds[2]);
        meter_.gpu.push(sample.total());
    }
    time_+=std::chrono::duration<float>(delta).count();
    const auto a=Clock::now();
    command(delta,w,h);
    const auto b=Clock::now();
    const bool home=page_==Page::hangar;
    const float aspect=float(w)/float(h);
    if (home) stage_->hangar(time_,aspect,inspect_?action_:Action::idle);
    else if (page_==Page::academy) stage_->duel(*lab_,aspect);
    else if (online()) stage_->coop(match_->map(),match_->client().display(),aspect,network_panel_);
    else if (page_==Page::range) stage_->formation(*field_,aspect,h,options_);
    else stage_->arena_view(battle(),aspect,routes_,trial_?
        TacticalRun::panel_width*std::min(1.f/1600.f,1.f/(1000*aspect)):0.f);
    const auto c=Clock::now();
    stats_=graphics_.draw(stage_->frame(),*pipeline_,{},w,h,home?gfx::View::lit:view_);
    meter_.simulation.push(ms(a,b));
    meter_.prepare.push(ms(b,c));
    meter_.submit.push(ms(c,Clock::now()));
    if (home) menu(title);
    else if (page_==Page::academy) league_hud(title);
    else if (online()) link_hud(title);
    else if (page_==Page::range) instruments(title);
    else {
        hud(title);
        if (trial_) trial_hud(title);
        else if (show_profile_ && page_==Page::live) instruments(title);
    }
}
void Game::material_test(int w,int h) {
    const auto gpu_frame=stage_->frame();
    stage_->gpu(false);
    stage_->hangar(0,float(w)/float(h));
    const auto& frame=stage_->frame();
    auto modified=frame;
    auto draw=[&](const auto& f){
        graphics_.draw(f,*pipeline_,{},w,h);
        return graphics_.read_rgba();
    };
    const auto base=draw(frame);
    if (gpu_frame.skin.palette.empty() || !gpu_frame.vertices.empty())
        throw std::runtime_error("missing hardware skinning");
    auto compare=[&](const auto& reference,const auto& hardware) {
        std::size_t delta=0;
        for (std::size_t i=0;i<reference.size();++i) delta+=std::abs(int(reference[i])-int(hardware[i]));
        if (double(delta)/double(reference.size())>.75) throw std::runtime_error("skin output mismatch");
    };
    compare(base,draw(gpu_frame));
    for (auto& v:modified.vertices) v.brdf={.93f,0};
    if (base==draw(modified)) throw std::runtime_error("PBR input ignored");
    modified=frame;
    modified.lights.clear();
    if (base==draw(modified)) throw std::runtime_error("dynamic lights missing");
    modified=frame;
    stage_->hangar(.9f,float(w)/float(h));
    modified.vertices=stage_->frame().vertices;
    if (base==draw(modified)) throw std::runtime_error("animated model unchanged");
    stage_->hangar(.21f,float(w)/float(h),Action::walk);
    auto animated=draw(stage_->frame());
    stage_->gpu(true);
    stage_->hangar(.21f,float(w)/float(h),Action::walk);
    const auto hardware=draw(stage_->frame());
    compare(animated,hardware);
    auto bent=stage_->frame();
    for (std::size_t i=0;i<15;++i) bent.skin.palette[4*i+3].y+=.16f;
    if (draw(bent)==hardware) throw std::runtime_error("pose table ignored");
}

using namespace overlay;
constexpr std::array tasks{"清除两波入侵机甲","保护中枢 30 秒","击破护卫，摧毁守门者"};
constexpr std::array classes{"驾驶员","追猎","侧翼","炮手","守门者"};
void Game::menu(ImFont* title) {
    Canvas ui_layer{title};
    auto& c=ui_layer;
    const float left=std::max(68.f,(c.w-1500)*.5f+18);
    const float top=(c.h-1000)*.5f;
    auto* dl=c.list;
    auto wash=IM_COL32(6,14,24,252);
    dl->AddRectFilledMultiColor({0,0},{c.size.x*.27f,c.size.y},wash,wash,wash,wash);
    dl->AddRectFilledMultiColor({c.size.x*.27f,0},{c.size.x*.62f,c.size.y},wash,0,0,wash);
    dl->AddRectFilledMultiColor({0,c.size.y*.80f},c.size,0,0,carbon,carbon);
    c.logo(left,47);
    c.text(left+52,49,22,chalk,"S E N T I N E L");
    c.rule(left+232,49,left+232,76,line);
    c.text(left+255,49,20,soft,"作战终端   /   12");
    c.text(c.w-63,51,17,mint,"ENGINE   0.12.0      /      LOCAL",1);
    c.rect(left,top+181,41,4,amber);
    c.text(left+56,top+169,20,amber,"O P E R A T I O N      /      1 2");
    c.text(left-6,top+198,100,chalk,"余烬防线",0,true);
    c.text(left+2,top+324,26,soft,"E  M  B  E  R      L  I  N  E");
    c.text(left,top+394,22,chalk,"驾驶隼式机甲，夺回三处失联的能源节点。");
    c.text(left,top+480,18,soft,"选择战区    /    方向键切换");
    c.text(left+464,top+480,18,mint,std::to_string(record_.unlocked())+" / 3   已解锁",1);
    for (unsigned i=0;i<3;++i) {
        bool select=index_==i;
        bool open=record_.unlocked()>i;
        float y=top+520+float(i)*60;
        bool hot=c.hot(left,y,468,54) && open;
        if (hot && ui::IsMouseClicked(0)) index_=i;
        if (hot) ui::SetMouseCursor(ImGuiMouseCursor_Hand);
        c.rect(left,y,468,54,select?IM_COL32(23,61,68,248):hot?line:panel,4);
        if (select) c.rect(left,y+3,4,48,mint);
        c.text(left+20,y+14,20,select?mint:soft,"0"+std::to_string(i+1));
        c.text(left+75,y+13,21,open?chalk:soft,levels_[i].title);
        const auto caption=open?(record_.best[i]?"最高分  "+std::to_string(record_.best[i]):tasks[i]):"尚未解锁";
        c.text(left+446,y+15,18,select?mint:soft,caption,1);
    }
    if (c.button(left,top+730,277,66,"开始行动","ENTER",true)) launch(index_,false);
    if (c.button(left+290,top+730,178,66,"演示","F6",false)) launch(0,true);
    c.text(left,top+821,17,message_.empty()?soft:amber,message_.empty()?
           "过关后自动保存进度。演示模式不写入存档。":message_);
    if (c.button(left,top+858,148,46,"练兵场","F5",false)) academy();
    if (c.button(left+160,top+858,148,46,"协作","F7",false)) coop();
    if (c.button(left+320,top+858,148,46,"会战","F8",false)) range();
    if (c.button(left+487,top+858,204,46,"战术试炼","F9",false)) tactics_trial();
    if (inspect_) {
        auto project=[&](gfx::vec3 joint){
            auto pos=stage_->frame().project(joint,{c.size.x,c.size.y});
            return Point(pos.x,pos.y);
        };
        for (auto& [parent,child]:stage_->links()) {
            auto a=project(parent),b=project(child);
            dl->AddLine(a,b,carbon,7*c.scale);
            dl->AddLine(a,b,amber,3*c.scale);
            for (auto p:{a,b}) {
                dl->AddCircleFilled(p,7*c.scale,carbon,18);
                dl->AddCircleFilled(p,4*c.scale,mint,18);
            }
        }
        c.rect(c.w-553,top+103,482,126,carbon,5);
        c.text(c.w-527,top+119,22,mint,"骨骼检查     /     "+std::string(action_names[std::size_t(action_)]));
        c.text(c.w-527,top+160,19,chalk,std::to_string(stage_->joints())+" 根骨骼     "+std::to_string(stage_->triangles())+" 个三角形     5 段动画");
        c.text(c.w-527,top+192,17,soft,"1 待机     2 行走     3 开火     4 冲刺     5 倒地");
    } else {
        c.text(c.w-80,top+785,19,mint,"K E S T R E L     /     0 1",1);
        c.text(c.w-80,top+817,28,chalk,"隼式四足机甲",1);
        c.text(c.w-80,top+858,18,soft,"双联脉冲炮    ·    矢量推进    ·    电磁脉冲",1);
    }
    c.rule(left,c.h-80,c.w-left,c.h-80,line);
    c.text(left,c.h-57,18,soft,"WASD   移动       鼠标左键   射击       Shift   冲刺       Q   电磁脉冲       空格   暂停");
    c.text(c.w-left,c.h-57,18,soft,"Tab   骨骼检查       Esc   退出",1);
}

void Game::hud(ImFont* title) {
    Canvas c{title};
    const auto& b=battle();
    const auto& p=b.hero();
    const auto& s=b.stats();
    auto project=[&](Vec at,float y){
        auto screen=stage_->frame().project({at.x,y,at.z},{c.w,c.h});
        return Point(screen.x,screen.y);
    };
    char buf[128]{};
    auto width=c.w-(trial_?TacticalRun::panel_width:0.f);
    c.rect(0,0,width,83,carbon);
    c.rect(0,82,width,1.5f,line);
    c.logo(36,25);
    c.text(88,25,24,chalk,b.level().title);
    if (trial_) c.text(228,28,20,amber,demo_?"自动驾驶":"手动练习");
    else {
        c.text(235,29,18,soft,"战区  0"+std::to_string(sector_+1)+"  /  03");
        c.text(413,28,20,practice_?amber:mint,demo_?"自动演示":practice_?"接管练习":"实战");
    }
    c.text(width*.5f,12,22,chalk,tasks[sector_],.5f);
    std::string progress;
    if (sector_==0) progress="第 "+std::to_string(s.waves)+" / 2 波      剩余 "+std::to_string(b.alive());
    if (sector_==1) progress="核心耐久  "+std::to_string(b.core())+" / 180       倒计时  "+std::to_string((b.level().duration-b.tick()+59)/60)+" s";
    if (sector_==2) progress=b.shield()?"护盾生效    /    护卫 "+std::to_string(b.alive()-1):"护盾已解除";
    c.text(width*.5f,45,18,sector_==2 && b.shield()?amber:mint,progress,.5f);
    c.text(width-(trial_?374:449),26,21,soft,"击破   "+std::to_string(s.kills));
    c.text(width-(trial_?259:311),26,21,chalk,"得分   "+std::to_string(b.score()));
    std::snprintf(buf,sizeof buf,"%02u:%02u",b.tick()/3600,(b.tick()/60)%60);
    c.text(width-39,24,25,amber,buf,1);
    constexpr std::array intents{"追击","包抄","锁定","拉开","瘫痪","击毁"};
    for (auto& a:b.agents()) if (a.alive()) {
        bool boss=a.role==Role::warden;
        auto at=project(a.pos,boss?2.6f:1.45f);
        at.y=std::max(118.f,at.y-(boss?56.f:33.f));
        float half=boss?81.f:35.f;
        c.rect(at.x-half-3,at.y-3,2*half+6,11,carbon,2);
        c.bar(at.x-half,at.y,half*2,float(a.hp)/float(a.maximum),a.stun?ice:boss?amber:burn,5);
        if (routes_ || boss || a.windup || a.stun) {
            std::string label=classes[std::size_t(a.role)];
            if (boss && b.shield()) label+="  /  护盾";
            else if (a.windup || a.stun || routes_) label+="  /  "+std::string(intents[std::size_t(a.intent)]);
            c.rect(at.x-57,at.y-31,114,26,carbon,4);
            c.text(at.x,at.y-29,16,a.windup?burn:a.stun?ice:chalk,label,.5f);
        }
    }
    auto hero=project(p.pos,1.76f);
    hero.y=std::max(91.f,hero.y-42);
    c.rect(hero.x-42,hero.y-3,84,12,carbon,2);
    c.bar(hero.x-39,hero.y,78,float(p.hp)/150,mint,6);
    if (sector_==1) {
        auto base=project({},1.4f);
        base.y-=42;
        c.rect(base.x-61,base.y-17,122,29,carbon,4);
        c.text(base.x,base.y-14,17,ice,"中枢  "+std::to_string(b.core()),.5f);
    }
    c.rect(0,c.h-91,c.w,91,carbon);
    c.rect(0,c.h-92,width,1,line);
    const auto low=c.h-71;
    c.text(36,low,19,soft,"机体完整度");
    c.text(345,low,21,p.hp<45?burn:chalk,std::to_string(p.hp)+"  /  150",1);
    c.bar(36,low+36,309,float(p.hp)/150,p.hp<45?burn:mint,10);
    for(int j=1;j<10;++j)c.rect(36+float(j)*30.9f,low+36,2,10,carbon);
    auto ability=[&](float x,const char* code,const char* name,int frames,int cap) {
        c.rect(x,low+1,67,43,frames?panel:IM_COL32(28,74,78,255),4);
        c.text(x+33,low+10,20,frames?soft:mint,code,.5f);
        if (frames) std::snprintf(buf,sizeof buf,"%s    %.1f s",name,double(frames)/60);
        else std::snprintf(buf,sizeof buf,"%s    就绪",name);
        c.text(x+79,low,18,frames?soft:chalk,buf);
        c.bar(x+79,low+34,151,1-float(frames)/float(cap),mint,5);
    };
    ability(404,"Shift","冲刺",b.dash(),dash_delay);
    ability(687,"Q","电磁脉冲",b.pulse(),pulse_delay);
    if (trial_) {
        c.text(width-37,low,18,mint,demo_?"F   接管驾驶":"F   自动驾驶",1);
        c.text(width-37,low+31,16,soft,"Tab   显示路径",1);
    } else c.text(width-37,low+12,19,soft,"Tab  战术   /   F2  材质   /   F3  性能   /   空格  暂停   /   Esc  机库",1);
    if (routes_ || view_!=gfx::View::lit) {
        constexpr std::array mode{"PBR","法线","阴影","粗糙度 R   金属度 G"};
        std::snprintf(buf,sizeof buf,"%s     /     %u Draws     /     A*  %d     /     包抄  %d",mode[std::size_t(view_)],stats_.calls,s.plans,s.flanks);
        c.rect(28,104,556,38,panel,5);
        c.text(44,111,18,ice,buf);
    }
    if (trial_ && page_==Page::paused) {
        c.rect(width*.5f-215,c.h-156,430,42,carbon,5);
        c.text(width*.5f,c.h-146,18,amber,"已暂停      N  单帧      B  下次决策      空格  继续",.5f);
    } else if (page_==Page::paused || page_==Page::result) {
        const bool paused=page_==Page::paused,won=b.result()==Result::won,last=sector_==2;
        const auto x=width*.5f,y=c.h*.5f;
        c.rect(0,0,c.w,c.h,IM_COL32(4,11,20,152));
        c.rect(x-315,y-175,630,350,carbon,10);
        c.rect(x-315,y-175,630,4,paused?ice:won?mint:burn);
        c.text(x,y-141,18,soft,"S E N T I N E L     /     0"+std::to_string(sector_+1),.5f);
        c.text(x,y-94,57,chalk,paused?"行动暂停":won?(last?"战役完成":"区域肃清"):"行动受阻",.5f,true);
        c.text(x,y+1,22,soft,paused?"WASD 移动    /    左键射击    /    Shift 冲刺    /    Q 脉冲":
               "击破  "+std::to_string(s.kills)+"      得分  "+std::to_string(b.score())+"      命中  "+std::to_string(s.hits),.5f);
        if (!message_.empty()) c.text(x,y+37,16,amber,message_,.5f);
        else if (practice_) c.text(x,y+37,16,amber,"演示或接管练习    /    本次不保存进度",.5f);
        if (c.button(x-251,y+84,292,59,paused?"继续行动":won?(last?"返回机库":"下一战区"):"重试",
                     paused?"SPACE":"ENTER",true)) {
            if (paused) page_=Page::live; else proceed();
        }
        if (won && last) {
            if (c.button(x+57,y+84,194,59,"重玩本关","R",false)) {
                if (trial_) restart_trial(sector_,trial_->director.mode(),trial_->pilot.skill,trial_->pilot.seed);
                else launch(sector_,demo_,practice_);
            }
        } else if (c.button(x+57,y+84,194,59,"返回机库","ESC",false)) {
            trial_.reset();page_=Page::hangar;
        }
    } else if (!demo_) {
        auto* dl=c.list;
        auto at=ui::GetIO().MousePos;
        if (at.x>0 && at.x<width*c.scale && at.y>0 && at.y<c.size.y) {
            ui::SetMouseCursor(ImGuiMouseCursor_None);
            dl->AddCircle(at,12*c.scale,mint,32,1.65f);
            dl->AddCircleFilled(at,2.5f,chalk);
            for (int i=0;i<4;++i) {
                auto v=Point(float((i==0)-(i==2)),float((i==1)-(i==3)))*c.scale;
                dl->AddLine(at+v*8,at+v*18,chalk,1.7f);
            }
        }
    }
}
void Game::reset_meter() {
    meter_={};
    meter_.after=graphics_.submitted();
}
void Game::range(unsigned n) {
    if (!workers_) workers_=std::make_unique<sentinel::JobPool>(4);
    field_=std::make_unique<Field>(n);
    stage_->gpu(true);
    page_=Page::range;
    view_=gfx::View::lit;
    clock_=sentinel::FixedClock{};
    hold_=false;
    options_={};
    solver_=Solver::parallel;
    reset_meter();
}
void Game::range_command(std::chrono::nanoseconds dt) {
    if (key(ImGuiKey_Escape) || key(ImGuiKey_F8)) {
        field_.reset();
        workers_.reset();
        page_=Page::hangar;
        stage_->gpu(true);
        reset_meter();
        return;
    }
    constexpr std::array sizes{128u,512u,1024u,2048u,4096u};
    for (int i=0;i<5;++i) if (key(ImGuiKey(int(ImGuiKey_1)+i))) {range(sizes[i]);return;}
    if (key(ImGuiKey_R)) {range(unsigned(field().units().size()));return;}
    if (key(ImGuiKey_Space)) hold_=!hold_;
    if (key(ImGuiKey_F2)) view_=gfx::View((int(view_)+1)%4);
    if (key(ImGuiKey_C)) {options_.cull=!options_.cull;reset_meter();}
    if (key(ImGuiKey_L)) {options_.lod=!options_.lod;reset_meter();}
    if (key(ImGuiKey_T)) {solver_=solver_==Solver::parallel?Solver::grid:Solver::parallel;reset_meter();}
    if (key(ImGuiKey_F4) && field().units().size()<=128) {
        stage_->gpu(!stage_->gpu());reset_meter();
    }
    const auto& io=ui::GetIO();
    if (io.MouseWheel) options_.zoom=std::clamp(options_.zoom*std::pow(1.16f,io.MouseWheel),.72f,5.f);
    const auto half=field().half_size();
    if (ui::IsMouseDown(2)) {
        auto factor=half.z*2.45f/(io.DisplaySize.y*options_.zoom);
        options_.focus=options_.focus-Vec{io.MouseDelta.x,io.MouseDelta.y*1.18f}*factor;
    }
    const auto movement=float(std::chrono::duration<double>(dt).count())*half.z*1.25f/options_.zoom;
    auto down=[](ImGuiKey k){return float(ui::IsKeyDown(k));};
    auto& f=options_.focus;
    f.x=std::clamp(f.x+movement*(down(ImGuiKey_D)-down(ImGuiKey_A)),-half.x,half.x);
    f.z=std::clamp(f.z+movement*(down(ImGuiKey_S)-down(ImGuiKey_W)),-half.z,half.z);
    if (key(ImGuiKey_H)) {options_.zoom=1;options_.focus={};}
    if (hold_) {if (key(ImGuiKey_N)) advance(1);}
    else advance(clock_.consume(dt).steps);
}
void Game::instruments(ImFont* title) {
    Canvas c{title};
    const bool lab=page_==Page::range;
    const auto dock=lab?c.w*.75f:c.w-405;
    const auto x=dock+29.f,end=c.w-29.f;
    const auto y=lab?0.f:96.f;
    auto txt=[](double n,int digits=2){
        char buf[40]{};
        std::snprintf(buf,sizeof(buf),"%.*f",digits,n);
        return std::string(buf);
    };
    auto integer=[](auto n){return std::to_string(n);};
    const auto& scan=stage_->census();
    c.rect(dock,y,c.w-dock,lab?c.h:626,carbon,lab?0.f:6.f);
    c.rule(dock,y,dock,y+(lab?c.h:626.f),line);
    c.text(x,y+32,25,chalk,"性能分析");
    c.text(end,y+38,16,mint,"FRAME   /   "+integer(graphics_.submitted()),1);
    auto history=[&](float top,const char* name,const Meter::History& historyData,Color color) {
        const auto [median,p95]=historyData.summary();
        c.text(x,y+top,18,soft,name);
        c.text(end,y+top,18,chalk,historyData.size()?txt(median)+"   /   "+txt(p95)+"  ms":"采样中",1);
        c.rect(x,y+top+32,end-x,57,panel,4);
        const auto ceiling=std::max(.1f,p95*1.45f);
        const auto dx=(end-x-6)/149;
        auto px=[&](std::size_t i){return end-3-float(historyData.size()-1-i)*dx;};
        auto py=[&](std::size_t i){return y+top+85-48*std::min(1.f,historyData[i]/ceiling);};
        for(std::size_t i=1;i<historyData.size();++i)c.rule(px(i-1),py(i-1),px(i),py(i),color,1.8f);
    };
    c.text(x,y+80,16,soft,"最近 150 次采样");
    c.text(end,y+80,16,soft,"中位数    /    P95",1);
    history(114,"CPU   模拟与输入",meter_.simulation,mint);
    history(222,"GPU   总耗时",meter_.gpu,amber);
    auto row=[&](float top,const std::string& name,const std::string& value,Color color=chalk){
        c.text(x,y+top,18,soft,name);
        c.text(end,y+top,18,color,value,1);
    };
    auto ms=[&](const Meter::History& data){return data.size()?txt(data.summary().first):"–";};
    row(338,"CPU 构建 / 提交",ms(meter_.prepare)+"  /  "+ms(meter_.submit)+" ms");
    row(372,"阴影 / 主场景 / 后处理",ms(meter_.shadow)+" / "+ms(meter_.main)+" / "+ms(meter_.post));
    c.rule(x,y+416,end,y+416,line);
    row(437,"绘制调用 / 三角形",integer(stats_.calls)+"   /   "+integer(stats_.indexed_triangles));
    row(473,"蒙皮上传",txt(double(stats_.dynamic_bytes)/1024,1)+" KiB",mint);
    row(509,"静态网格",txt(double(stats_.static_bytes)/1024,1)+" KiB");
    if (!lab) {
        row(547,"F4   蒙皮切换",stage_->gpu()?"GPU":"CPU",amber);
        row(583,"F3   收起面板",integer(scan.visible)+" 台机甲");
        return;
    }
    auto& s=field().counters();
    auto count=field().units().size();
    row(545,"提交 / 剔除",integer(scan.visible)+"  /  "+integer(scan.rejected));
    row(581,"LOD    近 / 中 / 远",integer(scan.levels[0])+"  /  "+integer(scan.levels[1])+"  /  "+integer(scan.levels[2]));
    row(617,"姿态组 / 活跃光束",integer(scan.palettes)+"  /  "+integer(field().beams().size()));
    row(653,"光束峰值 / 容量",integer(field().beams().peak())+"  /  "+integer(field().beams().capacity()));
    row(689,"已释放原始资源",txt(double(released_)/1024,1)+" KiB");
    c.rule(x,y+730,end,y+730,line);
    row(752,"T    决策线程",solver_==Solver::parallel?"4 个工作线程":"单线程",mint);
    row(788,"C    视锥剔除",options_.cull?"开启":"关闭",options_.cull?mint:amber);
    row(824,"L    分级细节",!stage_->gpu()?"CPU 全精度":options_.lod?"开启":"关闭",options_.lod?mint:amber);
    row(860,count==128?"F4   切换蒙皮":"蒙皮模式",stage_->gpu()?"GPU":"CPU",amber);
    c.text(x,c.h-79,16,soft,"1 至 5    切换机甲数量");
    c.text(x,c.h-50,17,chalk,"128      512      1024      2048      4096");
    c.rect(0,0,dock,85,carbon);
    c.logo(33,26);
    c.text(87,19,24,chalk,"机甲会战");
    c.text(87,51,14,soft,"S E N T I N E L    /    0 9");
    c.text(dock*.50f-36,20,28,mint,"青队    "+integer(s.kills[0]),1);
    c.text(dock*.50f,23,19,soft,"VS",.5f);
    c.text(dock*.50f+36,20,28,burn,integer(s.kills[1])+"    红队");
    c.text(dock*.50f,54,15,soft,"累计击破",.5f);
    c.text(dock-30,19,22,chalk,integer(count)+" 台    /    第 "+integer(s.step)+" 步",1);
    c.text(dock-30,52,16,hold_?amber:mint,hold_?"已暂停    /    N 单步":"实时模拟    /    60 Hz",1);
    c.rect(0,c.h-73,dock,73,carbon);
    c.text(33,c.h-49,18,soft,"滚轮  缩放       WASD  平移       H  全景       空格  暂停       N  单步       R  重置       Esc  机库");
    c.text(dock-32,c.h-49,18,mint,txt(options_.zoom)+" x",1);
}
} // namespace front
