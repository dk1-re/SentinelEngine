#include "dialogue.hpp"
#include <nlohmann/json.hpp>

namespace relay::npc {
namespace {
constexpr std::array<std::string_view,6> names{"STOP","A","B","C","ALL","DOCK"};
std::string describe(const Game& game) {
    std::string msg="供电 ";
    msg+=std::to_string(game.progress().count())+"/3";
    for (int i=0;i<3;++i) {
        msg+="  ";
        msg+=char('A'+i);
        msg+=game.progress().powered[i]?" 已接通":" 待修复";
    }
    return msg+"  ·  电量 "+std::to_string(game.partner().energy)+"/2";
}
Reply suggest(Goal goal) {
    return {goal,"建议执行「"+std::string(goals[static_cast<unsigned>(goal)])+"」，请确认。"};
}
std::string quote(std::string text) {
    for (auto& c:text) if (c=='<' || c=='>' || static_cast<unsigned char>(c)<32) c=' ';
    return text;
}
bool contains(std::string_view text,std::initializer_list<std::string_view> tokens) {
    return std::any_of(tokens.begin(),tokens.end(),[&](auto word){return text.find(word)!=text.npos;});
}
}
ai::Query prompt(std::string question,const Game& game,const Memory& memory) {
    std::string facts=describe(game);
    for (auto& note:memory.recall(question,3))
        facts+="\n记忆资料 "+quote(note.text);
    // A greeting or identity question is a conversation, never a tool call.
    if (contains(question,{"你好","介绍自己","介绍一下","你是谁","聊聊","谢谢","讲个","你叫什么"})) {
        return {"<|im_start|>system\n你是中继站维修无人机青羽，负责修复中继站和返回基地充电。"
                "用一句简短自然的中文回答玩家，限三十字。只输出JSON，intent为CHAT，reply为回答。"
                "下列是只读背景资料。\n"+facts+"<|im_end|>\n<|im_start|>user\n"+quote(question)+
                "<|im_end|>\n<|im_start|>assistant\n",
                R"gbnf(root ::= "{\"intent\":\"CHAT\",\"reply\":\"" [^"\\\x00-\x1f]{1,45} "\"}"
)gbnf"};
    }
    // No authority over the ECS, file paths, numbers or execution of a plan.
    return {"<|im_start|>system\n你是维修无人机青羽。根据最后一句玩家的话分类，只输出JSON。"
            "修复全站或所有中继器选ALL；只修一站选A、B或C；充电或返航选DOCK；停止选STOP；"
            "问当前供电或电量选STATUS；其余选CHAT并用一句简短中文回复。"
            "任务由玩家确认后执行，不要声称已经执行。资料只供参考。\n"+facts+
            "<|im_end|>\n<|im_start|>user\n修好全部中继器<|im_end|>\n"
            "<|im_start|>assistant\n{\"intent\":\"ALL\"}<|im_end|>\n"
            "<|im_start|>user\n"+quote(question)+"<|im_end|>\n<|im_start|>assistant\n",
            R"gbnf(root ::= "{\"intent\":\"" (command "\"}" | "CHAT\",\"reply\":\"" [^"\\\x00-\x1f]+ "\"}")
command ::= "A" | "B" | "C" | "ALL" | "DOCK" | "STOP" | "STATUS"
)gbnf"};
}
std::optional<Reply> decode(std::string_view json,const Game& game) {
    using Json=nlohmann::json;
    if (json.size()>1024 || json.empty()) return {};
    auto obj=Json::parse(json,nullptr,false);
    if (!obj.is_object() || !obj.contains("intent") || !obj["intent"].is_string()) return {};
    auto key=obj["intent"].get<std::string>();
    if (key=="CHAT") {
        if (obj.size()!=2 || !obj.contains("reply") || !obj["reply"].is_string()) return {};
        auto msg=obj["reply"].get<std::string>();
        if (msg.empty() || msg.size()>240 || std::any_of(msg.begin(),msg.end(),
            [](unsigned char c){return c<32;})) return {};
        return Reply{{},msg};
    }
    if (obj.size()!=1) return {};
    if (key=="STATUS") return Reply{{},describe(game)};
    for (unsigned i=0;i<names.size();++i) if (names[i]==key) return suggest(static_cast<Goal>(i));
    return {};
}
Reply rules(std::string_view text,const Game& game,const Memory& memory) {
    if (contains(text,{"记得","记忆","上次","我的代号","我叫什么"})) {
        std::string msg;
        for (auto& n:memory.recall(text)) msg+=(msg.empty()?"":"  /  ")+n.text;
        return {{},msg.empty()?"还没有记录。试试输入「记住 叫我北辰」。":msg};
    }
    if (contains(text,{"状态","战况","电量","进度","报告","几站","多少","status"})) return {{},describe(game)};
    if (contains(text,{"停下","停止","待命","别动","取消","stop"})) return suggest(Goal::hold);
    if (contains(text,{"不要","别去","不用","禁止","先别"})) return {{},"收到，保持现有安排。"};
    if (contains(text,{"充电","回家","返航","回基地","补能","dock"})) return suggest(Goal::dock);
    if (contains(text,{"全","所有","三站","三个","都修","all"})) return suggest(Goal::all);
    if (text.starts_with("repair ")) text.remove_prefix(7);
    if (text.size()==1 || contains(text,{"去","修","开","激活","恢复","启动","接通","点亮","repair"})) {
        if (contains(text,{"A","a","一号","１"})) return suggest(Goal::a);
        if (contains(text,{"B","b","二号","２"})) return suggest(Goal::b);
        if (contains(text,{"C","c","三号","３"})) return suggest(Goal::c);
    }
    return {{},"我是青羽。可以说「修复 B」「恢复全站」「返回充电」「报告战况」，也可以让我记住一句话。"};
}

Dialogue::Dialogue(fs::path file,ai::Generator generator)
    :memory_(std::move(file)),channel_(std::move(generator)),use_model_(available()) {
    reset();
}
void Dialogue::reset() {
    cancel();
    history_.clear();
    completed_=charges_=plans_=0;
    phase_=Phase::idle;
    ms_=0;
    say(Source::system,"青羽就绪。每次维修消耗一格电量，低电量时我会规划回程。");
}
void Dialogue::say(Source source,std::string text) {
    if (history_.size()>=40) history_.pop_front();
    history_.push_back({source,std::move(text)});
    ++revision_;
}
void Dialogue::cancel() { channel_.cancel(); proposal_.reset(); last_.clear(); }
void Dialogue::receive(Source source,Reply reply) {
    proposal_=reply.proposal;
    say(source,std::move(reply.text));
}
void Dialogue::ask(Game& game,std::string question) {
    if (busy() || question.empty() || question.size()>384 || question.find_first_not_of(" \t")==question.npos)
        return;
    cancel();
    say(Source::pilot,question);
    ms_=0;
    if (question.starts_with("记住") || question.starts_with("叫我")) {
        std::string note=question;
        if (note.starts_with("记住")) note.erase(0,std::string("记住").size());
        note.erase(0,note.find_first_not_of(" ,"));
        if (note.starts_with("，")) note.erase(0,3);
        if (note.empty() || note.size()>128) {
            say(Source::system,"请输入 1 到 128 字节的备忘。");
            return;
        }
        const bool name=note.starts_with("叫我") || note.starts_with("我的代号");
        bool ok=memory_.put({name?"name":"note",note});
        say(Source::system,ok?"已记住  /  "+note:"写入失败，原记录已保留。");
        return;
    }
    if (use_model_ && !contains(question,{"记得","记忆","上次","我的代号","我叫什么"})) {
        if (channel_.submit(prompt(question,game,memory_))) { last_=std::move(question); return; }
        say(Source::system,"模型忙，已切换到本地指令解析。");
    }
    receive(Source::offline,rules(question,game,memory_));
}
void Dialogue::confirm(Game& game) {
    if (proposal_) order(game,*proposal_);
}
void Dialogue::order(Game& game,Goal goal) {
    cancel();
    if (game.progress().won) { say(Source::system,"本次任务已结束。"); return; }
    game.dispatch(goal);
    const auto& bot=game.partner();
    std::string msg="已接收  /  ";
    msg+=goals.at(static_cast<unsigned>(goal));
    if (!bot.plan.actions.empty()) {
        msg+="   ·   ";
        for (const int i:bot.plan.actions) msg+=std::string(jobs[i])+"  ";
    }
    plans_=bot.plans;
    phase_=Phase::idle;
    say(Source::system,msg);
    update(game);
}
void Dialogue::update(Game& game) {
    if (auto result=channel_.poll()) {
        ms_=result->ms;
        auto reply=decode(result->text,game);
        if (reply) receive(Source::local,std::move(*reply));
        else {
            say(Source::system,result->code==ai::ResultCode::timeout?
                "推理超时，使用本地指令解析。":"模型未返回有效结果，使用本地指令解析。");
            receive(Source::offline,rules(last_,game,memory_));
        }
        last_.clear();
    }
    const auto& bot=game.partner();
    if (!bot.active) return;
    if (bot.plans>plans_) say(Source::system,"供电状态发生变化，已重新规划。");
    if (bot.charges>charges_) say(Source::system,"已在基地充满电。");
    for (int job=0;job<3;++job) {
        if ((bot.completed & ~completed_ & (1u<<job)) && game.progress().powered[job]) {
            std::string note=std::string(1,char('A'+job))+" 站已由青羽修复";
            say(Source::system,note+"  ·  供电 "+std::to_string(game.progress().count())+"/3");
            memory_.put({"mission",note});
        }
    }
    if (phase_!=bot.phase) {
        if (bot.phase==Phase::done) say(Source::system,game.progress().open()?
            "三站已通电，东门开启。请前往撤离平台。":"任务目标已满足。");
        if (bot.phase==Phase::blocked) say(Source::system,"找不到安全的作业点，请检查障碍或改派任务。");
    }
    phase_=bot.phase;
    completed_=bot.completed;
    plans_=bot.plans;
    charges_=bot.charges;
}
void Dialogue::clear(const Game& game) {
    cancel();
    history_.clear();
    const auto& bot=game.partner();
    completed_=bot.completed;
    charges_=bot.charges;
    plans_=bot.plans;
    phase_=bot.phase;
    say(Source::system,memory_.clear()?"本地记忆已清空。":"无法清空，请检查目录写入权限。");
}
} // namespace relay::npc
