#pragma once

#include <cstddef>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace sentinel::ai {
enum class Status { idle, running, success, failure };

// Compile a nested definition into a single immutable program. The caller
// owns the typed blackboard (Context) and a distinct Execution per agent.
template<class Context>
class Behavior {
public:
    using Test = std::function<bool(const Context&)>;
    using Task = std::function<Status(Context&)>;
    using Cancel = std::function<void(Context&)>;
    enum class Kind { check, action, selector, sequence, memory_sequence, invert };

    struct Node {
        std::string name;
        Kind kind;
        Task run;
        Cancel cancel;
        std::vector<Node> children;
    };
    struct Entry {
        std::string name;
        Kind kind;
        Task run;
        Cancel cancel;
        std::vector<std::size_t> children;
    };
    struct Execution {
        [[nodiscard]] Status status(std::size_t id) const {
            return id < trace.size() ? trace[id] : Status::idle;
        }
        [[nodiscard]] std::size_t interruptions() const { return aborts; }
    private:
        friend class Behavior;
        std::vector<Status> trace;
        std::vector<std::size_t> cursor;
        const Behavior* owner{};
        std::size_t active{none}, aborts{};
    };

    static Node condition(std::string name, Test test) {
        if (!test) throw std::invalid_argument("empty behavior condition");
        return {std::move(name), Kind::check, [fn=std::move(test)](Context& context) {
            return fn(context) ? Status::success : Status::failure;
        }, {}, {}};
    }
    static Node action(std::string name, Task task, Cancel stop = {}) {
        return {std::move(name), Kind::action, std::move(task), std::move(stop), {}};
    }
    static Node selector(std::string name, std::vector<Node> children) {
        return {std::move(name), Kind::selector, {}, {}, std::move(children)};
    }
    static Node sequence(std::string name, std::vector<Node> children, bool resume = false) {
        return {std::move(name), resume ? Kind::memory_sequence : Kind::sequence, {}, {}, std::move(children)};
    }
    static Node invert(std::string name, Node child) {
        return {std::move(name), Kind::invert, {}, {}, {std::move(child)}};
    }
    explicit Behavior(Node root) { compile(std::move(root)); }
    Behavior(const Behavior&) = delete;
    Behavior& operator=(const Behavior&) = delete;

    [[nodiscard]] const auto& program() const { return code_; }
    Status tick(Execution& state, Context& context) const {
        if (state.owner && state.owner != this) throw std::logic_error("execution belongs to another tree");
        state.owner = this;
        state.trace.assign(code_.size(),Status::idle);
        state.cursor.resize(code_.size());
        const auto result = evaluate(0,state,context);
        if (result != Status::running) interrupt(state,context);
        for (std::size_t i=0; i<code_.size(); ++i) {
            if (state.trace[i]!=Status::running) state.cursor[i]=0;
        }
        return result;
    }
    void halt(Execution& state, Context& context) const {
        if (state.owner && state.owner != this) throw std::logic_error("wrong tree");
        interrupt(state,context);
        state = {};
    }
private:
    static constexpr std::size_t none = static_cast<std::size_t>(-1);
    std::size_t compile(Node node) {
        const bool leaf = node.kind==Kind::action || node.kind==Kind::check;
        if (node.name.empty() || leaf!=node.children.empty() || leaf!=bool(node.run) ||
            (node.kind==Kind::invert && node.children.size()!=1)) {
            throw std::invalid_argument("invalid behavior node");
        }
        const auto id=code_.size();
        code_.push_back({std::move(node.name),node.kind,std::move(node.run),std::move(node.cancel),{}});
        for (auto& child : node.children) {
            const auto index=compile(std::move(child));
            code_[id].children.push_back(index);
        }
        return id;
    }
    void interrupt(Execution& state, Context& context) const {
        if (state.active==none) return;
        const auto& previous=code_[std::exchange(state.active,none)];
        ++state.aborts;
        if (previous.cancel) previous.cancel(context);
    }
    Status evaluate(std::size_t id, Execution& state, Context& context) const {
        const auto& node=code_[id];
        auto& result=state.trace[id];
        if (node.kind==Kind::check) return result=node.run(context);
        if (node.kind==Kind::action) {
            // Release old resources before the new action acquires them.
            if (state.active!=id) interrupt(state,context);
            result=node.run(context);
            if (result==Status::idle) throw std::logic_error("action returned idle");
            state.active=result==Status::running ? id : none;
            return result;
        }
        if (node.kind==Kind::invert) {
            const auto s=evaluate(node.children[0],state,context);
            return result=s==Status::running?s:(s==Status::success?Status::failure:Status::success);
        }
        const bool selector=node.kind==Kind::selector;
        const bool resume=node.kind==Kind::memory_sequence;
        const auto next=selector?Status::failure:Status::success;
        for (std::size_t i=resume?state.cursor[id]:0; i<node.children.size(); ++i) {
            const auto s=evaluate(node.children[i],state,context);
            if (s==next) continue;
            if (resume && s==Status::running) state.cursor[id]=i;
            return result=s;
        }
        return result=next;
    }
    std::vector<Entry> code_;
};
} // namespace sentinel::ai
