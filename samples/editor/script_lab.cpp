#include "editor.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace studio {
namespace {
using namespace hue;
constexpr Color ink=IM_COL32(10,17,27,235);
constexpr std::array<Color,9> palette{violet,mint,blue,gold,IM_COL32(240,144,102,255),
                                    IM_COL32(72,204,209,255),red,IM_COL32(154,186,237,255),muted};
constexpr std::array captions{"Lua","移动","感知","协作","行为树","转向","触发器","事件","命令"};
void text_at(V p,Color c,const char* s,float size=17.f) {
    ui::GetWindowDrawList()->AddText(ui::GetFont(),size,p,c,s);
}
void meter(V p,float width,float ratio,Color c,float height=4) {
    auto* dl=ui::GetWindowDrawList();
    dl->AddRectFilled(p,p+V(width,height),hue::line,2);
    dl->AddRectFilled(p,p+V(width*std::clamp(ratio,0.f,1.f),height),c,2);
}
bool button(const char* name,bool on,float w=0) {
    if (on) {
        ui::PushStyleColor(ImGuiCol_Button,fill_on);
        ui::PushStyleColor(ImGuiCol_Text,mint);
    }
    const bool hit=ui::Button(name,{w,30});
    if (on) ui::PopStyleColor(2);
    return hit;
}
void heading(const char* caption) {
    const auto p=ui::GetCursorScreenPos();
    ui::GetWindowDrawList()->AddRectFilled(p+V(0,3),p+V(3,18),mint,1);
    text_at(p+V(12,0),white,caption,18);
    ui::Dummy({0,22});
}
void highlight(std::string_view code,V size) {
    ui::BeginChild("##source",size,ImGuiChildFlags_None,ImGuiWindowFlags_HorizontalScrollbar);
    float width=0;
    unsigned number=0;
    const auto origin=ui::GetCursorScreenPos()+V(11,10);
    auto* dl=ui::GetWindowDrawList();
    while (!code.empty()) {
        const auto end=code.find('\n');
        auto row=code.substr(0,end);
        code.remove_prefix(end==code.npos?code.size():end+1);
        V at=origin+V(0,float(number)*21);
        char digits[20]{};
        std::snprintf(digits,sizeof digits,"%02u",++number);
        text_at(at,IM_COL32(110,132,158,255),digits,16);
        at.x+=34;
        while (!row.empty()) {
            auto color=white;
            std::size_t n=1;
            auto first=static_cast<unsigned char>(row.front());
            if (row.starts_with("--")) { color=muted; n=row.size(); }
            else if (first=='"' || first=='\'') {
                color=gold;
                while (n<row.size() && row[n++]!=first) {}
            } else if (std::isalnum(first) || first=='_' || first>=128) {
                while (n<row.size()) {
                    auto c=static_cast<unsigned char>(row[n]);
                    if (!std::isalnum(c) && c!='_' && c<128) break;
                    ++n;
                }
                const auto key=row.substr(0,n);
                if (key=="if" || key=="then" || key=="end" || key=="local" ||
                    key=="else" || key=="return" || key=="and" || key=="or") color=violet;
                else if (key=="emit") color=mint;
                else if (std::isdigit(first)) color=blue;
            }
            dl->AddText(at,color,row.data(),row.data()+n);
            at.x+=ui::CalcTextSize(row.data(),row.data()+n).x;
            row.remove_prefix(n);
        }
        width=std::max(width,at.x-origin.x+22);
    }
    ui::Dummy({width,21.f*float(number)+22});
    ui::EndChild();
}
} // namespace

ScriptLab::ScriptLab(const Document& doc,const fs::path& root)
    :map_(doc.map),tree_(compile_rules(doc.graph.rules())),stage_(map_),root_(root) {
    embedded_=doc.script.has_value();
    reset(embedded_?*doc.script:read_script(root_/"mission.lua"));
    baseline_=*game().director().script();
    notice(embedded_?"已从关卡载入内嵌脚本。":"正在预览示例脚本。点击“写入关卡”可将当前版本加入编辑历史。");
}
void ScriptLab::notice(std::string msg,bool error) {
    message_=std::move(msg);
    warning_=error;
}
void ScriptLab::source(const Script& spec) {
    if (spec.source.size()>=buffer_.size()) throw std::invalid_argument("脚本超过 8192 字节");
    std::copy(spec.source.begin(),spec.source.end(),buffer_.begin());
    buffer_[spec.source.size()]=0;
    period_=spec.period;
}
void ScriptLab::reset(const Script& spec) {
    auto fresh=std::make_unique<Game>(map_,false,tree_,true);
    if (!fresh->reload(spec)) throw std::invalid_argument(fresh->director().error());
    source(spec);
    play_=std::move(fresh);
    faults_=0;
}
bool ScriptLab::apply(Script spec) {
    source(spec);
    if (!play_->reload(std::move(spec))) {
        notice("热更新被拒绝，当前版本保持运行    /    "+game().director().error(),true);
        return false;
    }
    editing_=false;
    notice("已热更新到 v"+std::to_string(game().director().version())+"，任务进度和计分已保留。");
    return true;
}
void ScriptLab::preset(bool fast) {
    const auto selected=read_script(root_/(fast?"sprint.lua":"mission.lua"),fast?60:120);
    watcher_.stop();
    fast_=fast;
    embedded_=false;
    manual_=false;
    baseline_=selected;
    apply(selected);
}
void ScriptLab::advance(unsigned steps) {
    for (unsigned i=0;i<steps;++i) play_->step({});
}
void ScriptLab::update_watch(std::chrono::nanoseconds elapsed) {
    using namespace std::chrono_literals;
    if (watcher_.active() && (poll_+=elapsed)>=250ms) {
        poll_=0ns;
        try {
            if (auto spec=watcher_.poll(period_)) {
                baseline_=*spec;
                apply(std::move(*spec));
            }
        } catch (const std::exception& e) { notice("等待脚本文件    /    "+std::string(e.what()),true); }
    }
}
void ScriptLab::trace() {
    const auto folder=ai::application_dir()/"userdata"/"profiles";
    fs::create_directories(folder);
    auto id=std::chrono::system_clock::now().time_since_epoch().count();
    const auto path=folder/("trace-"+std::to_string(id)+".json");
    export_profile(path,game());
    notice("已导出性能记录    /    "+utf8(path));
}

void ScriptLab::controls(Editor& app,V area) {
    const auto w=ui::GetContentRegionAvail().x;
    auto& director=game().director();
    heading("玩法脚本");
    ui::SameLine(w-139);
    ui::TextColored(rgba(violet),"Lua 5.4.8   /   v%u",director.version());
    if (button("脉冲接力",!fast_ && !embedded_,(w-8)*0.5f) && app.discard_script()) preset(false);
    app.record("luaBase");
    ui::SameLine();
    if (button("逆向加速",fast_,(w-8)*0.5f) && app.discard_script()) preset(true);
    app.record("luaFast");
    ui::Spacing();
    const auto path=root_/(fast_?"sprint.lua":"mission.lua");
    ui::TextColored(rgba(blue),"%s",embedded_?"scene.json  /  Lua":(fast_?"sprint.lua":"mission.lua"));
    ui::SameLine(w-184);
    auto follow=watcher_.active();
    ui::BeginDisabled(embedded_ || editing_ || modified());
    if (ui::Checkbox("监听文件",&follow)) {
        if (follow) {
            watcher_.follow(path,buffer_.data());
            notice("正在监听    /    "+utf8(path));
        } else watcher_.stop();
    }
    ui::EndDisabled();
    if (ui::IsItemHovered()) ui::SetTooltip("外部保存后自动热更新。连续两次读到相同内容才会载入。");
    ui::SameLine();
    if (button(editing_?"取消":"编辑",editing_,68)) {
        watcher_.stop();
        editing_=!editing_;
        if (!editing_ && director.script()) source(*director.script());
    }
    app.record("luaEdit");
    const V size{w,std::clamp(area.y-496,200.f,433.f)};
    if (editing_) {
        if (ui::InputTextMultiline("##code",buffer_.data(),buffer_.size(),size,ImGuiInputTextFlags_AllowTabInput))
            manual_=true;
        app.record("luaCode");
    } else highlight(buffer_.data(),size);
    ui::SetNextItemWidth(w-140);
    if (ui::SliderInt("脉冲周期  /  步",&period_,15,600,"%d",ImGuiSliderFlags_AlwaysClamp)) {
        manual_=true;
        watcher_.stop();
    }
    if (button("应用热更新   Ctrl+Enter",true,w*0.59f)) apply({buffer_.data(),period_});
    app.record("luaApply");
    ui::SameLine();
    ui::BeginDisabled(!director.script() || editing_ ||
        (director.script() && (director.script()->source!=buffer_.data() || director.script()->period!=period_)));
    if (button("写入关卡",false,-1)) {
        const auto spec=*director.script();
        try {
            app.session_.change("写入 Lua 玩法",[&](Document& doc){doc.script=spec;});
            baseline_=spec;
            manual_=false;
            notice("已写入关卡。返回编辑器后按 Ctrl+S 保存，Ctrl+Z 可撤销。");
        } catch (const std::exception& e) { notice(e.what(),true); }
    }
    app.record("luaAttach");
    ui::EndDisabled();
    ui::Spacing();
    heading("运行状态");
    auto metric=[&](const char* title,const char* value,Color c) {
        ui::TextDisabled("%s",title);
        ui::SameLine(w*0.44f);
        ui::TextColored(rgba(c),"%s",value);
    };
    char buf[150]{};
    const auto& state=director.ledger();
    std::snprintf(buf,sizeof buf,"%llu    /    %llu 分",static_cast<unsigned long long>(state.waves),
                  static_cast<unsigned long long>(state.points));
    metric("累计脉冲 / 得分",buf,gold);
    std::snprintf(buf,sizeof buf,"%.2fx    /    %.2fx",double(game().effects().player),double(game().effects().guards));
    metric("玩家 / 守卫速度",buf,white);
    std::snprintf(buf,sizeof buf,"%u    /    %u",director.rejected(),director.faults());
    metric("拒绝更新 / 运行错误",buf,(director.rejected()+director.faults())?red:mint);
    ui::Spacing();
    heading("Lua 内存");
    const auto heap=director.memory();
    std::snprintf(buf,sizeof buf,"%.2f KiB    /    %.2f KiB",double(heap.live)/1024,double(heap.peak)/1024);
    metric("当前 / 峰值",buf,mint);
    const auto p=ui::GetCursorScreenPos();
    meter(p,w,float(heap.live)/float(sentinel::script::Program::heap_limit),mint,6);
    ui::Dummy({w,6});
    std::snprintf(buf,sizeof buf,"%zu 次    /    %zu 次",heap.allocations,heap.denied);
    metric("分配 / 拒绝",buf,white);
    ui::TextDisabled("每个版本上限 256 KiB    /    备用版本 %.2f KiB",double(director.retained_bytes())/1024);
    if (ui::CollapsingHeader("脚本 API 与限制")) {
        ui::TextWrapped("每个固定步执行一次，最多 50000 条 Lua 指令。使用 local 声明变量。");
        ui::TextWrapped("tick, period, waves, points, last, powered, captures, repairs, alert");
        ui::TextWrapped("pulse (站 1-3, 半径 1-24)    award (分数 0-1000)");
        ui::TextWrapped("pace (玩家倍率, 守卫倍率)    范围均为 0.25-2");
        ui::TextWrapped("order (0 待命，1-3 单站，4 全站，5 充电)");
    }
}

void ScriptLab::viewport(Editor& app,V area) {
    auto p=ui::GetCursorScreenPos();
    const auto scale=ui::GetIO().DisplayFramebufferScale;
    auto& surface=app.surface_;
    surface.resize(std::max(1,int(area.x*scale.x)),std::max(1,int(area.y*scale.y)));
    auto& scene=stage_.compose(game(),area.x/area.y,false);
    const auto lens=std::clamp(area.x/area.y*0.64f,1.02f,1.16f);
    scene.camera=glm::scale(gfx::mat4(1),{lens,lens,1})*scene.camera;
    app.counters_=app.renderer_.draw(scene,app.source_.pipeline(),{},surface.width,surface.height,
                                    gfx::View::lit,surface.framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    auto* dl=ui::GetWindowDrawList();
    dl->PushClipRect(p,p+area,true);
    dl->AddImage(ImTextureID(surface.texture),p,p+area,{0,1},{1,0});
    auto project=[&](Vec coord,float y) {
        auto out=scene.project({coord.x,y,coord.z},{area.x,area.y});
        return p+V(out.x,out.y);
    };
    auto tag=[&](V pos,const char* name,Color c) {
        auto width=ui::CalcTextSize(name).x*0.5f;
        dl->AddRectFilled(pos-V(width+10,14),pos+V(width+10,14),ink,5);
        dl->AddRect(pos-V(width+10,14),pos+V(width+10,14),c,5);
        text_at(pos-V(width,10),c,name);
    };
    const auto& ledger=game().director().ledger();
    char buf[120]{};
    for (int i=0;i<3;++i) {
        auto at=map_.relays[i];
        auto focus=ledger.last==i+1;
        auto c=focus?gold:game().progress().powered[i]?mint:blue;
        std::snprintf(buf,sizeof buf,"%c   %s",char('A'+i),focus?"脉冲":game().progress().powered[i]?"通电":"待机");
        auto marker=project(at,2.2f)-V(0,18);
        if (marker.y<p.y+69) marker=project(at,0.2f)+V(at.x<0?75.f:-75.f,0);
        if (game().partner().active) {
            const auto delta=marker-project(game().partner().at,1.05f);
            if (std::abs(delta.x)<52 && std::abs(delta.y)<31) marker.x+=at.x<0?76.f:-76.f;
        }
        dl->AddLine(marker,project(at,1.3f),c,1.6f);
        tag(marker,buf,c);
        if (focus) {
            const auto delta=game().stats().ticks-ledger.last_tick;
            const auto r=1.42f+0.31f*std::sin(float(delta)*0.08f);
            for (int k=0;k<48;k+=2) {
                auto at_angle=[&](int j){return project(at+direction(float(j)*0.1308997f)*r,0.05f);};
                dl->AddLine(at_angle(k),at_angle(k+1),gold,2);
            }
        }
    }
    const auto& bot=game().partner();
    if (bot.active) {
        const auto center=project(bot.at,1.05f);
        dl->AddCircle(center,17,mint,30,1.8f);
        const auto pos=center+V(42,-34);
        dl->AddLine(center+V(12,-12),pos,mint,1.4f);
        tag(pos,"青羽",mint);
    }
    auto state=p+V(17,15);
    dl->AddRectFilled(state,state+V(194,35),ink,5);
    dl->AddCircleFilled(state+V(16,18),4,paused_?gold:mint);
    std::snprintf(buf,sizeof buf,"%s   /   TICK  %06llu",paused_?"暂停":"运行",
                  static_cast<unsigned long long>(game().stats().ticks));
    text_at(state+V(28,7),white,buf);
    std::snprintf(buf,sizeof buf,"已供电   %d / 3     ·     调查   %zu",game().progress().count(),
                  game().telemetry().investigations);
    state=p+V(area.x-ui::CalcTextSize(buf).x-43,15);
    dl->AddRectFilled(state,p+V(area.x-17,50),ink,5);
    text_at(state+V(13,7),white,buf);
    dl->PopClipRect();
    ui::Dummy(area);
}

void ScriptLab::profile(Editor& app,V area) {
    const auto p=ui::GetCursorScreenPos();
    auto* dl=ui::GetWindowDrawList();
    dl->AddRectFilled(p,p+area,panel);
    const auto& data=game().profile();
    auto sz=data.size();
    auto full=data.summary(data.width());
    auto lua=data.summary(0);
    char buf[142]{};
    const float cut=area.x*0.60f;
    const auto left=p+V(19,15);
    text_at(left,white,"CPU 时间线",19);
    std::snprintf(buf,sizeof buf,"%zu 步    /    单位 us",sz);
    text_at(left+V(127,2),muted,buf,16);
    const auto rhs=p+V(cut+19,15);
    text_at(rhs,white,"系统耗时",19);
    ui::SetCursorScreenPos(p+V(area.x-123,11));
    ui::BeginDisabled(!sz);
    if (button("导出轨迹",false,103)) {
        try { trace(); } catch(const std::exception& e) { notice(e.what(),true); }
    }
    app.record("luaExport");
    ui::EndDisabled();
    if (!sz) return;
    const auto graph=left+V(0,43);
    const float width=cut-38,height=area.y-115;
    dl->AddRectFilled(graph,graph+V(width,height),ink,3);
    const double ceiling=std::max(2.0,full.p95*1.35);
    for (int i=1;i<=3;++i) {
        float y=height*float(i)/4;
        dl->AddLine(graph+V(0,y),graph+V(width,y),hue::line);
    }
    V a{},b{};
    using sentinel::Profile;
    for (std::size_t i=0;i<sz;++i) {
        const float x=width*float(i+Profile::capacity-sz)/float(Profile::capacity-1);
        auto pt=[&](double us){return graph+V(x,height*(1-float(std::min(1.0,us/ceiling))));};
        auto total=data.micros(i,data.width());
        auto v=pt(total),s=pt(data.micros(i,0));
        if (i) {
            dl->AddLine(a,v,mint,1.65f);
            dl->AddLine(b,s,violet,1.75f);
        }
        if (total>ceiling) dl->AddCircleFilled(v,2.8f,gold);
        a=v; b=s;
    }
    std::size_t index=sz-1;
    const auto mouse=ui::GetIO().MousePos;
    const bool hover=ui::IsMouseHoveringRect(graph,graph+V(width,height));
    if (hover) {
        auto t=std::lround((mouse.x-graph.x)/width*float(Profile::capacity-1));
        index=std::size_t(std::clamp(t+long(sz)-long(Profile::capacity),0L,long(sz)-1));
        dl->AddLine({mouse.x,graph.y},{mouse.x,graph.y+height},white);
        ui::SetTooltip("第 %llu 步    /    总计 %.2f us    /    Lua %.2f us",
            static_cast<unsigned long long>(data.ticks()-sz+index+1),data.micros(index,data.width()),data.micros(index,0));
    }
    auto base=graph+V(0,height+11);
    const auto* fmt=area.x>890?"%s    P50  %.2f    P95  %.2f    峰值  %.2f":"%s    P50  %.1f   P95  %.1f   峰值  %.1f";
    std::snprintf(buf,sizeof buf,fmt,"整步",full.median,full.p95,full.peak);
    text_at(base,mint,buf,area.x>890?16.f:14.f);
    std::snprintf(buf,sizeof buf,fmt,"Lua ",lua.median,lua.p95,lua.peak);
    text_at(base+V(0,21),violet,buf,area.x>890?16.f:14.f);
    dl->AddLine(p+V(cut,15),p+V(cut,area.y-15),hue::line);
    const float col=area.x-cut-38;
    const float step=(area.y-61)/float(data.width());
    auto row_pos=rhs+V(0,38);
    double largest=0.1;
    std::array<double,9> times{};
    const auto count=std::min(data.width(),times.size());
    for (std::size_t i=0;i<count;++i) {
        times[i]=hover?data.micros(index,i):data.summary(i).p95;
        largest=std::max(largest,times[i]);
    }
    text_at(rhs+V(92,2),muted,hover?"选中步":"P95",16);
    for (std::size_t i=0;i<count;++i) {
        text_at(row_pos,muted,captions[i],std::min(16.f,step));
        meter(row_pos+V(62,step*0.39f),col-123,float(times[i]/largest),palette[i],5);
        std::snprintf(buf,sizeof buf,"%.2f",times[i]);
        text_at(row_pos+V(col-50,0),white,buf,std::min(16.f,step));
        row_pos.y+=step;
    }
}

bool ScriptLab::frame(Editor& app,std::chrono::nanoseconds elapsed) {
    const auto& io=ui::GetIO();
    auto key=[](ImGuiKey k){return ui::IsKeyPressed(k,false);};
    update_watch(elapsed);
    bool leave=false;
    if (io.KeyCtrl && key(ImGuiKey_Enter)) apply({buffer_.data(),period_});
    if (!io.WantTextInput && !io.KeyCtrl) {
        if (key(ImGuiKey_Space)) paused_=!paused_;
        if (key(ImGuiKey_N)) { paused_=true; advance(1); }
        leave=key(ImGuiKey_Escape) || key(ImGuiKey_F7);
    }
    if (!paused_) {
        Input input;
        if (!io.WantTextInput && !io.KeyCtrl) {
            input.movement={float(ui::IsKeyDown(ImGuiKey_D))-float(ui::IsKeyDown(ImGuiKey_A)),
                            float(ui::IsKeyDown(ImGuiKey_S))-float(ui::IsKeyDown(ImGuiKey_W))};
            input.interact=key(ImGuiKey_E);
            input.dash=key(ImGuiKey_LeftShift);
            input.lure=key(ImGuiKey_Q);
        }
        play_->advance(elapsed,input);
    }
    if (game().director().faults()!=faults_) {
        faults_=game().director().faults();
        notice((game().director().script()?"已回滚    /    ":"脚本已停用    /    ")+game().director().error(),true);
        if (!editing_ && !modified() && game().director().script()) source(*game().director().script());
    }
    auto size=io.DisplaySize;
    constexpr float top=62,bottom=33;
    float side=std::clamp(size.x*0.30f,397.f,516.f);
    float plot=std::clamp(size.y*0.27f,215.f,296.f);
    float width=size.x-side-3,height=size.y-top-bottom-plot-3;
    ui::SetNextWindowPos({0,0});
    ui::SetNextWindowSize(size);
    ui::PushStyleVar(ImGuiStyleVar_WindowPadding,V(0,0));
    ui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
    ui::PushStyleColor(ImGuiCol_WindowBg,bg);
    ui::Begin("##scriptLab",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
              ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollWithMouse);
    ui::PopStyleColor();
    ui::PopStyleVar(2);
    auto* dl=ui::GetWindowDrawList();
    const std::array<V,6> pts{V(20,24),V(34,16),V(48,24),V(20,24),V(48,38),V(34,46)};
    for (int i:{0,1,3,4}) dl->AddLine(pts[i],pts[i+1],mint,5);
    dl->AddLine(pts[5],V(20,38),mint,5);
    text_at({62,18},white,"SENTINEL",21);
    text_at({171,20},muted,"STUDIO");
    dl->AddLine({252,15},{252,47},hue::line);
    text_at({274,17},white,"Lua 玩法工作台",21);
    ui::SetCursorPos({std::max(446.f,width*0.5f-100),16});
    if (button(paused_?"继续   Space":"暂停   Space",!paused_,117)) paused_=!paused_;
    app.record("luaPause");
    ui::SameLine();
    if (button("单步   N",false,85)) { paused_=true; advance(1); }
    app.record("luaStep");
    ui::SameLine();
    ui::BeginDisabled(!game().director().script() || editing_ || modified());
    if (button("重置模拟",false,96)) {
        try { reset(*game().director().script()); notice("已重置模拟进度。"); }
        catch (const std::exception& e) { notice(e.what(),true); }
    }
    app.record("luaReset");
    ui::EndDisabled();
    ui::SetCursorPos({size.x-164,16});
    if (button("返回编辑器   Esc",false,145)) leave=true;
    app.record("luaLeave");
    ui::SetCursorPos({0,top});
    viewport(app,{width,height});
    ui::SetCursorPos({0,top+height+3});
    profile(app,{width,plot});
    const V room{side,size.y-top-bottom};
    ui::SetCursorPos({width+3,top});
    ui::PushStyleVar(ImGuiStyleVar_WindowPadding,V(18,16));
    ui::PushStyleVar(ImGuiStyleVar_ItemSpacing,V(8,room.y>825?9.f:6.f));
    ui::PushStyleColor(ImGuiCol_ChildBg,panel);
    ui::BeginChild("##scripting",room,ImGuiChildFlags_AlwaysUseWindowPadding);
    ui::PopStyleColor();
    try { controls(app,room); }
    catch (const std::exception& e) { notice(e.what(),true); }
    ui::EndChild();
    ui::PopStyleVar(2);
    const float y=size.y-bottom+7;
    dl->AddCircleFilled({18,y+10},4,warning_?red:mint);
    dl->PushClipRect({30,y-2},{size.x-281,size.y},true);
    text_at({32,y},warning_?red:muted,message_.c_str());
    dl->PopClipRect();
    if (ui::IsMouseHoveringRect({16,y-5},{size.x-282,size.y})) ui::SetTooltip("%s",message_.c_str());
    text_at({size.x-260,y},white,"固定步 60 Hz     /     指令上限 50,000");
    ui::End();
    return !leave || !app.discard_script();
}
} // namespace studio
