#pragma once

#include "sentinel/ai/perception.hpp"

namespace sentinel::ai {
using AgentId = unsigned;
enum class Duty { patrol, investigate, pursue, flank, intercept, search };

struct Member {
    AgentId id{};
    Vec at{};
    std::optional<Observation> report;
};
struct Order {
    AgentId id{};
    Duty duty{Duty::patrol};
    Vec goal{};
};
struct Contact {
    AgentId reporter{};
    Observation observation{};
    Vec heading{};
};
struct Tactics {
    Step investigate{210}, pursue{42}, search{300}, shift_sector{90};
    float flank_range{3.4f}, intercept_range{4.2f};
};

// The squad has no access to the subject, map, ECS or any game-specific
// state. It receives one simultaneous snapshot and returns ID-sorted orders.
class Squad {
public:
    explicit Squad(Tactics settings={});
    void coordinate(Step now, std::span<const Member> members);
    [[nodiscard]] const std::optional<Contact>& contact() const { return contact_; }
    [[nodiscard]] std::span<const Order> orders() const { return orders_; }
    [[nodiscard]] const Order& order(AgentId id) const;
    void reset();
private:
    Tactics cfg_;
    std::optional<Contact> contact_;
    std::vector<Member> roster_;
    std::vector<Order> orders_;
    AgentId flank_{};
};
} // namespace sentinel::ai
