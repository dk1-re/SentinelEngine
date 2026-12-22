#include "duel.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace front::league {
namespace {
constexpr int nowhere=255;
unsigned mix(unsigned n) {
    n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;
    return n^(n>>16);
}
void check_side(int side) {
    if (side<0 || side>1) throw std::invalid_argument("side must be 0 or 1");
}
std::array<int,4> neighbors(int id) {
    return {x(id)>0?id-1:-1,x(id)+1<width?id+1:-1,y(id)>0?id-width:-1,y(id)+1<height?id+width:-1};
}
// Integer supercover traversal. A ray cannot slip between touching corners.
bool clear(const Board& b,int from,int to) {
    int dx=std::abs(x(to)-x(from)),dy=std::abs(y(to)-y(from));
    int sx=x(to)>x(from)?1:-1,sy=y(to)>y(from)?width:-width;
    int a=0,c=0;
    while (a<dx || c<dy) {
        int tx=(2*a+1)*dy,ty=(2*c+1)*dx;
        if (tx==ty && (b.wall[from+sx] || b.wall[from+sy])) return false;
        if (tx<=ty) {from+=sx;++a;}
        if (ty<=tx) {from+=sy;++c;}
        if (b.wall[from]) return false;
    }
    return true;
}
int position(const State& s,int side,Move move) {
    const auto& b=board(s.rules.map);
    int at=s.mech[side].at,foe=s.mech[1-side].at;
    if (move>=Move::fire) return at;
    int target=move==Move::claim?s.beacon:foe;
    auto value=[&](int p) {
        const int d=range2(p,foe);
        if (move==Move::evade)
            return 14*int(!b.sight[p][foe] || d>36)+std::min(d,48)-2*int(b.steps[p][s.beacon]);
        return -int(b.steps[p][target]);
    };
    int best=move==Move::evade?-1000:value(at);
    int dest=at;
    auto options=neighbors(at);
    if (side) std::reverse(options.begin(),options.end());
    for (int next:options) if (next>=0 && !b.wall[next]) {
        int score=value(next);
        if (score>best) {best=score;dest=next;}
    }
    return dest;
}
int proximity(const State& s) {
    const auto& b=board(s.rules.map);
    return int(b.steps[s.beacon][s.mech[1].at])-int(b.steps[s.beacon][s.mech[0].at]);
}
}
Board::Board(int map) {
    auto add=[&](int col,int row) {wall[cell(col,row)]=true;};
    auto pair=[&](int col,int row) {add(col,row);add(width-1-col,height-1-row);};
    switch(map) {
    case 0:
        for (int j:{1,2,5,6}) pair(4,j);
        pair(2,4);break;
    case 1:
        for (int i=2;i<6;++i) {pair(i,2);pair(i,6);}
        pair(4,4);break;
    case 2:
        for (int j=2;j<=6;++j) if (j!=4) pair(3,j);
        pair(5,3);pair(5,6);break;
    case 3: // deliberately asymmetric: the left approach is sealed
    case 4: // open both gates and mirror the outer cover
        for (int j:{1,2,3,5,6,7}) {add(4,j);add(8,j);}
        if (map==3) {add(4,4);add(3,4);}
        else {add(2,2);add(2,6);}
        add(10,2);add(10,6);break;
    default:throw std::invalid_argument("unknown duel map");
    }
    for (int start=0;start<cells;++start) {
        auto& row=steps[start];row.fill(nowhere);
        if (wall[start]) continue;
        std::array<int,cells> queue{};
        int tail=0;
        queue[tail++]=start;row[start]=0;
        for (int head=0;head<tail;++head) {
            auto at=queue[head];
            sight[start][at]=clear(*this,start,at);
            for (auto p:neighbors(at)) if (p>=0 && !wall[p] && row[p]==nowhere) {
                row[p]=static_cast<unsigned char>(row[at]+1);
                queue[tail++]=p;
            }
        }
    }
}
const Board& board(int map) {
    static const std::array<Board,maps> all{Board(0),Board(1),Board(2),Board(3),Board(4)};
    return all.at(std::size_t(map));
}
State reset(Rules rules) {
    if (rules.goal<5 || rules.goal>16) throw std::invalid_argument("score goal outside [5,16]");
    (void)board(rules.map);
    State s{};s.rules=rules;
    auto r=mix(rules.seed);
    s.beacon=cell(6,2+int(r%5));
    for (int i=0;i<2;++i) {
        auto n=mix(rules.seed+unsigned(i+1)*15731u);
        s.mech[i].at=cell(i?12-int(n%2):int(n%2),1+int((n/2)%7));
    }
    return s;
}
Mask legal(const State& s,int side) {
    check_side(side);
    if (s.outcome!=Outcome::active) return {};
    auto& a=s.mech[side];auto& b=s.mech[1-side];
    int d=range2(a.at,b.at);
    bool sight=board(s.rules.map).sight[a.at][b.at];
    return {1,1,1,int(!a.gun && d<=36 && sight),int(!a.guard && d<=36 && sight),
            int(!a.pulse && d<=8 && sight)};
}
Observation observe(const State& s,int side) {
    check_side(side);
    auto& a=s.mech[side];auto& b=s.mech[1-side];
    const auto& map=board(s.rules.map);
    auto distance=[&](int u,int v){return float(map.steps[u][v])/18;};
    float sign=side?-1.f:1.f;
    float goal=float(s.rules.goal);
    auto d=range2(a.at,b.at);
    auto can_see=map.sight[a.at][b.at];
    int next=position(s,side,Move::claim);
    int other=position(s,1-side,Move::claim);
    return {
        float(a.hp)/max_hp,float(b.hp)/max_hp,float(a.score)/goal,float(b.score)/goal,
        float(a.gun),float(b.gun),float(a.guard)/3,float(b.guard)/3,float(a.pulse)/3,float(b.pulse)/3,
        distance(a.at,s.beacon),distance(b.at,s.beacon),distance(a.at,b.at),float(d)/208,
        float(can_see),float(d<=36 && can_see),float(d<=8 && can_see),
        float(range2(a.at,s.beacon)<=1),float(range2(b.at,s.beacon)<=1),
        sign*float(x(b.at)-x(a.at))/12,sign*float(y(b.at)-y(a.at))/8,
        sign*float(x(s.beacon)-x(a.at))/6,sign*float(y(s.beacon)-y(a.at))/8,
        float(s.turn)/turn_limit,float(12-s.turn%12)/12,goal/16,
        float(b.previous==Move::fire),float(b.previous==Move::guard),
        float(map.sight[next][b.at]),float(map.sight[a.at][other]),
        float(range2(next,b.at)<=8),float(range2(a.at,other)<=8)
    };
}
Transition step(State& s,std::array<Move,2> actions) {
    if (s.outcome!=Outcome::active) throw std::logic_error("episode is over");
    for (int i=0;i<2;++i) {
        int a=int(actions[i]);
        if (a<0 || a>=moves || !legal(s,i)[a]) throw std::invalid_argument("illegal move");
    }
    const auto& map=board(s.rules.map);
    Transition t{actions};
    auto before=proximity(s);
    int a=position(s,0,actions[0]),b=position(s,1,actions[1]);
    t.collision=a==b || (a==s.mech[1].at && b==s.mech[0].at);
    if (!t.collision) {s.mech[0].at=a;s.mech[1].at=b;}
    const int delta=proximity(s)-before;
    a=s.mech[0].at;b=s.mech[1].at;
    int d=range2(a,b);
    bool visible=map.sight[a][b];
    for (int i=0;i<2;++i) {
        auto& unit=s.mech[i];auto move=actions[i];
        unit.previous=move;
        unit.gun=move==Move::fire?1:0;
        unit.guard=move==Move::guard?3:std::max(0,unit.guard-1);
        unit.pulse=move==Move::pulse?3:std::max(0,unit.pulse-1);
        if (move==Move::fire && visible && d<=36) {
            if (actions[1-i]==Move::guard) {++t.damage[i];t.reflected[1-i]=true;}
            else t.damage[1-i]+=3;
        }
        if (move==Move::pulse && visible && d<=8) t.damage[1-i]+=2;
    }
    for (int i=0;i<2;++i) {
        auto& m=s.mech[i];
        t.damage[i]=std::min(m.hp,t.damage[i]);m.hp-=t.damage[i];
        if (m.hp && range2(m.at,s.beacon)<=1 && range2(s.mech[1-i].at,s.beacon)>1)
            t.points[i]=1;
        m.score+=t.points[i];
    }
    ++s.turn;
    const auto& blue=s.mech[0];const auto& violet=s.mech[1];
    if (!blue.hp || !violet.hp || std::max(blue.score,violet.score)>=s.rules.goal || s.turn==turn_limit) {
        int margin=(blue.score-violet.score)*2+blue.hp-violet.hp;
        if (!blue.hp && !violet.hp) margin=blue.score-violet.score;
        else if (!blue.hp || !violet.hp) margin=blue.hp-violet.hp;
        else if (std::max(blue.score,violet.score)>=s.rules.goal) margin=blue.score-violet.score;
        s.outcome=margin>0?Outcome::blue:margin<0?Outcome::violet:Outcome::draw;
    } else if (s.turn%12==0) {
        int old=y(s.beacon);
        s.beacon=cell(6,2+(old-2+2)%5);t.relocated=true;
    }
    t.reward=float(result(s,0))+.04f*float(t.damage[1]-t.damage[0])+
        .075f*float(t.points[0]-t.points[1])+.014f*float(delta);
    return t;
}
Move scripted(const State& s,int side,Script policy) {
    auto mask=legal(s,side);
    if (s.outcome!=Outcome::active) throw std::logic_error("episode is over");
    auto available=[&](Move m){return mask[int(m)]!=0;};
    auto r=mix(s.rules.seed^(unsigned(s.turn)*3517u)^unsigned(side*3571));
    if (policy==Script::random) {
        int n=int(r%unsigned(std::count(mask.begin(),mask.end(),1)));
        for (int i=0;i<moves;++i) if (mask[i] && n--==0) return Move(i);
    }
    const auto& enemy=s.mech[1-side];
    bool threats=available(Move::guard) && !enemy.gun;
    if (policy==Script::duelist && threats && !enemy.guard && r%4!=0) return Move::guard;
    if (available(Move::pulse) && (!available(Move::fire) || !enemy.guard)) return Move::pulse;
    if (available(Move::fire)) return Move::fire;
    if (policy!=Script::rush && threats) return Move::guard;
    if (policy==Script::rush && range2(s.mech[side].at,enemy.at)>8) return Move::hunt;
    if (policy==Script::duelist && !enemy.gun && s.mech[side].gun && r%2) return Move::evade;
    return Move::claim;
}
std::uint64_t digest(const State& s) {
    std::uint64_t h=14695981039346656037ull;
    auto add=[&](int value){h=(h^unsigned(value))*1099511628211ull;};
    h^=s.rules.seed;
    add(s.rules.map);add(s.rules.goal);add(s.turn);add(s.beacon);add(int(s.outcome));
    for (auto& m:s.mech) {
        add(m.at);add(m.hp);add(m.score);add(m.gun);add(m.guard);add(m.pulse);add(int(m.previous));
    }
    return h;
}
} // namespace front::league
