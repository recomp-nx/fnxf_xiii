// fnxf_xiii (2026-12-31): the game's locks between the two halves of a split frame (rex/ppc/split.h).
//
// To the game the drawing and the update are one thread: a lock of the one never keeps the other out, and may be entered again. As two threads
// they could wait for each other for ever: the update holds the effects' lock and comes to Direct3D, where it waits for the drawing (the
// join); the drawing wants that lock. So:
// - The drawing thread does not sleep in a lock's queue. Where the main thread has the lock and stands in the join, it goes through as the same
//   thread would (the lock stays the main thread's).
// - The same after kSplitLendAfterNs where the main thread stands in another lock's queue: who has that one may be waiting for the drawing. Waking up
//   there, the main thread first lets the drawing out of what was lent.
#pragma once

#include <cstdint>

#if defined(__SWITCH__)
extern "C" {
extern volatile uint32_t g_rex_split_main;         // the main thread's guest object and its handle, 0 before the first split
extern volatile uint32_t g_rex_split_main_handle;
extern const void *volatile g_rex_split_want;      // the lock the drawing thread waits for, else null
// 1: the drawing thread; 2: the main thread while the drawing runs; 0: any other.
int RexSplitRole(void) noexcept;
// The drawing thread, 'waited' ns at a lock the main thread has: whether it may go through (then RexSplitReturned when it leaves).
bool RexSplitMayEnter(uint64_t waited) noexcept;
void RexSplitReturned(void) noexcept;
// The drawing thread: until that lock is given back or the main thread comes to the join; 200 us at most.
void RexSplitWantWait(const void *lock) noexcept;
void RexSplitFreed(void) noexcept;
// The main thread, before it sleeps in a lock's queue and after.
void RexSplitStands(bool stands) noexcept;
}
namespace rex::split {
constexpr uint64_t kSplitLendAfterNs = 3000000;
// After a lock was given back, by any thread.
[[gnu::always_inline]] inline void LockFreed(const void *lock) noexcept {
  if (__builtin_expect(g_rex_split_want == lock, 0))
    RexSplitFreed();
}
}  // namespace rex::split
#endif
