#include "allocator.hpp"
#include "buddy.hpp"
#include "free_list.hpp"
#include <cstring>
#include <new>
#include <stdexcept>

namespace memsim {

static constexpr std::align_val_t kPage{4096};

Arena::Arena(std::size_t bytes)
    : size_(bytes), mem_(static_cast<std::byte*>(::operator new(bytes, kPage))), base_(mem_.get()) {
    std::memset(base_, 0, size_);  // fault every page in now, not while we are timing
}

void Arena::Release::operator()(std::byte* p) const { ::operator delete(p, kPage); }

std::unique_ptr<Allocator> make_allocator(Kind kind, std::size_t arena_bytes) {
    switch (kind) {
        case Kind::FirstFit: return std::make_unique<FreeListAllocator>(arena_bytes, Fit::First);
        case Kind::BestFit: return std::make_unique<FreeListAllocator>(arena_bytes, Fit::Best);
        case Kind::Buddy: return std::make_unique<BuddyAllocator>(arena_bytes);
    }
    throw std::invalid_argument("unknown allocator");
}

const char* kind_name(Kind kind) {
    switch (kind) {
        case Kind::FirstFit: return "first-fit";
        case Kind::BestFit: return "best-fit";
        case Kind::Buddy: return "buddy";
    }
    return "?";
}

}  // namespace memsim
