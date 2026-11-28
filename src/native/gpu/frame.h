/**
 * @file    gpu/frame.h
 * @brief   Shared by the TUs that record one frame: the command list ring,
 *          the draw path, the EDRAM resolve emulation, and present.
 *
 * @copyright Copyright (c) 2026 Tom Clay <tomc@tctechstuff.com>
 *            All rights reserved.
 * @license   BSD 3-Clause License
 *            See LICENSE file in the project root for full license text.
 */
#pragma once

#include <rex/types.h>

#include <plume_render_interface.h>

#include "gpu/device.h"

namespace mgrn::gpu {

void BeginCommandList(VideoState &s);

void DrainSlot(VideoState &s, u32 slot);

void AdvanceAndWaitReused(VideoState &s);

void SubmitOpenListLocked(VideoState &s);

// Submits the open list without a fence and makes the next BeginCommandList
// open the slot's split list, so work outside the plume queue (MetalFX) can
// run between the two halves of a frame. False if nothing was open or the
// frame is already split.
bool SubmitSplitLocked(VideoState &s);

// Ends and submits the open list with the slot's fence and the given
// semaphores, ending any split.
void SubmitFrameListLocked(VideoState &s, plume::RenderCommandSemaphore **waits,
                           u32 wait_count, plume::RenderCommandSemaphore **signals,
                           u32 signal_count);

void ResolveEffectiveTargets(VideoState &s, GuestTexture *&rt,
                             GuestTexture *&ds);

plume::RenderFramebuffer *GetFramebuffer(VideoState &s, GuestTexture *rt,
                                         GuestTexture *ds);

bool CopySurfaceToTextureLocked(VideoState &s, GuestTexture *src,
                                GuestTexture *dst, const char *reason,
                                const plume::RenderRect *depth_rect = nullptr,
                                i32 dest_x = 0, i32 dest_y = 0);
bool MaterializeOutboundLocked(VideoState &s, GuestTexture *source,
                               bool aliasable_only = false);
void MaterializeInboundLocked(VideoState &s, GuestTexture *dst);
void DetachSourceSurfaceLocked(VideoState &s, GuestTexture *texture);
bool FullscreenChainClassLocked(const VideoState &s, const GuestTexture *t);

extern Video::OverlayDrawHook g_overlay_draw_hook;

// Invokes g_overlay_draw_hook (if set) with s.mutex held by the caller, marking
// this thread so LockUnlessInOverlayHook does not re-lock it.
void RunOverlayDrawHookLocked(plume::RenderCommandList *cmd,
                              plume::RenderFramebuffer *fb, u32 width,
                              u32 height);

} // namespace mgrn::gpu
