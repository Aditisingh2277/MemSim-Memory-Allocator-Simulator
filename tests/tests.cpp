// Dependency-free tests. Exit code 0 means everything passed.
#include "metrics.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <sstream>

using namespace memsim;

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

static void check_heap(const Allocator& a) {
    const std::string problem = a.check();
    if (!problem.empty()) {
        std::printf("FAILED %s: %s\n", a.name().c_str(), problem.c_str());
        std::exit(1);
    }
}

// Random allocs and frees. Every payload is filled with its own byte, so any overlap
// or header damage shows up as a changed byte or a broken invariant.
static void fuzz(Kind kind, std::size_t arena, std::uint64_t seed) {
    struct Live { unsigned char* p; std::size_t size; unsigned char fill; };
    auto a = make_allocator(kind, arena);
    const std::size_t start_blocks = a->blocks().size();
    std::vector<Live> live;
    std::mt19937_64 rng(seed);

    const auto release = [&](std::size_t i) {
        const Live v = live[i];
        for (std::size_t j = 0; j < v.size; ++j) CHECK(v.p[j] == v.fill);
        CHECK(a->deallocate(v.p));
        CHECK(!a->deallocate(v.p));  // double free is caught
        live[i] = live.back();
        live.pop_back();
    };

    for (int step = 0; step < 20000; ++step) {
        if (live.empty() || rng() % 100 < 55) {
            const std::size_t size = rng() % (rng() % 10 ? 300 : 5000);
            auto* p = static_cast<unsigned char*>(a->allocate(size));
            if (!p) {
                CHECK(a->largest_free_block() < a->block_size_for(size));  // failed only if it had to
                if (!live.empty()) release(rng() % live.size());
            } else {
                CHECK(reinterpret_cast<std::uintptr_t>(p) % 16 == 0);
                const auto fill = static_cast<unsigned char>(rng());
                std::memset(p, fill, size);
                live.push_back({p, size, fill});
            }
        } else {
            release(rng() % live.size());
        }
        if (step % 16 == 0) check_heap(*a);
    }
    while (!live.empty()) release(live.size() - 1);
    check_heap(*a);
    CHECK(a->free_bytes() == a->arena_size());
    CHECK(a->blocks().size() == start_blocks);  // fully coalesced again
}

// Leaves two holes, a large one first and a snug one later, then asks for a small block.
static void policies_differ() {
    for (Kind k : {Kind::FirstFit, Kind::BestFit}) {
        auto a = make_allocator(k, 4096);
        void* big = a->allocate(500);
        a->allocate(16);
        void* snug = a->allocate(100);
        a->allocate(16);
        a->deallocate(big);
        a->deallocate(snug);
        CHECK(a->allocate(100) == (k == Kind::FirstFit ? big : snug));
        check_heap(*a);
    }
}

static void buddy_rounds_and_merges() {
    auto a = make_allocator(Kind::Buddy, 1024);
    CHECK(a->block_size_for(1) == 32);
    CHECK(a->block_size_for(64) == 64);
    CHECK(a->block_size_for(65) == 128);
    void* x = a->allocate(100);
    void* y = a->allocate(128);
    CHECK((a->offset_of(x) ^ a->offset_of(y)) == 128);  // they are buddies
    a->deallocate(x);
    CHECK(a->largest_free_block() == 512);
    a->deallocate(y);
    CHECK(a->largest_free_block() == 1024);
}

static void limits(Kind k) {
    auto a = make_allocator(k, 1024);
    CHECK(a->allocate(SIZE_MAX) == nullptr);
    CHECK(a->allocate(1025) == nullptr);
    CHECK(a->deallocate(nullptr));
    int outside = 0;
    CHECK(!a->deallocate(&outside));
    const std::size_t whole = k == Kind::Buddy ? 1024 : 1024 - 16;
    void* p = a->allocate(whole);
    CHECK(p != nullptr);
    CHECK(a->free_bytes() == 0 && a->largest_free_block() == 0);
    CHECK(a->allocate(1) == nullptr);
    CHECK(a->deallocate(p));
    check_heap(*a);
}

static void traces() {
    for (const auto& w : kWorkloads) {
        const Trace t = make_trace(w.name, 5000, 64 * 1024, 7);
        const Trace same = make_trace(w.name, 5000, 64 * 1024, 7);
        CHECK(t.ops.size() == 5000 && t.peak_live > 0);
        CHECK(std::equal(t.ops.begin(), t.ops.end(), same.ops.begin(),
                         [](Op a, Op b) { return a.id == b.id && a.size == b.size; }));
        for (Kind k : kAllKinds) {
            const double need = heap_needed(k, t);
            CHECK(need >= 1.0);
            const FragStats f = measure_fragmentation(k, t, std::size_t(double(t.peak_live) * need) + 32);
            CHECK(f.internal >= 0 && f.internal < 1 && f.external >= 0 && f.external < 1);
        }
    }
    std::istringstream good("a 7 100  # comment\n\na 9 50\nf 7\na 7 10\n");
    const Trace t = read_trace(good, "t");
    CHECK(t.ops.size() == 4 && t.objects == 3 && t.peak_live == 150);
    for (const char* text : {"f 1\n", "a 1 10\na 1 10\n", "a 1\n", "x 1\n", "a 1 0\n", ""}) {
        std::istringstream in(text);
        bool threw = false;
        try { read_trace(in, "t"); } catch (const std::runtime_error&) { threw = true; }
        CHECK(threw);
    }
}

int main() {
    for (Kind k : kAllKinds) {
        limits(k);
        for (std::uint64_t seed = 1; seed <= 5; ++seed) {
            fuzz(k, 64 * 1024, seed);
            fuzz(k, 50000, seed);  // not a power of two
        }
        std::printf("ok  %s\n", kind_name(k));
    }
    policies_differ();
    buddy_rounds_and_merges();
    traces();
    std::printf("all tests passed\n");
}
