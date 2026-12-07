/**
 * @file    gpu/frame_ring.cpp
 * @brief   The kNumFrames command list ring: opening a list on the recording
 *          slot, retiring resources against it, and advancing past its fence.
 *
 * @copyright Copyright (c) 2026 Tom Clay <tomc@tctechstuff.com>
 *            All rights reserved.
 * @license   BSD 3-Clause License
 *            See LICENSE file in the project root for full license text.
 */
#include "gpu/frame.h"

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <vector>

#include <plume_render_interface.h>
#if defined(REBLUE_D3D12)
#include <plume_d3d12.h>
#endif

#include "gpu/gpu_profiling.h"

#include "core/logging.h"
#include "gpu/constant_buffers.h"
#include "gpu/guest_release.h"
#include "gpu/host_resource_heap.h"
#include "gpu/native_texture_mirror.h"
#include "gpu/physical_buffers.h"
#include "gpu/surface_registry.h"
#include "gpu/upscale.h"

namespace mgrn::gpu {

void BeginCommandList(VideoState &s) {
  if (s.command_list_open)
    return;
  if (s.shutting_down.load(std::memory_order_acquire))
    return;
  if (!s.pipeline_layout)
    return;
  const u32 cur = s.frame.load(std::memory_order_relaxed);
  s.command_list = (s.split_list_active ? s.split_lists[cur] : s.command_lists[cur]).get();
  s.draw_framebuffer_bound = false;
  s.last_resolved_dst = nullptr;
  s.command_list->begin();
  if (!s.null_texture_barriers_submitted) {
    plume::RenderTextureBarrier barriers[kNullTextureDescriptorCount];
    for (u32 i = 0; i < kNullTextureDescriptorCount; ++i) {
      barriers[i] = plume::RenderTextureBarrier(
          s.null_textures[i].get(), plume::RenderTextureLayout::SHADER_READ);
    }
    s.command_list->barriers(plume::RenderBarrierStage::NONE, barriers,
                             kNullTextureDescriptorCount);
    s.null_texture_barriers_submitted = true;
  }
  s.command_list->setGraphicsPipelineLayout(s.pipeline_layout.get());
  s.command_list->setGraphicsDescriptorSet(s.texture_descriptor_set.get(), 0);
  s.command_list->setGraphicsDescriptorSet(s.texture_descriptor_set.get(), 1);
  s.command_list->setGraphicsDescriptorSet(s.texture_descriptor_set.get(), 2);
  s.command_list->setGraphicsDescriptorSet(s.sampler_descriptor_set.get(), 3);
  s.command_list_open = true;
  s.dirtyStates.vertexStreamFirst = 0;
  s.dirtyStates.vertexStreamLast = 15;
  s.dirtyStates.indices = true;
  s.dirtyStates.pipelineState = true;
  s.dirtyStates.vertexShaderConstants = true;
  s.dirtyStates.pixelShaderConstants = true;
  s.current_pso = nullptr;
  InvalidateSharedBinding();
#if defined(REXGLUE_ENABLE_PROFILING) && defined(REBLUE_D3D12)
  SetGPUProfilerCommandList(
      static_cast<plume::D3D12CommandList *>(s.command_list)->d3d);
#endif
}

void Video::OpenCommandList() {
  auto &s = state();
  std::lock_guard lock(s.mutex);
  BeginCommandList(s);
}

void Video::OpenCommandListLocked() { BeginCommandList(state()); }

plume::RenderCommandList *Video::CommandList() {
  return state().command_list;
}

u32 Video::CurrentFrameSlot() {
  return state().frame.load(std::memory_order_relaxed);
}

u32 Video::RetireSlot(const char *what) {
  auto &s = state();
  const u32 slot = s.frame.load(std::memory_order_acquire);
  if (static_cast<i32>(slot) != s.reclaiming_slot.load(std::memory_order_acquire)) return slot;
  // The slot is being reclaimed: its fence covers only an older frame, while
  // the frame just submitted (the previous slot) may still read this object.
  // Park it there, so it is freed only after that frame's fence.
  static std::atomic<u32> s_hits{0};
  const u32 n = s_hits.fetch_add(1, std::memory_order_relaxed);
  if (n < 4)
    MGRN_DEBUG("[retire-race] #{} {} moved from slot {} to the submitted frame's slot", n, what,
               slot);
  return (slot + kNumFrames - 1) % kNumFrames;
}

namespace {

constexpr size_t kTextureFreesPerDrain = 24;
constexpr size_t kTextureBacklogFlushAll = 512;

void DrainTextureBacklog(VideoState &s) {
  std::vector<std::unique_ptr<plume::RenderTexture>> batch;
  {
    std::lock_guard lock(s.mutex);
    const size_t pending = s.texture_free_backlog.size();
    if (!pending)
      return;
    if (pending > kTextureBacklogFlushAll) {
      static std::atomic<u32> s_logged{0};
      if (s_logged.fetch_add(1, std::memory_order_relaxed) < 8) {
        MGRN_WARN("texture free backlog reached {}, flushing it in one drain",
                pending);
      }
    }
    const size_t take =
        pending > kTextureBacklogFlushAll
            ? pending
            : (pending < kTextureFreesPerDrain ? pending
                                               : kTextureFreesPerDrain);
    batch.reserve(take);
    for (size_t i = 0; i < take; ++i) {
      batch.push_back(std::move(s.texture_free_backlog[i]));
    }
    const auto first = s.texture_free_backlog.begin();
    s.texture_free_backlog.erase(
        first, first + static_cast<std::ptrdiff_t>(take));
  }
  MGRN_CPU_ZONE("DrainTextureBacklog");
  batch.clear();
}

} // namespace

void DrainSlot(VideoState &s, u32 slot) {
  {
    std::lock_guard lock(s.mutex);
    s.texture_view_graveyard[slot].clear();
    for (auto &tex : s.texture_graveyard[slot])
      s.texture_free_backlog.push_back(std::move(tex));
    s.texture_graveyard[slot].clear();
    s.buffer_graveyard[slot].clear();
    DrainDescriptorSlotsLocked(s, slot);
    s.reclaiming_slot.store(-1, std::memory_order_relaxed);
  }
  DrainTextureBacklog(s);
  SurfaceRegistry::Tick();
  {
    MGRN_CPU_ZONE("DrainGuestReleases");
    DrainRetiredGuestResources(slot);
  }
  {
    MGRN_CPU_ZONE("DrainNativeMirrors");
    DrainEvictedNativeTextures(slot);
  }
  {
    MGRN_CPU_ZONE("DrainPhysGraveyard");
    DrainBufferGraveyard(slot);
  }
}

void AdvanceAndWaitReused(VideoState &s) {
  upscale::EndFrameLocked(s);
  const u32 slot = s.next_frame;
  // Release order: a reader that sees the new frame also sees it reclaiming.
  s.reclaiming_slot.store(static_cast<i32>(slot), std::memory_order_release);
  s.frame.store(slot, std::memory_order_release);
  s.next_frame = (slot + 1) % kNumFrames;
  s.split_list_active = false;
  s.command_list = s.command_lists[slot].get();
  if (s.command_list_submitted[slot]) {
    s.queue->waitForCommandFence(s.fences[slot].get());
    s.command_list_submitted[slot] = false;
#if defined(REXGLUE_ENABLE_PROFILING) && defined(REBLUE_D3D12)
    if (auto *ctx = GpuProfilerCtx()) {
      TracyD3D12NewFrame(ctx);
      TracyD3D12Collect(ctx);
    }
#endif
  }
  ResetFrame(slot);
}

void SubmitFrameListLocked(VideoState &s, plume::RenderCommandSemaphore **waits,
                           u32 wait_count, plume::RenderCommandSemaphore **signals,
                           u32 signal_count) {
  const u32 cur = s.frame.load(std::memory_order_relaxed);
  s.command_list->end();
  s.command_list_open = false;
  const plume::RenderCommandList *lists[] = {s.command_list};
  // On one queue the fence also covers the split's first half, submitted
  // earlier.
  s.queue->executeCommandLists(lists, 1, waits, wait_count, signals, signal_count,
                               s.fences[cur].get());
  s.command_list_submitted[cur] = true;
  s.split_list_active = false;
}

void SubmitOpenListLocked(VideoState &s) {
  if (!s.command_list_open)
    return;
  SubmitFrameListLocked(s, nullptr, 0, nullptr, 0);
}

bool SubmitSplitLocked(VideoState &s) {
  // Only split when the second list is sure to open: the first half has no
  // fence of its own, so the frame must still end in a fenced submission.
  if (!s.command_list_open || s.split_list_active || !s.pipeline_layout ||
      s.shutting_down.load(std::memory_order_acquire))
    return false;
  const u32 cur = s.frame.load(std::memory_order_relaxed);
  if (!s.split_lists[cur]) {
    s.split_lists[cur] = s.queue->createCommandList();
    if (!s.split_lists[cur])
      return false;
  }
  s.command_list->end();
  s.command_list_open = false;
  const plume::RenderCommandList *lists[] = {s.command_list};
  s.queue->executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, nullptr);
  s.split_list_active = true;
  return true;
}

} // namespace mgrn::gpu
