// fnxf_xiii (2026-11-29): the shared region's allocator (thread_alloc.cpp: the small blocks and the prebuild workers'
// malloc / free / realloc / memalign). A two-level segregated fit over one region reserved at start-up: every block
// has a 16-byte header (its size with two flags: free, the physically previous block free; the previous block's
// size), free blocks are on lists by size (32 first-level ranges of powers of two, each split in 32), and a freed
// block merges with free neighbours at once, so what the region holds stays in large pieces whatever the order of
// the frees. O(1) per call. Not thread-safe on its own: thread_alloc.cpp holds a lock around each call.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace renut::nxs {

class PipelinePoolHeap {
 public:
  // 'base' 16-byte aligned, 'bytes' a multiple of 16 and at least 64.
  bool Init(void *base, size_t bytes) {
    if (!base || (reinterpret_cast<uintptr_t>(base) & 15) || bytes < 64)
      return false;
    base_ = static_cast<uint8_t *>(base);
    bytes_ = bytes & ~size_t(15);
    fl_map_ = 0;
    std::memset(sl_map_, 0, sizeof(sl_map_));
    std::memset(heads_, 0, sizeof(heads_));
    // One free block over the region less the end mark (a used header of size 0).
    Block *first = At(0);
    const size_t size = bytes_ - kHeader;
    first->size_flags = size | kFree;
    first->prev_size = 0;
    Block *end = At(size);
    end->size_flags = 0 | kPrevFree;
    end->prev_size = size;
    Insert(first);
    used_ = peak_ = 0;
    return true;
  }

  bool Owns(const void *p) const {
    return base_ && static_cast<const uint8_t *>(p) >= base_ && static_cast<const uint8_t *>(p) < base_ + bytes_;
  }

  void *Alloc(size_t n) {
    const size_t size = BlockSize(n);
    if (!size)
      return nullptr;
    Block *b = FindFree(size);
    if (!b)
      return nullptr;
    Remove(b);
    Take(b, size);
    return Payload(b);
  }

  // 'align' a power of two.
  void *AlignedAlloc(size_t align, size_t n) {
    if (align <= 16)
      return Alloc(n);
    const size_t size = BlockSize(n);
    if (!size || align > (size_t(1) << 30))
      return nullptr;
    // Room for the payload moved up to 'align', with a leading gap of either 0 or a whole free block.
    Block *b = FindFree(size + align + kMinBlock);
    if (!b)
      return nullptr;
    Remove(b);
    uintptr_t payload = reinterpret_cast<uintptr_t>(Payload(b));
    uintptr_t want = (payload + align - 1) & ~(uintptr_t(align) - 1);
    if (want != payload && want - payload < kMinBlock)
      want += align;
    if (want != payload) {
      // The gap before becomes a free block of its own.
      const size_t gap = want - payload;
      const size_t total = SizeOf(b);
      Block *lead = b;
      Block *rest = reinterpret_cast<Block *>(reinterpret_cast<uint8_t *>(b) + gap);
      lead->size_flags = gap | kFree | (lead->size_flags & kPrevFree);
      rest->prev_size = gap;
      rest->size_flags = (total - gap) | kFree | kPrevFree;
      Next(rest)->prev_size = total - gap;
      Insert(lead);
      b = rest;
    }
    Take(b, size);
    return Payload(b);
  }

  void Free(void *p) {
    if (!p)
      return;
    Block *b = HeaderOf(p);
    used_ -= SizeOf(b);
    b->size_flags |= kFree;
    if (b->size_flags & kPrevFree) {  // merge with the block before
      Block *prev = reinterpret_cast<Block *>(reinterpret_cast<uint8_t *>(b) - b->prev_size);
      Remove(prev);
      prev->size_flags = (SizeOf(prev) + SizeOf(b)) | kFree | (prev->size_flags & kPrevFree);
      b = prev;
    }
    Block *next = Next(b);
    if (next->size_flags & kFree) {  // and the one after
      Remove(next);
      b->size_flags = (SizeOf(b) + SizeOf(next)) | kFree | (b->size_flags & kPrevFree);
      next = Next(b);
    }
    next->prev_size = SizeOf(b);
    next->size_flags |= kPrevFree;
    Insert(b);
  }

  size_t UsableSize(const void *p) const { return SizeOf(HeaderOf(p)) - kHeader; }

  size_t Bytes() const { return bytes_; }
  size_t Used() const { return used_; }
  size_t Peak() const { return peak_; }
  // The largest free block's payload (for the memory report), by walking the lists' heads of the top range.
  size_t LargestFree() const {
    if (!fl_map_)
      return 0;
    const int fl = 31 - __builtin_clz(fl_map_);
    const int sl = 31 - __builtin_clz(sl_map_[fl]);
    size_t best = 0;
    for (const Block *b = heads_[fl][sl]; b; b = b->next_free)
      best = SizeOf(b) > best ? SizeOf(b) : best;
    return best > kHeader ? best - kHeader : 0;
  }

 private:
  struct Block {
    size_t size_flags;   // the whole block's bytes (a multiple of 16) | kFree | kPrevFree
    size_t prev_size;    // the physically previous block's bytes (0 for the first)
    Block *next_free;    // free blocks only: in the payload
    Block *prev_free;
  };
  static constexpr size_t kFree = 1, kPrevFree = 2, kFlags = 15;
  static constexpr size_t kHeader = 16;
  static constexpr size_t kMinBlock = sizeof(Block);  // 32
  static constexpr int kSlLog2 = 5, kSl = 1 << kSlLog2;
  static constexpr int kSmallShift = kSlLog2 + 4;     // sizes under 512 bytes: first-level range 0, 16-byte steps
  static constexpr size_t kSmall = size_t(1) << kSmallShift;
  static constexpr int kFl = 64 - kSmallShift + 1;

  static size_t SizeOf(const Block *b) { return b->size_flags & ~kFlags; }
  Block *At(size_t offset) const { return reinterpret_cast<Block *>(base_ + offset); }
  static void *Payload(Block *b) { return reinterpret_cast<uint8_t *>(b) + kHeader; }
  static Block *HeaderOf(const void *p) {
    return reinterpret_cast<Block *>(const_cast<uint8_t *>(static_cast<const uint8_t *>(p)) - kHeader);
  }
  static Block *Next(Block *b) { return reinterpret_cast<Block *>(reinterpret_cast<uint8_t *>(b) + SizeOf(b)); }

  static size_t BlockSize(size_t n) {
    if (n > (size_t(1) << 40))
      return 0;
    size_t size = (n + kHeader + 15) & ~size_t(15);
    return size < kMinBlock ? kMinBlock : size;
  }

  static void Mapping(size_t size, int &fl, int &sl) {
    if (size < kSmall) {
      fl = 0;
      sl = int(size >> 4);
    } else {
      const int top = 63 - __builtin_clzll(size);
      sl = int((size >> (top - kSlLog2)) ^ size_t(kSl));
      fl = top - (kSmallShift - 1);
    }
  }

  Block *FindFree(size_t size) {
    // Rounded up to the next list's start, so any block on the list found is large enough.
    size_t rounded = size;
    if (size >= kSmall) {
      const int top = 63 - __builtin_clzll(size);
      rounded += (size_t(1) << (top - kSlLog2)) - 1;
    }
    int fl, sl;
    Mapping(rounded, fl, sl);
    if (fl >= kFl)
      return nullptr;
    uint32_t sl_bits = sl_map_[fl] & (~uint32_t(0) << sl);
    if (!sl_bits) {
      const uint64_t fl_bits = fl + 1 < 64 ? fl_map_ & (~uint64_t(0) << (fl + 1)) : 0;
      if (!fl_bits)
        return nullptr;
      fl = __builtin_ctzll(fl_bits);
      sl_bits = sl_map_[fl];
    }
    sl = __builtin_ctz(sl_bits);
    return heads_[fl][sl];
  }

  void Insert(Block *b) {
    int fl, sl;
    Mapping(SizeOf(b), fl, sl);
    b->prev_free = nullptr;
    b->next_free = heads_[fl][sl];
    if (b->next_free)
      b->next_free->prev_free = b;
    heads_[fl][sl] = b;
    fl_map_ |= uint64_t(1) << fl;
    sl_map_[fl] |= uint32_t(1) << sl;
  }

  void Remove(Block *b) {
    int fl, sl;
    Mapping(SizeOf(b), fl, sl);
    if (b->prev_free)
      b->prev_free->next_free = b->next_free;
    else
      heads_[fl][sl] = b->next_free;
    if (b->next_free)
      b->next_free->prev_free = b->prev_free;
    if (!heads_[fl][sl]) {
      sl_map_[fl] &= ~(uint32_t(1) << sl);
      if (!sl_map_[fl])
        fl_map_ &= ~(uint64_t(1) << fl);
    }
  }

  // 'b' (free, off the lists) becomes used with 'size' bytes; what is left over beyond a minimum block goes back.
  void Take(Block *b, size_t size) {
    const size_t total = SizeOf(b);
    const size_t prev_free = b->size_flags & kPrevFree;
    if (total - size >= kMinBlock) {
      Block *rest = reinterpret_cast<Block *>(reinterpret_cast<uint8_t *>(b) + size);
      rest->size_flags = (total - size) | kFree;  // its previous one (b) is used
      rest->prev_size = size;
      Next(rest)->prev_size = total - size;
      Next(rest)->size_flags |= kPrevFree;
      b->size_flags = size | prev_free;
      Insert(rest);
    } else {
      b->size_flags = total | prev_free;
      Next(b)->size_flags &= ~kPrevFree;
    }
    used_ += SizeOf(b);
    if (used_ > peak_)
      peak_ = used_;
  }

  uint8_t *base_ = nullptr;
  size_t bytes_ = 0;
  uint64_t fl_map_ = 0;
  uint32_t sl_map_[kFl] = {};
  Block *heads_[kFl][kSl] = {};
  size_t used_ = 0, peak_ = 0;
};

}  // namespace renut::nxs
