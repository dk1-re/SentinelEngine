#include "editor.hpp"
#include <glm/gtc/matrix_inverse.hpp>
#include <cmath>
#include <cstdio>

namespace studio {
namespace {
using namespace hue;
constexpr std::array<Color,4> colors{mint,gold,blue,violet};
constexpr std::array<const char*,4> codes{"A","B","C","D"};
constexpr Color ink=IM_COL32(11,18,28,247);
constexpr Color faint=IM_COL32(39,52,69,255);
constexpr std::array populations{128u,512u,1024u,2048u,4096u};

void text_at(V p,Color c,const char* text,float size=17) {
    ui::GetWindowDrawList()->AddText(ui::GetFont(),size,p,c,text);
}
void aligned(V p,Color c,const char* text) {
    text_at({p.x-ui::CalcTextSize(text).x,p.y},c,text);
}
void heading(const char* text) {
    auto* dl=ui::GetWindowDrawList();
    const auto p=ui::GetCursorScreenPos();
    dl->AddRectFilled(p+V(0,3),p+V(3,18),mint,1);
    text_at(p+V(12,0),white,text,18);
    ui::Dummy({0,22});
}
bool button(const char* name,bool active,float w,float h=29) {
    if (active) {
        ui::PushStyleColor(ImGuiCol_Button,fill_on);
        ui::PushStyleColor(ImGuiCol_Text,mint);
    }
    bool hit=ui::Button(name,{w,h});
    if (active) ui::PopStyleColor(2);
    return hit;
}
void stroke(ImDrawList* dl,V a,V b,Color color) {
    dl->AddLine(a,b,color,1);
}
} // namespace

TrafficLab::TrafficLab(const Map& map):map_(map),run_(map,1),stage_(map) {
    reset(std::min(std::size_t{1024},run_.capacity()));
}
TrafficLab::~TrafficLab() { stop_.request_stop(); }
void TrafficLab::reset(std::size_t count) {
    run_.spawn(count);
    result_.reset();
    history_.clear();
    dropped_=0;
    clock_=sentinel::FixedClock{};
}
void TrafficLab::advance(unsigned ticks) {
    for (unsigned i=0;i<ticks;++i) {
        history_.push_back(run_.step(solver_,&pool_));
        if (history_.size()>180) history_.pop_front();
    }
}
void TrafficLab::compare() {
    if (measuring()) return;
    paused_=true;
    result_.reset();
    stop_=std::stop_source{};
    message_="已暂停实时模拟，正在对相同快照逐步比较三种算法。";
    future_=std::async(std::launch::async,[snapshot=run_,stop=stop_.get_token()] {
        return snapshot.compare(60,6,4,stop);
    });
}

void TrafficLab::viewport(Editor& app,V area) {
    const auto p=ui::GetCursorScreenPos();
    auto& io=ui::GetIO();
    ui::InvisibleButton("##route_map",area,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight);
    const bool hover=ui::IsItemHovered();
    if (hover) {
        const float old=zoom_;
        zoom_=std::clamp(zoom_*std::pow(1.16f,io.MouseWheel),0.8f,4.f);
        const auto local=io.MousePos-p-area*0.5f;
        pan_=local-(local-pan_)*(zoom_/old);
        if (ui::IsMouseDown(2)) pan_+=io.MouseDelta;
        pan_.x=std::clamp(pan_.x,-area.x*zoom_*0.48f,area.x*zoom_*0.48f);
        pan_.y=std::clamp(pan_.y,-area.y*zoom_*0.48f,area.y*zoom_*0.48f);
    }
    auto& surface=app.surface_;
    surface.resize(std::max(1,int(area.x*io.DisplayFramebufferScale.x)),
                   std::max(1,int(area.y*io.DisplayFramebufferScale.y)));
    auto& frame=stage_.transport(map_,run_,area.x/area.y,zoom_,
        {pan_.x*2/area.x,-pan_.y*2/area.y},visible_);
    auto project=[&](Vec pos,float y=0.04f) {
        auto px=frame.project({pos.x,y,pos.z},{area.x,area.y});
        return p+V(px.x,px.y);
    };
    app.marks_["labFloor"]=project({8.0f,0});
    app.marks_["labOrigin"]=project({0,0});
    if (hover && !measuring() && (ui::IsMouseClicked(0) || ui::IsMouseClicked(1))) {
        auto local=(io.MousePos-p)/area;
        const auto inverse=glm::inverse(frame.camera);
        const auto near_p=inverse*gfx::vec4(local.x*2-1,1-local.y*2,-1,1);
        const auto far_p=inverse*gfx::vec4(local.x*2-1,1-local.y*2,1,1);
        const auto hit=near_p+(far_p-near_p)*((0.04f-near_p.y)/(far_p.y-near_p.y));
        bool move=ui::IsMouseClicked(0);
        const Vec at{hit.x,hit.z};
        if (move?run_.move_pad(selected_,at):run_.avoid(at)) {
            result_.reset();
            message_=move?"已移动站点，仅重建对应的方向场。右键可设置绕行区。":
                "红色范围内的通行代价提高到 9 倍。路线可绕行，仍可穿过。";
        } else message_="请在可达地面操作，并让站点之间保持至少 2.5 米间距。";
    }
    app.counters_=app.renderer_.draw(frame,app.source_.pipeline(),{},surface.width,surface.height,
                                     gfx::View::lit,surface.framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    auto* dl=ui::GetWindowDrawList();
    dl->PushClipRect(p,p+area,true);
    dl->AddImage(ImTextureID(surface.texture),p,p+area,{0,1},{1,0});
    if (heat_) {
        std::array<unsigned,540> counts{};
        for (const auto& a:run_.crowd().agents()) {
            const int x=std::clamp(int(a.at.x+15),0,29),z=std::clamp(int(a.at.z+9),0,17);
            ++counts[z*30+x];
        }
        for (int j=0;j<540;++j) {
            if (!counts[j]) continue;
            const Vec corner{float(j%30-15),float(j/30-9)};
            const auto count=counts[j];
            auto color=count>12?IM_COL32(255,75,69,164):count>5?IM_COL32(255,177,65,143):
                IM_COL32(43,232,196,30+count*10);
            dl->AddQuadFilled(project(corner),project(corner+Vec{1,0}),project(corner+Vec{1,1}),
                              project(corner+Vec{0,1}),color);
        }
    }
    const auto& grid=run_.grid();
    const auto& field=run_.fields()[selected_];
    if (arrows_) {
        const int stride=zoom_>1.65f?3:5;
        for (int row=2;row<grid.height();row+=stride) {
            for (int col=2;col<grid.width();col+=stride) {
                const int cell=row*grid.width()+col;
                const auto next=field.next(cell);
                if (next<0 || next==cell) continue;
                const auto a=project(grid.position(cell));
                auto v=project(grid.position(next))-a;
                v=v/std::max(std::hypot(v.x,v.y),0.1f);
                V side{-v.y,v.x};
                auto color=(colors[selected_]&0x00ffffffu)|0xc0000000u;
                dl->AddLine(a-v*6,a+v*5,color,1.7f);
                dl->AddTriangleFilled(a+v*8,a+v+side*3.6f,a+v-side*3.6f,color);
            }
        }
    }
    if (run_.zone()) {
        std::array<V,48> ring;
        for (int i=0;i<48;++i) ring[i]=project(*run_.zone()+direction(float(i)*0.130899694f)*Traffic::zone_radius);
        dl->AddConvexPolyFilled(ring.data(),int(ring.size()),IM_COL32(255,94,66,48));
        const auto at=project(*run_.zone());
        dl->AddRectFilled(at-V(33,12),at+V(33,12),ink,4);
        text_at(at-V(12,9),red,"×9");
    }
    for (unsigned i=0;i<4;++i) {
        const auto center=project(run_.pad(i));
        const auto tint=colors[i];
        const auto marker=center-V(0,26+std::min(26.f,area.y/30*zoom_));
        dl->AddLine(marker+V(0,12),center,tint,2);
        dl->AddRectFilled(marker-V(15,14),marker+V(15,14),i==selected_?tint:ink,5);
        dl->AddRect(marker-V(15,14),marker+V(15,14),tint,5,0,1.5f);
        text_at(marker-V(6,11),i==selected_?bg:tint,codes[i],20);
    }
    char buf[160]{};
    std::snprintf(buf,sizeof buf,"%s    /    TICK %06llu",paused_?"暂停":"运行中",
                  static_cast<unsigned long long>(run_.crowd().tick()));
    dl->AddRectFilled(p+V(13,12),p+V(215,43),ink,4);
    dl->AddCircleFilled(p+V(28,27),4.5f,paused_?gold:mint,12);
    text_at(p+V(41,18),white,buf);
    std::snprintf(buf,sizeof buf,"%.0f%%    /    %zu 可见    /    %u Draws",zoom_*100.0,visible_,app.counters_.calls);
    aligned(p+V(area.x-19,17),muted,buf);
    dl->PopClipRect();
}

void TrafficLab::sidebar(Editor& app,V area) {
    const bool small=area.y<810;
    const float width=ui::GetContentRegionAvail().x;
    const auto n=run_.crowd().agents().size();
    char buf[128]{};
    heading("仿真配置");
    ui::TextDisabled("运输机数量");
    ui::BeginDisabled(measuring());
    const float cell=(width-4*5)/5;
    ui::PushStyleVar(ImGuiStyleVar_ItemSpacing,V(5,small?5.f:8.f));
    for (unsigned i=0;i<populations.size();++i) {
        const auto count=populations[i];
        ui::BeginDisabled(count>run_.capacity());
        if (i) ui::SameLine();
        if (button(std::to_string(count).c_str(),count==n,cell)) reset(count);
        app.record(("size"+std::to_string(count)).c_str());
        ui::EndDisabled();
    }
    ui::TextDisabled("邻居查询与更新");
    constexpr std::array names{"全量遍历","网格索引","并行网格"};
    for (int i=0;i<3;++i) {
        if (i) ui::SameLine();
        if (button(names[i],solver_==methods[i],(width-10)/3)) {
            solver_=methods[i];
            history_.clear();
        }
        app.record(method_keys[i]);
    }
    ui::PopStyleVar();
    ui::EndDisabled();
    if (!small) ui::Spacing();
    ui::Separator();
    heading("运输站点");
    std::array<unsigned,4> population{};
    for (const auto& a:run_.crowd().agents()) ++population.at(a.group);
    for (unsigned i=0;i<4;++i) {
        const auto origin=ui::GetCursorScreenPos();
        const float h=small?25.f:34.f;
        ui::PushID(int(i));
        if (ui::Selectable("##target",selected_==i,0,{width,h})) selected_=i;
        ui::PopID();
        app.record(("target"+std::to_string(i)).c_str());
        const auto pos=origin+V(8,h/2-9);
        ui::GetWindowDrawList()->AddCircleFilled(pos+V(5,9),4.5f,colors[i],12);
        text_at(pos+V(20,0),colors[i],codes[i]);
        const auto station=run_.pad(i);
        std::snprintf(buf,sizeof buf,"%+.1f,  %+.1f",double(station.x),double(station.z));
        text_at(pos+V(53,0),muted,buf);
        std::snprintf(buf,sizeof buf,"%u 架前往",population[i]);
        aligned(pos+V(width-20,0),white,buf);
    }
    if (!small) {
        ui::TextDisabled("A 与 B 往返    /    C 与 D 往返");
        ui::Spacing();
    }
    ui::Separator();
    heading("导航图层");
    ui::Checkbox("方向场",&arrows_);
    app.record("flow");
    ui::SameLine();
    ui::Checkbox("密度",&heat_);
    app.record("heat");
    ui::SameLine();
    if (chip("复位视角")) { pan_={}; zoom_=1; }
    if (heat_) ui::TextDisabled("每平方米    绿 1-5    黄 6-12    红 13+");
    ui::BeginDisabled(measuring());
    if (button(run_.zone()?"清除绕行区":"中心设置绕行区",run_.zone().has_value(),width)) {
        if (run_.zone()) run_.avoid({});
        else run_.avoid(Vec{0,0});
        result_.reset();
        message_=run_.zone()?"绕行区通行代价升至 9 倍，四张方向场已更新。":"已恢复正常通行代价。";
    }
    app.record("zone");
    ui::EndDisabled();
    if (!small) ui::Spacing();
    ui::Separator();
    heading("同场性能对照");
    if (!small) ui::TextDisabled("同一起点   ·   预热 6 步   ·   采样 60 步");
    if (measuring()) {
        if (button("对照中    /    点击取消",false,width)) stop_.request_stop();
    } else if (button("运行三组对照",true,width,33)) compare();
    app.record("compare");
    if (result_) {
        const auto& result=*result_;
        const auto p=ui::GetCursorScreenPos();
        const float row=small?24.f:30.f;
        text_at(p,muted,"算法");
        aligned(p+V(width*0.68f,0),muted,"中位 ms");
        aligned(p+V(width,0),muted,"P95 ms");
        for (unsigned i=0;i<3;++i) {
            const auto& t=result.trials[i].time;
            const V at=p+V(0,row*(i+1));
            const Color tint=i==2?mint:white;
            text_at(at,tint,names[i]);
            std::snprintf(buf,sizeof buf,"%.3f",t.median);
            aligned(at+V(width*0.68f,0),tint,buf);
            std::snprintf(buf,sizeof buf,"%.3f",t.p95);
            aligned(at+V(width,0),tint,buf);
        }
        ui::Dummy({width,row*4});
        const auto speedup=result.trials[0].time.median/std::max(0.000001,result.trials[2].time.median);
        std::snprintf(buf,sizeof buf,"%s    /    全量对并行 %.2f 倍",result.equal?"逐步一致":"状态有差异",speedup);
        label(buf,result.equal?mint:red);
    } else if (!small) {
        ui::TextWrapped("从当前状态复制三份快照，逐步核对位置、速度、目的地和送达次数。");
    }
}

void TrafficLab::graph(V area) {
    const auto p=ui::GetCursorScreenPos();
    auto* d=ui::GetWindowDrawList();
    const float split=area.x*0.60f;
    std::vector<double> times;
    times.reserve(history_.size());
    for (const auto& row:history_) times.push_back(row.total_ms);
    const auto summary=distribution(std::move(times));
    const auto latest=history_.empty()?ai::CrowdStep{}:history_.back();
    const double limit=std::max(0.1,summary.p95*1.65);
    const auto n=run_.crowd().agents().size();
    const auto checks=latest.stats.candidates;
    const double reduced=history_.empty() || n<2?0.0:100.0*(1.0-double(checks)/double(n*(n-1)));
    char buf[160]{};
    const float floor=area.y-20;
    const auto chart=p+V(18,51);
    const float h=floor-51, w=split-40;
    d->AddRectFilled(p,p+area,panel);
    stroke(d,p+V(split,13),p+V(split,area.y-13),hue::line);
    text_at(p+V(18,14),white,"CPU 单步耗时",18);
    std::snprintf(buf,sizeof buf,"中位 %.3f    /    P95 %.3f ms",summary.median,summary.p95);
    aligned(p+V(split-20,16),mint,buf);
    d->AddRectFilled(chart,chart+V(w,h),bg,4);
    for (int i=1;i<4;++i) {
        stroke(d,chart+V(0,h*i/4),chart+V(w,h*i/4),faint);
        stroke(d,chart+V(w*i/4,0),chart+V(w*i/4,h),faint);
    }
    V previous{};
    for (std::size_t i=0;i<history_.size();++i) {
        const auto u=float(i+180-history_.size())/179;
        const auto v=float(std::min(1.0,history_[i].total_ms/limit));
        auto pos=chart+V(w*u,h*(1-v));
        if (i) {
            d->AddQuadFilled(previous,pos,{pos.x,chart.y+h},{previous.x,chart.y+h},IM_COL32(60,225,185,38));
            d->AddLine(previous,pos,mint,1.7f);
        }
        if (v>=1) d->AddCircleFilled(pos,2.5f,gold,8);
        previous=pos;
    }
    std::snprintf(buf,sizeof buf,"上限 %.2f ms",limit);
    text_at(chart+V(8,4),muted,buf,14);
    const auto left=p+V(split+21,14);
    const float step=(area.x-split-26)*0.50f;
    const float gap=(area.y-16)*0.5f;
    const auto metric=[&](V point,const char* title,Color c,const char* value) {
        text_at(point,muted,title,16);
        text_at(point+V(0,21),c,value,area.y<150?20.f:25.f);
    };
    std::snprintf(buf,sizeof buf,"%llu",static_cast<unsigned long long>(checks));
    metric(left,"候选检查 / 步",white,buf);
    std::snprintf(buf,sizeof buf,"%.2f%%",reduced);
    metric(left+V(step,0),"相对全量减少",mint,buf);
    std::snprintf(buf,sizeof buf,"%llu",static_cast<unsigned long long>(latest.stats.deliveries));
    metric(left+V(0,gap),"累计送达",gold,buf);
    std::snprintf(buf,sizeof buf,"%zu",run_.builds());
    metric(left+V(step,gap),"方向场构建",blue,buf);
    ui::Dummy(area);
}

bool TrafficLab::frame(Editor& app,std::chrono::nanoseconds elapsed) {
    using namespace std::chrono_literals;
    if (measuring() && future_.wait_for(0ms)==std::future_status::ready) {
        try {
            result_=future_.get();
            message_=result_->equal?"三组算法的每一步均一致。对照数据只包含 CPU 模拟，按空格继续。":
                "算法结果不一致，请检查输入。";
        } catch (const std::exception& e) {
            message_=stop_.stop_requested()?"已取消对照。按空格继续。":e.what();
        }
    }
    if (!measuring()) {
        if (ui::IsKeyPressed(ImGuiKey_Space,false)) paused_=!paused_;
        if (ui::IsKeyPressed(ImGuiKey_N,false)) { paused_=true; advance(1); }
        if (!paused_) {
            auto plan=clock_.consume(elapsed*speed_);
            dropped_+=plan.dropped;
            advance(plan.steps);
        }
    }
    bool open=!(ui::IsKeyPressed(ImGuiKey_Escape,false) || ui::IsKeyPressed(ImGuiKey_F10,false));
    const V size=ui::GetIO().DisplaySize;
    const float top=62,bottom=32;
    const float side=std::clamp(size.x*0.215f,319.f,374.f);
    const float plot=std::clamp(size.y*0.176f,132.f,190.f);
    const float map_w=size.x-side-3, map_h=size.y-top-bottom-plot-3;
    ui::SetNextWindowPos({0,0});
    ui::SetNextWindowSize(size);
    ui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
    ui::PushStyleVar(ImGuiStyleVar_WindowRounding,0);
    ui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
    ui::PushStyleColor(ImGuiCol_WindowBg,bg);
    ui::Begin("##trafficLab",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
              ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings);
    ui::PopStyleColor();
    ui::PopStyleVar(3);
    auto* dl=ui::GetWindowDrawList();
    dl->AddLine({20,24},{34,16},mint,5);
    dl->AddLine({34,16},{48,24},mint,5);
    dl->AddLine({20,24},{47,38},mint,5);
    dl->AddLine({47,38},{34,46},mint,5);
    dl->AddLine({34,46},{20,38},mint,5);
    text_at({62,18},white,"SENTINEL",21);
    text_at({171,20},muted,"STUDIO");
    stroke(dl,{252,15},{252,47},hue::line);
    text_at({274,17},white,"群体导航实验室",21);
    ui::SetCursorPos({std::max(443.f,map_w*0.5f-90),16});
    ui::BeginDisabled(measuring());
    if (button(paused_?"继续  Space":"暂停  Space",!paused_,115,31)) paused_=!paused_;
    app.record("trafficPause");
    ui::SameLine();
    if (button("单步  N",false,82,31)) { paused_=true; advance(1); }
    app.record("trafficStep");
    ui::SameLine();
    if (button("重置",false,66,31)) reset(run_.crowd().agents().size());
    app.record("trafficReset");
    ui::SameLine(0,18);
    for (unsigned k:{1u,2u,4u}) {
        if (k!=1) ui::SameLine(0,4);
        if (button((std::to_string(k)+"x").c_str(),k==speed_,39,31)) speed_=k;
    }
    ui::EndDisabled();
    ui::SetCursorPos({size.x-163,16});
    if (button("返回编辑器   Esc",false,144,31)) open=false;
    app.record("leaveLab");
    ui::SetCursorPos({0,top});
    viewport(app,{map_w,map_h});
    ui::SetCursorPos({0,top+map_h+3});
    graph({map_w,plot});
    const auto area=V(side,size.y-top-bottom);
    ui::SetCursorPos({map_w+3,top});
    ui::PushStyleColor(ImGuiCol_ChildBg,panel);
    ui::PushStyleVar(ImGuiStyleVar_WindowPadding,V(17,16));
    ui::PushStyleVar(ImGuiStyleVar_ItemSpacing,V(7,area.y<810?5.f:9.f));
    ui::BeginChild("settings",area,ImGuiChildFlags_AlwaysUseWindowPadding);
    sidebar(app,area);
    ui::EndChild();
    ui::PopStyleVar(2);
    ui::PopStyleColor();
    const float y=size.y-bottom+7;
    dl->AddCircleFilled({19,y+9},4,mint,10);
    text_at({32,y},muted,message_.c_str());
    char info[144]{};
    std::snprintf(info,sizeof info,"%zu 架   /   %d × %d 网格   /   %zu 工作线程   /   丢步 %llu",
        run_.crowd().agents().size(),run_.grid().width(),run_.grid().height(),pool_.size(),
        static_cast<unsigned long long>(dropped_));
    aligned({size.x-17,y},white,info);
    ui::End();
    return open;
}
} // namespace studio
