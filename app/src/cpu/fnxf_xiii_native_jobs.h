// fnxf_xiii (2027-01-01, from FNXF XIII-2): the job manager's take, sub_82794B68, as native code.
//
// The manager runs a frame's jobs stage by stage: each of the four threads takes the jobs of its own list, then those of the shared one, one by one, each
// under one lock (a word all four spin on). In Luxerion that is some 2,200 jobs a frame, most of them shorter than a microsecond: the main thread stood
// 6 to 10 ms of a frame in the takes, the three workers 17 to 28 ms together. Here
//   - an empty list is seen without the lock. Lists are only filled between the stages (sub_82794C28), before the workers are woken;
//   - a thread takes several jobs of the shared list at once, about kBatchTicks of them by what the stage's jobs took lately, and hands them out to
//     itself without the lock. Long jobs (more than half of that) are still taken one at a time, so that no thread sits on work others could do.
// The jobs taken go from the shared list to the stage's list for the next frame, as the game puts them there (there last taken first, here a batch in its order).
// No job may take another out of the lists while a stage with several threads runs: the game's code would do that without the lock.
#pragma once

#include <atomic>
#include <cstdint>

namespace fnxf_xiii::native_jobs {

constexpr uint32_t kMost = 8;                // jobs taken at once
constexpr uint32_t kBatchTicks = 77;         // 4 us (19.2 MHz)
constexpr uint32_t kStages = 1024;
inline std::atomic<uint32_t> g_cost[kStages];  // sixteenths of a tick a job of the stage took, lately

struct Taken {
  uint32_t jobs[kMost];
  uint32_t next = 0, count = 0;  // handed out, taken
  uint32_t stage = 0;
  uint64_t at = 0;  // when; 0: nothing to measure
};
inline thread_local Taken t_taken;

inline uint64_t Now() {
#if defined(__aarch64__)
  uint64_t v;
  __asm__ volatile("mrs %0, cntpct_el0" : "=r"(v));
  return v;
#else
  return 0;
#endif
}
inline void Pause(uint32_t &turns) {
#if defined(__SWITCH__)
  if (++turns >= 64) {  // the one that has it may have been put off its core
    turns = 0;
    svcSleepThread(YieldType_WithoutCoreMigration);
    return;
  }
#endif
#if defined(__aarch64__)
  __asm__ volatile("yield");
#endif
}

// r3 the queue (+ 4 the lock, + 12 the stages' lists, 40 bytes each, + 16 the lists taken from), r4 the stage, r5 whose list (-1: the shared one).
// A list: a head of two words, + 4 the first job; the same two words begin a job.
inline uint32_t Take(uint8_t *base, uint32_t queue, uint32_t stage, int32_t whose) {
  Taken &t = t_taken;
  if (whose < 0 && t.next < t.count) {
    return t.jobs[t.next++];
  }
  const auto word = [base](uint32_t ea) { return __builtin_bswap32(__atomic_load_n(reinterpret_cast<const uint32_t *>(base + ea), __ATOMIC_RELAXED)); };
  std::atomic<uint32_t> &cost = g_cost[stage < kStages ? stage : kStages - 1];
  if (t.at) {  // the last batch is done
    if (whose < 0 && t.stage == stage) {
      const uint32_t one = uint32_t((Now() - t.at) * 16 / t.count), was = cost.load(std::memory_order_relaxed);
      cost.store(was ? (was * 3 + one) / 4 + 1 : one + 1, std::memory_order_relaxed);
    }
    t.at = 0;
  }
  const uint32_t from = word(queue + 16) + uint32_t(whose + 1) * 8;
  if (word(from + 4) == from)
    return 0;
  auto *const lock = reinterpret_cast<uint32_t *>(base + queue + 4);
  const uint32_t one = __builtin_bswap32(1u);
  for (uint32_t turns = 0;;) {
    if (__atomic_load_n(lock, __ATOMIC_RELAXED) == 0 && __atomic_exchange_n(lock, one, __ATOMIC_ACQUIRE) == 0)
      break;
    Pause(turns);
    if (word(from + 4) == from)
      return 0;
  }
  uint32_t most = 1;
  if (whose < 0) {
    const uint32_t c = cost.load(std::memory_order_relaxed);
    most = !c ? 1 : c * kMost <= kBatchTicks * 16 ? kMost : kBatchTicks * 16 / c;
    most = most ? most : 1;
  }
  const uint32_t first = word(from + 4);
  uint32_t n = 0, last = from, job = first;
  while (job != from && n < most) {
    t.jobs[n++] = last = job;
    job = word(job + 4);
  }
  if (n) {
    // out of the list
    REX_STORE_U32_C(from + 4, job);
    REX_STORE_U32_C(job, from);
    // and in front of the stage's
    const uint32_t to = word(queue + 12) + (stage * 5 + uint32_t(whose + 1)) * 8, front = word(to + 4);
    REX_STORE_U32_C(front, last);
    REX_STORE_U32_C(last + 4, front);
    REX_STORE_U32_C(first, to);
    REX_STORE_U32_C(to + 4, first);
  }
  __atomic_store_n(lock, 0u, __ATOMIC_RELEASE);
  if (whose >= 0)
    return n ? first : 0;
  t.count = n;
  t.next = n ? 1 : 0;
  t.stage = stage;
  t.at = n ? Now() : 0;
  return n ? first : 0;
}

}  // namespace fnxf_xiii::native_jobs
