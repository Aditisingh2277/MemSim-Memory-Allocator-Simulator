#include "metrics.hpp"
#include <algorithm>
#include <chrono>

namespace memsim {

FragStats measure_fragmentation(Kind kind, const Trace& trace, std::size_t arena_bytes) {
    auto a = make_allocator(kind, arena_bytes);
    std::vector<void*> ptr(trace.objects, nullptr);
    std::vector<std::uint32_t> size(trace.objects, 0);
    FragStats s;
    std::uint64_t requested = 0, frees = 0, samples = 0;
    // Skip the first half (the heap is still filling), then take about 1000 samples.
    const std::size_t warmup = trace.ops.size() / 2;
    const std::size_t every = std::max<std::size_t>(trace.ops.size() / 2000, 1);

    for (std::size_t i = 0; i < trace.ops.size(); ++i) {
        const Op op = trace.ops[i];
        if (op.size) {
            ++s.allocs;
            ptr[op.id] = a->allocate(op.size);
            if (ptr[op.id]) {
                size[op.id] = op.size;
                requested += op.size;
            } else {
                ++s.failed;
                if (a->free_bytes() >= a->block_size_for(op.size)) ++s.failed_fragmented;
            }
        } else if (ptr[op.id]) {
            ++frees;
            a->deallocate(ptr[op.id]);
            requested -= size[op.id];
        }
        if (i >= warmup && i % every == 0) {
            ++samples;
            if (a->used_bytes())
                s.internal += 1.0 - double(requested) / double(a->used_bytes());
            if (a->free_bytes())
                s.external += 1.0 - double(a->largest_free_block()) / double(a->free_bytes());
        }
    }
    if (samples) {
        s.internal /= double(samples);
        s.external /= double(samples);
    }
    if (s.allocs) s.alloc_steps = double(a->counters().alloc_steps) / double(s.allocs);
    if (frees) s.free_steps = double(a->counters().free_steps) / double(frees);
    return s;
}

double heap_needed(Kind kind, const Trace& trace) {
    std::vector<void*> ptr(trace.objects);
    for (int percent = 100; percent <= 400; ++percent) {
        auto a = make_allocator(kind, trace.peak_live * std::uint64_t(percent) / 100);
        bool ok = true;
        for (const Op op : trace.ops) {
            if (!op.size) {
                a->deallocate(ptr[op.id]);
            } else if (!(ptr[op.id] = a->allocate(op.size))) {
                ok = false;
                break;
            }
        }
        if (ok) return percent / 100.0;
    }
    return 0;
}

double time_ns_per_op(Kind kind, const Trace& trace, std::size_t arena_bytes, int repeats) {
    using Clock = std::chrono::steady_clock;
    std::vector<double> runs;
    for (int r = 0; r < repeats; ++r) {
        auto a = make_allocator(kind, arena_bytes);
        std::vector<void*> ptr(trace.objects, nullptr);
        const auto start = Clock::now();
        for (const Op op : trace.ops) {
            if (op.size) ptr[op.id] = a->allocate(op.size);
            else a->deallocate(ptr[op.id]);
        }
        const std::chrono::duration<double, std::nano> took = Clock::now() - start;
        runs.push_back(took.count() / double(trace.ops.size()));
    }
    std::nth_element(runs.begin(), runs.begin() + runs.size() / 2, runs.end());
    return runs[runs.size() / 2];
}

}  // namespace memsim
