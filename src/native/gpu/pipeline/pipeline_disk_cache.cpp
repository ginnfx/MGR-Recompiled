/**
 * @file    gpu/pipeline/pipeline_disk_cache.cpp
 * @brief   Loads and saves the driver pipeline cache. On MoltenVK the cache
 *          holds each pipeline's converted Metal shaders, so a later run skips
 *          the SPIR-V to MSL step and Metal's own cache serves the compile.
 */
#include "gpu/pipeline/pipeline_disk_cache.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

#include <plume_render_interface.h>

#include "core/logging.h"
#include "core/threading.h"
#include "gpu/device.h"
#include "gpu/pipeline/pipeline_disk_format.h"

namespace mgrn::gpu {

namespace {

constexpr const char* kFileName = "pipelines.bin";
// Pipelines arrive in bursts at loads; a save after each burst keeps a crash or
// a forced quit from losing more than this much work.
constexpr auto kSaveInterval = std::chrono::seconds(15);
// A larger file is not one this renderer wrote (MGR's set is a few MB).
constexpr std::uintmax_t kMaxFileSize = 512ull << 20;

std::mutex g_mutex;  // guards the fields below and serializes file writes
plume::RenderDevice* g_device = nullptr;
std::filesystem::path g_path;
uint64_t g_savedBuilds = 0;

std::atomic<uint64_t> g_builds{0};
std::atomic<bool> g_loaded{false};
std::once_flag g_saverOnce;

std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::error_code ec;
  const std::uintmax_t size = std::filesystem::file_size(path, ec);
  if (ec || size == 0 || size > kMaxFileSize) return {};
  std::vector<uint8_t> data(static_cast<size_t>(size));
  std::ifstream f(path, std::ios::binary);
  if (!f.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())))
    return {};
  return data;
}

// Atomic replace, so a quit during the write leaves the previous file.
bool WriteFile(const std::filesystem::path& path, const std::vector<uint8_t>& data) {
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  auto tmp = path;
  tmp += ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f.write(reinterpret_cast<const char*>(data.data()),
                 static_cast<std::streamsize>(data.size()))) {
      MGRN_WARN("pipeline cache: cannot write {}", tmp.string());
      f.close();
      std::filesystem::remove(tmp, ec);
      return false;
    }
    // A full disk can fail only at flush; never rename a short file over the good one.
    f.close();
    if (!f) {
      MGRN_WARN("pipeline cache: cannot finish {}", tmp.string());
      std::filesystem::remove(tmp, ec);
      return false;
    }
  }
  std::filesystem::rename(tmp, path, ec);
  if (ec) {
    MGRN_WARN("pipeline cache: cannot replace {}: {}", path.string(), ec.message());
    std::filesystem::remove(tmp, ec);
    return false;
  }
  return true;
}

void SaverLoop() {
  DemoteThreadToBackground();
  for (;;) {
    std::this_thread::sleep_for(kSaveInterval);
    SavePipelineDiskCache();
  }
}

}  // namespace

void LoadPipelineDiskCache(plume::RenderDevice* device, const std::filesystem::path& cacheRoot) {
  if (!device || cacheRoot.empty()) return;
  const auto path = cacheRoot / kFileName;
  {
    std::lock_guard lock(g_mutex);
    if (g_device) return;  // loaded once per process
    g_device = device;
    g_path = path;
  }

  const std::vector<uint8_t> file = ReadFile(path);
  const auto blob = UnwrapPipelineDiskCache(file);
  if (file.empty()) {
    MGRN_INFO("pipeline cache: no {}, pipelines build this run", path.string());
  } else if (blob.empty() || !device->setPipelineCacheData(blob.data(), blob.size())) {
    MGRN_INFO("pipeline cache: {} is from another build, driver or GPU, rebuilding", path.string());
  } else {
    g_loaded.store(true, std::memory_order_release);
    MGRN_INFO("pipeline cache: loaded {} KB from {}", blob.size() >> 10, path.string());
  }

  // Never joined: process exit ends it (the final save runs from shutdown).
  std::call_once(g_saverOnce, [] { std::thread(SaverLoop).detach(); });
}

bool PipelineDiskCacheLoaded() { return g_loaded.load(std::memory_order_acquire); }

void NotePipelineDiskCacheBuild() { g_builds.fetch_add(1, std::memory_order_relaxed); }

void SavePipelineDiskCache() {
  std::lock_guard lock(g_mutex);
  const uint64_t builds = g_builds.load(std::memory_order_relaxed);
  if (!g_device || builds == g_savedBuilds || DeviceIsLost()) return;
  std::vector<uint8_t> blob;
  if (!g_device->getPipelineCacheData(blob) || blob.empty()) {
    MGRN_WARN("pipeline cache: the driver returned no cache data");
    g_savedBuilds = builds;  // retried after the next build
    return;
  }
  if (WriteFile(g_path, WrapPipelineDiskCache(blob))) {
    g_savedBuilds = builds;
    MGRN_DEBUG("pipeline cache: saved {} KB ({} pipelines built this run)", blob.size() >> 10,
               builds);
  }
}

}  // namespace mgrn::gpu
