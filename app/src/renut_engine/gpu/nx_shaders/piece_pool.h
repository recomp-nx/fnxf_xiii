// fnxf_xiii (2026-11-30): the common pool's bookkeeping (thread_alloc.h: the pool). One range reserved at the
// process's first allocation, cut into pieces of 64 MB. A piece is free, or the shared region's (small blocks), or
// the image heap's (one image heap chunk), or the blocks' (buffers of 4 MB and more, shader code, the compilers' slab
// chunks: blocks of 1 MB << order inside a piece, a freed block merging with its buddy while that one is free too).
// Equal pieces at fixed places: whatever the order of takes and gives, a free piece is a whole piece.
//
// Nothing here allocates: it is called from inside malloc (the region growing by a piece, a compiler thread taking a
// slab chunk). Not thread-safe on its own: thread_alloc.cpp holds a lock around every call but Owns / OwnerOf / Free,
// which only read atomics (free() asks them of every pointer).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace renut::nxs {

enum class PieceOwner : uint8_t { Free = 0, Region = 1, Blocks = 2, Images = 3 };

class PiecePool {
 public:
  static constexpr size_t kPieceBytes = size_t(64) << 20;
  static constexpr size_t kUnit = size_t(1) << 20;   // the blocks' unit
  static constexpr uint32_t kUnits = 64;              // units a piece
  static constexpr uint32_t kOrders = 7;              // 1, 2, 4 .. 64 MB
  static constexpr uint32_t kMaxPieces = 48;

  // 'base' aligned to 1 MB, 'pieces' of them from there. Once.
  bool Init(void *base, uint32_t pieces) {
    if (!base || (reinterpret_cast<uintptr_t>(base) & (kUnit - 1)) || !pieces || pieces > kMaxPieces)
      return false;
    pieces_ = pieces;
    free_ = fewest_free_ = pieces;
    for (uint32_t i = 0; i < kMaxPieces; ++i)
      owner_[i].store(uint8_t(PieceOwner::Free), std::memory_order_relaxed);
    base_.store(static_cast<uint8_t *>(base), std::memory_order_release);
    return true;
  }

  bool Ready() const { return base_.load(std::memory_order_acquire) != nullptr; }
  uint32_t Pieces() const { return pieces_; }
  uint32_t FreePieces() const { return free_.load(std::memory_order_relaxed); }

  // The piece 'p' is in, or -1 (no lock: free() asks this of every pointer).
  int IndexOf(const void *p) const {
    const uint8_t *base = base_.load(std::memory_order_acquire);
    const uint8_t *q = static_cast<const uint8_t *>(p);
    if (!base || q < base || q >= base + size_t(pieces_) * kPieceBytes)
      return -1;
    return int(size_t(q - base) / kPieceBytes);
  }
  bool Owns(const void *p) const { return IndexOf(p) >= 0; }
  PieceOwner OwnerOf(const void *p) const {
    const int i = IndexOf(p);
    return i < 0 ? PieceOwner::Free : PieceOwner(owner_[i].load(std::memory_order_acquire));
  }
  void *Address(int index) const { return base_.load(std::memory_order_relaxed) + size_t(index) * kPieceBytes; }

  // The lowest free piece for 'who' (Region or Images), or nullptr.
  void *Take(PieceOwner who) {
    const int i = TakeIndex(who);
    return i < 0 ? nullptr : Address(i);
  }
  void Give(void *piece) {
    const int i = IndexOf(piece);
    if (i < 0 || PieceOwner(owner_[i].load(std::memory_order_relaxed)) == PieceOwner::Free)
      return;
    owner_[i].store(uint8_t(PieceOwner::Free), std::memory_order_release);
    free_.fetch_add(1, std::memory_order_relaxed);
  }

  // A block of 'bytes' (up to a piece; rounded up to 1 MB << order), or nullptr. From the blocks' piece whose smallest
  // free block that fits is the smallest of all (two 32 MB blocks pair up in one piece; a whole free piece is split
  // last), else from a piece taken for it.
  void *BlockAlloc(size_t bytes) {
    if (!bytes || bytes > kPieceBytes || !Ready())
      return nullptr;
    const uint32_t want = OrderOf((bytes + kUnit - 1) / kUnit);
    int best = -1;
    uint32_t best_order = kOrders;
    for (uint32_t i = 0; i < pieces_; ++i) {
      if (PieceOwner(owner_[i].load(std::memory_order_relaxed)) != PieceOwner::Blocks)
        continue;
      for (uint32_t o = want; o < best_order; ++o)
        if (roots_[i].free_mask[o]) {
          best = int(i);
          best_order = o;
          break;
        }
    }
    if (best < 0) {
      best = TakeIndex(PieceOwner::Blocks);
      if (best < 0)
        return nullptr;
      Root &r = roots_[best];
      for (uint32_t o = 0; o < kOrders; ++o)
        r.free_mask[o] = 0;
      r.free_mask[kOrders - 1] = 1;  // one free block: the whole piece
      for (uint32_t u = 0; u < kUnits; ++u)
        r.order_at[u] = kNone;
      r.used_units = 0;
      best_order = kOrders - 1;
    }
    Root &r = roots_[best];
    uint32_t o = best_order;
    const uint32_t at = uint32_t(__builtin_ctzll(r.free_mask[o]));
    r.free_mask[o] &= ~(uint64_t(1) << at);
    while (o > want) {  // split: the upper half stays free
      --o;
      r.free_mask[o] |= uint64_t(1) << (at + (1u << o));
    }
    r.order_at[at] = uint8_t(want);
    r.used_units += 1u << want;
    block_units_ += 1u << want;
    if (block_units_ > block_peak_units_)
      block_peak_units_ = block_units_;
    return static_cast<uint8_t *>(Address(best)) + size_t(at) * kUnit;
  }

  // The size of the block starting at 'p' (0 if none does).
  size_t BlockBytes(const void *p) const {
    const int i = IndexOf(p);
    if (i < 0 || PieceOwner(owner_[i].load(std::memory_order_relaxed)) != PieceOwner::Blocks)
      return 0;
    const size_t off = size_t(static_cast<const uint8_t *>(p) - static_cast<const uint8_t *>(Address(i)));
    if (off & (kUnit - 1))
      return 0;
    const uint8_t o = roots_[i].order_at[off / kUnit];
    return o == kNone ? 0 : (kUnit << o);
  }

  // False if no block starts at 'p'.
  bool BlockFree(void *p) {
    const int i = IndexOf(p);
    if (i < 0 || PieceOwner(owner_[i].load(std::memory_order_relaxed)) != PieceOwner::Blocks)
      return false;
    const size_t off = size_t(static_cast<uint8_t *>(p) - static_cast<uint8_t *>(Address(i)));
    Root &r = roots_[i];
    if ((off & (kUnit - 1)) || r.order_at[off / kUnit] == kNone)
      return false;
    uint32_t at = uint32_t(off / kUnit);
    uint32_t o = r.order_at[at];
    r.order_at[at] = kNone;
    r.used_units -= 1u << o;
    block_units_ -= 1u << o;
    while (o + 1 < kOrders) {
      const uint32_t buddy = at ^ (1u << o);
      if (!(r.free_mask[o] & (uint64_t(1) << buddy)))
        break;
      r.free_mask[o] &= ~(uint64_t(1) << buddy);
      at = at < buddy ? at : buddy;
      ++o;
    }
    r.free_mask[o] |= uint64_t(1) << at;
    if (r.used_units == 0)  // the piece back to the pool
      Give(Address(i));
    return true;
  }

  struct Stats {
    uint32_t pieces, free, fewest_free, region, blocks, images;
    uint64_t block_bytes, block_peak_bytes, takes;
  };
  Stats GetStats() const {
    Stats s{};
    s.pieces = pieces_;
    s.free = free_.load(std::memory_order_relaxed);
    s.fewest_free = fewest_free_;
    for (uint32_t i = 0; i < pieces_; ++i) {
      switch (PieceOwner(owner_[i].load(std::memory_order_relaxed))) {
        case PieceOwner::Region: ++s.region; break;
        case PieceOwner::Blocks: ++s.blocks; break;
        case PieceOwner::Images: ++s.images; break;
        default: break;
      }
    }
    s.block_bytes = uint64_t(block_units_) * kUnit;
    s.block_peak_bytes = uint64_t(block_peak_units_) * kUnit;
    s.takes = takes_;
    return s;
  }

 private:
  static constexpr uint8_t kNone = 0xFF;
  struct Root {                     // a blocks' piece
    uint64_t free_mask[kOrders];    // order o: bit u set = a free block of 1 MB << o starts at unit u
    uint8_t order_at[kUnits];       // a block in use starts at this unit: its order; kNone otherwise
    uint32_t used_units;
  };

  static uint32_t OrderOf(size_t units) {
    uint32_t o = 0;
    while ((size_t(1) << o) < units)
      ++o;
    return o;
  }

  int TakeIndex(PieceOwner who) {
    for (uint32_t i = 0; i < pieces_; ++i) {
      if (PieceOwner(owner_[i].load(std::memory_order_relaxed)) != PieceOwner::Free)
        continue;
      owner_[i].store(uint8_t(who), std::memory_order_release);
      const uint32_t left = free_.fetch_sub(1, std::memory_order_relaxed) - 1;
      if (left < fewest_free_)
        fewest_free_ = left;
      ++takes_;
      return int(i);
    }
    return -1;
  }

  std::atomic<uint8_t *> base_{nullptr};
  uint32_t pieces_ = 0;
  std::atomic<uint32_t> free_{0};
  uint32_t fewest_free_ = 0;
  std::atomic<uint8_t> owner_[kMaxPieces] = {};
  Root roots_[kMaxPieces] = {};
  uint32_t block_units_ = 0, block_peak_units_ = 0;
  uint64_t takes_ = 0;
};

}  // namespace renut::nxs
