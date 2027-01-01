/**
 * @file    gpu/backend/memory_report.h
 * @brief   Periodic log line of where reNut's memory goes.
 *
 * The process's memory (private and resident), the GPU's (local and shared,
 * from the backend) and the renderer's own pools: render targets, textures,
 * upload rings, the vertex stream cache, memexport buffers, recorded command
 * buffers, pipelines and the shader cache. Every renut_memory_report seconds.
 */
#pragma once

namespace renut::gpu {

// Once per guest Swap on the render thread, without State().mutex held (the
// command buffer lock is never taken inside it).
void MaybeReportMemory();

// fnxf_xiii (2026-10-26): the Switch heap's room for a large block: the free space at its top that malloc holds
// (newlib's top chunk) and what sbrk can still give it (holes freed lower down are left out: a 64 MB image chunk may
// not fit one). 0 elsewhere. For the deko3d GPU memory budget (backend.cpp QueryGpuMemory) and the memory report.
unsigned long long HeapRoomBytes();

// fnxf_xiii (2026-12-02, diagnostic: what a shader pre-pass leaves in the heap): newlib's heap as it is now, into the
// log as "[heapmap] <when>: ..." lines: its clusters of blocks, the blocks in use above the lowest cluster (their
// first bytes, and where they were allocated when the small blocks are tracked: nx_shaders/thread_alloc.h
// HeapSitesTrackSmall), and those tracked blocks by site. Nothing off the console.
void LogHeapMap(const char *when);

} // namespace renut::gpu
