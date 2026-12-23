#include "buddy.hpp"
#include <algorithm>
#include <bit>

namespace memsim {

BuddyAllocator::BuddyAllocator(std::size_t arena_bytes)
    : Allocator(std::max(arena_bytes / kMinBlock * kMinBlock, kMinBlock)),
      table_(arena_.size() >> kMinOrder, 0) {
    // The arena need not be a power of two: tile it with the largest blocks that fit.
    // From offset 0 these come out in descending order, so each one is aligned.
    std::size_t off = 0;
    while (off < arena_.size()) {
        const unsigned order = std::bit_width(arena_.size() - off) - 1;
        push(off, order);
        off += std::size_t{1} << order;
    }
    free_bytes_ = arena_.size();
}

unsigned BuddyAllocator::order_for(std::size_t bytes) {
    return bytes <= kMinBlock ? kMinOrder : static_cast<unsigned>(std::bit_width(bytes - 1));
}

std::size_t BuddyAllocator::block_size_for(std::size_t bytes) const {
    const unsigned order = order_for(bytes);
    return order >= 64 ? SIZE_MAX : std::size_t{1} << order;
}

void BuddyAllocator::push(std::size_t offset, unsigned order) {
    auto* n = reinterpret_cast<Node*>(arena_.base() + offset);
    n->prev = nullptr;
    n->next = heads_[order];
    if (n->next) n->next->prev = n;
    heads_[order] = n;
    nonempty_ |= std::uint64_t{1} << order;
    state(offset) = static_cast<std::uint8_t>(order | kFree);
}

void BuddyAllocator::remove(std::size_t offset, unsigned order) {
    auto* n = reinterpret_cast<Node*>(arena_.base() + offset);
    (n->prev ? n->prev->next : heads_[order]) = n->next;
    if (n->next) n->next->prev = n->prev;
    if (!heads_[order]) nonempty_ &= ~(std::uint64_t{1} << order);
    state(offset) = 0;
}

void* BuddyAllocator::allocate(std::size_t bytes) {
    const unsigned order = order_for(bytes);
    if (order >= 64) return nullptr;
    const std::uint64_t candidates = nonempty_ >> order;
    if (!candidates) return nullptr;

    unsigned k = order + static_cast<unsigned>(std::countr_zero(candidates));
    const std::size_t off = offset_of(heads_[k]);
    remove(off, k);
    while (k > order) {  // split, keeping the low half each time
        --k;
        ++counters_.alloc_steps;
        push(off + (std::size_t{1} << k), k);
    }
    state(off) = static_cast<std::uint8_t>(order);
    free_bytes_ -= std::size_t{1} << order;
    return arena_.base() + off;
}

bool BuddyAllocator::deallocate(void* p) {
    if (!p) return true;
    std::size_t off = offset_of(p);
    if (off >= arena_.size() || off % kMinBlock != 0) return false;
    const std::uint8_t s = state(off);
    if (s == 0 || (s & kFree)) return false;  // not a live block

    unsigned order = s;
    free_bytes_ += std::size_t{1} << order;
    state(off) = 0;
    for (;;) {  // merge upward while the buddy is free and the same size
        const std::size_t buddy = off ^ (std::size_t{1} << order);
        if (buddy >= arena_.size() || state(buddy) != (order | kFree)) break;
        remove(buddy, order);
        off = std::min(off, buddy);
        ++order;
        ++counters_.free_steps;
    }
    push(off, order);
    return true;
}

std::size_t BuddyAllocator::largest_free_block() const {
    return nonempty_ ? std::size_t{1} << (std::bit_width(nonempty_) - 1) : 0;
}

std::vector<BlockView> BuddyAllocator::blocks() const {
    std::vector<BlockView> out;
    for (std::size_t off = 0; off < arena_.size();) {
        const std::uint8_t s = state(off);
        const std::size_t size = std::size_t{1} << (s & ~kFree);
        out.push_back({off, size, (s & kFree) != 0});
        off += size;
    }
    return out;
}

std::string BuddyAllocator::check() const {
    std::size_t free_total = 0, free_blocks = 0, listed = 0;
    for (std::size_t off = 0; off < arena_.size();) {
        const std::uint8_t s = state(off);
        const unsigned order = s & ~kFree;
        if (order < kMinOrder) return "missing block start";
        const std::size_t size = std::size_t{1} << order;
        if (off % size) return "misaligned block";
        if (off + size > arena_.size()) return "block runs past the arena";
        for (std::size_t u = off + kMinBlock; u < off + size; u += kMinBlock)
            if (state(u)) return "stale entry inside a block";
        if (s & kFree) {
            const std::size_t buddy = off ^ size;
            if (buddy < arena_.size() && state(buddy) == s) return "free buddies not merged";
            free_total += size;
            ++free_blocks;
        }
        off += size;
    }
    for (unsigned k = 0; k < heads_.size(); ++k) {
        if (((nonempty_ >> k) & 1) != (heads_[k] != nullptr)) return "order bitmap is wrong";
        for (Node *n = heads_[k], *prev = nullptr; n; prev = n, n = n->next, ++listed) {
            if (n->prev != prev) return "broken back link";
            if (state(offset_of(n)) != (k | kFree)) return "listed block has the wrong state";
        }
    }
    if (listed != free_blocks) return "free lists out of step with table";
    if (free_total != free_bytes_) return "free byte count is wrong";
    return "";
}

}  // namespace memsim
