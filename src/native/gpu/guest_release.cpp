// Native renderer: freeing host copies when the game frees a D3D object.
// See guest_release.h.
#include "gpu/guest_release.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "core/logging.h"
#include "gpu/device.h"
#include "gpu/host_resource_heap.h"
#include "gpu/native_texture_mirror.h"
#include "gpu/physical_buffers.h"
#include "gpu/pipeline/pso_precache.h"
#include "gpu/resources.h"
#include "gpu/vertex_declaration.h"

namespace mgrn::gpu {

namespace {

// Drains a retired shader or declaration waits before it may be freed: more
// than the frames in flight, so nothing recorded or recording still uses it.
constexpr u32 kShaderGraceDrains = 8;
// Drains between release log lines (about 10 s at 60 fps).
constexpr u32 kLogEveryDrains = 600;
constexpr u32 kGuestTypeMask = 0xF;

struct RetiredShaderObject {
  void* host = nullptr;
  ResourceType type = ResourceType::VertexShader;
  u32 age = 0;
};

std::mutex g_mutex;
std::vector<GuestTexture*> g_textures[kNumFrames];
std::vector<RetiredShaderObject> g_shader_objects;

std::atomic<u64> g_destroys{0};
std::atomic<u64> g_destroys_by_type[16];
std::atomic<u64> g_textures_freed{0};
std::atomic<u64> g_surfaces_returned{0};
std::atomic<u64> g_shaders_freed{0};
std::atomic<u64> g_decls_freed{0};
std::atomic<u64> g_mirrors_evicted{0};
std::atomic<u64> g_buffers_forgotten{0};
u32 g_drains_since_log = 0;     // render thread only
size_t g_logged_signature = 0;  // render thread only

void RetireTexture(GuestTexture* texture) {
  texture->pendingDestroy = true;
  std::lock_guard lock(g_mutex);
  g_textures[Video::RetireSlot("guest texture")].push_back(texture);
}

void RetireSurface(GuestTexture* surface) {
  if (!surface->registered) {
    RetireTexture(surface);
    return;
  }
  // Pool-owned: the pool recycles or retires it once nothing holds it.
  surface->x360.as_surface.resource.ReferenceCount = 0u;
  g_surfaces_returned.fetch_add(1, std::memory_order_relaxed);
}

void RetireShaderObject(void* host, ResourceType type) {
  if (type == ResourceType::VertexDeclaration)
    ForgetVertexDeclaration(static_cast<GuestVertexDeclaration*>(host));
  else
    ForgetGuestShader(static_cast<GuestShader*>(host));
  Video::ForgetBoundShaderObject(host);
  std::lock_guard lock(g_mutex);
  g_shader_objects.push_back({host, type, 0});
}

void FreeShaderObject(const RetiredShaderObject& dead) {
  if (dead.type == ResourceType::VertexDeclaration) {
    HostResourceHeap::Free(static_cast<GuestVertexDeclaration*>(dead.host));
    g_decls_freed.fetch_add(1, std::memory_order_relaxed);
  } else {
    HostResourceHeap::Free(static_cast<GuestShader*>(dead.host));
    g_shaders_freed.fetch_add(1, std::memory_order_relaxed);
  }
}

void FreeTextures(u32 slot) {
  std::vector<GuestTexture*> dead;
  {
    std::lock_guard lock(g_mutex);
    dead.swap(g_textures[slot]);
  }
  for (GuestTexture* texture : dead) {
    Video::NotifyTextureDestroyed(texture);
    // Only this slot's fence was awaited; the other in-flight frame may still
    // read the image, so its GPU objects are parked rather than freed.
    ParkTextureGPUObjects(texture);
    HostResourceHeap::Free(texture);
  }
  g_textures_freed.fetch_add(dead.size(), std::memory_order_relaxed);
}

void FreeAgedShaderObjects() {
  std::vector<RetiredShaderObject> ready;
  {
    std::lock_guard lock(g_mutex);
    for (auto& object : g_shader_objects) ++object.age;
    auto keep = std::stable_partition(
        g_shader_objects.begin(), g_shader_objects.end(),
        [](const RetiredShaderObject& o) { return o.age < kShaderGraceDrains; });
    ready.assign(keep, g_shader_objects.end());
    g_shader_objects.erase(keep, g_shader_objects.end());
  }
  std::vector<RetiredShaderObject> still_used;
  for (const auto& object : ready) {
    if (PrecacheReferences(object.host))
      still_used.push_back(object);
    else
      FreeShaderObject(object);
  }
  if (still_used.empty()) return;
  std::lock_guard lock(g_mutex);
  g_shader_objects.insert(g_shader_objects.end(), still_used.begin(), still_used.end());
}

void LogIfChanged() {
  if (++g_drains_since_log < kLogEveryDrains) return;
  g_drains_since_log = 0;
  const size_t live_host = HostResourceHeap::Count();
  const size_t live_mirrors = NativeMirrorCount();
  const size_t live_buffers = PhysicalBufferCount();
  const size_t signature = size_t(g_destroys.load(std::memory_order_relaxed)) * 1000003u ^
                           live_host * 10007u ^ live_mirrors * 101u ^ live_buffers;
  if (signature == g_logged_signature) return;
  g_logged_signature = signature;
  const GuestReleaseStats st = GetGuestReleaseStats();
  MGRN_INFO(
      "[gpu-release] destroys={} (vb={} ib={} tex={} surf={} decl={} vs={} ps={}) "
      "freed tex={} surf={} vs/ps={} decl={} mirrors={} buffers={} waiting={} | "
      "live host={} mirrors={} buffers={}",
      st.destroys, st.destroys_by_type[1], st.destroys_by_type[2], st.destroys_by_type[3],
      st.destroys_by_type[4], st.destroys_by_type[5], st.destroys_by_type[6],
      st.destroys_by_type[7], st.textures_freed, st.surfaces_returned, st.shaders_freed,
      st.decls_freed, st.mirrors_evicted, st.buffers_forgotten, st.waiting, live_host, live_mirrors,
      live_buffers);
}

}  // namespace

bool OnGuestResourceDestroyed(u32 guest_va, u32 guest_type) {
  if (!guest_va) return false;
  g_destroys.fetch_add(1, std::memory_order_relaxed);
  g_destroys_by_type[guest_type & kGuestTypeMask].fetch_add(1, std::memory_order_relaxed);

  bool found = false;
  if (EvictNativeTexture(guest_va)) {
    g_mirrors_evicted.fetch_add(1, std::memory_order_relaxed);
    found = true;
  }
  if (ForgetPhysicalBufferStruct(guest_va)) {
    g_buffers_forgotten.fetch_add(1, std::memory_order_relaxed);
    found = true;
  }
  ResourceType type{};
  void* host = nullptr;
  if (!HostResourceHeap::Take(guest_va, &type, &host) || !host) return found;
  switch (type) {
    case ResourceType::Texture:
    case ResourceType::VolumeTexture: RetireTexture(static_cast<GuestTexture*>(host)); break;
    case ResourceType::RenderTarget:
    case ResourceType::DepthStencil: RetireSurface(static_cast<GuestTexture*>(host)); break;
    case ResourceType::VertexShader:
    case ResourceType::PixelShader:
    case ResourceType::VertexDeclaration: RetireShaderObject(host, type); break;
    case ResourceType::VertexBuffer:
    case ResourceType::IndexBuffer:
      // Buffers live in the physical buffer registry, never attached here.
      break;
  }
  return true;
}

void DrainRetiredGuestResources(u32 slot) {
  FreeTextures(slot % kNumFrames);
  FreeAgedShaderObjects();
  LogIfChanged();
}

GuestReleaseStats GetGuestReleaseStats() {
  GuestReleaseStats st;
  st.destroys = g_destroys.load(std::memory_order_relaxed);
  for (size_t i = 0; i < 16; ++i)
    st.destroys_by_type[i] = g_destroys_by_type[i].load(std::memory_order_relaxed);
  st.textures_freed = g_textures_freed.load(std::memory_order_relaxed);
  st.surfaces_returned = g_surfaces_returned.load(std::memory_order_relaxed);
  st.shaders_freed = g_shaders_freed.load(std::memory_order_relaxed);
  st.decls_freed = g_decls_freed.load(std::memory_order_relaxed);
  st.mirrors_evicted = g_mirrors_evicted.load(std::memory_order_relaxed);
  st.buffers_forgotten = g_buffers_forgotten.load(std::memory_order_relaxed);
  std::lock_guard lock(g_mutex);
  st.waiting = g_shader_objects.size();
  return st;
}

}  // namespace mgrn::gpu
