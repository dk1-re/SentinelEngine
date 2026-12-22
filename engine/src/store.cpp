#include "sentinel/assets/store.hpp"

#include <charconv>
#include <chrono>
#include <fstream>
#include <unordered_set>

namespace sentinel::assets {
namespace fs = std::filesystem;
namespace {
constexpr std::uintmax_t max_bytes = 16 * 1024 * 1024;

Handle read_file(const fs::path& path, const std::string& key, std::uint64_t version) {
    if (!fs::is_regular_file(path)) throw std::runtime_error("missing asset: " + key);
    const auto stamp = fs::last_write_time(path);
    const auto size = fs::file_size(path);
    if (size > max_bytes) throw std::length_error("asset exceeds 16 MiB: " + key);
    std::ifstream stream(path, std::ios::binary);
    std::string data(static_cast<std::size_t>(size), '\0');
    if (!stream.read(data.data(), static_cast<std::streamsize>(size)) ||
        stream.peek() != std::char_traits<char>::eof() || fs::last_write_time(path) != stamp) {
        throw std::runtime_error("asset changed while reading: " + key);
    }
    return std::make_shared<const File>(File{key, std::move(data), stamp, version});
}

bool unchanged(const fs::path& path, const File& file) {
    std::error_code error;
    return fs::last_write_time(path, error) == file.stamp && !error &&
           fs::file_size(path, error) == file.bytes.size() && !error;
}

std::string_view token(std::string_view& text) {
    while (!text.empty()) {
        if (text.front() == '#') {
            const auto end = text.find('\n');
            text.remove_prefix(std::min(text.size(), end));
        } else if (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' || text.front() == '\n') {
            text.remove_prefix(1);
        } else break;
    }
    const auto n = std::min(text.size(), text.find_first_of("# \n\t\r"));
    const auto word = text.substr(0, n);
    text.remove_prefix(n);
    return word;
}

int value(std::string_view& text, int low, int high) {
    const auto word = token(text);
    if (word.empty()) throw std::invalid_argument("truncated PPM texture");
    int n{};
    const auto result = std::from_chars(word.data(), word.data() + word.size(), n);
    if (result.ec != std::errc{} || result.ptr != word.data() + word.size() || n < low || n > high) {
        throw std::invalid_argument("invalid PPM channel or dimension");
    }
    return n;
}
} // namespace

bool Ticket::ready() const {
    return load_ && load_->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

Handle Ticket::get() const {
    if (!load_) throw std::logic_error("empty asset ticket");
    return load_->result.get();
}

Store::Store(fs::path root, JobPool& workers) : root_(fs::canonical(root)), workers_(workers) {
    if (!fs::is_directory(root_)) throw std::invalid_argument("asset root is not a directory");
}

std::string Store::key(std::string_view path) const {
    if (path.empty() || path.find('\0') != std::string_view::npos) throw std::invalid_argument("empty asset key");
    const auto file = fs::path(path);
    if (file.has_root_path()) throw std::invalid_argument("absolute asset path");
    const auto normalized = fs::weakly_canonical(root_ / file).lexically_relative(root_);
    if (normalized.empty() || normalized == "." || *normalized.begin() == "..") {
        throw std::invalid_argument("asset escapes root");
    }
    return normalized.generic_string();
}

Ticket Store::request(std::string_view path, bool force) {
    const auto name = key(path);
    auto& entry = entries_[name];
    entry.touched=++clock_;
    const auto full = root_ / name;
    if (!force) {
        if (auto active = entry.pending.lock()) {
            ++stats_.coalesced;
            return Ticket{std::move(active)};
        }
        if (entry.current && unchanged(full, *entry.current)) {
            std::promise<Handle> promise;
            promise.set_value(entry.current);
            auto load = std::make_shared<Ticket::Load>(Ticket::Load{name, promise.get_future().share()});
            entry.latest = entry.current->version;
            entry.pending = load;
            ++stats_.cache_hits;
            return Ticket{std::move(load)};
        }
    }
    const auto version = next_++;
    auto job = workers_.submit([full, name, version] { return read_file(full, name, version); });
    auto load = std::make_shared<Ticket::Load>(Ticket::Load{name, job.share()});
    entry.latest = version;
    entry.pending = load;
    ++stats_.reads;
    return Ticket{std::move(load)};
}

Handle Store::current(std::string_view path) const {
    const auto it = entries_.find(key(path));
    if (it!=entries_.end()) it->second.touched=++clock_;
    return it == entries_.end() ? nullptr : it->second.current;
}

bool Store::changed(std::string_view path) const {
    const auto file = current(path);
    return !file || !unchanged(root_ / file->key, *file);
}

void Store::publish(std::span<const Ticket> tickets) {
    std::vector<std::pair<Entry*, Handle>> staged;
    staged.reserve(tickets.size());
    std::unordered_set<Entry*> seen;
    for (const auto& ticket : tickets) {
        auto data = ticket.get();
        auto it = entries_.find(data->key);
        if (it == entries_.end() || it->second.latest != data->version ||
            it->second.pending.lock() != ticket.load_ || !seen.insert(&it->second).second) {
            throw std::logic_error("stale, duplicate or foreign asset ticket: " + data->key);
        }
        staged.emplace_back(&it->second, std::move(data));
    }
    for (auto& [entry, file] : staged) {
        if (entry->current) stats_.resident_bytes-=entry->current->bytes.size();
        stats_.resident_bytes+=file->bytes.size();
        entry->touched=++clock_;
        entry->current = std::move(file);
        entry->pending.reset();
    }
    if (!staged.empty()) ++stats_.publications;
    stats_.high_water=std::max(stats_.high_water,stats_.resident_bytes);
}

std::size_t Store::collect() {
    return std::erase_if(entries_, [this](const auto& item) {
        const auto& e=item.second;
        if (!e.pending.expired() || e.current.use_count()>1) return false;
        if (e.current) {stats_.resident_bytes-=e.current->bytes.size(); ++stats_.evictions;}
        return true;
    });
}

std::size_t Store::trim(std::size_t budget) {
    if (stats_.resident_bytes<=budget) return 0;
    std::vector<decltype(entries_)::iterator> can_drop;
    for (auto it=entries_.begin();it!=entries_.end();++it) {
        const auto& e=it->second;
        if (e.pending.expired() && e.current.use_count()==1) can_drop.push_back(it);
    }
    std::ranges::sort(can_drop,{},[](auto it){return it->second.touched;});
    std::size_t removed=0;
    for (auto it:can_drop) {
        if (stats_.resident_bytes<=budget) break;
        stats_.resident_bytes-=it->second.current->bytes.size();
        entries_.erase(it);
        ++removed;
    }
    stats_.evictions+=removed;
    return removed;
}

Image decode_ppm(std::string_view text) {
    if (token(text) != "P3") throw std::invalid_argument("expected P3 PPM");
    Image image;
    image.width = value(text, 1, 4096);
    image.height = value(text, 1, 4096);
    const int max = value(text, 1, 255);
    const auto bytes = static_cast<std::size_t>(image.width) * image.height * 3;
    if (bytes > text.size()) throw std::invalid_argument("truncated PPM pixels");
    image.rgb.reserve(bytes);
    for (std::size_t i = 0; i < bytes; ++i) {
        image.rgb.push_back(static_cast<std::uint8_t>((value(text, 0, max) * 255 + max / 2) / max));
    }
    if (!token(text).empty()) throw std::invalid_argument("trailing PPM data");
    return image;
}

} // namespace sentinel::assets
