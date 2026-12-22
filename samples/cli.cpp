#include "patrol.hpp"
#include "benchmark.hpp"

#include <charconv>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {

constexpr std::string_view help =
    "Sentinel Engine 0.1 | core sandbox\n"
    "  SentinelCLI [--ticks 1..1000000] [--profile | --bench 1..1000000]\n"
    "  Without --bench: replay a scripted patrol. With --bench: compare\n"
    "  dense and ECS motion updates with exact result checks.\n";

int parse_count(std::string_view value) {
    int count{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), count);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()
        || count < 1 || count > 1'000'000) {
        throw std::invalid_argument("expected an integer in [1, 1000000]");
    }
    return count;
}

int run_patrol(int ticks, bool profile) {
    patrol::Sandbox sandbox(profile);
    constexpr const char* actions[]{"online", "waypoint", "signal", "scanning", "return", "reroute"};
    std::cout << "Sentinel Engine 0.1 | Relay 07 | 60 Hz\n";
    for (int i = 0; i < ticks; ++i) {
        if (i == 60) sandbox.signal({420, 260});
        if (i == 420) sandbox.signal({715, 310});
        if (i == 450) sandbox.signal({130, 415});
        sandbox.step();
        if (i < 900) {
            for (auto it = sandbox.journal().rbegin(); it != sandbox.journal().rend(); ++it) {
                if (it->tick == sandbox.stats().ticks && it->action != patrol::Action::waypoint) {
                    std::cout << "  #" << std::setw(3) << it->tick << "  S-0" << it->unit + 1
                              << "  " << actions[static_cast<int>(it->action)]
                              << "  (" << it->at.x << ", " << it->at.y << ")\n";
                }
            }
        }
    }
    const auto& stats = sandbox.stats();
    std::cout << "ticks=" << stats.ticks << " entities=" << sandbox.entities().size()
              << " events=" << stats.events << " commands=" << stats.commands
              << " checksum=" << std::hex << sandbox.checksum() << std::dec << '\n';
    if (profile) {
        std::cout << "System timing (includes clock overhead)\n"
                     "stage                calls    mean_ns     peak_ns\n";
        for (const auto& entry : sandbox.timings()) {
            const auto mean = entry.total.count() / static_cast<std::int64_t>(entry.calls);
            std::cout << std::left << std::setw(20) << entry.name << std::right
                      << std::setw(6) << entry.calls << std::setw(11) << mean
                      << std::setw(12) << entry.peak.count() << '\n';
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        int ticks = 900;
        int bodies = 0;
        bool profile = false;
        for (int i = 1; i < argc; ++i) {
            const std::string_view option = argv[i];
            if (option == "--help") {
                std::cout << help;
                return 0;
            }
            if (option == "--profile") {
                profile = true;
                continue;
            }
            if (++i >= argc) throw std::invalid_argument("missing argument");
            if (option == "--ticks") ticks = parse_count(argv[i]);
            else if (option == "--bench") bodies = parse_count(argv[i]);
            else throw std::invalid_argument("unknown option");
        }
        if (bodies && profile) throw std::invalid_argument("choose --bench or --profile");
        return bodies ? patrol::benchmark(static_cast<std::size_t>(bodies), ticks) : run_patrol(ticks, profile);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n' << help;
        return 2;
    }
}
