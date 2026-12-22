#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace sentinel::script {
struct Input { std::string_view key; double value; };
struct Command {
    std::array<char,24> name{};
    std::array<double,2> args{};
    int arity{};
    std::string_view key() const { return name.data(); }
};
struct Batch {
    std::array<Command,8> items{};
    std::size_t size{};
    std::span<const Command> view() const { return {items.data(),size}; }
};
struct Heap {
    std::size_t live{},peak{},allocations{},denied{};
};

// Owns one isolated Lua state. The host supplies read-only numbers and
// validates returned commands before mutating the world. Single owner thread.
class Program {
public:
    static constexpr std::size_t max_bytes=8192,heap_limit=256*1024;
    static constexpr int instruction_limit=50'000;
    explicit Program(std::string_view text);
    ~Program();
    Program(const Program&)=delete;
    Program& operator=(const Program&)=delete;
    bool run(std::span<const Input> values,Batch& result,std::string& error);
    Heap memory() const;
private:
    struct VM;
    std::unique_ptr<VM> vm_;
};
} // namespace sentinel::script
