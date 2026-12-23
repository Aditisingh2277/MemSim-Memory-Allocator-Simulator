// Common interface for every allocator in the simulator.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace memsim {

// One page-aligned slab of real memory. Allocators hand out pointers into it.
class Arena {
public:
    explicit Arena(std::size_t bytes);
    std::byte* base() const { return base_; }
    std::size_t size() const { return size_; }

private:
    struct Release { void operator()(std::byte* p) const; };
    std::size_t size_;
    std::unique_ptr<std::byte, Release> mem_;
    std::byte* base_;
};

struct BlockView {           // used by the heap map and the tests
    std::size_t offset;
    std::size_t size;        // whole block, including any header
    bool free;
};

struct Counters {
    std::uint64_t alloc_steps = 0;  // free blocks inspected, or buddy splits
    std::uint64_t free_steps = 0;   // blocks walked, or buddy merges
};

class Allocator {
public:
    virtual ~Allocator() = default;

    virtual void* allocate(std::size_t bytes) = 0;  // nullptr when it does not fit
    virtual bool deallocate(void* p) = 0;           // false on a detected bad or double free

    virtual std::string name() const = 0;
    virtual std::size_t block_size_for(std::size_t bytes) const = 0;
    virtual std::size_t largest_free_block() const = 0;
    virtual std::vector<BlockView> blocks() const = 0;  // in address order
    virtual std::string check() const = 0;              // "" when all invariants hold

    std::size_t arena_size() const { return arena_.size(); }
    std::size_t free_bytes() const { return free_bytes_; }
    std::size_t used_bytes() const { return arena_.size() - free_bytes_; }
    const Counters& counters() const { return counters_; }
    std::size_t offset_of(const void* p) const {
        return static_cast<std::size_t>(static_cast<const std::byte*>(p) - arena_.base());
    }

protected:
    explicit Allocator(std::size_t arena_bytes) : arena_(arena_bytes) {}
    Arena arena_;
    std::size_t free_bytes_ = 0;
    Counters counters_;
};

enum class Kind { FirstFit, BestFit, Buddy };
inline constexpr Kind kAllKinds[] = {Kind::FirstFit, Kind::BestFit, Kind::Buddy};
std::unique_ptr<Allocator> make_allocator(Kind kind, std::size_t arena_bytes);
const char* kind_name(Kind kind);

}  // namespace memsim
