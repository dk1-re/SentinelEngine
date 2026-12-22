#pragma once
#include "sentinel/core/job_pool.hpp"
#include <atomic>
#include <chrono>
#include <memory>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>

namespace sentinel::ai {
struct Query { std::string prompt,grammar; };
using Clock=std::chrono::steady_clock;
struct Stop {
    std::stop_token token;
    Clock::time_point deadline;
    bool requested() const { return token.stop_requested() || Clock::now()>=deadline; }
};
using Generator=std::function<std::string(const Query&,Stop)>;
enum class ResultCode { ok, timeout, failed };
struct Completion {
    ResultCode code{};
    std::string text;
    long long ms{};
};

// One in-flight turn per conversation. Cancel drops the receiving end even
// if an external provider returns late. Workers only see value snapshots.
class Channel {
public:
    explicit Channel(Generator generate);
    ~Channel() { cancel(); }
    bool submit(Query request,std::chrono::milliseconds budget=std::chrono::seconds{15});
    std::optional<Completion> poll();
    void cancel();
    bool busy() const { return future_.valid(); }
    bool enabled() const { return bool(generate_); }
private:
    Generator generate_;
    std::stop_source stop_;
    Clock::time_point sent_,deadline_;
    std::future<std::string> future_;
    std::shared_ptr<std::atomic<int>> outstanding_=std::make_shared<std::atomic<int>>(0);
    JobPool jobs_{1};
};

// Optional Windows CPU module next to the executable. No process, HTTP,
// environment variables or global DLL search directories are required.
std::filesystem::path application_dir();
Generator local_model();
} // namespace sentinel::ai
