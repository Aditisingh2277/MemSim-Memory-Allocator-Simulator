// First fit and best fit. Both share the same heap layout, splitting and
// coalescing code, so the ONLY difference being measured is the search policy.
//
//   allocated: [ size|0 | prev_size | payload ........................ ]
//   free:      [ size|1 | prev_size | next* | prev* | unused ......... ]
//
// prev_size is a boundary tag: it makes the block physically before this one
// reachable in O(1), so coalescing never needs a search.
// The free list is kept in address order.
#pragma once
#include "allocator.hpp"

namespace memsim {

enum class Fit { First, Best };

class FreeListAllocator final : public Allocator {
public:
    FreeListAllocator(std::size_t arena_bytes, Fit fit);

    void* allocate(std::size_t bytes) override;
    bool deallocate(void* p) override;

    std::string name() const override;
    std::size_t block_size_for(std::size_t bytes) const override;
    std::size_t largest_free_block() const override;
    std::vector<BlockView> blocks() const override;
    std::string check() const override;

    static constexpr std::size_t kAlign = 16;
    static constexpr std::size_t kHeader = 16;
    static constexpr std::size_t kMinBlock = 32;  // header + two list pointers

private:
    struct Block {
        std::size_t size_and_flag;
        std::size_t prev_size;  // 0 for the first block
        Block* next;            // valid only while free
        Block* prev;            // valid only while free

        std::size_t size() const { return size_and_flag & ~std::size_t{1}; }
        bool is_free() const { return size_and_flag & 1; }
        void set(std::size_t size, bool free) { size_and_flag = size | std::size_t{free}; }
    };

    Block* physical_next(Block* b) const;  // nullptr at the end of the arena
    Block* physical_prev(Block* b) const;  // nullptr at the start
    void set_size(Block* b, std::size_t size, bool free);  // also fixes next's tag

    Block* find_first(std::size_t need);
    Block* find_best(std::size_t need);

    void link_after(Block* where, Block* b);  // where == nullptr: at the head
    void unlink(Block* b);
    void replace(Block* old_block, Block* new_block);

    Fit fit_;
    Block* head_ = nullptr;
};

}  // namespace memsim
