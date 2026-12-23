#include "workload.hpp"
#include <algorithm>
#include <istream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace memsim {

const std::vector<WorkloadInfo> kWorkloads = {
    {"uniform", "sizes uniform in 16-4096 B, random lifetimes"},
    {"small", "mostly 16-256 B, 1 in 50 up to 8 KB (typical object-heavy program)"},
    {"pow2", "sizes are exact powers of two, 32-4096 B (best case for buddy)"},
    {"mixed", "small long-lived objects between large short-lived buffers"},
    {"phases", "the size range changes completely every phase"},
};

namespace {

// std:: distributions differ between standard libraries; this does not,
// so a seed gives the same trace on every compiler.
class Rng {
public:
    explicit Rng(std::uint64_t seed) : gen_(seed) {}
    std::uint32_t range(std::uint32_t lo, std::uint32_t hi) {  // inclusive
        return lo + static_cast<std::uint32_t>(gen_() % (std::uint64_t{hi} - lo + 1));
    }
    bool chance(unsigned percent) { return range(1, 100) <= percent; }

private:
    std::mt19937_64 gen_;
};

class Builder {
public:
    Builder(std::string name, std::size_t ops) { t_.name = std::move(name); t_.ops.reserve(ops); }

    using Pool = std::vector<std::pair<std::uint32_t, std::uint32_t>>;  // id, size

    void alloc(Pool& pool, std::uint32_t size) {
        t_.ops.push_back({t_.objects, size});
        pool.push_back({t_.objects++, size});
        live_ += size;
        t_.peak_live = std::max(t_.peak_live, live_);
    }
    void free_random(Pool& pool, Rng& rng) {
        const auto i = rng.range(0, static_cast<std::uint32_t>(pool.size() - 1));
        std::swap(pool[i], pool.back());
        t_.ops.push_back({pool.back().first, 0});
        live_ -= pool.back().second;
        pool.pop_back();
    }
    std::uint64_t live() const { return live_; }
    std::size_t count() const { return t_.ops.size(); }
    Trace take() { return std::move(t_); }

private:
    Trace t_;
    std::uint64_t live_ = 0;
};

std::uint32_t draw_size(const std::string& w, Rng& rng, std::size_t phase) {
    if (w == "uniform") return rng.range(16, 4096);
    if (w == "small") return rng.chance(2) ? rng.range(257, 8192) : rng.range(16, 256);
    if (w == "pow2") return 1u << rng.range(5, 12);
    // phases: small objects, then large, then medium, and round again
    static constexpr std::uint32_t lo[] = {16, 2048, 256}, hi[] = {256, 8192, 1024};
    return rng.range(lo[phase % 3], hi[phase % 3]);
}

}  // namespace

Trace make_trace(const std::string& name, std::size_t ops, std::size_t live_bytes,
                 std::uint64_t seed) {
    if (std::none_of(kWorkloads.begin(), kWorkloads.end(),
                     [&](const WorkloadInfo& w) { return name == w.name; }))
        throw std::invalid_argument("unknown workload: " + name);

    Rng rng(seed);
    Builder b(name, ops);
    Builder::Pool pool;

    if (name == "mixed") {
        // A quarter of live memory is small and long-lived, the rest is big buffers
        // that turn over quickly. The small ones pin the gaps between the buffers.
        Builder::Pool small;
        std::uint64_t small_live = 0;
        while (b.count() < ops) {
            if (rng.chance(30)) {
                if (small_live < live_bytes / 4) {
                    const auto size = rng.range(16, 128);
                    b.alloc(small, size);
                    small_live += size;
                } else {
                    const auto before = b.live();
                    b.free_random(small, rng);
                    small_live -= before - b.live();
                }
            } else if (b.live() - small_live < live_bytes / 4 * 3) {
                b.alloc(pool, rng.range(1024, 16384));
            } else {
                b.free_random(pool, rng);
            }
        }
        return b.take();
    }

    // Fill to the target, then hover around it, freeing random objects.
    const std::size_t phase_len = std::max<std::size_t>(ops / 9, 1);
    while (b.count() < ops) {
        const std::size_t phase = b.count() / phase_len;
        if (b.live() < live_bytes || pool.empty())
            b.alloc(pool, draw_size(name, rng, phase));
        else
            b.free_random(pool, rng);
    }
    return b.take();
}

Trace read_trace(std::istream& in, const std::string& name) {
    Trace t;
    t.name = name;
    std::unordered_map<std::uint64_t, Op> live;  // file id -> our id and size
    std::uint64_t bytes = 0;
    std::string line;
    for (std::size_t n = 1; std::getline(in, line); ++n) {
        const auto bad = [&](const char* why) {
            return std::runtime_error(name + ":" + std::to_string(n) + ": " + why);
        };
        std::istringstream s(line.substr(0, line.find('#')));
        std::string kind, extra;
        if (!(s >> kind)) continue;
        std::uint64_t id = 0, size = 0;
        if (kind == "a") {
            if (!(s >> id >> size) || s >> extra) throw bad("expected: a <id> <bytes>");
            if (size == 0 || size > UINT32_MAX) throw bad("size out of range");
            const Op op{t.objects, static_cast<std::uint32_t>(size)};
            if (!live.emplace(id, op).second) throw bad("id is already live");
            t.ops.push_back(op);
            ++t.objects;
            bytes += size;
            t.peak_live = std::max(t.peak_live, bytes);
        } else if (kind == "f") {
            if (!(s >> id) || s >> extra) throw bad("expected: f <id>");
            const auto it = live.find(id);
            if (it == live.end()) throw bad("id is not live");
            t.ops.push_back({it->second.id, 0});
            bytes -= it->second.size;
            live.erase(it);
        } else {
            throw bad("expected 'a' or 'f'");
        }
    }
    if (t.ops.empty()) throw std::runtime_error(name + ": no operations");
    return t;
}

}  // namespace memsim
