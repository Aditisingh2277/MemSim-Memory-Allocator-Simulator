// Binary buddy system. Every block is 2^k bytes and starts at a multiple of 2^k,
// so a block's buddy is found by flipping one bit: buddy = offset XOR size.
//
// Block state lives in a side table (one byte per 32-byte unit), like the Linux
// page allocator, so a 4096-byte request really takes a 4096-byte block. The
// table costs 1/32 = 3.1% of the arena and is NOT part of the reported figures.
#pragma once
#include "allocator.hpp"
#include <array>

namespace memsim {

class BuddyAllocator final : public Allocator {
public:
    explicit BuddyAllocator(std::size_t arena_bytes);

    void* allocate(std::size_t bytes) override;
    bool deallocate(void* p) override;

    std::string name() const override { return "buddy"; }
    std::size_t block_size_for(std::size_t bytes) const override;
    std::size_t largest_free_block() const override;
    std::vector<BlockView> blocks() const override;
    std::string check() const override;

    static constexpr unsigned kMinOrder = 5;  // 32 bytes
    static constexpr std::size_t kMinBlock = std::size_t{1} << kMinOrder;

private:
    struct Node { Node* next; Node* prev; };
    static constexpr std::uint8_t kFree = 0x80;  // table entry: order | kFree; 0 = not a block start

    static unsigned order_for(std::size_t bytes);
    std::uint8_t& state(std::size_t offset) { return table_[offset >> kMinOrder]; }
    std::uint8_t state(std::size_t offset) const { return table_[offset >> kMinOrder]; }
    void push(std::size_t offset, unsigned order);
    void remove(std::size_t offset, unsigned order);

    std::array<Node*, 64> heads_{};
    std::uint64_t nonempty_ = 0;  // bit k set when heads_[k] has a block
    std::vector<std::uint8_t> table_;
};

}  // namespace memsim
