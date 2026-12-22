#pragma once

#include "relay/game.hpp"

#include <filesystem>
#include <functional>

namespace studio {
using namespace relay;
namespace fs=std::filesystem;

// The document stores authoring state only. No timers, ECS handles, cached
// paths, node cursors or graphics resources cross the serialization boundary.
enum class Type { selector, condition, action };
struct Node {
    int id{};
    Type type{};
    Vec at{};          // Graph canvas, in logical pixels.
    int operation{};   // Check or Task, depending on the node type.
    int next{};        // Condition -> action. Zero is disconnected.
    int threshold{8};
    bool linked{};     // Root -> condition. Priority is explicit list order.
};
struct Graph {
    std::vector<Node> nodes;
    static Graph defaults();
    [[nodiscard]] const Node& get(int id) const;
    [[nodiscard]] Node& get(int id);
    [[nodiscard]] int add(Type type,Vec at);
    void connect(int from,int to);
    void detach(int id);
    void erase(int id);
    void prioritize(int id,int offset);
    void arrange();
    void validate() const;
    [[nodiscard]] std::vector<Rule> rules() const;
    [[nodiscard]] int branch(int id) const;
};
struct Document {
    Map map;
    Graph graph=Graph::defaults();
    std::optional<Script> script{};
};
[[nodiscard]] std::string encode(const Document& doc);
[[nodiscard]] Document decode(std::string_view json);
[[nodiscard]] Document read_document(const fs::path& path);
void write_document(const fs::path& path,const Document& doc);
[[nodiscard]] std::string trace_json(const Game& game);
void export_profile(const fs::path& path,const Game& game);

enum class Object { none,player,relay,guard,block };
struct Selection {
    Object kind{};
    std::size_t index{};
    bool operator==(const Selection&) const = default;
};
[[nodiscard]] bool exists(const Map& m, Selection s);
[[nodiscard]] Vec position(const Map& m,Selection s);
void move_to(Map& m,Selection s,Vec target);
void rotate_block(Block& b,int quarters);
void resize_block(Block& b,Vec extent);
Selection insert_guard(Map& m,Vec at);
Selection insert_block(Map& m,Vec at, Kind kind);
void erase_object(Map& m,Selection s);

enum class Mode { editing,running,paused };
class Session {
public:
    explicit Session(Document doc);
    [[nodiscard]] const Document& document() const { return *current_.doc; }
    [[nodiscard]] std::uint64_t revision() const { return revision_; }
    [[nodiscard]] const Game& game() const { return play_?*play_:*preview_; }
    [[nodiscard]] Game* simulation() { return play_.get(); }
    [[nodiscard]] const fs::path& path() const { return path_; }
    [[nodiscard]] Mode mode() const { return mode_; }
    [[nodiscard]] bool dirty() const { return saved_!=current_.id; }
    [[nodiscard]] bool can_undo() const { return !play_ && !undo_.empty(); }
    [[nodiscard]] bool can_redo() const { return !play_ && !redo_.empty(); }
    [[nodiscard]] std::string undo_label() const { return can_undo()?undo_.back().label:""; }
    [[nodiscard]] std::string redo_label() const { return can_redo()?redo_.back().label:""; }
    void change(std::string label,const std::function<void(Document&)>& edit,std::uint64_t gesture=0);
    void undo();
    void redo();
    void open(const fs::path& path);
    void save(const fs::path& path);
    void reset(Document doc);
    void play(bool drill=false);
    void pause();
    void stop();
    void step(Input input={});
    void advance(std::chrono::nanoseconds dt,Input input);
    void tune(unsigned id,Tuning tuning);
private:
    struct Snapshot { std::shared_ptr<const Document> doc; std::uint64_t id; };
    struct Command { std::string label; Snapshot before,after; std::uint64_t gesture; };
    void require_editing() const;
    void restore(const Snapshot& next);
    Snapshot current_{};
    std::vector<Command> undo_,redo_;
    std::uint64_t sequence_{},saved_{},revision_{};
    fs::path path_;
    std::unique_ptr<Game> preview_,play_;
    Mode mode_{Mode::editing};
};
} // namespace studio
