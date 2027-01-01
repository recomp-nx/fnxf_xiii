// fnxf_xiii (2026-12-02, diagnostic): a walk over newlib's heap, to see what a shader pre-pass leaves in the middle of
// it (session 142: after a 27 s pre-pass and everything it built closed, the largest free block beside the pool was
// 476 MB against 1,159 MB at a start with nothing to compile; no block of 256 KB or more differed).
// newlib's malloc is Doug Lea's 2.6.4: chunks one after another from the heap's first chunk to its top chunk; a
// chunk's second word is its size (bits 0 and 1 are flags), and bit 0 of the NEXT chunk's size word says whether the
// chunk is in use. The walk groups the chunks into clusters: a free chunk of 'gap' bytes or more ends one. The lowest
// cluster is what the start made; the blocks in use in the others are what stayed further up.
// Only reads; the caller holds newlib's malloc lock.
// fnxf_xiii (2026-12-02): and the lowest cluster's own last blocks in use ('low_tail', lowest address first): what
// it ends with is where the common pool begins (session 145: 78 MB long with 17 MB in use, ended by the language
// pack's blocks, read while the pre-pass's tables were loaded around them).
// fnxf_xiii (2026-12-02, session 146's crash): a block's bytes are read only where 'readable' says so. A thread's
// stack is a heap block that libnx maps elsewhere while the thread lives (svcMapMemory), and the heap's own pages of
// it then have no access: reading the first bytes of every block in use in the lowest cluster (the list above,
// which filled each ring entry as the walk passed it) faulted on one of 144 KB. The chunks' own headers lie outside
// such a block's pages and are always readable. The list's bytes are now read after the walk, for the entries
// that stay.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace renut::nxs {

struct HeapCluster {
  uint64_t offset, bytes;  // from the heap's start; its first chunk to the end of its last
  uint64_t used_bytes;
  uint32_t used_chunks, free_chunks;
};
struct HeapStray {
  uint64_t offset, bytes;  // the chunk: 16 bytes of header, then the block
  uint8_t head[32];        // the block's first bytes (zeros when they could not be read)
  bool unreadable;         // 'readable' refused them (a living thread's stack)
};
struct HeapMapResult {
  uint32_t clusters, strays;      // found (more than were stored, when the arrays are full)
  uint32_t low_tail;              // stored in 'low_tail': the lowest cluster's last blocks in use
  uint64_t top_offset, top_free;  // the top chunk
  uint64_t largest_hole;          // the largest free chunk below the top
  bool ok;                        // the walk ended exactly at the top chunk
};

inline HeapMapResult HeapWalk(const void *first, const void *top, const void *heap_start, uint64_t gap,
                              HeapCluster *clusters, uint32_t max_clusters, HeapStray *strays, uint32_t max_strays,
                              HeapStray *low_tail = nullptr, uint32_t max_low_tail = 0,
                              bool (*readable)(const void *address, size_t bytes) = nullptr) {
  struct Chunk {
    size_t prev_size, size;
  };
  HeapMapResult r{};
  const char *p = static_cast<const char *>(first);
  const char *const t = static_cast<const char *>(top);
  const char *const h = static_cast<const char *>(heap_start);
  HeapCluster cur{};
  bool open = false;
  uint64_t low_seen = 0;  // blocks in use in the lowest cluster so far ('low_tail' is a ring until the walk ends)
  auto note = [&](HeapStray &s, const char *chunk, size_t size) {  // where it is: no byte of the block touched
    s.offset = uint64_t(chunk - h);
    s.bytes = size;
    s.unreadable = false;
    std::memset(s.head, 0, sizeof(s.head));
  };
  auto read = [&](HeapStray &s) {  // its first bytes, where they can be read
    const char *block = h + s.offset + 16;
    const size_t n = s.bytes - 16 < sizeof(s.head) ? size_t(s.bytes - 16) : sizeof(s.head);
    if (readable && !readable(block, n))
      s.unreadable = true;
    else
      std::memcpy(s.head, block, n);
  };
  auto close = [&] {
    if (!open)
      return;
    if (r.clusters < max_clusters)
      clusters[r.clusters] = cur;
    ++r.clusters;
    open = false;
  };
  while (p < t) {
    const size_t size = reinterpret_cast<const Chunk *>(p)->size & ~size_t(3);
    if (size < 32 || (size & 15) || size > size_t(t - p))
      break;  // not a chunk: the walk stops (ok stays false)
    const bool used = (reinterpret_cast<const Chunk *>(p + size)->size & 1) != 0;
    if (!used && size >= gap) {
      close();
      if (size > r.largest_hole)
        r.largest_hole = size;
    }
    else {
      if (!open) {
        cur = HeapCluster{};
        cur.offset = uint64_t(p - h);
        open = true;
      }
      cur.bytes = uint64_t(p + size - h) - cur.offset;
      if (used) {
        cur.used_bytes += size;
        ++cur.used_chunks;
        if (r.clusters > 0) {  // above the lowest cluster
          if (r.strays < max_strays) {
            note(strays[r.strays], p, size);
            read(strays[r.strays]);
          }
          ++r.strays;
        }
        else if (max_low_tail) {
          note(low_tail[low_seen % max_low_tail], p, size);
          ++low_seen;
        }
      }
      else {
        ++cur.free_chunks;
        if (size > r.largest_hole)
          r.largest_hole = size;
      }
    }
    p += size;
  }
  close();
  if (max_low_tail) {
    r.low_tail = uint32_t(low_seen < max_low_tail ? low_seen : max_low_tail);
    if (low_seen > max_low_tail)  // the ring's oldest first
      std::rotate(low_tail, low_tail + low_seen % max_low_tail, low_tail + max_low_tail);
    for (uint32_t i = 0; i < r.low_tail; ++i)
      read(low_tail[i]);
  }
  r.ok = p == t;
  r.top_offset = uint64_t(t - h);
  r.top_free = reinterpret_cast<const Chunk *>(t)->size & ~size_t(3);
  return r;
}

}  // namespace renut::nxs
