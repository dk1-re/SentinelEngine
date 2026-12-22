#pragma once
#include "relay/game.hpp"
#include "sentinel/ai/inference.hpp"
#include <deque>

namespace relay::npc {
namespace fs=std::filesystem;

struct Note {
    std::string tag,text;
    bool operator==(const Note&) const=default;
};
class Memory {
public:
    static constexpr std::size_t capacity=24;
    explicit Memory(fs::path file={});
    bool put(Note note);
    bool clear();
    std::vector<Note> recall(std::string_view query,std::size_t limit=3) const;
    const std::vector<Note>& notes() const { return records_; }
    bool healthy() const { return healthy_; }
    bool persistent() const { return !file_.empty(); }
private:
    bool store(std::vector<Note> next);
    fs::path file_;
    std::vector<Note> records_;
    bool healthy_{true};
};

struct Reply {
    std::optional<Goal> proposal;
    std::string text;
};
ai::Query prompt(std::string question,const Game& game,const Memory& memory);
std::optional<Reply> decode(std::string_view json,const Game& game);
Reply rules(std::string_view text,const Game& game,const Memory& memory);

enum class Source { pilot, system, local, offline };
struct Line { Source source; std::string text; };
class Dialogue {
public:
    explicit Dialogue(fs::path file={},ai::Generator generator={});
    void reset();
    void ask(Game& game,std::string question);
    void update(Game& game);
    void order(Game& game,Goal goal);
    void confirm(Game& game);
    void cancel();
    void clear(const Game& game);
    void model(bool use) { cancel(); use_model_=use && available(); }
    bool model() const { return use_model_; }
    bool available() const { return channel_.enabled(); }
    bool busy() const { return channel_.busy(); }
    long long latency() const { return ms_; }
    std::optional<Goal> pending() const { return proposal_; }
    const auto& history() const { return history_; }
    const Memory& memory() const { return memory_; }
    std::size_t revision() const { return revision_; }
private:
    void say(Source source,std::string text);
    void receive(Source source,Reply reply);
    Memory memory_;
    ai::Channel channel_;
    bool use_model_{};
    long long ms_{};
    std::string last_;
    std::optional<Goal> proposal_;
    std::deque<Line> history_;
    std::size_t revision_{};
    unsigned completed_{},charges_{},plans_{};
    Phase phase_{};
};
} // namespace relay::npc
