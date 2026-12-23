#pragma once
#include "allocator.hpp"
#include "workload.hpp"

namespace memsim {

struct FragStats {
    double internal = 0;     // mean of 1 - requested / block bytes in use
    double external = 0;     // mean of 1 - largest free block / all free bytes
    std::uint64_t allocs = 0;
    std::uint64_t failed = 0;            // requests that returned nullptr
    std::uint64_t failed_fragmented = 0; // ... although enough free bytes existed in total
    double alloc_steps = 0;  // per allocation
    double free_steps = 0;   // per free
};

// Replays the trace while sampling fragmentation. Not timed.
FragStats measure_fragmentation(Kind kind, const Trace& trace, std::size_t arena_bytes);

// Smallest arena, as a multiple of the trace's peak live bytes, that serves every
// request. Tries 1.00, 1.01, 1.02 ... and returns the first that works (0 if none up to 4).
double heap_needed(Kind kind, const Trace& trace);

// Median nanoseconds per operation over several full replays, with no sampling.
double time_ns_per_op(Kind kind, const Trace& trace, std::size_t arena_bytes, int repeats);

}  // namespace memsim
