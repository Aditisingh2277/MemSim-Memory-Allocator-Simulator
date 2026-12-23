// A workload is a fixed list of operations, generated once and replayed on every
// allocator, so all three see exactly the same requests in the same order.
#pragma once
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace memsim {

struct Op {
    std::uint32_t id;    // which object
    std::uint32_t size;  // bytes to allocate; 0 means "free this object"
};

struct Trace {
    std::string name;
    std::vector<Op> ops;
    std::uint32_t objects = 0;    // ids are 0 .. objects-1
    std::uint64_t peak_live = 0;  // most requested bytes live at once
};

struct WorkloadInfo { const char* name; const char* what; };
extern const std::vector<WorkloadInfo> kWorkloads;

// live_bytes: how much requested memory the workload tries to keep live.
Trace make_trace(const std::string& name, std::size_t ops, std::size_t live_bytes,
                 std::uint64_t seed);

// Text format, one operation per line: "a <id> <bytes>" or "f <id>". '#' starts a comment.
Trace read_trace(std::istream& in, const std::string& name);

}  // namespace memsim
