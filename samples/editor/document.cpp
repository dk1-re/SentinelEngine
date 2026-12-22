#include "document.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace studio {
Graph Graph::defaults() {
    Graph graph;
    graph.nodes.push_back({1,Type::selector,{0,0}});
    for (const auto& rule : default_rules) {
        const auto c=graph.add(Type::condition,{});
        const auto a=graph.add(Type::action,{});
        graph.get(c).operation=int(rule.check);
        graph.get(a).operation=int(rule.task);
        graph.connect(1,c);
        graph.connect(c,a);
    }
    graph.arrange();
    return graph;
}

const Node& Graph::get(int id) const {
    for (const auto& n : nodes) if (n.id==id) return n;
    throw std::invalid_argument("节点不存在");
}
Node& Graph::get(int id) { return const_cast<Node&>(std::as_const(*this).get(id)); }

int Graph::add(Type type,Vec at) {
    if (type==Type::selector || nodes.size()>=65) throw std::invalid_argument("节点数量达到上限");
    int id=2;
    while (std::any_of(nodes.begin(),nodes.end(),[&](const Node& n){return n.id==id;})) ++id;
    nodes.push_back({id,type,at,type==Type::condition?int(Check::evidence):int(Task::scan)});
    return id;
}

void Graph::connect(int from,int to) {
    auto& a=get(from);
    auto& b=get(to);
    if (a.type==Type::selector && b.type==Type::condition) {
        b.linked=true;
    } else if (a.type==Type::condition && b.type==Type::action) {
        // Moving a cable replaces the previous input in one undoable change.
        for (auto& n : nodes) if (n.next==to) n.next=0;
        a.next=to;
    } else throw std::invalid_argument("只允许从根节点连接条件，再从条件连接动作");
}

void Graph::detach(int id) {
    auto& node=get(id);
    if (node.type==Type::condition) node.linked=false;
    if (node.type==Type::action) for (auto& n : nodes) if (n.next==id) n.next=0;
}
void Graph::erase(int id) {
    if (get(id).type==Type::selector) throw std::invalid_argument("保留选择器根节点");
    detach(id);
    std::erase_if(nodes,[&](const auto& node){return node.id==id;});
}

void Graph::prioritize(int id,int offset) {
    if (get(id).type!=Type::condition || (offset!=1 && offset!=-1)) return;
    const auto n=static_cast<int>(&get(id)-nodes.data());
    for (int j=n+offset;j>=0 && j<int(nodes.size());j+=offset) {
        if (nodes[j].type==Type::condition) { std::swap(nodes[n],nodes[j]); return; }
    }
}
void Graph::arrange() {
    float x=0;
    for (auto& n : nodes) if (n.type==Type::condition) {
        n.at={x,84};
        if (n.next) get(n.next).at={x,168};
        x+=184;
    }
    get(1).at={std::max(0.0f,(x-184)*0.5f),0};
    for (auto& n : nodes) if (n.type==Type::action &&
        std::none_of(nodes.begin(),nodes.end(),[&](const Node& other){return other.next==n.id;})) {
        n.at={x,168};
        x+=184;
    }
}

void Graph::validate() const {
    if (nodes.empty() || nodes.size()>65 || get(1).type!=Type::selector)
        throw std::invalid_argument("行为树缺少根节点或过大");
    std::set<int> ids,targets;
    for (const auto& n : nodes) {
        if (n.id<1 || n.id>100000 || !ids.insert(n.id).second ||
            !(std::abs(n.at.x)<=20000 && std::abs(n.at.z)<=20000))
            throw std::invalid_argument("节点编号或坐标无效");
        if ((n.type==Type::selector && n.id!=1) || (n.type!=Type::condition && (n.linked || n.next)) ||
            n.type<Type::selector || n.type>Type::action ||
            n.operation<0 || (n.type==Type::condition && n.operation>=int(Check::count)) ||
            (n.type==Type::action && n.operation>=int(Task::count)) ||
            (n.type==Type::selector && n.operation!=0) || n.threshold<1 || n.threshold>180)
            throw std::invalid_argument("节点类型或参数无效");
        if (n.next && (get(n.next).type!=Type::action || !targets.insert(n.next).second))
            throw std::invalid_argument("动作节点连接无效");
    }
}

std::vector<Rule> Graph::rules() const {
    validate();
    std::vector<Rule> out;
    for (const auto& n:nodes) if (n.type==Type::condition && n.linked) {
        if (!n.next) throw std::invalid_argument("已启用的条件缺少动作连线");
        if (!out.empty() && out.back().check==Check::always)
            throw std::invalid_argument("请将无条件分支移至最后");
        out.push_back({Check(n.operation),Task(get(n.next).operation),unsigned(n.threshold)});
    }
    if (out.empty() || out.back().check!=Check::always ||
        (out.back().task!=Task::patrol && out.back().task!=Task::scan))
        throw std::invalid_argument("末尾需要无条件巡逻或扫描分支");
    return out;
}
int Graph::branch(int id) const {
    int index=0;
    for (const auto& n:nodes) if (n.type==Type::condition && n.linked) {
        if (n.id==id || n.next==id) return index;
        ++index;
    }
    return -1;
}

bool exists(const Map& m,Selection s) {
    switch (s.kind) {
    case Object::player: return s.index==0;
    case Object::relay: return s.index<m.relays.size();
    case Object::guard: return s.index<m.flights.size();
    case Object::block: return s.index<m.blocks.size();
    default: return false;
    }
}
Vec position(const Map& m,Selection s) {
    switch (s.kind) {
    case Object::player: return m.spawn;
    case Object::relay: return m.relays.at(s.index);
    case Object::guard: return m.flights.at(s.index).from;
    case Object::block: return m.blocks.at(s.index).base.center();
    default: throw std::invalid_argument("未选择对象");
    }
}
void move_to(Map& m,Selection s,Vec target) {
    const auto shift=target-position(m,s);
    switch (s.kind) {
    case Object::player: m.spawn=target; break;
    case Object::relay: m.relays.at(s.index)=target; break;
    case Object::guard: {
        auto& f=m.flights.at(s.index);
        f.from=target;
        f.to=f.to+shift;
        break;
    }
    case Object::block: {
        auto& b=m.blocks.at(s.index).base;
        b=Box::around(target,(b.hi-b.lo)*0.5f);
        break;
    }
    default: break;
    }
}
void resize_block(Block& b,Vec extent) {
    b.base=Box::around(b.base.center(),extent*0.5f);
}
void rotate_block(Block& b,int quarters) {
    const auto size=b.base.hi-b.base.lo;
    if (quarters%2) resize_block(b,{size.z,size.x});
    b.turns=unsigned((int(b.turns)+quarters%4+4)%4);
}
Selection insert_guard(Map& m,Vec at) {
    if (m.flights.size()>=8) throw std::invalid_argument("最多支持八架守卫");
    m.flights.push_back({at,at,0,8});
    return {Object::guard,m.flights.size()-1};
}
Selection insert_block(Map& m,Vec at,Kind kind) {
    const Vec half=kind==Kind::divider?Vec{1.5f,0.32f}:Vec{0.75f,0.75f};
    const Box base=Box::around(at,half);
    if (std::any_of(m.blocks.begin(),m.blocks.end(),[&](const Block& b){return b.base.touches(base);}))
        throw std::invalid_argument("此处已有设备");
    m.blocks.push_back({kind,base,1.25f});
    return {Object::block,m.blocks.size()-1};
}
void erase_object(Map& m,Selection s) {
    if (!exists(m,s)) throw std::invalid_argument("对象不存在");
    if (s.kind==Object::guard) m.flights.erase(m.flights.begin()+s.index);
    else if (s.kind==Object::block) m.blocks.erase(m.blocks.begin()+s.index);
    else throw std::invalid_argument("关卡需要玩家与三座中继器");
}

Session::Session(Document doc) { reset(std::move(doc)); }
void Session::require_editing() const {
    if (play_) throw std::logic_error("请先停止模拟");
}
void Session::restore(const Snapshot& next) {
    // Layout changes and rewiring do not invalidate the collision index,
    // nav grid or static meshes. Rebuild only for authored world changes.
    if (!current_.doc || current_.doc->map!=next.doc->map) {
        preview_=std::make_unique<Game>(next.doc->map);
        ++revision_;
    }
    current_=next;
}
void Session::reset(Document doc) {
    require_editing();
    validate_map(doc.map);
    doc.graph.validate();
    if (doc.script) validate_script(*doc.script);
    restore({std::make_shared<Document>(std::move(doc)),++sequence_});
    undo_.clear();
    redo_.clear();
    path_.clear();
    saved_=current_.id;
}
void Session::open(const fs::path& path) {
    require_editing();
    auto name=path;
    auto doc=read_document(name);
    reset(std::move(doc));
    path_=std::move(name);
}
void Session::save(const fs::path& path) {
    require_editing();
    write_document(path,document());
    path_=path;
    saved_=current_.id;
}
void Session::change(std::string label,const std::function<void(Document&)>& edit,std::uint64_t gesture) {
    require_editing();
    auto next=std::make_shared<Document>(document());
    edit(*next);
    next->graph.validate();
    if (next->script && next->script!=document().script) validate_script(*next->script);
    if (document().map!=next->map) validate_map(next->map);
    Command cmd{std::move(label),current_,{std::move(next),++sequence_},gesture};
    restore(cmd.after);
    if (gesture && !undo_.empty() && undo_.back().gesture==gesture &&
        undo_.back().after.id!=saved_ && redo_.empty()) {
        undo_.back().after=current_;
    } else {
        undo_.push_back(std::move(cmd));
        if (undo_.size()>128) undo_.erase(undo_.begin());
    }
    redo_.clear();
}
void Session::undo() {
    if (!can_undo()) return;
    restore(undo_.back().before);
    redo_.push_back(std::move(undo_.back()));
    undo_.pop_back();
}
void Session::redo() {
    if (!can_redo()) return;
    restore(redo_.back().after);
    undo_.push_back(std::move(redo_.back()));
    redo_.pop_back();
}
void Session::play(bool drill) {
    require_editing();
    auto tree=compile_rules(document().graph.rules());
    auto instance=std::make_unique<Game>(document().map,false,std::move(tree),true);
    if (document().script && !instance->reload(*document().script))
        throw std::invalid_argument(instance->director().error());
    if (drill) instance->start_drill();
    play_=std::move(instance);
    mode_=Mode::running;
}
void Session::pause() {
    if (play_) mode_=mode_==Mode::paused?Mode::running:Mode::paused;
}
void Session::stop() {
    play_.reset();
    mode_=Mode::editing;
}
void Session::step(Input input) {
    if (!play_) play();
    mode_=Mode::paused;
    play_->step(input);
}
void Session::advance(std::chrono::nanoseconds dt,Input input) {
    if (mode_!=Mode::running) return;
    if (length(input.movement)>0 || input.dash || input.lure || input.interact) play_->take_control();
    play_->advance(dt,input);
    if (play_->progress().won) mode_=Mode::paused;
}
void Session::tune(unsigned id,Tuning tuning) {
    if (!play_) throw std::logic_error("只能在模拟期间调整运行时组件");
    play_->tune(id,tuning);
}
} // namespace studio
