/**
 * @file    gpu/backend/memory_report.cpp
 */
#include "renut_engine/gpu/backend/memory_report.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#endif
#if defined(__SWITCH__)
#include <malloc.h>
#include <unistd.h>
#include <switch.h>
extern "C" size_t __nx_heap_size;  // libnx; the SDK's runtime_switch.cpp sets it
extern "C" char *fake_heap_end;    // libnx: the heap's end (sbrk grows towards it)
// fnxf_xiii (2026-11-05): newlib's malloc (devkitA64 libc.a, mallocr.c): its bins, whose third word is the top chunk
// (the heap's free end, where sbrk room is added), and its lock.
extern "C" void *__malloc_av_[];
extern "C" void __malloc_lock(struct _reent *);
extern "C" void __malloc_unlock(struct _reent *);
// fnxf_xiii (2026-12-02, LogHeapMap): where newlib's heap begins (its first sbrk; (char *)-1 before it), and libnx's.
extern "C" char *__malloc_sbrk_base __attribute__((weak));
extern "C" char *fake_heap_start;
// fnxf_xiii (2026-10-26): the guest memory's backing, taken from the heap as the game commits (sdk/src/core/
// guest_memory_switch.cpp; never given back).
extern "C" size_t RexGmCommittedBytes(void);
extern "C" size_t RexGmChunkCount(void);
// fnxf_xiii (2026-10-26): the guest threads' host stacks, how deep each live one went (sdk/src/core/threading_posix.cpp).
extern "C" size_t RexSwitchStackDepths(size_t *used, size_t *sizes, size_t max);
#endif

#include <rex/cvar.h>
REXCVAR_DECLARE(bool, log_diagnostics);  // fnxf_xiii (2026-10-24): sdk/src/system/xobject.cpp

#include "renut_engine/gpu/backend/backend.h"
#include "renut_engine/gpu/guest/command_buffers.h"
#include "renut_engine/gpu/render/draw.h"
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/render/pipeline.h"
#include "renut_engine/gpu/render/shader_library.h"
#include "renut_engine/gpu/render/surfaces.h"
#include "renut_engine/gpu/render/textures.h"
#include "renut_engine/gpu/backend/video.h"
#if defined(PLUME_DEKO3D)
#include <plume_deko3d.h>  // fnxf_xiii (2026-10-26): GetDeko3DStats
#endif
#if defined(__SWITCH__)
#include "renut_engine/gpu/nx_shaders/thread_alloc.h"  // fnxf_xiii (2026-10-26): HeapSitesReport
#include "renut_engine/gpu/nx_shaders/heap_walk.h"     // fnxf_xiii (2026-12-02): LogHeapMap
#endif

REXCVAR_DEFINE_DOUBLE(renut_memory_report, 30.0, "Nuts&Bolts/Debug",
                      "Seconds between memory reports in the log (process, GPU and the "
                      "renderer's pools); 0 turns them off.");

namespace renut::gpu {

namespace {

// Private: memory only this process has (what Task Manager's "Memory" column
// shows on Windows); resident: what of it, and of shared mappings, is in RAM.
struct ProcessMemory {
  bool valid = false;
  uint64_t private_bytes = 0;
  uint64_t resident_bytes = 0;
};

ProcessMemory QueryProcessMemory() {
  ProcessMemory memory;
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS_EX counters{};
  counters.cb = sizeof(counters);
  if (GetProcessMemoryInfo(GetCurrentProcess(),
                           reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                           sizeof(counters))) {
    memory.valid = true;
    memory.private_bytes = counters.PrivateUsage;
    memory.resident_bytes = counters.WorkingSetSize;
  }
#elif defined(__linux__)
  // RssAnon: resident anonymous memory, the closest to Windows' private bytes.
  if (FILE *status = std::fopen("/proc/self/status", "r")) {
    char line[256];
    while (std::fgets(line, sizeof(line), status)) {
      unsigned long long kb = 0;
      if (std::sscanf(line, "RssAnon: %llu kB", &kb) == 1)
        memory.private_bytes = kb << 10;
      else if (std::sscanf(line, "VmRSS: %llu kB", &kb) == 1)
        memory.resident_bytes = kb << 10;
    }
    std::fclose(status);
    memory.valid = memory.resident_bytes != 0;
  }
#endif
  return memory;
}

double Mb(uint64_t bytes) {
  return double(bytes) / double(1u << 20);
}

} // namespace

#if defined(__SWITCH__)
extern "C" char **__system_argv;  // libnx: argv[0] is the NRO's path
extern "C" int __system_argc;

// fnxf_xiii (2026-10-26): <nro>.sym (build_switch.py: '<hex offset> <name>' lines, by offset), read at the first
// report, for the heap sites' frames (addresses as the code runs). Where the NRO was loaded ('base') comes from one
// function both know, HeapSitesEnable (libnx's __start__ read 0: the frames were not offsets), and a second one,
// HeapSitesReport, must then match too (a .sym of another build would name everything wrongly).
struct Symbols {
  bool tried = false, ok = false;
  uintptr_t base = 0;
  std::vector<uint32_t> offsets, names;  // names: where each name starts in 'text'
  std::string text, why;
};
Symbols &Syms() {
  static Symbols s;
  if (s.tried)
    return s;
  s.tried = true;
  if (__system_argc < 1 || !__system_argv || !__system_argv[0]) {
    s.why = "no NRO path";
    return s;
  }
  std::string path = __system_argv[0];
  const size_t dot = path.rfind('.');
  path = (dot == std::string::npos ? path : path.substr(0, dot)) + ".sym";
  FILE *f = std::fopen(path.c_str(), "rb");
  if (!f) {
    s.why = "no " + path;
    return s;
  }
  char line[640];
  uint32_t check = 0, check2 = 0;
  while (std::fgets(line, sizeof(line), f)) {
    char *end = nullptr;
    const unsigned long off = std::strtoul(line, &end, 16);
    if (!end || *end != ' ')
      continue;
    std::string name(end + 1);
    while (!name.empty() && (name.back() == '\n' || name.back() == '\r'))
      name.pop_back();
    if (name == "renut::nxs::HeapSitesEnable()")
      check = uint32_t(off);
    else if (name.rfind("renut::nxs::HeapSitesReport(", 0) == 0)
      check2 = uint32_t(off);
    s.offsets.push_back(uint32_t(off));
    s.names.push_back(uint32_t(s.text.size()));
    s.text += name;
    s.text += '\0';
  }
  std::fclose(f);
  const uintptr_t here = reinterpret_cast<uintptr_t>(&renut::nxs::HeapSitesEnable);
  const uintptr_t here2 = reinterpret_cast<uintptr_t>(&renut::nxs::HeapSitesReport);
  s.base = here - check;
  s.ok = check && check2 && here2 - s.base == check2;
  if (!s.ok)
    s.why = path + " is not this build's";
  RGPU_INFO("Memory: {} functions from {}{}; the NRO at {:X} (the sites' frames are addresses)", s.offsets.size(),
            path, s.ok ? "" : " (not this build's: unused)", here - check);
  return s;
}

std::string SymbolName(uintptr_t address) {
  const Symbols &s = Syms();
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%lX", static_cast<unsigned long>(address));
  if (!s.ok || address < s.base)
    return buf;
  const uintptr_t offset = address - s.base;
  auto it = std::upper_bound(s.offsets.begin(), s.offsets.end(), uint32_t(offset - 1));  // a return address
  if (it == s.offsets.begin())
    return buf;
  const size_t i = size_t(it - s.offsets.begin()) - 1;
  std::snprintf(buf, sizeof(buf), "+%lX", static_cast<unsigned long>(offset - s.offsets[i]));
  return std::string(&s.text[s.names[i]]) + buf;
}
#endif

unsigned long long HeapRoomBytes() {
#if defined(__SWITCH__)
  // fnxf_xiii (2026-11-05): the top chunk's size read directly, in place of mallinfo().keepcost. mallinfo takes the
  // malloc lock and walks every free chunk of all 128 bins (newlib's __malloc_update_mallinfo); with the game's heap
  // that took 13-20 ms (fnxf_xiii_diag_vsync_timing run 7ae93717: the cold-texture check every 32 frames, the idle one
  // every 120 and the export-buffer sweep every 300, each about 14 ms, all of it in this call), and every other
  // thread's malloc and free waited for it. keepcost is chunksize(top): __malloc_update_mallinfo loads
  // __malloc_av_[2] (top), its size word (offset 8) masked with ~3, and stores it as keepcost (disassembly of
  // libc_a-mallinfor.o, devkitA64). The same value, read under the same lock, in O(1).
  __malloc_lock(_REENT);
  const size_t *top = static_cast<const size_t *>(__malloc_av_[2]);
  const size_t keepcost = top ? top[1] & ~size_t(3) : 0;
  __malloc_unlock(_REENT);
  char *brk = static_cast<char *>(sbrk(0));
  return uint64_t(keepcost) + (fake_heap_end > brk ? uint64_t(fake_heap_end - brk) : 0);
#else
  return 0;
#endif
}

// fnxf_xiii (2026-12-02, diagnostic: what a shader pre-pass leaves in the heap; nx_shaders/heap_walk.h). newlib's heap
// as it is now, under 'when': its clusters of blocks (a free block of 16 MB or more parts two), the blocks in use
// above the lowest cluster with their first bytes and, when they were tracked (HeapSitesTrackSmall), where they were
// allocated; then the blocks under 256 KB tracked and still in use, by site. With log_diagnostics. The lines are
// made with snprintf (one argument to the log: the same text whatever the log's own formatting).
// The frames are addresses, never names: session 143's first map loaded the .sym for them (SymbolName), 3.8 MB put
// into the heap being measured, at 91.7 MB, and the pool was then made above it. The head line's "LogHeapMap is at"
// gives where the NRO is, and the .sym names them on the PC.
#if defined(__SWITCH__)
namespace {
// fnxf_xiii (2026-12-02, session 147): LogHeapMap's megabytes and kilobytes as text without floating point. newlib's
// printf of a %f goes through _dtoa_r, whose big numbers are heap blocks (_Balloc) kept for the thread from then
// on: the map's own lines left three of them, and one of 48 bytes at 75.5 MB was the highest block in use before the
// pool, which then began above it. 'unit_shift': 20 for MB, 10 for KB; the digits after the point are cut, not
// rounded.
struct FixedText {
  char text[24];
};
FixedText Fixed(uint64_t bytes, unsigned unit_shift, unsigned decimals) {
  uint64_t scale = 1;
  for (unsigned i = 0; i < decimals; ++i)
    scale *= 10;
  const uint64_t whole = bytes >> unit_shift;
  const uint64_t part = ((bytes & ((uint64_t(1) << unit_shift) - 1)) * scale) >> unit_shift;
  FixedText out{};
  std::snprintf(out.text, sizeof(out.text), "%llu.%0*llu", static_cast<unsigned long long>(whole), int(decimals),
                static_cast<unsigned long long>(part));
  return out;
}
FixedText Mb1(uint64_t bytes) { return Fixed(bytes, 20, 1); }
FixedText Mb3(uint64_t bytes) { return Fixed(bytes, 20, 3); }
FixedText Kb1(uint64_t bytes) { return Fixed(bytes, 10, 1); }

// fnxf_xiii (2026-12-02, session 146's crash; nx_shaders/heap_walk.h): whether the heap's bytes at 'address' can be
// read: a living thread's stack is a heap block whose pages have no access while libnx has them mapped as the stack.
bool HeapBytesReadable(const void *address, size_t bytes) {
  MemoryInfo info{};
  u32 page = 0;
  const u64 at = reinterpret_cast<u64>(address);
  if (R_FAILED(svcQueryMemory(&info, &page, at)))
    return false;
  return (info.perm & Perm_R) != 0 && at + bytes <= info.addr + info.size;
}
}  // namespace
#endif

void LogHeapMap(const char *when) {
#if defined(__SWITCH__)
  constexpr uint32_t kClusters = 24, kStrays = 256, kSites = 128, kLowTail = 24;
  static renut::nxs::HeapCluster clusters[kClusters];
  static renut::nxs::HeapStray strays[kStrays];
  static renut::nxs::HeapStray low_tail[kLowTail];  // fnxf_xiii (2026-12-02): the lowest cluster's last blocks in use
  static renut::nxs::HeapSmallSite sites[kSites];
  renut::nxs::HeapMapResult map{};
  char *brk = static_cast<char *>(sbrk(0));
  bool walked = false;
  __malloc_lock(_REENT);
  // (the symbol is a weak reference: a libc that keeps it to itself leaves libnx's start of the heap, where newlib's
  // first chunk is unless something took memory with sbrk before the first malloc; the walk says when it is not.)
  const char *heap_base = &__malloc_sbrk_base ? __malloc_sbrk_base : fake_heap_start;
  if (heap_base && heap_base != reinterpret_cast<char *>(-1) && __malloc_av_[2]) {
    const char *first = reinterpret_cast<const char *>((reinterpret_cast<uintptr_t>(heap_base) + 15) & ~uintptr_t(15));
    map = renut::nxs::HeapWalk(first, __malloc_av_[2], fake_heap_start, uint64_t(16) << 20, clusters, kClusters,
                               strays, kStrays, low_tail, kLowTail, HeapBytesReadable);
    walked = true;
  }
  __malloc_unlock(_REENT);
  char line[640];
  if (!walked) {
    std::snprintf(line, sizeof(line), "[heapmap] %s: the heap is not set up yet", when);
    RGPU_INFO("{}", std::string(line));
    return;
  }
  std::snprintf(line, sizeof(line),
                "[heapmap] %s: %u clusters of blocks (no free block of 16 MB inside one)%s; top chunk at %s MB with "
                "%s MB free, %s MB above it not taken yet; largest free block below the top %s MB; %u blocks in "
                "use above the lowest cluster; LogHeapMap is at %lX",
                when, map.clusters, map.ok ? "" : " (THE WALK STOPPED EARLY: not a chunk)", Mb1(map.top_offset).text,
                Mb1(map.top_free).text, Mb1(fake_heap_end > brk ? uint64_t(fake_heap_end - brk) : 0).text,
                Mb1(map.largest_hole).text,
                map.strays, static_cast<unsigned long>(reinterpret_cast<uintptr_t>(&LogHeapMap)));
  RGPU_INFO("{}", std::string(line));
  for (uint32_t i = 0; i < map.clusters && i < kClusters; ++i) {
    const renut::nxs::HeapCluster &c = clusters[i];
    std::snprintf(line, sizeof(line),
                  "[heapmap] %s: cluster %u at %s MB: %s MB long, %s MB in use in %u blocks, %u free blocks inside",
                  when, i, Mb3(c.offset).text, Mb3(c.bytes).text, Mb3(c.used_bytes).text, c.used_chunks, c.free_chunks);
    RGPU_INFO("{}", std::string(line));
  }
  // Each listed block: the lowest cluster's last ones (what the pool will begin above), then those above it.
  for (uint32_t i = 0; i < map.low_tail + map.strays && i < map.low_tail + kStrays; ++i) {
    const bool low = i < map.low_tail;
    const renut::nxs::HeapStray &s = low ? low_tail[i] : strays[i - map.low_tail];
    char hex[3 * sizeof(s.head) + 1], text[sizeof(s.head) + 1];
    for (size_t k = 0; k < sizeof(s.head); ++k) {
      std::snprintf(hex + 3 * k, 4, "%02X ", s.head[k]);
      text[k] = s.head[k] >= 0x20 && s.head[k] < 0x7F ? char(s.head[k]) : '.';
    }
    text[sizeof(s.head)] = 0;
    if (s.unreadable)
      std::snprintf(text, sizeof(text), "%s", "not readable: a thread's stack");
    char made[64 + 20 * renut::nxs::kHeapSiteFrames] = "not tracked";
    uintptr_t frames[renut::nxs::kHeapSiteFrames] = {};
    uint64_t size = 0;
    if (renut::nxs::HeapSiteOf(fake_heap_start + s.offset + 16, frames, &size)) {
      int at = std::snprintf(made, sizeof(made), "asked for %llu bytes at", static_cast<unsigned long long>(size));
      for (unsigned f = 0; f < renut::nxs::kHeapSiteFrames; ++f)
        if (frames[f])
          at += std::snprintf(made + at, sizeof(made) - size_t(at), " %lX", static_cast<unsigned long>(frames[f]));
    }
    std::snprintf(line, sizeof(line), "[heapmap] %s: %s at %s MB: %llu bytes: %s|%s| %s", when,
                  low ? "the lowest cluster ends with: in use" : "in use", Mb3(s.offset).text,
                  static_cast<unsigned long long>(s.bytes), hex, text, made);
    RGPU_INFO("{}", std::string(line));
  }
  if (map.strays > kStrays) {
    std::snprintf(line, sizeof(line), "[heapmap] %s: and %u more blocks in use above the lowest cluster", when,
                  map.strays - kStrays);
    RGPU_INFO("{}", std::string(line));
  }
  uint64_t blocks = 0, bytes = 0;
  bool overflowed = false;
  const size_t found = renut::nxs::HeapSmallSurvivors(sites, kSites, &blocks, &bytes, &overflowed, /*with_large=*/true);
  if (found || overflowed) {
    std::snprintf(line, sizeof(line),
                  "[heapmap] %s: tracked blocks still in use (of every size since their tracking began, of 256 KB and "
                  "more since the start): %llu, %s KB, from %zu sites%s",
                  when, static_cast<unsigned long long>(blocks), Kb1(bytes).text, found,
                  overflowed ? " (THE TABLE FILLED: later ones are missing)" : "");
    RGPU_INFO("{}", std::string(line));
    for (size_t i = 0; i < found && i < kSites; ++i) {
      const renut::nxs::HeapSmallSite &s = sites[i];
      char where[20 * renut::nxs::kHeapSiteFrames + 1] = "";
      int at = 0;
      for (unsigned f = 0; f < renut::nxs::kHeapSiteFrames; ++f)
        if (s.frames[f])
          at += std::snprintf(where + at, sizeof(where) - size_t(at), " %lX", static_cast<unsigned long>(s.frames[f]));
      std::snprintf(line, sizeof(line), "[heapmap] %s: site %zu: %u blocks, %s KB, between %s and %s MB, at%s",
                    when, i + 1, s.count, Kb1(s.bytes).text,
                    Mb3(uint64_t(s.lowest - reinterpret_cast<uintptr_t>(fake_heap_start))).text,
                    Mb3(uint64_t(s.highest - reinterpret_cast<uintptr_t>(fake_heap_start))).text, where);
      RGPU_INFO("{}", std::string(line));
    }
  }
#else
  (void)when;
#endif
}

void MaybeReportMemory() {
  using Clock = std::chrono::steady_clock;
  const double interval = REXCVAR_GET(renut_memory_report);
  const Clock::time_point now = Clock::now();
  // fnxf_xiii (2026-10-26): the first report at the first frame, and one more whenever the heap's untouched top (what
  // sbrk can still give: one read, no walk of the heap) is 64 MB below the lowest reported, so one run shows the start
  // and every new peak, besides a report every renut_memory_report seconds. At most one every 2 s.
  static Clock::time_point last = now - std::chrono::hours(1);
  static uint64_t lowest = ~uint64_t(0);
  if (interval <= 0.0 || !REXCVAR_GET(log_diagnostics))
    return;
  uint64_t top = 0;
#if defined(__SWITCH__)
  {
    char *brk = static_cast<char *>(sbrk(0));
    top = fake_heap_end > brk ? uint64_t(fake_heap_end - brk) : 0;
  }
#endif
  const double since = std::chrono::duration<double>(now - last).count();
  const bool peak = top + (64ull << 20) < lowest && since >= 2.0;
  if (!peak && since < interval)
    return;
  last = now;
  lowest = std::min(lowest, top);

  // Outside State().mutex: the recording lock is never taken inside it.
  const CommandBufferMemory commands = CommandBufferMemoryUsage();

  auto &s = State();
  std::lock_guard lock(s.mutex);
  if (!s.host_ready)
    return;
  const ProcessMemory process = QueryProcessMemory();
  const GpuMemoryUsage gpu = QueryGpuMemory(s.device.get());
  size_t targets = 0;
  uint64_t target_bytes = 0;
  SurfaceMemoryLocked(targets, target_bytes);
  const TextureMemory textures = TextureMemoryLocked();
  const StreamCacheMemory streams = StreamCacheMemoryLocked();
  const PipelineCounts pipelines = PipelineCountsLocked();
  uint64_t uploads = 0, memexport = 0, readback = 0;
  for (uint32_t i = 0; i < kFramesInFlight; ++i) {
    uploads += s.uploads[i].Bytes();
    memexport += s.memexport_capacity[i] + s.memexport_scratch_capacity[i] +
                 s.exported_streams_capacity[i] + s.gpu_fetch_data_capacity[i];
    readback += s.memexport_readback_capacity[i];
  }

  RGPU_INFO("Memory: process {:.0f} MB private, {:.0f} MB resident; GPU {} (local {:.0f}/{:.0f} "
            "MB, shared {:.0f}/{:.0f} MB)",
            Mb(process.private_bytes), Mb(process.resident_bytes), gpu.valid ? "used/budget" : "n/a",
            Mb(gpu.local_used), Mb(gpu.local_budget), Mb(gpu.shared_used), Mb(gpu.shared_budget));
#if defined(__SWITCH__)
  // fnxf_xiii (2026-10-17): the Switch's malloc heap is fixed (__nx_heap_size, or the loader's), the guest's memory in
  // it: what the process line above cannot show there. GPU memory is not in it.
  {
    const struct mallinfo mi = mallinfo();
    const size_t heap = envHasHeapOverride() ? size_t(envGetHeapOverrideSize()) : __nx_heap_size;
    // fnxf_xiii (2026-10-26): what is left, and of it the room for a large block (HeapRoomBytes: the GPU budget's).
    RGPU_INFO("Memory: heap {:.0f} MB in use of {:.0f} MB, {:.0f} MB free ({:.0f} MB of it room for large blocks; "
              "{:.0f} MB taken from it so far, {:.0f} MB of that free in {} pieces)",
              Mb(mi.uordblks), Mb(heap), Mb(heap > mi.uordblks ? heap - mi.uordblks : 0), Mb(HeapRoomBytes()),
              Mb(mi.arena), Mb(mi.fordblks), size_t(mi.ordblks));
    // fnxf_xiii (2026-10-26): the heap's two big users: the game's memory and the GPU's (deko3d: its images, buffers,
    // shader code and command memory in use; its reserved image heap and buffer arena come on top).
#if defined(PLUME_DEKO3D)
    const plume::Deko3DStats &st = plume::GetDeko3DStats();
    if (IsDeko3D())
      RGPU_INFO("Memory: GPU {}", static_cast<plume::Deko3DDevice *>(s.device.get())->blockCensus());
    RGPU_INFO("Memory: heap users: guest memory {:.0f} MB in {} chunks; GPU {:.0f} MB in use (images {:.0f}, buffers "
              "{:.0f}, code {:.0f}, commands {:.0f})",
              Mb(RexGmCommittedBytes()), RexGmChunkCount(),
              Mb(st.imageBytes + st.bufferBytes + st.codeBytes + st.commandBytes), Mb(st.imageBytes),
              Mb(st.bufferBytes), Mb(st.codeBytes), Mb(st.commandBytes));
#endif
    // fnxf_xiii (2026-10-26): the guest threads' host stacks (xthread.cpp kGuestHostStackBytes each): how deep each
    // went so far, deepest first, for choosing that size.
    {
      size_t used[128], sizes[128];
      const size_t n = RexSwitchStackDepths(used, sizes, 128);
      if (n) {
        std::sort(used, used + n, std::greater<size_t>());
        uint64_t total = 0;
        for (size_t i = 0; i < n; ++i)
          total += sizes[i];
        std::string depths;
        for (size_t i = 0; i < n; ++i)
          depths += (i ? ", " : "") + std::to_string((used[i] + 1023) >> 10);
        RGPU_INFO("Memory: host stacks: {} guest threads, {:.0f} MB in all; deepest reached (KB): {}", n, Mb(total),
                  depths);
      }
    }
    // fnxf_xiii (2026-10-26): every live heap block of 256 KB or more by where it was allocated (its stack's first
    // frames, named from <nro>.sym), and what is left: the small blocks.
    {
      unsigned n = 0;
      const uint64_t big = renut::nxs::HeapSitesReport(
          [](uint64_t bytes, uint32_t count, const uintptr_t *frames, void *arg) {
            std::string where;
            for (unsigned i = 0; i < renut::nxs::kHeapSiteFrames; ++i)
              if (frames[i])
                where += (where.empty() ? "" : " <- ") + SymbolName(frames[i]);
            RGPU_INFO("Memory: heap site {}: {:.1f} MB in {} blocks: {}", ++*static_cast<unsigned *>(arg),
                      Mb(bytes), count, where);
          },
          &n, 40);
      // fnxf_xiii (2026-11-30): the common pool is one block that is not among the sites (2026-12-01: made by
      // PoolStart, which keeps it out of them): named apart (what it holds is the "common pool" line's), not left
      // among the smaller blocks.
      const uint64_t pool_bytes = uint64_t(renut::nxs::GetPoolStats().pieces) << 26;
      const uint64_t rest = mi.uordblks > big ? mi.uordblks - big : 0;
      RGPU_INFO("Memory: heap blocks of 256 KB and more {:.0f} MB (made since the start; the sites above), the common "
                "pool {:.0f} MB, the rest {:.0f} MB (smaller blocks)",
                Mb(big), Mb(pool_bytes), Mb(rest > pool_bytes ? rest - pool_bytes : 0));
    }
  }
#endif
  RGPU_INFO("Memory: GPU: {} render targets {:.0f} MB (x{:.3g} scale), {} textures {:.0f} MB (of "
            "which {} resolve targets {:.0f} MB), memexport {:.0f} MB",
            targets, Mb(target_bytes), ResolutionScale().Factor(), textures.textures, Mb(textures.bytes),
            textures.resolve_targets, Mb(textures.resolve_bytes), Mb(memexport));
  {
    // fnxf_xiii (2026-11-29): the shared region (nx_shaders/thread_alloc.h).
    const renut::nxs::SmallRegionStats small = renut::nxs::GetSmallRegionStats();
    if (small.bytes)
      RGPU_INFO("Memory: shared region (small blocks, pipelines built ahead) {:.0f} of {:.0f} MB in use (at most {:.0f}; largest free piece {:.0f} MB), "
                "{} allocations left to the heap when it was full",
                Mb(small.used), Mb(small.bytes), Mb(small.peak), Mb(small.largest_free), small.fallbacks);
    // fnxf_xiii (2026-11-30): the common pool the region's pieces come from (nx_shaders/thread_alloc.h).
    const renut::nxs::PoolStats pool = renut::nxs::GetPoolStats();
    if (pool.pieces)
      RGPU_INFO("Memory: common pool {} pieces of 64 MB: {} free (fewest so far {}), shared region {}, image heap {}, "
                "blocks {} (buffers, shader code, compiler chunks: {:.0f} MB in them, at most {:.0f}); {} pieces taken so far",
                pool.pieces, pool.free, pool.fewest_free, pool.region, pool.images, pool.blocks, Mb(pool.block_bytes),
                Mb(pool.block_peak_bytes), pool.takes);
  }
  RGPU_INFO("Memory: host: upload rings {:.0f} MB, stream cache {:.0f} MB in a {:.0f} MB pool "
            "({} streams, {} index ranges), memexport readback {:.0f} MB, command buffers "
            "{:.0f} MB in {} ({} live) + {:.0f} MB in {} spare, shader cache {:.0f} MB, "
            "pipelines {} built + {} prebuilt unused (of {} listed, {} waiting for their shaders)",
            Mb(uploads), Mb(streams.cached_bytes), Mb(streams.pool_bytes), streams.streams,
            streams.index_ranges, Mb(readback), Mb(commands.recorded_bytes), commands.recorded,
            commands.live, Mb(commands.spare_bytes), commands.spare, Mb(ShaderCacheHostBytes()),
            pipelines.built, pipelines.prebuilt_unused, pipelines.listed, pipelines.waiting);
}

} // namespace renut::gpu
