#include <chrono>
#include <rex/once.h>  // fnxf_xiii (2026-12-28, from mf2_nx)
#if defined(__SWITCH__)
#include <switch.h>
#endif
/**
 * @file    gpu/backend/render_thread.cpp
 */
#include "renut_engine/gpu/render/draw.h"  // fnxf_xiii (2026-11-05): rtw ([rtwork])
#include "renut_engine/gpu/backend/render_thread.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>
#include <fmt/format.h>
#include <string>
#include <rex/frame_latency.h>
#include <vector>

#include "renut_engine/perf/frame_stats.h"
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/fnxf_xiii_renut_tuning.h"
#include "fnxf_xiii_once.h"  // fnxf_xiii (2026-12-16)
#if defined(__SWITCH__)
#include "profiler/switch_cpu_profiler.h"  // fnxf_xiii (2026-10-24): MarkSlowFrameCompanion
#endif

#include <rex/cvar.h>
REXCVAR_DECLARE(bool, log_diagnostics);  // fnxf_xiii (2026-10-25): sdk/src/system/xobject.cpp

// fnxf_xiii (2026-10-20, from sa2-nx): see g_done_waiters and Run.
REXCVAR_DEFINE_BOOL(fnxf_xiii_renut_done_notify_waiters, true, "Game/Enhancements",
                    "Renut's render thread signals its work done (frames, fences, drains) only when a thread waits for "
                    "it: a signal is a kernel call on the Switch even with nobody waiting, and it made one after every "
                    "batch of work. Off: after every batch, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(fnxf_xiii_renut_prefetch_next, true, "Game/Enhancements",
                    "Renut's render thread asks for the next draw's capture (written on the game thread's core) to be "
                    "brought into its cache while it does the draw before it")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// fnxf_xiii (2026-12-19, from mf2_nx, renut_nx_ultimate_base's port 783, pgr3-nx's pgr3_ring_prefetch_l2): the next item's lines asked
// for into the L2 (PRFM PLDL2KEEP), not the L1: a burst of L1 prefetches fills the A57's few L1 fill buffers, so the
// item at hand waits behind them (pgr3-nx's console: render thread -1.1 %).
REXCVAR_DEFINE_BOOL(fnxf_xiii_renut_prefetch_l2, false, "Game/Enhancements",
                    "With fnxf_xiii_renut_prefetch_next: the next queued item's lines are asked for into the L2 cache, not the "
                    "L1 (a hint only: the same data)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(fnxf_xiii_renut_wake_batch, 16, "Game/Enhancements",
                     "Renut's render thread, when it has caught up and sleeps, is woken by the game's draws only once "
                     "this many are queued (each wake is a kernel call on both threads; the fourth console run woke it "
                     "for almost every draw). Every other item (frames, fences, resources), every wait for it and a "
                     "2 ms timer still wake it at once. 1 or less: every draw wakes it, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// fnxf_xiii (2026-12-12): see g_sleep_mutex.
REXCVAR_DEFINE_BOOL(fnxf_xiii_renut_wake_apart, true, "Game/Enhancements",
                    "Renut's render thread sleeps on a lock of its own instead of the work queue's. On the Switch a "
                    "wake gives the sleeper its lock at once, before it runs: the queue's lock then belonged to a "
                    "thread that was not running yet, and the game thread's next draw waited in the kernel until it "
                    "was (0.9 % of the main thread's samples at the Ark, where the render thread sleeps between "
                    "batches of draws). The same work in the same order. Off: on the queue's lock, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// fnxf_xiii (2026-12-19, from mf2_nx, the user: "port 650 and see if this gives any improvement"; runs of 16, not 12): the renut nx
// ultimate base's port 105 (dishonored-nx's lock-free queue, from sa2-nx) that its port 650 (pgr4-nx's draw runs)
// stands on, with port 782's fixes (pgr3-nx's, and the base's audit). See the ring's comment below.
REXCVAR_DEFINE_BOOL(fnxf_xiii_renut_lockfree_queue, true, "Game/Enhancements",
                    "Renut's render thread takes its work from a lock-free ring (a compare-and-swap a push) instead of "
                    "a vector under the queue's mutex, which every draw of the game took and the render thread took "
                    "back. The same items in the same order, the same wakes. Off: the mutex and the vector")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(fnxf_xiii_renut_ring_draw_runs, true, "Game/Enhancements",
                    "With fnxf_xiii_renut_lockfree_queue: the drawing thread's draws go to the ring in runs of up to 16 a "
                    "slot, run as one item by the render thread (a run's place is its first draw's: the same order)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(fnxf_xiii_renut_batch_clock, true, "Game/Enhancements",
                    "Renut's render thread reads the clock once per batch of work instead of once per item (about "
                    "1,800 items a frame in City Escape); its busy time per frame is the same sum")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif


namespace renut::gpu {
void SettleExportsForFence();  // fnxf_xiii (2026-11-16): render/draw.cpp (fnxf_xiii_fence_waits_exports)
bool StepDeferredMemExportsIdle();  // fnxf_xiii (2026-10-28): render/draw.cpp
}

namespace renut::gpu::render_thread {

std::atomic<bool> g_idle_work{false};  // fnxf_xiii (2026-10-28): RequestIdleWork

namespace {

using Clock = std::chrono::steady_clock;

struct Item {
  std::function<void()> work;
  bool locked = true;  // run with State().mutex held
  const void *prefetch[2] = {};  // fnxf_xiii (2026-10-20, from sa2-nx, fnxf_xiii_renut_prefetch_next): fetched while the item before runs
  // fnxf_xiii (2026-12-19, from mf2_nx, the base's ssasr-nx batch 4 #1, with its port 650): a plain item instead of 'work': a function
  // and its argument (the game's draws: QueuePrefetchedPlain, and the draw runs).
  void (*plain)(void *) = nullptr;
  void *arg = nullptr;
};

// fnxf_xiii (2026-10-20, from sa2-nx, fnxf_xiii_renut_prefetch_next): the next item's data into the cache (its first lines).
// fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_prefetch_l2): into the L2 instead (locality 2: PRFM PLDL2KEEP).
template <int kLocality>
inline void PrefetchItemTo(const Item &item) {
  if (const auto *a = static_cast<const char *>(item.prefetch[0])) {
    __builtin_prefetch(a, 0, kLocality);
    __builtin_prefetch(a + 64, 0, kLocality);
  }
  if (const auto *b = static_cast<const char *>(item.prefetch[1])) {
    __builtin_prefetch(b, 0, kLocality);
    __builtin_prefetch(b + 64, 0, kLocality);
    __builtin_prefetch(b + 128, 0, kLocality);
    __builtin_prefetch(b + 192, 0, kLocality);
  }
}
inline void PrefetchItem(const Item &item) {
  static std::atomic<int8_t> l2_on{-1};  // fnxf_xiii (2026-12-19, from mf2_nx): fnxf_xiii_once.h
  const bool l2 = fnxf_xiii::OnceFlag(l2_on, [] { return REXCVAR_GET(fnxf_xiii_renut_prefetch_l2); });
  if (l2)
    PrefetchItemTo<2>(item);
  else
    PrefetchItemTo<3>(item);
}

std::mutex g_mutex;
std::condition_variable g_work_cv;  // work queued, or stopping
// fnxf_xiii (fnxf_xiii_renut_queue_notify_idle): the render thread is in g_work_cv.wait (under g_mutex). A push notifies only
// then: on the Switch every notify is a kernel call, about 1,500 a frame from the game threads, most of them while the
// render thread is busy and not waiting. The render thread reads the queue under g_mutex before it sleeps, so a push
// it has not seen is never missed.
bool g_render_waiting = false;
// fnxf_xiii (2026-12-12, fnxf_xiii_renut_wake_apart): the render thread's sleep, on a lock of its own. Horizon's condition
// variable gives a woken thread its mutex when it is signalled (or queues it on the mutex's owner), not when it next
// runs: with the sleep on g_mutex, the push after the one that woke the render thread found g_mutex owned by a thread
// still waiting for its core, and the game thread slept in the kernel until that thread had run and let go (the
// main thread's samples in mutexLock under Push at the Ark: 0.9 % of its running time, about 40 wakes a frame). Now
// the render thread sets g_render_waiting under g_mutex, lets go of it, and sleeps on g_sleep_mutex until
// g_wake_pending; whoever wakes it clears g_render_waiting first (under g_mutex), so one thread wakes it once and the
// pushes behind find g_mutex free. No wake is lost: a push the render thread did not see comes after it set
// g_render_waiting (both under g_mutex) and so either wakes it or is behind a push that does, and g_wake_pending is
// read under g_sleep_mutex before the sleep. Lock order: g_mutex, then g_sleep_mutex (the render thread never holds
// both).
std::mutex g_sleep_mutex;
std::condition_variable g_sleep_cv;
bool g_wake_pending = false;  // under g_sleep_mutex
bool WakeApartOn() {
  static std::atomic<int8_t> on{-1};  // fnxf_xiii (2026-12-19, from mf2_nx): fnxf_xiii_once.h
  return fnxf_xiii::OnceFlag(on, [] { return REXCVAR_GET(fnxf_xiii_renut_wake_apart); });
}
// Ends the render thread's sleep (fnxf_xiii_renut_wake_apart). With or without g_mutex; never with g_sleep_mutex.
#if defined(__SWITCH__)
// fnxf_xiii (2026-12-30, from tw2de): without a lock. The sleeper held g_sleep_mutex each time it went to sleep or came back, and the drawing thread
// waited for it there (1.3 ms a frame in LR). g_wake_word: 1 once woken; who finds it 1 has nothing to do.
std::atomic<uint32_t> g_wake_word{0};
void WakeRenderApart() {
  if (g_wake_word.exchange(1, std::memory_order_seq_cst) == 0)
    svcSignalToAddress(&g_wake_word, SignalType_Signal, 0, 1);
}
// Until woken, or 2 ms at the most with `slices`. What it sleeps for is looked at again after it (the word is cleared first).
void SleepRenderApart(bool slices) {
  svcWaitForAddress(&g_wake_word, ArbitrationType_WaitIfEqual, 0, slices ? 2'000'000 : -1);
  g_wake_word.exchange(0, std::memory_order_seq_cst);
}
#else
void WakeRenderApart() {
  {
    std::lock_guard sleep(g_sleep_mutex);
    g_wake_pending = true;
  }
  g_sleep_cv.notify_one();
}
void SleepRenderApart(bool slices) {
  std::unique_lock sleep(g_sleep_mutex);
  if (slices)
    g_sleep_cv.wait_for(sleep, std::chrono::milliseconds(2), [] { return g_wake_pending; });
  else
    g_sleep_cv.wait(sleep, [] { return g_wake_pending; });
  g_wake_pending = false;
}
#endif
std::condition_variable g_done_cv;  // work done: frames, fences, drains; or stopped
// fnxf_xiii (2026-10-20, from sa2-nx, fnxf_xiii_renut_done_notify_waiters): threads in g_done_cv's waits (under g_mutex). A done signal goes
// only when there is one: a waiter checks its condition under g_mutex before it counts itself and sleeps, and the
// state it waits for changes under g_mutex too, so no signal it needs is skipped.
int g_done_waiters = 0;
bool DoneNotifyAll() {
  static std::atomic<int8_t> on{-1};  // fnxf_xiii (2026-12-16): fnxf_xiii_once.h
  return !fnxf_xiii::OnceFlag(on, [] { return REXCVAR_GET(fnxf_xiii_renut_done_notify_waiters); });
}
// fnxf_xiii (2026-10-20, from sa2-nx, fnxf_xiii_renut_wake_batch): the draws queued before a sleeping render thread is woken (1: each).
size_t WakeBatch() {
  // fnxf_xiii (2026-12-19, from mf2_nx): 0 until the first call (fnxf_xiii_once.h: no guard's load-acquire at every draw's push)
  static std::atomic<int32_t> n{0};
  int32_t v = n.load(std::memory_order_relaxed);
  if (v == 0) [[unlikely]] {
    v = std::max(1, int(REXCVAR_GET(fnxf_xiii_renut_wake_batch)));
    n.store(v, std::memory_order_relaxed);
  }
  return size_t(v);
}
std::vector<Item> g_queue;

// ---------------------------------------------------------------------------
// fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue: the renut nx ultimate base's port 105, dishonored-nx's of sa2-nx's of
// 2026-10-28): the queue as a bounded ring of kRingSlots items (D. Vyukov's bounded MPMC queue, with the render thread its
// one consumer). A push claims the next position with a compare-and-swap, moves its item into the slot and publishes it
// by the slot's sequence (release); the render thread takes the positions in order (acquire), runs each item in its
// slot and gives the slot back for the push kRingSlots positions later. The order is the order of the claims, as it was
// the order of the lock. A full ring makes a pusher wait for the render thread; the render thread runs its own item at
// once instead (logged: never expected). Latched by Start before the thread is made and before g_started's release.
// The render thread's sleep: it says it is going to sleep (g_waiting, sequentially consistent), looks once more, and
// sleeps (fnxf_xiii_renut_wake_apart: on g_sleep_mutex until g_wake_pending; else in g_work_cv under g_mutex); a push that
// publishes and then reads g_waiting true wakes it (its publish and that load, the sleeper's store and its last look:
// at least one side sees the other). With a wake batch the sleep is in 2 ms slices, as before.
// ---------------------------------------------------------------------------
bool g_lockfree = false;  // latched by Start
constexpr uint64_t kRingSlots = uint64_t(1) << 14;  // 16,384: more than seven frames of this game's ~2,200 draws
constexpr uint64_t kRingAhead = 8;
struct alignas(64) RingSlot {
  std::atomic<uint64_t> seq{0};
  Item item;
};
RingSlot *g_ring = nullptr;  // made by Start, before the thread runs
alignas(64) std::atomic<uint64_t> g_enqueue{0};  // the next position a push claims (the items queued)
alignas(64) std::atomic<uint64_t> g_dequeue{0};  // the next position the render thread takes (its own)
alignas(64) std::atomic<bool> g_waiting{false};  // the render thread is going to sleep, or asleep
std::atomic<bool> g_accepting{false};            // started and not stopping: pushes go to the ring
std::atomic<bool> g_stop_flag{false};            // g_stopping for the sleeper (which holds no g_mutex)
inline bool RingReady(uint64_t pos) {
  return g_ring[pos & (kRingSlots - 1)].seq.load(std::memory_order_acquire) == pos + 1;
}
inline bool RingReadyHint(uint64_t pos) {  // (the base's A/B 249: for the prefetch only)
  return g_ring[pos & (kRingSlots - 1)].seq.load(std::memory_order_relaxed) == pos + 1;
}
inline bool RingReadySc(uint64_t pos) {  // the sleeper's last look
  return g_ring[pos & (kRingSlots - 1)].seq.load(std::memory_order_seq_cst) == pos + 1;
}
// A push's wake of the sleeping render thread (g_waiting read true).
void WakeRingSleeper() {
  if (WakeApartOn()) {
    WakeRenderApart();
  } else {
    {
      std::lock_guard lock(g_mutex);  // (not between the sleeper's last look under g_mutex and its wait)
    }
    g_work_cv.notify_one();
  }
}

// ---------------------------------------------------------------------------
// fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_ring_draw_runs: the base's port 650, pgr4-nx's of 2026-12-08, with port 782's fixes, and
// 16 draws a run instead of its 12: the user): the drawing thread's draws in runs of up to kRingRunDraws in one ring slot,
// the render thread running them as one item (under one hold of State().mutex). A run's slot is claimed at its first draw
// (its place in the order is that draw's), and the draws go into a run buffer beside the ring (one per slot), each
// counted into the run's state word by a compare-and-swap. A run is closed by one compare-and-swap, and whoever closes it
// publishes its slot: the drawing thread when it is full or before any other push of its own; any other thread before
// it pushes (so that nothing it pushes is overtaken by a later draw of the run); the render thread as soon as it has
// caught up with it (it never waits on an open run); a thread about to wait for the render thread (Drain, a fence wait).
// A draw whose count lost to a close goes into a new run. The same items in the same order. The drawing thread is the
// first to push a draw until another has pushed kRunOwnerTurns draws with none of its among them (port 782).
// ---------------------------------------------------------------------------
constexpr uint32_t kRingRunDraws = 16;
constexpr uint64_t kRunClosed = 1u << 7, kRunCount = 0x7Fu;
struct alignas(64) RingDrawRun {
  std::atomic<uint64_t> state{0};  // (position + 1) << 8 | closed (bit 7) | the draws counted (bits 0-6)
  void (*fn)(void *) = nullptr;
  struct {
    void *arg;
    const void *prefetch1;
  } draw[kRingRunDraws] = {};
};
static_assert(sizeof(RingDrawRun) == 320, "a ring draw run is five lines");
RingDrawRun *g_ring_runs = nullptr;   // one a ring slot (made by Start with the ring), or null: off
std::atomic<uint64_t> g_open_run{0};  // the drawing thread's open run's position + 1, 0: none
std::atomic<uintptr_t> g_ring_run_owner{0};
struct alignas(64) RingRunState {
  uint64_t pos = UINT64_MAX;  // its open run's position, UINT64_MAX: none
  uint32_t count = 0;
  uint32_t limit = UINT32_MAX;  // the draws it may take, where fewer than every run's (RegisterOpenRun)
};
constexpr uintptr_t kRunStates = 64;
RingRunState g_ring_run_states[kRunStates];
constexpr uint32_t kRunOwnerTurns = 2048;
std::atomic<uint32_t> g_ring_run_others{0};  // the draws other threads pushed since the owner's last new run
std::atomic<uint64_t> g_ring_run_turns{0};   // the owner changes so far
// The 10 s line's: runs published, their draws, and who closed them (full, the drawing thread before another push of
// its own, another thread before its push, the render thread having caught up, a thread about to wait).
std::atomic<uint64_t> g_ring_runs_done{0}, g_ring_run_draws{0}, g_ring_run_closes[5];
bool CloseRingRun(uint64_t pos, int who, bool wake);  // below
std::once_flag g_start_once;
std::thread::id g_thread_id;
bool g_running = false;   // the thread takes work
bool g_stopping = false;  // Stop: finish what is queued, then end
uint64_t g_items_queued = 0;
uint64_t g_items_done = 0;
uint64_t g_frames_queued = 0;
uint64_t g_frames_done = 0;
uint64_t g_fences_done = 0;  // fence completions written, plus callbacks reached
uint64_t g_callbacks_reached = 0;
uint64_t g_callbacks_run = 0;
// Fence completions waiting for their callbacks, in order.
struct PendingFence {
  u32 completion_va;
  u32 fence;
  uint64_t after_callback;
};
std::vector<PendingFence> g_pending_fences;

// Requires g_mutex.
void WriteFence(u32 completion_va, u32 fence) {
  if (auto *word = GuestPtr<be_u32>(completion_va))
    *word = fence;
  ++g_fences_done;
}

// Render thread only: time spent running work since the last frame ended, and
// when the running item started; of that time, how much it waited (WaitScope).
Clock::duration g_busy{};
Clock::time_point g_item_start{};
Clock::duration g_waited{};
thread_local bool t_render_thread = false;

uint64_t g_item_serial = 0;  // fnxf_xiii (2026-11-14, fnxf_xiii_repeat_draw_fast): ItemSerial

void ExecuteItem(Item &item);
void Execute(Item &item) {
  ExecuteItem(item);
}
void ExecuteItem(Item &item) {
  ++g_item_serial;
  if (item.locked) {
    // fnxf_xiii (2026-11-05, [rtwork]): the wait for State().mutex (a game thread's hook holding it) timed.
    std::unique_lock lock(State().mutex, std::defer_lock);
    if (rtw::On()) {
      const rtw::Scope wait(rtw::kLockWait);
      lock.lock();
    } else {
      lock.lock();
    }
    if (item.plain)  // fnxf_xiii (2026-12-19, from mf2_nx): a plain item (QueuePrefetchedPlain, a draw run)
      item.plain(item.arg);
    else
      item.work();
  } else {
    if (item.plain)
      item.plain(item.arg);
    else
      item.work();
  }
}

// fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue): Run with the ring (see g_ring). The items are taken in order as long as
// they are published, at most kRingRun before the done bookkeeping (Drain's count, the done waiters).
constexpr size_t kRingRun = 256;
void RunRing() {
  static std::atomic<int8_t> batch_clock_once_{-1};  // fnxf_xiii (2026-12-28, from mf2_nx): rex/once.h, no guard
  const bool batch_clock = rex::OnceFlag(batch_clock_once_, [&] { return bool(REXCVAR_GET(fnxf_xiii_renut_batch_clock)); });
  static std::atomic<int8_t> prefetch_once_{-1};  // fnxf_xiii (2026-12-28, from mf2_nx): rex/once.h, no guard
  const bool prefetch = rex::OnceFlag(prefetch_once_, [&] { return bool(REXCVAR_GET(fnxf_xiii_renut_prefetch_next)); });
  uint64_t pos = g_dequeue.load(std::memory_order_relaxed);
  for (;;) {
    // (fnxf_xiii_renut_ring_draw_runs) caught up with the drawing thread's open run: closed and taken now.
    if (g_ring_runs && !RingReady(pos))
      CloseRingRun(pos, 3, false);
    // fnxf_xiii (2026-10-28, RequestIdleWork): idle work while nothing is queued, a part at a time.
    while (!RingReady(pos) && !g_stop_flag.load(std::memory_order_relaxed) &&
           g_idle_work.load(std::memory_order_relaxed)) {
      const bool more = StepDeferredMemExportsIdle();
      if (!more)
        g_idle_work.store(false, std::memory_order_relaxed);
      if (g_ring_runs)
        CloseRingRun(pos, 3, false);
    }
#if defined(__SWITCH__)
    // fnxf_xiii (2026-12-30, from tw2de): a short look before anything else: the next item is often about to come, a sleep and its wake cost both
    // threads more, and the drawing thread's open run is not cut off at its first draws.
    if (!RingReady(pos) && !g_stop_flag.load(std::memory_order_relaxed)) {
      const uint64_t until = armGetSystemTick() + 288;  // 15 us
      while (!RingReady(pos) && armGetSystemTick() < until)
        __asm__ volatile("isb");
    }
#endif
    if (!RingReady(pos)) {
      g_waiting.store(true, std::memory_order_seq_cst);
      const bool slices = WakeBatch() > 1 || g_ring_runs;
      if (WakeApartOn()) {
        for (;;) {
          if (g_ring_runs)
            CloseRingRun(pos, 3, false);  // a run opened since the last look
          if (RingReadySc(pos) || g_stop_flag.load(std::memory_order_acquire) ||
              g_idle_work.load(std::memory_order_relaxed))
            break;
          SleepRenderApart(slices);
        }
      } else if (!RingReadySc(pos)) {
        std::unique_lock lock(g_mutex);
        g_render_waiting = true;
        while (!RingReady(pos) && !g_stopping && !g_idle_work.load(std::memory_order_relaxed)) {
          if (slices)
            g_work_cv.wait_for(lock, std::chrono::milliseconds(2));
          else
            g_work_cv.wait(lock);
          if (g_ring_runs)
            CloseRingRun(pos, 3, false);
        }
        g_render_waiting = false;
      }
      g_waiting.store(false, std::memory_order_relaxed);
      if (!RingReady(pos)) {
        if (g_stop_flag.load(std::memory_order_acquire))
          break;
        continue;
      }
    }
    const Clock::time_point start = Clock::now();
    if (batch_clock)
      g_item_start = start;
    size_t n = 0;
    Clock::time_point item_start = start;
    do {
      RingSlot &slot = g_ring[pos & (kRingSlots - 1)];
      if (prefetch && RingReadyHint(pos + 1))
        PrefetchItem(g_ring[(pos + 1) & (kRingSlots - 1)].item);
      if (prefetch)
        __builtin_prefetch(&g_ring[(pos + 2) & (kRingSlots - 1)]);  // (the base's A/B 249: the next test finds it here)
      if (!batch_clock)
        g_item_start = item_start;
      Execute(slot.item);
      if (slot.item.plain)
        slot.item.plain = nullptr;
      else
        slot.item.work = nullptr;  // the closure's captures go now, as the batch's cleared vector freed them
      slot.seq.store(pos + kRingSlots, std::memory_order_release);
      ++pos;
      g_dequeue.store(pos, std::memory_order_relaxed);
      ++n;
      if (!batch_clock) {
        const Clock::time_point end = Clock::now();
        g_busy += end - item_start;
        item_start = end;
      }
    } while (n < kRingRun && RingReady(pos));
    if (batch_clock)
      g_busy += Clock::now() - start;
    bool wake;
    {
      std::lock_guard lock(g_mutex);
      g_items_done += n;
      wake = g_done_waiters > 0 || DoneNotifyAll();
    }
    if (wake)
      g_done_cv.notify_all();
  }
  {
    std::lock_guard lock(g_mutex);
    g_running = false;
  }
  g_accepting.store(false, std::memory_order_release);
  g_done_cv.notify_all();
}


void Run() {
  {
    // fnxf_xiii: the thread may be a plain pthread on the Switch (Start), so it records its own id.
    std::lock_guard lock(g_mutex);
    g_thread_id = std::this_thread::get_id();
  }
#if defined(_WIN32)
  SetThreadDescription(GetCurrentThread(), L"renut render");
#endif
  fnxf_xiii::renut_gpu::OnRenderThreadStart();  // fnxf_xiii: its core and priority on the Switch
#if defined(__SWITCH__)
  // fnxf_xiii (2026-10-24): sampled through the game thread's slow frames too (fnxf_xiii_cpu_profiler,
  // fnxf_xiii_slow_frame_profile_ms): what the render thread did while the game waited for its fences.
  os::switch_cpu_profiler::MarkSlowFrameCompanion("render");
#endif
  t_render_thread = true;
  if (g_lockfree) {  // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue)
    RunRing();
    return;
  }
  std::vector<Item> batch;
  for (;;) {
    {
      std::unique_lock lock(g_mutex);
      // fnxf_xiii (2026-10-28): idle work (RequestIdleWork) while nothing is queued, a part at a time, without g_mutex.
      while (g_queue.empty() && !g_stopping && g_idle_work.load(std::memory_order_relaxed)) {
        lock.unlock();
        const bool more = StepDeferredMemExportsIdle();
        if (!more)
          g_idle_work.store(false, std::memory_order_relaxed);
        lock.lock();
      }
      if (WakeApartOn()) {
        // fnxf_xiii (2026-12-12, fnxf_xiii_renut_wake_apart): asleep without g_mutex (see g_sleep_mutex). With a wake batch,
        // draws queued without a wake are taken within 2 ms at the latest, as below.
        while (g_queue.empty() && !g_stopping) {
          g_render_waiting = true;
          lock.unlock();
          SleepRenderApart(WakeBatch() > 1);
          lock.lock();
          g_render_waiting = false;
        }
      } else {
        g_render_waiting = true;
        if (WakeBatch() > 1) {
          // fnxf_xiii (from sa2-nx) (fnxf_xiii_renut_wake_batch): draws queued without a wake are taken within 2 ms at the latest.
          while (g_queue.empty() && !g_stopping)
            g_work_cv.wait_for(lock, std::chrono::milliseconds(2));
        } else {
          g_work_cv.wait(lock, [] { return !g_queue.empty() || g_stopping; });
        }
        g_render_waiting = false;
      }
      if (g_queue.empty())
        break;
      batch.swap(g_queue);
    }
    // fnxf_xiii (2026-10-19, render-thread proposal 19): one clock read per item (the end of one is the start of the
    // next). Its other half, one State().mutex hold across consecutive locked items, hung the emulator run at the
    // first loading screen (a game thread's hook waits on the lock while the render thread's next item waits on it):
    // each item takes the lock on its own, as before.
    Clock::time_point start = Clock::now();
    static std::atomic<int8_t> batch_clock_once_{-1};  // fnxf_xiii (2026-12-28, from mf2_nx): rex/once.h, no guard
    const bool batch_clock = rex::OnceFlag(batch_clock_once_, [&] { return bool(REXCVAR_GET(fnxf_xiii_renut_batch_clock)); });
    if (batch_clock) {
      // fnxf_xiii (2026-10-20, from sa2-nx): the batch's start for every item (QueueFrame's item counts its frame up to itself from
      // there and leaves the rest of the batch to the next frame), one clock read at the end.
      g_item_start = start;
      static std::atomic<int8_t> prefetch_once_{-1};  // fnxf_xiii (2026-12-28, from mf2_nx): rex/once.h, no guard
      const bool prefetch = rex::OnceFlag(prefetch_once_, [&] { return bool(REXCVAR_GET(fnxf_xiii_renut_prefetch_next)); });
      const size_t n = batch.size();
      for (size_t i = 0; i < n; ++i) {
        if (prefetch && i + 1 < n)
          PrefetchItem(batch[i + 1]);
        Execute(batch[i]);
      }
      g_busy += Clock::now() - start;
    } else {
      for (Item &item : batch) {
        g_item_start = start;
        Execute(item);
        const Clock::time_point end = Clock::now();
        g_busy += end - start;
        start = end;
      }
    }
    bool wake;
    {
      std::lock_guard lock(g_mutex);
      g_items_done += batch.size();
      wake = g_done_waiters > 0 || DoneNotifyAll();
    }
    if (wake)
      g_done_cv.notify_all();
    batch.clear();
  }
  {
    std::lock_guard lock(g_mutex);
    g_running = false;
  }
  g_done_cv.notify_all();
}

// fnxf_xiii (2026-12-12): Start's one call has been made. Every Push came through std::call_once, which on this
// toolchain (no thread-local storage behind it) takes a process-wide lock, stores the callable and calls pthread_once
// each time, long after the one call: about 1,300 times a frame from the game threads (Push's samples at the Ark were
// at that lock and at __set_once_functor_lock_ptr). The flag answers first; until it is set a caller goes through
// call_once as before.
std::atomic<bool> g_started{false};

void Start() {
  // fnxf_xiii (2026-12-19, from mf2_nx): acquire, so that the ring and its latch (fnxf_xiii_renut_lockfree_queue) are seen with the flag
  if (g_started.load(std::memory_order_acquire)) [[likely]]
    return;
  std::call_once(g_start_once, [] {
    InstallLateInput();  // fnxf_xiii (2026-10-19, fnxf_xiii_late_input): the delay function (it reads the key per frame)
    std::lock_guard lock(g_mutex);
    g_running = true;
    // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue): latched before the thread is made and before g_started's
    // release; the ring, each slot free for its position.
    g_lockfree = REXCVAR_GET(fnxf_xiii_renut_lockfree_queue);
    if (g_lockfree) {
      g_ring = new RingSlot[kRingSlots];
      for (uint64_t i = 0; i < kRingSlots; ++i)
        g_ring[i].seq.store(i, std::memory_order_relaxed);
      if (REXCVAR_GET(fnxf_xiii_renut_ring_draw_runs))
        g_ring_runs = new RingDrawRun[kRingSlots];
      g_accepting.store(true, std::memory_order_release);
    }
    // Never joined or destroyed: the renderer's objects are left at exit too
    // (Video::BeginShutdown), and a joinable std::thread destroyed at exit
    // would terminate the process.
    // fnxf_xiii: a 1 MB stack on the Switch (the conversions and the driver run deep on this thread), never joined
    // (fnxf_xiii_renut_tuning.h); Run records its id.
    fnxf_xiii::renut_gpu::StartLongLivedThread(Run, 1024 * 1024);
    if (REXCVAR_GET(log_diagnostics)) RGPU_INFO("Render thread started");
  });
  g_started.store(true, std::memory_order_release);
}

// fnxf_xiii (2026-10-20, from sa2-nx, fnxf_xiii_renut_wake_batch): before a thread waits for the render thread, the draws queued without a
// wake are handed over. Requires g_mutex.
void WakeForWaitLocked() {
  if (g_lockfree) {  // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue): the sleeper is woken if an item waits for it
    if (g_waiting.load(std::memory_order_seq_cst) && RingReady(g_dequeue.load(std::memory_order_relaxed))) {
      if (WakeApartOn())
        WakeRenderApart();
      else
        g_work_cv.notify_one();  // (the caller holds g_mutex)
    }
    return;
  }
  if (g_render_waiting && !g_queue.empty()) {
    if (WakeApartOn()) {
      g_render_waiting = false;  // fnxf_xiii (2026-12-12, fnxf_xiii_renut_wake_apart): woken once
      WakeRenderApart();
    } else {
      g_work_cv.notify_one();
    }
  }
}

// ---------------------------------------------------------------------------
// fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue / fnxf_xiii_renut_ring_draw_runs): the ring's pushes (the base's ports 105,
// 650 and 782).
// ---------------------------------------------------------------------------
// A position claimed and its slot (null: the ring is full and this is the render thread, which cannot wait for itself).
RingSlot *ClaimRingSlot(uint64_t &pos) {
  pos = g_enqueue.load(std::memory_order_relaxed);
  RingSlot *slot;
  for (;;) {
    slot = &g_ring[pos & (kRingSlots - 1)];
    const uint64_t seq = slot->seq.load(std::memory_order_acquire);
    const int64_t diff = int64_t(seq - pos);
    if (diff == 0) {
      // (sequentially consistent, against RegisterOpenRun's store: of a claim and a run being opened, one sees the other)
      if (g_enqueue.compare_exchange_weak(pos, pos + 1, std::memory_order_seq_cst, std::memory_order_relaxed))
        break;
    } else if (diff < 0) {
      // Full: the render thread is kRingSlots items behind.
      if (t_render_thread) {
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true))
          RGPU_WARN("Render thread queue full ({} items): the render thread's own item ran at once "
                    "(fnxf_xiii_renut_lockfree_queue)", kRingSlots);
        return nullptr;
      }
      if (g_waiting.load(std::memory_order_seq_cst))
        WakeRingSleeper();
      std::this_thread::yield();
      pos = g_enqueue.load(std::memory_order_relaxed);
    } else {
      pos = g_enqueue.load(std::memory_order_relaxed);
    }
  }
  // The slot kRingAhead positions on, into this core's cache for writing while this one is filled.
  __builtin_prefetch(&g_ring[(pos + kRingAhead) & (kRingSlots - 1)], 1);
  return slot;
}
// The slot at 'pos', filled, published, and the render thread woken as a push wakes it: a draw once a wake batch of
// them is queued, anything else at once (and every push without fnxf_xiii_renut_queue_notify_idle).
void PublishRingSlot(RingSlot *slot, uint64_t pos, bool draw) {
  slot->seq.store(pos + 1, std::memory_order_seq_cst);
  const bool wake = (g_waiting.load(std::memory_order_seq_cst) &&
                     (!draw || pos + 1 - g_dequeue.load(std::memory_order_relaxed) >= WakeBatch())) ||
                    !fnxf_xiii::renut_gpu::QueueNotifyIdleOn();
  if (wake)
    WakeRingSleeper();
}

inline uintptr_t ThreadKey() {  // this thread's, at least 64 bytes aligned
#if defined(__SWITCH__) && defined(__aarch64__)
  uintptr_t tp;
  __asm__ volatile("mrs %0, tpidrro_el0" : "=r"(tp));  // the thread's region (a TLS call is a call on the Switch)
  return tp;
#else
  alignas(64) static thread_local char key;
  return reinterpret_cast<uintptr_t>(&key);
#endif
}
inline bool RingRunOwnerIsMe() {
  return (g_ring_run_owner.load(std::memory_order_relaxed) & ~(kRunStates - 1)) == ThreadKey();
}
// A run's draws, run as one item (the first one's lines were asked for by PrefetchItem; each next one's here).
void RunRingDraws(void *arg) {
  const RingDrawRun &run = *static_cast<const RingDrawRun *>(arg);
  const uint32_t n = uint32_t(run.state.load(std::memory_order_relaxed) & kRunCount);
  const char *const lines = reinterpret_cast<const char *>(&run);  // the run's later lines (the drawing thread's)
  for (uint32_t line = 1; line * 4 < n + 1 && line < 5; ++line)
    __builtin_prefetch(lines + 64 * line);
  for (uint32_t i = 0; i < n; ++i) {
    if (i + 1 < n) {
      if (const auto *a = static_cast<const char *>(run.draw[i + 1].arg)) {
        __builtin_prefetch(a);
        __builtin_prefetch(a + 64);
      }
      if (const auto *b = static_cast<const char *>(run.draw[i + 1].prefetch1)) {
        __builtin_prefetch(b);
        __builtin_prefetch(b + 64);
        __builtin_prefetch(b + 128);
        __builtin_prefetch(b + 192);
      }
    }
    if (i)
      ++g_item_serial;  // each draw its own item number, as when each was an item (fnxf_xiii_repeat_draw_fast's test)
    run.fn(run.draw[i].arg);
  }
}
void RunRingNothing(void *) {}  // a run closed before its first draw was counted
// The closed run at 'pos' (its 'count' draws) into its slot, published: as a push (with its wake) or, by the render
// thread, the sequence alone (it takes it next).
void PublishRingRun(uint64_t pos, uint32_t count, bool wake) {
  RingSlot *slot = &g_ring[pos & (kRingSlots - 1)];
  RingDrawRun &run = g_ring_runs[pos & (kRingSlots - 1)];
  Item &item = slot->item;
  item.locked = true;
  item.plain = count ? &RunRingDraws : &RunRingNothing;
  item.arg = &run;
  item.prefetch[0] = count ? run.draw[0].arg : nullptr;
  item.prefetch[1] = count ? run.draw[0].prefetch1 : nullptr;
  g_ring_runs_done.fetch_add(1, std::memory_order_relaxed);
  g_ring_run_draws.fetch_add(count, std::memory_order_relaxed);
  if (wake)
    PublishRingSlot(slot, pos, true);
  else
    slot->seq.store(pos + 1, std::memory_order_release);
}
// The run at 'pos' closed and published by this thread, if it is open (false: not a run's slot, or closed already).
bool CloseRingRun(uint64_t pos, int who, bool wake) {
  RingDrawRun &run = g_ring_runs[pos & (kRingSlots - 1)];
  uint64_t s = run.state.load(std::memory_order_acquire);
  for (;;) {
    if ((s >> 8) != pos + 1 || (s & kRunClosed))
      return false;
    if (run.state.compare_exchange_weak(s, s | kRunClosed, std::memory_order_acq_rel, std::memory_order_acquire))
      break;
  }
  uint64_t open = pos + 1;
  g_open_run.compare_exchange_strong(open, 0, std::memory_order_acq_rel);
  g_ring_run_closes[who].fetch_add(1, std::memory_order_relaxed);
  PublishRingRun(pos, uint32_t(s & kRunCount), wake);
  return true;
}
// In any push to the ring, once it has its place 'pos': the drawing thread's open run in front of it closed and
// published, so that nothing pushed now is overtaken by a draw the run takes later. After the claim (port 782's audit):
// either this sees the run, or the drawing thread sees this claim and keeps that run to the draw at hand.
inline void CloseEarlierRun(uint64_t pos) {
  if (!g_ring_runs) [[likely]]
    return;
  const uint64_t open = g_open_run.load(std::memory_order_seq_cst);
  if (open && open - 1 < pos)
    CloseRingRun(open - 1, RingRunOwnerIsMe() ? 1 : 2, true);
}
// Before a thread waits for the render thread: the open run closed and published (it would wait for a 2 ms slice).
void CloseOpenRunForWait() {
  if (!g_ring_runs)
    return;
  if (const uint64_t open = g_open_run.load(std::memory_order_seq_cst))
    CloseRingRun(open - 1, 4, true);
}
// The run at 'pos' into g_open_run, whatever stands there closed first (port 782: at most one run is open and named).
// False when another push has taken a place after the run's already: it may not have seen the run (CloseEarlierRun),
// so the run takes one draw only.
bool RegisterOpenRun(uint64_t pos) {
  for (;;) {
    uint64_t open = g_open_run.load(std::memory_order_acquire);
    if (open) [[unlikely]] {
      CloseRingRun(open - 1, 2, true);
      g_open_run.compare_exchange_strong(open, 0, std::memory_order_acq_rel);
      open = 0;
    }
    if (g_open_run.compare_exchange_strong(open, pos + 1, std::memory_order_seq_cst))
      return g_enqueue.load(std::memory_order_seq_cst) == pos + 1;
  }
}
// The drawing thread's draw into its run (a new one claimed when none is open): false when this thread is not the
// drawing thread or no slot could be claimed (the caller pushes the draw as before).
bool RingRunAppend(void (*fn)(void *), void *arg, const void *prefetch1) {
  const uintptr_t me = ThreadKey();
  uintptr_t owner = g_ring_run_owner.load(std::memory_order_relaxed);
  if ((owner & ~(kRunStates - 1)) != me) [[unlikely]] {
    if (owner && g_ring_run_others.fetch_add(1, std::memory_order_relaxed) + 1 < kRunOwnerTurns)
      return false;
    // (The last owner pushed none for that many draws; its open run, if any, was closed by the pushes since.)
    const uintptr_t next = me | (owner ? ((owner & (kRunStates - 1)) + 1) & (kRunStates - 1) : 0);
    if (!g_ring_run_owner.compare_exchange_strong(owner, next, std::memory_order_acq_rel))
      return false;
    g_ring_run_states[next & (kRunStates - 1)] = {};  // emptied once it is the owner (port 782)
    g_ring_run_others.store(0, std::memory_order_relaxed);
    g_ring_run_turns.fetch_add(1, std::memory_order_relaxed);
    owner = next;
  }
  RingRunState &mine = g_ring_run_states[owner & (kRunStates - 1)];
  for (int attempt = 0; attempt < 3; ++attempt) {
    if (mine.pos == UINT64_MAX) {
      uint64_t pos;
      RingSlot *slot = ClaimRingSlot(pos);
      if (!slot)
        return false;
      RingDrawRun &fresh = g_ring_runs[pos & (kRingSlots - 1)];
      fresh.fn = fn;
      fresh.state.store((pos + 1) << 8, std::memory_order_release);
      mine.limit = RegisterOpenRun(pos) ? UINT32_MAX : 1u;
      mine.pos = pos;
      mine.count = 0;
      if (g_ring_run_others.load(std::memory_order_relaxed)) [[unlikely]]  // the owner still draws
        g_ring_run_others.store(0, std::memory_order_relaxed);
    }
    RingDrawRun &run = g_ring_runs[mine.pos & (kRingSlots - 1)];
    if (run.fn != fn) {
      CloseRingRun(mine.pos, 1, true);
      mine.pos = UINT64_MAX;
      continue;
    }
    const uint32_t k = mine.count;
    uint64_t expect = ((mine.pos + 1) << 8) | k;
    if (run.state.load(std::memory_order_acquire) != expect) [[unlikely]] {  // (port 782: looked at first)
      mine.pos = UINT64_MAX;  // closed by another thread or the render thread: a new run
      continue;
    }
    run.draw[k].arg = arg;
    run.draw[k].prefetch1 = prefetch1;
    if (run.state.compare_exchange_strong(expect, expect + 1, std::memory_order_acq_rel, std::memory_order_relaxed)) {
      if (++mine.count >= std::min(mine.limit, kRingRunDraws)) {
        CloseRingRun(mine.pos, 0, true);
        mine.pos = UINT64_MAX;
      }
      return true;
    }
    mine.pos = UINT64_MAX;  // closed by another thread or the render thread: a new run
  }
  return false;
}
// A ready item into the ring (false: the render thread's own item in a full ring).
bool PushRing(Item &&item, bool draw) {
  uint64_t pos;
  RingSlot *const slot = ClaimRingSlot(pos);
  if (!slot)
    return false;
  CloseEarlierRun(pos);
  slot->item = std::move(item);
  PublishRingSlot(slot, pos, draw);
  return true;
}

void Push(std::function<void()> work, bool locked, const void *prefetch0 = nullptr,
          const void *prefetch1 = nullptr, bool draw = false) {
  Start();
  if (g_lockfree) {  // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue)
    Item item{std::move(work), locked, {prefetch0, prefetch1}};
    if (g_accepting.load(std::memory_order_acquire) && PushRing(std::move(item), draw))
      return;
    Execute(item);  // stopping, or the render thread's own item in a full ring: run here, as a push while stopping did
    return;
  }
  {
    std::unique_lock lock(g_mutex);
    // (Work queued by the render thread's own work runs after it.)
    if (g_running && !g_stopping) {
      g_queue.push_back({std::move(work), locked, {prefetch0, prefetch1}});
      ++g_items_queued;
      // fnxf_xiii (from sa2-nx) (fnxf_xiii_renut_wake_batch): a draw wakes a sleeping render thread once enough are queued.
      const bool wake = (g_render_waiting && (!draw || g_queue.size() >= WakeBatch())) ||
                        !fnxf_xiii::renut_gpu::QueueNotifyIdleOn();
      // fnxf_xiii (2026-12-12, fnxf_xiii_renut_wake_apart): this push wakes it; those behind, until it has run, need not.
      const bool apart = WakeApartOn();
      if (wake && apart)
        g_render_waiting = false;
      lock.unlock();
      if (wake) {
        if (apart)
          WakeRenderApart();
        else
          g_work_cv.notify_one();
      }
      return;
    }
  }
  // Shutting down: nothing takes work any more, so run it here.
  Item item{std::move(work), locked, {}};
  Execute(item);
}

} // namespace

void Queue(std::function<void()> work) {
  Push(std::move(work), true);
}

void QueueUnlocked(std::function<void()> work) {
  Push(std::move(work), false);
}

void QueuePrefetched(const void *prefetch0, const void *prefetch1, std::function<void()> work) {
  Push(std::move(work), true, prefetch0, prefetch1, true);  // fnxf_xiii (from sa2-nx): the game's draws (fnxf_xiii_renut_wake_batch)
}

// fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue / fnxf_xiii_renut_ring_draw_runs): a draw as a plain item (a function and its
// argument): into the drawing thread's run, or a slot of its own; without the ring, as QueuePrefetched.
void QueuePrefetchedPlain(const void *prefetch0, const void *prefetch1, void (*fn)(void *), void *arg) {
  Start();
  if (!g_lockfree) {
    Push([fn, arg] { fn(arg); }, true, prefetch0, prefetch1, true);
    return;
  }
  if (g_ring_runs && prefetch0 == arg && g_accepting.load(std::memory_order_acquire) &&
      RingRunAppend(fn, arg, prefetch1))
    return;
  Item item;
  item.locked = true;
  item.prefetch[0] = prefetch0;
  item.prefetch[1] = prefetch1;
  item.plain = fn;
  item.arg = arg;
  if (g_accepting.load(std::memory_order_acquire) && PushRing(std::move(item), true))
    return;
  Execute(item);
}

std::string RingRunsReport() {
  if (!g_ring_runs)
    return {};
  const uint64_t runs = g_ring_runs_done.exchange(0, std::memory_order_relaxed);
  const uint64_t draws = g_ring_run_draws.exchange(0, std::memory_order_relaxed);
  uint64_t closes[5];
  for (int i = 0; i < 5; ++i)
    closes[i] = g_ring_run_closes[i].exchange(0, std::memory_order_relaxed);
  return fmt::format("draw runs (fnxf_xiii_renut_ring_draw_runs): {} runs of {} draws ({:.1f} a run); closed full {}, by the "
                     "drawing thread's other push {}, by another thread's push {}, by the render thread {}, before a "
                     "wait {}; drawing thread changes so far {}",
                     runs, draws, runs ? double(draws) / double(runs) : 0.0, closes[0], closes[1], closes[2],
                     closes[3], closes[4], g_ring_run_turns.load(std::memory_order_relaxed));
}

void QueueFenceCompletion(u32 completion_va, u32 fence, uint64_t after_callback) {
  QueueUnlocked([completion_va, fence, after_callback] {
    ::renut::gpu::SettleExportsForFence();  // fnxf_xiii (2026-11-16, fnxf_xiii_fence_waits_exports)
    bool wake;
    {
      std::lock_guard lock(g_mutex);
      // Fences complete in order: behind one still waiting, this one waits too.
      if (g_pending_fences.empty() && after_callback <= g_callbacks_run)
        WriteFence(completion_va, fence);
      else
        g_pending_fences.push_back({completion_va, fence, after_callback});
      wake = g_done_waiters > 0 || DoneNotifyAll();  // fnxf_xiii (from sa2-nx)
    }
    if (wake)
      g_done_cv.notify_all();
  });
}

void QueueCallbackMarker(uint64_t seq) {
  QueueUnlocked([seq] {
    bool wake;
    {
      std::lock_guard lock(g_mutex);
      g_callbacks_reached = std::max(g_callbacks_reached, seq);
      ++g_fences_done;  // wakes WaitForFenceProgress: there is a callback to run
      wake = g_done_waiters > 0 || DoneNotifyAll();  // fnxf_xiii (from sa2-nx)
    }
    if (wake)
      g_done_cv.notify_all();
  });
}

uint64_t CallbacksReached() {
  std::lock_guard lock(g_mutex);
  return g_callbacks_reached;
}

void CallbacksRun(uint64_t seq) {
  bool wake;
  {
    std::lock_guard lock(g_mutex);
    g_callbacks_run = std::max(g_callbacks_run, seq);
    size_t written = 0;
    for (; written < g_pending_fences.size(); ++written) {
      const PendingFence &p = g_pending_fences[written];
      if (p.after_callback > g_callbacks_run)
        break;
      WriteFence(p.completion_va, p.fence);
    }
    g_pending_fences.erase(g_pending_fences.begin(), g_pending_fences.begin() + written);
    wake = g_done_waiters > 0 || DoneNotifyAll();  // fnxf_xiii (from sa2-nx)
  }
  if (wake)
    g_done_cv.notify_all();
}

// fnxf_xiii (2026-10-24, the slow frames' fence waits): the render thread's side of a long fence wait, for the log.
std::string DescribeForFenceWait(FenceWaitState *state) {
  std::lock_guard lock(g_mutex);
  // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue): with the ring, its positions claimed and not taken
  const size_t queued = g_lockfree ? size_t(g_enqueue.load(std::memory_order_relaxed) -
                                            g_dequeue.load(std::memory_order_relaxed))
                                   : g_queue.size();
  if (state)
    *state = {g_render_waiting, queued, g_pending_fences.size()};
  return fmt::format("render thread {}, {} items queued ({} queued and {} done in all), frames {} queued / {} done, "
                     "fences done {}, callbacks reached {} / run {}, {} fence completions waiting for a callback{}",
                     g_render_waiting ? "idle (waiting for work)" : "busy", queued,
                     g_lockfree ? g_enqueue.load(std::memory_order_relaxed) : g_items_queued,
                     g_items_done, g_frames_queued, g_frames_done, g_fences_done, g_callbacks_reached,
                     g_callbacks_run, g_pending_fences.size(),
                     g_pending_fences.empty()
                         ? std::string()
                         : fmt::format(" (the first {:#x} after callback {})", g_pending_fences.front().fence,
                                       g_pending_fences.front().after_callback));
}

bool WaitForFenceProgress(std::chrono::milliseconds timeout) {
  CloseOpenRunForWait();  // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_ring_draw_runs): nothing waited for stays in an open run
  std::unique_lock lock(g_mutex);
  if (!g_running || g_stopping)
    return false;
  const uint64_t seen = g_fences_done;
  WakeForWaitLocked();  // fnxf_xiii (from sa2-nx) (fnxf_xiii_renut_wake_batch)
  ++g_done_waiters;  // fnxf_xiii (from sa2-nx) (fnxf_xiii_renut_done_notify_waiters)
  g_done_cv.wait_for(lock, timeout,
                     [seen] { return g_fences_done != seen || !g_running || g_stopping; });
  --g_done_waiters;
  return g_running && !g_stopping;
}

// fnxf_xiii (2026-10-19, input latency, fnxf_xiii_late_input): the game reads its controller at the start of a frame, and
// when the render thread is the slower of the two its frame then waits: the Swap below waits for the frame before to be
// done. The slack of a frame is that wait plus the delay its read already had: how much later the read could have been
// without the frame reaching the render thread any later. The next frame's first read is delayed by the least slack of
// the last kSlackFrames frames less kLateInputMarginUs (rex::latency::SetFrameReadDelayFunction): a frame whose game
// work runs long eats into the margin, and a run of them shrinks the delay; with the game thread or the frame cap the
// limit there is no wait, and the delay goes to 0.
namespace {
constexpr uint32_t kSlackFrames = 16;
constexpr uint64_t kLateInputMarginUs = 2000;
// fnxf_xiii (2026-10-19, latency batch 3): the most the read is delayed: 80 % of the game's frame interval (averaged over
// the frames at QueueFrame), at most kLateInputCeilingUs. A fixed 30 ms held it back where the GPU is the limit: the
// console's 18 fps scenes (package 35) delayed 30.0 ms with more slack than that.
constexpr uint64_t kLateInputCeilingUs = 60000;
std::atomic<uint64_t> g_frame_interval_us{0};
uint64_t g_last_queue_us = 0;
uint64_t g_slack_us[kSlackFrames] = {};
uint32_t g_slack_next = 0;
uint32_t g_slack_count = 0;
std::atomic<uint32_t> g_applied_delay_us{0};
std::atomic<uint64_t> g_delay_total_us{0}, g_delay_frames{0};

// fnxf_xiii (2026-10-20, package 36s): fnxf_xiii_late_input_gpu (36l-36r), a second slack from the GPU queue's wait, is gone:
// on the console it gained nothing at the 30 fps cap and, in scenes just able to hold 30, its delay ratcheted up to
// 29 ms and cost about 6 fps (36q). docs/deko3d-renderer.md section 25.

uint32_t LateInputDelay() {
  if (!fnxf_xiii::renut_gpu::LateInputOn() || g_slack_count < kSlackFrames) {
    g_applied_delay_us.store(0, std::memory_order_relaxed);
    return 0;
  }
  uint64_t least = UINT64_MAX;
  for (uint64_t s : g_slack_us)
    least = std::min(least, s);
  const uint64_t interval = g_frame_interval_us.load(std::memory_order_relaxed);
  const uint64_t ceiling = std::min(kLateInputCeilingUs, interval * 4 / 5);
  const uint64_t delay = least > kLateInputMarginUs ? std::min(least - kLateInputMarginUs, ceiling) : 0;
  g_applied_delay_us.store(uint32_t(delay), std::memory_order_relaxed);
  g_delay_total_us.fetch_add(delay, std::memory_order_relaxed);
  g_delay_frames.fetch_add(1, std::memory_order_relaxed);
  return uint32_t(delay);
}
}  // namespace

void InstallLateInput() {
  rex::latency::SetFrameReadDelayFunction(&LateInputDelay);
}

std::string LateInputReport() {
  const uint64_t frames = g_delay_frames.exchange(0, std::memory_order_relaxed);
  const uint64_t total = g_delay_total_us.exchange(0, std::memory_order_relaxed);
  return frames ? fmt::format("late input: the first controller read of a frame delayed {:.1f} ms on average ({} "
                              "frames)",
                              double(total) / 1000.0 / double(frames), frames)
                : std::string("late input: no delay");
}

uint64_t QueueFrame(std::function<void()> work) {
  {
    std::lock_guard lock(g_mutex);
    ++g_frames_queued;
  }
  Push([work = std::move(work)] {
    work();
    // The frame's work includes this item's (the present); Run adds the whole
    // item afterwards, so what is left of it counts to the next frame.
    const Clock::duration so_far = Clock::now() - g_item_start;
    const double busy_ms =
        std::chrono::duration<double, std::milli>(g_busy + so_far - g_waited).count();
    g_busy = -so_far;
    g_waited = {};
    frame_stats::OnRenderThreadFrame(busy_ms);
    bool wake;
    {
      std::lock_guard lock(g_mutex);
      ++g_frames_done;
      wake = g_done_waiters > 0 || DoneNotifyAll();  // fnxf_xiii (from sa2-nx)
    }
    if (wake)
      g_done_cv.notify_all();
  }, false);
  const auto waiting = std::chrono::steady_clock::now();
  std::unique_lock lock(g_mutex);
  WakeForWaitLocked();  // fnxf_xiii (from sa2-nx) (fnxf_xiii_renut_wake_batch)
  ++g_done_waiters;  // fnxf_xiii (from sa2-nx) (fnxf_xiii_renut_done_notify_waiters)
  g_done_cv.wait(lock, [] {
    return !g_running || g_stopping || g_frames_queued - g_frames_done <= kMaxFramesAhead;
  });
  --g_done_waiters;
  const uint64_t done = g_frames_done;
  lock.unlock();
  const auto waited = std::chrono::steady_clock::now() - waiting;
  frame_stats::OnGameThreadWait(std::chrono::duration<double, std::milli>(waited).count());
  // fnxf_xiii (2026-10-19, fnxf_xiii_late_input): this frame's slack (the game thread only: one Swap at a time).
  {
    // The game's frame interval (the game thread only), averaged over about 16 frames.
    const uint64_t at = uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
    if (g_last_queue_us && at > g_last_queue_us) {
      const uint64_t gap = std::min<uint64_t>(at - g_last_queue_us, 1'000'000);
      const uint64_t avg = g_frame_interval_us.load(std::memory_order_relaxed);
      g_frame_interval_us.store(avg ? avg + (int64_t(gap) - int64_t(avg)) / 16 : gap, std::memory_order_relaxed);
    }
    g_last_queue_us = at;
  }
  g_slack_us[g_slack_next] =
      uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(waited).count()) +
      g_applied_delay_us.exchange(0, std::memory_order_relaxed);
  g_slack_next = (g_slack_next + 1) % kSlackFrames;
  g_slack_count = std::min(g_slack_count + 1, kSlackFrames);
  return done;
}

bool IsCurrent() { return t_render_thread; }
uint64_t ItemSerial() { return g_item_serial; }

uint64_t FramesDone() {
  std::lock_guard lock(g_mutex);
  return g_frames_done;
}

void Drain() {
  if (std::this_thread::get_id() != g_thread_id)
    CloseOpenRunForWait();  // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_ring_draw_runs)
  std::unique_lock lock(g_mutex);
  if (!g_running || std::this_thread::get_id() == g_thread_id)
    return;
  // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue): with the ring, the items queued are its claimed positions.
  const uint64_t target = g_lockfree ? g_enqueue.load(std::memory_order_acquire) : g_items_queued;
  WakeForWaitLocked();  // fnxf_xiii (from sa2-nx) (fnxf_xiii_renut_wake_batch)
  ++g_done_waiters;  // fnxf_xiii (from sa2-nx) (fnxf_xiii_renut_done_notify_waiters)
  g_done_cv.wait(lock, [target] { return !g_running || g_items_done >= target; });
  --g_done_waiters;
}

double BusyMsThisFrame() {
  return std::chrono::duration<double, std::milli>(g_busy + (Clock::now() - g_item_start) - g_waited).count();
}

void RequestIdleWork() {
  g_idle_work.store(true, std::memory_order_relaxed);
}

double WaitedMsThisFrame() {
  return std::chrono::duration<double, std::milli>(g_waited).count();
}

WaitScope::WaitScope() : start_(Clock::now()), counted_(t_render_thread) {}

WaitScope::~WaitScope() {
  if (counted_)
    g_waited += Clock::now() - start_;
}

void Stop() {
  {
    std::lock_guard lock(g_mutex);
    if (!g_running || g_stopping)
      return;
    g_stopping = true;
    g_stop_flag.store(true, std::memory_order_release);  // fnxf_xiii (2026-12-19, from mf2_nx, fnxf_xiii_renut_lockfree_queue)
  }
  g_accepting.store(false, std::memory_order_release);  // (later pushes run inline)
  g_work_cv.notify_all();
  if (WakeApartOn())
    WakeRenderApart();  // fnxf_xiii (2026-12-12, fnxf_xiii_renut_wake_apart)
  g_done_cv.notify_all();
}

} // namespace renut::gpu::render_thread
