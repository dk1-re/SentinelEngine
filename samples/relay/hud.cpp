#include "hud.hpp"

#include <Windows.h>
#include <set>
#include <cwchar>

namespace relay {
namespace {
using sentinel::gfx::vec3;
constexpr vec4 mint{0.32f,1,0.82f,1}, gold{1,0.75f,0.29f,1}, red{1,0.38f,0.31f,1},
               white{0.96f,0.98f,1,1}, soft{0.65f,0.75f,0.83f,1}, ink{0.024f,0.055f,0.095f,0.96f};
const auto chars = L"中继站重启器收集激活撤离平台已解锁东侧关闭闸门通行"
                   L"移动冲刺交互碰撞调试暂停继续重新开始警戒发现捕获回到起点"
                   L"按下完成全部任务成功前往用时次数再来一局空格键"
                   L"模型实例绘制调用四叉树节点触发区域物理检测静态体帧率"
                   L"加载资源热更读缓存失败保留旧版本正在已刷新场景视线范围"
                   L"扫描无人机方向与碰撞可见守卫激活信号准备就绪等待"
                   L"秒提示关卡供电隔断墙面障碍就位控制状态变更量式排除取置被渲染法线阴影演示接管"
                   L"航巡逻查声追踪目标翼包抄拦截搜索原地击执支援指令最后沿野外常协同去练拟没有切换为优先选择命未满足感知共享记忆内确认情报音间当路径规划导终网滑展冷却诱饵板单步"
                   L"丢条件证据"
                   L"青羽得分脉冲脚本停用";
std::wstring two(std::uint64_t value) {
    return (value < 10 ? L"0" : L"") + std::to_wstring(value);
}
std::wstring elapsed(std::uint64_t tick) { return two(tick/3600) + L":" + two((tick/60)%60); }
} // namespace

Hud::Hud() {
    // Rasterize local system glyphs once. The atlas, HUD quads and debug lines
    // are submitted through one OpenGL draw, with no window DC drawing.
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = atlas_size;
    info.bmiHeader.biHeight = -atlas_size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits{};
    auto dc = CreateCompatibleDC(nullptr);
    auto dib = CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    auto font = CreateFontW(-36,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    auto latin = CreateFontW(-39,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    if (!dc || !dib || !bits || !font || !latin) {
        DeleteObject(dib); DeleteObject(font); DeleteObject(latin); DeleteDC(dc);
        throw std::runtime_error("cannot create font atlas");
    }
    auto old_bitmap = SelectObject(dc,dib);
    auto old_font = SelectObject(dc,font);
    PatBlt(dc,0,0,atlas_size,atlas_size,BLACKNESS);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,RGB(255,255,255));
    std::set<wchar_t> letters(chars, chars+std::wcslen(chars));
    for (wchar_t c=32;c<127;++c) letters.insert(c);
    int x=8, y=8;
    bool full=false;
    for (auto c : letters) {
        SelectObject(dc,c<127?latin:font);
        SIZE extent{};
        GetTextExtentPoint32W(dc,&c,1,&extent);
        const int w=extent.cx+4, h=extent.cy+4;
        if (x+w+2>=atlas_size) { x=8; y+=72; }
        if (y+h+3>=atlas_size) { full=true; break; }
        TextOutW(dc,x+2,y+2,&c,1);
        glyphs_[c] = {vec2(x,y)/float(atlas_size),vec2(x+w,y+h)/float(atlas_size),float(extent.cx),float(h)};
        x+=w+3;
    }
    GdiFlush();
    pixels_.resize(atlas_size*atlas_size);
    for (std::size_t i=0;i<pixels_.size();++i) pixels_[i]=static_cast<std::uint8_t*>(bits)[4*i];
    pixels_[0]=255;
    SelectObject(dc,old_bitmap);
    SelectObject(dc,old_font);
    DeleteObject(font); DeleteObject(latin); DeleteObject(dib); DeleteDC(dc);
    if (full) throw std::runtime_error("font atlas exhausted");
}

void Hud::text(vec2 p,float size,std::wstring_view word,vec4 tint,float anchor) {
    const float ratio=size/36.0f;
    auto glyph = [&](wchar_t ch) -> const Glyph& {
        const auto it = glyphs_.find(ch);
        return it==glyphs_.end()?glyphs_.at(L'?'):it->second;
    };
    for (const auto c : word) p.x -= glyph(c).width*ratio*anchor;
    for (const auto c : word) {
        const auto& g=glyph(c);
        ui_.quad(p-vec2(2,g.height*0.5f)*ratio,vec2(g.width+4,g.height)*ratio,tint,g.uv0,g.uv1);
        p.x+=g.width*ratio;
    }
}

void Hud::key(float x,float width,const wchar_t* name,const wchar_t* action) {
    const auto y=ui_.size.y-40;
    ui_.quad({x,y-16},{width,32},{0.15f,0.22f,0.30f,1});
    ui_.quad({x,y+15},{width,2},{0.29f,0.4f,0.48f,1});
    text({x+width*0.5f,y-1},15,name,white,0.5f);
    text({x+width+10,y},17,action,soft);
}

void Hud::debug(const Game& game,const sentinel::gfx::Frame& frame,const Diagnostic& info) {
    const auto project=[&](Vec p) { return frame.project({p.x,0.08f,p.z},ui_.size); };
    auto bounds=[&](Box b,vec4 tint,float w) {
        const auto a=project(b.lo), c=project(b.hi);
        const auto d=project({b.lo.x,b.hi.z}), e=project({b.hi.x,b.lo.z});
        ui_.line(a,d,w,tint); ui_.line(d,c,w,tint);
        ui_.line(c,e,w,tint); ui_.line(e,a,w,tint);
    };
    auto circle=[&](Vec p,float r,vec4 tint) {
        auto last=project(p+Vec{r,0});
        for(int i=1;i<=36;++i) {
            const auto next=project(p+direction(float(i)*0.174533f)*r);
            ui_.line(last,next,2,tint);
            last=next;
        }
    };
    const auto cells=game.space().partitions();
    for (auto b : cells) bounds(b,{0.28f,0.69f,1,0.35f},1.5f);
    for (auto c : game.space().colliders()) {
        auto tint=c.sensor?gold:mint;
        if (c.radius>0) circle(c.bounds.center(),c.radius,tint);
        else bounds(c.bounds,tint,2.0f);
    }
    circle(game.pilot().at,pilot_radius,white);
    for (const auto& hit : game.contacts()) {
        ui_.line(project(hit.center),project(hit.center+hit.normal),4,red);
    }
    for (const auto& cone : frame.cones) {
        Vec p{cone.origin_axis.x,cone.origin_axis.y};
        for (int i=0;i<cone.samples;i+=7) {
            const auto a=std::atan2(cone.origin_axis.w,cone.origin_axis.z)
                       + (2*float(i)/float(cone.samples-1)-1)*cone.limits.x;
            ui_.line(project(p),project(p+direction(a)*cone.ranges[i]),1.3f,red);
        }
    }
    ui_.quad({0,0},{ui_.size.x,82},vec4(vec3(ink),1));
    const auto row=[&](int n,const wchar_t* label,std::size_t count) {
        const float x=ui_.size.x/2-360+float(n)*120;
        text({x,22},15,label,soft,0.5f);
        text({x,53},21,n==0 && count==0?L"--":std::to_wstring(count),mint,0.5f);
    };
    row(0,L"帧率",info.fps);
    row(1,L"模型实例",info.draws.instances);
    row(2,L"绘制调用",info.draws.calls);
    row(3,L"四叉树节点",cells.size());
    row(4,L"碰撞体",game.space().colliders().size());
    row(5,L"资源读取",info.assets.reads);
    row(6,L"资源版本",info.assets.publications);
}

void Hud::inspector(const Game& game,const sentinel::gfx::Frame& frame,const Diagnostic& info) {
    const float h=ui_.size.y, left=ui_.size.x-inspector_width;
    const float x=left+26, end=ui_.size.x-26;
    const float y0=(h-1000)*0.5f;
    constexpr vec4 blue{0.31f,0.79f,1,1}, violet{0.83f,0.65f,1,1}, muted{0.42f,0.54f,0.65f,1};
    constexpr vec4 rule{0.15f,0.23f,0.31f,1}, panel{0.035f,0.073f,0.125f,0.99f};
    constexpr std::array palette{red,blue,gold,violet,mint,blue,gold,violet};
    constexpr std::array names{L"航线巡逻",L"调查声源",L"追踪目标",L"侧翼包抄",L"前方拦截",L"搜索区域",L"原地扫描"};
    constexpr std::array branches{L"确认目击",L"收到支援指令",L"丢失目标",L"发现声源",L"无条件",L"目击证据",L"共享情报"};
    const auto count=game.map().flights.size();
    const auto chosen=info.selected<=count ? info.selected : 1;
    const auto tint=palette.at(chosen-1);
    const auto& contact=game.squad().contact();
    const auto tick=game.mission_ticks();
    const bool visual=contact && contact->observation.source==ai::Source::visual;
    const auto age=contact ? tick-contact->observation.tick : 0;
    const bool live=visual && age==0;
    const auto project=[&](Vec p) { return frame.project({p.x,0.12f,p.z},ui_.size); };
    const auto number=[](float value) {
        const int n=int(std::round(value*10.0f));
        return std::wstring(n<0?L"-":L"")+std::to_wstring(std::abs(n)/10)+L"."+std::to_wstring(std::abs(n)%10);
    };
    const auto coord=[&](Vec p) { return number(p.x)+L",  "+number(p.z); };
    const auto diamond=[&](vec2 p,float r,vec4 color) {
        const vec2 a{r,0}, b{0,r};
        ui_.triangle(p+a,p+b,p-a,color);
        ui_.triangle(p-a,p-b,p+a,color);
    };
    // Paths use the actual unconsumed A* waypoints, never a line to the player.
    const Drone* focus=nullptr;
    for (bool selected : {false,true}) {
        game.entities().each<Drone>([&](sentinel::Entity,const Drone& d) {
            if ((d.id==chosen)!=selected) return;
            if (selected) focus=&d;
            const auto color=palette.at(d.id-1);
            if (!d.path || d.path.revision!=game.grid().revision()) return;
            auto p=project(d.at);
            for (auto k=d.waypoint;k<d.path.points.size();++k) {
                const auto q=project(d.path.points[k]);
                ui_.line(p,q,selected?7.0f:5.0f,{0.02f,0.04f,0.07f,0.74f});
                const float n=glm::length(q-p);
                if (n>0.01f) {
                    const vec2 axis=(q-p)/n;
                    for (float i=0;i<n;i+=15.0f) {
                        ui_.line(p+axis*i,p+axis*std::min(i+10.0f,n),selected?3.8f:2.7f,color);
                    }
                }
                const float size=k+1==d.path.points.size()?10.5f:5.5f;
                diamond(q,size+2,ink);
                diamond(q,size,color);
                diamond(q,size-3,ink);
                p=q;
            }
        });
    }
    if (contact && !live) {
        const vec2 p=project(contact->observation.at);
        for (int j=0;j<4;++j) {
            const vec2 a{j&1?1.0f:-1.0f,j&2?1.0f:-1.0f};
            ui_.line(p+a*17.0f,p+a*vec2(17,8),3,visual?red:gold);
            ui_.line(p+a*17.0f,p+a*vec2(8,17),3,visual?red:gold);
        }
    }
    game.entities().each<Drone>([&](sentinel::Entity,const Drone& d) {
        const auto color=palette.at(d.id-1);
        const auto point=frame.project({d.at.x,1.52f,d.at.z},ui_.size);
        const auto p=point-vec2(0,23);
        ui_.quad(p-vec2(17,13),{34,26},d.id==chosen?color:ink);
        ui_.quad(p-vec2(17,-11),{34,2},color);
        ui_.triangle(p+vec2(-5,13),p+vec2(5,13),p+vec2(0,18),color);
        text(p,16,two(d.id),d.id==chosen?ink:color,0.5f);
        const float span=(left-56)/float(count);
        const float start=28+float(d.id-1)*span;
        const float y=h-128;
        ui_.quad({start,y-31},{span-10,62},d.id==chosen?vec4(vec3(color)*0.20f,1):ink);
        ui_.quad({start,y-31},{4,62},color);
        text({start+16,y},20,two(d.id),color);
        text({start+55,y},count>5?15.0f:18.0f,names.at(std::size_t(d.intent.action)),white);
        if (count<=5) text({start+span-28,y},15,d.sees?L"可见":L"视野外",d.sees?red:soft,1);
    });
    const auto state=!contact?L"正常巡逻":(!visual?L"声源调查":(live?L"协同追击":L"失去目标"));
    const auto accent=!contact?mint:(live?red:gold);
    ui_.quad({28,109},{7,26},accent);
    text({49,120},21,state,white);
    text({174,121},17,game.drill()?L"AI 演练   /   0.5x":L"实时模拟",soft);
    text({left-30,121},17,L"TICK  "+std::to_wstring(tick)+L"     /     60 Hz",soft,1);
    ui_.quad({left,82},{inspector_width,h-162},panel);
    ui_.quad({left,82},{2,h-162},rule);
    if (!focus) {
        text({x,135},20,L"场景中没有守卫",soft);
        return;
    }
    const auto& d=*focus;
    const auto& path=d.path;
    const auto line=[&](float y) { ui_.quad({x,y+y0},{end-x,1.5f},rule); };
    const auto pair=[&](float y,const wchar_t* name,const std::wstring& value,vec4 value_color=white) {
        text({x,y+y0},17,name,soft);
        text({end,y+y0},18,value,value_color,1);
    };
    text({x,123+y0},16,L"AI   /   INSPECTOR",mint);
    text({end,123+y0},16,L"1 - "+std::to_wstring(count)+L"   切换守卫",soft,1);
    text({x,169+y0},29,L"守卫  "+two(chosen),white);
    text({end,170+y0},21,names.at(std::size_t(d.intent.action)),tint,1);
    line(204);
    text({x,237+y0},20,L"行为树",white);
    text({end,238+y0},15,L"优先选择",soft,1);
    ui_.line({x+8,268+y0},{x+8,442+y0},2,rule);
    const auto& program=game.behavior().program();
    const auto& children=program.front().children;
    std::size_t first=0;
    for (std::size_t n=5;n<children.size();++n)
        if (d.execution.status(children[n])==ai::Status::running) first=n-4;
    for (std::size_t i=0;i<5 && first+i<children.size();++i) {
        const auto index=children[first+i];
        const auto state_id=d.execution.status(index);
        const bool running=state_id==ai::Status::running;
        const float v=282+float(i)*40+y0;
        const vec4 color=running?tint:muted;
        ui_.line({x+8,v},{x+24,v},2,rule);
        if (running) {
            ui_.quad({x+26,v-17},{end-x-26,35},vec4(vec3(tint),0.13f));
            ui_.quad({x+26,v-17},{3,35},tint);
        }
        ui_.quad({x+4,v-4},{8,8},color);
        const auto kind=std::find(check_keys.begin(),check_keys.end(),program[index].name);
        const auto key=std::size_t(kind-check_keys.begin());
        text({x+41,v},17,key<branches.size()?branches[key]:L"--",running?white:soft);
        text({end-10,v},15,running?L"执行中":(state_id==ai::Status::idle?L"待命":L"未满足"),color,1);
    }
    line(478);
    text({x,513+y0},20,L"感知与共享记忆",white);
    text({end,513+y0},16,d.sees?L"视线内":L"视线外",d.sees?red:soft,1);
    const auto confirmation=d.flight.tuning.sensor.confirmation;
    pair(555,L"目击确认",std::to_wstring(d.memory.evidence)+L" / "+std::to_wstring(confirmation));
    ui_.quad({x,577+y0},{end-x,5},rule);
    ui_.quad({x,577+y0},{(end-x)*float(d.memory.evidence)/confirmation,5},red);
    pair(614,L"情报来源",contact?L"守卫 "+two(contact->reporter)+(visual?L"   /   目击":L"   /   声音"):L"--",accent);
    pair(652,L"最后位置",contact?coord(contact->observation.at)+L" m":L"--");
    pair(690,L"情报时间",contact?(age?number(float(age)/60)+L" 秒前":L"当前"):L"--");
    line(723);
    text({x,757+y0},20,L"A*   路径规划",white);
    text({end,757+y0},16,std::to_wstring(game.grid().width())+L" x "+std::to_wstring(game.grid().height()),soft,1);
    pair(801,L"导航终点",path?coord(path.points.back())+L" m":L"--",tint);
    pair(840,L"网格点 / 平滑后",std::to_wstring(path.raw_points)+L"  /  "+std::to_wstring(path.points.size()));
    pair(878,L"展开节点 / 规划次数",std::to_wstring(path.expanded)+L"  /  "+std::to_wstring(d.plans));
}

const sentinel::gfx::Overlay& Hud::compose(const Game& game,const sentinel::gfx::Frame& frame,
                                            const Diagnostic& info,float aspect) {
    ui_.size = {std::max(1600.0f,1000.0f*aspect),std::max(1000.0f,1600.0f/aspect)};
    ui_.vertices.clear();
    const float w=ui_.size.x, h=ui_.size.y;
    const auto& progress=game.progress();
    const auto& pilot=game.pilot();
    const auto label=[&](vec2 p,const std::wstring& caption,float width,vec4 tint) {
        ui_.quad(p-vec2(width*0.5f,15),{width,30},ink);
        ui_.quad(p-vec2(width*0.5f,15),{width,2},tint);
        text(p,16,caption,tint,0.5f);
        ui_.triangle(p+vec2(-5,15),p+vec2(5,15),p+vec2(0,21),tint);
    };
    for (std::size_t i=0;i<3;++i) {
        auto pt=game.map().relays[i];
        auto p=frame.project({pt.x,1.66f,pt.z},ui_.size);
        p.y=std::max(109.0f,p.y-27);
        label(p,std::wstring(1,wchar_t(L'A'+i)),37,progress.powered[i]?mint:gold);
    }
    auto exit=frame.project({exit_pad.x,0.55f,exit_pad.z},ui_.size);
    label(exit-vec2(0,51),progress.open()?L"撤离":L"已锁",66,progress.open()?mint:red);
    auto hero=frame.project({pilot.at.x,1.5f,pilot.at.z},ui_.size);
    if (game.partner().active) {
        const auto at=game.partner().at;
        label(frame.project({at.x,2.48f,at.z},ui_.size)-vec2(0,27),L"青羽",62,mint);
    }
    ui_.triangle(hero+vec2(-9,-20),hero+vec2(9,-20),hero+vec2(0,-9),mint);
    if (info.inspector) inspector(game,frame,info);
    if (info.debug) debug(game,frame,info);
    else ui_.quad({0,0},{w,82},ink);
    ui_.quad({0,81},{w,2},{0.16f,0.26f,0.35f,1});
    const vec2 origin{32,20};
    auto line=[&](vec2 a,vec2 b) { ui_.line(origin+a,origin+b,7,mint); };
    line({3,12},{19,4}); line({18,4},{37,12}); line({3,12},{33,26});
    line({33,26},{19,38}); line({19,38},{4,28});
    text({85,39},26,L"SENTINEL",white);
    ui_.quad({267,25},{2,32},{0.2f,0.32f,0.4f,1});
    text({292,40},21,L"中继站 07",soft);
    if (!info.debug && (game.director().script() || game.director().faults())) {
        const auto& ledger=game.director().ledger();
        if (game.director().script())
            text({410,40},17,L"脉冲 "+std::to_wstring(ledger.waves)+L"   得分 "+std::to_wstring(ledger.points),mint);
        else text({410,40},17,L"脚本停用",red);
    }
    if (!info.debug) {
        text({w/2-60,40},21,progress.open()?L"前往东侧撤离平台":L"重启中继器",white,1);
        for (std::size_t i=0;i<3;++i) {
            const float x = w/2-33+float(i)*48;
            const auto tint=progress.powered[i]?mint:gold;
            ui_.quad({x,24},{36,34},vec4(vec3(tint),0.12f));
            text({x+18,40},18,std::wstring(1,wchar_t(L'A'+i)),tint,0.5f);
            ui_.quad({x,56},{36,2},tint);
        }
        text({w/2+126,40},20,std::to_wstring(progress.count())+L" / 3",white);
    }
    text({w-208,40},16,L"用时",soft);
    text({w-150,39},25,elapsed(game.mission_ticks()),white);
    if (info.paused) ui_.triangle({w-45,27},{w-45,53},{w-24,40},mint);
    else {
        ui_.quad({w-43,29},{5,23},mint);
        ui_.quad({w-33,29},{5,23},mint);
    }

    ui_.quad({0,h-80},{w,80},ink);
    ui_.quad({0,h-80},{w,2},{0.16f,0.26f,0.35f,1});
    key(28,60,L"WASD",L"移动");
    key(149,60,L"SHIFT",L"冲刺");
    key(270,32,L"E",L"激活");
    key(360,32,L"Q",pilot.lure_cooldown>0?L"冷却":L"诱饵");
    if (info.inspector) {
        key(454,41,L"F3",L"关闭面板");
        key(595,41,L"F4",game.drill()?L"接管":L"演练");
        key(701,32,L"N",L"单步");
        key(796,72,L"SPACE",info.paused?L"继续":L"暂停");
        key(932,32,L"R",L"重置");
    } else {
        key(450,40,L"F1",L"碰撞");
        key(549,40,L"F2",info.view==sentinel::gfx::View::lit?L"渲染":
                        (info.view==sentinel::gfx::View::normals?L"法线":L"阴影"));
        key(642,37,L"F3",L"调试");
        key(731,37,L"F4",L"演练");
        key(819,37,L"F5",L"重载");
        key(906,37,L"F6",game.playing_demo() && !game.drill()?L"接管":L"通关");
        key(991,40,L"F9",L"青羽");
    }
    const auto meter=[&](float x,const wchar_t* name,float ratio,vec4 tint) {
        text({x,h-40},17,name,soft);
        ui_.quad({x+54,h-44},{150,9},{0.15f,0.23f,0.32f,1});
        ui_.quad({x+54,h-44},{150*ratio,9},tint);
    };
    meter(w-491,L"冲刺",1.0f-pilot.cooldown/1.25f,mint);
    meter(w-237,L"警戒",pilot.alert,red);
    const auto banner=[&](const std::wstring& msg,vec4 tint) {
        label({w/2,h-130},msg,350,tint);
    };
    if (info.inspector && !progress.won) {
        const auto width=w-inspector_width;
        if (info.state==Diagnostic::State::failed) text({width/2,122},18,L"加载失败   /   保留旧版本",red,0.5f);
        else if (info.paused) text({width/2,122},18,L"已暂停   /   N 单步",mint,0.5f);
        else if (pilot.grace>0) text({width/2,122},18,L"已被发现   /   回到起点",red,0.5f);
        else if (progress.nearby>=0) text({width/2,122},18,L"E   /   激活中继器",gold,0.5f);
    }
    else if (info.state==Diagnostic::State::failed) banner(L"加载失败   /   保留旧版本",red);
    else if (info.state==Diagnostic::State::loading) banner(L"正在加载资源",gold);
    else if (info.state==Diagnostic::State::published) banner(L"资源已刷新",mint);
    else if (pilot.grace>0) banner(L"已被发现   /   回到起点",red);
    else if (progress.flash>0) banner(progress.open()?L"闸门已开启   /   前往东侧撤离":L"中继器已激活",mint);
    else if (progress.nearby>=0) banner(L"E   /   激活中继器",gold);
    else if (pilot.alert>0.1f) banner(L"警戒   /   离开扫描区域",red);
    if ((info.paused && !info.inspector) || progress.won) {
        ui_.quad({0,82},{w,h-162},{0.01f,0.03f,0.08f,0.48f});
        const auto c=vec2(w,h)*0.5f;
        ui_.quad(c-vec2(235,96),{470,192},ink);
        ui_.quad(c-vec2(235,96),{470,4},mint);
        text(c-vec2(0,53),16,L"RELAY   /   07",mint,0.5f);
        text(c-vec2(0,7),34,progress.won?L"撤离成功":L"已暂停",white,0.5f);
        text(c+vec2(0,52),18,progress.won?L"用时 "+elapsed(game.mission_ticks())+
             L"     被发现 "+std::to_wstring(pilot.captures)+L" 次     R 重置":L"SPACE   /   继续",soft,0.5f);
    }
    return ui_;
}
} // namespace relay
