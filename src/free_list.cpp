#include "free_list.hpp"
#include <algorithm>

namespace memsim {

FreeListAllocator::FreeListAllocator(std::size_t arena_bytes, Fit fit)
    : Allocator(std::max(arena_bytes / kAlign * kAlign, kMinBlock)), fit_(fit) {
    head_ = reinterpret_cast<Block*>(arena_.base());
    head_->set(arena_.size(), true);
    head_->prev_size = 0;
    head_->next = head_->prev = nullptr;
    free_bytes_ = arena_.size();
}

std::string FreeListAllocator::name() const {
    return fit_ == Fit::First ? "first-fit" : "best-fit";
}

std::size_t FreeListAllocator::block_size_for(std::size_t bytes) const {
    if (bytes > SIZE_MAX - kHeader - kAlign) return SIZE_MAX;
    return std::max((bytes + kHeader + kAlign - 1) / kAlign * kAlign, kMinBlock);
}

// ---- physical neighbours -------------------------------------------------

FreeListAllocator::Block* FreeListAllocator::physical_next(Block* b) const {
    std::byte* n = reinterpret_cast<std::byte*>(b) + b->size();
    return n == arena_.base() + arena_.size() ? nullptr : reinterpret_cast<Block*>(n);
}

FreeListAllocator::Block* FreeListAllocator::physical_prev(Block* b) const {
    if (b->prev_size == 0) return nullptr;
    return reinterpret_cast<Block*>(reinterpret_cast<std::byte*>(b) - b->prev_size);
}

void FreeListAllocator::set_size(Block* b, std::size_t size, bool free) {
    b->set(size, free);
    if (Block* n = physical_next(b)) n->prev_size = size;
}

// ---- free list -----------------------------------------------------------

void FreeListAllocator::link_after(Block* where, Block* b) {
    b->prev = where;
    b->next = where ? where->next : head_;
    if (b->next) b->next->prev = b;
    (where ? where->next : head_) = b;
}

void FreeListAllocator::unlink(Block* b) {
    (b->prev ? b->prev->next : head_) = b->next;
    if (b->next) b->next->prev = b->prev;
}

void FreeListAllocator::replace(Block* old_block, Block* new_block) {
    // Read the links first: the two blocks may overlap.
    Block* next = old_block->next;
    Block* prev = old_block->prev;
    new_block->next = next;
    new_block->prev = prev;
    (prev ? prev->next : head_) = new_block;
    if (next) next->prev = new_block;
}

// ---- the two policies ----------------------------------------------------

FreeListAllocator::Block* FreeListAllocator::find_first(std::size_t need) {
    for (Block* b = head_; b; b = b->next) {
        ++counters_.alloc_steps;
        if (b->size() >= need) return b;
    }
    return nullptr;
}

FreeListAllocator::Block* FreeListAllocator::find_best(std::size_t need) {
    Block* best = nullptr;
    for (Block* b = head_; b; b = b->next) {
        ++counters_.alloc_steps;
        if (b->size() < need) continue;
        if (b->size() == need) return b;  // cannot do better than exact
        if (!best || b->size() < best->size()) best = b;
    }
    return best;
}

// ---- allocate / free -----------------------------------------------------

void* FreeListAllocator::allocate(std::size_t bytes) {
    const std::size_t need = block_size_for(bytes);
    if (need > free_bytes_) return nullptr;
    Block* b = fit_ == Fit::First ? find_first(need) : find_best(need);
    if (!b) return nullptr;

    const std::size_t rest = b->size() - need;
    if (rest >= kMinBlock) {
        // Split: we take the low part, the remainder takes our place in the list.
        auto* tail = reinterpret_cast<Block*>(reinterpret_cast<std::byte*>(b) + need);
        replace(b, tail);
        b->set(need, false);
        tail->prev_size = need;
        set_size(tail, rest, true);
    } else {
        unlink(b);
        b->set(b->size(), false);  // too small to split: hand over the whole block
    }
    free_bytes_ -= b->size();
    return reinterpret_cast<std::byte*>(b) + kHeader;
}

bool FreeListAllocator::deallocate(void* p) {
    if (!p) return true;
    const std::size_t off = offset_of(p);
    if (off < kHeader || off >= arena_.size() || off % kAlign != 0) return false;
    Block* b = reinterpret_cast<Block*>(static_cast<std::byte*>(p) - kHeader);
    if (b->is_free()) return false;  // double free

    free_bytes_ += b->size();
    Block* before = physical_prev(b);
    Block* after = physical_next(b);
    const bool merge_before = before && before->is_free();
    const bool merge_after = after && after->is_free();

    if (merge_before) {
        std::size_t size = before->size() + b->size();
        if (merge_after) {
            unlink(after);
            size += after->size();
        }
        b->set(b->size(), true);  // stale header still says "free": catches double frees
        set_size(before, size, true);
    } else if (merge_after) {
        const std::size_t size = b->size() + after->size();
        replace(after, b);
        set_size(b, size, true);
    } else {
        // Keep address order: walk back to the nearest free block.
        Block* where = before;
        while (where && !where->is_free()) {
            ++counters_.free_steps;
            where = physical_prev(where);
        }
        b->set(b->size(), true);
        link_after(where, b);
    }
    return true;
}

// ---- inspection ----------------------------------------------------------

std::size_t FreeListAllocator::largest_free_block() const {
    std::size_t largest = 0;
    for (Block* b = head_; b; b = b->next) largest = std::max(largest, b->size());
    return largest;
}

std::vector<BlockView> FreeListAllocator::blocks() const {
    std::vector<BlockView> out;
    for (Block* b = reinterpret_cast<Block*>(arena_.base()); b; b = physical_next(b))
        out.push_back({offset_of(b), b->size(), b->is_free()});
    return out;
}

std::string FreeListAllocator::check() const {
    std::size_t covered = 0, free_total = 0, prev_size = 0;
    bool prev_free = false;
    Block* expected = head_;  // the list must visit free blocks in heap order
    Block* last_free = nullptr;
    for (Block* b = reinterpret_cast<Block*>(arena_.base()); b; b = physical_next(b)) {
        if (b->size() < kMinBlock || b->size() % kAlign) return "bad block size";
        if (covered + b->size() > arena_.size()) return "block runs past the arena";
        if (b->prev_size != prev_size) return "boundary tag mismatch";
        if (b->is_free()) {
            if (prev_free) return "adjacent free blocks not coalesced";
            if (b != expected) return "free list out of step with heap";
            if (b->prev != last_free) return "broken back link";
            last_free = b;
            expected = b->next;
            free_total += b->size();
        }
        prev_free = b->is_free();
        prev_size = b->size();
        covered += b->size();
    }
    if (expected) return "free list has extra nodes";
    if (covered != arena_.size()) return "blocks do not cover the arena";
    if (free_total != free_bytes_) return "free byte count is wrong";
    return "";
}

}  // namespace memsim
