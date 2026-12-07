// Native renderer: freeing host copies when the game frees a D3D object.
//
// The game's D3D runtime frees every resource through D3DResource_Destroy
// (reached from D3DResource_Release when the count drops to 0). Its hook calls
// OnGuestResourceDestroyed before the guest frees the memory. The host object
// is detached from the guest address at once, so the game can reuse the
// address straight away, and deleted later:
//   textures      after the fence of the frame they retired in (then parked
//                 for the other in-flight frame, like every texture teardown)
//   surfaces      handed back to the surface pool
//   shaders/decls after a grace period of frames, and only once no queued or
//                 running pipeline build points at them
//   buffers       their bridge is dropped and the idle sweep frees them
#pragma once

#include <cstddef>

#include <rex/types.h>

namespace mgrn::gpu {

// Guest thread, inside the D3DResource_Destroy hook, before the guest frees
// the object. guest_type is the D3D common type (Common & 0xF), logged only:
// what is freed follows the host object's own type.
// Returns true when a host copy was found at guest_va.
bool OnGuestResourceDestroyed(u32 guest_va, u32 guest_type);

// Render thread, after the fence of frame slot 'slot' signalled.
void DrainRetiredGuestResources(u32 slot);

struct GuestReleaseStats {
  u64 destroys = 0;  // D3DResource_Destroy calls seen
  u64 destroys_by_type[16] = {};
  u64 textures_freed = 0;
  u64 surfaces_returned = 0;
  u64 shaders_freed = 0;
  u64 decls_freed = 0;
  u64 mirrors_evicted = 0;
  u64 buffers_forgotten = 0;
  size_t waiting = 0;  // shaders/decls retired but not freed yet
};
GuestReleaseStats GetGuestReleaseStats();

}  // namespace mgrn::gpu
