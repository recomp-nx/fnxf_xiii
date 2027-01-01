// fnxf_xiii (2026-10-21): per-thread allocation for the shader pre-pass's uam threads. newlib's malloc has one lock
// for the whole process, and a uam compile makes ~670,000 malloc/free calls (Mesa's ralloc, nv50_ir's objects): three
// compile threads spent most of their time waiting for each other there (the console's CPU was not busy at 30 shaders
// a minute). A thread that opts in (ThreadAllocBegin) takes its blocks (up to 512 KB since 2026-10-21; 4 KB before) from 1 MB slabs of its
// own, with free lists per size class, and no lock; everything else is newlib's, as before.
//
// malloc / free / realloc / calloc are wrapped at link time (-Wl,--wrap=..., cmake/fnxf_xiii_renut_gpu.cmake). A thread
// that has not opted in pays one load of a global flag; free() of a pointer pays one more (a slab map lookup) only
// while slabs exist. A block freed by another thread than its owner is not reused (rare: Mesa's process-wide tables).
// Slabs with no live block left are returned to newlib when their thread ends its use (ThreadAllocEnd); one still
// holding blocks then (Mesa's process-wide tables, a result another thread frees later) goes when its last block is
// freed (2026-10-22; before, it stayed for good).
#pragma once

#include <cstddef>
#include <cstdint>

namespace renut::nxs {

void ThreadAllocBegin();
void ThreadAllocEnd();

// Only while one of these is alive does the thread allocate from its own slabs (frees of its blocks go back to it
// at any time). Around uam::compile alone: what the thread keeps (the store's index, results) stays newlib's, so no
// long-lived block pins a slab after the pre-pass.
struct ThreadAllocScope {
  ThreadAllocScope();
  ~ThreadAllocScope();
};

// fnxf_xiii (2026-10-21): the same as a ThreadAllocScope's life, for code that cannot hold one (the pre-pass's
// translations: PrepassConfig::translate_scope).
void ThreadAllocSetActive(bool active);

// fnxf_xiii (2026-11-08): the most memory the calling thread held during its last ThreadAllocScope (its newlib
// blocks' peak plus the slabs it used), in bytes: a compile's own peak.
uint64_t ThreadAllocScopePeak();

struct ThreadAllocStats {
  uint64_t slabs_live, slab_bytes, blocks_large, frees_remote;
  // fnxf_xiii (2026-11-10): the aligned allocations (memalign above 16) that went to newlib, by why: outside a scope,
  // an alignment above 4 KB, not a power of two, too large; and the largest alignment seen and its size.
  uint64_t align_inactive, align_big, align_odd, align_large, align_max, align_max_size;
};
ThreadAllocStats GetThreadAllocStats();

// fnxf_xiii (2026-10-26): every heap block of 256 KB or more, by where it was allocated (the call stack's first frames,
// as addresses, named by the memory report from <nro>.sym). Off until HeapSitesEnable (log_diagnostics, at
// the app's start): then such an allocation also walks its stack (a few microseconds; they are rare) and its free a
// table lookup. HeapSitesReport hands each site's live bytes, block count and frames (kHeapSiteFrames, 0 = none),
// largest first, to 'site', up to 'max' sites; it returns the live bytes of all of them.
constexpr unsigned kHeapSiteFrames = 6;
void HeapSitesEnable();
// fnxf_xiii (2026-12-02, diagnostic: what a shader pre-pass leaves in the heap). While on, newlib's blocks of every
// size are tracked, not only those of 256 KB and more (each such allocation walks its stack: for the pre-pass with
// log_diagnostics, not for play). Off again: the small ones leave the tables (the report's sites are the large
// blocks' again). Nothing without HeapSitesEnable. On when it is on already: nothing. No more small blocks are
// taken in once the table of live blocks is three quarters full (HeapSmallSurvivors says so); the frees of those
// in it are followed to the end either way.
void HeapSitesTrackSmall(bool on);
// The site of a tracked block: its frames (kHeapSiteFrames) and size; false when the block is not tracked.
bool HeapSiteOf(const void *block, uintptr_t *frames, uint64_t *size);
// The blocks under 256 KB tracked and still in use, by site, most blocks first: up to 'max' sites into 'out'.
// Returns the number of sites; 'blocks' / 'bytes': all of them; 'overflowed': the table filled and tracking stopped.
// with_large: the blocks of 256 KB and more too (tracked since HeapSitesEnable): every tracked block, with where
// each site's blocks lie.
struct HeapSmallSite {
  uintptr_t frames[kHeapSiteFrames];
  uint32_t count;
  uint64_t bytes;
  uintptr_t lowest, highest;  // the blocks' addresses
};
size_t HeapSmallSurvivors(HeapSmallSite *out, size_t max, uint64_t *blocks, uint64_t *bytes, bool *overflowed,
                          bool with_large = false);
uint64_t HeapSitesReport(void (*site)(uint64_t bytes, uint32_t count, const uintptr_t *frames, void *arg), void *arg,
                         unsigned max);

// fnxf_xiii (2026-11-29, the crashes at loading screens after long play): the shared region. One region reserved at
// the process's first allocation (before almost anything else is made), from which come every allocation of
// kSmallRegionMax bytes or less from any thread, and everything a thread that opts in (PipelinePoolThread: the
// pipeline prebuild workers) allocates, of any size: the pipelines' objects, their shader code blocks (plume's
// makeBlock) and the compiles' temporaries. newlib's heap then holds only the other large blocks (GPU command blocks,
// module images, file buffers) and keeps its room for them in large pieces. Before: session 108's room for large
// blocks 388 -> 152 MB in 304k -> 392k free pieces in ten minutes of map loads, the crashes when a deko3d command
// block or a module image found none. Session 111 (two regions, 384 + 192 MB): 485 -> 592 free pieces, but only 219
// and 60 MB used of them: one region of 384 MB since (2026-11-30: pieces of the pool, below). A region that cannot
// grow leaves the allocation to newlib. A thread with its own slabs (ThreadAllocScope) keeps them first.
void PipelinePoolThread(bool on);
constexpr size_t kSmallRegionMax = size_t(64) << 10;
struct SmallRegionStats {
  uint64_t bytes, used, peak, largest_free, fallbacks;
};
SmallRegionStats GetSmallRegionStats();

// fnxf_xiii (2026-11-30): the pool. What the three fixed reservations held (384 MB shared region, 12 image heap
// chunks, 768 MB buffer arena: 1,920 MB) is reserved once, at the process's first allocation, as kPoolPieces pieces of
// 64 MB (piece_pool.h). The shared region, the image heap (one chunk a piece), the buffers of 4 MB and more, the
// shader code blocks and the compilers' slab chunks each take a piece when they need one and give it back when it is
// empty. Before: sessions 116 and 117 ended with ~900 MB idle inside the reservations while the heap around them had
// 41-80 MB of room; the region ran full at 35,000 pipelines and 3,704 small blocks went back to newlib's heap; two
// 64 MB compiler chunks stayed in that heap from a pre-pass at boot to the session's end. The memory simulation
// (session logs replayed through newlib's malloc and this code): the reservations run out of heap 2.6-3.0 h into
// continued play; the pool does not, in every run, once the image heap is limited to kImagePiecesMax pieces
// (Deko3DOptions::imagePiecesMax: without it, in the runs that assume a piece never comes back, the texture cache
// takes the free pieces in the first minutes and the region finds none).
// The region starts with kRegionStartPieces. A piece or block the pool does not have is the heap's, as before.
constexpr uint32_t kPoolPieces = 29;  // fnxf_xiii (2026-12-31): 30 before; 7 free at the fewest seen
constexpr uint32_t kRegionStartPieces = 1;  // fnxf_xiii (2026-12-31): 3 until the pipelines built ahead went
constexpr uint32_t kImagePiecesMax = 8;
// fnxf_xiii (2026-12-01): the pool and the region are made by PoolStart, no longer at the process's first allocation:
// called once, when the boot menu and the shader pre-pass are over (fnxf_xiii_app.h), before the game's start-up.
// Until then nothing of the pool exists and every allocation is newlib's (the compile threads' slab chunks too): the
// boot menu and the pre-pass have the whole heap, as before 2026-11-29. Session 139 (a pre-pass with no shader
// stored yet): the pool's 1,920 MB and the scan's two 516 MB slots left the heap 2 MB at the scan's start, 30 MB a
// minute later, and the pre-pass ended there.
// PoolStart first gives back to newlib the slab chunks the pre-pass's threads left empty, then reserves kPoolPieces
// pieces, or fewer (by 2, down to kPoolPiecesMin) when the heap has no room of that size in one piece: what the
// pre-pass keeps (its threads' slabs with Mesa's process-wide tables) can lie anywhere in it. Returns the pieces
// reserved; 0: no pool (the reservations of before 2026-11-30, small blocks in newlib's heap).
// fnxf_xiii (2026-12-02): and it leaves the game its large blocks. Session 140: the pool took 26 pieces out of the
// heap's only whole part and left 81 MB of it; the game's own memory (requests of 117, 252, 86 and 239 MB) found no
// room and the game ended. After reserving, PoolStart tries blocks of kGameBlocksMB at once; where they do not fit
// it takes 2 pieces fewer and tries again; with none that fits them, kPoolPiecesMin (what is left is the game's).
// 'info' (optional): what it found, for the log.
constexpr uint32_t kPoolPiecesMin = 16;
// 2026-12-31: and what is taken from the heap after the pool since: the split's copy of the game's memory (rex/ppc/split.h), and 256 MB of room
// for play.
constexpr uint32_t kGameBlocksMB[] = {256, 240, 128, 96, 96, 256};
struct PoolStartInfo {
  uint32_t pieces;          // reserved (0: none)
  bool game_blocks_fit;     // kGameBlocksMB could be had beside it
  uint64_t heap_in_use;     // newlib's, before the pool
  uint64_t largest_before;  // the largest block newlib could give before the pool (to 1 MB), and after it
  uint64_t largest_after;
  uint64_t chunks_freed;    // slab chunks the pre-pass's threads had left empty, given back first
};
uint32_t PoolStart(PoolStartInfo *info = nullptr);
bool PoolReady();
uint32_t PoolFreePieces();
void *PoolPieceTake();               // a whole piece (an image heap chunk), or nullptr
void *PoolBlockAlloc(size_t bytes);  // a block up to a piece (1 MB << order), or nullptr
bool PoolFree(void *p);              // true: 'p' was a piece or a block of the pool's, now given back
struct PoolStats {
  uint32_t pieces, free, fewest_free, region, blocks, images;
  uint64_t block_bytes, block_peak_bytes, takes;
};
PoolStats GetPoolStats();

}  // namespace renut::nxs
